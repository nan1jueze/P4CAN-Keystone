// ─────────────────────────────────────────────────────────────
// 开机记录器（boot flight recorder）
//
// 目的：把「上车那几秒到底发生了什么」变成可读的事实，而不是猜。
//   · 每条总线第一次收到报文、第一次收到 0x331 的时刻
//   · 我们自己第一次补发成功/失败的时刻
//   · 补发窗口的每一次开/合与原因
//   · 每条总线上前 48 个不同 CAN ID 的首次出现时刻
//   · 疑似车机重启事件
// 上电后 120 s 落一份摘要进 NVS（bootrec/last），断电也在；
// 同时打一遍串口。页面用 GET /api/system/bootrecorder 读「本次 + 上次」。
//
// 全部是只读观测，不发任何帧，不改变任何时序。
// ─────────────────────────────────────────────────────────────
#pragma once

#include <Arduino.h>
#include <Preferences.h>
#include <esp_system.h>

#define BOOTREC_NS            "bootrec"
#define BOOTREC_KEY_LAST      "last"
#define BOOTREC_WINDOW_MS     120000u   // 上电后记录多久落盘
#define BOOTREC_TIMELINE_CAP      64u
#define BOOTREC_ID_CAP            48u
#define BOOTREC_PERSIST_TL        24u   // 落盘时只留最近 24 条
#define BOOTREC_PERSIST_IDS       24u
#define BOOTREC_MAX_CHARS       3600u   // NVS 一页能放下的字符串上限
#define BOOTREC_SECONDS            60u  // 每秒每总线的收帧直方图，用来看出车机重启

enum BootRecKind : uint8_t {
  BR_BOOT = 0,
  BR_CAN_READY,          // arg = 总线号
  BR_BUS_ALIVE,          // arg = 总线号
  BR_STOCK331,           // arg = 总线号
  BR_REPLAY_OK,
  BR_REPLAY_FAIL,
  BR_WINDOW_OPEN,        // value = arm reason
  BR_WINDOW_CLOSE,       // value = end reason
  BR_MCU_REBOOT_SUSPECT,
  BR_SLEEP,
  BR_WAKE,
  BR_TOGGLE,
};

struct BootRecEvent {
  uint32_t ms;
  uint8_t  kind;
  uint8_t  arg;
  uint16_t pad;
  uint32_t value;
};

static BootRecEvent brTl[BOOTREC_TIMELINE_CAP] = {};
static volatile uint8_t brTlHead = 0;
static volatile uint8_t brTlCount = 0;
static uint8_t  brIdSeen[3][256] = {};          // 11 位标准帧 bitmap
static uint16_t brFirstId[BOOTREC_ID_CAP] = {};
static uint32_t brFirstIdMs[BOOTREC_ID_CAP] = {};
static uint8_t  brFirstIdBus[BOOTREC_ID_CAP] = {};
static volatile uint8_t brFirstIdCount = 0;
static volatile uint32_t brRxCount[3] = {0, 0, 0};
static volatile uint32_t br331Count[3] = {0, 0, 0};
static volatile uint32_t brFirstRxMs[3] = {0, 0, 0};
static volatile uint32_t brFirst331Ms[3] = {0, 0, 0};
static volatile uint32_t brCanReadyMs[3] = {0, 0, 0};
static volatile uint32_t brFirstReplayOkMs = 0;
static volatile uint32_t brFirstReplayFailMs = 0;
static volatile uint32_t brWindowOpens = 0;
static volatile uint32_t brWindowCloses = 0;
static volatile uint32_t brRbtCount = 0;
static volatile bool brSummaryDone = false;
static volatile int brResetReason = 0;
// 每秒每总线的收帧数（0..59 s）。车机重启 = 它所在总线掉到 0。
static uint16_t brSecBus[3][BOOTREC_SECONDS] = {};
static uint16_t brSecReplay[BOOTREC_SECONDS] = {};
// 每秒的总线错误数 / 仲裁丢失数 / 发送错误计数器(TEC)
static uint16_t brSecErr[3][BOOTREC_SECONDS] = {};
static uint16_t brSecArb[3][BOOTREC_SECONDS] = {};
static uint8_t  brSecTec[3][BOOTREC_SECONDS] = {};
static uint32_t brLastErr[3] = {0, 0, 0};
static uint32_t brLastArb[3] = {0, 0, 0};
static uint32_t brSampleMs = 0;
// 每个 CAN ID 的最长静默间隔：重启的那个节点会在这里露出来。
#define BOOTREC_ID_GAP_SLOTS 32u
struct BootRecIdGap { uint16_t id; uint8_t bus; uint8_t used; uint32_t lastMs; uint32_t maxGapMs; };
static struct BootRecIdGap brGaps[3][BOOTREC_ID_GAP_SLOTS] = {};
// 车自己那几条 0x331 的 byte0：看它会不会从 0x24 变成 0x1B。
#define BOOTREC_331_SEQ 16u
static uint8_t br331SeqByte0[BOOTREC_331_SEQ] = {};
static uint32_t br331SeqMs[BOOTREC_331_SEQ] = {};
static uint8_t br331SeqN = 0;
// 上电后头 10 ms / 100 ms 收到的帧数：判断车在我们上电前是不是已经醒了
static uint16_t brRxFirst10 = 0;
static uint16_t brRxFirst100 = 0;
// 每秒的 rx_missed / rx_overrun 增量：FIFO 溢出 = 我们上电时总线已经在跑
static uint16_t brSecMissed[3][BOOTREC_SECONDS] = {};
static uint16_t brSecOverrun[3][BOOTREC_SECONDS] = {};
static uint32_t brLastMissed[3] = {0, 0, 0};
static uint32_t brLastOverrun[3] = {0, 0, 0};
// 车自己发的 0x331 的 byte0 低 6 位：0x1B = SELF_DRIVING（车没被封禁），
// 其它值 = 封禁。用来确认「补帧这件事到底有没有意义」。
static uint8_t brStock331Byte0 = 0xFF;
static bool brStock331Seen = false;
static uint32_t brT0 = 0;   // setup() 起点；时间线一律用 millis()-brT0，和串口 [BOOT] 行同一把尺

static inline uint32_t bootRecNow() {
  const uint32_t now = (uint32_t)millis();
  return now > brT0 ? (uint32_t)(now - brT0) : 0u;
}

// 自带一份复位原因名称：can_core.h 里的 resetReasonName() 在本文件之后才定义。
static const char *bootRecResetName(int r) {
  switch ((esp_reset_reason_t)r) {
    case ESP_RST_POWERON:   return "POWERON";
    case ESP_RST_EXT:       return "EXTERNAL_RESET";
    case ESP_RST_SW:        return "SOFTWARE_RESET";
    case ESP_RST_PANIC:     return "PANIC";
    case ESP_RST_INT_WDT:   return "INT_WDT";
    case ESP_RST_TASK_WDT:  return "TASK_WDT";
    case ESP_RST_WDT:       return "OTHER_WDT";
    case ESP_RST_DEEPSLEEP: return "DEEPSLEEP";
    case ESP_RST_BROWNOUT:  return "BROWNOUT";
    case ESP_RST_SDIO:      return "SDIO";
    default:                return "UNKNOWN";
  }
}

static const char *bootRecKindName(uint8_t k) {
  switch (k) {
    case BR_BOOT: return "boot";
    case BR_CAN_READY: return "can-ready";
    case BR_BUS_ALIVE: return "bus-alive";
    case BR_STOCK331: return "stock-331";
    case BR_REPLAY_OK: return "replay-ok";
    case BR_REPLAY_FAIL: return "replay-fail";
    case BR_WINDOW_OPEN: return "window-open";
    case BR_WINDOW_CLOSE: return "window-close";
    case BR_MCU_REBOOT_SUSPECT: return "mcu-reboot-suspect";
    case BR_SLEEP: return "sleep";
    case BR_WAKE: return "wake";
    case BR_TOGGLE: return "toggle";
    default: return "note";
  }
}

static void bootRecorderStock331(uint8_t byte0) {
  if (!brStock331Seen) {
    brStock331Seen = true;
    brStock331Byte0 = (uint8_t)(byte0 & 0x3Fu);
  }
  if (br331SeqN < BOOTREC_331_SEQ) {
    br331SeqByte0[br331SeqN] = (uint8_t)(byte0 & 0x3Fu);
    br331SeqMs[br331SeqN] = (uint32_t)millis();
    br331SeqN++;
  }
}

// 每秒采一次总线错误计数与 TEC：我们的注入有没有把总线搞脏。
static void bootRecorderSampleStatus(uint8_t bus, uint32_t errCount, uint32_t arbLost, uint8_t tec,
                                      uint32_t missed, uint32_t overrun) {
  if (bus >= 3u) return;
  const uint32_t now = (uint32_t)millis();
  if (brSampleMs && (uint32_t)(now - brSampleMs) < 1000u) return;
  brSampleMs = now;
  const uint32_t sec = now / 1000u;
  if (sec >= BOOTREC_SECONDS) return;
  brSecMissed[bus][sec] = (uint16_t)(missed - brLastMissed[bus]);
  brSecOverrun[bus][sec] = (uint16_t)(overrun - brLastOverrun[bus]);
  brLastMissed[bus] = missed;
  brLastOverrun[bus] = overrun;
  brSecErr[bus][sec] = (uint16_t)(errCount - brLastErr[bus]);
  brSecArb[bus][sec] = (uint16_t)(arbLost - brLastArb[bus]);
  brSecTec[bus][sec] = tec;
  brLastErr[bus] = errCount;
  brLastArb[bus] = arbLost;
}

static void bootRecorderNote(uint8_t kind, uint8_t arg, uint16_t pad, uint32_t value) {
  BootRecEvent &e = brTl[brTlHead];
  e.ms = bootRecNow();
  e.kind = kind;
  e.arg = arg;
  e.pad = pad;
  e.value = value;
  brTlHead = (uint8_t)((brTlHead + 1u) % BOOTREC_TIMELINE_CAP);
  if (brTlCount < BOOTREC_TIMELINE_CAP) brTlCount++;
}

// 唯一的 RX 观测点：p4CanReceiveRaw() 拿到帧后调用一次。
// 极轻：一次原子自增 + 一次 bitmap 查询，稳态下不改任何东西。
static inline void bootRecorderObserveRx(uint8_t bus, uint32_t id, bool extd) {
  if (bus >= 3u) return;
  uint32_t now = bootRecNow();          // 接收热路径：只取一次时间
  if (!now) now = 1u;
  __atomic_add_fetch(&brRxCount[bus], 1u, __ATOMIC_RELAXED);
  if (!brFirstRxMs[bus]) {
    brFirstRxMs[bus] = now ? now : 1u;
    bootRecorderNote(BR_BUS_ALIVE, bus, 0, now);
  }
  {
    const uint32_t sec = now / 1000u;
    if (sec < BOOTREC_SECONDS) brSecBus[bus][sec]++;
    if (now < 10u) brRxFirst10++;
    else if (now < 100u) brRxFirst100++;
  }
  if (!extd && id <= 0x7FFu) {
    // 记住每个 ID 的最长静默间隔
    struct BootRecIdGap *slot = nullptr;
    struct BootRecIdGap *freeSlot = nullptr;
    for (uint8_t k = 0; k < BOOTREC_ID_GAP_SLOTS; k++) {
      struct BootRecIdGap &g = brGaps[bus][k];
      if (g.used && g.id == (uint16_t)id) { slot = &g; break; }
      if (!g.used && !freeSlot) freeSlot = &g;
    }
    if (!slot && freeSlot) {
      freeSlot->used = 1; freeSlot->id = (uint16_t)id; freeSlot->bus = bus;
      freeSlot->lastMs = now; freeSlot->maxGapMs = 0;
      slot = freeSlot;
    }
    if (slot) {
      const uint32_t gap = now > slot->lastMs ? (uint32_t)(now - slot->lastMs) : 0u;
      if (gap > slot->maxGapMs) slot->maxGapMs = gap;
      slot->lastMs = now;
    }
  }
  if (!extd && id <= 0x7FFu) {
    const uint16_t slot = (uint16_t)(id >> 3);
    const uint8_t bit = (uint8_t)(1u << (id & 7u));
    if (!(brIdSeen[bus][slot] & bit)) {
      brIdSeen[bus][slot] |= bit;
      if (brFirstIdCount < BOOTREC_ID_CAP) {
        const uint8_t i = brFirstIdCount;
        brFirstId[i] = (uint16_t)id;
        brFirstIdBus[i] = bus;
        brFirstIdMs[i] = now;
        brFirstIdCount = (uint8_t)(i + 1u);
      }
    }
  }
  if (id == 0x331u) {
    __atomic_add_fetch(&br331Count[bus], 1u, __ATOMIC_RELAXED);
    if (!brFirst331Ms[bus]) {
      brFirst331Ms[bus] = now ? now : 1u;
      bootRecorderNote(BR_STOCK331, bus, 0, now);
    }
  }
}

static void bootRecorderBegin(uint32_t bootStartMs) {
  brT0 = bootStartMs;
  brResetReason = (int)esp_reset_reason();
  bootRecorderNote(BR_BOOT, 0, 0, (uint32_t)brResetReason);
}

static void bootRecorderCanReady(uint8_t bus) {
  if (bus >= 3u || brCanReadyMs[bus]) return;
  const uint32_t now = bootRecNow() ? bootRecNow() : 1u;
  brCanReadyMs[bus] = now ? now : 1u;
  bootRecorderNote(BR_CAN_READY, bus, 0, now);
}

static void bootRecorderReplay(bool ok) {
  const uint32_t now = bootRecNow() ? bootRecNow() : 1u;
  if (ok) {
    const uint32_t sec = now / 1000u;
    if (sec < BOOTREC_SECONDS) brSecReplay[sec]++;
    if (!brFirstReplayOkMs) { brFirstReplayOkMs = now ? now : 1u; bootRecorderNote(BR_REPLAY_OK, 0, 0, now); }
  } else {
    if (!brFirstReplayFailMs) { brFirstReplayFailMs = now ? now : 1u; bootRecorderNote(BR_REPLAY_FAIL, 0, 0, now); }
  }
}

static void bootRecorderWindow(bool open, uint8_t reason) {
  if (open) __atomic_add_fetch(&brWindowOpens, 1u, __ATOMIC_RELAXED);
  else      __atomic_add_fetch(&brWindowCloses, 1u, __ATOMIC_RELAXED);
  bootRecorderNote(open ? BR_WINDOW_OPEN : BR_WINDOW_CLOSE, 0, 0, reason);
}

static void bootRecorderRbt(uint32_t silenceMs) {
  __atomic_add_fetch(&brRbtCount, 1u, __ATOMIC_RELAXED);
  bootRecorderNote(BR_MCU_REBOOT_SUSPECT, 0, 0, silenceMs);
}

// 紧凑 JSON。maxIds / maxTl 用来控制落盘体积。
static String bootRecorderJson(uint8_t maxIds, uint8_t maxTl) {
  String j = "{";
  j += "\"resetReason\":"; j += String(brResetReason);
  j += ",\"resetName\":\""; j += bootRecResetName(brResetReason); j += "\"";
  j += ",\"rx\":[";
  for (uint8_t b = 0; b < 3u; b++) {
    if (b) j += ',';
    j += "{\"bus\":"; j += String(b);
    j += ",\"rx\":"; j += String((unsigned long)brRxCount[b]);
    j += ",\"firstRxMs\":"; j += String((unsigned long)brFirstRxMs[b]);
    j += ",\"canReadyMs\":"; j += String((unsigned long)brCanReadyMs[b]);
    j += ",\"n331\":"; j += String((unsigned long)br331Count[b]);
    j += ",\"first331Ms\":"; j += String((unsigned long)brFirst331Ms[b]);
    j += "}";
  }
  j += "]";
  j += ",\"stock331Byte0\":"; j += brStock331Seen ? String((unsigned)brStock331Byte0) : String(-1);
  j += ",\"rxFirst10\":"; j += String((unsigned)brRxFirst10);
  j += ",\"rxFirst100\":"; j += String((unsigned)brRxFirst100);
  j += ",\"firstReplayOkMs\":"; j += String((unsigned long)brFirstReplayOkMs);
  j += ",\"firstReplayFailMs\":"; j += String((unsigned long)brFirstReplayFailMs);
  j += ",\"windowOpens\":"; j += String((unsigned long)brWindowOpens);
  j += ",\"windowCloses\":"; j += String((unsigned long)brWindowCloses);
  j += ",\"mcuReboots\":"; j += String((unsigned long)brRbtCount);
  j += ",\"ids\":[";
  const uint8_t nIds = brFirstIdCount < maxIds ? brFirstIdCount : maxIds;
  for (uint8_t i = 0; i < nIds; i++) {
    if (i) j += ',';
    char buf[16];
    snprintf(buf, sizeof(buf), "0x%03X", (unsigned)brFirstId[i]);
    j += "{\"bus\":"; j += String(brFirstIdBus[i]);
    j += ",\"id\":\""; j += buf; j += "\"";
    j += ",\"ms\":"; j += String((unsigned long)brFirstIdMs[i]);
    j += "}";
  }
  j += "]";
  j += ",\"sec\":[";
  {
    bool firstSec = true;
    for (uint8_t s = 0; s < BOOTREC_SECONDS; s++) {
      if (!brSecBus[0][s] && !brSecBus[1][s] && !brSecBus[2][s] && !brSecReplay[s]) continue;
      if (!firstSec) j += ',';
      firstSec = false;
      // 紧凑写法：[秒, bus0, bus1, bus2, 补发次数]
      j += '['; j += String((unsigned)s); j += ',';
      j += String((unsigned)brSecBus[0][s]); j += ',';
      j += String((unsigned)brSecBus[1][s]); j += ',';
      j += String((unsigned)brSecBus[2][s]); j += ',';
      j += String((unsigned)brSecReplay[s]);
      j += ']';
    }
  }
  j += "]";
  j += ",\"err\":[";
  {
    bool firstErr = true;
    for (uint8_t s = 0; s < BOOTREC_SECONDS; s++) {
      const bool any = brSecErr[0][s] || brSecErr[1][s] || brSecErr[2][s] ||
                       brSecArb[0][s] || brSecArb[1][s] || brSecArb[2][s];
      if (!any) continue;
      if (!firstErr) j += ',';
      firstErr = false;
      j += '['; j += String((unsigned)s); j += ',';
      j += String((unsigned)brSecErr[0][s]); j += ',';
      j += String((unsigned)brSecErr[1][s]); j += ',';
      j += String((unsigned)brSecErr[2][s]); j += ',';
      j += String((unsigned)brSecArb[0][s]); j += ',';
      j += String((unsigned)brSecArb[1][s]); j += ',';
      j += String((unsigned)brSecArb[2][s]); j += ',';
      j += String((unsigned)brSecTec[0][s]); j += ',';
      j += String((unsigned)brSecTec[1][s]); j += ',';
      j += String((unsigned)brSecTec[2][s]);
      j += ']';
    }
  }
  j += "]";
  j += ",\"seq331\":[";
  for (uint8_t i = 0; i < br331SeqN; i++) {
    if (i) j += ',';
    j += '['; j += String((unsigned long)br331SeqMs[i]); j += ',';
    j += String((unsigned)br331SeqByte0[i]); j += ']';
  }
  j += "]";
  j += ",\"gaps\":[";
  {
    bool firstGap = true;
    for (uint8_t b = 0; b < 3u; b++) {
      for (uint8_t k = 0; k < BOOTREC_ID_GAP_SLOTS; k++) {
        const struct BootRecIdGap &g = brGaps[b][k];
        if (!g.used || g.maxGapMs < 1000u) continue;
        if (!firstGap) j += ',';
        firstGap = false;
        j += "{\"bus\":"; j += String((unsigned)g.bus);
        j += ",\"id\":\"0x"; j += String((unsigned)g.id, HEX);
        j += "\",\"gapMs\":"; j += String((unsigned long)g.maxGapMs);
        j += "}";
      }
    }
  }
  j += "]";
  j += ",\"missed\":[";
  {
    bool firstM = true;
    for (uint8_t s = 0; s < BOOTREC_SECONDS; s++) {
      const bool any = brSecMissed[0][s] || brSecMissed[1][s] || brSecMissed[2][s] ||
                       brSecOverrun[0][s] || brSecOverrun[1][s] || brSecOverrun[2][s];
      if (!any) continue;
      if (!firstM) j += ',';
      firstM = false;
      j += '['; j += String((unsigned)s); j += ',';
      j += String((unsigned)brSecMissed[0][s]); j += ',';
      j += String((unsigned)brSecMissed[1][s]); j += ',';
      j += String((unsigned)brSecMissed[2][s]); j += ',';
      j += String((unsigned)brSecOverrun[0][s]); j += ',';
      j += String((unsigned)brSecOverrun[1][s]); j += ',';
      j += String((unsigned)brSecOverrun[2][s]);
      j += ']';
    }
  }
  j += "]";
  j += ",\"timeline\":[";
  const uint8_t nTl = brTlCount < maxTl ? brTlCount : maxTl;
  for (uint8_t i = 0; i < nTl; i++) {
    // 新的在前
    const uint8_t idx = (uint8_t)((brTlHead + BOOTREC_TIMELINE_CAP - 1u - i) % BOOTREC_TIMELINE_CAP);
    const BootRecEvent &e = brTl[idx];
    if (i) j += ',';
    j += "{\"ms\":"; j += String((unsigned long)e.ms);
    j += ",\"k\":\""; j += bootRecKindName(e.kind); j += "\"";
    j += ",\"a\":"; j += String((unsigned)e.arg);
    j += ",\"v\":"; j += String((unsigned long)e.value);
    j += "}";
  }
  j += "]}";
  return j;
}

static void bootRecorderPrintSerial() {
  P4CAN_SERIAL_PRINTLN("[BOOTREC] -- power-on record --");
  for (uint8_t b = 0; b < 3u; b++) {
    P4CAN_SERIAL_PRINTF("[BOOTREC] bus%u canReady=%lu ms firstRx=%lu ms rx=%lu n331=%lu first331=%lu ms\n",
                        (unsigned)b, (unsigned long)brCanReadyMs[b],
                        (unsigned long)brFirstRxMs[b], (unsigned long)brRxCount[b],
                        (unsigned long)br331Count[b], (unsigned long)brFirst331Ms[b]);
  }
  P4CAN_SERIAL_PRINTF("[BOOTREC] firstReplayOk=%lu ms firstReplayFail=%lu ms windows=%lu/%lu mcuReboots=%lu reset=%s\n",
                      (unsigned long)brFirstReplayOkMs, (unsigned long)brFirstReplayFailMs,
                      (unsigned long)brWindowOpens, (unsigned long)brWindowCloses,
                      (unsigned long)brRbtCount,
                      bootRecResetName(brResetReason));
  const uint8_t nTl = brTlCount;
  for (uint8_t i = 0; i < nTl; i++) {
    const uint8_t idx = (uint8_t)((brTlHead + BOOTREC_TIMELINE_CAP - 1u - i) % BOOTREC_TIMELINE_CAP);
    const BootRecEvent &e = brTl[idx];
    P4CAN_SERIAL_PRINTF("[BOOTREC]   %8lu ms  %-20s arg=%u value=%lu\n",
                        (unsigned long)e.ms, bootRecKindName(e.kind),
                        (unsigned)e.arg, (unsigned long)e.value);
  }
}

static void bootRecorderPersist() {
  // 直方图全留；ID 与时间线按预算缩。放不下时整块去掉，绝不截断成非法 JSON
  // （上一次就是截断成 1800 字符，60 秒的直方图只剩 18 秒）。
  String s = bootRecorderJson(BOOTREC_PERSIST_IDS, BOOTREC_PERSIST_TL);
  if (s.length() > BOOTREC_MAX_CHARS) s = bootRecorderJson(0u, BOOTREC_PERSIST_TL);
  if (s.length() > BOOTREC_MAX_CHARS) s = bootRecorderJson(0u, 0u);
  if (s.length() > BOOTREC_MAX_CHARS) return;
  Preferences p;
  if (!p.begin(BOOTREC_NS, false)) return;
  p.putString(BOOTREC_KEY_LAST, s);
  p.end();
}

static String bootRecorderLastJson() {
  Preferences p;
  if (!p.begin(BOOTREC_NS, true)) return String("null");
  String s = p.getString(BOOTREC_KEY_LAST, "");
  p.end();
  if (!s.length()) return String("null");
  return s;
}

// loop() 里调：到点落盘 + 打串口，各只做一次。
static void bootRecorderTick() {
  if (brSummaryDone) return;
  if ((uint32_t)millis() < BOOTREC_WINDOW_MS) return;
  brSummaryDone = true;
  bootRecorderPersist();
  bootRecorderPrintSerial();
}
