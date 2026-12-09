# -*- coding: utf-8 -*-
"""Copy the pulled remote tree into the working tree, honouring upstream deletions."""
import filecmp, pathlib, shutil, subprocess

REMOTE = pathlib.Path('.tmp/remote_head').resolve()
WORK = pathlib.Path('nr_build').resolve()
REPO = 'p4can-ultra-repo'

env = {'GIT_CONFIG_COUNT': '1',
       'GIT_CONFIG_KEY_0': 'safe.directory',
       'GIT_CONFIG_VALUE_0': 'C:/Users/mengmeng/OneDrive/flipper-tesla-fsd/.bench/p4can-ultra-repo'}


def git(*args):
    return subprocess.run(['git', '-C', REPO] + list(args), capture_output=True,
                          text=True, env={**__import__('os').environ, **env}).stdout


copied, deleted = [], []
for p in sorted(REMOTE.rglob('*')):
    if not p.is_file():
        continue
    rel = p.relative_to(REMOTE)
    if rel.parts[0] == 'artifacts':
        continue
    target = WORK / rel
    if not target.exists() or not filecmp.cmp(str(p), str(target), shallow=False):
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(p, target)
        copied.append(str(rel).replace('\\', '/'))

# files upstream deleted
for line in git('diff', '--name-status', '--diff-filter=D', '58abb1a', 'HEAD').splitlines():
    if not line.strip():
        continue
    rel = line.split('\t')[-1]
    target = WORK / rel
    if target.exists():
        target.unlink()
        deleted.append(rel)

print('copied/changed:', len(copied))
for c in copied:
    print('  +', c)
print('deleted (upstream removed):', deleted)
