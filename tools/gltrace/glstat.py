#!/usr/bin/env python3
"""GL trace statistics: calls and bytes per frame for each function over a frame range.
usage: glstat.py <trace.glr> <first frame> <end frame>"""
import struct, sys, collections
# opcode argument layouts: list of 'u','i','f','q','b'(blob) ; ShaderSource special
L={}
NAMES="BindTexture BlendFunc Clear ClearColor CullFace DeleteTextures DepthFunc DepthMask Disable DrawArrays DrawElements Enable GenTextures PixelStorei Scissor TexEnvf TexImage1D TexImage2D TexParameterf TexParameteri Viewport ActiveTexture AttachShader BindAttribLocation BindBuffer BindFramebuffer BindRenderbuffer BlendEquation BufferData CompileShader CompressedTexImage2D CreateProgram CreateShader DeleteBuffers DeleteFramebuffers DeleteProgram DeleteRenderbuffers DeleteShader DisableVertexAttribArray EnableVertexAttribArray FramebufferRenderbuffer FramebufferTexture2D GenBuffers GenFramebuffers GenRenderbuffers GenerateMipmap GetAttribLocation GetUniformLocation LinkProgram RenderbufferStorage ShaderSource Uniform1f Uniform1i Uniform1iv Uniform4fv UniformMatrix4fv UseProgram VertexAttribPointer ClientArray ClientIndices Swap Shot".split()
SIG=dict(BindTexture="uu",BlendFunc="uu",Clear="u",ClearColor="ffff",CullFace="u",DeleteTextures="b",DepthFunc="u",DepthMask="u",Disable="u",DrawArrays="uii",DrawElements="uiuq",Enable="u",GenTextures="b",PixelStorei="ui",Scissor="iiii",TexEnvf="uuf",TexImage1D="uiiiiuub",TexImage2D="uiiiiiuub",TexParameterf="uuf",TexParameteri="uui",Viewport="iiii",ActiveTexture="u",AttachShader="uu",BindAttribLocation="uub",BindBuffer="uu",BindFramebuffer="uu",BindRenderbuffer="uu",BlendEquation="u",BufferData="uqbu",CompileShader="u",CompressedTexImage2D="uiuiiib",CreateProgram="u",CreateShader="uu",DeleteBuffers="b",DeleteFramebuffers="b",DeleteProgram="u",DeleteRenderbuffers="b",DeleteShader="u",DisableVertexAttribArray="u",EnableVertexAttribArray="u",FramebufferRenderbuffer="uuuu",FramebufferTexture2D="uuuui",GenBuffers="b",GenFramebuffers="b",GenRenderbuffers="b",GenerateMipmap="u",GetAttribLocation="ubi",GetUniformLocation="ubi",LinkProgram="u",RenderbufferStorage="uuii",ShaderSource="S",Uniform1f="if",Uniform1i="ii",Uniform1iv="ib",Uniform4fv="ib",UniformMatrix4fv="iub",UseProgram="u",VertexAttribPointer="uiuuiq",ClientArray="ub",ClientIndices="b",Swap="u",Shot="u")

def main():
    f=open(sys.argv[1],'rb')    ; d=f.read(); p=4; frame=0
    lo,hi=int(sys.argv[2]),int(sys.argv[3])
    cnt=collections.Counter(); byt=collections.Counter(); ver=[]
    while p<len(d):
        o=struct.unpack_from('<H',d,p)[0]; p+=2; n=NAMES[o-1]; s=SIG[n]; bl=0
        if s=='S':
            p+=4; k=struct.unpack_from('<I',d,p)[0]; p+=4
            for _ in range(k): l=struct.unpack_from('<I',d,p)[0]; p+=4+l; bl+=l
        else:
            for c in s:
                if c=='q': p+=8
                elif c=='b': l=struct.unpack_from('<I',d,p)[0]; p+=4+l; bl+=l
                else: p+=4
        if lo<=frame<hi: cnt[n]+=1; byt[n]+=bl
        if n=='Swap': frame+=1
    nf=hi-lo
    for n,c in cnt.most_common(30): print("%-24s %8.1f/frame %10.0f bytes/frame"%(n,c/nf,byt[n]/nf))


if __name__ == "__main__":
    main()
