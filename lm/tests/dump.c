/* For compare.py: dump MODEL PROMPTS OUT. PROMPTS has one prompt per line. For
 * each, OUT gets n_prompt, n_new (int32), the ids, then the logits after every
 * token of prompt and greedy output. */
#include "../lm.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct out {
    int ids[8192], n;
};

static int on_token(void *user, int id, const char *piece)
{
    struct out *o = user;
    (void)piece;
    if (id >= 0)
        o->ids[o->n++] = id;
    return 0;
}

int main(int argc, char **argv)
{
    static struct out o;
    static char line[65536];
    lm_info in;
    int err, i;
    FILE *f, *w;
    lm_t *m;

    if (argc != 4 || !(f = fopen(argv[2], "rb")) || !(w = fopen(argv[3], "wb")))
        return 2;
    if (!(m = lm_open(argv[1], 0, &err))) {
        fprintf(stderr, "%s: %s\n", argv[1], lm_strerror(err));
        return 1;
    }
    lm_get_info(m, &in);
    while (fgets(line, sizeof line, f)) {
        int head[2];
        line[strcspn(line, "\n")] = 0;
        o.n = head[0] = lm_encode_prompt(m, line, o.ids, in.ctx);
        head[1] = lm_generate(m, o.ids, head[0], 160, on_token, &o, NULL);
        if (head[1] != o.n - head[0])
            return 1;
        fwrite(head, 4, 2, w);
        fwrite(o.ids, 4, (size_t)o.n, w);
        lm_reset(m);
        for (i = 0; i < o.n; i++)
            fwrite(lm_step(m, o.ids[i]), 4, (size_t)in.vocab, w);
    }
    lm_close(m);
    fclose(f);
    return fclose(w) != 0;
}
