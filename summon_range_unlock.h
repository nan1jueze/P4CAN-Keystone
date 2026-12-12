#pragma once

// 无限距离召唤（Summon Range Unlock）运行时：RX 观测、TX 注入、NVS 开关与统计。
//
// 移植自 lipanlp/Tesla-P4CAN-Ultra 的 summon_range_unlock.h（方案源头
// baicyber/P4can-No-Reboot），均为 GPL-3.0，详见 NOTICE.md。纯逻辑在
// summon_range_unlock_pure.h。
//
// 行为与安全边界：
//   * 默认关闭，开关跨上电保存在 NVS（features / sruOn）。
//   * Model Y L 不支持：0x309 / 0x3DB / 0x3DC 只在 CHASSIS 上按车辆位置解析，
//     而 Y L 的 CAN B 是 BODY（0x309 在 BODY 上是 DAS_object，不是车辆坐标）。
//   * 只有「原厂 0x3DB 在 5 秒内出现过」且「车辆 0x309 在 5 秒内出现过」才发帧。
//   * 收到原厂 0x3DB 立即回显一帧改写帧，并在原厂帧仍然新鲜时以 10 Hz 补发，
//     避免原厂帧间隙里车端读到旧坐标。
//   * 不绕过原厂松手即停：手机上松开按钮，车照样停。
//   * 发送一律走 canTxTwaiTransmitWithMaskTagged()：管理员挂起、TX 屏障、
//     twaiReady、CAN B 新鲜度、p4CanAllRunning() 全部由公共闸门把关；另外还要过
//     twaiNonSummonAdmissionOpen()，召唤活跃时不给 R79 抢队列。

#include "summon_range_unlock_pure.h"

#define SRU_NVS_NS   "features"
#define SRU_NVS_KEY  "sruOn"

static portMUX_TYPE sruMux = portMUX_INITIALIZER_UNLOCKED;
static volatile bool sruEnabled = false;
static volatile bool sruReadOk = false;   // NVS 读失败时拒绝写入，不覆盖成默认值
static uint8_t sruCarRaw[8] = {};
static uint8_t sruStockRaw[8] = {};
static uint8_t sruGoalRaw[8] = {};
static volatile bool sruCarValid = false;
static volatile bool sruStockValid = false;
static volatile bool sruGoalValid = false;
static volatile uint32_t sruCarMs = 0;
static volatile uint32_t sruStockMs = 0;
static volatile uint32_t sruGoalMs = 0;
static volatile uint32_t sruLastTxMs = 0;
static volatile uint32_t sruRx309 = 0;
static volatile uint32_t sruRx3db = 0;
static volatile uint32_t sruRx3dc = 0;
static volatile uint32_t sruModified = 0;    // 收到原厂帧后的立即改写
static volatile uint32_t sruHeartbeat = 0;   // 10 Hz 心跳补发
static volatile uint32_t sruSkipped = 0;     // 前提不满足 / 闸门未开而让位
static volatile uint32_t sruTxFail = 0;      // 排进发送队列失败
static volatile uint32_t sruEchoIgnored = 0; // 收到自己铺上去的帧，忽略

// CHASSIS 走 CAN B 的标准 3/Y 才支持；Y L 的 CAN B 是 BODY，不支持。
static bool sruSupported() {
  return !activeProfileIsYl() && activeCanBIsChassis() &&
         vehicleProfileTopologyValid(activeVehicleProfile, activeVehicleTopology);
}

static void sruLoad() {
  CheckedPreferences prefs;
  const bool opened = prefs.begin(SRU_NVS_NS, true);
  const bool on = opened ? prefs.getBool(SRU_NVS_KEY, false) : false;
  const bool ok = opened && prefs.ok();
  prefs.end();
  sruReadOk = ok;
  portENTER_CRITICAL(&sruMux);
  sruEnabled = ok && on;
  portEXIT_CRITICAL(&sruMux);
}

// 先落盘再发布运行时状态；写失败时开关保持原样。写 NVS 期间持有 TX 屏障，
// 避免与 CAN 热路径抢 flash。
static bool sruSetEnabled(bool on) {
  if (on && !sruSupported()) return false;
  if (!canTxBarrierMutex) return false;
  if (xSemaphoreTake(canTxBarrierMutex, portMAX_DELAY) != pdTRUE) return false;
  bool saved = false;
  if (sruReadOk) {
    Preferences p;
    if (p.begin(SRU_NVS_NS, false)) {
      saved = p.putBool(SRU_NVS_KEY, on) > 0u && p.getBool(SRU_NVS_KEY, !on) == on;
      p.end();
    }
  }
  if (saved) {
    portENTER_CRITICAL(&sruMux);
    sruEnabled = on;
    portEXIT_CRITICAL(&sruMux);
  }
  xSemaphoreGive(canTxBarrierMutex);
  return saved;
}

// 发一帧改写后的 0x3DB。返回 true 表示这一帧真的排进了发送队列。
static bool sruTransmitPatched(const uint8_t stock[8], const uint8_t car[8],
                               bool heartbeat) {
  if (canUsbPassive()) return false;
  if (!twaiNonSummonAdmissionOpen()) return false;
  twai_message_t out = {};
  out.identifier = SRU_ID_PHONE_PURE;
  out.extd = 0;
  out.rtr = 0;
  out.data_length_code = 8u;
  sruBuildPatched3dbPure(out.data, stock, car);
  const uint32_t epoch = canTxEpochSnapshot();
  if (epoch == 0u) return false;
  const esp_err_t err = canTxTwaiTransmitWithMaskTagged(
      &out, epoch, CAN_TX_FRESH_VH, CAN_TX_TRACE_SOURCE_DEFAULT);
  if (err != ESP_OK) {
    portENTER_CRITICAL(&sruMux);
    sruTxFail++;
    portEXIT_CRITICAL(&sruMux);
    return false;
  }
  const uint32_t now = (uint32_t)millis();
  portENTER_CRITICAL(&sruMux);
  if (heartbeat) sruHeartbeat++; else sruModified++;
  sruLastTxMs = now ? now : 1u;
  portEXIT_CRITICAL(&sruMux);
  return true;
}

// CAN B 任务里的观测点：只处理标准 11 位、8 字节的 0x309 / 0x3DB / 0x3DC。
static void sruObserveCanB(const twai_message_t &f) {
  if (!sruFrameIdPure(f.identifier)) return;
  if (f.extd || f.rtr || f.data_length_code != 8u) return;
  if (!activeCanBIsChassis()) return;
  const uint32_t stamp = (uint32_t)millis();
  const uint32_t now = stamp ? stamp : 1u;

  if (f.identifier == SRU_ID_LOCATION_PURE) {
    if (!sruCarFrameAcceptablePure(f.data)) return;
    portENTER_CRITICAL(&sruMux);
    memcpy(sruCarRaw, f.data, 8);
    sruCarMs = now;
    sruCarValid = true;
    sruRx309++;
    portEXIT_CRITICAL(&sruMux);
    return;
  }

  if (f.identifier == SRU_ID_GOAL_PURE) {
    portENTER_CRITICAL(&sruMux);
    memcpy(sruGoalRaw, f.data, 8);
    sruGoalMs = now;
    sruGoalValid = true;
    sruRx3dc++;
    portEXIT_CRITICAL(&sruMux);
    return;
  }

  // 0x3DB：先存原厂帧，再决定要不要立刻回显一帧改写帧。
  uint8_t carCopy[8] = {};
  bool enabled = false;
  bool carValid = false;
  uint32_t carMs = 0;
  uint32_t lastTxMs = 0;
  portENTER_CRITICAL(&sruMux);
  memcpy(sruStockRaw, f.data, 8);
  sruStockMs = now;
  sruStockValid = true;
  sruRx3db++;
  enabled = sruEnabled;
  carValid = sruCarValid;
  carMs = sruCarMs;
  lastTxMs = sruLastTxMs;
  if (carValid) memcpy(carCopy, sruCarRaw, 8);
  portEXIT_CRITICAL(&sruMux);

  if (!enabled || !sruSupported()) return;
  if (!carValid || !sruAgeFreshPure(now, carMs, SRU_CAR_FRESH_MS_PURE)) {
    portENTER_CRITICAL(&sruMux);
    sruSkipped++;
    portEXIT_CRITICAL(&sruMux);
    return;
  }
  // 坐标已经等于车辆坐标：这是我们自己刚铺上去的那一帧（自收自发），不再回显。
  if (sruPayloadMatchesCarPure(f.data, carCopy)) {
    portENTER_CRITICAL(&sruMux);
    sruEchoIgnored++;
    portEXIT_CRITICAL(&sruMux);
    return;
  }
  if (lastTxMs && (uint32_t)(now - lastTxMs) < SRU_MIN_ECHO_MS_PURE) {
    portENTER_CRITICAL(&sruMux);
    sruSkipped++;
    portEXIT_CRITICAL(&sruMux);
    return;
  }
  if (!sruTransmitPatched(f.data, carCopy, false)) {
    portENTER_CRITICAL(&sruMux);
    sruSkipped++;
    portEXIT_CRITICAL(&sruMux);
  }
}

// CAN B 任务 service 段的周期补发：原厂 0x3DB 与车辆 0x309 都还新鲜时，
// 以 10 Hz 把改写帧补上去，填掉原厂帧之间的空隙。
static void sruTick() {
  if (!sruSupported()) return;
  uint8_t carCopy[8] = {};
  uint8_t stockCopy[8] = {};
  bool enabled = false;
  bool carValid = false;
  bool stockValid = false;
  uint32_t carMs = 0;
  uint32_t stockMs = 0;
  uint32_t lastTxMs = 0;
  portENTER_CRITICAL(&sruMux);
  enabled = sruEnabled;
  carValid = sruCarValid;
  stockValid = sruStockValid;
  carMs = sruCarMs;
  stockMs = sruStockMs;
  lastTxMs = sruLastTxMs;
  if (carValid) memcpy(carCopy, sruCarRaw, 8);
  if (stockValid) memcpy(stockCopy, sruStockRaw, 8);
  portEXIT_CRITICAL(&sruMux);

  if (!enabled || !carValid || !stockValid) return;
  const uint32_t now = (uint32_t)millis();
  if (!sruAgeFreshPure(now, stockMs, SRU_STOCK_FRESH_MS_PURE)) return;
  if (!sruAgeFreshPure(now, carMs, SRU_CAR_FRESH_MS_PURE)) return;
  if (lastTxMs && (uint32_t)(now - lastTxMs) < SRU_HEARTBEAT_MS_PURE) return;
  (void)sruTransmitPatched(stockCopy, carCopy, true);
}

static String sruStatsToJson() {
  const bool supported = sruSupported();
  const uint32_t now = (uint32_t)millis();
  bool enabled = false;
  bool carValid = false;
  bool stockValid = false;
  bool goalValid = false;
  uint32_t carMs = 0;
  uint32_t stockMs = 0;
  uint32_t goalMs = 0;
  uint32_t rx309 = 0;
  uint32_t rx3db = 0;
  uint32_t rx3dc = 0;
  uint32_t modified = 0;
  uint32_t heartbeat = 0;
  uint32_t skipped = 0;
  uint32_t txFail = 0;
  uint32_t echoIgnored = 0;
  uint8_t carCopy[8] = {};
  uint8_t stockCopy[8] = {};
  uint8_t goalCopy[8] = {};
  portENTER_CRITICAL(&sruMux);
  enabled = sruEnabled;
  carValid = sruCarValid;
  stockValid = sruStockValid;
  goalValid = sruGoalValid;
  carMs = sruCarMs;
  stockMs = sruStockMs;
  goalMs = sruGoalMs;
  rx309 = sruRx309;
  rx3db = sruRx3db;
  rx3dc = sruRx3dc;
  modified = sruModified;
  heartbeat = sruHeartbeat;
  skipped = sruSkipped;
  txFail = sruTxFail;
  echoIgnored = sruEchoIgnored;
  if (carValid) memcpy(carCopy, sruCarRaw, 8);
  if (stockValid) memcpy(stockCopy, sruStockRaw, 8);
  if (goalValid) memcpy(goalCopy, sruGoalRaw, 8);
  portEXIT_CRITICAL(&sruMux);

  const uint32_t carAge = carValid ? (uint32_t)(now - carMs) : 999999u;
  const uint32_t stockAge = stockValid ? (uint32_t)(now - stockMs) : 999999u;
  const uint32_t goalAge = goalValid ? (uint32_t)(now - goalMs) : 999999u;
  const bool carFresh = sruAgeFreshPure(now, carMs, SRU_CAR_FRESH_MS_PURE);
  const bool stockFresh = sruAgeFreshPure(now, stockMs, SRU_STOCK_FRESH_MS_PURE);
  const bool goalFresh = sruAgeFreshPure(now, goalMs, SRU_GOAL_FRESH_MS_PURE);
  const uint32_t stockM =
      (carValid && stockValid) ? sruDistanceMetersPure(carCopy, stockCopy) : 0u;
  const uint32_t goalM =
      (carValid && goalValid) ? sruDistanceMetersPure(carCopy, goalCopy) : 0u;

  String out;
  out.reserve(640);
  JsonWriterArduino jw(out);
  jw.boolean("ok", true);
  jw.boolean("supported", supported);
  jw.boolean("enabled", enabled && supported);
  jw.string("state", sruStateNamePure(supported, enabled, carFresh, stockFresh));
  jw.boolean("carValid", carValid);
  jw.boolean("carFresh", carFresh);
  jw.u32("carAgeMs", carAge);
  jw.boolean("stockValid", stockValid);
  jw.boolean("stockFresh", stockFresh);
  jw.u32("stockAgeMs", stockAge);
  jw.boolean("goalValid", goalValid);
  jw.boolean("goalFresh", goalFresh);
  jw.u32("goalAgeMs", goalAge);
  jw.u32("rx309", rx309);
  jw.u32("rx3db", rx3db);
  jw.u32("rx3dc", rx3dc);
  jw.u32("modified", modified);
  jw.u32("hb", heartbeat);
  jw.u32("skipped", skipped);
  jw.u32("txFail", txFail);
  jw.u32("echoIgnored", echoIgnored);
  jw.u32("stockM", stockM);
  jw.u32("goalM", goalM);
  jw.finish();
  return out;
}
