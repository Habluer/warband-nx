/* GL trace format shared by the recorder (glrec.c, LD_PRELOAD on the x86 host) and the replayer (glplay.c,
 * x86 GL or the Switch). A trace is a stream of records: u16 opcode, then the arguments in order as fixed
 * 4/8-byte little-endian values, and blobs as u32 length + bytes. Object names and uniform/attribute locations
 * are the recorded values; the replayer maps them to its own. */
#pragma once
#include <stdint.h>

#define GLREC_MAGIC 0x31524c47u     /* "GLR1" */

enum {
    OP_BindTexture = 1, OP_BlendFunc, OP_Clear, OP_ClearColor, OP_CullFace, OP_DeleteTextures, OP_DepthFunc,
    OP_DepthMask, OP_Disable, OP_DrawArrays, OP_DrawElements, OP_Enable, OP_GenTextures, OP_PixelStorei,
    OP_Scissor, OP_TexEnvf, OP_TexImage1D, OP_TexImage2D, OP_TexParameterf, OP_TexParameteri, OP_Viewport,
    OP_ActiveTexture, OP_AttachShader, OP_BindAttribLocation, OP_BindBuffer, OP_BindFramebuffer,
    OP_BindRenderbuffer, OP_BlendEquation, OP_BufferData, OP_CompileShader, OP_CompressedTexImage2D,
    OP_CreateProgram, OP_CreateShader, OP_DeleteBuffers, OP_DeleteFramebuffers, OP_DeleteProgram,
    OP_DeleteRenderbuffers, OP_DeleteShader, OP_DisableVertexAttribArray, OP_EnableVertexAttribArray,
    OP_FramebufferRenderbuffer, OP_FramebufferTexture2D, OP_GenBuffers, OP_GenFramebuffers, OP_GenRenderbuffers,
    OP_GenerateMipmap, OP_GetAttribLocation, OP_GetUniformLocation, OP_LinkProgram, OP_RenderbufferStorage,
    OP_ShaderSource, OP_Uniform1f, OP_Uniform1i, OP_Uniform1iv, OP_Uniform4fv, OP_UniformMatrix4fv, OP_UseProgram,
    OP_VertexAttribPointer,
    OP_ClientArray,     /* u32 attrib, blob: client-memory vertex data for the next draw (from index 0) */
    OP_ClientIndices,   /* blob: client-memory indices for the next DrawElements */
    OP_Swap,            /* end of frame: u32 frame number */
    OP_Shot,            /* u32 frame: the replayer saves the back buffer before the next swap */
    OP_Count
};
