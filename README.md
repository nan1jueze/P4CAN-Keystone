# P4CAN-Keystone

ESP32-P4 三路 CAN 手套箱单元固件（Tesla Model 3 / Model Y）。
基于 **P4-CAN Universal v3.29.3**（`P4can-unlock-more` / `P4can-No-Reboot` 一脉）修改，
硬件为 **Waveshare ESP32-P4-WIFI6-POE-ETH + 3× SN65HVD230**。

> 本项目与 Tesla, Inc. 无关联。CAN 注入有风险，请只在驻车或封闭场地使用。
> 详见 [NOTICE.md](NOTICE.md)。

## 接线（本单元）

| 物理总线 | 控制器 | TX | RX |
|---|---|---|---|
| CAN 1 BODY | TWAI 0 | GPIO 4 | GPIO 5 |
| CAN 2 CHASSIS | TWAI 1 | GPIO 7 | GPIO 8 |
| CAN 3 PARTY | TWAI 2 | GPIO 2 | GPIO 3 |

`can_gpio_pure.h` 与 `pin_config.h` 都写了这套引脚；NVS 里没有 `p4gpio` 记录时
`p4CanGpioLoadAtBoot()` 回落到它。串口 `DUMP PROFILE` 可以核对实际生效的引脚。

## 版本号

自成体系，规则写在 `P4can-unlock-more.ino` 的 `FW_VERSION` 注释里：

- 末位每改一次 +1；末位满 10 → 末位归 0、中间位 +1；中间位满 50 → 主版本 +1
- 例：`3.39.3 → 3.39.4 … 3.39.9 → 3.40.0 … 3.49.9 → 4.0.0`
- 用 `python tools/bump_version.py` 递增，不要手改

## 编译

PlatformIO（`platformio.ini` 已配好）：

```bash
pio run -e nr            # 编译
pio run -e nr -t upload  # 刷写（USB）
```

环境：`espressif32@55.3.313`（Arduino-ESP32 3.3.13 / IDF 5.5.6），
`esp32-p4_r3`，32 MB flash，分区 `app5M_fat24M_32MB`。

改完 `dashboard_source.html` 后必须重新生成内嵌页面：

```bash
python tools/build_dashboard.py
```

## 只刷 app 分区（保留设置）

```bash
esptool --chip esp32p4 -p COM3 -b 460800 write_flash -z 0x10000 .pio/build/nr/firmware.bin
```

不要刷 `firmware.factory.bin`（含分区表与引导器）。

## 串口命令（115200）

| 命令 | 作用 |
|---|---|
| `STATUS` | 免重启链路状态：`banned / restore / nr / nrValid / stock / repOk / burst` 等 |
| `DUMP HWINFO` | 与 `GET /api/system/hwinfo` 同一份硬件状态 |
| `DUMP BOOTREC` | 与 `GET /api/system/bootrecorder` 同一份开机时间线（本次 + 上次落盘） |
| `DUMP BATT` | 与 `GET /api/battery/stats` 同一份电池 / 续航数据 |

固件自己的启动日志也会走到这个串口。现在只有以 `LOGGER` / `DUMP` / `STATUS` /
`PROFILE` / `HELP` 开头的行才会被当成命令，其余安静忽略。
| `DUMP PROFILE` | 与 `GET /api/profile/status` 同一份，含实际生效的 CAN 引脚 |
| `LOGGER START PASSIVE` / `LOGGER STOP` | USB CAN 记录器 |

## 主要接口

| 接口 | 说明 |
|---|---|
| `GET /api/system/hwinfo` | 芯片 / PSRAM / Flash / 温度 / Wi-Fi / 蓝牙 / 运行时（只读） |
| `GET /api/battery/stats` | 电池 SOC / SOH / 满充容量 / 车机续航（只读） |
| `GET /api/system/bootrecorder` | 上电时间线：每条总线首帧、首条 0x331、补发时刻、疑似车机重启（只读） |
| `GET /api/system/can-gpio` | CAN 引脚映射（读 / 写需重启） |

## 菜单结构

- **设置**页的「功能」区就是结构化菜单：常用 / 灯光 / 驾驶辅助 / 车身与舒适 /
  高级（默认折叠）。常用的开关直接开，看不懂的在「高级」里。
- 有关联的项会先提醒再联动：例如打开「车机免重启」会问你要不要一起打开它的两个
  前提项；「免确认变道」与「变道自动打转向灯」互斥，撞上时替你关掉另一个。
- **更多**页只放研究工具（抓包、实验性注入等），不与设置页重复。

## 车机免重启（nr5）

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

## 许可

GNU GPL v3.0，见 [LICENSE](LICENSE) 与 [NOTICE.md](NOTICE.md)。
