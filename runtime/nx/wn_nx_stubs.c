/* Stubs for libraries the Switch port does not have (yet): Steam, curl, sockets. */
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <errno.h>

/* FMOD Ex: runtime/nx/wn_fmod.c */

/* ---------------------------------------------------------------- Steam (offline) */
static uint64_t ret0(void) { return 0; }
static void *svt[512];
static struct { void **vt; } sobj = { svt };
__attribute__((constructor)) static void steam_init(void) { for (int i = 0; i < 512; i++) svt[i] = (void *)ret0; }
bool SteamAPI_Init(void) { return true; }
bool SteamAPI_IsSteamRunning(void) { return true; }
bool SteamAPI_RestartAppIfNecessary(uint32_t a) { (void)a; return false; }
void SteamAPI_RegisterCallback(void *c, int i) { (void)c; (void)i; }
void SteamAPI_UnregisterCallback(void *c) { (void)c; }
void SteamAPI_RunCallbacks(void) {}
void SteamAPI_Shutdown(void) {}
void *SteamClient(void) { return &sobj; }
void *SteamUser(void) { return &sobj; }
void *SteamUserStats(void) { return &sobj; }
void *SteamUtils(void) { return &sobj; }
void *SteamGameServer(void) { return 0; }
bool SteamGameServer_Init(uint32_t a, uint16_t b, uint16_t c, uint16_t d, int e, const char *f) { (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; return false; }
void SteamGameServer_RunCallbacks(void) {}
void SteamGameServer_Shutdown(void) {}

/* ---------------------------------------------------------------- curl (no network) */
void *curl_easy_init(void) { return NULL; }
void curl_easy_cleanup(void *h) { (void)h; }
int curl_easy_perform(void *h) { (void)h; return 7; /* CURLE_COULDNT_CONNECT */ }
uint64_t wns_curl_easy_setopt(uint64_t h, uint64_t o, uint64_t v) { (void)h; (void)o; (void)v; return 0; }

/* ---------------------------------------------------------------- sockets (no network) */
#define NOSOCK { errno = ENOSYS; return -1; }
int wnx_socket(int a, int b, int c) { (void)a; (void)b; (void)c; NOSOCK }
int wnx_connect(int a, const void *b, unsigned c) { (void)a; (void)b; (void)c; NOSOCK }
int wnx_bind(int a, const void *b, unsigned c) { (void)a; (void)b; (void)c; NOSOCK }
int wnx_listen(int a, int b) { (void)a; (void)b; NOSOCK }
int wnx_accept(int a, void *b, void *c) { (void)a; (void)b; (void)c; NOSOCK }
long wnx_send(int a, const void *b, size_t c, int d) { (void)a; (void)b; (void)c; (void)d; NOSOCK }
long wnx_recv(int a, void *b, size_t c, int d) { (void)a; (void)b; (void)c; (void)d; NOSOCK }
long wnx_sendmsg(int a, const void *b, int c) { (void)a; (void)b; (void)c; NOSOCK }
long wnx_recvmsg(int a, void *b, int c) { (void)a; (void)b; (void)c; NOSOCK }
int wnx_setsockopt(int a, int b, int c, const void *d, unsigned e) { (void)a; (void)b; (void)c; (void)d; (void)e; NOSOCK }
int wnx_getsockname(int a, void *b, void *c) { (void)a; (void)b; (void)c; NOSOCK }
int wnx_select(int n, void *a, void *b, void *c, void *t) { (void)n; (void)a; (void)b; (void)c; (void)t; NOSOCK }
int wnx_getaddrinfo(const char *a, const char *b, const void *c, void **d) { (void)a; (void)b; (void)c; (void)d; return -2; }
void wnx_freeaddrinfo(void *a) { (void)a; }
void *wnx_gethostbyname(const char *a) { (void)a; return NULL; }
void *wnx_gethostbyaddr(const void *a, unsigned b, int c) { (void)a; (void)b; (void)c; return NULL; }
int wnx_gethostname(char *n, size_t l) { if (l) snprintf(n, l, "switch"); return 0; }
int wnx_inet_aton(const char *a, void *b) { (void)a; (void)b; return 0; }
char *wnx_inet_ntoa(uint32_t a) { (void)a; return (char *)"0.0.0.0"; }
const char *wnx_inet_ntop(int a, const void *b, char *c, unsigned d) { (void)a; (void)b; if (d) c[0] = 0; return c; }
int wnx_inet_pton(int a, const char *b, void *c) { (void)a; (void)b; (void)c; return 0; }
