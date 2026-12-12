# P4CAN-Keystone

Tesla Model 3 / Model Y 的三路原生 CAN 网关固件，跑在 **ESP32-P4** 上。

名字里的 **Keystone** 是拱门顶端那块楔形石 —— 抽掉它整个拱就塌了。这台设备装在车上
干的就是这个活：在车机读配置的那一刻之前把该有的帧铺上去，让它**不用重启**。

> 与 Tesla, Inc. 无任何关联。CAN 注入会影响车辆行为，**只在驻车或封闭场地使用**。
> 详见 [NOTICE.md](NOTICE.md)。

---

## 能做什么

| 功能 | 说明 |
|---|---|
| **车机免重启** | 缓存补丁后的 `0x331`（DAS 配置），每次上电抢在车机锁存之前铺上总线，省掉「每轮上电手动重启车机」 |
| **TLSSC 恢复** | `0x331` byte0 低 6 位强制 `SELF_DRIVING`，让车辆不进入封禁状态 |
| **无限距离召唤** | 把 `0x3DB` 里的手机坐标换成 `0x309` 车辆自身坐标，解除约 30 米的召唤距离限制；默认关闭、跨上电保存，不改写 `0x3DC`，原厂「松手即停」仍然有效，Model Y L 不支持 |
| **三路原生 CAN** | BODY / CHASSIS / PARTY 同时在线，500 kbit/s，独立收发 |
| **免确认变道** | 与「变道自动转向灯」互斥，切换时联动关闭另一个 |
| **灯光控制** | AP 手动远光、远光频闪、后雾灯、动态刹车灯 |
| **NAG 提醒抑制** | 扭矩（`0x370`）与 TSL9（`0x399`）两种方法，A / B / C / H 四种模式，模式 H 可调参 |
| **自动换挡** | V12 `0x229` / V13-V14 `0x678` 协议，自动识别 |
| **S3XY 按键** | BLE 主站，最多 3 个按键，单击 / 双击 / 长按映射到车辆操作 |
| **CAN 抓包** | 三路同时录制，导出 CSV，带进度显示 |
| **只读诊断** | 开机时间线、电池 SOC / SOH、CAN 错误计数、任务栈水位 |

界面是**手机优先**的 Web 应用，板子自己开热点，浏览器直接打开 `http://192.168.4.1`。

---

## 硬件

- **主控**：Waveshare ESP32-P4-WIFI6-POE-ETH（ESP32-P4 + ESP32-C6 协处理器）
- **收发器**：3 × SN65HVD230（3.3 V CAN transceiver）
- **Flash**：32 MB，分区表 `app5M_fat24M_32MB.csv`
- **取电**：手套箱

### 接线

| 物理总线 | 控制器 | TX | RX |
|---|---|---|---|
| CAN 1 · BODY | TWAI 0 | GPIO 4 | GPIO 5 |
| CAN 2 · CHASSIS | TWAI 1 | GPIO 7 | GPIO 8 |
| CAN 3 · PARTY | TWAI 2 | GPIO 2 | GPIO 3 |

引脚定义在 `can_gpio_pure.h` / `pin_config.h`。NVS 里没有 `p4gpio` 记录时
`p4CanGpioLoadAtBoot()` 回落到上面的默认值。接好线用串口 `DUMP PROFILE`
核对实际生效的引脚，别靠猜。

---

## 编译与烧录

需要 [PlatformIO](https://platformio.org/)。`platformio.ini` 已经配好唯一环境 `nr`：

```bash
pio run -e nr                    # 编译
pio run -e nr -t upload          # 通过 USB 烧录
```

工具链：`espressif32@55.3.313`（Arduino-ESP32 3.3.13 / IDF 5.5.6），板型 `esp32-p4_r3`。

### 只刷 app 分区（保留设置）

日常升级不用碰分区表和引导器：

```bash
esptool --chip esp32p4 -p COM3 -b 460800 write_flash -z 0x10000 .pio/build/nr/firmware.bin
```

> 不要刷 `firmware.factory.bin` —— 它含分区表和引导器，会连 NVS 一起重置。

### 改界面之后

`dashboard_source.html` 是页面源码，`index_html.h` 是它压缩后的内嵌副本（**生成物，不要手改**）。
改完页面必须重建：

```bash
python tools/build_dashboard.py
```

它会 gzip 压缩源码并重新生成 `index_html.h`，然后才会被打进固件。

---

## 使用

### 连上设备

1. 上电后板子开热点：**`P4CAN-Keystone-XXXX`**（XXXX 是 MAC 末两字节），默认密码 `12345678`
2. 手机连上后浏览器打开 **`http://192.168.4.1`**
3. 首次启动会要求先选车型（Model Y L / Y Juniper / Y 旧款 / 3 Highland / 3 旧款）——
   选错会导致 CAN 路由和帧字段全错，保存后会重启生效

设备也可以加入你家 Wi-Fi 做中继（`系统 → 无线设置`），这样手机连家里网络也能访问，
中继开着时仍保留自己的热点。

### 界面

手机优先，四个主标签：

| 标签 | 内容 |
|---|---|
| **常用** | 车辆状态、快捷开关、三路总线状态、变道辅助、车机免重启 |
| **驾驶** | 辅助驾驶、驾驶体验相关的进阶功能 |
| **灯光与车身** | 灯光四件套、车身控制 |
| **系统** | 车辆配置、连接、硬件、记录与诊断、重置 |

实验室功能（CAN 抓包、驾驶员监控等研究工具）默认隐藏，在系统页里打开开关才会出现第五个标签。

### 串口命令（115200）

固件接受**不带前缀**的命令，响应以 `@` 开头：

| 命令 | 作用 |
|---|---|
| `STATUS` | 免重启链路状态：`banned / restore / nr / nrValid / stock / stockAge / repOk / burst` 等 |
| `HELP` | 列出可用命令 |
| `DUMP HWINFO` | 同 `GET /api/system/hwinfo` |
| `DUMP PROFILE` | 同 `GET /api/profile/status` |
| `DUMP BOOTREC` | 同 `GET /api/system/bootrecorder`（本次 + 上次落盘的开机时间线）|
| `DUMP BATT` | 同 `GET /api/battery/stats` |
| `LOGGER START PASSIVE` / `LOGGER START ACTIVE` | USB CAN 记录器 |
| `LOGGER STOP` / `LOGGER STATUS` / `LOGGER HELLO` | 记录器控制 |
| `FEAT NR ON` / `FEAT NR OFF` | 开关免重启 |
| `FEAT BANNED ON` / `FEAT BANNED OFF` | 开关「被封车辆」 |
| `FEAT RESTORE ON` / `FEAT RESTORE OFF` | 开关 TLSSC 恢复 |
| `PROFILE <id> [topology] [turn]` | **写入车型并重启**。恢复用：重置后板子停在选车型模式，而仪表盘正是连不上的那个东西时，用它从串口直接把车型写进去 |
| `FACTORY RESET` | 恢复出厂 |

固件自己的启动日志也会走这个串口；不以命令开头的行会被安静忽略。

---

## 车机免重启

### 问题在哪

车机（MCU）**只在自己启动时读一次** DAS 配置并锁存。如果那一刻总线上没有被改过的
`0x331 DAS_autopilotConfig`（byte0 低 6 位 `0x1B`，即 `SELF_DRIVING`），它就锁存
「封禁」状态，然后自己重启去重读 —— 用户看到的就是每轮上电黑屏重启。

上游把 TLSSC Restore 直接标注成 *"Triggers MCU reboot"*，就是这么来的。

### 本项目的做法

把上一次成功补丁过的 `0x331` 载荷缓存进 NVS（每轮上电最多写一次，保护 flash），
然后在上电开一个补发窗口把这条帧铺回总线，**不等车先发**。

当前逻辑（nr8）：

| 时机 | 行为 |
|---|---|
| 上电 / 车辆唤醒 | 开窗口，前 5 秒 20 Hz、之后 10 Hz 补发 |
| 车端自己开始发 `0x331` | **让位**（不补发），窗口保持不动 |
| `0x331` 静默 ≥ 6 秒 | 判定车机重启过 → **恢复补发**，赶在它重新读配置之前铺上去 |
| 窗口到期（60 s / 帧数上限）| 停手，等下一次车辆唤醒 |
| 整车静默 ≥ 60 秒 | 视为睡着：关窗、复位预算，不向休眠总线补发 |

### 怎么判断生效了

`GET /api/feifan/status` 的 `eapNr` 字段，或界面「驾驶 → 车机免重启」那张卡：

| 字段 | 含义 |
|---|---|
| `cacheValid` / `cacheHex` | 是否学到缓存帧、缓存的是什么 |
| `stockRx` | 车端自己发过几次 `0x331` |
| `replayOk` / `replayFail` | 我们成功铺上去几帧 / 失败几次 |
| `replayBusy` | TX 屏障被别的注入占用而让位的次数（不是失败）|
| `windowOpen` / `windowMs` | 窗口状态 |
| `armReason` / `endReason` | 窗口怎么开的（`boot` / `wake`）、怎么结束的 |
| `stockSeen` | 当前是否正在给车端的真帧让位 |

`GET /api/system/bootrecorder`（串口 `DUMP BOOTREC`）记录每条总线第一帧、第一条
`0x331`、第一次补发成功、每次疑似车机重启的时刻 —— 用来区分「我们补晚了」还是
「车机自己在应用配置」。

### 已知边界

- 只在**被封车辆 + TLSSC 恢复**都打开时动作，少一个就不发任何帧
- 只走 CAN B（CHASSIS，`0x331` 的原生路由）；Model Y L 不补发
- 如果车机比本板更早读完配置（板子供电晚于车机启动），任何软件补发都来不及 ——
  那是取电时序问题，不是固件能解决的
- 帧载荷来自静态逆向，**未经真实车辆 CAN 抓包交叉验证**；字段语义变更会影响行为

---

## 主要接口

完整清单见 `tools/check_api_contract.py`（会校验前端调用的每个接口固件都有实现）。

| 接口 | 说明 |
|---|---|
| `GET /api/system/hwinfo` | 芯片 / PSRAM / Flash / 温度 / Wi-Fi / 蓝牙 / 运行时 |
| `GET /api/battery/stats` | 电池 SOC / SOH / 满充容量 / 车机续航 |
| `GET /api/system/bootrecorder` | 上电时间线 |
| `GET /api/feifan/status` | 功能状态总览（含免重启链路）|
| `GET /api/system/can-gpio` | CAN 引脚映射（写需要重启）|
| `GET/POST /api/profile/*` | 车型 / 拓扑 |
| `POST /api/nag/*`、`/api/lighting/*`、`/api/s3xy/*` | 各功能开关 |

---

## 项目结构

```
P4can-unlock-more.ino     组装文件：只放 setup()/loop() 和任务创建
can_runtime.h             CAN RX/TX 任务、总线状态、恢复
can_core.h                TX 屏障、注入闸门、帧组合
vehicle_logic.h           车辆逻辑：TLSSC、R79、NAG、灯光注入
feifan_eap_norestart.h    车机免重启（nr8）
feifan_api.h              功能状态与配置聚合
web_api.h                 HTTP 服务器与全部 /api 路由
dashboard_source.html     界面源码
index_html.h              界面压缩副本（生成物，勿手改）
tests/                    宿主测试 + 渲染测试
tools/                    构建、校验、诊断脚本
*_pure.h                  纯逻辑（无硬件依赖，可宿主测试）
```

约 150 个源文件、4.7 万行 C++。纯逻辑抽在 `*_pure.h` 里，可以直接在 Mac / Linux 上跑测试。

---

## 测试

```bash
python tests/test_dashboard.py     # 页面：脚本语法、DOM id、API 契约、gzip 一致性
node  tests/test_dashboard.js      # 页面行为：车型选择、总线映射、诊断渲染
python tests/check_gutter.py       # 渲染真实页面，抓「文字贴到卡片边缘」
python tools/check_api_contract.py # 前端调用的接口固件是否都有
```

---

## 安全与免责

这是一件**封闭场地调试工具**，不是消费品：

- CAN 注入会让车辆执行你并不期待的动作。误操作、帧字段理解错误、车型选错都可能造成
  车辆异常甚至事故
- 修改 `0x331` / `0x399` / `0x3FD` 等 DAS 相关帧会影响辅助驾驶行为
- 作者不对任何因使用本固件造成的车辆损坏、人身伤害或保修失效负责
- 请确认你所在地的法律法规允许此类修改

安全设计上的取舍：本固件**不会**为了降温而关闭 Wi-Fi、也不会进入深度睡眠 ——
装车之后必须始终能连上。宁可降频，也不接受失联。

---

## 支持 / Support

如果这个项目帮到了你，欢迎请作者喝杯咖啡。扫码直接转到作者本人账户，金额随意：

<p align="center">
  <img src="assets/wechat-qr.png" width="200" alt="微信支付收款码">
  &#8194;&#8194;
  <img src="assets/alipay-qr.png" width="200" alt="支付宝收款码">
</p>

*赞赏是自愿的 —— 它不会解锁任何功能，也不会影响固件的任何行为。*

---

## 许可与致谢

**GNU GPL v3.0**，见 [LICENSE](LICENSE)。

本项目建立在这些开源工作之上（均为 GPL-3.0），完整署名见 [NOTICE.md](NOTICE.md)：

- [06066060606060/P4can-universal-unlock](https://github.com/06066060606060/P4can-universal-unlock) — 上游基线 P4-CAN Universal v3.29.3
- [baicyber/P4can-No-Reboot](https://github.com/baicyber/P4can-No-Reboot) — TLSSC 免重启最初实现
- [Kaiser-DMr/p4can-firmware-ban-reboot-fix](https://github.com/Kaiser-DMr/p4can-firmware-ban-reboot-fix) — 免重启根因分析与 eapnr5/7 规则
- [CARyanChan/P4can-universal-noreboot](https://github.com/CARyanChan/P4can-universal-noreboot) — 实车验证的参考实现
