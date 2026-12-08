# -*- coding: utf-8 -*-
"""Check the structured menu and the linkage prompts on the 设置 page."""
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

posted = []

with sync_playwright() as pw:
    browser = pw.chromium.launch(
        executable_path=r'C:\Program Files (x86)\Microsoft\Edge\Application\msedge.exe',
        headless=True)
    page = browser.new_page(viewport={'width': 430, 'height': 1400}, device_scale_factor=1)
    errors = []
    page.on('pageerror', lambda e: errors.append(str(e)))

    def route(req):
        url = req.request.url
        if req.request.method == 'POST':
            posted.append(url)
            req.fulfill(status=200, content_type='application/json', body='{"ok":true}')
        elif '/api/profile/status' in url:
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
    page.wait_for_timeout(800)
    page.evaluate('()=>showPage("settings")')
    page.wait_for_timeout(400)

    def toggle(proxy):
        """click the visible switch track (the checkbox itself is visually hidden)"""
        page.locator('#fxNew .listrow[data-tg="%s"] .track' % proxy).click()

    assert page.locator('#fxNew .sectiontitle').count() >= 5, 'sections missing'
    titles = page.locator('#fxNew .sectiontitle').all_inner_texts()
    assert titles[0] == '常用', titles
    assert '灯光' in titles and '驾驶辅助' in titles and '车身与舒适' in titles, titles
    assert '高级' in titles, titles
    assert page.locator('#fxLegacy').is_hidden(), 'flat list still visible'
    assert page.locator('#fxNew').is_visible()

    # 高级 is collapsed by default and opens on demand
    assert page.locator('#fxAdvToggle').is_visible()
    assert page.locator('#fxNew input[data-proxy="bannedCarToggle"]').count() == 0
    page.locator('#fxAdvToggle').click()
    page.wait_for_timeout(200)
    assert page.locator('#fxNew input[data-proxy="bannedCarToggle"]').count() == 1
    page.screenshot(path=str(root / 'artifacts/menu-settings.png'), full_page=True)

    # linkage: 车机免重启 asks before enabling its prerequisites
    page.evaluate('()=>{document.getElementById("bannedCarToggle").checked=false;'
                  'document.getElementById("tlsscRestoreToggle").checked=false;}')
    toggle('ff_eapNr')
    page.wait_for_timeout(300)
    modal = page.locator('#fxLinkModal')
    assert modal.is_visible(), 'linkage prompt did not show'
    assert '需要先开' in page.locator('#fxLinkTitle').inner_text()
    page.locator('#fxLinkOk').click()
    page.wait_for_timeout(700)
    assert '/api/features/banned?enabled=1' in [p.split('p4can.test')[-1] for p in posted], posted
    assert '/api/features/tlssc-restore?enabled=1' in [p.split('p4can.test')[-1] for p in posted], posted

    # linkage: 免确认变道 and 自动转向灯 are exclusive
    posted.clear()
    page.evaluate('()=>{document.getElementById("labUlcNoConfirmToggle").checked=true;}')
    toggle('blinkToggle')
    page.wait_for_timeout(300)
    assert modal.is_visible(), 'exclusive prompt did not show'
    assert '不能同时开' in page.locator('#fxLinkTitle').inner_text()
    page.screenshot(path=str(root / 'artifacts/menu-linkage.png'))
    page.locator('#fxLinkCancel').click()

    browser.close()
    assert not errors, errors
    print('PASS: 设置页 carries the structured menu; 高级 collapsed; 联动 prompts fire and post the prerequisites')
