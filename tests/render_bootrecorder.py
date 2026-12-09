# -*- coding: utf-8 -*-
"""Render check: the boot recorder block fills in, and the nr5 status copy exists.

The nr5 status row lives inside a sealed IIFE and only renders when the page is
linked to the firmware, so it is verified at source level here; the boot recorder
block is the new user-visible surface and is exercised for real.
"""
from pathlib import Path
from playwright.sync_api import sync_playwright
import json
from browser import launch as _launch

root = Path(__file__).resolve().parents[1]
html = (root / 'dashboard_source.html').read_text(encoding='utf8')

# --- source level: nr5 status copy ---------------------------------------
assert "车机已在运行 · 本次上电不再补发（下次上电生效）" in html
assert "· 车机已运行，已停手" in html
assert "if(o.stockSeen)" in html

profile = {'ok': True, 'setupMode': False, 'nvsError': False, 'profile': 3, 'topology': 2,
           'turn': 1, 'canA': 'BODY', 'canB': 'CHASSIS', 'canBusCount': 3,
           'nagSupported': True, 'nagTorqueSupported': True, 'nagTsl9Supported': True,
           'advancedEapSupported': True, 'euUnlockSupported': True, 'pedalMapSupported': True}
snapshot = {'nag': {'torque': 0, 'apActive': False}, 'blink': {'dasStateValid': True, 'dasState': 0},
            'summon': {}, 'cantraffic': {}, 'r79': {}, 's3xy': {'bluetoothEnabled': False}, 'lab3f8': {}}

bootrec = {'current': {
    'resetReason': 1, 'resetName': 'POWERON',
    'rx': [
        {'bus': 0, 'rx': 41234, 'firstRxMs': 190, 'canReadyMs': 174, 'n331': 0, 'first331Ms': 0},
        {'bus': 1, 'rx': 88211, 'firstRxMs': 186, 'canReadyMs': 174, 'n331': 612, 'first331Ms': 4210},
        {'bus': 2, 'rx': 3321, 'firstRxMs': 902, 'canReadyMs': 174, 'n331': 0, 'first331Ms': 0},
    ],
    'firstReplayOkMs': 195, 'firstReplayFailMs': 0,
    'windowOpens': 1, 'windowCloses': 1, 'mcuReboots': 1,
    'ids': [{'bus': 1, 'id': '0x331', 'ms': 4210}],
    'timeline': [
        {'ms': 0, 'k': 'boot', 'a': 0, 'v': 1},
        {'ms': 174, 'k': 'can-ready', 'a': 1, 'v': 174},
        {'ms': 186, 'k': 'bus-alive', 'a': 1, 'v': 186},
        {'ms': 195, 'k': 'replay-ok', 'a': 0, 'v': 195},
        {'ms': 4210, 'k': 'stock-331', 'a': 1, 'v': 4210},
        {'ms': 4210, 'k': 'window-close', 'a': 0, 'v': 4},
        {'ms': 9900, 'k': 'mcu-reboot-suspect', 'a': 0, 'v': 5690},
    ],
}, 'last': None}

with sync_playwright() as pw:
    browser = _launch(pw, headless=True)
    page = browser.new_page(viewport={'width': 430, 'height': 1200}, device_scale_factor=1)
    errors = []
    page.on('pageerror', lambda e: errors.append(str(e)))

    def route(req):
        url = req.request.url
        if '/api/system/bootrecorder' in url:
            req.fulfill(status=200, content_type='application/json', body=json.dumps(bootrec))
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
    page.evaluate('()=>openPanel("panelDiag")')
    page.wait_for_timeout(400)
    page.evaluate('()=>fetchBootRecorder()')
    page.wait_for_timeout(500)

    assert page.locator('#brWhich').inner_text() == '本次上电（实时）', page.locator('#brWhich').inner_text()
    assert 'POWERON' in page.locator('#brReset').inner_text()
    assert '4.21 s' in page.locator('#brBus2').inner_text(), page.locator('#brBus2').inner_text()
    assert page.locator('#brBus1').inner_text().startswith('190 ms'), page.locator('#brBus1').inner_text()
    assert '195 ms' in page.locator('#brReplayOk').inner_text()
    assert page.locator('#brWindows').inner_text() == '1 / 1'
    assert page.locator('#brRbt').inner_text() == '1 次'
    page.evaluate("()=>document.querySelectorAll('details.brTimelineBox').forEach(d=>d.open=true)")
    page.wait_for_timeout(150)
    tl = page.locator('#brTimeline').inner_text()
    assert 'mcu-reboot-suspect' in tl and 'window-close' in tl, tl

    page.screenshot(path=str(root / 'artifacts/diagnostics-boot-recorder.png'), full_page=False)
    browser.close()
    assert not errors, errors
    print('PASS: boot recorder block renders live data; timeline lists the MCU-reboot event; nr5 copy present; no page errors')
