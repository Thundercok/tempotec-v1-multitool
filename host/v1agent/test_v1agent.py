"""python3 host/v1agent/test_v1agent.py"""
import io
import os
import subprocess
import sys
import tempfile
import threading
import time
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import v1agent as a

BSD = """Active Internet connections (including servers)
Proto Recv-Q Send-Q  Local Address          Foreign Address        (state)
tcp4       0      0  *.5900                 *.*                    LISTEN
tcp6       0      0  *.5900                 *.*                    LISTEN
tcp4       0      0  127.0.0.1.631          *.*                    LISTEN
tcp6       0      0  ::1.631                *.*                    LISTEN
tcp6       0      0  fe80::1%lo0.88         *.*                    LISTEN
tcp4       0      0  10.0.0.2.3000          *.*                    LISTEN
tcp4       0      0  10.0.0.2.22            10.0.0.9.50000         ESTABLISHED
"""
WINDOWS = """
  Proto  Lokale Adresse         Remoteadresse          Status           PID
  TCP    0.0.0.0:3389           0.0.0.0:0              ABH\u00d6REN       1204
  TCP    127.0.0.1:5037         0.0.0.0:0              ABH\u00d6REN       99
  TCP    [::]:445               [::]:0                 ABH\u00d6REN       4
  TCP    [::1]:42050            [::]:0                 ABH\u00d6REN       7
  TCP    10.0.0.2:51000         93.184.216.34:443      HERGESTELLT     8
  UDP    0.0.0.0:123            *:*                                    9
"""
PROC = """  sl  local_address rem_address   st tx_queue
   0: 00000000:0016 00000000:0000 0A 0
   1: 0100007F:0277 00000000:0000 0A 0
   2: 0200000A:C350 0900000A:0016 01 0
   0: 00000000000000000000000000000000:0016 00000000000000000000000000000000:0000 0A 0
   1: 00000000000000000000000001000000:0277 00000000000000000000000000000000:0000 0A 0
   2: 0000000000000000FFFF00000100007F:1F90 00000000000000000000000000000000:0000 0A 0
"""


class Ports(unittest.TestCase):
    def test_macos(self):
        self.assertEqual(a.parse_netstat_bsd(BSD), ({5900, 3000}, {631, 88}))

    def test_windows_in_any_language(self):
        self.assertEqual(a.parse_netstat_windows(WINDOWS), ({3389, 445}, {5037, 42050}))

    def test_linux(self):
        self.assertEqual(a.parse_proc_tcp(PROC), ({22}, {631, 8080}))

    def test_open_both_ways_is_exposed(self):
        self.assertEqual(a.split_ports([(True, 80), (False, 80)]), ({80}, set()))

    def test_facts(self):
        f = a.port_facts(({5900}, {22}))
        self.assertEqual(f, {"ssh": "on", "screen": "on", "exposed": "1", "local": "1"})
        self.assertEqual(a.port_facts((set(), set()))["ssh"], "off")
        self.assertEqual(a.port_facts(None), {"ssh": "unknown", "screen": "unknown"})

    def test_windows_firewall(self):
        f = a.parse_windows_firewall
        self.assertEqual(f("Domain Profile Settings:\nState      ON\nPublic:\nState      ON\n"), "on")
        self.assertEqual(f("State      ON\r\nState      OFF\r\n"), "off")
        self.assertEqual(f("nothing"), "unknown")


class Conversation(unittest.TestCase):
    def setUp(self):
        self.out = []
        self.t = a.Talk(self.out.append, "Linux PC")
        self.t.facts, self.t.nodes = {"os": "Linux", "mic": "off"}, [("port", 22, "exposed:22")]

    def news(self):
        n, self.out[:] = list(self.out), []
        return n

    def test_hi_brings_everything_again(self):
        self.t.hello(0)
        first = self.news()
        self.t.news(1)
        self.assertEqual(self.news(), [])
        self.t.heard("hi 1", 10)
        again = self.news()
        self.assertTrue(again[0].startswith("hello 1 "))
        self.assertEqual(again[1:], first[1:])
        self.assertIn("fact mic off", again)

    def test_only_what_changed(self):
        self.t.hello(0)
        self.news()
        self.t.facts = {"os": "Linux", "mic": "on"}
        self.t.news(5)
        self.assertEqual(self.news(), ["fact mic on"])

    def test_alive_when_quiet(self):
        self.t.hello(0)
        self.news()
        self.t.tick(1.9)
        self.t.tick(2.0)
        self.t.tick(3.0)
        self.assertEqual(self.news(), ["alive"])

    def test_an_answer_to_what_it_cannot_do(self):
        for line in ("do lock", "do volume 5", "do ../x", "do", "", "alive", "show start"):
            self.t.heard(line, 0)
        self.assertEqual(self.news(), ["did lock no Not possible on this computer",
                                       "did volume no Not possible on this computer", "show off"])


class Slow:
    """Its first look takes longer than the V1 waits."""
    model = "PC"

    def look(self):
        time.sleep(3)
        return {"os": "Slow"}, []


class Lines(unittest.TestCase):
    def talk(self, watch, lines, marked, wait):
        r, w = os.pipe()
        out = io.BytesIO()
        incoming = os.fdopen(r, "rb")
        th = threading.Thread(target=a.talk, args=(incoming, a.writer(out), watch, marked))
        th.start()
        for line in lines:
            os.write(w, line)
        time.sleep(wait)
        said = out.getvalue().decode().splitlines()
        os.close(w)
        th.join(5)
        incoming.close()
        self.assertFalse(th.is_alive())
        return said

    def test_a_slow_computer_still_says_alive(self):
        said = self.talk(Slow(), [], False, 3.8)
        self.assertTrue(said[0].startswith("hello 1 "))
        self.assertLess(said.index("alive"), said.index("fact os Slow"))

    def test_nothing_before_the_ready_word(self):
        self.assertEqual(self.talk(Slow(), [b"hi 1\r\n"], True, 0.6), [])
        said = self.talk(Slow(), [b"stty -echo\r\n", b"# v1breach-ready\r\n"], True, 0.6)
        self.assertEqual([s.split()[0] for s in said], ["hello", "gate"])


@unittest.skipIf(os.name == "nt", "needs FIFOs")
class Script(unittest.TestCase):
    """SCRIPT in a shell here, between two real FIFOs."""

    def test_both_ways_and_new_fifos(self):
        with tempfile.TemporaryDirectory() as d:
            i, o = d + "/in", d + "/out"
            os.mkfifo(i)
            os.mkfifo(o)
            fi = os.open(i, os.O_RDWR | os.O_NONBLOCK)
            s = a.SCRIPT.replace("/tmp/v1mac.in", i).replace("/tmp/v1mac.out", o)
            p = subprocess.Popen(["sh", "-c", s], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
            try:
                self.assertEqual(p.stdout.readline(), b"v1breach-ready\n")
                a.writer(p.stdin)("fact os a \"b\" $HOME *")
                fo = os.open(o, os.O_RDWR)
                os.write(fo, b"hi 1\n")
                self.assertEqual(p.stdout.readline(), b"hi 1\n")
                time.sleep(0.3)
                self.assertEqual(os.read(fi, 200), b"fact os a \"b\" $HOME *\n")
                os.unlink(i)
                os.mkfifo(i + "2")
                os.rename(i + "2", i)
                self.assertEqual(p.stdout.readline(), b"v1breach-left\n")
                self.assertEqual(p.wait(5), 0)
            finally:
                p.kill()
                p.stdin.close()
                p.stdout.close()
                os.close(fi)
                os.close(fo)


if __name__ == "__main__":
    unittest.main()
