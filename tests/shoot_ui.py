# -*- coding: utf-8 -*-
"""Screenshot every page as a user sees it, for a visual review."""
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
traffic = {}
for n in range(1, 4):
    traffic.update({f'can{n}State': 2 if n == 2 else 1, f'can{n}Ready': n != 2,
                    f'can{n}TrafficSeen': True, f'can{n}TrafficOnline': n != 2,
                    f'can{n}TrafficAgeMs': 5000 if n == 2 else 12 * n})
snapshot['cantraffic'] = traffic

with sync_playwright() as pw:
    browser = pw.chromium.launch(
        executable_path=r'C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe',
        headless=True)
    page = browser.new_page(viewport={'width': 430, 'height': 1000}, device_scale_factor=2)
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
    page.evaluate('()=>renderHomeFast(%s)' % json.dumps(snapshot))
    page.wait_for_timeout(400)
    page.screenshot(path=str(root / 'artifacts/ui-home.png'))
    for name in ('settings', 'devices'):
        page.evaluate('(p)=>showPage(p)', name)
        page.wait_for_timeout(400)
        page.screenshot(path=str(root / ('artifacts/ui-%s.png' % name)))
    browser.close()
    print('errors:', errors)
