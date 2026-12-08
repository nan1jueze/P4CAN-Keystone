# -*- coding: utf-8 -*-
"""递增固件版本号（我们自己的体系）。

规则：
  末位每改一次 +1；
  末位满 10 -> 末位归 0，中间位 +1；
  中间位满 50 -> 中间位与末位归 0，主版本 +1。
例：3.39.3 -> 3.39.4 ... 3.39.9 -> 3.40.0 ... 3.49.9 -> 4.0.0

用法：python tools/bump_version.py [--dry-run]
"""
import re, sys, pathlib

INO = pathlib.Path(__file__).resolve().parents[1] / 'P4can-unlock-more.ino'
DRY = '--dry-run' in sys.argv

def bump(v):
    parts = v.split('.')
    if len(parts) != 3 or not all(p.isdigit() for p in parts):
        raise SystemExit('版本格式应为 MAJOR.MIDDLE.LAST，实际是: ' + v)
    major, middle, last = (int(p) for p in parts)
    last += 1
    if last >= 10:
        last = 0
        middle += 1
        if middle >= 50:
            middle = 0
            major += 1
    return '%d.%d.%d' % (major, middle, last)

text = INO.read_text(encoding='utf-8')
m = re.search(r'#define\s+FW_VERSION\s+"v?([0-9.]+)"', text)
if not m:
    raise SystemExit('在 %s 里找不到 FW_VERSION' % INO.name)
old = m.group(1)
new = bump(old)
out = text.replace('#define FW_VERSION "v%s"' % old, '#define FW_VERSION "v%s"' % new)
out = out.replace(' v%s -' % old, ' v%s -' % new)
print('v%s -> v%s' % (old, new))
if DRY:
    print('(dry-run，未写入)')
else:
    INO.write_text(out, encoding='utf-8', newline='')
    print('已写入', INO.name)
