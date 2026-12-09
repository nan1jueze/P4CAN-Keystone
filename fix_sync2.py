# -*- coding: utf-8 -*-
"""Make the publish sync non-destructive."""
import pathlib, re
p = pathlib.Path('nr_build/sync_publish_repo.py')
t = p.read_text(encoding='utf8')
# remove the whole "drop files that no longer exist upstream" block
m = re.search(r"# .*?drop files that no longer exist upstream.*?\n(?:.*?\n)*?print\('removed stale:', removed\)\n", t)
if not m:
    print('FAIL: block not found')
    print([l for l in t.split('\n') if 'removed stale' in l or 'drop files' in l][:5])
    raise SystemExit(1)
t = t[:m.start()] + ("# 不删除任何文件：发布仓库里有我们本地没有的东西（artifacts/ 截图、fixtures 等），\n"
                     "# 删掉就等于毁掉别人的成果。这里只覆盖/新增。\n") + t[m.end():]
p.write_text(t, encoding='utf8', newline='')
print('ok  sync script is now non-destructive')
