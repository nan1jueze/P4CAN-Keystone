#pragma once
// ─────────────────────────────────────────────────────────────
// 电池电量与健康度（GET /api/battery/stats）—— 只读，不发任何帧。
//
// 数据来自 BODY 总线的 0x292（BMS_SOC）与 0x352（BMS_energyStatus），
// 解析与校验在 battery_pure.h，运行时在 battery_runtime.h（借自
// Kaiser-DMr/p4can-firmware-ban-reboot-fix 的 batt2 实现，GPL-3.0）。
//
// 预估续航不是车机读数：按 15.9 kWh/100km 估算（App 示例的口径），
// 所以 JSON 里带 "rangeEstimated":true，页面据此标注「估算」。
// ─────────────────────────────────────────────────────────────
#include "battery_runtime.h"

// 0x33A UI_range：bit 0..9 = 车机显示的续航（英里），bit 48..7 = 车机显示 SOC（%）。
// 与 0x292 的 BMS 值不同：两者一起变但有 0.8~2.9% 的差，谁也不由谁推导。
static volatile bool p4UiRangeValid = false;
static volatile uint16_t p4UiRangeKm = 0;
static volatile uint8_t p4UiSocPct = 0;
static volatile bool p4UiSocValid = false;
static volatile uint32_t p4UiRangeMs = 0;
static portMUX_TYPE p4UiRangeMux = portMUX_INITIALIZER_UNLOCKED;

static inline void p4UiRangeIngest(uint8_t bus, uint32_t id, uint8_t dlc, const uint8_t *data) {
  if (id != 0x33Au || !data || dlc < 8u || bus != 0u) return;   // 只在物理 BODY 总线上收
  const uint32_t mi = batteryGetBitsPure(data, 0, 10);
  const uint32_t uiSoc = batteryGetBitsPure(data, 48, 7);
  portENTER_CRITICAL(&p4UiRangeMux);
  if (mi > 0u && mi <= 1023u) {
    p4UiRangeKm = (uint16_t)((mi * 1609u + 500u) / 1000u);      // 英里 → km
    p4UiRangeValid = true;
    p4UiRangeMs = (uint32_t)millis();
  }
  if (uiSoc > 0u && uiSoc <= 100u) {
    p4UiSocPct = (uint8_t)uiSoc;
    p4UiSocValid = true;
  }
  portEXIT_CRITICAL(&p4UiRangeMux);
}

static String batteryX10(uint16_t v) {
  return String(v / 10u) + "." + String(v % 10u);
}

static String batteryStatsToJson() {
  BatteryRuntimeSnapshot b = {};
  batteryRuntimeSnapshot((uint32_t)millis(), b);
  String j;
  j.reserve(620);
  j += "{\"ok\":true";
  j += ",\"batterySoc\":"; j += b.socValid ? batteryX10(b.socX10) : "null";
  j += ",\"socStatus\":\""; j += batteryStatusNamePure(b.socStatus); j += "\"";
  j += ",\"socSource\":\""; j += batterySocSourceName(b.socSource); j += "\"";
  j += ",\"socAgeMs\":"; j += String((unsigned long)b.socAgeMs);
  j += ",\"healthPct\":"; j += b.healthValid ? batteryX10(b.healthX10) : "null";
  j += ",\"healthRawPct\":"; j += b.healthValid ? batteryX10(b.healthRawX10) : "null";
  j += ",\"healthStatus\":\""; j += batteryStatusNamePure(b.healthStatus); j += "\"";
  j += ",\"fullPackKwh\":"; j += b.energyValid ? batteryX10(b.fullPackKwhX10) : "null";
  j += ",\"beginningOfLifeKwh\":"; j += b.bolValid ? batteryX10(b.bolKwhX10) : "null";
  j += ",\"nominalRemainingKwh\":"; j += b.energyValid ? batteryX10(b.nominalRemainingKwhX10) : "null";
  j += ",\"bufferKwh\":"; j += (b.energyValid && b.bufferValid) ? batteryX10(b.bufferKwhX10) : "null";
  j += ",\"energyStatus\":\""; j += batteryStatusNamePure(b.energyStatus); j += "\"";
  j += ",\"fullChargeComplete\":"; j += b.fullChargeComplete ? "true" : "false";
  j += ",\"rx292\":"; j += String((unsigned long)b.rx292);
  j += ",\"rx352\":"; j += String((unsigned long)b.rx352);
  j += ",\"bad292\":"; j += String((unsigned long)b.bad292);
  j += ",\"bad352\":"; j += String((unsigned long)b.bad352);
  j += ",\"lastBadReason\":\""; j += batteryStatusNamePure(b.lastBadReason); j += "\"";
  j += ",\"lastBadId\":"; j += String((unsigned)b.lastBadId);
  // 预估续航 = 剩余能量 ÷ 0.159 kWh/km（= 15.9 kWh/100km），四舍五入到 km。
  uint16_t uiRangeKm = 0;
  bool uiRangeOk = false;
  uint8_t uiSoc = 0;
  bool uiSocOk = false;
  portENTER_CRITICAL(&p4UiRangeMux);
  uiRangeOk = p4UiRangeValid; uiRangeKm = p4UiRangeKm;
  uiSocOk = p4UiSocValid; uiSoc = p4UiSocPct;
  portEXIT_CRITICAL(&p4UiRangeMux);
  j += ",\"uiRangeKm\":"; j += uiRangeOk ? String((unsigned)uiRangeKm) : "null";
  j += ",\"uiSocPct\":"; j += uiSocOk ? String((unsigned)uiSoc) : "null";
  if (uiRangeOk) {
    // 车机自己显示的续航（0x33A），不是估算。
    j += ",\"rangeKm\":"; j += String((unsigned)uiRangeKm);
    j += ",\"rangeEstimated\":false";
  } else if (b.energyValid && b.nominalRemainingKwhX10 > 0) {
    const uint32_t rangeKm = (uint32_t)(((uint32_t)b.nominalRemainingKwhX10 * 100u + 159u) / 159u);
    j += ",\"rangeKm\":"; j += String((unsigned long)rangeKm);
    j += ",\"rangeEstimated\":true";
  } else {
    j += ",\"rangeKm\":null,\"rangeEstimated\":true";
  }
  j += "}";
  return j;
}

static void httpBatteryStats() {
  server.send(200, "application/json", batteryStatsToJson());
}
