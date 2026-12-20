"""Upper bounds on the argument registers of named functions, from their demangled C++ signatures.

The bound is conservative: +1 GPR for a possible hidden struct-return pointer, +1 for `this` whenever
the name is qualified, by-value classes count as 2 GPR + 2 XMM.  It stops garbage registers passed
through uniform (indirect) calls from cascading into every caller's parameter list."""
import subprocess

GPR_ORDER = ['rdi', 'rsi', 'rdx', 'rcx', 'r8', 'r9']
INTEGRAL = {'bool', 'char', 'signed char', 'unsigned char', 'short', 'unsigned short', 'int', 'unsigned int', 'long',
            'unsigned long', 'long long', 'unsigned long long', 'wchar_t', 'char16_t', 'char32_t', '__int128',
            'unsigned __int128', 'decltype(nullptr)'}


def split_top(s):
    out, depth, cur = [], 0, ''
    for ch in s:
        if ch in '<(':
            depth += 1
        elif ch in '>)':
            depth -= 1
        if ch == ',' and depth == 0:
            out.append(cur.strip()); cur = ''
        else:
            cur += ch
    if cur.strip():
        out.append(cur.strip())
    return out


def param_list(dem):
    """'A::f(int, float) const' -> (qualified, ['int', 'float'], variadic) or None"""
    s = dem
    for suf in (' const', ' volatile', ' &&', ' &'):
        while s.endswith(suf):
            s = s[:-len(suf)]
    if not s.endswith(')'):
        return None
    depth = 0
    for i in range(len(s) - 1, -1, -1):
        if s[i] == ')':
            depth += 1
        elif s[i] == '(':
            depth -= 1
            if depth == 0:
                break
    else:
        return None
    head, args = s[:i], s[i + 1:-1]
    if head.startswith('{') or 'lambda' in head or '{' in head:
        return None
    qualified = '::' in head.split('<')[0] or ('::' in head and not head.startswith('std::'))
    params = split_top(args)
    if params == ['void']:
        params = []
    variadic = bool(params) and params[-1] == '...'
    if variadic:
        params = params[:-1]
    return qualified, params, variadic


def classify(t):
    t = t.strip()
    if t.endswith('*') or t.endswith('&') or '(*)' in t or '(&)' in t or t.endswith('* const') or t.endswith('&&'):
        return (1, 0)
    base = t.replace(' const', '').replace('const ', '').replace('volatile ', '').strip()
    if base in ('float', 'double'):
        return (0, 1)
    if base == 'long double':
        return (0, 0)
    if base in INTEGRAL:
        return (1, 0)
    return (2, 2)      # class/enum by value: enums are INTEGER; small structs at most 2 eightbytes


def demangle_all(names):
    p = subprocess.run(['c++filt'], input='\n'.join(names), capture_output=True, text=True, check=True)
    return p.stdout.split('\n')[:len(names)]


def caps(funcs):
    """funcs: dict addr -> name.  returns addr -> bitmask (decode.REGBIT) of possible argument registers"""
    import decode
    B = decode.REGBIT
    items = [(a, n) for a, n in funcs.items() if n.startswith('_Z')]
    dem = demangle_all([n for a, n in items])
    out = {}
    for (a, n), d in zip(items, dem):
        pl = param_list(d)
        if pl is None:
            continue
        qualified, params, variadic = pl
        if variadic:
            continue
        ni = 1 + (1 if qualified else 0)      # sret + this (over-approximation)
        nf = 0
        for t in params:
            gi, gf = classify(t)
            ni += gi
            nf += gf
        m = 0
        for r in GPR_ORDER[:min(ni, 6)]:
            m |= 1 << B[r]
        for i in range(min(nf, 8)):
            m |= 1 << B[f'xmm{i}']
        out[a] = m
    return out
