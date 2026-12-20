/* x86 test build that routes pthread/dirent/open/clock... through the Switch ABI shims (runtime/nx/wn_nx_libc.c) */
#pragma once
#include "../nx/wn_platform.h"
/* keep the real sockets and stdio streams on the Linux host */
#undef WN_SYM_socket
#undef WN_SYM_connect
#undef WN_SYM_bind
#undef WN_SYM_listen
#undef WN_SYM_accept
#undef WN_SYM_send
#undef WN_SYM_recv
#undef WN_SYM_sendmsg
#undef WN_SYM_recvmsg
#undef WN_SYM_setsockopt
#undef WN_SYM_getsockname
#undef WN_SYM_select
#undef WN_SYM_getaddrinfo
#undef WN_SYM_freeaddrinfo
#undef WN_SYM_gethostbyname
#undef WN_SYM_gethostbyaddr
#undef WN_SYM_gethostname
#undef WN_SYM_inet_aton
#undef WN_SYM_inet_ntoa
#undef WN_SYM_inet_ntop
#undef WN_SYM_inet_pton
#undef WN_SYM_stdout
#undef WN_SYM_stdin
#ifndef WN_DKMOCK      /* MODE=nxdkmock keeps them: wn_dkmock_glue.c */
#undef WN_SYM_SDL_CreateWindow
#undef WN_SYM_SDL_DestroyWindow
#undef WN_SYM_SDL_GL_CreateContext
#undef WN_SYM_SDL_GL_DeleteContext
#undef WN_SYM_SDL_GL_MakeCurrent
#undef WN_SYM_SDL_GL_SetSwapInterval
#endif
#undef WN_SYM_SDL_GL_SwapWindow
#define WN_SYM_SDL_GL_SwapWindow "wnx_prof_swap"      /* cursor drawing and frame statistics */
