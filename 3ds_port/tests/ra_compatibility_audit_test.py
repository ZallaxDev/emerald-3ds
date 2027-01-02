"""Require every menu option to receive an explicit RA review classification.
No game data, account or copyrighted asset is read."""
from pathlib import Path
import re
from collections import Counter

ROOT = Path(__file__).resolve().parents[1]
main = ROOT / "src/3ds_extras.c"
sources = [main]
# Discover each menu extension include as it is added, rather than
# silently overlooking a fourth menu or a multiline row in a future PR.
for name in re.findall(r'#include\s+"(3ds_\w+_extras\.inc)"',main.read_text()):
    candidates=[ROOT/name,ROOT/"src"/name,ROOT/"include"/name]
    matches=[p for p in candidates if p.is_file()]
    assert len(matches)==1, f"Cannot resolve unique menu include {name}"
    sources.append(matches[0])
macros = {}
for name in ("3ds_extras.h","3ds_nuzlocke_ui.h","3ds_status_immunity.h"):
    for token,value in re.findall(r'^#define\s+(CTR_\w+_KEY)\s+"([^"]+)"', (ROOT/"include"/name).read_text(), re.M):
        macros[token]=value

def fields(line):
    # Ignore commas and parentheses in quoted translations and nested
    # function/macro calls, even when an initializer spans several lines.
    result=[]; start=1; depth=0; quote=False; escape=False
    for i,ch in enumerate(line[1:],1):
        if quote:
            if escape: escape=False
            elif ch=="\\": escape=True
            elif ch=='"': quote=False
        elif ch=='"': quote=True
        elif ch=="(": depth+=1
        elif ch==")": depth-=1
        elif ch=="," and depth==0:
            result.append(line[start:i].strip());start=i+1
        elif ch=="}" and depth==0:
            result.append(line[start:i].strip());break
    if len(result)<3: raise AssertionError(f"Unrecognized option row: {line[:90]}")
    return result

menu=[]
for src in sources:
    content=src.read_text()
    for match in re.finditer(r'\{\s*CTR_EXTRAS_(?:SCREEN|OPTIONS|ENHANCEMENTS|CHEATS)\b',content):
        token=fields(content[match.start():])[2]
        if token.startswith('"') and token.endswith('"'): key=token[1:-1]
        else: key=macros[token]
        menu.append(key)

table=(ROOT/"src/3ds_ra_compat.c").read_text()
registered=re.findall(r'\{"([a-z][a-z0-9_]+)",([NRMCZ])\}',table)
if len(set(k for k,_ in registered)) != len(registered): raise AssertionError("duplicate RA compatibility key")
counts=Counter(dict(registered)[k] for k in sorted(set(menu)) if k in dict(registered))
missing=set(menu)-dict(registered).keys()
assert not missing,f"Unreviewed menu option(s): {sorted(missing)}. Classify explicitly for RA preview."
assert len(set(menu))>=60, "menu extraction unexpectedly incomplete"
print("RA compatibility review covers",len(set(menu)),"menu options",dict(counts))
