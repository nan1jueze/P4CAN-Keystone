# P4CAN-Ultra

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
| `DUMP PROFILE` | 与 `GET /api/profile/status` 同一份，含实际生效的 CAN 引脚 |
| `LOGGER START PASSIVE` / `LOGGER STOP` | USB CAN 记录器 |

## 主要接口

| 接口 | 说明 |
|---|---|
| `GET /api/system/hwinfo` | 芯片 / PSRAM / Flash / 温度 / Wi-Fi / 蓝牙 / 运行时（只读） |
| `GET /api/battery/stats` | 电池 SOC / SOH / 满充容量 / 车机续航（只读） |
| `GET /api/system/can-gpio` | CAN 引脚映射（读 / 写需重启） |

## 许可

GNU GPL v3.0，见 [LICENSE](LICENSE) 与 [NOTICE.md](NOTICE.md)。
