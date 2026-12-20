// Minimal libsteam_api replacement for offline profiling of Warband.
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
static uint64_t ret0(void) { return 0; }
static void *vt[512];
static struct { void **vt; } obj = { vt };
__attribute__((constructor)) static void init(void) { for (int i = 0; i < 512; i++) vt[i] = (void *)ret0; }
bool SteamAPI_Init(void) { fprintf(stderr, "[stub] SteamAPI_Init\n"); return true; }
bool SteamAPI_IsSteamRunning(void) { return true; }
bool SteamAPI_RestartAppIfNecessary(uint32_t a) { return false; }
void SteamAPI_RegisterCallback(void *c, int i) {}
void SteamAPI_UnregisterCallback(void *c) {}
void SteamAPI_RunCallbacks(void) {}
void SteamAPI_Shutdown(void) {}
void *SteamClient(void) { return &obj; }
void *SteamUser(void) { return &obj; }
void *SteamUserStats(void) { return &obj; }
void *SteamUtils(void) { return &obj; }
void *SteamGameServer(void) { return 0; }
bool SteamGameServer_Init(uint32_t a, uint16_t b, uint16_t c, uint16_t d, int e, const char *f) { return false; }
void SteamGameServer_RunCallbacks(void) {}
void SteamGameServer_Shutdown(void) {}
