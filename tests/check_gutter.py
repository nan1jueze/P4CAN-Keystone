# -*- coding: utf-8 -*-
"""Fail if any text renders flush against its card edge.

The redesign repeatedly shipped markup whose class carried no gutter: a
toggle row with no style at all, and later row-internal classes (.detailSub,
.ffMono) hung straight under a card, where the row that normally supplies the
16px padding is absent. Both look like the text is glued to the rounded edge.
Every unit test passed in each case — only the rendering showed it.

So this walks the real page and measures where text actually lands, in every
top-level tab and inside every panel, and fails when a text run starts within
EDGE_PX of the card it sits in.
"""
from pathlib import Path
from playwright.sync_api import sync_playwright
import json
import re
import sys

EDGE_PX = 8

root = Path(__file__).resolve().parents[1]
html = (root / 'dashboard_source.html').read_text(encoding='utf8')
panels = sorted(set(re.findall(r'data-panel="(panel\w+)"', html)))

profile = {'ok': True, 'setupMode': False, 'nvsError': False, 'profile': 3, 'topology': 2,
           'turn': 1, 'canA': 'BODY', 'canB': 'CHASSIS', 'canBusCount': 3,
           'nagSupported': True, 'nagTorqueSupported': True, 'nagTsl9Supported': True,
           'advancedEapSupported': True, 'euUnlockSupported': True, 'pedalMapSupported': True}
snapshot = {'nag': {'torque': 0, 'apActive': False}, 'blink': {'dasStateValid': True, 'dasState': 0},
            'summon': {}, 'cantraffic': {}, 'r79': {}, 's3xy': {'bluetoothEnabled': True}, 'lab3f8': {}}

# Deliberate exceptions: the home hero is a big-title block that aligns its
# heading with the card edge on purpose.
ALLOW_IDS = {'apMode', 'apModeSub'}

SCAN = """(edge) => {
  const out = [];
  const seen = new Set();
  const walker = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);
  let n;
  while ((n = walker.nextNode())) {
    const text = n.textContent.trim();
    if (!text) continue;
    const p = n.parentElement;
    if (!p || seen.has(p)) continue;
    const cs = getComputedStyle(p);
    if (cs.display === 'none' || cs.visibility === 'hidden') continue;
    if (p.offsetParent === null && cs.position !== 'fixed') continue;
    const card = p.closest('section.card, .card, section.hero');
    if (!card) continue;
    const cb = card.getBoundingClientRect();
    if (cb.width < 120) continue;
    const r = document.createRange();
    r.selectNodeContents(n);
    const rect = r.getBoundingClientRect();
    if (rect.width < 2 || rect.height < 2) continue;
    const gap = rect.left - cb.left;
    if (gap >= 0 && gap < edge) {
      seen.add(p);
      out.push({id: p.id || '', cls: (p.className || p.tagName).toString().slice(0, 40),
                gap: Math.round(gap), text: text.slice(0, 40)});
    }
  }
  return out;
}"""


def main():
    problems = []
    with sync_playwright() as pw:
        browser = pw.chromium.launch(
            executable_path='/Applications/Microsoft Edge.app/Contents/MacOS/Microsoft Edge',
            headless=True)
        page = browser.new_page(viewport={'width': 390, 'height': 1200}, device_scale_factor=1)
        errors = []
        page.on('pageerror', lambda e: errors.append(str(e)))

        def route(req):
            url = req.request.url
            if '/api/profile/status' in url:
                req.fulfill(status=200, content_type='application/json', body=json.dumps(profile))
            elif '/api/snapshot' in url:
                req.fulfill(status=200, content_type='application/json', body=json.dumps(snapshot))
            elif '/api/' in url:
                req.fulfill(status=200, content_type='application/json', body='{}')
            elif url.rstrip('/') == 'http://p4can.test':
                req.fulfill(status=200, content_type='text/html', body=html)
            else:
                req.fulfill(status=204, body='')

        page.route('**/*', route)
        page.goto('http://p4can.test/', wait_until='load')
        page.wait_for_timeout(900)

        def collect(where):
            for item in page.evaluate(SCAN, EDGE_PX):
                if item['id'] in ALLOW_IDS:
                    continue
                item['where'] = where
                problems.append(item)

        for name in ('home', 'assist', 'lighting', 'settings'):
            page.evaluate('(p) => showPage(p)', name)
            page.wait_for_timeout(350)
            collect(name)

        for pid in panels:
            opened = page.evaluate(
                """(id) => { const el = document.querySelector('[data-panel="' + id + '"]');
                             if (!el) return false; el.click(); return true; }""", pid)
            if not opened:
                continue
            page.wait_for_timeout(300)
            collect(pid)
            page.evaluate("() => { const b = document.querySelector('.panel.show .backbtn'); if (b) b.click(); }")
            page.wait_for_timeout(120)

        browser.close()

    if errors:
        print('page errors:')
        for e in errors:
            print('  ' + e)

    if problems:
        print('FAIL: %d text run(s) sit within %dpx of their card edge:' % (len(problems), EDGE_PX))
        for p in problems:
            print('  [%-14s] %-38s id=%-16s gap=%dpx  %r' %
                  (p['where'], p['cls'], p['id'], p['gap'], p['text']))
        return 1

    print('PASS: no text sits flush against a card edge across 4 tabs and %d panels' % len(panels))
    return 0


if __name__ == '__main__':
    sys.exit(main())
