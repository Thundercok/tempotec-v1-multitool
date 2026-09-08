"""Compare lm.c with tool-lm's own PyTorch code on real held-out prompts.

    PYTHONDONTWRITEBYTECODE=1 ~/github/tool-lm/.venv/bin/python lm/tests/compare.py

Reads tool-lm, writes only to work/lm/. The reference text comes from
tool_lm.generate.generate_one on the CPU, the reference logits from one
forward pass over prompt + output. Also writes NAME.gold for lm --selftest.
"""

import json
import random
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np
import torch

REPO = Path(__file__).resolve().parents[2]
TOOL_LM = Path.home() / "github/tool-lm"
WORK = REPO / "work/lm"
MODELS = {"tiny": "rat_tiny_ep10", "small": "rat_small_v1"}
PER_SPLIT = 20
sys.path.insert(0, str(TOOL_LM))
from tool_lm.generate import generate_one  # noqa: E402
from tool_lm.model.tokenizer import CharTokenizer  # noqa: E402
from tool_lm.model.transformer import ModelConfig, ToolTransformer  # noqa: E402

# Not from the splits: characters outside the vocabulary, and too long.
ODD = ["bật nhạc đi — 🎵 ok", "x" * 252, "y" * 253, "z" * 400, "", "<bos>\\\"{}"]


def prompts():
    rng = random.Random(20261225)
    out = []
    for split in ("val", "test_id", "test_ood"):
        lines = (TOOL_LM / f"tool_lm/data/splits/{split}.jsonl").read_text().splitlines()
        rows = list(dict.fromkeys(json.loads(x)["input"] for x in lines))
        out += rng.sample([r for r in rows if "\n" not in r and "\t" not in r], PER_SPLIT)
    return out


def load(run):
    ck = torch.load(TOOL_LM / "runs" / run / "best.pt", map_location="cpu", weights_only=True)
    model = ToolTransformer(ModelConfig(**ck["model_config"]))
    model.load_state_dict(ck["model_state"])
    return model.eval(), CharTokenizer(ck["tokenizer_tokens"])


def read_dump(path, vocab):
    raw, pos, out = path.read_bytes(), 0, []
    while pos < len(raw):
        n_prompt, n_new = np.frombuffer(raw, "<i4", 2, pos)
        n = int(n_prompt + n_new)
        ids = np.frombuffer(raw, "<i4", n, pos + 8)
        logits = np.frombuffer(raw, "<f4", n * vocab, pos + 8 + 4 * n).reshape(n, vocab)
        out.append((int(n_prompt), ids.tolist(), logits))
        pos += 8 + 4 * n + 4 * n * vocab
    return out


def main():
    real, failed = prompts(), False
    texts = real + ODD
    (WORK / "prompts.txt").write_text("".join(t + "\n" for t in texts), encoding="utf-8")
    dump = WORK / "dump"
    subprocess.run(["cc", "-std=gnu99", "-O2", "-Wall", "-Wextra", "-o", dump,
                    REPO / "lm/tests/dump.c", REPO / "lm/lm.c", "-lm"], check=True)
    torch.set_num_threads(1)
    cpu = torch.device("cpu")
    runs = {(n, q): subprocess.Popen([dump, WORK / f"{n}.{q}.lm", WORK / "prompts.txt", WORK / f"{n}.{q}.dump"])
            for n in MODELS for q in ("f32", "q8")}
    print(f"{len(real)} prompts from val, test_id and test_ood, and {len(ODD)} odd ones")
    for name, run in MODELS.items():
        t0 = time.time()
        model, tok = load(run)
        with ThreadPoolExecutor(4) as ex:
            ref = list(ex.map(lambda t: generate_one(model, tok, t, device=cpu).raw_text, texts))
        for dtype in ("f32", "q8"):
            path = WORK / f"{name}.{dtype}.dump"
            assert runs[name, dtype].wait() == 0
            got = read_dump(path, tok.vocab_size)
            path.unlink()
            assert len(got) == len(texts)
            worst = total = same = odd_same = steps = 0
            tops = []
            for i, (text, want, (n_prompt, ids, logits)) in enumerate(zip(texts, ref, got)):
                p = tok.encode_prompt(text)
                assert ids[:n_prompt] == p[: model.cfg.max_seq_len - 1], text
                with torch.no_grad():
                    r = model(torch.tensor([ids]))[0].numpy()
                diff = np.abs(r - logits)
                worst, total, steps = max(worst, diff.max()), total + diff.mean() * len(ids), steps + len(ids)
                tops.append(r[n_prompt - 1].max())
                ok = tok.decode(ids[n_prompt:]) == want
                if i < len(real):
                    same += ok
                else:
                    odd_same += ok
                if not ok:
                    print(f"  {name} {dtype} differs: {text[:60]!r}\n    want {want}\n    got  {tok.decode(ids[n_prompt:])}")
            print(f"{name:5} {dtype}: greedy text equal {same}/{len(real)} real, {odd_same}/{len(ODD)} odd; "
                  f"logits over {steps} positions: max diff {worst:.6f}, mean {total / steps:.6f}")
            if dtype == "f32":
                failed |= worst > 1e-3
                rows = list(zip(tops, texts, ref))[::5][:12]
                (WORK / f"{name}.gold").write_text(
                    "".join(f"{a:.6f}\t{b}\t{c}\n" for a, b, c in rows), encoding="utf-8")
            failed |= same != len(real) or (dtype == "f32" and odd_same != len(ODD))
        print(f"      ({time.time() - t0:.0f} s)")
    print("FAIL" if failed else "PASS")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
