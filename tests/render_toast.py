# -*- coding: utf-8 -*-
"""Render check: the toast shows, the Wi-Fi validation explains itself, and the
back motion is the iOS one."""
from pathlib import Path
from playwright.sync_api import sync_playwright
import json, re
from browser import launch as _launch

root = Path(__file__).resolve().parents[1]
html = (root / 'dashboard_source.html').read_text(encoding='utf8')

# the wrapper must not be shadowed by a later declaration
blocks = [(m.start(), m.end()) for m in re.finditer(r'<script[^>]*>(.*?)</script>', html, re.S)]
decls = [next((k for k, (a, b) in enumerate(blocks) if a < m.start() < b), None)
         for m in re.finditer(r'(?:async )?function post\(', html)]
assert len(set(decls)) == 1, 'post() is declared in more than one script block: %r' % decls

profile = {'ok': True, 'setupMode': False, 'nvsError': False, 'profile': 3, 'topology': 2,
           'turn': 1, 'canA': 'BODY', 'canB': 'CHASSIS', 'canBusCount': 3}
snapshot = {'nag': {}, 'blink': {}, 'summon': {}, 'cantraffic': {}, 'r79': {}, 's3xy': {}, 'lab3f8': {}}

with sync_playwright() as pw:
    browser = _launch(pw, headless=True)
    page = browser.new_page(viewport={'width': 430, 'height': 900})
    errors = []
    page.on('pageerror', lambda e: errors.append(str(e)))

    def route(req):
        u = req.request.url
        if req.request.method == 'POST':
            if 'wifi/apply' in u:
                req.fulfill(status=200, content_type='application/json',
                            body=json.dumps({'ok': True, 'reconnecting': False, 'ssid': 'x'}))
            elif 'features/banned' in u:
                req.fulfill(status=400, content_type='application/json',
                            body=json.dumps({'ok': False, 'error': 'nvs-write'}))
            else:
                req.fulfill(status=200, content_type='application/json', body=json.dumps({'ok': True}))
        elif '/api/profile/status' in u:
            req.fulfill(status=200, content_type='application/json', body=json.dumps(profile))
        elif '/api/snapshot' in u:
            req.fulfill(status=200, content_type='application/json', body=json.dumps(snapshot))
        elif '/api/' in u:
            req.fulfill(status=200, content_type='application/json', body='{}')
        elif u.rstrip('/') == 'http://p4can.test':
            req.fulfill(status=200, content_type='text/html', body=html)
        else:
            req.fulfill(status=204, body='')

    page.route('**/*', route)
    page.goto('http://p4can.test/', wait_until='load')
    page.wait_for_timeout(900)
    toast = page.locator('#uiToast')

    # 1) 客户端校验失败要有提示（以前是静默 return）
    page.evaluate("()=>{document.getElementById('wifiSsid').value='x';"
                  "document.getElementById('wifiPassword').value='short';}")
    page.evaluate("()=>document.getElementById('wifiApply').click()")
    page.wait_for_timeout(300)
    assert toast.is_visible(), 'no toast for an invalid Wi-Fi password'
    assert '密码' in toast.inner_text(), toast.inner_text()
    assert 'bad' in (toast.get_attribute('class') or '')

    # 2) 生效但没变化，也要说一声
    page.evaluate("()=>{document.getElementById('wifiSsid').value='TestNet';"
                  "document.getElementById('wifiPassword').value='12345678';}")
    page.evaluate("()=>document.getElementById('wifiApply').click()")
    page.wait_for_timeout(400)
    assert '与当前设置相同' in toast.inner_text(), toast.inner_text()

    # 3) 设备拒绝的写入，提示里要带设备自己的原因
    page.evaluate("()=>post('/api/features/banned?enabled=0').catch(()=>{})")
    page.wait_for_timeout(400)
    assert 'nvs-write' in toast.inner_text(), toast.inner_text()

    browser.close()

# 4) 返回动效是苹果那一版：整屏滑出 + 左侧阴影
assert '.panel.closing[data-nav="back"]{transform:translateX(100%)' in html, 'back motion is not the iOS slide'
assert 'box-shadow:-14px 0 34px' in html, 'panel has no depth shadow'
assert '.p4Toast{' in html and 'cubic-bezier(.32,.72,0,1)' in html, 'no iOS toast'
assert not errors, errors
print('PASS: toast shows for client validation, device errors and no-op writes; back motion is the iOS slide')
