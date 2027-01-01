#include "ratings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "settings.h"

typedef struct { char *path; int value; } rating_t;
static rating_t *items;
static int count, capacity;

/* First entry >= path. */
static int lower_bound(const char *path)
{
    int lo = 0, hi = count;
    while (lo < hi) {
        int mid = lo + (hi - lo) / 2;
        if (strcmp(items[mid].path, path) < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo;
}

static int update(const char *path, int value)
{
    if (!path || !*path || strpbrk(path, "\t\r\n") || value < 0 || value > 5)
        return -1;
    int at = lower_bound(path);
    if (at < count && strcmp(items[at].path, path) == 0) {
        if (value)
            items[at].value = value;
        else {
            free(items[at].path);
            memmove(items + at, items + at + 1, (size_t)(count - at - 1) * sizeof *items);
            count--;
        }
        return 0;
    }
    if (!value)
        return 0;
    if (count == capacity) {
        int next = capacity ? capacity * 2 : 64;
        rating_t *p = realloc(items, (size_t)next * sizeof *p);
        if (!p)
            return -1;
        items = p;
        capacity = next;
    }
    char *copy = malloc(strlen(path) + 1);
    if (!copy)
        return -1;
    strcpy(copy, path);
    memmove(items + at + 1, items + at, (size_t)(count - at) * sizeof *items);
    items[at] = (rating_t){copy, value};
    count++;
    return 0;
}

static int save(void)
{
    size_t size = 1;
    for (int i = 0; i < count; i++)
        size += strlen(items[i].path) + 3;
    char *text = malloc(size);
    if (!text)
        return -1;
    char *p = text;
    for (int i = 0; i < count; i++)
        p += sprintf(p, "%d\t%s\n", items[i].value, items[i].path);
    *p = '\0';
    int rc = settings_write("ratings", text);
    free(text);
    return rc;
}

void ratings_load(void)
{
    for (int i = 0; i < count; i++)
        free(items[i].path);
    free(items);
    items = NULL;
    count = capacity = 0;
    char path[1024], line[1200];
    settings_path(path, sizeof path, "ratings");
    FILE *f = fopen(path, "r");
    if (!f)
        return;
    while (fgets(line, sizeof line, f)) {
        if (line[0] < '1' || line[0] > '5' || line[1] != '\t' || !strchr(line, '\n'))
            continue;
        line[strcspn(line, "\r\n")] = '\0';
        (void)update(line + 2, line[0] - '0');
    }
    fclose(f);
}

int rating_get(const char *path)
{
    if (!path || !*path)
        return 0;
    int at = lower_bound(path);
    return at < count && strcmp(items[at].path, path) == 0 ? items[at].value : 0;
}

int rating_set(const char *path, int value)
{
    int old = rating_get(path);
    if (old == value)
        return 0;
    if (update(path, value) != 0)
        return -1;
    if (save() == 0)
        return 0;
    (void)update(path, old);
    return -1;
}

void ratings_forget(const char *path)
{
    if (rating_get(path))
        (void)rating_set(path, 0);
}
