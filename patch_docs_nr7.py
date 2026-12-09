# -*- coding: utf-8 -*-
"""Document the nr7 port in the publish repo."""
import pathlib, sys

entry = """# P4CAN-Ultra v3.41.8 — 2026-12-09

## 免重启 nr7：移植「实测不重启」的版本

参考并移植了 [VictorHall6055/P4can-universal-noreboot-plus](https://github.com/VictorHall6055/P4can-universal-noreboot-plus)
（实测能防重启的那份）的三处关键差别：

1. **新鲜度掩码**（这才是根因）：我们补发 0x331 时用的是 `CAN_TX_FRESH_BOTH`，
   要求三路总线都「新鲜」。车刚醒时另外两路还睡着，于是每一帧补丁帧都被判
   `gate-closed`，改过的 0x331 **根本没上总线**，车机读到的仍是原厂那帧「封禁」
   → 锁存 → 重启（要重启两次才稳住，正对应「2 次重启后稳住、TLSSC 正常」）。
   上游只用 `CAN_TX_FRESH_VH`：这一帧走 CAN B，绝不能因为等 CAN A 醒而挡掉唤醒窗口。
2. **让位条件**：我们以前只要「看见车发了 0x331」就停止补发，哪怕我们的改写帧
   被 TX 屏障挡掉了。现在改成：只有**上一次改写真的发出去了**才让位；
   改写一旦失败，补发立刻接管（`tlsscRestoreEchoOk`）。
3. **最高优先级发送**：补发最多等 5 ms 拿 TX 屏障。灯光/领航等周期性注入都是
   0 ms 抢锁、抢不到就跳过，所以补发实际排在它们前面。

另外修掉了 `DUMP BOOTREC` 一次 printf 几 KB 会把 usbCAN 任务栈撑爆导致 PANIC 的问题
（改成分片打印 + 任务栈 4K→8K）。

## 工具链与测试

- 修复 Windows 上 PlatformIO 卡在 "Failed to install Python dependencies"：
  平台脚本在联网时会用 uv 补装 penv 依赖，失败就退出 2。用
  `PLATFORMIO_OFFLINE=1` 跳过这一步即可（依赖本来就装好了）。
- 上游带来的测试写死了 macOS 的 Edge 路径 → 新增 `tests/browser.py` 跨平台查找浏览器。
- TinyCrypt 源码在 Windows 检出后被换成 CRLF，哈希对不上上游清单 →
  统一回 LF，并用 `.gitattributes` 固定换行符。

"""

p = pathlib.Path('p4can-ultra-repo/CHANGELOG.md')
t = p.read_text(encoding='utf8')
p.write_text(entry + t, encoding='utf8', newline='')
print('ok changelog')

# NOTICE: 记录这次的移植
n = pathlib.Path('p4can-ultra-repo/NOTICE.md')
t = n.read_text(encoding='utf8')
old = "- 界面按第一性原则重写：首页=状态+车况+常用开关+总线，功能页=分组开关，\n  设置页=系统项；导航收敛为 首页/功能/设置"
new = old + "\n- 免重启 nr7：移植 VictorHall6055/P4can-universal-noreboot-plus（实测不重启）的\n  VH 新鲜度掩码、改写成功才让位、最高优先级发送三处做法"
if t.count(old) == 1:
    t = t.replace(old, new)
    n.write_text(t, encoding='utf8', newline='')
    print('ok notice')
else:
    print('note notice anchor not found')
