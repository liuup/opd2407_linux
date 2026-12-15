import sys, re, difflib
def secs(p):
    d = {}; cur = None; order = []
    for l in open(p, errors='replace'):
        l = l.rstrip('\n')
        m = re.match(r'== (.*?)(:0x.*)? ==', l)
        if m:
            cur = m.group(1); k = cur; n = 2
            while k in d: k = f"{cur}#{n}"; n += 1
            cur = k; d[cur] = []; order.append(cur); continue
        if cur: d[cur].append(l)
    return d, order
a, ao = secs(sys.argv[1]); b, bo = secs(sys.argv[2])
only = sys.argv[3:] 
for k in ao:
    if only and not any(o in k for o in only): continue
    if k not in b: print("ONLY ANDROID:", k); continue
    df = list(difflib.unified_diff(a[k], b[k], 'android', 'linux', n=0, lineterm=''))
    if df:
        print(f"######## {k}")
        print('\n'.join(l for l in df[2:]))
