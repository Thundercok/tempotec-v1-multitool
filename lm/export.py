"""Write a tool-lm checkpoint as one file for lm.c (format: README.md).

    PYTHONDONTWRITEBYTECODE=1 ~/github/tool-lm/.venv/bin/python lm/export.py \
        ~/github/tool-lm/runs/rat_tiny_ep10/best.pt work/lm/tiny.q8.lm --dtype q8
"""

import argparse
import struct
import zlib
from pathlib import Path

import torch

SPECIAL = ("<pad>", "<bos>", "<user>", "<sep>", "<eos>", "<unk>")


def f32(t):
    return t.detach().cpu().float().contiguous().numpy().astype("<f4").tobytes()


def matrix(t, q8):
    if not q8:
        return f32(t)
    t = t.detach().cpu().float()
    scale = t.abs().amax(dim=1) / 127.0
    safe = torch.where(scale > 0, scale, torch.ones_like(scale))
    q = torch.round(t / safe[:, None]).clamp(-127, 127).to(torch.int8)
    raw = q.contiguous().numpy().tobytes()
    return f32(scale) + raw + b"\0" * (-len(raw) % 4)


def export(ckpt_path, out_path, q8):
    ck = torch.load(ckpt_path, map_location="cpu", weights_only=True)
    c, sd, toks = ck["model_config"], dict(ck["model_state"]), ck["tokenizer_tokens"]
    d, ff, vocab = c["d_model"], c["d_ff"], c["vocab_size"]
    assert c["tie_weights"] and len(toks) == vocab

    def pop(name, *shape):
        t = sd.pop(name)
        assert tuple(t.shape) == shape and torch.isfinite(t).all(), name
        return t

    body = b""
    for t in toks:
        raw = t.encode("utf-8")
        assert 1 <= len(raw) <= 6 and b"\0" not in raw, t
        body += bytes([len(raw)]) + raw.ljust(7, b"\0")
    emb = pop("tok_emb.weight", vocab, d)
    head = sd.pop("lm_head.weight", emb)
    assert torch.equal(head, emb)
    parts = [body, matrix(emb, q8)]
    for i in range(c["n_layers"]):
        b = f"blocks.{i}."
        parts += [
            f32(pop(b + "norm1.weight", d)),
            matrix(pop(b + "attn.qkv.weight", 3 * d, d), q8),
            matrix(pop(b + "attn.out_proj.weight", d, d), q8),
            f32(pop(b + "norm2.weight", d)),
            matrix(pop(b + "mlp.w_gate.weight", ff, d), q8),
            matrix(pop(b + "mlp.w_up.weight", ff, d), q8),
            matrix(pop(b + "mlp.w_down.weight", d, ff), q8),
        ]
    parts.append(f32(pop("final_norm.weight", d)))
    assert not sd, f"unknown tensors: {list(sd)}"
    body = b"".join(parts)

    head = struct.pack(
        "<4s9I2f6IQ", b"V1LM", 1, 128, int(q8), vocab, c["max_seq_len"], d,
        c["n_layers"], c["n_heads"], ff, c["rope_theta"], c["norm_eps"],
        *(toks.index(s) for s in SPECIAL), 128 + len(body),
    ).ljust(124, b"\0")
    crc = zlib.crc32(body, zlib.crc32(head))
    out = Path(out_path)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_bytes(head + struct.pack("<I", crc) + body)
    print(f"{out}: {out.stat().st_size} bytes, crc32 {crc:08x}")


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("checkpoint")
    p.add_argument("out")
    p.add_argument("--dtype", choices=("f32", "q8"), default="q8")
    a = p.parse_args()
    export(a.checkpoint, a.out, a.dtype == "q8")
