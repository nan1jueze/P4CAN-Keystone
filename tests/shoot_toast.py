# -*- coding: utf-8 -*-
"""Screenshot the iOS toast and the Wi-Fi panel."""
from pathlib import Path
from playwright.sync_api import sync_playwright
import json
from browser import launch as _launch

root = Path(__file__).resolve().parents[1]
html = (root / 'dashboard_source.html').read_text(encoding='utf8')
profile = {'ok': True, 'setupMode': False, 'nvsError': False, 'profile': 3, 'topology': 2,
           'turn': 1, 'canA': 'BODY', 'canB': 'CHASSIS', 'canBusCount': 3}

with sync_playwright() as pw:
    browser = _launch(pw, headless=True)
    page = browser.new_page(viewport={'width': 430, 'height': 900}, device_scale_factor=2)
    def route(req):
        u = req.request.url
        if req.request.method == 'POST':
            req.fulfill(status=400, content_type='application/json',
                        body=json.dumps({'ok': False, 'error': 'nvs-write'}))
        elif '/api/profile/status' in u:
            req.fulfill(status=200, content_type='application/json', body=json.dumps(profile))
        elif '/api/' in u:
            req.fulfill(status=200, content_type='application/json', body='{}')
        elif u.rstrip('/') == 'http://p4can.test':
            req.fulfill(status=200, content_type='text/html', body=html)
        else:
            req.fulfill(status=204, body='')
    page.route('**/*', route)
    page.goto('http://p4can.test/', wait_until='load')
    page.wait_for_timeout(800)
    page.evaluate("()=>openPanel('panelWireless')")
    page.wait_for_timeout(400)
    page.evaluate("()=>post('/api/features/banned?enabled=0').catch(()=>{})")
    page.wait_for_timeout(500)
    page.screenshot(path=str(root / 'artifacts/ui-toast.png'))
    browser.close()
print('screenshot ok')
