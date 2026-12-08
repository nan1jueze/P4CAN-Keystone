# -*- coding: utf-8 -*-
import re, pathlib
t = pathlib.Path('dashboard_source.html').read_text(encoding='utf8')
CJK = re.compile(r'[\u4e00-\u9fff]')
lits = set(re.findall(r"""['"`](/api/[^'"`\n]*)['"`]""", t))
bad = [l for l in lits if CJK.search(l)]
print('distinct api url literals:', len(lits))
print('with CJK:', len(bad))
for b in bad:
    print('   ', b)
tpl = [x for x in re.findall(r'`(/api/[^`\n]*)`', t) if CJK.search(x)]
print('template api urls with CJK:', len(tpl))
for b in tpl[:20]:
    print('   ', b)
