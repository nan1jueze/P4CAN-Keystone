#pragma once
#include <stdint.h>
#include <math.h>

// 无限距离召唤（Summon Range Unlock）的纯逻辑部分：不依赖任何硬件，可直接在
// 宿主机上测试。
//
// 机制（移植自 lipanlp/Tesla-P4CAN-Ultra 的 summon_range_unlock.h，方案源头是
// baicyber/P4can-No-Reboot，均为 GPL-3.0，详见 NOTICE.md）：
//   智能召唤用 0x3DB (UI_phoneLocationStatus) 里携带的手机 GPS 坐标和车辆自己的
//   0x309 (UI_locationStatus) 坐标做半径检查（约 30 m）。两帧共用同一套 57 bit
//   小端有符号坐标布局：
//     lat: bits 0..27   （28 bit 有符号，单位 1e-6 度）
//     lon: bits 28..56  （29 bit 有符号，单位 1e-6 度）
//   bits 57..63（byte 7 的 bit 1..7）是精度/标志位，改写时必须原样保留。
//   做法：把 0x3DB 里的 lat/lon 换成车辆自己的 0x309 坐标，让车认为手机就在车旁。
//   0x3DC（召唤目标点）只读，用于距离诊断，永远不改写。
//
// 本文件只做「字节 <-> 数值」的换算和判定，不发任何帧。

static constexpr uint32_t SRU_STOCK_FRESH_MS_PURE = 5000u;   // 原厂 0x3DB 新鲜度
static constexpr uint32_t SRU_CAR_FRESH_MS_PURE = 5000u;     // 车辆 0x309 新鲜度
static constexpr uint32_t SRU_GOAL_FRESH_MS_PURE = 10000u;   // 目标点 0x3DC 新鲜度
static constexpr uint32_t SRU_HEARTBEAT_MS_PURE = 100u;      // 心跳补发周期（10 Hz）
static constexpr uint32_t SRU_MIN_ECHO_MS_PURE = 20u;        // 立即回显的最小间隔
static constexpr uint32_t SRU_MAX_DISTANCE_M_PURE = 99999u;  // 距离诊断上限

static constexpr uint32_t SRU_ID_LOCATION_PURE = 0x309u;     // UI_locationStatus（车辆）
static constexpr uint32_t SRU_ID_PHONE_PURE = 0x3DBu;        // UI_phoneLocationStatus
static constexpr uint32_t SRU_ID_GOAL_PURE = 0x3DCu;         // 召唤目标点（只读）

struct SruCoordsPure {
  int32_t latMicro;
  int32_t lonMicro;
};

// 这三个 ID 里只有 0x309 / 0x3DB / 0x3DC 需要处理。
static inline bool sruFrameIdPure(uint32_t id) {
  return id == SRU_ID_LOCATION_PURE || id == SRU_ID_PHONE_PURE ||
         id == SRU_ID_GOAL_PURE;
}

// 57 bit 小端有符号坐标解码。bit 27 / bit 56 是各自的符号位。
static inline SruCoordsPure sruDecodeCoordsPure(const uint8_t d[8]) {
  uint64_t raw = 0;
  for (uint8_t i = 0; i < 8; ++i) raw |= ((uint64_t)d[i]) << (i * 8u);
  int32_t lat = (int32_t)(raw & 0x0FFFFFFFull);
  if (lat & 0x08000000) lat |= (int32_t)0xF0000000u;
  int32_t lon = (int32_t)((raw >> 28) & 0x1FFFFFFFull);
  if (lon & 0x10000000) lon |= (int32_t)0xE0000000u;
  SruCoordsPure out = {lat, lon};
  return out;
}

// 把坐标编码回 8 字节载荷。byte7 的 bit 1..7 是调用方原样保留的精度/标志位；
// bit 0 不是标志位，而是经度最高位（整体 bit 56），必须由 lonMicro 决定。
static inline void sruEncodeCoordsPure(uint8_t out[8], int32_t latMicro,
                                      int32_t lonMicro, uint8_t byte7) {
  const uint64_t raw = ((uint64_t)(uint32_t)latMicro & 0x0FFFFFFFull) |
      (((uint64_t)(uint32_t)lonMicro & 0x1FFFFFFFull) << 28);
  for (uint8_t i = 0; i < 7; ++i) out[i] = (uint8_t)((raw >> (i * 8u)) & 0xFFu);
  out[7] = (uint8_t)((byte7 & 0xFEu) | (uint8_t)((raw >> 56) & 0x01u));
}

// 全 0 坐标（车端还没定位）和越界坐标都不可信，不能拿来当车辆位置。
static inline bool sruCoordsPlausiblePure(int32_t latMicro, int32_t lonMicro) {
  if (latMicro == 0 && lonMicro == 0) return false;
  return latMicro >= -90000000 && latMicro <= 90000000 &&
         lonMicro >= -180000000 && lonMicro <= 180000000;
}

static inline bool sruCarFrameAcceptablePure(const uint8_t d[8]) {
  const SruCoordsPure c = sruDecodeCoordsPure(d);
  return sruCoordsPlausiblePure(c.latMicro, c.lonMicro);
}

// 两帧之间的平面距离（米）。任一端坐标不可信时返回 0。
static inline uint32_t sruDistanceMetersPure(const uint8_t a[8],
                                             const uint8_t b[8]) {
  const SruCoordsPure p = sruDecodeCoordsPure(a);
  const SruCoordsPure q = sruDecodeCoordsPure(b);
  if (!sruCoordsPlausiblePure(p.latMicro, p.lonMicro) ||
      !sruCoordsPlausiblePure(q.latMicro, q.lonMicro)) return 0u;
  const double dLat = (double)(q.latMicro - p.latMicro) * 1e-6 * 111320.0;
  const double cosLat = cos((double)p.latMicro * 1e-6 * 0.017453292519943295);
  const double dLon = (double)(q.lonMicro - p.lonMicro) * 1e-6 * 111320.0 * cosLat;
  const double m = sqrt(dLat * dLat + dLon * dLon);
  if (!(m >= 0.0)) return 0u;
  if (m > (double)SRU_MAX_DISTANCE_M_PURE) return SRU_MAX_DISTANCE_M_PURE;
  return (uint32_t)(m + 0.5);
}

// 构造改写后的 0x3DB：lat/lon（bits 0..56）取车辆坐标，byte 7 的 bit 1..7 保留
// 原厂精度/标志位，bit 0（= bit 56，经度最高位）取车辆坐标。
static inline void sruBuildPatched3dbPure(uint8_t out[8], const uint8_t stock[8],
                                         const uint8_t car[8]) {
  for (uint8_t i = 0; i < 7; ++i) out[i] = car[i];
  out[7] = (uint8_t)((stock[7] & 0xFEu) | (car[7] & 0x01u));
}

// 载荷里的坐标是否已经等于车辆坐标 —— 用来识别「我们自己刚铺上去的那一帧」，
// 避免自收自发形成回环。
static inline bool sruPayloadMatchesCarPure(const uint8_t payload[8],
                                            const uint8_t car[8]) {
  const SruCoordsPure p = sruDecodeCoordsPure(payload);
  const SruCoordsPure c = sruDecodeCoordsPure(car);
  return p.latMicro == c.latMicro && p.lonMicro == c.lonMicro;
}

// 观测时刻为 0 表示「从未见过」，不能当成新鲜。无符号差值天然抗 millis 回绕。
static inline bool sruAgeFreshPure(uint32_t now, uint32_t observedMs,
                                   uint32_t timeoutMs) {
  return observedMs != 0u && (uint32_t)(now - observedMs) <= timeoutMs;
}

static inline const char *sruStateNamePure(bool supported, bool enabled,
                                           bool carFresh, bool stockFresh) {
  if (!supported) return "unsupported";
  if (!enabled) return "off";
  return (carFresh && stockFresh) ? "active" : "standby";
}
