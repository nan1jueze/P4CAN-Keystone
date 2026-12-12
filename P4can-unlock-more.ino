// P4CAN-Keystone v3.42.0 - Model 3/Y / Model YL firmware

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <nvs_flash.h>
#include <esp_system.h>
#include <esp_heap_caps.h>
#include <freertos/semphr.h>
#include <Update.h>
#include <BLEDevice.h>
#include <BLEUtils.h>
#include <BLEScan.h>
#include <BLEAdvertisedDevice.h>
#include <BLEClient.h>
#include <BLESecurity.h>
#if defined(CONFIG_BLUEDROID_ENABLED)
#include <esp_gap_ble_api.h>
#elif defined(CONFIG_NIMBLE_ENABLED)
#include <host/ble_gap.h>
#include <host/ble_store.h>
#include <nimble/nimble_port.h>
#endif
#include "driver/twai.h"
#include "pin_config.h"

#ifndef P4CAN_SERIAL_DIAGNOSTICS
#define P4CAN_SERIAL_DIAGNOSTICS 0
#endif
#include "serial_diag.h"
// 开机记录器：必须在 p4_can.h 之前 —— 它的 RX 观测点挂在 p4CanReceiveRaw() 上。
#include "boot_recorder.h"
// PATCHED FOR THIS BOARD. The two guards that used to sit here required
// diagnostics off and CDC on boot, because the USB CAN logger owns `Serial`.
// This unit's Type-C is a CH343 USB-UART bridge and the P4's native USB is not
// brought out, so a CDC-on-boot build has no console at all: every Serial.* in
// the firmware would go nowhere. `Serial` therefore stays on UART0 (the CH343)
// and the diagnostics are compiled in. The USB CAN logger is unused here — it
// only writes when a capture is started from the dashboard.
#include "index_html.h"
#include "lab_fonts.h"
#include "dashboard_icon.h"
#include "vehicle_profile.h"
#include "p4_can.h"
#include "esp32-hal-hosted.h"
#include "p4_network.h"
#include "p4_uplink.h"
#include "summon_state_pure.h"
#include "auto_blinker_pure.h"
#include "runtime_gate_pure.h"
#include "can_task_diagnostics_pure.h"
#include "can_research_capture_pure.h"
#include "das_status_pure.h"
#include "ap_display_hold_pure.h"
#include "mode_h_pure.h"
#include "pedal_map_session_pure.h"
#include "ulc_compositor_pure.h"
#include "feature_config_migration_pure.h"
#include "can_busoff_persistence_pure.h"
#include "auto_lane_change_enable_pure.h"
#include "country_override_pure.h"
#include "nvs_keep_ble_reset_pure.h"
#include "tsl9_input_scheduler_pure.h"
#include "driver_window_lab_pure.h"
#include "driver_monitor_capture_pure.h"
#include "r79_fixed_policy_pure.h"
#include "r79_dms_composition_pure.h"
#include "tsl9_hands_on_0x399_pure.h"
#include "fixed_point_pure.h"
#include "text_format_arduino.h"
#include "json_writer_arduino.h"
#include "summon_range_unlock_pure.h"

// 版本规则（我们自己的体系）：末位每改一次 +1；末位满 10 进中间位、末位归 0；
// 中间位满 50 进主版本、中间位与末位归 0。例：3.39.3 → 3.39.4 … 3.39.9 → 3.40.0 …
// 3.49.9 → 4.0.0。用 tools/bump_version.py 递增，不要手改。
#define FW_VERSION "v3.42.0"

#include "continuous_ap_fsm_pure.h"
#include "p4can_core_state.h"
#include "p4can_forward.h"
#include "can_gpio_runtime.h"
#include "can_usb_logger.h"
#include "can_research_capture.h"
#include "driver_monitor_capture.h"
#include "s3xy_ble.h"
#include "system_hw_info.h"
#include "battery_runtime.h"
#include "battery_api.h"
#include "can_core.h"
#include "can_busoff_persistence.h"
#include "vehicle_logic.h"
// 无限距离召唤：依赖 can_core.h 的 TX 闸门与 vehicle_logic.h 的召唤准入，
// 必须排在它们之后、web_api.h / can_runtime.h 之前。
#include "summon_range_unlock.h"
#include "automatic_shift/gear_shift_runtime.h"
#include "continuous_ap_runtime.h"
#include "captive_portal.h"
#include "web_api.h"
#include "can_runtime.h"
#include "can_usb_logger_task.h"

void setup() {
  bootTime = millis();
  bootRecorderBegin((uint32_t)bootTime);
  Serial.begin(115200);
  delay(30);   // nr4：300 -> 30 ms。CH343 只需要几十毫秒就稳定。
  if (!p4NetworkPrepare())
    Serial.println("[P4CAN-Keystone WiFi] HOSTED_PINS_FAILED: WiFi/BLE initialization blocked");
  canUsbLoadMode();
  setCanTxAdministrativeHold(false);
  delay(10);  // nr4：100 -> 10 ms。原注释已写明 CAN startup is not held here。

  rtcBootCount++;
#if P4CAN_SERIAL_DIAGNOSTICS
  esp_reset_reason_t reset_reason = esp_reset_reason();
  Serial.printf("\n=== P4CAN-Keystone ===\n");
  Serial.printf("Reset reason: %d (%s)\n", reset_reason, resetReasonName(reset_reason));
  Serial.printf("RTC boot count: %lu\n", (unsigned long)rtcBootCount);
  if (reset_reason == ESP_RST_BROWNOUT) {
    Serial.println("WARNING: Brownout detected!");
  }
  Serial.printf("IDF version: %s\n", esp_get_idf_version());
#endif

  // NVS init. Universal v3.x never auto-erases a configured profile because of an
  // initialization error. An explicit first-Universal migration or Factory
  // Reset is the only path that erases the full NVS partition.
  esp_err_t err = nvs_flash_init();
  if (err != ESP_OK) {
    vehicleProfileNvsError = true;
    vehicleProfileSetupMode = true;
    P4CAN_SERIAL_PRINTF("NVS: Init failed %d (%s) -> SAFE SETUP MODE, no CAN/BLE\n",
                  (int)err, esp_err_to_name(err));
  } else {
    bool keepBleResetGuardActive = false;
    const bool keepBleResetGuardReadOk =
        resetNvsKeepBleGuardRead(keepBleResetGuardActive);
    const NvsKeepBleGuardBootActionPure keepBleBootAction =
        nvsKeepBleGuardBootActionPure(
            keepBleResetGuardReadOk, keepBleResetGuardActive);
    if (keepBleBootAction == NVS_KEEP_BLE_GUARD_SAFE_ERROR_PURE) {
      vehicleProfileNvsError = true;
      vehicleProfileSetupMode = true;
      P4CAN_SERIAL_PRINTLN("BLE-preserving reset guard unreadable -> SAFE SETUP MODE");
    } else if (keepBleBootAction == NVS_KEEP_BLE_GUARD_RECOVER_PURE) {
      if (!resetNvsKeepBleRecoverIfNeeded()) {
        vehicleProfileNvsError = true;
        P4CAN_SERIAL_PRINTLN("BLE-preserving reset recovery failed -> SAFE SETUP MODE");
      } else {
        P4CAN_SERIAL_PRINTLN("BLE-preserving reset recovered after interrupted reset");
      }
      vehicleProfileSetupMode = true;
    } else {
      CheckedPreferences profileProbe;
      bool universalInitialized = false;
      uint8_t storedProfile = VEHICLE_PROFILE_NONE;
      const bool profileProbeOpened =
          profileProbe.begin(VEHICLE_PROFILE_NAMESPACE, true);
      if (profileProbeOpened) {
        universalInitialized = profileProbe.getBool(VEHICLE_UNIVERSAL_INIT_KEY, false);
        storedProfile = profileProbe.getUChar(VEHICLE_PROFILE_KEY, VEHICLE_PROFILE_NONE);
        vehicleProfileMigrationNotice = profileProbe.getBool(VEHICLE_MIGRATION_NOTICE_KEY, false);
      }
      const bool profileProbeReadOk = profileProbeOpened && profileProbe.ok();
      profileProbe.end();

      if (!profileProbeReadOk) {
        vehicleProfileNvsError = true;
        vehicleProfileSetupMode = true;
        P4CAN_SERIAL_PRINTLN("Vehicle profile read failed -> SAFE SETUP MODE, preserving NVS");
      } else if (!vehicleProfileValid(storedProfile)) {
        if (!universalInitialized) {
          P4CAN_SERIAL_PRINTLN("Universal first boot: erasing previous NVS configuration...");
          if (nvs_flash_erase() == ESP_OK && nvs_flash_init() == ESP_OK &&
              vehicleProfileWriteBootstrapMarker(true)) {
            vehicleProfileMigrationNotice = true;
          } else {
            vehicleProfileNvsError = true;
            P4CAN_SERIAL_PRINTLN("Universal migration erase/re-init failed -> SAFE SETUP MODE");
          }
        }
        vehicleProfileSetupMode = true;
      } else if (!vehicleProfileLoadFromNvs()) {
        vehicleProfileSetupMode = true;
        P4CAN_SERIAL_PRINTLN("Vehicle profile invalid/incomplete -> SAFE SETUP MODE");
      }
    }
  }

  canTxBarrierMutex = xSemaphoreCreateMutex();
  if (!canTxBarrierMutex) {
    P4CAN_SERIAL_PRINTLN("CAN TX recovery barrier allocation failed! Rebooting...");
    restartP4CanSafely();
  }

  // No valid profile means fail-closed setup mode: Wi-Fi/Web/OTA/profile
  // selection only. CAN controllers, CAN tasks, recovery supervisor and BLE
  // are not initialized.
  if (vehicleProfileSetupMode || vehicleProfileNvsError) {
    P4CAN_SERIAL_PRINTF("PROFILE SETUP MODE profile=%u nvsError=%s migrationNotice=%s\n",
                  (unsigned)activeVehicleProfile, vehicleProfileNvsError ? "YES" : "NO",
                  vehicleProfileMigrationNotice ? "YES" : "NO");
    wifiApBootStart();
    BaseType_t retWeb = xTaskCreatePinnedToCore(webTask, "web", 8192, nullptr, 2, &webTaskHandle, 0);
    if (retWeb != pdPASS) {
      P4CAN_SERIAL_PRINTF("Web task creation failed in setup mode: %d\n", retWeb);
      restartP4CanSafely();
    }
    P4CAN_SERIAL_PRINTLN("BOOT SAFE SETUP MODE");
    return;
  }

  // CAN GPIO mapping is read once here, before any TWAI install. A corrupt or
  // unreadable record leaves p4CanGpioValid=false; p4CanInstall() then refuses
  // every bus and we fall back to a Wi-Fi/dashboard-only recovery session so
  // the pin map can be repaired in Settings > CAN GPIO.
  (void)p4CanGpioLoadAtBoot();
  if (!p4CanGpioValid) {
    P4CAN_SERIAL_PRINTF("[P4CAN-Keystone] %s; WiFi/dashboard recovery only\n", p4CanGpioLastError);
    wifiApBootStart();
    BaseType_t retWebGpio = xTaskCreatePinnedToCore(webTask, "web", 8192, nullptr, 2, &webTaskHandle, 0);
    if (retWebGpio != pdPASS) restartP4CanSafely();
    return;
  }

  P4CAN_SERIAL_PRINTF("Vehicle Profile=%s CAN A=%s CAN B=%s Turn=%s\n",
                vehicleProfileName(activeVehicleProfile),
                activeProfileCanAName(),
                activeProfileCanBName(),
                turnSignalVariantName(activeTurnSignalVariant));

  // Load configs. Universal v3.x starts from a full fresh NVS on first Universal boot,
  // so only the Universal schema/default interpretation is required here.
  nvsSchemaRead();
  (void)(featureConfigMigrateToSchema2() && featureConfigMigrateToSchema3());
  featureCfgLoad();
  // 自动换挡（SmartShift）：默认执行关闭，配置在 CAN 初始化前读回。
  gearShiftConfigLoad();
  // TLSSC 免重启：在 CAN 初始化之前把开关和缓存的 0x331 读回来。
  // 顺序很重要 —— 开关必须在第一帧 0x331 到达前就位，否则本上电周期
  // 的补发窗口等于没开（这也是「每轮上电都要重启车机」的根因之一）。
  feifanEapNrLoad();

  // ── 上电抢发（nr4）：CAN 提前安装 + 首帧抢发 ──────────────────────────
  // 目的：把 0x331 铺到总线上的时刻，从「所有配置读完」提前到「免重启缓存读完」。
  // 这里只装驱动、不起 RX 任务：任务里的注入逻辑依赖后面才加载的配置，提前起会
  // 拿默认值去发帧。三路都要装 —— p4CanSendB() 要求 p4CanAllRunning()。
  {
    bool earlyOk = true;
    for (uint8_t bus = 0; bus < P4_CAN_COUNT; ++bus) {
      if (p4CanHandles[bus]) continue;
      const bool ready = p4CanInstall(bus, canUsbPassive(),
          bus == p4CanBusB() ? TWAI_TX_QUEUE_LEN : 32);
      earlyOk = ready && earlyOk;
      P4CAN_SERIAL_PRINTF("[P4CAN-Keystone] early CAN%u %s TWAI%u TX%d RX%d: %s\n",
          bus + 1, p4CanNames[bus], bus, p4CanTxPins[bus], p4CanRxPins[bus],
          esp_err_to_name(p4CanInitError[bus]));
    }
    nativeAReady = p4CanOnline[p4CanBusA()];
    twaiReady = p4CanOnline[p4CanBusB()];
    if (!earlyOk) restartP4CanSafely();
    P4CAN_SERIAL_PRINTF("[BOOT] early CAN installed at %lu ms\n",
                        (unsigned long)(millis() - bootTime));
    for (uint8_t bus = 0; bus < P4_CAN_COUNT; ++bus) bootRecorderCanReady(bus);
    feifanEapNrBootPrime();
  }
  // 灯光功能（作者 v3.35.6 整页）：AP 远光 / 频闪 / 后雾灯 / 动态刹车灯。
  ffLightLoad();
  continuousApControlLoad();
  nagCfgLoad();
  summonCfgLoad();
  sruLoad();
  ulcCfgLoadAndMigrate();
  retiredLabSpeedSettingsCleanup();
  visionControlCfgLoad();
  autoLaneChangeLabCfgLoadAndMigrate();
  countryOverrideCfgLoad();
  r79CfgLoad();
  s3xyAutoLoadConfig();
  nvsSchemaFinalize();
  canBusOffPersistenceLoad();
  if (labMenuEnabled) {
    researchCaptureInit();
    driverMonitorCaptureInit();
  } else {
    P4CAN_SERIAL_PRINTLN("CAN Research Capture: LAB OFF · resources not allocated");
    P4CAN_SERIAL_PRINTLN("Driver Monitoring Capture: LAB OFF · resources not allocated");
  }

  P4CAN_SERIAL_PRINTF("Nag mode=%u id=0x%03X torqueCount=%u enabled=%u\n",
    nagCfg.mode, nagCfg.targetId, nagCfg.torqueCount, nagCfg.enabled);
  P4CAN_SERIAL_PRINTLN("Summon Monitor=ALWAYS_ON (state/capture/priority only)");
  P4CAN_SERIAL_PRINTF("TLSSC enabled=%s highwayGate=%s (0x3FD mux0 bit38/39)\n",
                tlsscEnabled ? "true" : "false",
                tlsscHighwayGateEnabled ? "true" : "false");
  P4CAN_SERIAL_PRINTF("LAB enabled=%s ULC alcOff=%u blind=%u ulcOff=%u confirmTiming=%u legacyGate=AUTOSTEER policyGate=AP_ACTIVE\n",
                labMenuEnabled ? "ON" : "OFF",
                (unsigned)lab3f8AlcMode, (unsigned)lab3f8UlcBlindMode,
                (unsigned)lab3f8UlcOffHighwayMode, (unsigned)ulcNoConfirmTimingMode);
  P4CAN_SERIAL_PRINTF("R79 mode=%u bit19=0 bit47=%s bit18Mode=%u mode1WaitMode=%u mode1DelayMs=%u mode2Reinject=%u mode2DelayMs=%u policy=DEFAULT_ON_MANUAL_DR_SUSPEND\n",
                (unsigned)r79TransportMode, r79Hw3Active() ? "STOCK" : "1",
                (unsigned)r79Bit18Policy,
                (unsigned)r79Mode1TxWaitMode, (unsigned)r79Mode1DelayMs,
                r79Mode2ReinjectEnabled ? 1u : 0u,
                (unsigned)r79Mode2DelayMs);
  P4CAN_SERIAL_PRINTF("S3XY bluetooth=%s auto-connect=%s registry=%u/%u\n",
                s3xyBluetoothEnabled ? "ON" : "OFF",
                s3xyAutoEnabled ? "true" : "false",
                (unsigned)s3xyRegisteredCount(), (unsigned)S3XY_MAX_DEVICES);

  // Board power-on is treated as the wake signal for RX.
  // Existing per-feature validity gates still control every injection/TX path.
  P4CAN_SERIAL_PRINTLN("Driver-wake power detected. Starting CAN init immediately...");

  // Match the reference's physical controller order, regardless of profile.
  bool allCanReady = true;
  for (uint8_t bus = 0; bus < P4_CAN_COUNT; ++bus) {
    if (p4CanHandles[bus]) continue;   // nr4：已在上面提前装好，别重复装
    const bool ready = p4CanInstall(bus, canUsbPassive(),
        bus == p4CanBusB() ? TWAI_TX_QUEUE_LEN : 32);
    allCanReady = ready && allCanReady;
    Serial.printf("[P4CAN-Keystone] CAN%u %s TWAI%u TX%d RX%d %s: %s\n", bus + 1,
        p4CanNames[bus], bus, p4CanTxPins[bus], p4CanRxPins[bus],
        canUsbPassive() ? "LISTEN_ONLY" : "NORMAL", esp_err_to_name(p4CanInitError[bus]));
  }
  nativeAReady = p4CanOnline[p4CanBusA()];
  twaiReady = p4CanOnline[p4CanBusB()];
  if (!allCanReady) restartP4CanSafely();
  canTwaiResetErrorAlertWindow();
  canInitTime = millis();
  bootCaptureMarkOnce(&bootCapCanInitDoneMs);
  if (!recoveryStartCanTasks()) restartP4CanSafely();
  if (xTaskCreatePinnedToCore(gearShiftTask, "autoShift", 12288, nullptr, 2, nullptr, 0) != pdPASS)
    restartP4CanSafely();
  bootCaptureMarkOnce(&bootCapCanTasksStartedMs);

  BaseType_t retSup = xTaskCreatePinnedToCore(canSupervisorTask, "canSup", 6144, nullptr, 3, &canSupervisorHandle, 0);
  if (retSup != pdPASS) {
    P4CAN_SERIAL_PRINTF("CAN supervisor task creation failed: %d\n", retSup);
    restartP4CanSafely();
  }

  P4CAN_SERIAL_PRINTF("[BOOT] CAN RX tasks started at %lu ms\n", (unsigned long)(millis() - bootTime));
  // TLSSC 免重启（nr3）：CAN 任务已起来、Wi-Fi/BLE/Web 还没启动 —— 抢在车机
  // 锁存 DAS 配置之前把首帧 0x331 铺到总线上。前提不满足（开关/被封车辆/
  // TLSSC 恢复任一没开，或还没有缓存帧）时内部直接返回，不发任何帧。
  feifanEapNrBootPrime();

  // Start Wi-Fi/web after the CAN receive path is live.
  wifiApBootStart();
  BaseType_t retWeb = xTaskCreatePinnedToCore(webTask, "web", 8192, nullptr, 2, &webTaskHandle, 0);
  if (retWeb != pdPASS) {
    P4CAN_SERIAL_PRINTF("Web task creation failed: %d\n", retWeb);
    restartP4CanSafely();
  }

  // S3XY BLE task runs independently on core 0. If Bluetooth Master is OFF it
  // never initializes BLEDevice at all. If ON, the mapper remains lazy with no
  // saved target and auto-initializes for saved targets or explicit commands.
  if (s3xyBluetoothEnabled) {
    BaseType_t retS3xy = xTaskCreatePinnedToCore(s3xyMapperTask, "s3xyMap", 8192, nullptr, 1, &s3xyTaskHandle, 0);
    if (retS3xy != pdPASS) {
      P4CAN_SERIAL_PRINTF("S3XY mapper task creation failed: %d\n", retS3xy);
      // Mapping is diagnostic only; do not reboot or disturb proven CAN logic.
    }
  } else {
    s3xyTaskHandle = nullptr;
    P4CAN_SERIAL_PRINTLN("S3XY: OFF · BLE task not started");
  }

  // 灯光功能：独立 5 ms 任务，统一走 TX 屏障（与作者固件一致）。
  BaseType_t retLight = xTaskCreatePinnedToCore(ffLightingTask, "lighting", 4096,
                                                nullptr, 1, nullptr, 0);
  if (retLight != pdPASS)
    P4CAN_SERIAL_PRINTF("Lighting task creation failed: %d\n", retLight);

  P4CAN_SERIAL_PRINTLN("BOOT OK");
  canUsbStartTask();
  __atomic_fetch_add(&canUsbControllerEpoch, 1U, __ATOMIC_RELAXED);
}

void loop() {
#if P4CAN_SERIAL_DIAGNOSTICS
  static unsigned long lastBeatLog = 0;
  static uint32_t loopBeat = 0;
  loopBeat++;
  const unsigned long now = millis();

  if (now - lastBeatLog >= 5000) {
    lastBeatLog = now;
    const unsigned long canAgeMs = (lastCanFrameMs == 0) ? 999999 : (now - lastCanFrameMs);
    Serial.printf(
      "[BEAT] uptime=%lu loop=%lu canBeat=%lu canRxTotal=%lu webBeat=%lu canFrames=%lu canAgeMs=%lu nativeATxOk=%lu nativeATxFail=%lu sumTxOk=%lu sumTxFail=%lu heap=%u\n",
      now / 1000,
      (unsigned long)loopBeat,
      (unsigned long)canBeat,
      (unsigned long)canRxTotal(),
      (unsigned long)webBeat,
      (unsigned long)canRxTotal(),
      canAgeMs,
      (unsigned long)nativeATxOk,
      (unsigned long)nativeATxFail,
      (unsigned long)sumTxOk,
      (unsigned long)sumTxFail,
      ESP.getFreeHeap()
    );
  }
#endif
  // 开机记录器：上电 120 s 后落一份摘要进 NVS 并打一遍串口（各只做一次）。
  bootRecorderTick();
  // 上游 Wi-Fi 中继：每秒轮询 STA 状态 / 重试 / 补开 NAFT。
  // 只动 Wi-Fi，不碰 CAN/BLE，失败也不重启任何东西。
  p4UpLoop();
  vTaskDelay(pdMS_TO_TICKS(1000));
}
