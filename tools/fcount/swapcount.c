/* LD_PRELOAD: count SDL_GL_SwapWindow calls; the count is in /tmp/swapcount.<pid> (updated every frame) */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdio.h>
#include <unistd.h>
static unsigned long n;
void SDL_GL_SwapWindow(void *w) {
    static void (*r)(void *);
    if (!r) r = dlsym(RTLD_NEXT, "SDL_GL_SwapWindow");
    r(w);
    if (++n % 10 == 0) { char p[64]; snprintf(p, sizeof p, "/tmp/swapcount.%d", getpid()); FILE *f = fopen(p, "w"); if (f) { fprintf(f, "%lu\n", n); fclose(f); } }
}
