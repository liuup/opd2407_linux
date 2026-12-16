#!/usr/bin/env python3
"""set_launch_opt.py <localconfig.vdf> <appid> <options>: set an app's LaunchOptions (Steam must not be running)."""
import sys
p, app, opt = sys.argv[1:4]
L = open(p, encoding="utf-8").read().split("\n")
apps = next(i for i, l in enumerate(L) if l.strip() == '"apps"')
i = next(i for i in range(apps, len(L)) if L[i].strip() == f'"{app}"')
assert L[i + 1].strip() == "{"
pre = L[i].split('"')[0]
end = next(j for j in range(i + 2, len(L)) if L[j] == pre + "}")
line = f'{pre}\t"LaunchOptions"\t\t"{opt}"'
hit = [j for j in range(i + 2, end) if L[j].strip().startswith('"LaunchOptions"')]
if hit:
    L[hit[0]] = line
else:
    L.insert(i + 2, line)
open(p, "w", encoding="utf-8").write("\n".join(L))
print(f"{app}: {line.strip()}")
