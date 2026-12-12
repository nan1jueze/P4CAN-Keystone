# 第三方来源与署名

本仓库是在下列开源项目之上修改/合并而来，均为 **GNU GPL v3.0**。

| 来源 | 用途 | 许可 |
|---|---|---|
| [06066060606060/P4can-universal-unlock](https://github.com/06066060606060/P4can-universal-unlock) | 上游基线：P4-CAN Universal v3.29.3 的全部功能与架构 | GPL-3.0 |
| [baicyber/P4can-No-Reboot](https://github.com/baicyber/P4can-No-Reboot) | `v3.29.3-kl22` 基线（`platformio.ini` 注释里写明），含 TLSSC 免重启的最初实现；无限距离召唤（`0x309` → `0x3DB` 坐标替换）方案也出自这里 | GPL-3.0 |
| [i520e3e4/p4can-unlock-more](https://github.com/i520e3e4/p4can-unlock-more) | `P4can-unlock-more.ino` 的来源工程 | GPL-3.0 |
| [Kaiser-DMr/p4can-firmware-ban-reboot-fix](https://github.com/Kaiser-DMr/p4can-firmware-ban-reboot-fix) | `battery_pure.h` / `battery_runtime.h`（batt2：只读 SOC/SOH 解析） | GPL-3.0 |
| [lipanlp/Tesla-P4CAN-Ultra](https://github.com/lipanlp/Tesla-P4CAN-Ultra) | `summon_range_unlock.h` / `summon_range_unlock_pure.h`（无限距离召唤：RX 观测、TX 注入、NVS 开关与统计；纯逻辑与安全闸门按本仓库惯例重写） | GPL-3.0 |

## 本仓库相对上游的改动（摘要）

- 车型引脚映射改为本单元接线（BODY 4/5、CHASSIS 7/8、PARTY 2/3）
- 串口诊断保留在 UART0（CH343），去掉上游要求「诊断关闭 + CDC on boot」的两个 `#error` 闸门
- TLSSC 免重启重写（`feifan_eap_norestart.h`）：真实 DLC 缓存、180 s 窗口、前 5 s 20 Hz、
  让位不关窗、有界重开、睡醒重开、上电抢发、疑似车机重启事件缓冲
- 上电抢发（nr4）：CAN 提前安装 + 首帧抢发，总线未活不硬发
- 免重启 nr5：车端自己发 0x331 即停手，不再因 0x331 静默重开窗口（修「重启完再重启」）
- 新增开机记录器 `boot_recorder.h`：上电 120 s 内的总线/补发/疑似车机重启时间线
  （`GET /api/system/bootrecorder`，串口 `DUMP BOOTREC`）
- 新增只读硬件状态接口 `GET /api/system/hwinfo`（串口 `DUMP HWINFO`）
- 新增电池只读接口 `GET /api/battery/stats`（0x292 / 0x352 / 0x33A），仪表盘首页与诊断页显示
- 新增无限距离召唤（`summon_range_unlock.h` / `summon_range_unlock_pure.h`）：用 `0x309`
  车辆自身坐标替换 `0x3DB` 里的手机坐标，收到原厂帧立即回显并在新鲜期内以 10 Hz 补发；
  默认关闭、跨上电保存，不改写 `0x3DC`，不绕过原厂松手即停，Model Y L 不支持
  （`GET /api/summon-range/stats`、`POST /api/summon-range/update`，界面「驾驶 → 无限距离召唤」）
- 新增串口 `DUMP BOOTREC` / `DUMP BATT`（车里没有手机连热点时也能取数据）
- 设置页的功能区改为结构化菜单（常用/灯光/驾驶辅助/车身与舒适/高级）+ 联动提醒，
  平铺列表降级为隐藏的真实控件载体；更多页只留研究项
- 仪表盘全中文（保留专业术语）
- 版本号自成体系（见 README）

## 声明

本项目与 Tesla, Inc. 无任何关联，未获其认可或支持。Tesla、Model 3、Model Y、
Model S、Model X 为 Tesla 的商标。修改车辆 CAN 总线配置可能违反当地法规、
影响车辆质保甚至造成安全风险，**一切后果由使用者自行承担**；请仅在封闭场地 /
个人车辆上用于研究与学习。

本仓库**不包含任何车辆渲染图**（曾试验性引入、已全部移除）。
