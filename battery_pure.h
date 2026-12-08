#pragma once
#include <stdint.h>

// ===========================================================================
// Battery state of charge and state of health - host-testable pure logic.
//
// Two BMS frames on the Vehicle/Body bus carry everything this needs. The map
// is the community Model 3 DBC (joshwardell/model3dbc, Model3CAN.dbc), VehicleBus,
// little-endian @1 - bit N is byte[N>>3] bit (N&7):
//
// 0x292 ID292BMS_SOC, DLC 8
//   bits  0..9   SOCmin292                     0.1 %
//   bits 10..19  SOCUI292                      0.1 %   <- the number the car shows
//   bits 20..29  SOCmax292                     0.1 %
//   bits 30..39  SOCave292                     0.1 %
//   bits 40..49  BattBeginningOfLifeEnergy292  0.1 kWh, SNA 1023
//   bits 50..57  BMS_battTempPct               0.4 %,   SNA 255
//
// 0x352 ID352BMS_energyStatus, DLC 8
//   bits  0..10  BMS_nominalFullPackEnergy     0.1 kWh, SNA 2047
//   bits 11..21  BMS_nominalEnergyRemaining    0.1 kWh, SNA 2047
//   bits 22..32  BMS_expectedEnergyRemaining   0.1 kWh, SNA 2047
//   bits 33..43  BMS_idealEnergyRemaining      0.1 kWh, SNA 2047
//   bits 44..54  BMS_energyToChargeComplete    0.1 kWh, SNA 2047
//   bits 55..62  BMS_energyBuffer              0.1 kWh, SNA 255
//   bit  63      BMS_fullChargeComplete
//
// Health is not a signal of its own. It is the pack's present full capacity
// over its capacity when new:
//
//   healthPct = nominalFullPackEnergy / BattBeginningOfLifeEnergy * 100
//
// Every value is carried as an integer in tenths (0.1 % / 0.1 kWh), the same
// convention preheat uses for its x10 temperatures, so nothing here needs float.
//
// Why so much checking: the DBC is not Tesla's own, and later firmware has
// re-laid some BMS frames (0x352 in particular gained a mux on newer cars). A
// frame read with the wrong layout still decodes into numbers. The plausibility
// gates below are what turn "a different layout" into INVALID instead of a
// confident wrong percentage on the lock screen.
// ===========================================================================

static constexpr uint16_t BATTERY_SOC_ID = 0x292u;
static constexpr uint16_t BATTERY_ENERGY_ID = 0x352u;
static constexpr uint8_t BATTERY_DLC = 8u;

static constexpr uint16_t BATTERY_SOC_MAX_X10 = 1000u;        // 100.0 %
static constexpr uint16_t BATTERY_BOL_SNA = 1023u;
static constexpr uint16_t BATTERY_ENERGY_SNA = 2047u;
static constexpr uint8_t  BATTERY_BUFFER_SNA = 255u;

// Packs Tesla has shipped are roughly 50..100 kWh new. The window is wide on
// purpose: it only has to reject a misread layout, not police a pack size.
static constexpr uint16_t BATTERY_PACK_MIN_KWH_X10 = 300u;    //  30.0 kWh
static constexpr uint16_t BATTERY_PACK_MAX_KWH_X10 = 1100u;   // 110.0 kWh

// SOCmin/SOCave/SOCmax are brick statistics: min <= ave <= max must hold. The
// slack absorbs rounding between three separately quantised signals.
static constexpr uint16_t BATTERY_SOC_ORDER_SLACK_X10 = 10u;  // 1.0 %

// A pack can read slightly above its nameplate when new; far outside that the
// two frames are not describing the same pack (or one is misread).
static constexpr uint16_t BATTERY_HEALTH_MIN_X10 = 500u;      //  50.0 %
static constexpr uint16_t BATTERY_HEALTH_MAX_X10 = 1150u;     // 115.0 %
static constexpr uint16_t BATTERY_HEALTH_CAP_X10 = 1000u;     // shown as <= 100.0 %

// 0x292 / 0x352 both run around 1 Hz on the captures we have; ten seconds
// without a fresh valid frame is reported as STALE rather than as the old value.
static constexpr uint32_t BATTERY_FRESH_MS = 10000u;

enum BatteryStatusPure : uint8_t {
  BATTERY_STATUS_NO_DATA = 0,       // never seen a frame
  BATTERY_STATUS_OK = 1,
  BATTERY_STATUS_STALE = 2,         // had data, nothing fresh for BATTERY_FRESH_MS
  BATTERY_STATUS_SNA = 3,           // the car marked the signal "not available"
  BATTERY_STATUS_OUT_OF_RANGE = 4,  // decoded, but outside physical limits
  BATTERY_STATUS_INCONSISTENT = 5,  // fields of one frame contradict each other
  BATTERY_STATUS_BAD_DLC = 6,       // wrong length: a different frame on this ID
  BATTERY_STATUS_NO_BASELINE = 7,   // health: no valid beginning-of-life energy yet
};

static inline const char *batteryStatusNamePure(uint8_t s) {
  switch (s) {
    case BATTERY_STATUS_NO_DATA: return "NO_DATA";
    case BATTERY_STATUS_OK: return "OK";
    case BATTERY_STATUS_STALE: return "STALE";
    case BATTERY_STATUS_SNA: return "SNA";
    case BATTERY_STATUS_OUT_OF_RANGE: return "OUT_OF_RANGE";
    case BATTERY_STATUS_INCONSISTENT: return "INCONSISTENT";
    case BATTERY_STATUS_BAD_DLC: return "BAD_DLC";
    case BATTERY_STATUS_NO_BASELINE: return "NO_BASELINE";
    default: return "UNKNOWN";
  }
}

static inline uint32_t batteryGetBitsPure(const uint8_t *d, uint8_t start, uint8_t len) {
  uint32_t v = 0;
  for (uint8_t i = 0; i < len; i++) {
    const uint8_t bit = (uint8_t)(start + i);
    v |= (uint32_t)((d[bit >> 3] >> (bit & 7u)) & 1u) << i;
  }
  return v;
}

// --- 0x292 ---------------------------------------------------------------
struct BatterySocFramePure {
  uint16_t uiX10;
  uint16_t minX10;
  uint16_t maxX10;
  uint16_t aveX10;
  uint16_t bolKwhX10;   // 0 when the car sends SNA
  bool bolValid;
};

// Returns BATTERY_STATUS_OK when the SOC fields are usable. The beginning-of-life
// energy is optional - several cars send SNA there - so a missing or implausible
// BOL clears bolValid without rejecting the SOC.
static inline uint8_t batteryDecodeSocPure(const uint8_t *d, uint8_t dlc,
                                           BatterySocFramePure &out) {
  out = {};
  if (!d || dlc != BATTERY_DLC) return BATTERY_STATUS_BAD_DLC;
  out.minX10 = (uint16_t)batteryGetBitsPure(d, 0, 10);
  out.uiX10 = (uint16_t)batteryGetBitsPure(d, 10, 10);
  out.maxX10 = (uint16_t)batteryGetBitsPure(d, 20, 10);
  out.aveX10 = (uint16_t)batteryGetBitsPure(d, 30, 10);
  const uint16_t bol = (uint16_t)batteryGetBitsPure(d, 40, 10);

  // The SOC fields carry no SNA code; an all-ones value is the 10-bit ceiling
  // and is out of range anyway.
  if (out.uiX10 > BATTERY_SOC_MAX_X10 || out.minX10 > BATTERY_SOC_MAX_X10 ||
      out.maxX10 > BATTERY_SOC_MAX_X10 || out.aveX10 > BATTERY_SOC_MAX_X10)
    return BATTERY_STATUS_OUT_OF_RANGE;
  if (out.minX10 > out.aveX10 + BATTERY_SOC_ORDER_SLACK_X10 ||
      out.aveX10 > out.maxX10 + BATTERY_SOC_ORDER_SLACK_X10)
    return BATTERY_STATUS_INCONSISTENT;

  if (bol != BATTERY_BOL_SNA && bol >= BATTERY_PACK_MIN_KWH_X10 &&
      bol <= BATTERY_PACK_MAX_KWH_X10) {
    out.bolKwhX10 = bol;
    out.bolValid = true;
  }
  return BATTERY_STATUS_OK;
}

// --- 0x352 ---------------------------------------------------------------
struct BatteryEnergyFramePure {
  uint16_t fullPackKwhX10;
  uint16_t nominalRemainingKwhX10;
  uint16_t bufferKwhX10;     // 0 when SNA
  bool bufferValid;
  bool fullChargeComplete;
};

static inline uint8_t batteryDecodeEnergyPure(const uint8_t *d, uint8_t dlc,
                                              BatteryEnergyFramePure &out) {
  out = {};
  if (!d || dlc != BATTERY_DLC) return BATTERY_STATUS_BAD_DLC;
  const uint16_t full = (uint16_t)batteryGetBitsPure(d, 0, 11);
  const uint16_t remaining = (uint16_t)batteryGetBitsPure(d, 11, 11);
  const uint8_t buffer = (uint8_t)batteryGetBitsPure(d, 55, 8);
  if (full == BATTERY_ENERGY_SNA || remaining == BATTERY_ENERGY_SNA)
    return BATTERY_STATUS_SNA;
  if (full < BATTERY_PACK_MIN_KWH_X10 || full > BATTERY_PACK_MAX_KWH_X10)
    return BATTERY_STATUS_OUT_OF_RANGE;
  // Remaining energy cannot exceed what the pack holds when full.
  if (remaining > full) return BATTERY_STATUS_INCONSISTENT;
  out.fullPackKwhX10 = full;
  out.nominalRemainingKwhX10 = remaining;
  if (buffer != BATTERY_BUFFER_SNA && buffer < full) {
    out.bufferKwhX10 = buffer;
    out.bufferValid = true;
  }
  out.fullChargeComplete = ((d[7] >> 7) & 1u) != 0u;
  return BATTERY_STATUS_OK;
}

// SOC from energy, the fallback when 0x292 is missing: the usable share of the
// pack above the reserve buffer - the same definition the car's UI percentage
// follows. Result in 0.1 %, clamped to 0..100.0.
static inline bool batterySocFromEnergyPure(const BatteryEnergyFramePure &e,
                                            uint16_t &socX10) {
  if (e.fullPackKwhX10 == 0u) return false;
  const uint16_t buffer = e.bufferValid ? e.bufferKwhX10 : 0u;
  if (buffer >= e.fullPackKwhX10) return false;
  const int32_t usable = (int32_t)e.fullPackKwhX10 - buffer;
  int32_t above = (int32_t)e.nominalRemainingKwhX10 - buffer;
  if (above < 0) above = 0;
  int32_t soc = (above * 1000 + usable / 2) / usable;
  if (soc > (int32_t)BATTERY_SOC_MAX_X10) soc = BATTERY_SOC_MAX_X10;
  socX10 = (uint16_t)soc;
  return true;
}

// Health in 0.1 %. rawX10 is the unclamped ratio (a new pack may read 101 %);
// shownX10 is capped at 100.0 % for display. Returns a BatteryStatusPure.
static inline uint8_t batteryHealthPure(uint16_t fullPackKwhX10, uint16_t bolKwhX10,
                                        bool bolValid, uint16_t &rawX10,
                                        uint16_t &shownX10) {
  rawX10 = 0;
  shownX10 = 0;
  if (!bolValid || bolKwhX10 == 0u) return BATTERY_STATUS_NO_BASELINE;
  if (fullPackKwhX10 == 0u) return BATTERY_STATUS_NO_DATA;
  const uint32_t ratio = ((uint32_t)fullPackKwhX10 * 1000u + bolKwhX10 / 2u) / bolKwhX10;
  if (ratio < BATTERY_HEALTH_MIN_X10 || ratio > BATTERY_HEALTH_MAX_X10)
    return BATTERY_STATUS_INCONSISTENT;
  rawX10 = (uint16_t)ratio;
  shownX10 = rawX10 > BATTERY_HEALTH_CAP_X10 ? BATTERY_HEALTH_CAP_X10 : rawX10;
  return BATTERY_STATUS_OK;
}

static inline bool batteryFreshPure(bool seen, uint32_t lastMs, uint32_t now) {
  return seen && (uint32_t)(now - lastMs) <= BATTERY_FRESH_MS;
}

// P4 physical bus numbering: BODY=0, CHASSIS=1, PARTY=2. Both frames are on the
// Vehicle bus, which is the BODY controller on every profile (preheat reads its
// BMS frames there for the same reason).
static inline bool batteryObserveBusPure(uint8_t bus, uint16_t id) {
  return bus == 0u && (id == BATTERY_SOC_ID || id == BATTERY_ENERGY_ID);
}
