/* GL on deko3d (wn_dkgl.c) */
#pragma once
int dkgl_init(void *native_window, int w, int h, const char *shader_dir);
void dkgl_swap(void);
void dkgl_set_swap_interval(int n);
void *dkgl_get_proc(const char *name);     /* "glXxx" -> the deko3d implementation, NULL if not provided */
void dkgl_set_cursor(int x, int y, int show);   /* window coordinates, top-left origin */
void dkgl_gpu_stats(double *avg_ms, double *max_ms, unsigned *frames);   /* GPU time per frame since the last call */
void dkgl_shutdown(void);   /* GPU idle, everything destroyed (call before the process exits) */
void dkgl_request_msaa(int n);      /* before dkgl_init: 4 = MSAA 4x (dkgl.cfg msaa= overrides) */
