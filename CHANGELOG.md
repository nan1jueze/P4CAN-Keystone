# 更名说明

本项目的名字从 **P4CAN-Ultra** 改为 **P4CAN-Keystone**。

原因很直接：社区里已经有同名的项目在用（`lipanlp/Tesla-P4CAN-Ultra`），
再叫下去只会让人分不清哪个是哪个。Keystone 意为「拱心石」—— 石拱门顶端那块
抽掉就整体垮塌的楔形石，对应本项目最看重的稳定与不重启。

改名影响：

- 设备 AP 默认名从 `P4CAN-Ultra-XXXX` 变为 `P4CAN-Keystone-XXXX`。已经存过
  旧默认名的设备升级后会自动切到新默认名（旧默认名被当作「用户没改过」处理），
  所以手机需要重连一次；用户自己改过 AP 名的则完全不受影响。
- 界面标题、iPhone 主屏名称、串口日志前缀、BLE 主机名同步更新。
- HTTP 响应头 `X-P4CAN-Ultra-CSV-Rows` **保持不变**：它是协议字段而不是品牌，
  外部工具（如 P4CAN Companion）可能依赖它。
- 以下历史条目保留原名，它们记录的是改名之前发生的事。

---

# P4CAN-Keystone v3.42.0 — 2026-12-10

首个以 **P4CAN-Keystone** 名义发布的版本（改名缘由见文首「更名说明」），也是首个提供 OTA 安装包（`POST /update` 可直接刷写）的版本。

## 车机免重启（nr8）

修复「休眠唤醒后车机重启两次」。nr5–nr7 的逻辑是：车端一旦发出自己的 `0x331` 就关闭补发窗口并置起 `stockSeenCycle`，而这个标志只在整车静默 60 秒后才清除——车一直醒着就永远不会再补发。车机若在中途自行重启，读到的又是原厂「封禁」配置，于是再重启一次。

现在：`0x331` 静默满 6 秒（判定为车机重启）不再关闭窗口，窗口内允许恢复补发，赶在车机重读配置之前把改过的帧铺上总线。已到期的窗口仍等下一次车辆唤醒，不主动重开（避开 nr3/nr4「重开一次换一次重启」的老问题）。

## 更名为 P4CAN-Keystone

- 设备 AP 默认名 `P4CAN-Ultra-XXXX` → `P4CAN-Keystone-XXXX`。存过旧默认名的设备升级后自动切换，**升级后需重连一次 Wi-Fi**。
- 界面标题、iPhone 主屏名称、串口日志前缀、BLE 主机名同步更新。
- HTTP 响应头 `X-P4CAN-Ultra-CSV-Rows` 保持不变（协议字段，外部工具可能依赖）。

## OTA 安装包

本 release 附 `P4CAN-Keystone-v3.42.0.bin`（app 二进制，约 1.7 MB）。分区表为双 OTA 槽（app0/app1 各 5 MB）+ otadata：写入非活动槽、校验通过后重启切换，失败自动回滚到原固件。也可在设备网页「系统 → 固件更新」里直接上传。

---

# P4CAN-Ultra v3.41.9 — 2026-12-09

## 界面反馈：所有写操作都要有结果

之前应用里**根本没有 toast**，反馈只有三种：整屏重连页、逐项的「已保存」小字、
以及 alert/confirm。结果是一堆写操作「点了没反应」：

- 改 Wi-Fi 名称密码时，SSID / 密码长度不合法是直接 `return` —— 连提示都没有，
  看起来就像按钮坏了；
- 设备拒绝写入（`ok:false`）或网络失败时，多数处理把错误吞掉，用户完全看不到；
- 成功时除了 Wi-Fi 那一处，其余都没有任何提示。

现在：

- 新增 **iOS 风格提示条**（毛玻璃胶囊 + `cubic-bezier(.32,.72,0,1)` 弹性缓动，
  2.8 秒自动消失）；
- `post()` 统一兜底：任何写失败都会提示一次，并把**设备自己的错误原因**
  （如 `nvs-write`）带出来，而不是只丢一个 HTTP 状态码；
- Wi-Fi 应用补齐三段反馈：长度不合法说清要求、保存成功说明在重建热点、
  与当前设置相同时明确说「无需改动」；
- 中继关闭、Wi-Fi 名称/密码的提示都写明**只重建热点，CAN / 蓝牙 / 车机都不重启**
  （固件本来就是这样：只重建 SoftAP，不整机重启）。

## 返回动效改成苹果那一版

- 原来返回时面板只滑出 30% 并淡出，读起来是「突然消失」；
- 现在整屏向右滑出（iOS 的 pop 手势），面板左侧带一层柔和阴影，
  读起来是一张浮在页面上的卡片；返回按钮加按压缩放反馈。

## 哪些操作需要重启（固件行为，已核对）

| 操作 | 需要整机重启吗 |
|---|---|
| 改 Wi-Fi 名称 / 密码 | **不**，只重建热点，CAN / 蓝牙 / 车机不受影响 |
| Wi-Fi 中继（上游）加入 / 退出 | **不** |
| 被封车辆 / 恢复 TLSSC / 车机免重启 开关 | **不**，写 NVS，下次上电生效 |
| CAN GPIO 改引脚 | **要**，界面本来就标了「重启后生效」 |
| 固件更新 / 重启 / 恢复出厂 | **要** |

# P4CAN-Ultra v3.41.8 — 2026-12-09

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

# P4CAN-Ultra v3.41.1 — 2026-12-08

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

# P4CAN-Ultra v3.40.7 — 2026-12-08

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

# P4-CAN Universal v3.29.3 — 2026-10-27

- Backport Espressif's complete P4 TinyCrypt ECC fix (`9fd7cb7e606a06111e1b14be7f4e00d77d9cf3dd`) as package-owned C objects. Correct native/peripheral conversion and regularized 257-bit ECDH handling associated with peer DHKey Check Failed (`1291`). Keep Secure Connections, native randomness and bonding enabled.
- Check the actual linked NimBLE DHKey path with the Bluetooth Core known-answer vector before allowing BLE operations. A failure stops the host and blocks pairing for the boot; API statistics retain the check result.
- Verify final ELF/map ownership and reject the old SDK ECC archive members before OTA artifact publication. Add actual-C arithmetic regressions, original-code failure evidence and failure-path lifecycle checks.
- Retain the v3.29.2 discovery speed improvements and bounded security behavior. Preserve the user-confirmed net2 wiring, CAN policies, NVS schema and dashboard bytes. The installed SDK and completed packages are unchanged.

# P4-CAN Universal v3.29.2 — 2026-10-27

- Repair the P4 NimBLE security flow with one native owner, actual-encryption verification, a bounded and cancellable ten-second security wait, one confirmed missing-key repair, and detailed failure codes. Preserve native SC bonding while preventing Arduino GATT errors from reentering its unbounded security helper.
- Stop manual discovery promptly after Pair selection, reuse recent typed discovery addresses and retain the fresh-scan fallback for missing or expired observations. Keep multi-candidate selection and existing dashboard interactions.
- Drain host callbacks before clearing scan results or reusing BLE state. Retain operational and probe diagnostics independently of heavy logging.
- Preserve the user-selected net2 CAN pin map, YL/other vehicle routes, CAN/NVS implementation and editable dashboard bytes. Create fresh paired artifacts rather than reusing the original archive's older BIN.

# Changements du portage P4 — 25 octobre 2026

## Correctif réseau et diagnostics — net2

- Séquence réseau reprise du sketch fonctionnel fourni : GPIO6 en entrée, initialisation SDIO avant Wi-Fi, contrôle des erreurs, IP 192.168.4.1, aucune désactivation Hosted au démarrage et Bluetooth autorisé après le premier point d'accès réussi.
- Messages de démarrage avant le journal USB ; conservation des identifiants NVS lors d'un échec temporaire.
- Démarrage TWAI dans l'ordre physique 0/1/2 ; réception native non bloquante commune aux trois bus et comptage avant les traitements véhicule.
- Échantillonnage des états à 100 ms ; Diagnostics / Recovery présente BODY, CHASSIS et PARTY avec erreurs, appels RX et files indépendantes.
- Aucun flash ni essai matériel ; la cause unique de l'absence de RX rapportée reste à confirmer sur la carte.

## Portage initial

- Trois contrôleurs TWAI natifs, bus physiques BODY 20/21, CHASSIS 22/23, PARTY 26/27.
- Tous les profils utilisent les trois bus ; ancien VH Y L raccordé à BODY.
- ESP-Hosted C6 par SDIO, configuré avant Wi-Fi et Bluetooth.
- Réception, récupération, maintenance et écoute seule couvrent les trois contrôleurs.
- Accueil web à trois bus, télémétrie physique, captures de recherche et USB protocole 2.
- Suppression du pilote CAN externe et de son ancien transport matériel.
- Les anciennes notes de validation et l'historique du projet initial sont préservés dans l'archive de sauvegarde externe créée avant modification. Leurs résultats ne constituent pas une validation du P4.

- Nom P4-CAN dans le projet, le dashboard, le SSID par défaut, le BLE, les exports et les identifiants internes.
- Retrait de 19 en-têtes inaccessibles depuis le sketch et les tests, ainsi que de la prévisualisation ancienne et des binaires préliminaires. Les deux en-têtes de structure toujours utilisés sont renommés.
