/* host stand-in for newlib's devoptab (pack_test.c): the members wn_nx_pack.c fills */
#pragma once
#include <reent.h>
#include <sys/types.h>
#include <sys/stat.h>
typedef struct {
    const char *name;
    size_t structSize;
    int (*open_r)(struct _reent *, void *, const char *, int, int);
    int (*close_r)(struct _reent *, void *);
    ssize_t (*read_r)(struct _reent *, void *, char *, size_t);
    off_t (*seek_r)(struct _reent *, void *, off_t, int);
    int (*fstat_r)(struct _reent *, void *, struct stat *);
} devoptab_t;
int AddDevice(const devoptab_t *);
