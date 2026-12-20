#!/usr/bin/env python3
"""water_debug.py <glsl dir> <out dir> key...: debug variants of the water fragment shaders (GLSL 4.50 from
glsl2dk.py), shown in the game one after another (runtime/nx/dkgl: variant N of every program that has them; the
deko3d build steps through them with both stick clicks). Writes <out>/glsl/<key>.vN.frag, compiles them with uam
to <out>/var/<key>.vN.fsh.dksh, and <out>/var/variants.txt. A source smoothed by glsl2dk --water-smooth is first
turned back into the game's shader."""
import os, re, subprocess, sys

def unsmooth(f):
    f = f.replace('wn_env4 (env_texture, ', 'texture (env_texture, ')
    f = re.sub(r'\(0\.1 \* (normal_\d+)\.xy\)', r'(0.25 * \1.xy)', f)
    return re.sub(r'\(0\.2 \* (normal_\d+)\.xy\)', r'(0.5 * \1.xy)', f)

def variants(f):
    n = re.search(r'\b(normal_\d+)\.xy = ', f).group(1)
    fin = re.search(r'wn_FragColor = (\w+);', f).group(1)
    env = re.search(r'(\w+) = texture \(env_texture, ([^;]+)\);', f)
    ev, ea = env.group(1), env.group(2)
    def show(expr):
        return f.replace('wn_FragColor = %s;' % fin, 'wn_FragColor = %s;' % expr)
    fres = '(0.0204 + 0.9796 * pow(1.0 - clamp(dot(normalize(CameraDir), %s), 0.0, 1.0), 5.0))' % n
    return [
        ('reflection (the 256x256 target, as sampled)', show('vec4(texture(env_texture, %s).xyz, 1.0)' % ea)),
        ('waterbump .w .y (the ripple texture)', show('vec4(texture(normal_texture, Tex0).w, texture(normal_texture, Tex0).y, 0.0, 1.0)')),
        ('normal * 0.5 + 0.5', show('vec4(%s * 0.5 + 0.5, 1.0)' % n)),
        ('the water without the reflection', f.replace(env.group(0), '%s = vec4(0.0);' % ev)),
        ('fresnel (reflection weight)', show('vec4(vec3(%s), 1.0)' % fres)),
        ('alpha (depth soft edges)', show('vec4(vec3(%s.w), 1.0)' % fin)),
        ('reflection at mip level 0 (textureLod)', f.replace(env.group(0), '%s = textureLod (env_texture, %s, 0.0);' % (ev, ea))),
        ('reflection without the ripple shift', re.sub(r'\((0\.25|0\.5) \* %s\.xy\)' % n, r'(0.0 * %s.xy)' % n, f)),
    ]

def main():
    src, out = sys.argv[1], sys.argv[2]
    keys = sys.argv[3:]
    os.makedirs(out + '/glsl', exist_ok=True); os.makedirs(out + '/var', exist_ok=True)
    jobs, nmax = [], 0
    for k in keys:
        f = unsmooth(open('%s/%s.frag' % (src, k)).read())
        open('%s/glsl/%s.frag' % (out, k), 'w').write(f)
        vs = variants(f)
        nmax = max(nmax, len(vs))
        for i, (name, v) in enumerate(vs, 1):
            print('  %s v%d: %s' % (k, i, name))
            open('%s/glsl/%s.v%d.frag' % (out, k, i), 'w').write(v)
            jobs.append('%s.v%d' % (k, i))
        jobs.append(k)     # the game's shader itself (check: must equal the one in the pack)
    script = ''.join('/u/uam -s frag -o /o/var/%s.fsh.dksh /o/glsl/%s.frag || echo FAIL %s\n' % (j, j, j) for j in jobs)
    open(out + '/compile.sh', 'w').write(script)
    r = subprocess.run(['docker', 'run', '--rm', '-u', '%d:%d' % (os.getuid(), os.getgid()), '-v', '%s:/o' % os.path.abspath(out),
                        '-v', '%s:/u' % os.environ['WN_UAM'], 'uam-build', 'sh', '/o/compile.sh'], capture_output=True, text=True)
    print(r.stdout + r.stderr)
    open(out + '/var/variants.txt', 'w').write('%d\n%s\n' % (nmax, '\n'.join(keys)))

main()
