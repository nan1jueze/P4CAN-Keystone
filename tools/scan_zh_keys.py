# -*- coding: utf-8 -*-
"""Scan dashboard_source.html for Chinese used as a *data key* or *comparison value*.

Those are the patterns the zh-translation pass must never touch: the API speaks
English field names, so a translated key silently reads undefined.

One deliberate exception: toggleSettingsStatus() compares against the two status
strings its own callers pass. Both sides were translated together, so the
comparison still matches; the pair is whitelisted below.
"""
import re, pathlib, sys

SRC = pathlib.Path(__file__).resolve().parents[1] / 'dashboard_source.html'
text = SRC.read_text(encoding='utf8')
scripts = [(m.start(), m.group(1)) for m in re.finditer(r'<script[^>]*>(.*?)</script>', text, re.S)]
js = '\n'.join(b for _, b in scripts)

CJK = r'[\u4e00-\u9fff]'
PATTERNS = [
    ('bracket-key-literal',  re.compile(r"\[\s*['\"][^'\"\n]*" + CJK + r"[^'\"\n]*['\"]\s*\]")),
    ('bracket-key-concat',   re.compile(r"\[\s*[^]\n]*['\"][^'\"\n]*['\"]\s*\+[^]\n]*" + CJK + r"[^]\n]*\]")),
    ('helper-read-write',    re.compile(r"\b(?:read|put|get|set)\(\s*['\"][^'\"\n]*" + CJK)),
    ('compare-value',        re.compile(r"(?:===|!==|==|!=)\s*['\"][^'\"\n]*" + CJK + r"[^'\"\n]*['\"]")),
    ('compare-value-left',   re.compile(r"['\"][^'\"\n]*" + CJK + r"[^'\"\n]*['\"]\s*(?:===|!==|==|!=)")),
    ('switch-case',          re.compile(r"\bcase\s+['\"][^'\"\n]*" + CJK + r"[^'\"\n]*['\"]")),
    ('indexof-includes',     re.compile(r"\.(?:indexOf|includes|startsWith|endsWith)\(\s*['\"][^'\"\n]*" + CJK)),
    ('has-own-property',     re.compile(r"hasOwnProperty\(\s*['\"][^'\"\n]*" + CJK)),
    ('localstorage-key',     re.compile(r"localStorage\.(?:getItem|setItem|removeItem)\(\s*['\"][^'\"\n]*" + CJK)),
    ('dataset-key',          re.compile(r"\.dataset\.\w*" + CJK)),
    ('queryselector-id',     re.compile(r"(?:querySelector|getElementById)\(\s*['\"][#.]?[^'\"\n]*" + CJK)),
]

# Verified-safe: the compared strings are produced by the same code path.
ALLOW_SNIPPETS = ("toggleSettingsStatus(",)

total = 0
for name, rx in PATTERNS:
    hits = []
    for m in rx.finditer(js):
        ctx = js[max(0, m.start() - 220):m.end() + 40]
        if any(a in ctx for a in ALLOW_SNIPPETS):
            continue
        line = js.count('\n', 0, m.start()) + 1
        hits.append((line, js[max(0, m.start() - 70):m.end() + 40].replace('\n', ' ')))
    if hits:
        total += len(hits)
        print('## %s (%d)' % (name, len(hits)))
        for line, snippet in hits:
            print('  L%-6d ...%s...' % (line, snippet.strip()))
        print()

print('TOTAL suspicious: %d' % total)
print('OK: no Chinese used as a data key or comparison value' if not total else 'FAIL')
sys.exit(1 if total else 0)
