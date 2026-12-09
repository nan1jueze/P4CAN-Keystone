# -*- coding: utf-8 -*-
"""Update the publish repo docs for the menu restructure and the console work."""
import pathlib, sys

def patch(path, old, new, label):
    p = pathlib.Path(path)
    t = p.read_text(encoding='utf8')
    if t.count(old) != 1:
        print('FAIL %s (found %d)' % (label, t.count(old))); sys.exit(1)
    p.write_text(t.replace(old, new), encoding='utf8', newline='')
    print('ok  %s' % label)


entry = """# P4CAN-Ultra v3.41.1 — 2026-12-08

## 菜单结构化（搬到用户真正在用的页面）

- 之前结构化菜单（常用 / 灯光 / 驾驶辅助 / 车身与舒适 / 高级 + 联动）做在「更多」页，
  而用户默认打开的「设置」页里还是 17 行平铺列表 —— 等于没做。
- 现在结构化菜单搬到**设置**页的「功能」区；平铺的那份留在 DOM 里但隐藏（它是菜单
  背后真实控件的载体），「更多」页只保留研究项。
- 一行可以同时是开关和入口：开关在左、箭头进详细设置
  （方向盘提醒抑制 / 红绿灯与停车标志控制）。
- 修正「加速响应」指向错误面板的问题（原来指向「模式 H」面板）；
  「模式 H 调校」挪进「高级」。
- 代理开关跟随真实控件的可用状态（车型不支持时置灰，而不是点了没反应）。

## 联动补强

- 免确认变道 与 变道自动打转向灯 互斥：撞上时弹窗提醒并代为关掉另一个，
  而不是让用户自己发现功能「没反应」（固件里本来就是这个约束）。
- 车机免重启 → 自动开启「被封车辆」+「恢复 TLSSC」（原有）。
- 关闭「被封车辆」→ 连带关闭「恢复 TLSSC」与「车机免重启」（原有）。

## 串口控制台

- 新增 `DUMP BOOTREC`（与 `GET /api/system/bootrecorder` 同一份开机时间线）与
  `DUMP BATT`（与 `GET /api/battery/stats` 同一份电池数据）：车里没有手机连热点时，
  用 USB 就能把数据取走。
- 固件自己的启动日志不再被当成命令，每行日志回一条 `@ERROR` 的刷屏修掉了：
  现在只回应像命令的行（`LOGGER` / `DUMP` / `STATUS` / `PROFILE` / `HELP` 前缀）。

## 已知限制

- 板子自己访问自己的 web server 走不通：ESP-Hosted 把网络栈拆在 P4 与 C6 两颗芯片上，
  板子开的 socket 够不到对面的 web 服务（回环和热点地址都不应答）。
  所以 HTTP 接口的运行时验证要靠手机连热点，板子这边只有 USB 的 `DUMP` 通道。

"""

p = pathlib.Path('p4can-ultra-repo/CHANGELOG.md')
t = p.read_text(encoding='utf8')
p.write_text(entry + t, encoding='utf8', newline='')
print('ok  changelog entry')

patch('p4can-ultra-repo/README.md',
"""| `DUMP BOOTREC` | 与 `GET /api/system/bootrecorder` 同一份开机时间线（本次 + 上次落盘） |
| `DUMP BATT` | 与 `GET /api/battery/stats` 同一份电池 / 续航数据 |""",
"""| `DUMP BOOTREC` | 与 `GET /api/system/bootrecorder` 同一份开机时间线（本次 + 上次落盘） |
| `DUMP BATT` | 与 `GET /api/battery/stats` 同一份电池 / 续航数据 |

固件自己的启动日志也会走到这个串口。现在只有以 `LOGGER` / `DUMP` / `STATUS` /
`PROFILE` / `HELP` 开头的行才会被当成命令，其余安静忽略。""",
'readme console note')

patch('p4can-ultra-repo/README.md',
"""## 车机免重启（nr5）""",
"""## 菜单结构

- **设置**页的「功能」区就是结构化菜单：常用 / 灯光 / 驾驶辅助 / 车身与舒适 /
  高级（默认折叠）。常用的开关直接开，看不懂的在「高级」里。
- 有关联的项会先提醒再联动：例如打开「车机免重启」会问你要不要一起打开它的两个
  前提项；「免确认变道」与「变道自动打转向灯」互斥，撞上时替你关掉另一个。
- **更多**页只放研究工具（抓包、实验性注入等），不与设置页重复。

## 车机免重启（nr5）""",
'readme menu section')

patch('p4can-ultra-repo/NOTICE.md',
"""- 新增串口 `DUMP BOOTREC` / `DUMP BATT`（车里没有手机连热点时也能取数据）""",
"""- 新增串口 `DUMP BOOTREC` / `DUMP BATT`（车里没有手机连热点时也能取数据）
- 设置页的功能区改为结构化菜单（常用/灯光/驾驶辅助/车身与舒适/高级）+ 联动提醒，
  平铺列表降级为隐藏的真实控件载体；更多页只留研究项""",
'notice menu')
