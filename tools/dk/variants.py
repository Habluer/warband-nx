#!/usr/bin/env python3
"""variants.py <dkshaders dir> <out dir> key...: debug variants of the fragment shaders of the given programs, for
finding where a shader's result on the console departs from host GL. Variant N replaces the final colour with
one intermediate value (VARIANTS below; magenta when the shader has no such input). Writes
<out>/glsl/<key>.vN.frag, compiles them with uam to <out>/<key>.vN.fsh.dksh, and <out>/variants.txt."""
import os, re, subprocess, sys

VARIANTS = [
    ('vertex colour', 'vec4(VertexColor.xyz, 1.0)', ['VertexColor']),
    ('diffuse texture', 'texture(diffuse_texture, Tex0)', ['diffuse_texture', 'Tex0']),
    ('normal texture', 'texture(normal_texture, Tex0)', ['normal_texture', 'Tex0']),
    ('specular texture', 'texture(specular_texture, Tex0)', ['specular_texture', 'Tex0']),
    ('sun direction', 'vec4(SunLightDir * 0.5 + 0.5, 1.0)', ['SunLightDir']),
    ('view direction', 'vec4(ViewDir * 0.5 + 0.5, 1.0)', ['ViewDir']),
    ('sky direction', 'vec4(SkyLightDir * 0.5 + 0.5, 1.0)', ['SkyLightDir']),
    ('fog', 'vec4(vec3(Fog), 1.0)', ['Fog']),
    ('texture coordinates', 'vec4(fract(Tex0), 0.0, 1.0)', ['Tex0']),
    ('shadow coordinates', 'vec4(fract(ShadowTexCoord.xyz), 1.0)', ['ShadowTexCoord']),
    ('vertex lighting', 'vec4(VertexLighting, 1.0)', ['VertexLighting']),
    ('second diffuse texture', 'texture(diffuse_texture_2, Tex0)', ['diffuse_texture_2', 'Tex0']),
    # 13..: lighting sums of the optimised shaders (local names as glsl-optimizer made them) and the uniforms
    ('total light / 2', 'vec4(clamp(total_light_2.xyz * 0.5, 0.0, 1.0), 1.0)', ['total_light_2']),
    ('texture colour (linear)', 'vec4(tex_col_1.xyz, 1.0)', ['tex_col_1']),
    ('specular', 'vec4(clamp(fSpecular_9.xyz, 0.0, 1.0), 1.0)', ['fSpecular_9']),
    ('specular colour', 'vec4(clamp(specColor_8.xyz, 0.0, 1.0), 1.0)', ['specColor_8']),
    ('sun colour / 2', 'vec4(vSunColor.xyz * 0.5, 1.0)', ['vSunColor']),
    ('ambient * 4', 'vec4(vAmbientColor.xyz * 4.0, 1.0)', ['vAmbientColor']),
    ('ground ambient', 'vec4(vGroundAmbientColor.xyz, 1.0)', ['vGroundAmbientColor']),
    ('sky light * 4', 'vec4(vSkyLightColor.xyz * 4.0, 1.0)', ['vSkyLightColor']),
    ('output gamma', 'vec4(output_gamma_inv.xyz, 1.0)', ['output_gamma_inv']),
    ('material colour', 'vec4(vMaterialColor.xyz, 1.0)', ['vMaterialColor']),
    ('spec_coef/4, power/64, alpha test', 'vec4(spec_coef * 0.25, fMaterialPower / 64.0, alpha_test_val, 1.0)', ['spec_coef', 'fMaterialPower', 'alpha_test_val']),
    ('point light direction', 'vec4(PointLightDir.xyz * 0.5 + 0.5, 1.0)', ['PointLightDir']),
    ('light diffuse [0]', 'vec4(clamp(vLightDiffuse[0].xyz, 0.0, 1.0), 1.0)', ['vLightDiffuse']),
    ('specular colour uniform / 10', 'vec4(vSpecularColor.xyz * 0.1, 1.0)', ['vSpecularColor']),
    ('fog colour', 'vec4(vFogColor.xyz, 1.0)', ['vFogColor']),
    # 28..31: the shadow lookup (shared_ps.glsl GetSunAmount): what is read from the map, how it compares, where in
    # the texel the coordinates fall, the coordinates themselves
    ('shadow map sample', 'vec4(vec3(texture(shadowmap_texture, ShadowTexCoord.xy).x), 1.0)', ['shadowmap_texture', 'ShadowTexCoord']),
    ('shadow depth - map, x1000 + 0.5', 'vec4(vec3(clamp((ShadowTexCoord.z - texture(shadowmap_texture, ShadowTexCoord.xy).x) * 1000.0 + 0.5, 0.0, 1.0)), 1.0)',
     ['shadowmap_texture', 'ShadowTexCoord']),
    ('shadow texel fraction', 'vec4(fract(ShadowTexCoord.xy * fShadowMapSize), 0.0, 1.0)', ['ShadowTexCoord', 'fShadowMapSize']),
    ('shadow coordinates xy * 64', 'vec4(fract(ShadowTexCoord.xy * 64.0), 0.0, 1.0)', ['ShadowTexCoord']),
    ('sun amount (the shadow result, 0 shadow .. 1 lit)', 'vec4(vec3({SUN}), 1.0)', ['{SUN}']),     # {SUN}: its local name per shader
]

# 33..36: the whole shader, rewritten where the console's compiler (uam 1.1.0) may go wrong: on the host each must
# render exactly as the original; on the console the one that gives the right picture shows the cure
SHADOW_IF = re.compile(r'if \(\((tmpvar_\d+)\.x < ShadowTexCoord\.z\)\) \{\s*(tmpvar_\d+) = 0\.0;\s*\} else \{\s*\2 = 1\.0;\s*\};')
POW_CALL = re.compile(r'pow \(([^,()]+(?:\([^()]*\))?[^,()]*), ([^()]+?(?:\([^()]*\))?)\)')
def fix_step(f):
    return SHADOW_IF.sub(lambda m: '%s = step (ShadowTexCoord.z, %s.x);' % (m.group(2), m.group(1)), f)
def fix_pow(f):
    return f.replace('pow (', 'wn_pow (').replace('void main ()', POW + 'void main ()', 1) if 'pow (' in f else f
def fix_precise(f):
    # every local of the shadow lookup and the sun amount: no contraction or reordering by the compiler
    names = set(re.findall(r'\b(tmpvar_\d+|sun_amount_\d+)\b', ''.join(SHADOW_IF.findall(f) and [l for l in f.split('\n') if 'Shadow' in l or 'sun_amount' in l] or [])))
    for n in names:
        f = re.sub(r'^(\s*)(float|vec2|vec4) %s;' % n, r'\1precise \2 %s;' % n, f, flags=re.M)
    return f
FIXES = [
    ('fix A: shadow compares as step()', fix_step),
    ('fix B: every pow as exp2/log2', fix_pow),
    ('fix C: A and B', lambda f: fix_pow(fix_step(f))),
    ('fix D: the shadow lookup precise', fix_precise),
]


POW = """
float wn_pow(float x, float y) { return exp2(y * log2(max(x, 0.0))); }
vec2 wn_pow(vec2 x, vec2 y) { return exp2(y * log2(max(x, vec2(0.0)))); }
vec3 wn_pow(vec3 x, vec3 y) { return exp2(y * log2(max(x, vec3(0.0)))); }
vec4 wn_pow(vec4 x, vec4 y) { return exp2(y * log2(max(x, vec4(0.0)))); }
"""
GAMMA = re.compile(r'tmpvar_(\d+)\.xyz = pow \(tmpvar_\1\.xyz, output_gamma_inv\.xyz\);')


def tail_variants(f):
    """variants of the whole shader's end (the colour after all the lighting): name, source or None"""
    out = []
    m = re.search(r'wn_FragColor = (tmpvar_\d+);', f)
    fin = m.group(1) if m else None
    g = GAMMA.search(f)
    def main_pow(src):        # every pow through exp2/log2, defined before main
        return src.replace('pow (', 'wn_pow (').replace('void main ()', POW + 'void main ()', 1)
    out.append(('final colour, alpha 1', f.replace('wn_FragColor = %s;' % fin, 'wn_FragColor = vec4(%s.xyz, 1.0);' % fin) if fin else None))
    out.append(('before the gamma pow', GAMMA.sub('', f).replace('wn_FragColor = %s;' % fin, 'wn_FragColor = vec4(clamp(%s.xyz, 0.0, 1.0), 1.0);' % fin) if fin and g else None))
    out.append(('every pow as exp2/log2', main_pow(f)))
    out.append(('every pow as exp2/log2, alpha 1', main_pow(f).replace('wn_FragColor = %s;' % fin, 'wn_FragColor = vec4(%s.xyz, 1.0);' % fin) if fin else None))
    # the final variable after each statement that assigns it (captured into wn_dbg, shown at the end), and the
    # same product recomputed from the shader's other locals at the end
    lines = f.split('\n')
    assigns = [i for i, l in enumerate(lines) if fin and re.match(r'\s*%s(\.\w+)? = ' % fin, l)]
    for i in assigns[:8]:
        j = i
        while not lines[j].rstrip().endswith(';'): j += 1
        v = lines[:j + 1] + ['  wn_dbg = %s;' % fin] + lines[j + 1:]
        v = '\n'.join(v).replace('void main ()\n{', 'void main ()\n{\n  vec4 wn_dbg = vec4(0.0);', 1)
        v = v.replace('wn_FragColor = %s;' % fin, 'wn_FragColor = vec4(clamp(wn_dbg.xyz, 0.0, 1.0), 1.0);')
        out.append(('%s after line %d: %s' % (fin, i + 1, lines[i].strip()[:40]), v))
    if all(w in f for w in ('total_light_2', 'tex_col_1', 'VertexColor', 'vMaterialColor')):
        e = 'min(total_light_2.xyz, 2.0) * vMaterialColor.xyz * tex_col_1.xyz * VertexColor.xyz'
        out.append(('product recomputed at the end', f.replace('wn_FragColor = %s;' % fin, 'wn_FragColor = vec4(clamp(%s, 0.0, 1.0), 1.0);' % e)))
    return out


def main():
    src_dir, out = sys.argv[1], sys.argv[2]
    keys = sys.argv[3:]
    os.makedirs(out + '/glsl', exist_ok=True)
    jobs = []
    nmax = 0
    for k in keys:
        f = open('%s/glsl/%s.frag' % (src_dir, k)).read()
        tv = [(name, fx(f)) for name, fx in FIXES] + tail_variants(f)
        nmax = max(nmax, len(VARIANTS) + len(tv))
        for n, (name, v) in enumerate(tv, len(VARIANTS) + 1):
            print('  %s v%d: %s' % (k, n, name))
            if v is None: v = re.sub(r'wn_FragColor = [^;]*;', 'wn_FragColor = vec4(1.0, 0.0, 1.0, 1.0);', f)
            open('%s/glsl/%s.v%d.frag' % (out, k, n), 'w').write(v)
            jobs.append('%s.v%d' % (k, n))
        sun = re.findall(r'\b(sun_amount_\d+)\b', f)
        for n, (name, expr, need) in enumerate(VARIANTS, 1):
            if '{SUN}' in expr:
                expr, need = (expr.replace('{SUN}', sun[-1]), [sun[-1]]) if sun else (expr, ['wn_no_such_name'])
            have = all(re.search(r'\b%s\b' % w, f) for w in need)
            e = expr if have else 'vec4(1.0, 0.0, 1.0, 1.0)'
            v = re.sub(r'wn_FragColor = [^;]*;', 'wn_FragColor = %s;' % e, f)
            assert v != f or 'wn_FragColor = %s;' % e in f
            open('%s/glsl/%s.v%d.frag' % (out, k, n), 'w').write(v)
            jobs.append('%s.v%d' % (k, n))
    script = ''.join('/opt/devkitpro/tools/bin/uam -s frag -o /o/%s.fsh.dksh /o/glsl/%s.frag || echo FAIL %s\n' % (j, j, j) for j in jobs)
    open(out + '/compile.sh', 'w').write(script)
    r = subprocess.run(['docker', 'run', '--rm', '-u', '%d:%d' % (os.getuid(), os.getgid()), '-v', '%s:/o' % os.path.abspath(out),
                        'devkitpro/devkita64', 'sh', '/o/compile.sh'], capture_output=True, text=True)
    fails = [l for l in (r.stdout + r.stderr).splitlines() if l.startswith('FAIL')]
    with open(out + '/variants.txt', 'w') as t:
        t.write('%d\n' % nmax)
        for k in keys: t.write(k + '\n')
    print('%d variants of %d programs, %d failed' % (len(VARIANTS), len(keys), len(fails)))
    for l in (r.stdout + r.stderr).splitlines()[:20]: print(l)


if __name__ == '__main__':
    main()
