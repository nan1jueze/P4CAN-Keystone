# -*- coding: utf-8 -*-
"""Contract check: every /api path the dashboard calls must be served by the firmware.

Catches the class of bug where the UI calls an endpoint the build does not have
(404 -> the page silently shows "unknown"/empty) or a stale renamed route.
Scans every translation unit, not just web_api.h: routes are registered from
several headers (feifan_api.h, battery_api.h, ...).
"""
import re, pathlib, sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
dash = (ROOT / 'dashboard_source.html').read_text(encoding='utf8')

fw_src = ''
for pat in ('*.h', '*.cpp', '*.ino'):
    for p in sorted(ROOT.glob(pat)):
        if p.name.startswith('dashboard_') or p.name == 'index_html.h':
            continue
        fw_src += p.read_text(encoding='utf8', errors='replace') + '\n'

fw = set(re.findall(r"""\.on\(\s*"(/api/[^"]*)"[^)]*\)""", fw_src))
fw |= set(re.findall(r"""\.on\(\s*"(/api/[^"?]*)"\s*,""", fw_src))
fw = {p.split('?')[0].rstrip('/') or '/' for p in fw}

def clean(path):
    return path.split('?')[0].rstrip('/') or '/'

TERNARY = re.compile(r"^[^?]*\?\s*['\"]([^'\"]*)['\"]\s*:\s*['\"]([^'\"]*)['\"]$")

def expand_template(lit):
    """`/api/x/${c?'a':'b'}` -> ['/api/x/a', '/api/x/b']; other ${} -> {v}."""
    out = ['']
    for part in re.split(r'(\$\{[^}]*\})', lit):
        if part.startswith('${'):
            body = part[2:-1]
            m = TERNARY.match(body)
            alts = [m.group(1), m.group(2)] if m else ['{v}']
            out = [prefix + alt for prefix in out for alt in alts]
        else:
            out = [prefix + part for prefix in out]
    return out

ui = set()
for rx in (r"'(/api/[^'\n]*)'", r'"(/api/[^"\n]*)"'):
    for m in re.finditer(rx, dash):
        ui.add(clean(m.group(1)))
for m in re.finditer(r'`(/api/[^`]*)`', dash):
    for variant in expand_template(m.group(1)):
        ui.add(clean(variant))
for rx in (r"'(/api/[^'\n]*)'\s*\+", r'"(/api/[^"\n]*)"\s*\+'):
    for m in re.finditer(rx, dash):
        ui.add(clean(m.group(1)))

def norm(p):
    return re.sub(r'/\d+', '/{n}', p)

fw_n = {norm(p) for p in fw}
ui_n = {norm(p) for p in ui}
missing = sorted(p for p in ui if norm(p) not in fw_n)
unused = sorted(p for p in fw if norm(p) not in ui_n)

print('firmware /api routes : %d' % len(fw))
print('dashboard /api calls : %d' % len(ui))
print()
if missing:
    print('## dashboard calls with NO firmware route (%d) -- these 404' % len(missing))
    for p in missing:
        print('   ', p)
else:
    print('OK: every dashboard /api call is served by the firmware')
print()
print('## firmware routes the dashboard never calls (%d) -- informational' % len(unused))
for p in unused:
    print('   ', p)
sys.exit(1 if missing else 0)
