# -*- coding: utf-8 -*-
"""Mirror the working tree into the publish repo.

Non-destructive on purpose: the publish repo holds files we do not have
locally (artifacts/ screenshots, fixtures, the other agent's notes). Removing
them would destroy work we never saw, so this script only copies and updates.
"""
import filecmp, pathlib, shutil

SRC = pathlib.Path('nr_build').resolve()
DST = pathlib.Path('p4can-ultra-repo').resolve()

KEEP = {'.git', '.gitignore', 'LICENSE', 'NOTICE.md', 'README.md', 'CHANGELOG.md',
        'publish.ps1', 'artifacts'}
ROOT_EXT = {'.h', '.ino', '.cpp', '.csv', '.json', '.ini', '.html', '.md', '.py', '.sh'}
DIRS = ['assets', 'automatic_shift', 'fonts', 'src', 'tests', 'third_party', 'tools']
SKIP_DIR_PARTS = {'.pio', '.tmp', '__pycache__', '.git'}
SKIP_EXT = ('.log', '.bak', '.orig', '.pyc')
TOOL_ALLOW = {
    'bump_version.py', 'build_dashboard.py', 'embed_dashboard.py', 'build_p4.py',
    'verify_p4_crypto.py', 'check_api_contract.py', 'scan_zh_keys.py',
    'scan_api_urls.py', 'scan_en_runs.py', 'nvs_parse.py',
    'serial_boot_capture.py', 'serial_cmd.py', 'sync_publish_repo.py',
    'check_panels.py',
}


def skip_file(rel):
    name = pathlib.Path(str(rel)).name
    if name.endswith(SKIP_EXT) or name.startswith('dashboard_source.html.bak'):
        return True
    return name.endswith('.bak-nr2')


def wanted(rel):
    rel = pathlib.Path(str(rel))
    if rel.parts[0] == 'tools':
        return rel.name in TOOL_ALLOW
    return True


copied = 0
for p in sorted(SRC.iterdir()):
    if not p.is_file() or p.name in KEEP:
        continue
    if p.suffix.lower() not in ROOT_EXT or skip_file(p.name) or not wanted(p.name):
        continue
    shutil.copy2(p, DST / p.name)
    copied += 1
print('root files copied:', copied)

for d in DIRS:
    s = SRC / d
    if not s.is_dir():
        continue
    for p in sorted(s.rglob('*')):
        if not p.is_file() or any(part in SKIP_DIR_PARTS for part in p.parts):
            continue
        rel = p.relative_to(SRC)
        if skip_file(rel) or not wanted(rel):
            continue
        target = DST / rel
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(p, target)
        copied += 1
print('total copied:', copied)
print('不删除任何文件（发布仓库里有我们本地没有的东西）')
