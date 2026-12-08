#pragma once
#include "battery_pure.h"

// ===========================================================================
// Battery SOC / SOH runtime.
//
// Read-only: nothing here transmits. The CAN tasks hand every physical frame to
// batteryRuntimeIngestPhysical() next to preheat's ingest; the web task reads a
// consistent copy through batteryRuntimeSnapshot(). Both sides go through
// batteryMux, the same pattern preheat uses, and nothing slow runs inside it.
//
// Failure handling, by design:
//   - a bad frame never overwrites the last good value; it bumps a counter and
//     records why (lastBadReason) so a field report shows the cause;
//   - a good value older than BATTERY_FRESH_MS is reported STALE, not as current;
//   - SOC falls back from 0x292 (the car's own UI percentage) to 0x352 energy
//     when 0x292 is missing or invalid, and says which one it used;
//   - the beginning-of-life energy is kept once seen, because it does not change
//     over a drive and several cars only send it now and then.
// ===========================================================================

static portMUX_TYPE batteryMux = portMUX_INITIALIZER_UNLOCKED;

static bool batterySocSeen = false;          // a valid 0x292 has arrived
static uint32_t batterySocMs = 0;
static BatterySocFramePure batterySoc = {};
static uint8_t batterySocLastStatus = BATTERY_STATUS_NO_DATA;

static bool batteryEnergySeen = false;       // a valid 0x352 has arrived
static uint32_t batteryEnergyMs = 0;
static BatteryEnergyFramePure batteryEnergy = {};
static uint8_t batteryEnergyLastStatus = BATTERY_STATUS_NO_DATA;

static bool batteryBolValid = false;         // sticky for the power cycle
static uint16_t batteryBolKwhX10 = 0;

static uint32_t batteryRx292 = 0, batteryRx352 = 0;
static uint32_t batteryBad292 = 0, batteryBad352 = 0;
static uint8_t batteryLastBadReason = BATTERY_STATUS_NO_DATA;
static uint16_t batteryLastBadId = 0;

enum BatterySocSourcePure : uint8_t {
  BATTERY_SOC_SOURCE_NONE = 0,
  BATTERY_SOC_SOURCE_UI = 1,       // 0x292 SOCUI292
  BATTERY_SOC_SOURCE_ENERGY = 2,   // 0x352 remaining / full above the buffer
};

static inline const char *batterySocSourceName(uint8_t s) {
  switch (s) {
    case BATTERY_SOC_SOURCE_UI: return "ui";
    case BATTERY_SOC_SOURCE_ENERGY: return "energy";
    default: return "none";
  }
}

struct BatteryRuntimeSnapshot {
  // State of charge
  bool socValid;
  uint16_t socX10;
  uint8_t socSource;
  uint8_t socStatus;
  uint32_t socAgeMs;
  bool socDetailValid;          // min / max / ave from 0x292
  uint16_t socMinX10, socMaxX10, socAveX10;
  // Energy
  bool energyValid;
  uint16_t fullPackKwhX10;
  uint16_t nominalRemainingKwhX10;
  uint16_t bufferKwhX10;
  bool bufferValid;
  bool fullChargeComplete;
  uint8_t energyStatus;
  uint32_t energyAgeMs;
  // State of health
  bool healthValid;
  uint16_t healthX10;           // capped at 100.0 %
  uint16_t healthRawX10;        // unclamped ratio
  uint8_t healthStatus;
  bool bolValid;
  uint16_t bolKwhX10;
  // Diagnostics
  uint32_t rx292, rx352, bad292, bad352;
  uint8_t lastBadReason;
  uint16_t lastBadId;
};

static inline void batteryRecordBad(uint16_t id, uint8_t status) {
  if (id == BATTERY_SOC_ID) batteryBad292++;
  else batteryBad352++;
  batteryLastBadReason = status;
  batteryLastBadId = id;
}

static inline void batteryRuntimeObserve(uint16_t id, uint8_t dlc, const uint8_t *data,
                                         uint32_t now) {
  if (id == BATTERY_SOC_ID) {
    BatterySocFramePure f;
    const uint8_t st = batteryDecodeSocPure(data, dlc, f);
    portENTER_CRITICAL(&batteryMux);
    batteryRx292++;
    batterySocLastStatus = st;
    if (st == BATTERY_STATUS_OK) {
      batterySoc = f;
      batterySocSeen = true;
      batterySocMs = now;
      if (f.bolValid) {
        batteryBolValid = true;
        batteryBolKwhX10 = f.bolKwhX10;
      }
    } else {
      batteryRecordBad(id, st);
    }
    portEXIT_CRITICAL(&batteryMux);
    return;
  }
  if (id == BATTERY_ENERGY_ID) {
    BatteryEnergyFramePure f;
    const uint8_t st = batteryDecodeEnergyPure(data, dlc, f);
    portENTER_CRITICAL(&batteryMux);
    batteryRx352++;
    batteryEnergyLastStatus = st;
    if (st == BATTERY_STATUS_OK) {
      batteryEnergy = f;
      batteryEnergySeen = true;
      batteryEnergyMs = now;
    } else {
      batteryRecordBad(id, st);
    }
    portEXIT_CRITICAL(&batteryMux);
  }
}

// Called from the CAN tasks for every standard data frame, like preheat's ingest.
static inline void batteryRuntimeIngestPhysical(uint8_t bus, uint32_t id, uint8_t dlc,
                                                const uint8_t *data) {
  if (!data || dlc > 8 || id > 0x7ff) return;
  if (!batteryObserveBusPure(bus, (uint16_t)id)) return;
  batteryRuntimeObserve((uint16_t)id, dlc, data, (uint32_t)millis());
}

// Status of a signal that has been seen at least once: OK when fresh, STALE when
// old. When the latest frame was bad the bad reason wins over STALE, because it
// explains why there is nothing fresh.
static inline uint8_t batteryAgeStatus(bool seen, bool fresh, uint8_t last) {
  if (!seen) return last == BATTERY_STATUS_NO_DATA ? BATTERY_STATUS_NO_DATA : last;
  if (fresh) return BATTERY_STATUS_OK;
  return last == BATTERY_STATUS_OK ? BATTERY_STATUS_STALE : last;
}

static inline void batteryRuntimeSnapshot(uint32_t now, BatteryRuntimeSnapshot &out) {
  out = {};
  portENTER_CRITICAL(&batteryMux);
  const bool socSeen = batterySocSeen, energySeen = batteryEnergySeen;
  const uint32_t socMs = batterySocMs, energyMs = batteryEnergyMs;
  const BatterySocFramePure soc = batterySoc;
  const BatteryEnergyFramePure energy = batteryEnergy;
  const uint8_t socLast = batterySocLastStatus, energyLast = batteryEnergyLastStatus;
  out.bolValid = batteryBolValid;
  out.bolKwhX10 = batteryBolKwhX10;
  out.rx292 = batteryRx292;
  out.rx352 = batteryRx352;
  out.bad292 = batteryBad292;
  out.bad352 = batteryBad352;
  out.lastBadReason = batteryLastBadReason;
  out.lastBadId = batteryLastBadId;
  portEXIT_CRITICAL(&batteryMux);

  const bool socFresh = batteryFreshPure(socSeen, socMs, now);
  const bool energyFresh = batteryFreshPure(energySeen, energyMs, now);

  // Energy
  out.energyStatus = batteryAgeStatus(energySeen, energyFresh, energyLast);
  out.energyAgeMs = energySeen ? (uint32_t)(now - energyMs) : 0u;
  if (energyFresh) {
    out.energyValid = true;
    out.fullPackKwhX10 = energy.fullPackKwhX10;
    out.nominalRemainingKwhX10 = energy.nominalRemainingKwhX10;
    out.bufferKwhX10 = energy.bufferKwhX10;
    out.bufferValid = energy.bufferValid;
    out.fullChargeComplete = energy.fullChargeComplete;
  }

  // State of charge: the car's own UI value first, energy as the fallback.
  const uint8_t uiStatus = batteryAgeStatus(socSeen, socFresh, socLast);
  if (socFresh) {
    out.socValid = true;
    out.socX10 = soc.uiX10;
    out.socSource = BATTERY_SOC_SOURCE_UI;
    out.socStatus = BATTERY_STATUS_OK;
    out.socAgeMs = (uint32_t)(now - socMs);
    out.socDetailValid = true;
    out.socMinX10 = soc.minX10;
    out.socMaxX10 = soc.maxX10;
    out.socAveX10 = soc.aveX10;
  } else if (energyFresh && batterySocFromEnergyPure(energy, out.socX10)) {
    out.socValid = true;
    out.socSource = BATTERY_SOC_SOURCE_ENERGY;
    out.socStatus = BATTERY_STATUS_OK;
    out.socAgeMs = (uint32_t)(now - energyMs);
  } else {
    out.socStatus = uiStatus != BATTERY_STATUS_NO_DATA ? uiStatus : out.energyStatus;
    out.socAgeMs = socSeen ? (uint32_t)(now - socMs) : 0u;
  }

  // State of health needs a current full-pack energy and a baseline.
  if (!energyFresh) {
    out.healthStatus = out.energyStatus;
  } else {
    out.healthStatus = batteryHealthPure(energy.fullPackKwhX10, out.bolKwhX10, out.bolValid,
                                         out.healthRawX10, out.healthX10);
    out.healthValid = out.healthStatus == BATTERY_STATUS_OK;
  }
}
