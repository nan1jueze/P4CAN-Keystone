# -*- coding: utf-8 -*-
"""Never delete from the publish repo: upstream files we do not have locally
(screenshots in artifacts/, fixtures, ...) must survive."""
import pathlib
p = pathlib.Path('nr_build/sync_publish_repo.py')
t = p.read_text(encoding='utf8')
start = t.find('# ── drop files that no longer exist upstream ──────────────────────────')
end = t.find("print('removed stale:', removed)")
if start < 0 or end < 0:
    print('FAIL anchors'); raise SystemExit(1)
end = t.find('\n', end) + 1
t = t[:start] + ("# 不删除任何文件：发布仓库里有我们本地没有的东西（artifacts/ 截图、fixtures 等），\n"
                 "# 删掉就是破坏别人的成果。只覆盖/新增。\n") + t[end:]
p.write_text(t, encoding='utf8', newline='')
print('ok  sync script: no deletions')
