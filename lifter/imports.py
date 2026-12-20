"""Signatures of the imported functions (PLT).

spec = 'R:ARGS'   R: v void, i int/pointer (rax), I rax+rdx (16-byte struct), f float (xmm0), d double (xmm0)
                  ARGS: i int/pointer (next GPR, then guest stack), f float, d double (next xmm), '.' variadic tail
A name in SHIM is implemented by the runtime as wns_<name> (same C-level signature, or a wn_va* for '.');
everything else is called directly as the host symbol (with uint64_t/float/double prototypes, which is
ABI-compatible with the real prototype on x86-64 SysV and AArch64 AAPCS64)."""

SPEC = {
    # ---- libc: memory / strings
    'malloc': 'i:i', 'free': 'v:i', 'memalign': 'i:ii', 'memcmp': 'i:iii', 'memcpy': 'i:iii', 'memmove': 'i:iii',
    'memset': 'i:iii', 'strlen': 'i:i', 'strcmp': 'i:ii', 'strncmp': 'i:iii', 'strcasecmp': 'i:ii', 'strcpy': 'i:ii',
    'strncpy': 'i:iii', 'strcat': 'i:ii', 'strncat': 'i:iii', 'strchr': 'i:ii', 'strrchr': 'i:ii', 'strstr': 'i:ii',
    'strsep': 'i:ii', 'strtok': 'i:ii', 'strerror': 'i:i', 'strtod': 'd:ii', 'strtol': 'i:iii', 'strtoll': 'i:iii',
    'strtoul': 'i:iii', 'strtoull': 'i:iii', '__strcat_chk': 'i:iii', '__strcpy_chk': 'i:iii', '__strncat_chk': 'i:iiii',
    'isalnum': 'i:i', 'isalpha': 'i:i', 'isspace': 'i:i', 'isxdigit': 'i:i', 'tolower': 'i:i', 'getenv': 'i:i',
    # ---- stdio
    'fopen': 'i:ii', 'fclose': 'i:i', 'fread': 'i:iiii', 'fwrite': 'i:iiii', 'fseek': 'i:iii', 'ftell': 'i:i',
    'feof': 'i:i', 'ferror': 'i:i', 'fflush': 'i:i', 'fgetc': 'i:i', 'fgets': 'i:iii', 'fputc': 'i:ii', 'fputs': 'i:ii',
    '_IO_putc': 'i:ii', 'setbuf': 'v:ii', 'perror': 'v:i', 'remove': 'i:i', 'rename': 'i:ii',
    'snprintf': 'i:ii.', 'sscanf': 'i:ii.', 'fscanf': 'i:ii.', '__snprintf_chk': 'i:iiii.', '__sprintf_chk': 'i:iii.',
    '__fprintf_chk': 'i:ii.', '__printf_chk': 'i:i.', '__vsnprintf_chk': 'i:iiiiii', '__vsprintf_chk': 'i:iiiii',
    # ---- posix / fs / time
    'open': 'i:iii', 'close': 'i:i', 'read': 'i:iii', 'write': 'i:iii', 'lseek': 'i:iii', 'fsync': 'i:i',
    'fcntl': 'i:iii', 'ioctl': 'i:iii', 'mkdir': 'i:ii', 'rmdir': 'i:i', 'unlink': 'i:i', 'chdir': 'i:i',
    'opendir': 'i:i', 'readdir': 'i:i', 'closedir': 'i:i', '__xstat': 'i:iii', 'sysconf': 'i:i', 'prctl': 'i:iiiii',
    'tcgetattr': 'i:ii', 'tcsetattr': 'i:iii', 'time': 'i:i', 'clock': 'i:', 'gettimeofday': 'i:ii', 'difftime': 'd:ii',
    'nanosleep': 'i:ii', 'select': 'i:iiiii', '__fdelt_chk': 'i:i', '__errno_location': 'i:', 'exit': 'v:i',
    '__assert_fail': 'v:iiii', 'backtrace': 'i:ii', 'backtrace_symbols': 'i:ii', '__stack_chk_fail': 'v:',
    '__libc_start_main': 'i:iiiiiii', '__tls_get_addr': 'i:i', '__popcountdi2': 'i:i',
    # ---- network
    'accept': 'i:iii', 'bind': 'i:iii', 'connect': 'i:iii', 'listen': 'i:ii', 'socket': 'i:iii', 'send': 'i:iiii',
    'recv': 'i:iiii', 'sendmsg': 'i:iii', 'recvmsg': 'i:iii', 'setsockopt': 'i:iiiii', 'getsockname': 'i:iii',
    'getaddrinfo': 'i:iiii', 'freeaddrinfo': 'v:i', 'gethostbyname': 'i:i', 'gethostbyaddr': 'i:iii',
    'gethostname': 'i:ii', 'inet_aton': 'i:ii', 'inet_ntoa': 'i:i', 'inet_ntop': 'i:iiii', 'inet_pton': 'i:iii',
    # ---- math
    'acosf': 'f:f', 'asinf': 'f:f', 'atanf': 'f:f', 'atan2f': 'f:ff', '__atan2f_finite': 'f:ff', 'cbrtf': 'f:f',
    'ceilf': 'f:f', 'floorf': 'f:f', 'cosf': 'f:f', 'sinf': 'f:f', 'tanf': 'f:f', 'expf': 'f:f', 'logf': 'f:f',
    'powf': 'f:ff', '__powf_finite': 'f:ff', 'sqrtf': 'f:f', 'fmodf': 'f:ff', 'sincosf': 'v:fii',
    # ---- pthread
    'pthread_create': 'i:iiii', 'pthread_join': 'i:ii', 'pthread_self': 'i:', 'pthread_attr_init': 'i:i',
    'pthread_attr_destroy': 'i:i', 'pthread_attr_setdetachstate': 'i:ii', 'pthread_mutex_init': 'i:ii',
    'pthread_mutex_destroy': 'i:i', 'pthread_mutex_lock': 'i:i', 'pthread_mutex_trylock': 'i:i',
    'pthread_mutex_unlock': 'i:i', 'pthread_mutexattr_init': 'i:i', 'pthread_mutexattr_destroy': 'i:i',
    'pthread_mutexattr_settype': 'i:ii', 'pthread_cond_init': 'i:ii', 'pthread_cond_destroy': 'i:i',
    'pthread_cond_wait': 'i:ii', 'pthread_cond_timedwait': 'i:iii', 'pthread_cond_signal': 'i:i',
    'pthread_cond_broadcast': 'i:i', 'pthread_condattr_init': 'i:i', 'pthread_condattr_destroy': 'i:i',
    # ---- C++ runtime
    '__cxa_atexit': 'i:iii', '__cxa_begin_catch': 'i:i', '__cxa_end_catch': 'v:', '__cxa_rethrow': 'v:',
    '__cxa_guard_acquire': 'i:i', '__cxa_guard_release': 'v:i', '__cxa_guard_abort': 'v:i', '__cxa_pure_virtual': 'v:',
    '__cxa_throw_bad_array_new_length': 'v:', '_Unwind_Resume': 'v:i', '__gxx_personality_v0': 'i:iiiii',
    '_Znwm': 'i:i', '_Znam': 'i:i', '_ZdlPv': 'v:i', '_ZdaPv': 'v:i', '_ZnwmRKSt9nothrow_t': 'i:ii',
    '_ZdlPvRKSt9nothrow_t': 'v:ii',
    '_ZSt17__throw_bad_allocv': 'v:', '_ZSt19__throw_logic_errorPKc': 'v:i', '_ZSt20__throw_length_errorPKc': 'v:i',
    '_ZSt24__throw_out_of_range_fmtPKcz': 'v:i.',
    '_ZSt18_Rb_tree_decrementPSt18_Rb_tree_node_base': 'i:i', '_ZSt18_Rb_tree_incrementPSt18_Rb_tree_node_base': 'i:i',
    '_ZSt29_Rb_tree_insert_and_rebalancebPSt18_Rb_tree_node_baseS0_RS_': 'v:iiii',
    '_ZNSt8__detail15_List_node_base7_M_hookEPS0_': 'v:ii', '_ZNSt8__detail15_List_node_base9_M_unhookEv': 'v:i',
    '_ZNSt8ios_base4InitC1Ev': 'v:i', '_ZNSt8ios_base4InitD1Ev': 'v:i', '_ZNSt8ios_baseC2Ev': 'v:i',
    '_ZNSt8ios_baseD2Ev': 'v:i', '_ZNSt6localeD1Ev': 'v:i',
    '_ZNSt9basic_iosIcSt11char_traitsIcEE4initEPSt15basic_streambufIcS1_E': 'v:ii',
    '_ZNSt9basic_iosIcSt11char_traitsIcEE5clearESt12_Ios_Iostate': 'v:ii',
    '_ZNSi4readEPcl': 'i:iii', '_ZNSi5seekgElSt12_Ios_Seekdir': 'i:iii', '_ZNSi5tellgEv': 'I:i',
    '_ZNKSt12__basic_fileIcE7is_openEv': 'i:i', '_ZNSt12__basic_fileIcED1Ev': 'v:i',
    '_ZNSt13basic_filebufIcSt11char_traitsIcEE4openEPKcSt13_Ios_Openmode': 'i:iii',
    '_ZNSt13basic_filebufIcSt11char_traitsIcEE5closeEv': 'i:i',
    '_ZNSt13basic_filebufIcSt11char_traitsIcEEC1Ev': 'v:i', '_ZNSt13basic_filebufIcSt11char_traitsIcEED1Ev': 'v:i',
    '_ZNSt14basic_ifstreamIcSt11char_traitsIcEED1Ev': 'v:i',
    '_ZNKSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE4findEcm': 'i:iii',
    '_ZNKSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE7compareERKS4_': 'i:ii',
    '_ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE4swapERS4_': 'v:ii',
    '_ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE9_M_createERmm': 'i:iii',
    '_ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEE9_M_mutateEmmPKcm': 'v:iiiii',
    '_ZNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEED1Ev': 'v:i',
    # ---- curl
    'curl_easy_init': 'i:', 'curl_easy_cleanup': 'v:i', 'curl_easy_perform': 'i:i', 'curl_easy_setopt': 'i:iii',
    # ---- GL / GLEW
    'glBindTexture': 'v:ii', 'glBlendFunc': 'v:ii', 'glClear': 'v:i', 'glClearColor': 'v:ffff', 'glCullFace': 'v:i',
    'glDeleteTextures': 'v:ii', 'glDepthFunc': 'v:i', 'glDepthMask': 'v:i', 'glDisable': 'v:i', 'glEnable': 'v:i',
    'glDrawArrays': 'v:iii', 'glDrawElements': 'v:iiii', 'glGenTextures': 'v:ii', 'glGetFloatv': 'v:ii',
    'glGetIntegerv': 'v:ii', 'glPixelStorei': 'v:ii', 'glScissor': 'v:iiii', 'glTexEnvf': 'v:iif',
    'glTexImage1D': 'v:iiiiiiii', 'glTexImage2D': 'v:iiiiiiiii', 'glTexParameterf': 'v:iif', 'glTexParameteri': 'v:iii',
    'glViewport': 'v:iiii', 'glewInit': 'i:', 'glewGetErrorString': 'i:i',
    # ---- SDL2
    'SDL_AtomicAdd': 'i:ii', 'SDL_AtomicGet': 'i:i', 'SDL_AtomicSet': 'i:ii', 'SDL_CreateWindow': 'i:iiiiii',
    'SDL_DestroyWindow': 'v:i', 'SDL_GetBasePath': 'i:', 'SDL_GetDisplayBounds': 'i:ii', 'SDL_GetError': 'i:',
    'SDL_GetKeyboardState': 'i:i', 'SDL_GetMouseState': 'i:ii', 'SDL_GetPerformanceCounter': 'i:',
    'SDL_GetPerformanceFrequency': 'i:', 'SDL_GetRelativeMouseState': 'i:ii', 'SDL_GetTicks': 'i:',
    'SDL_GL_CreateContext': 'i:i', 'SDL_GL_DeleteContext': 'v:i', 'SDL_GL_MakeCurrent': 'i:ii',
    'SDL_GL_SetAttribute': 'i:ii', 'SDL_GL_SetSwapInterval': 'i:i', 'SDL_GL_SwapWindow': 'v:i', 'SDL_Init': 'i:i',
    'SDL_PollEvent': 'i:i', 'SDL_Quit': 'v:', 'SDL_SetRelativeMouseMode': 'i:i', 'SDL_ShowCursor': 'i:i',
    # ---- Steam (stubbed library on the PC, shimmed on Switch)
    'SteamAPI_Init': 'i:', 'SteamAPI_IsSteamRunning': 'i:', 'SteamAPI_RegisterCallback': 'v:ii',
    'SteamAPI_RestartAppIfNecessary': 'i:i', 'SteamAPI_RunCallbacks': 'v:', 'SteamAPI_Shutdown': 'v:',
    'SteamAPI_UnregisterCallback': 'v:i', 'SteamClient': 'i:', 'SteamGameServer': 'i:', 'SteamGameServer_Init': 'i:iiiiii',
    'SteamGameServer_RunCallbacks': 'v:', 'SteamGameServer_Shutdown': 'v:', 'SteamUser': 'i:', 'SteamUserStats': 'i:',
    'SteamUtils': 'i:',
    # ---- FMOD Ex (C++ API, `this` first)
    'FMOD_System_Create': 'i:i',
    '_ZN4FMOD5Sound11getDefaultsEPfS1_S1_Pi': 'i:iiiii', '_ZN4FMOD5Sound11setDefaultsEfffi': 'i:ifffi',
    '_ZN4FMOD5Sound12getOpenStateEP14FMOD_OPENSTATEPjPbS4_': 'i:iiiii', '_ZN4FMOD5Sound19set3DMinMaxDistanceEff': 'i:iff',
    '_ZN4FMOD5Sound7releaseEv': 'i:i', '_ZN4FMOD5Sound9getLengthEPjj': 'i:iii',
    '_ZN4FMOD6System10getChannelEiPPNS_7ChannelE': 'i:iii',
    '_ZN4FMOD6System11createSoundEPKcjP22FMOD_CREATESOUNDEXINFOPPNS_5SoundE': 'i:iiiii',
    '_ZN4FMOD6System12createStreamEPKcjP22FMOD_CREATESOUNDEXINFOPPNS_5SoundE': 'i:iiiii',
    '_ZN4FMOD6System13getDriverCapsEiPjPiP16FMOD_SPEAKERMODE': 'i:iiiii',
    '_ZN4FMOD6System13getDriverInfoEiPciP9FMOD_GUID': 'i:iiiii', '_ZN4FMOD6System13getNumDriversEPi': 'i:ii',
    '_ZN4FMOD6System13set3DSettingsEfff': 'i:ifff', '_ZN4FMOD6System14setSpeakerModeE16FMOD_SPEAKERMODE': 'i:ii',
    '_ZN4FMOD6System16setDSPBufferSizeEji': 'i:iii',
    '_ZN4FMOD6System17setSoftwareFormatEi17FMOD_SOUND_FORMATii18FMOD_DSP_RESAMPLER': 'i:iiiiii',
    '_ZN4FMOD6System18getChannelsPlayingEPi': 'i:ii', '_ZN4FMOD6System19setHardwareChannelsEi': 'i:ii',
    '_ZN4FMOD6System23set3DListenerAttributesEiPK11FMOD_VECTORS3_S3_S3_': 'i:iiiiii',
    '_ZN4FMOD6System4initEijPv': 'i:iiii', '_ZN4FMOD6System5closeEv': 'i:i', '_ZN4FMOD6System6updateEv': 'i:i',
    '_ZN4FMOD6System9playSoundE17FMOD_CHANNELINDEXPNS_5SoundEbPPNS_7ChannelE': 'i:iiiii',
    '_ZN4FMOD6System9setOutputE15FMOD_OUTPUTTYPE': 'i:ii',
    '_ZN4FMOD7Channel11getPositionEPjj': 'i:iii', '_ZN4FMOD7Channel11getUserDataEPPv': 'i:ii',
    '_ZN4FMOD7Channel11setCallbackEPF11FMOD_RESULTP12FMOD_CHANNEL25FMOD_CHANNEL_CALLBACKTYPEPvS5_E': 'i:ii',
    '_ZN4FMOD7Channel11setPositionEjj': 'i:iii', '_ZN4FMOD7Channel11setPriorityEi': 'i:ii',
    '_ZN4FMOD7Channel11setUserDataEPv': 'i:ii', '_ZN4FMOD7Channel12setFrequencyEf': 'i:if',
    '_ZN4FMOD7Channel15set3DAttributesEPK11FMOD_VECTORS3_': 'i:iii', '_ZN4FMOD7Channel4stopEv': 'i:i',
    '_ZN4FMOD7Channel7getModeEPj': 'i:ii', '_ZN4FMOD7Channel7setModeEj': 'i:ii', '_ZN4FMOD7Channel8getIndexEPi': 'i:ii',
    '_ZN4FMOD7Channel9getVolumeEPf': 'i:ii', '_ZN4FMOD7Channel9isPlayingEPb': 'i:ii',
    '_ZN4FMOD7Channel9setPausedEb': 'i:ii', '_ZN4FMOD7Channel9setVolumeEf': 'i:if',
}

# implemented by the runtime (wns_<name>)
SHIM = {
    'snprintf', 'sscanf', 'fscanf', '__snprintf_chk', '__sprintf_chk', '__fprintf_chk', '__printf_chk',
    '__vsnprintf_chk', '__vsprintf_chk', '_ZSt24__throw_out_of_range_fmtPKcz',
    '__libc_start_main', '__stack_chk_fail', '__tls_get_addr', '__popcountdi2', '__xstat', '__fdelt_chk',
    '__atan2f_finite', '__powf_finite', '_IO_putc', 'backtrace', 'backtrace_symbols',
    'pthread_create', '__cxa_atexit', '__cxa_begin_catch', '__cxa_end_catch', '__cxa_rethrow', '_Unwind_Resume',
    '__cxa_pure_virtual', '__gxx_personality_v0', 'curl_easy_setopt', 'exit', 'SDL_GetBasePath',
    '_ZN4FMOD7Channel11setCallbackEPF11FMOD_RESULTP12FMOD_CHANNEL25FMOD_CHANNEL_CALLBACKTYPEPvS5_E',
}

INT_ARGS = ['rdi', 'rsi', 'rdx', 'rcx', 'r8', 'r9']


def parse(name):
    s = SPEC.get(name)
    if s is None:
        raise KeyError(f'no import spec for {name}')
    ret, args = s.split(':')
    var = args.endswith('.')
    return ret, args.rstrip('.'), var


def arg_regs(name):
    """registers read by a call to this import (bitmask over decode.REGBIT) and stack args count"""
    ret, args, var = parse(name)
    ni = nf = 0
    regs = []
    stack = 0
    for c in args:
        if c == 'i':
            if ni < 6:
                regs.append(INT_ARGS[ni])
            else:
                stack += 1
            ni += 1
        else:
            regs.append(f'xmm{nf}')
            nf += 1
    if var:   # variadic: everything may be an argument
        regs = INT_ARGS + [f'xmm{i}' for i in range(8)] + ['rax']
    return regs, stack

# GLEW function-pointer variables (R_X86_64_COPY): `call *__glewX` is lifted as a typed native call
GLEW = {
    'BindBuffer': 'v:ii', 'GenRenderbuffers': 'v:ii', 'BufferData': 'v:iiii', 'DeleteRenderbuffers': 'v:ii',
    'GetShaderiv': 'v:iii', 'DisableVertexAttribArray': 'v:i', 'FramebufferTexture2D': 'v:iiiii', 'Uniform1f': 'v:if',
    'GenFramebuffers': 'v:ii', 'DeleteProgram': 'v:i', 'ShaderSource': 'v:iiii', 'DeleteFramebuffers': 'v:ii',
    'DeleteShader': 'v:i', 'FramebufferRenderbuffer': 'v:iiii', 'GetAttribLocation': 'i:ii',
    'CompressedTexImage2D': 'v:iiiiiiii', 'BindAttribLocation': 'v:iii', 'BlendEquation': 'v:i',
    'VertexAttribPointer': 'v:iiiiii', 'UseProgram': 'v:i', 'BindFramebuffer': 'v:ii', 'RenderbufferStorage': 'v:iiii',
    'GetUniformLocation': 'i:ii', 'GetProgramiv': 'v:iii', 'GetShaderInfoLog': 'v:iiii', 'GenBuffers': 'v:ii',
    'UniformMatrix4fv': 'v:iiii', 'GenerateMipmap': 'v:i', 'CreateProgram': 'i:', 'BindRenderbuffer': 'v:ii',
    'DeleteBuffers': 'v:ii', 'CompileShader': 'v:i', 'Uniform1i': 'v:ii', 'AttachShader': 'v:ii',
    'GetProgramInfoLog': 'v:iiii', 'LinkProgram': 'v:i', 'Uniform4fv': 'v:iii', 'EnableVertexAttribArray': 'v:i',
    'Uniform1iv': 'v:iii', 'CreateShader': 'i:i', 'ActiveTexture': 'v:i',
}
for _k, _v in GLEW.items():
    SPEC['__glew' + _k] = _v
