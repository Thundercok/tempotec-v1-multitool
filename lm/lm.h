/* lm: runs tool-lm's small decoder-only Transformers from one weights file.
 *
 * Plain C (gnu99), libc and libm only. No global state: every call works on
 * the lm_t it is given, so two threads may use two models, but not one model
 * at the same time. All memory is one malloc made by lm_open().
 * File format: README.md; written by export.py.
 */
#ifndef LM_H
#define LM_H

#include <stddef.h>
#include <stdint.h>

typedef struct lm lm_t;

enum { LM_F32 = 0, LM_Q8 = 1 };         /* lm_info.dtype */

/* Errors (negative) */
enum {
    LM_OK = 0,
    LM_EIO = -1,        /* cannot open or read the file */
    LM_EFORMAT = -2,    /* not a model file, or a header field is wrong */
    LM_ESIZE = -3,      /* file size does not match the header */
    LM_ECRC = -4,       /* checksum mismatch: the file is damaged */
    LM_ENOMEM = -5,
    LM_EARG = -6        /* bad argument */
};

/* lm_open flags. The default copies the weights into RAM, so the file (or its
 * SD card) may go away afterwards. LM_MMAP maps the file instead: the kernel
 * can drop clean pages, but if the card is pulled the next access is SIGBUS. */
#define LM_MMAP 1u

typedef struct {
    int dtype, vocab, ctx, d_model, n_layers, n_heads, d_ff;
    int bos, user, sep, eos, unk;
    size_t file_bytes;          /* weights file */
    size_t alloc_bytes;         /* the one malloc (weights included if copied) */
} lm_info;

/* err may be NULL. Returns NULL on failure. */
lm_t *lm_open(const char *path, unsigned flags, int *err);
/* Same, from memory; the buffer is copied and may be freed afterwards. */
lm_t *lm_open_mem(const void *data, size_t len, int *err);
void lm_close(lm_t *m);         /* NULL is fine */
const char *lm_strerror(int err);
void lm_get_info(const lm_t *m, lm_info *out);

/* UTF-8 text to token ids; a character outside the vocabulary becomes <unk>.
 * Writes at most cap ids and returns how many the text needs. */
int lm_encode(const lm_t *m, const char *text, int *ids, int cap);
/* The prompt tool-lm was trained on: <bos><user>text<sep>. Like tool-lm, the
 * result is cut to ctx-1 ids. cap must be at least ctx-1. */
int lm_encode_prompt(const lm_t *m, const char *text, int *ids, int cap);
/* Text of one token, NUL-terminated; "" for a bad id. */
const char *lm_piece(const lm_t *m, int id);

/* Forget the context. */
void lm_reset(lm_t *m);
int lm_pos(const lm_t *m);      /* tokens in the context */
/* Feed one token. Returns the vocab logits for the next one, valid until the
 * next call, or NULL if id is out of range or the context is full. */
const float *lm_step(lm_t *m, int id);
int lm_argmax(const float *v, int n);

/* Called after every token: while the prompt is read with id -1 and piece
 * NULL, then with each generated token (never <eos>). Non-zero cancels. */
typedef int (*lm_token_cb)(void *user, int id, const char *piece);

enum { LM_STOP_EOS, LM_STOP_MAX, LM_STOP_CTX, LM_STOP_CANCEL };

/* Greedy decoding from an empty context. cb and stop may be NULL. Returns the
 * number of generated tokens, or LM_EARG. */
int lm_generate(lm_t *m, const int *prompt, int n_prompt, int max_new,
                lm_token_cb cb, void *user, int *stop);

#endif
