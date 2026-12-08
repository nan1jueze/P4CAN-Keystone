# -*- coding: utf-8 -*-
import re, pathlib
t = pathlib.Path('dashboard_source.html').read_text(encoding='utf8')
panels = set(re.findall(r'<section class="panel" id="(panel[A-Za-z0-9_]*)"', t))
sec = set(re.findall(r"pn:'([A-Za-z0-9_]+)'", t))
rows = set(re.findall(r'data-panel="(panel[A-Za-z0-9_]*)"', t))
print('panels in html:', len(panels))
print('FX_SECTIONS panels not linked anywhere else:', sorted(sec - rows))
print('panels linked only from the hidden flat list:', sorted(rows - sec))
print()
for p in ['panelPedalMap', 'panelNagModeH', 'panelNag', 'panelTlssc']:
    i = t.find('id="%s"' % p)
    seg = t[i:i + 400].replace('\n', ' ')
    m = re.search(r'panelHero">([^<]*)<', seg) or re.search(r'pageTitle">([^<]*)<', seg)
    print('%-14s -> %s' % (p, m.group(1) if m else '?'))
