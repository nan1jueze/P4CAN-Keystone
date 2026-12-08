# -*- coding: utf-8 -*-
"""English sentence fragments left anywhere in the dashboard, including inside
literals that already contain Chinese (those get skipped by a whole-literal rule).

The OTA TEXT dictionary (English key -> Chinese value) is already translated and
is excluded by its own shape: every English string there has a Chinese twin.
"""
import re, pathlib

text = pathlib.Path('dashboard_source.html').read_text(encoding='utf8')
CJK = re.compile(r'[\u4e00-\u9fff]')
TAG = re.compile(r'<[^>]*>')

bilingual = re.compile(r"(?:zh|isZh\(\))?\s*\?\s*'[^'\n]*'\s*:\s*'[^'\n]*'")
capl = re.compile(r"capL\(\s*'[^'\n]*'\s*,\s*'[^'\n]*'\s*\)")
tcall = re.compile(r"\bT\(\s*'[^'\n]*'\s*\)")
# the OTA dictionary: "English key": "中文"
ota_dict = re.compile(r"\"(?:[^\"\\]|\\.)*\"\s*:\s*\"(?:[^\"\\]|\\.)*\"")

blocks = [(m.start(), m.group(1)) for m in re.finditer(r'<script[^>]*>(.*?)</script>', text, re.S)]

# English run = 3+ words of letters, possibly with digits/punctuation between
RUN = re.compile(r"[A-Za-z][A-Za-z0-9'’\-]*(?:[ \t]+[A-Za-z0-9'’\-·/]+){2,}")

seen, out = set(), []
for off, body in blocks:
    masked = body
    for rx in (bilingual, capl, tcall, ota_dict):
        masked = rx.sub(lambda m: ' ' * len(m.group(0)), masked)
    for m in re.finditer(r"""'(?:[^'\\\n]|\\.)*'|"(?:[^"\\\n]|\\.)*"|`(?:[^`\\]|\\.)*`""", masked):
        s = m.group(0)[1:-1]
        if s in seen:
            continue
        p = TAG.sub(' ', s)
        p = re.sub(r"\bclass=[\w\"'\s-]*", ' ', p)
        for run in RUN.findall(p):
            if CJK.search(run):
                continue
            if run in seen:
                continue
            seen.add(run)
            abs_pos = off + m.start()
            out.append((text.count('\n', 0, abs_pos) + 1, run))

print('english runs: %d\n' % len(out))
for ln, s in sorted(out):
    print('%d\t%s' % (ln, s))
