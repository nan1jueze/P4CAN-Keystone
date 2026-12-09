# -*- coding: utf-8 -*-
"""Update the publish repo docs for v3.40.7."""
import pathlib, sys

def patch(path, old, new, label):
    p = pathlib.Path(path)
    t = p.read_text(encoding='utf8')
    if t.count(old) != 1:
        print('FAIL %s (found %d)' % (label, t.count(old))); sys.exit(1)
    p.write_text(t.replace(old, new), encoding='utf8', newline='')
    print('ok  %s' % label)


# ── README: 串口命令表 ────────────────────────────────────────────────
patch('README.md',
"""| `STATUS` | 免重启链路状态：`banned / restore / nr / nrValid / stock / repOk / burst` 等 |
| `DUMP HWINFO` | 与 `GET /api/system/hwinfo` 同一份硬件状态 |""",
"""| `STATUS` | 免重启链路状态：`banned / restore / nr / nrValid / stock / repOk / burst` 等 |
| `DUMP HWINFO` | 与 `GET /api/system/hwinfo` 同一份硬件状态 |
| `DUMP BOOTREC` | 与 `GET /api/system/bootrecorder` 同一份开机时间线（本次 + 上次落盘） |
| `DUMP BATT` | 与 `GET /api/battery/stats` 同一份电池 / 续航数据 |""",
'readme console table')

# ── README: 接口表 ───────────────────────────────────────────────────
patch('README.md',
"""| `GET /api/battery/stats` | 电池 SOC / SOH / 满充容量 / 车机续航（只读） |""",
"""| `GET /api/battery/stats` | 电池 SOC / SOH / 满充容量 / 车机续航（只读） |
| `GET /api/system/bootrecorder` | 上电时间线：每条总线首帧、首条 0x331、补发时刻、疑似车机重启（只读） |""",
'readme api table')

# ── README: 免重启说明 ───────────────────────────────────────────────
patch('README.md',
"""## 许可""",
"""## 车机免重启（nr5）

车机（MCU）在启动时读一次 DAS 配置，锁存到「封禁」就会自己重启去重读。
本固件的免重启做法是：在车机读到配置之前，就把一条改过字节的 `0x331`
（SELF_DRIVING）铺到总线上。

**nr5 修正的关键点**：车端一旦开始自己发 `0x331`，说明车机已经起来了。
这时候继续往总线上铺补丁帧，车机在运行中看到 DAS 配置变化会**再重启一次**。
旧逻辑把「0x331 静默 6 秒」当成「该重新铺帧了」，于是把一次重启放大成两次。

现在的行为：

- 车端自己发 `0x331` → **立刻停手**，不再补发
- `0x331` 静默 → 只记录事件，**不再**触发重开窗口
- 唯一例外：车机重启发生在「距上次补发 ≥60 秒」之后，且每个唤醒周期最多再补一次
- 整车睡着（总线静默 ≥60 s）后复位，下一轮唤醒重新允许补发

判断「到底是我们补晚了还是车机自己在重启」用 `GET /api/system/bootrecorder`
（串口 `DUMP BOOTREC`）：它会记下每条总线第一次收到报文、第一次收到 `0x331`、
我们第一次补发成功的时刻，以及每次疑似车机重启。

## 许可""",
'readme nr5 section')

# ── NOTICE: 改动摘要 ─────────────────────────────────────────────────
patch('NOTICE.md',
"""- 上电抢发（nr4）：CAN 提前安装 + 首帧抢发，总线未活不硬发""",
"""- 上电抢发（nr4）：CAN 提前安装 + 首帧抢发，总线未活不硬发
- 免重启 nr5：车端自己发 0x331 即停手，不再因 0x331 静默重开窗口（修「重启完再重启」）
- 新增开机记录器 `boot_recorder.h`：上电 120 s 内的总线/补发/疑似车机重启时间线
  （`GET /api/system/bootrecorder`，串口 `DUMP BOOTREC`）""",
'notice changes')

patch('NOTICE.md',
"""- 新增电池只读接口 `GET /api/battery/stats`（0x292 / 0x352 / 0x33A）""",
"""- 新增电池只读接口 `GET /api/battery/stats`（0x292 / 0x352 / 0x33A），仪表盘首页与诊断页显示
- 新增串口 `DUMP BOOTREC` / `DUMP BATT`（车里没有手机连热点时也能取数据）""",
'notice battery')

# ── CHANGELOG: 新版本条目 ────────────────────────────────────────────
p = pathlib.Path('CHANGELOG.md')
t = p.read_text(encoding='utf8')
entry = """# P4CAN-Ultra v3.40.7 — 2026-12-08

## 免重启 nr5 —— 修「车机重启完又重启」

- 车端一旦自己发 `0x331`（= 车机已起来）就**关窗停手**，不再只是让位。
  车机在运行中看到 DAS 配置变化会重启去重读，继续铺补丁帧就等于反复触发重启。
- `0x331` 静默 ≥6 s 只记事件，不再触发重开窗口。
- 唯一例外：车机重启发生在距上次补发 ≥60 s 之后，且每个唤醒周期最多再补一次。
- 上电抢发同样加了保护：车机已运行就不再发。
- 整车睡着（总线静默 ≥60 s）后复位，下一轮唤醒重新允许补发。

## 开机记录器

- 新增 `boot_recorder.h`：只读观测，不发任何帧。
- 记录上电 120 s 内：每条总线首次收到报文、首次收到 `0x331`、我们首次补发成功/失败、
  每次补发窗口的开合与原因、疑似车机重启事件、每条总线前 48 个 CAN ID 的首次出现时刻。
- 上电 120 s 后落一份摘要进 NVS（`bootrec/last`），断电也在。
- 暴露为 `GET /api/system/bootrecorder`（诊断页「开机记录」区块）与串口 `DUMP BOOTREC`。
- 时间线用「setup 起点」为 0，与串口 `[BOOT] ... at N ms` 同一把尺。

## 仪表盘

- 电池 / 续航：首页一行（电量 · 续航 · 健康度），诊断页完整明细。
  续航优先用车机自己的读数（`0x33A`），拿不到才估算并标注「估算」。
- 界面文案补齐中文：S3XY 设备页、全部确认弹窗、NAG 模式说明、模式 H 说明、
  抓包状态、恢复出厂设置说明、错误提示。保留专业术语与协议字段名。
- 固件回话里的英文错误码仍按英文比较（协议值），显示时经 `zhErr()` 转成中文。

## 工具与回归门禁

- `tools/check_api_contract.py`：界面调用的每个 `/api` 路径，固件里必须真的有路由。
- `tools/scan_zh_keys.py`：禁止把中文写进数据键或比较值（防止翻译改坏逻辑）。
- `tools/scan_api_urls.py`：禁止 API URL 里出现中文。
- `tests/render_bootrecorder.py`、`tests/render_battery.py`：真实浏览器渲染验证。

"""
p.write_text(entry + t, encoding='utf8', newline='')
print('ok  changelog entry')
