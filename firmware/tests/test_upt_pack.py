"""Tests for firmware/tools/upt_pack.py's rootfs edits, on a tiny squashfs.

    python3 -m unittest firmware/tests/test_upt_pack.py

Needs squashfs-tools >= 4.6 (brew install squashfs).
"""
from __future__ import annotations

import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
import upt_pack  # noqa: E402

MKFS_TIME = "1700000000"
HAVE_SQUASHFS = bool(shutil.which("mksquashfs") and shutil.which("unsquashfs"))
NEED_SQUASHFS = unittest.skipUnless(
    HAVE_SQUASHFS, "mksquashfs/unsquashfs not installed (apt install squashfs-tools; brew install squashfs)")


def make_image(tree: Path, out: Path) -> None:
    """A squashfs built the way the stock one is (see squashfs_params)."""
    subprocess.run(["mksquashfs", str(tree), str(out), "-noappend", "-quiet", "-no-progress",
                    "-all-root", "-comp", "xz", "-b", "131072", "-no-tailends",
                    "-mkfs-time", MKFS_TIME, "-all-time", MKFS_TIME],
                   check=True, capture_output=True)


def listing(img: Path) -> dict[str, str]:
    """path -> 'mode' (e.g. '-rwxr-xr-x') for every entry in the image."""
    out = subprocess.run(["unsquashfs", "-lln", "-d", "", str(img)], check=True,
                         capture_output=True, text=True).stdout
    entries = {}
    for line in out.splitlines():
        # mode uid/gid size date time path[ -> target]
        fields = line.split(None, 5)
        if len(fields) == 6:
            entries[fields[5].split(" -> ")[0]] = fields[0]
    return entries


def read_file(img: Path, path: str, work: Path) -> bytes:
    dest = work / "x"
    subprocess.run(["unsquashfs", "-d", str(dest), "-f", str(img), path.lstrip("/")],
                   check=True, capture_output=True)
    return (dest / path.lstrip("/")).read_bytes()


@NEED_SQUASHFS
class RootfsEdits(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.work = Path(self.tmp.name)
        tree = self.work / "tree"
        (tree / "usr/bin").mkdir(parents=True)
        (tree / "usr/resource/img").mkdir(parents=True)
        (tree / "usr/bin/hiby_player").write_bytes(b"\x7fELF player")
        (tree / "usr/bin/hiby_player.sh").write_text("#!/bin/sh\nhiby_player\n")
        (tree / "usr/resource/img/a.png").write_bytes(b"png")
        (tree / "usr/resource-keep").write_text("not under usr/resource/")
        self.stock = self.work / "stock.sq"
        make_image(tree, self.stock)
        self.out = self.work / "out.sq"
        self.src = self.work / "rockbox.v1"
        self.src.write_bytes(b"\x7fELF rockbox")

    def tearDown(self):
        self.tmp.cleanup()

    def rebuild(self, **edits):
        scratch = self.work / "scratch"
        scratch.mkdir(exist_ok=True)
        upt_pack.rebuild_rootfs(self.stock, self.out, [], scratch, **edits)

    def test_add_file_sets_mode(self):
        self.rebuild(add=[upt_pack.Add(self.src, "/usr/bin/rockbox", 0o755),
                          upt_pack.Add(self.src, "/opt/new/dir/file", 0o600)])
        entries = listing(self.out)
        self.assertEqual(entries["/usr/bin/rockbox"], "-rwxr-xr-x")
        self.assertEqual(entries["/opt/new/dir/file"], "-rw-------")
        self.assertEqual(entries["/opt/new/dir"][0], "d")
        self.assertEqual(read_file(self.out, "/usr/bin/rockbox", self.work), b"\x7fELF rockbox")

    def test_add_replaces_existing_file(self):
        self.rebuild(add=[upt_pack.Add(self.src, "/usr/bin/hiby_player.sh", 0o755)])
        self.assertEqual(read_file(self.out, "/usr/bin/hiby_player.sh", self.work),
                         b"\x7fELF rockbox")

    def test_remove_tree(self):
        self.rebuild(remove=["/usr/resource", "/usr/bin/hiby_player"])
        entries = listing(self.out)
        self.assertNotIn("/usr/resource", entries)
        self.assertNotIn("/usr/resource/img/a.png", entries)
        self.assertNotIn("/usr/bin/hiby_player", entries)
        self.assertIn("/usr/resource-keep", entries)     # a prefix, not a child
        self.assertIn("/usr/bin/hiby_player.sh", entries)

    def test_remove_missing_path_fails(self):
        with self.assertRaises(SystemExit):
            self.rebuild(remove=["/usr/bin/nope"])
        self.assertFalse(self.out.exists())

    def test_no_changes_is_byte_identical(self):
        self.rebuild()
        self.assertEqual(self.out.read_bytes(), self.stock.read_bytes())


@NEED_SQUASHFS
class RockboxEdits(unittest.TestCase):
    def test_keeps_wifi_and_bt_files(self):
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            tree = work / "tree"
            for d in upt_pack.PLAYER_RESOURCES:
                (tree / "usr/resource" / d).mkdir(parents=True)
                (tree / "usr/resource" / d / "x").write_text(d)
            (tree / "usr/resource/hostname").write_text("V1\n")
            (tree / "usr/resource/bt_name").write_text("V1\n")
            (tree / "usr/bin").mkdir()
            (tree / "usr/bin/hiby_player").write_text("player")
            (tree / "usr/bin/hiby_player.sh").write_text("#!/bin/sh\n")
            build = work / "build"
            build.mkdir()
            (build / "rockbox.v1").write_bytes(b"\x7fELF")
            stock, out = work / "stock.sq", work / "out.sq"
            make_image(tree, stock)
            adds, removes = upt_pack.rockbox_edits(build)
            (work / "s").mkdir()
            upt_pack.rebuild_rootfs(stock, out, [], work / "s", adds, removes)
            entries = listing(out)
            self.assertIn("/usr/resource/hostname", entries)
            self.assertIn("/usr/resource/bt_name", entries)
            self.assertNotIn("/usr/resource/fonts", entries)
            self.assertNotIn("/usr/bin/hiby_player", entries)
            self.assertEqual(entries["/usr/bin/rockbox"], "-rwxr-xr-x")
            self.assertEqual(entries["/usr/bin/hiby_player.sh"], "-rwxr-xr-x")


class ParseAdd(unittest.TestCase):
    def test_mode_defaults_to_source_mode(self):
        with tempfile.NamedTemporaryFile() as f:
            Path(f.name).chmod(0o750)
            add = upt_pack.parse_add(f"{f.name}:/usr/bin/x")
            self.assertEqual((add.dest, add.mode), ("/usr/bin/x", 0o750))

    def test_explicit_mode(self):
        with tempfile.NamedTemporaryFile() as f:
            self.assertEqual(upt_pack.parse_add(f"{f.name}:/usr/bin/x:0755").mode, 0o755)

    def test_relative_dest_rejected(self):
        with tempfile.NamedTemporaryFile() as f, self.assertRaises(SystemExit):
            upt_pack.parse_add(f"{f.name}:usr/bin/x")


TOOLS = Path(__file__).resolve().parent.parent / "tools"


class FriendlyErrors(unittest.TestCase):
    """A missing tool or input ends with one line saying what to do, not a traceback."""

    def run_tool(self, script: str, *args: str, path: str) -> subprocess.CompletedProcess:
        return subprocess.run([sys.executable, "-I", str(TOOLS / script), *args],
                              capture_output=True, text=True, env={"PATH": path})

    def test_unpack_without_bsdtar(self):
        with tempfile.TemporaryDirectory() as tmp:
            upt = Path(tmp) / "v1.upt"
            upt.write_bytes(b"not an iso")
            r = self.run_tool("upt_unpack.py", str(upt), str(Path(tmp) / "out"), path=tmp)
        self.assertEqual(r.returncode, 2, r.stderr)
        self.assertIn("bsdtar not found", r.stderr)
        self.assertNotIn("Traceback", r.stderr)

    def test_unpack_missing_input(self):
        with tempfile.TemporaryDirectory() as tmp:
            r = self.run_tool("upt_unpack.py", str(Path(tmp) / "nope.upt"), str(Path(tmp) / "out"),
                              path=tmp)
            self.assertFalse((Path(tmp) / "out").exists())
        self.assertEqual(r.returncode, 2, r.stderr)
        self.assertIn("nope.upt: no such file", r.stderr)
        self.assertNotIn("Traceback", r.stderr)

    def test_pack_names_every_missing_tool(self):
        with tempfile.TemporaryDirectory() as tmp:
            upt = Path(tmp) / "v1.upt"
            upt.write_bytes(b"not an iso")
            r = self.run_tool("upt_pack.py", str(upt), str(Path(tmp) / "out.upt"), path=tmp)
        self.assertEqual(r.returncode, 2, r.stderr)
        for tool in ("bsdtar", "unsquashfs", "mksquashfs", "xorriso"):
            self.assertIn(tool, r.stderr)
        self.assertNotIn("Traceback", r.stderr)

    def test_pack_missing_input(self):
        with tempfile.TemporaryDirectory() as tmp:
            r = self.run_tool("upt_pack.py", str(Path(tmp) / "nope.upt"), str(Path(tmp) / "o.upt"),
                              path=tmp)
        self.assertEqual(r.returncode, 2, r.stderr)
        self.assertIn("nope.upt: no such file", r.stderr)
        self.assertNotIn("Traceback", r.stderr)

    def test_bad_upt_is_not_a_traceback(self):
        if not shutil.which("bsdtar"):
            self.skipTest("bsdtar not installed (apt install libarchive-tools)")
        with tempfile.TemporaryDirectory() as tmp:
            upt = Path(tmp) / "v1.upt"
            upt.write_bytes(b"not an iso")
            r = self.run_tool("upt_unpack.py", str(upt), str(Path(tmp) / "out"),
                              path=str(Path(shutil.which("bsdtar")).parent))
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("not a HiBy .upt", r.stderr)
        self.assertNotIn("Traceback", r.stderr)

    def test_damaged_upt_names_missing_chunk(self):
        if not shutil.which("bsdtar"):
            self.skipTest("bsdtar not installed (apt install libarchive-tools)")
        with tempfile.TemporaryDirectory() as tmp:
            tree = Path(tmp) / "iso"
            (tree / "ota_v0").mkdir(parents=True)
            (tree / "ota_config.in").write_text("current_version=0\n")
            (tree / "ota_v0/ota_update.in").write_text(
                "img_type=kernel\nimg_name=xImage\nimg_size=3\nimg_md5=" + "0" * 32 + "\n")
            (tree / f"ota_v0/ota_md5_xImage.{'0' * 32}").write_text("1" * 32 + "\n")
            upt = Path(tmp) / "v1.upt"
            subprocess.run(["bsdtar", "--format", "iso9660", "-cf", str(upt), "-C", str(tree), "."],
                           check=True)
            r = self.run_tool("upt_unpack.py", str(upt), str(Path(tmp) / "out"),
                              path=str(Path(shutil.which("bsdtar")).parent))
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("damaged .upt (xImage.0000.", r.stderr)
        self.assertNotIn("Traceback", r.stderr)

    def unpack_tree(self, version: str, name: str):
        """Runs upt_unpack.py on a .upt built from a minimal tree."""
        tmp = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, tmp)
        tree = Path(tmp) / "iso"
        ota = tree / f"ota_v{version if version.isdigit() else 0}"
        ota.mkdir(parents=True)
        (tree / "ota_config.in").write_text(f"current_version={version}\n")
        (ota / "ota_update.in").write_text(
            f"img_type=kernel\nimg_name={name}\nimg_size=3\nimg_md5=" + "0" * 32 + "\n")
        upt = Path(tmp) / "v1.upt"
        subprocess.run(["bsdtar", "--format", "iso9660", "-cf", str(upt), "-C", str(tree), "."],
                       check=True)
        out = Path(tmp) / "out"
        r = self.run_tool("upt_unpack.py", str(upt), str(out),
                          path=str(Path(shutil.which("bsdtar")).parent))
        return r, Path(tmp)

    def test_unsafe_img_name_is_refused(self):
        if not shutil.which("bsdtar"):
            self.skipTest("bsdtar not installed (apt install libarchive-tools)")
        for bad in ("../escape", "/tmp/abs", "a/b"):
            r, tmp = self.unpack_tree("0", bad)
            self.assertNotEqual(r.returncode, 0, bad)
            self.assertIn("unsafe img_name", r.stderr)
            self.assertNotIn("Traceback", r.stderr)
            self.assertFalse((tmp / "escape").exists())

    def test_unsafe_version_is_refused(self):
        if not shutil.which("bsdtar"):
            self.skipTest("bsdtar not installed (apt install libarchive-tools)")
        r, _ = self.unpack_tree("0/../../x", "xImage")
        self.assertNotEqual(r.returncode, 0)
        self.assertIn("unsafe current_version", r.stderr)


if __name__ == "__main__":
    unittest.main()
