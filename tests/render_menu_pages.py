# -*- coding: utf-8 -*-
"""Screenshot each top-level tab as a user would see it."""
from pathlib import Path
from playwright.sync_api import sync_playwright
import json

root = Path(__file__).resolve().parents[1]
html = (root / 'dashboard_source.html').read_text(encoding='utf8')

profile = {'ok': True, 'setupMode': False, 'nvsError': False, 'profile': 3, 'topology': 2,
           'turn': 1, 'canA': 'BODY', 'canB': 'CHASSIS', 'canBusCount': 3,
           'nagSupported': True, 'nagTorqueSupported': True, 'nagTsl9Supported': True,
           'advancedEapSupported': True, 'euUnlockSupported': True, 'pedalMapSupported': True}
snapshot = {'nag': {'torque': 0, 'apActive': False}, 'blink': {'dasStateValid': True, 'dasState': 0},
            'summon': {}, 'cantraffic': {}, 'r79': {}, 's3xy': {'bluetoothEnabled': False}, 'lab3f8': {}}

with sync_playwright() as pw:
    browser = pw.chromium.launch(
        executable_path='/Applications/Microsoft Edge.app/Contents/MacOS/Microsoft Edge',
        headless=True)
    page = browser.new_page(viewport={'width': 375, 'height': 1400}, device_scale_factor=1)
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
    page.wait_for_timeout(700)
    for name in ('home', 'lighting', 'records', 'settings', 'lab'):
        page.evaluate('(p)=>showPage(p)', name)
        page.wait_for_timeout(400)
        page.screenshot(path=str(root / ('artifacts/menu-%s.png' % name)), full_page=True)
        rows = page.locator('main.page[data-page="%s"] .listrow:visible, main.page[data-page="%s"] .labControlRow:visible' % (name, name)).count()
        print('%-9s visible rows=%d' % (name, rows))
    browser.close()
    print('page errors:', errors)
