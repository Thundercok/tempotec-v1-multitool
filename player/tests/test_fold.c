/* Host check of names as they are typed on five keys (fold.c). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fold.h"

static int fails;

static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "PASS" : "FAIL", what);
    fails += !ok;
}

static int words(const char *in, const char *want)
{
    char b[256];
    fold_words(b, sizeof b, in);
    if (strcmp(b, want) == 0)
        return 1;
    printf("  \"%s\" gave \"%s\", not \"%s\"\n", in, b, want);
    return 0;
}

static int by_fold(const void *a, const void *b)
{
    return fold_cmp(*(char *const *)a, *(char *const *)b);
}

int main(void)
{
    check(words("Nơi này có anh", " noi nay co anh"), "Vietnamese letters lose their tones");
    check(words("ĐỪNG LÀM TRÁI TIM ANH ĐAU", " dung lam trai tim anh dau"), "capitals too, and D with a bar");
    check(words("Ngo\xCC\xA3t", " ngot"), "a tone written as a letter of its own (a Mac's file names)");
    check(words("ăâđêôơưẮẬỆỘỢỰỴỶỸ", " aadeoouaaeoouyyy"), "every kind of Vietnamese letter");
    check(words("Don't Stop / Rock\xE2\x80\x99n\xE2\x80\x99Roll", " dont stop rocknroll"), "an apostrophe parts nothing");
    check(words("“Duet” – (24K) blink-182", " duet 24 k blink 182"), "signs and digits part words");
    check(words("愛Love 사랑", " ? love ??"), "letters no key has stay out of the way");
    check(words("", "") && words("...", "") && words("\xC3", ""), "nothing, only signs, a cut letter");
    char tiny[6];
    fold_words(tiny, sizeof tiny, "Metallica");
    check(strlen(tiny) < sizeof tiny, "a small buffer is not passed");

    check(fold_first("Đen") == 'd' && fold_first("Ánh") == 'a' && fold_first("") == 0 && fold_first("9") == '9',
          "the first letter without its accent");
    char *v[] = {"Zed", "Đen Vâu", "Den Vau", "Ánh", "an", "Emi", "đen vâu"};
    qsort(v, 7, sizeof v[0], by_fold);
    check(!strcmp(v[0], "an") && !strcmp(v[1], "Ánh") && !strcmp(v[2], "Den Vau") && !strcmp(v[5], "Emi") &&
              !strcmp(v[6], "Zed"), "accents do not send a name past Z");
    check(fold_cmp("Den", "Đen") != 0 && fold_cmp("den", "DEN") == 0 &&
              fold_cmp("Den", "Đen") == -fold_cmp("Đen", "Den"), "two names stay two names");
    if (fails)
        printf("%d FAILED\n", fails);
    return fails != 0;
}
