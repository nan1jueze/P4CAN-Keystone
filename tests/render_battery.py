# -*- coding: utf-8 -*-
"""Render check: the battery line and the Diagnostics battery block fill in."""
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

batt_real = {'ok': True, 'batterySoc': 78.4, 'socStatus': 'OK', 'socSource': 'BMS_0x292',
             'socAgeMs': 420, 'healthPct': 96.2, 'healthRawPct': 96.8, 'healthStatus': 'OK',
             'fullPackKwh': 75.0, 'beginningOfLifeKwh': 75.0, 'nominalRemainingKwh': 58.9,
             'bufferKwh': 0.0, 'energyStatus': 'OK', 'fullChargeComplete': False,
             'rx292': 900, 'rx352': 900, 'bad292': 0, 'bad352': 0,
             'lastBadReason': 'OK', 'lastBadId': 0,
             'uiRangeKm': 412, 'uiSocPct': 79, 'rangeKm': 412, 'rangeEstimated': False}

batt_est = {'ok': True, 'batterySoc': 51.0, 'socStatus': 'OK', 'socSource': 'BMS_0x292',
            'socAgeMs': 900, 'healthPct': None, 'healthStatus': 'UNKNOWN',
            'fullPackKwh': None, 'nominalRemainingKwh': 41.2, 'energyStatus': 'OK',
            'uiRangeKm': None, 'uiSocPct': None, 'rangeKm': 259, 'rangeEstimated': True}

with sync_playwright() as pw:
    browser = pw.chromium.launch(
        executable_path='/Applications/Microsoft Edge.app/Contents/MacOS/Microsoft Edge',
        headless=True)
    page = browser.new_page(viewport={'width': 430, 'height': 1200}, device_scale_factor=1)
    errors = []
    page.on('pageerror', lambda e: errors.append(str(e)))
    state = {'batt': batt_real}

    def route(req):
        url = req.request.url
        if '/api/battery/stats' in url:
            req.fulfill(status=200, content_type='application/json', body=json.dumps(state['batt']))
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
    page.evaluate('()=>fetchBattery(true)')
    page.wait_for_timeout(400)

    line = page.locator('#homeBatteryLine').inner_text()
    assert '电量 78%' in line, line
    assert '续航 412 km' in line, line
    assert '估算' not in line, line
    assert '健康 96%' in line, line

    page.evaluate('()=>openPanel("panelDiag")')
    page.wait_for_timeout(300)
    page.evaluate('()=>fetchBattery(true)')
    page.wait_for_timeout(400)
    assert page.locator('#battSoc').inner_text() == '78.4%'
    assert page.locator('#battUiSoc').inner_text() == '79%'
    assert page.locator('#battRange').inner_text() == '412 km'
    assert page.locator('#battHealth').inner_text() == '96.2%'
    assert '75 kWh' in page.locator('#battEnergy').inner_text()
    assert 'BMS_0x292' in page.locator('#battSource').inner_text()

    # fallback: estimate must be labelled as such
    state['batt'] = batt_est
    page.evaluate('()=>fetchBattery(true)')
    page.wait_for_timeout(400)
    line = page.locator('#homeBatteryLine').inner_text()
    assert '续航 259 km（估算）' in line, line
    assert '健康' not in line, line
    assert page.locator('#battRange').inner_text() == '259 km（估算）'

    page.screenshot(path=str(root / 'artifacts/home-battery.png'))
    browser.close()
    assert not errors, errors
    print('PASS: home battery line and Diagnostics battery block render; estimate is labelled')
