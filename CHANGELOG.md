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
