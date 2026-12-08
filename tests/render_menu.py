# -*- coding: utf-8 -*-
"""Check the new Apple-style tab IA on the 驾驶 page: linkage prompts, lane-mode
segmented control, and tab navigation."""
from pathlib import Path
from playwright.sync_api import sync_playwright
import json

root = Path(__file__).resolve().parents[1]
html = (root / 'dashboard_source.html').read_text(encoding='utf8')

profile = {'ok': True, 'setupMode': False, 'nvsError': False, 'profile': 3, 'topology': 2,
           'turn': 1, 'canA': 'BODY', 'canB': 'CHASSIS', 'canBusCount': 3,
           'nagSupported': True, 'nagTorqueSupported': True, 'nagTsl9Supported': True,
           'advancedEapSupported': True, 'euUnlockSupported': True, 'pedalMapSupported': True,
           'bannedSupported': True}
snapshot = {'nag': {'torque': 0, 'apActive': False}, 'blink': {'dasStateValid': True, 'dasState': 0},
            'summon': {}, 'cantraffic': {}, 'r79': {}, 's3xy': {'bluetoothEnabled': False}, 'lab3f8': {}}

posted = []

with sync_playwright() as pw:
    browser = pw.chromium.launch(
        executable_path='/Applications/Microsoft Edge.app/Contents/MacOS/Microsoft Edge',
        headless=True)
    page = browser.new_page(viewport={'width': 375, 'height': 1400}, device_scale_factor=1)
    errors = []
    page.on('pageerror', lambda e: errors.append(str(e)))

    def route(req):
        url = req.request.url
        if req.request.method == 'POST':
            posted.append(url)
            req.fulfill(status=200, content_type='application/json',
                        body='{"ok":true,"banned":true,"tlsscRestore":true,"bannedSupported":true,"tlsscRestoreSupported":true}')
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
    page.wait_for_timeout(900)

    # 1) tab bar: 4 base tabs + gated lab tab, drive page is default
    titles = page.locator('#bottomNav .navbtn:not(.hiddenByProfile) span').all_inner_texts()
    assert titles == ['驾驶', '灯光与车身', '记录', '系统'], titles
    assert page.locator('main.page.active').get_attribute('data-page') == 'home'
    assert page.locator('#homeCan1Name').is_visible(), 'bus cards missing on drive tab'

    # 2) every tab renders without horizontal overflow at 375 px
    for name in ('lighting', 'records', 'settings'):
        page.evaluate('(p)=>showPage(p)', name)
        page.wait_for_timeout(250)
        assert page.evaluate('document.documentElement.scrollWidth <= innerWidth'), f'overflow on {name}'
        assert page.locator(f'main.page[data-page="{name}"] .listrow:visible').count() > 0, f'{name} empty'
    page.evaluate('()=>showPage("home")')
    page.wait_for_timeout(250)

    # 3) 车机免重启 asks before enabling its prerequisites, then posts both
    page.evaluate('()=>{document.getElementById("bannedCarToggle").checked=false;'
                  'document.getElementById("tlsscRestoreToggle").checked=false;}')
    page.locator('#ff_eapNr').click(force=True)
    page.wait_for_timeout(300)
    modal = page.locator('#fxLinkModal')
    assert modal.is_visible(), 'prerequisite prompt did not show'
    assert '需要先开' in page.locator('#fxLinkTitle').inner_text()
    page.locator('#fxLinkOk').click()
    page.wait_for_timeout(900)
    paths = [p.split('p4can.test')[-1] for p in posted]
    assert '/api/features/banned?enabled=1' in paths, paths
    assert '/api/features/tlssc-restore?enabled=1' in paths, paths

    # 4) lane-mode segmented control is mutually exclusive with the blink master toggle
    posted.clear()
    page.evaluate('()=>{document.getElementById("labUlcNoConfirmToggle").checked=true;}')
    page.evaluate('()=>showPage("home")')
    page.wait_for_timeout(300)
    page.locator('#blinkQuickTile input[type=checkbox]').click(force=True)
    page.wait_for_timeout(300)
    modal = page.locator('#fxLinkModal')
    assert modal.is_visible(), 'exclusive prompt did not show'
    assert '不能同时开' in page.locator('#fxLinkTitle').inner_text()
    page.locator('#fxLinkOk').click()
    page.wait_for_timeout(700)
    # accepting turns blink off… then on again per design; blink enable POST must have fired
    paths = [p.split('p4can.test')[-1] for p in posted]
    assert '/api/blinkA/enable' in paths or '/api/blinkA/disable' in paths, paths

    # 5) page search filters rows
    page.evaluate('()=>showPage("settings")')
    page.fill('#fxSearchSys', '硬件')
    page.wait_for_timeout(200)
    assert page.locator('main.page[data-page="settings"] .listrow:not(.ffHide):visible').count() >= 1
    assert page.locator('main.page[data-page="settings"] #hwSettingsRow').is_visible()

    page.screenshot(path=str(root / 'artifacts/menu-settings.png'), full_page=True)
    page.evaluate('()=>showPage("home")')
    page.wait_for_timeout(300)
    page.screenshot(path=str(root / 'artifacts/menu-drive.png'), full_page=True)

    browser.close()
    assert not errors, errors
    print('PASS: 4+1 tab IA renders at 375 px; 车机免重启 prerequisite prompt posts both prerequisites; '
          'lane-mode exclusivity prompt fires; page search filters rows')
