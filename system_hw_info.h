// ─────────────────────────────────────────────────────────────
// 硬件与系统状态（GET /api/system/hwinfo）—— 只读
//
// 页面「设置 → 硬件与系统状态」用这份数据回答：芯片几核 / 多少 MHz、
// PSRAM 与 Flash 的总量与已用、芯片温度、Wi-Fi 是 802.11 几（C6 协处理器）、
// 蓝牙开没开 / 协议栈 / 配了几个按键。
//
// 全部取自运行中的值，不写死数字；取不到的（如 C6 协处理器固件版本查询失败）
// 如实给 0 / 空，由页面显示「—」，不做无依据的合成。
// ─────────────────────────────────────────────────────────────
#pragma once

#include <Arduino.h>
#include <WiFi.h>
#include "esp_wifi.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_idf_version.h"

static String p4HwJsonEscape(const char *src) {
  String out;
  if (!src) return out;
  for (; *src; ++src) {
    const char c = *src;
    if (c == '"' || c == '\\') { out += '\\'; out += c; }
    else if (c >= 0x20) out += c;
  }
  return out;
}

static const char *p4HwWifiModeName(wifi_mode_t mode) {
  switch (mode) {
    case WIFI_MODE_STA: return "STA";
    case WIFI_MODE_AP: return "AP";
    case WIFI_MODE_APSTA: return "AP+STA";
    default: return "OFF";
  }
}

// 802.11 协议位图 → 人类可读，例如 "802.11b/g/n/ax"
static String p4HwProtoList(uint8_t bits) {
  // 紧凑写法：802.11b/g/n/ax —— 页面和串口都用这个，别把 802.11 重复四遍。
  String s = "802.11";
  bool any = false;
  auto add = [&s, &any](const char *suffix) { if (any) s += '/'; s += suffix; any = true; };
  if (bits & WIFI_PROTOCOL_11B) add("b");
  if (bits & WIFI_PROTOCOL_11G) add("g");
  if (bits & WIFI_PROTOCOL_11N) add("n");
  if (bits & WIFI_PROTOCOL_11A) add("a");
  if (bits & WIFI_PROTOCOL_11AC) add("ac");
  if (bits & WIFI_PROTOCOL_11AX) add("ax");
  if (!any) return String("—");
  return s;
}

// 协议位图 → 「Wi-Fi 几」
static const char *p4HwWifiGen(uint8_t bits) {
  if (bits & WIFI_PROTOCOL_11AX) return "Wi-Fi 6";
  if (bits & WIFI_PROTOCOL_11AC) return "Wi-Fi 5";
  if (bits & WIFI_PROTOCOL_11N) return "Wi-Fi 4";
  if (bits & (WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G)) return "Wi-Fi 1/3";
  return "—";
}

static String p4HwVersion3(const uint32_t v[3]) {
  char buf[24];
  snprintf(buf, sizeof(buf), "%lu.%lu.%lu",
           (unsigned long)v[0], (unsigned long)v[1], (unsigned long)v[2]);
  return String(buf);
}

static const char *p4HwResetReasonName(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON: return "POWERON";
    case ESP_RST_EXT: return "EXT";
    case ESP_RST_SW: return "SW";
    case ESP_RST_PANIC: return "PANIC";
    case ESP_RST_INT_WDT: return "INT_WDT";
    case ESP_RST_TASK_WDT: return "TASK_WDT";
    case ESP_RST_WDT: return "WDT";
    case ESP_RST_DEEPSLEEP: return "DEEPSLEEP";
    case ESP_RST_BROWNOUT: return "BROWNOUT";
    case ESP_RST_SDIO: return "SDIO";
    default: return "OTHER";
  }
}

static String systemHwInfoJson() {
  String j;
  j.reserve(1400);
  j += "{";

  // ── 芯片 ────────────────────────────────────────────────
  const float tempC = temperatureRead();
  const bool tempValid = !isnan(tempC) && tempC > -40.0f && tempC < 150.0f;
  j += "\"chip\":{\"model\":\"";
  j += p4HwJsonEscape(ESP.getChipModel());
  j += "\",\"rev\":"; j += String((unsigned)ESP.getChipRevision());
  j += ",\"cores\":"; j += String((unsigned)ESP.getChipCores());
  j += ",\"cpuMHz\":"; j += String((unsigned long)ESP.getCpuFreqMHz());
  j += ",\"idf\":\"";
  j += p4HwJsonEscape(esp_get_idf_version());
  j += "\",\"core\":\"";
  j += p4HwJsonEscape(ESP.getCoreVersion());
  j += "\",\"tempC\":";
  if (tempValid) {
    char tb[12];
    snprintf(tb, sizeof(tb), "%.1f", (double)tempC);
    j += tb;
  } else {
    j += "null";
  }
  j += ",\"tempValid\":"; j += tempValid ? "true" : "false";
  // Arduino 的温度传感器按 10~50 ℃ 量程安装，读数超出该区间只作参考。
  j += ",\"tempRange\":\"10-50\"";
  j += "}";

  // ── PSRAM ───────────────────────────────────────────────
  const uint32_t psramTotal = ESP.getPsramSize();
  const uint32_t psramFree = ESP.getFreePsram();
  j += ",\"psram\":{\"total\":"; j += String((unsigned long)psramTotal);
  j += ",\"free\":"; j += String((unsigned long)psramFree);
  j += ",\"minFree\":"; j += String((unsigned long)ESP.getMinFreePsram());
  j += ",\"used\":"; j += String((unsigned long)(psramTotal >= psramFree ? psramTotal - psramFree : 0u));
  j += "}";

  // ── Flash ───────────────────────────────────────────────
  const esp_partition_t *running = esp_ota_get_running_partition();
  j += ",\"flash\":{\"chipSize\":"; j += String((unsigned long)ESP.getFlashChipSize());
  j += ",\"speedHz\":"; j += String((unsigned long)ESP.getFlashChipSpeed());
  j += ",\"sketch\":"; j += String((unsigned long)ESP.getSketchSize());
  j += ",\"freeSketch\":"; j += String((unsigned long)ESP.getFreeSketchSpace());
  j += ",\"appLabel\":\"";
  j += running ? p4HwJsonEscape(running->label) : "";
  j += "\",\"appSize\":"; j += String((unsigned long)(running ? running->size : 0u));
  j += ",\"appAddr\":"; j += String((unsigned long)(running ? running->address : 0u));
  j += "}";

  // ── Wi-Fi（含 C6 协处理器）──────────────────────────────
  const wifi_mode_t mode = WiFi.getMode();
  uint8_t protoAp = 0, protoSta = 0;
  const bool protoApOk = (mode == WIFI_MODE_AP || mode == WIFI_MODE_APSTA) &&
                         esp_wifi_get_protocol(WIFI_IF_AP, &protoAp) == ESP_OK;
  const bool protoStaOk = (mode == WIFI_MODE_STA || mode == WIFI_MODE_APSTA) &&
                          esp_wifi_get_protocol(WIFI_IF_STA, &protoSta) == ESP_OK;
  const int32_t channel = (int32_t)WiFi.channel();
  j += ",\"wifi\":{\"mode\":\"";
  j += p4HwWifiModeName(mode);
  j += "\",\"phase\":\"";
  j += p4NetworkPhaseName();
  j += "\",\"apSsid\":\"";
  j += p4HwJsonEscape(WiFi.softAPSSID().c_str());
  j += "\",\"apIp\":\"";
  j += WiFi.softAPIP().toString();
  j += "\",\"apClients\":"; j += String((int)WiFi.softAPgetStationNum());
  j += ",\"channel\":"; j += String((long)channel);
  j += ",\"band\":\""; j += channel > 14 ? "5G" : "2.4G"; j += "\"";
  j += ",\"staConnected\":"; j += (WiFi.status() == WL_CONNECTED) ? "true" : "false";
  j += ",\"staSsid\":\"";
  j += p4HwJsonEscape(WiFi.SSID().c_str());
  j += "\",\"staRssi\":"; j += String((long)WiFi.RSSI());
  j += ",\"apProtoOk\":"; j += protoApOk ? "true" : "false";
  j += ",\"apProto\":\""; j += protoApOk ? p4HwProtoList(protoAp) : String("—"); j += "\"";
  j += ",\"apGen\":\""; j += protoApOk ? p4HwWifiGen(protoAp) : "—"; j += "\"";
  j += ",\"staProtoOk\":"; j += protoStaOk ? "true" : "false";
  j += ",\"staProto\":\""; j += protoStaOk ? p4HwProtoList(protoSta) : String("—"); j += "\"";
  j += ",\"staGen\":\""; j += protoStaOk ? p4HwWifiGen(protoSta) : "—"; j += "\"";
  j += ",\"hostedHost\":\""; j += p4HwVersion3(p4NetworkHostVersion); j += "\"";
  j += ",\"hostedSlave\":\""; j += p4HwVersion3(p4NetworkSlaveVersion); j += "\"";
  j += "}";

  // ── 蓝牙 ────────────────────────────────────────────────
  j += ",\"ble\":{\"enabled\":"; j += s3xyBluetoothEnabled ? "true" : "false";
  j += ",\"taskStarted\":"; j += (s3xyTaskHandle != nullptr) ? "true" : "false";
  j += ",\"stack\":\"NimBLE\"";
  j += ",\"paired\":"; j += String((unsigned)s3xyRegisteredCount());
  j += ",\"maxDevices\":"; j += String((unsigned)S3XY_MAX_DEVICES);
  j += "}";

  // ── 运行时 ──────────────────────────────────────────────
  const uint32_t upS = (uint32_t)(millis() / 1000u);
  j += ",\"sys\":{\"uptimeS\":"; j += String((unsigned long)upS);
  j += ",\"freeHeap\":"; j += String((unsigned long)ESP.getFreeHeap());
  j += ",\"minFreeHeap\":"; j += String((unsigned long)ESP.getMinFreeHeap());
  j += ",\"resetReason\":\""; j += p4HwResetReasonName(esp_reset_reason()); j += "\"";
  j += "}";

  j += "}";
  return j;
}

static void httpSystemHwInfo() {
  server.send(200, "application/json", systemHwInfoJson());
}
