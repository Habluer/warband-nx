/* fcache_test <dir>...: runtime/nx/wn_nx_filecache.c on Linux against plain reads. Every .dds/.brf under the
 * directories is opened through the cache three times (taken in at the second, from memory at the third) and read the way the game reads
 * (header, the rest in one read, a read at EOF), with seeks; every byte is compared with pread on its own fd.
 * More than the cache's budget is read, so eviction is exercised too. */
#define _GNU_SOURCE
#include <dirent.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "../../runtime/nx/wn_nx_filecache.h"

static ssize_t r_read(void *c, int fd, void *b, size_t n) { (void)c; return read(fd, b, n); }
static off_t r_lseek(void *c, int fd, off_t o, int w) { (void)c; return lseek(fd, o, w); }
static int r_fstat(void *c, int fd, struct stat *st) { (void)c; return fstat(fd, st); }

static ssize_t c_read(int fd, void *b, size_t n) { ssize_t r; return fc_read(fd, b, n, &r) ? r : read(fd, b, n); }
static off_t c_lseek(int fd, off_t o, int w) { off_t r; return fc_lseek(fd, o, w, &r) ? r : lseek(fd, o, w); }
static int c_open(const char *p) { int fd = open(p, O_RDONLY); fc_opened(NULL, p, O_RDONLY, fd); return fd; }
static void c_close(int fd) { fc_closed(fd); close(fd); }

static long files, bytes, bad;
static void check(const char *p) {
    int ref = open(p, O_RDONLY);
    off_t size = lseek(ref, 0, SEEK_END);
    uint8_t *want = malloc((size_t)size + 1), *got = malloc((size_t)size + 4096);
    if (pread(ref, want, (size_t)size, 0) != size) { close(ref); free(want); free(got); return; }
    close(ref);
    for (int pass = 0; pass < 3; pass++) {
        int fd = c_open(p);
        size_t h = size < 128 ? (size_t)size : 128, o = 0;
        ssize_t k = c_read(fd, got, h); o += k > 0 ? (size_t)k : 0;
        if (c_lseek(fd, 0, SEEK_CUR) != (off_t)o) bad++;
        k = c_read(fd, got + o, (size_t)size - o + 4096); o += k > 0 ? (size_t)k : 0;
        if (c_read(fd, got + o, 16) != 0) bad++;
        if (o != (size_t)size || memcmp(got, want, (size_t)size)) { bad++; fprintf(stderr, "MISMATCH %s pass %d\n", p, pass); }
        if (size > 64) {      /* a seek back into the middle and a short read */
            c_lseek(fd, size / 2, SEEK_SET);
            uint8_t t[32];
            if (c_read(fd, t, 32) != 32 || memcmp(t, want + size / 2, 32)) { bad++; fprintf(stderr, "SEEK MISMATCH %s\n", p); }
            if (c_lseek(fd, -16, SEEK_END) != size - 16) bad++;
        }
        c_close(fd);
    }
    files++; bytes += size;
    free(want); free(got);
}
static void walk(const char *d) {
    DIR *dir = opendir(d);
    struct dirent *e;
    while (dir && (e = readdir(dir))) {
        if (e->d_name[0] == '.') continue;
        char p[1024];
        snprintf(p, sizeof p, "%s/%s", d, e->d_name);
        if (e->d_type == DT_DIR) walk(p);
        else check(p);
    }
    if (dir) closedir(dir);
}
int main(int argc, char **argv) {
    fc_real r = {r_read, r_lseek, r_fstat};
    fc_init(&r);
    for (int i = 1; i < argc; i++) walk(argv[i]);
    unsigned long h, m; size_t b;
    fc_stats(&h, &m, &b);
    printf("%ld files, %ld MB, %ld bad; cache: %lu hits, %lu reads from disk, %zu MB kept\n", files, bytes >> 20, bad, h, m, b >> 20);
    return bad != 0;
}
