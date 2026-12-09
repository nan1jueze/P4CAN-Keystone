# -*- coding: utf-8 -*-
"""Cross-platform browser lookup: the upstream tests hardcoded the macOS Edge path."""
import os, sys


def edge_path():
    cands = []
    if sys.platform == 'darwin':
        cands.append('/Applications/Microsoft Edge.app/Contents/MacOS/Microsoft Edge')
    elif os.name == 'nt':
        for base in (os.environ.get('PROGRAMFILES(X86)'), os.environ.get('PROGRAMFILES'), ''):
            if base:
                cands.append(os.path.join(base, 'Microsoft', 'Edge', 'Application', 'msedge.exe'))
    else:
        cands += ['/usr/bin/microsoft-edge', '/usr/bin/microsoft-edge-stable',
                  '/usr/bin/chromium', '/usr/bin/chromium-browser', '/usr/bin/google-chrome']
    for c in cands:
        if c and os.path.isfile(c):
            return c
    return None


def launch(pw, **kw):
    """Launch chromium; use the system Edge/Chrome when present."""
    path = edge_path()
    if path:
        return pw.chromium.launch(executable_path=path, **kw)
    return pw.chromium.launch(**kw)
