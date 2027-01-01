/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * See coop_card.h. The bytes: u32 files, then each file: u8 size of the folder's name, u8 size of its
 * own, both names, u32 size, its bytes. */
#include "coop_card.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#include <io.h>
#define make_dir(p) _mkdir(p)
#define S_ISDIR(m) (((m) & S_IFMT) == S_IFDIR)
#define S_ISREG(m) (((m) & S_IFMT) == S_IFREG)
#else
#include <dirent.h>
#include <unistd.h>
#define make_dir(p) mkdir((p), 0755)
#endif

/* A card's names have 31 letters at most. */
#define NAME_MOST 31
#define FILES_MOST 512
#define PATH_BYTES 1200

struct pack {
    uint8_t* bytes;
    size_t size;
    uint32_t files;
};

/* A name that a card can have, and that stays inside its folder on any computer. */
static int good_name(const char* name, size_t size) {
    if (size == 0 || size > NAME_MOST || name[0] == '.') {
        return 0;
    }

    for (size_t i = 0; i < size; i++) {
        const char c = name[i];

        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')
              || strchr("._-+ ", c) != NULL)
            || c == '\0') {
            return 0;
        }
    }

    return name[size - 1] != '.' && name[size - 1] != ' ';
}

static void each_name(
    const char* dir, void (*each)(const char* dir, const char* name, void* data), void* data
) {
#ifdef _WIN32
    char query[PATH_BYTES];
    struct _finddata_t found;

    snprintf(query, sizeof query, "%s/*", dir);

    const intptr_t h = _findfirst(query, &found);

    if (h == -1) {
        return;
    }

    do {
        each(dir, found.name, data);
    } while (_findnext(h, &found) == 0);

    _findclose(h);
#else
    DIR* d = opendir(dir);
    const struct dirent* e;

    if (d == NULL) {
        return;
    }

    while ((e = readdir(d)) != NULL) {
        each(dir, e->d_name, data);
    }

    closedir(d);
#endif
}

/* --- The host's --- */

static void pack_file(const char* dir, const char* name, void* data) {
    struct pack* p = data;
    const char* slash = strrchr(dir, '/');
    const char* folder = slash != NULL ? slash + 1 : dir;
    const size_t f = strlen(folder), n = strlen(name);
    char path[PATH_BYTES];
    struct stat st;

    if (!good_name(name, n) || p->files >= FILES_MOST
        || snprintf(path, sizeof path, "%s/%s", dir, name) >= (int)sizeof path
        || stat(path, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 0
        || (size_t)st.st_size > COOP_CARD_MOST - p->size
        || 6 + f + n > COOP_CARD_MOST - p->size - (size_t)st.st_size) {
        return;
    }

    const uint32_t size = (uint32_t)st.st_size;
    uint8_t* more = realloc(p->bytes, p->size + 6 + f + n + size);
    FILE* in = fopen(path, "rb");

    if (more != NULL) {
        p->bytes = more;
    }

    if (more != NULL && in != NULL) {
        uint8_t* at = more + p->size;

        at[0] = (uint8_t)f;
        at[1] = (uint8_t)n;
        memcpy(at + 2, folder, f);
        memcpy(at + 2 + f, name, n);
        memcpy(at + 2 + f + n, &size, 4);

        if (fread(at + 6 + f + n, 1, size, in) == size) {
            p->size += 6 + f + n + size;
            p->files++;
        }
    }

    if (in != NULL) {
        fclose(in);
    }
}

static void pack_folder(const char* dir, const char* name, void* data) {
    char path[PATH_BYTES];
    struct stat st;

    if (good_name(name, strlen(name))
        && snprintf(path, sizeof path, "%s/%s", dir, name) < (int)sizeof path
        && stat(path, &st) == 0 && S_ISDIR(st.st_mode)) {
        each_name(path, pack_file, data);
    }
}

uint8_t* coop_card_pack(const char* dir, size_t* size) {
    struct pack p = {.bytes = malloc(4), .size = 4};

    if (p.bytes == NULL) {
        return NULL;
    }

    each_name(dir, pack_folder, &p);
    memcpy(p.bytes, &p.files, 4);
    *size = p.size;
    return p.bytes;
}

/* --- A guest's --- */

struct file {
    char folder[NAME_MOST + 1], name[NAME_MOST + 1];
    const uint8_t* bytes;
    uint32_t size;
};

/* The next file at `*at`; 0 when the bytes are wrong. */
static int read_file(const uint8_t* bytes, size_t size, size_t* at, struct file* out) {
    if (size - *at < 6) {
        return 0;
    }

    const size_t f = bytes[*at], n = bytes[*at + 1];
    const uint8_t* p = bytes + *at + 2;

    if (size - *at - 6 < f + n || !good_name((const char*)p, f)
        || !good_name((const char*)p + f, n)) {
        return 0;
    }

    memset(out, 0, sizeof *out);
    memcpy(out->folder, p, f);
    memcpy(out->name, p + f, n);
    memcpy(&out->size, p + f + n, 4);
    out->bytes = p + f + n + 4;
    *at += 6 + f + n;

    if (size - *at < out->size) {
        return 0;
    }

    *at += out->size;
    return 1;
}

struct card {
    const uint8_t* bytes;
    size_t size;
};

/* A file of the guest's copy that the host's card has not. */
static void drop_file(const char* dir, const char* name, void* data) {
    const struct card* c = data;
    const char* slash = strrchr(dir, '/');
    char path[PATH_BYTES];
    struct file f;
    struct stat st;

    for (size_t at = 4; at < c->size && read_file(c->bytes, c->size, &at, &f);) {
        if (slash != NULL && strcmp(slash + 1, f.folder) == 0 && strcmp(name, f.name) == 0) {
            return;
        }
    }

    if (good_name(name, strlen(name))
        && snprintf(path, sizeof path, "%s/%s", dir, name) < (int)sizeof path
        && stat(path, &st) == 0 && S_ISREG(st.st_mode)) {
        remove(path);
    }
}

static void drop_folder(const char* dir, const char* name, void* data) {
    char path[PATH_BYTES];
    struct stat st;

    if (good_name(name, strlen(name))
        && snprintf(path, sizeof path, "%s/%s", dir, name) < (int)sizeof path
        && stat(path, &st) == 0 && S_ISDIR(st.st_mode)) {
        each_name(path, drop_file, data);
        /* Goes only when it is empty: a folder the host has not either. */
        rmdir(path);
    }
}

int coop_card_apply(const char* dir, const uint8_t* bytes, size_t size) {
    struct card c = {bytes, size};
    struct file f;
    uint32_t files, count = 0;

    if (size < 4 || size > COOP_CARD_MOST) {
        return 0;
    }

    memcpy(&files, bytes, 4);

    size_t at = 4;

    while (at < size) {
        if (!read_file(bytes, size, &at, &f)) {
            return 0;
        }

        count++;
    }

    if (count != files || files > FILES_MOST) {
        return 0;
    }

    make_dir(dir);
    each_name(dir, drop_folder, &c);

    for (at = 4; at < size && read_file(bytes, size, &at, &f);) {
        char path[PATH_BYTES];

        if (snprintf(path, sizeof path, "%s/%s", dir, f.folder) >= (int)sizeof path) {
            return 0;
        }

        make_dir(path);

        if (snprintf(path, sizeof path, "%s/%s/%s", dir, f.folder, f.name) >= (int)sizeof path) {
            return 0;
        }

        FILE* out = fopen(path, "wb");

        if (out == NULL) {
            return 0;
        }

        const int whole = fwrite(f.bytes, 1, f.size, out) == f.size;

        if (fclose(out) != 0 || !whole) {
            fprintf(stderr, "[error] rac4: co-op: cannot write %s\n", path);
            return 0;
        }
    }

    return 1;
}
