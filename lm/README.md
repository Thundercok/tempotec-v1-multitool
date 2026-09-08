# lm: tool-lm models on the V1

A C engine (libc and libm only) for the small Transformers trained in
`~/github/tool-lm`. It turns a request into a tool call, offline, greedy.

| File | What |
|:--|:--|
| `lm.h`, `lm.c` | the engine: open, encode, step, generate, close |
| `lm_main.c` | command line, `--bench`, `--selftest` |
| `export.py` | checkpoint to weights file |
| `build_v1.sh` | MIPS build, checks the ELF file |
| `tests/compare.py`, `tests/dump.c` | against PyTorch, 60 held-out prompts |
| `tests/san.sh`, `tests/test_bad.c` | damaged files, API limits, ASan + UBSan |

Weights and binaries go to `work/lm/` (git-ignored).

## Use

```sh
export PYTHONDONTWRITEBYTECODE=1
PY=~/github/tool-lm/.venv/bin/python; R=~/github/tool-lm/runs
for t in f32 q8; do
  $PY lm/export.py $R/rat_tiny_ep10/best.pt work/lm/tiny.$t.lm --dtype $t
  $PY lm/export.py $R/rat_small_v1/best.pt work/lm/small.$t.lm --dtype $t
done
$PY lm/tests/compare.py      # also writes work/lm/*.gold
sh lm/tests/san.sh
sh lm/build_v1.sh            # work/lm/lm.v1
```

On the V1:

```sh
./lm.v1 --selftest tiny.gold tiny.q8.lm     # same text as PyTorch?
./lm.v1 --bench tiny.q8.lm                  # tokens/s, load time, peak RSS
./lm.v1 tiny.q8.lm "regex for iso date"
```

`/tmp` on the V1 is RAM, so a weights file there costs its size once more.
Use `--mmap` for a file in `/tmp`: its pages are then shared, not copied.

Measured on the V1 on 2026-12-25, int8 with `--mmap` from `/tmp`, one `--bench 1`
run each, with the player running beside it. `--selftest` gave 12 of 12 outputs
equal to PyTorch's for both.

| Model | Load | Prompt | Generation | Peak RSS |
|:--|--:|--:|--:|--:|
| tiny | 22 ms | 118 tok/s | 97 tok/s | 3.0 MB |
| small | 89 ms | 28 tok/s | 25 tok/s | 8.6 MB |

Not tried: music playing at the same time, and the weights on the SD card.

## Weights file, version 1

Little-endian, no padding except where noted.

| Offset | Type | Field |
|--:|:--|:--|
| 0 | char[4] | `V1LM` |
| 4 | u32 | version, 1 |
| 8 | u32 | header size, 128 |
| 12 | u32 | 0 = float32, 1 = int8 |
| 16 | u32 x 6 | vocab, context, d_model, layers, heads, d_ff |
| 40 | f32 x 2 | rope_theta, norm_eps |
| 48 | u32 x 6 | ids of pad, bos, user, sep, eos, unk |
| 72 | u64 | file size |
| 80 | | zeros |
| 124 | u32 | CRC-32 (zlib) of the file without these 4 bytes |
| 128 | u8[8] x vocab | tokens: length 1 to 6, UTF-8 text, zeros |

Then the tensors: `tok_emb` (also the output matrix); per layer `norm1`, `qkv`,
`out_proj`, `norm2`, `w_gate`, `w_up`, `w_down`; `final_norm`. Norms are always
float32. A float32 matrix is its rows. An int8 matrix is one f32 scale per row,
then the rows as int8, padded with zeros to 4 bytes; weight = scale x int8.

## Notes

- **int8:** the input of each matrix is rounded to integers of up to 16 bits,
  scaled to its largest value; sums are 32-bit and cannot overflow.
- **No float `madd`:** XBurst cores can give wrong results for sequences of
  dependent `madd.s` (Buildroot, `arch/Config.in.mips`, `BR2_mips_xburst`).
  Whether the X1600E is affected is not known, so the build avoids them. libm
  has them, but is only used for the position table at load time.
- **Card pulled:** by default the weights are copied to RAM. With `LM_MMAP` a
  missing card means SIGBUS.
- **Cancel:** the callback runs after every token, also while the prompt is read.
