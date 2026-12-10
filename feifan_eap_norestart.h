// ─────────────────────────────────────────────────────────────
// TLSSC 免重启（TLSSC anti-restart）—— 「更多功能」里的一个独立开关
//
// 要解决的问题
// ------------
// TLSSC 恢复（vehicle_logic.h 的 doInjectTlsscRestore）只做一件事：
// 收到车自己发的 0x331 DAS_autopilotConfig → 把 byte0 低 6 位改成
// 0x1B（SELF_DRIVING）→ 原帧照发 + 我们再补一份改过的。
//
// 这是「车发一帧、我们改一帧」的旁路改写，不是主动造帧。而车机（MCU）
// 只在自己启动时读一次 DAS 配置并锁存：如果那一刻总线上还没有被改过的
// 0x331，车机就锁存「封禁」，随即自行重启去重读 —— 用户看到的就是每轮
// 上电黑屏重启一次。上游 Flipper 项目的文档也把 TLSSC Restore 直接标成
// "Triggers MCU reboot"。
//
// 本开关做的事情
// --------------
//   1) 把「上一次成功补丁过的 0x331 载荷」缓存到 NVS（每个上电周期最多
//      写一次，避免频繁擦写）。断电后仍在，下一轮上电即可用。
//   2) 开一个补发窗口，把这条缓存帧补发回总线 —— 不等车先发。这样车机在
//      启动读配置的任何时刻，总线上都已经有一条 SELF_DRIVING 的 0x331。
//   3) 车自己开始发 0x331 就**让位**（不关窗），回到「跟随原厂 + 读改重发」。
//   4) 窗口到期/帧数到上限就停手；车机重启（0x331 静默）会有界重开。
//   5) 开关默认开启；v3.29.3-nr2 起换新 NVS key，旧版升级后也是开启，
//      用户随时可以在页面里关掉（关掉后的状态同样持久化）。
//
// 本版（nr3）相对上一版（nr2）的改动 —— 每一条都对应一个已知的失败模式
// ------------------------------------------------------------------------
//   A) 缓存帧长度按**真实 DLC** 落盘/读回。
//      旧版落盘写死 8 字节、读回也写死 8 字节，而 Model 3/Y 的 0x331 实际是
//      6 字节：断电重启后补发的是**畸形帧**（DLC 8）。别的分支把同类实现
//      撤下的直接原因就是这个。新增 NVS key `eapHexLen`；旧版留下的 16-hex
//      缓存长度未知，本轮**不用于补发**，等车端第一帧 0x331 到达后按真实
//      长度重建并落盘（页面 JSON 里 `cacheLegacy=true` 可见，自愈一次）。
//   B) 窗口 60 s → 180 s。实车实测板子上电到车机真正开始发 0x331 之间可差
//      2~3 分钟，60 s 覆盖不到车机读配置那一刻。
//   C) 窗口前 5 s 以 20 Hz 抢发，之后回落到 10 Hz。
//   D) 车端出现 0x331 只**让位不关窗**；让位门槛由 2 s 改为「0x331 静默 6 s」。
//      旧版 2 s 门槛在原车帧间隔 > 2 s 时会变成「真帧/10 帧补发」交替注入。
//   E) 窗口到期后允许**有界重开**：每个唤醒周期 ≤3 次、两次间隔 ≥30 s、
//      周期总时长 ≤10 min；且要求总线是活的（1 s 内有报文），不向休眠总线补发。
//   F) 车端真帧在「中断 ≥6 s 后」重新出现 = 车机重启过 → **免费续一张窗口**，
//      不占重开预算（因为它是被车的真实行为触发的，不是我们自己在泵）。
//   G) 整车静默 ≥60 s 视为睡着：关窗并复位本轮预算，下次唤醒重新开窗。
//   H) 新增「疑似车机重启」事件环形缓冲（6 条）+ JSON 字段，用来判断黑屏
//      到底是补帧没赶上、还是车机自己在应用配置。
//   I) 新增 feifanEapNrBootPrime()：setup() 里 CAN 任务起来之后、Wi-Fi/BLE/Web
//      启动之前立刻抢发首帧，抢在车机锁存之前到位。
//
// 本版（nr5）相对上一版（nr4）的改动 —— 修「车机重启完再重启」
// ------------------------------------------------------------------
//   实测现象：上车后车机重启一次，重启完又重启一次。
//   设备侧证据（从 NVS 直接读出）：被封车辆=开、TLSSC 恢复=开、免重启=开，
//   缓存帧有效且是真实 DLC 6（1B 00 00 00 00 00），所以不是配置没生效。
//   成因：nr3/nr4 的「0x331 静默 >=6 s → 车机重启过 → 有界重开窗口」把车机
//   自己的重启当成了「该重新铺帧」的信号。车机在**运行中**看到 DAS 配置
//   变化会重启去重读，于是我们每重开一次窗口就换来一次重启。
//   改法：
//     · 车端一旦自己发 0x331（= 车机已起来）就**关窗停手**，不再只是让位。
//     · 0x331 静默只记事件，不再触发重开。
//     · 本唤醒周期内车端说过话，就不再开任何补发窗口（打开开关也一样，
//       页面 JSON 里 stockSeen=true 可以看到）。
//     · 唯一例外：车机重启发生在「距我们上次补发 >=60 s」之后，且每个唤醒
//       周期最多再补一次 —— 那种重启多半不是我们引起的，补一次是合理的。
//     · 整车睡着（总线静默 >=60 s）后复位，下一轮唤醒重新允许补发。
//   代价：如果车机锁存配置的时刻早于本板第一帧，补发仍然来不及 —— 那时
//   会看到一次重启，但不会再有第二次。
//
// 边界与安全
// ----------
//   · 只在「被封车辆」+「TLSSC 恢复」都打开时才动作。少了任何一个都
//     直接返回，绝不替用户决定去改 DAS 配置。
//   · 只走 CAN B（chassis / VH），与 0x331 的原生路由一致。
//   · 过和普通注入一样的闸门：TX 屏障、管理员挂起、USB 被动、epoch。
//   · 没有缓存帧（首次使用 / 旧版长度未知）时什么都不发，页面显示
//     「等待首帧」，不做无依据的合成帧。
//   · 所有发送失败只计数，不阻断 CAN 任务。
//   · 已知时序限制：如果车机比本板更早读完配置（板子供电晚于车机启动），
//     任何软件补发都来不及 —— 那是硬件取电问题，不是这里能解决的。
// ─────────────────────────────────────────────────────────────
#pragma once

#define FEIFAN_EAP_NR_NS      "feifan"   // 与 feifan_api.h 同一个命名空间
// v3.29.3-nr2 起默认开启。换新 key 让旧版（默认关闭、NVS 里存过 eapNr=0）
// 升级后也拿到「开启」这个新默认；用户之后在页面里关闭仍会正常持久化。
#define FEIFAN_EAP_NR_KEY_ON  "eapNrOn"    // 开关本身（跨上电保持）
#define FEIFAN_EAP_NR_KEY_HEX "eapHex"     // 缓存的 0x331 载荷（hex，长度随帧）
#define FEIFAN_EAP_NR_KEY_LEN "eapHexLen"  // 缓存帧的精确 DLC（Model 3/Y 原生 6，不是 8）

#define FEIFAN_EAP_NR_WINDOW_MS        180000u  // 单个补发窗口（nr2 是 60 s）
#define FEIFAN_EAP_NR_FAST_MS            5000u  // 窗口前 5 s 抢发
#define FEIFAN_EAP_NR_FAST_PERIOD_MS       50u  // 抢发周期 = 20 Hz
#define FEIFAN_EAP_NR_PERIOD_MS           100u  // 稳态周期 = 10 Hz
#define FEIFAN_EAP_NR_MAX_FRAMES         1800u  // 单个窗口最多补发帧数
#define FEIFAN_EAP_NR_STOCK_GAP_MS       6000u  // 0x331 静默 >=6 s = 车机重启过 / 让位结束
#define FEIFAN_EAP_NR_BUS_ALIVE_MS       1000u  // 1 s 内有报文才算总线活着
#define FEIFAN_EAP_NR_MAX_REARMS            3u  // 每个唤醒周期最多重开次数
#define FEIFAN_EAP_NR_REARM_MIN_GAP_MS  30000u  // 两次重开的最小间隔
#define FEIFAN_EAP_NR_CYCLE_MAX_MS     600000u  // 每个唤醒周期补发总时长上限（10 min）
#define FEIFAN_EAP_NR_SLEEP_RESET_MS    60000u  // 整线静默 >=60 s 视为睡着，醒来重开新周期
#define FEIFAN_EAP_NR_RBT_CAP               6u  // 疑似车机重启事件环形缓冲条数
#define FEIFAN_EAP_NR_LATE_REARM_GAP_MS  60000u  // nr5：距上次补发 >=60 s 才算「隔了很久」
#define FEIFAN_EAP_NR_MAX_LATE_REARMS        1u  // nr5：每个唤醒周期最多再补一次
#define FEIFAN_EAP_NR_BOOT_PRIME_FRAMES     3u  // 上电抢发帧数
#define FEIFAN_EAP_NR_BOOT_PRIME_GAP_MS     2u  // 上电抢发帧间隔
// 抢跑时总线通常还是静默的（本板 58 ms 就绪，车机要 2~3 s 才发报文）。
// 向静默总线发帧收不到 ACK，每次让 TEC +8；到 255 就 BUS-OFF。所以这里用
// TEC 做自适应闸门：低于阈值就继续抢跑，接近危险就停手，等车机起来、TEC
// 随成功发送回落之后自动恢复。这样既能抢到车机锁存之前那一刻，又不会把
// 控制器推进 BUS-OFF。上游没有这层保护，靠 600 帧上限兜底。
#define FEIFAN_EAP_NR_TEC_LIMIT             96u  // 允许抢跑的最高 TEC
#define FEIFAN_EAP_NR_BLIND_PERIOD_MS      500u  // 总线静默时的抢跑周期（2 Hz）

enum EapNrArmReason : uint8_t {
  EAP_NR_ARM_NONE = 0,
  EAP_NR_ARM_BOOT,        // 板子上电后第一次开窗
  EAP_NR_ARM_WAKE,        // 整车从休眠恢复
  EAP_NR_ARM_REARM,       // 0x331 静默 >=6 s 判定车机重启，有界重开
  EAP_NR_ARM_STOCK_GAP,   // 车端真帧中断后重新出现，免费续窗
  EAP_NR_ARM_TOGGLE,      // 用户在页面上刚打开开关
};

enum EapNrEndReason : uint8_t {
  EAP_NR_END_NONE = 0,
  EAP_NR_END_TIMEOUT,     // 窗口时长到
  EAP_NR_END_FRAMES,      // 帧数到上限
  EAP_NR_END_DISABLED,    // 开关/前提被关掉
  EAP_NR_END_SLEEP,       // 整车睡着
  EAP_NR_END_STOCK,       // nr5：车端已开始自己发 0x331，车机已起来 → 停手
};

struct EapNrRbtEvent {
  uint32_t atMs;             // 事件时刻（uptime ms）
  uint32_t silenceMs;        // 当时 0x331 已经静默多久
  uint16_t burst;            // 当时本窗口已补发帧数
  uint32_t replayOk;         // 当时累计成功补发
  uint32_t lastReplayAgeMs;  // 距上一次补发多久（0 = 从未补发）
  bool     windowOpen;       // 事件发生时窗口是否还开着
};

static volatile bool eapNrEnabled = true;       // 开关（NVS 持久化，默认开启）
static uint8_t eapNrFrame[8] = {};              // 缓存的那条 0x331（已补丁）
static volatile uint8_t eapNrFrameLen = 0;      // 缓存帧的真实 DLC
static volatile bool eapNrFrameValid = false;
static volatile bool eapNrPersisted = false;    // 本轮上电是否已写过 NVS
static volatile uint8_t eapNrPersistedLen = 0;  // 已落盘的那条长度（长度变了要重写）
static volatile bool eapNrCacheLegacy = false;  // NVS 里是旧版 8 字节缓存，长度未知，本轮不用
static volatile uint32_t eapNrStockRx = 0;      // 收到的车端 0x331 帧数
static volatile uint32_t eapNrStockMs = 0;      // 最近一次车端 0x331 的时刻
static volatile uint32_t eapNrReplayOk = 0;
static volatile uint32_t eapNrReplayFail = 0;
static volatile uint32_t eapNrReplayBusy = 0;   // TX 屏障锁被别的注入占用（让位，非真失败）
static volatile uint32_t eapNrReplaySkip = 0;   // 因门控/缺数据跳过的周期数
static volatile uint32_t eapNrLastReplayMs = 0;
// 上一次**尝试**的时刻（含失败）。节流按这个算，而不是只在成功时推进：
// CAN TX 循环每几毫秒就调用一次 tick，如果只有成功才更新时间戳，失败就会
// 每个 tick 重试一遍 —— 实测 replayBusy 涨到 6500、被拒 6499 次。
static volatile uint32_t eapNrLastAttemptMs = 0;
static volatile int16_t eapNrLastErr = 0;   // esp_err_t 高字节非零（如 TIMEOUT=0x107），int8_t 会截断
static volatile uint32_t eapNrArmedMs = 0;      // 窗口起点（兼容旧字段）
static volatile uint16_t eapNrBurst = 0;        // 本窗口已补发帧数

// ── nr3 新增状态 ─────────────────────────────────────────────
static volatile bool eapNrWindowOpen = false;
static volatile uint32_t eapNrWindowStartMs = 0;
static volatile uint8_t eapNrRearms = 0;         // 本唤醒周期已用掉的重开次数
static volatile uint32_t eapNrLastRearmMs = 0;
static volatile uint32_t eapNrCycleStartMs = 0;  // 本唤醒周期起点
static volatile uint32_t eapNrCycleMs = 0;       // 本唤醒周期已累计的窗口时长
static volatile bool eapNrBootArmed = false;     // 上电那一次窗口已经开过
static volatile bool eapNrWasAsleep = false;     // 见过整车静默 >=60 s
static volatile bool eapNrStockHold = false;     // 车端在发 0x331，正在让位
static volatile uint32_t eapNrStockYield = 0;    // 让位周期计数
static volatile bool eapNrFreeRearmPending = false;
static volatile bool eapNrStockSeenCycle = false;  // nr5：本唤醒周期内车端是否已自己发过 0x331
static volatile uint8_t eapNrLateRearms = 0;        // nr5：本唤醒周期已用掉的「隔了很久」补发次数
static volatile uint32_t eapNrLastRxTotal = 0;
static volatile uint32_t eapNrLastTickMs = 0;   // 上一次 tick 的时刻（用于识别任务被停过）
static volatile uint32_t eapNrLastRxChangeMs = 0;
static volatile uint8_t eapNrArmReason = EAP_NR_ARM_NONE;
static volatile uint8_t eapNrEndReason = EAP_NR_END_NONE;
static EapNrRbtEvent eapNrRbt[FEIFAN_EAP_NR_RBT_CAP] = {};
static volatile uint8_t eapNrRbtCount = 0;
static volatile uint8_t eapNrRbtHead = 0;

static const char *eapNrArmReasonName(uint8_t r) {
  switch (r) {
    case EAP_NR_ARM_BOOT: return "boot";
    case EAP_NR_ARM_WAKE: return "wake";
    case EAP_NR_ARM_REARM: return "rearm";
    case EAP_NR_ARM_STOCK_GAP: return "stock-gap";
    case EAP_NR_ARM_TOGGLE: return "toggle";
    default: return "none";
  }
}

static const char *eapNrEndReasonName(uint8_t r) {
  switch (r) {
    case EAP_NR_END_TIMEOUT: return "timeout";
    case EAP_NR_END_FRAMES: return "frames";
    case EAP_NR_END_DISABLED: return "disabled";
    case EAP_NR_END_SLEEP: return "sleep";
    case EAP_NR_END_STOCK: return "stock-talking";
    default: return "none";
  }
}

static void eapNrRecordRbt(uint32_t now) {
  EapNrRbtEvent &e = eapNrRbt[eapNrRbtHead];
  e.atMs = now;
  e.silenceMs = eapNrStockMs ? (uint32_t)(now - eapNrStockMs) : 0u;
  e.burst = eapNrBurst;
  e.replayOk = eapNrReplayOk;
  e.lastReplayAgeMs = eapNrLastReplayMs ? (uint32_t)(now - eapNrLastReplayMs) : 0u;
  e.windowOpen = eapNrWindowOpen;
  bootRecorderRbt(e.silenceMs);
  eapNrRbtHead = (uint8_t)((eapNrRbtHead + 1u) % FEIFAN_EAP_NR_RBT_CAP);
  if (eapNrRbtCount < FEIFAN_EAP_NR_RBT_CAP) eapNrRbtCount++;
}

static void eapNrOpenWindow(uint32_t now, uint8_t why, bool freeRearm) {
  const uint32_t start = now ? now : 1u;
  eapNrWindowOpen = true;
  eapNrWindowStartMs = start;
  eapNrArmedMs = start;
  eapNrBurst = 0;
  eapNrArmReason = why;
  eapNrEndReason = EAP_NR_END_NONE;
  if (!freeRearm && eapNrRearms < 0xFFu) eapNrRearms++;
  eapNrLastRearmMs = start;
  bootRecorderWindow(true, why);
  if (!eapNrCycleStartMs) eapNrCycleStartMs = start;
  P4CAN_SERIAL_PRINTF("[EAP-NR] window open reason=%s free=%d rearms=%u len=%u valid=%d\n",
                      eapNrArmReasonName(why), freeRearm ? 1 : 0,
                      (unsigned)eapNrRearms, (unsigned)eapNrFrameLen,
                      eapNrFrameValid ? 1 : 0);
}

static void eapNrCloseWindow(uint32_t now, uint8_t why) {
  if (!eapNrWindowOpen) return;
  eapNrCycleMs += (uint32_t)(now - eapNrWindowStartMs);
  eapNrWindowOpen = false;
  eapNrEndReason = why;
  bootRecorderWindow(false, why);
  P4CAN_SERIAL_PRINTF("[EAP-NR] window close reason=%s burst=%u ok=%lu fail=%lu busy=%lu\n",
                      eapNrEndReasonName(why), (unsigned)eapNrBurst,
                      (unsigned long)eapNrReplayOk, (unsigned long)eapNrReplayFail,
                      (unsigned long)eapNrReplayBusy);
}

// nr5：允许再补一次的条件 —— 距我们上一次补发已经隔了很久。
// 紧跟着我们自己的注入发生的车机重启，多半就是注入引起的，再补只会再来一次；
// 隔了很久才发生的重启更可能是车机自己的事，那一次补发是合理的。
static bool eapNrLateRearmOk(uint32_t now) {
  if (eapNrLateRearms >= FEIFAN_EAP_NR_MAX_LATE_REARMS) return false;
  if (!eapNrLastReplayMs) return false;   // 本轮没补发过，谈不上「隔了很久」
  if ((uint32_t)(now - eapNrLastReplayMs) < FEIFAN_EAP_NR_LATE_REARM_GAP_MS) return false;
  return true;
}

static bool eapNrCanRearm(uint32_t now) {
  if (eapNrRearms >= FEIFAN_EAP_NR_MAX_REARMS) return false;
  if (eapNrLastRearmMs && (uint32_t)(now - eapNrLastRearmMs) < FEIFAN_EAP_NR_REARM_MIN_GAP_MS) return false;
  if (eapNrCycleStartMs && (uint32_t)(now - eapNrCycleStartMs) > FEIFAN_EAP_NR_CYCLE_MAX_MS) return false;
  return true;
}

// ── NVS ───────────────────────────────────────────────────────
static void feifanEapNrLoad() {
  Preferences p;
  if (!p.begin(FEIFAN_EAP_NR_NS, true)) return;
  eapNrEnabled = p.getBool(FEIFAN_EAP_NR_KEY_ON, true);
  const String hex = p.getString(FEIFAN_EAP_NR_KEY_HEX, "");
  const uint8_t len = p.getUChar(FEIFAN_EAP_NR_KEY_LEN, 0);
  p.end();

  auto nib = [](char c) -> int8_t {
    if (c >= '0' && c <= '9') return (int8_t)(c - '0');
    if (c >= 'a' && c <= 'f') return (int8_t)(c - 'a' + 10);
    if (c >= 'A' && c <= 'F') return (int8_t)(c - 'A' + 10);
    return -1;
  };

  if (len >= 1 && len <= 8 && hex.length() == (size_t)len * 2u) {
    bool ok = true;
    for (uint8_t i = 0; i < len; i++) {
      const int8_t a = nib(hex[i * 2]), b = nib(hex[i * 2 + 1]);
      if (a < 0 || b < 0) { ok = false; break; }
      eapNrFrame[i] = (uint8_t)((a << 4) | b);
    }
    if (ok) {
      for (uint8_t i = len; i < 8; i++) eapNrFrame[i] = 0;
      eapNrFrameLen = len;
      eapNrFrameValid = true;
      eapNrPersisted = true;      // 已从 NVS 读回，本轮不必再写同一条
      eapNrPersistedLen = len;
    }
    return;
  }

  if (hex.length() == 16) {
    // 旧版缓存：长度写死 8。Model 3/Y 的 0x331 实际是 6 字节，用它补发就是
    // 往总线上丢畸形帧（别的分支因此把同类实现撤下）。长度未知 → 本轮不用，
    // 等车端第一帧 0x331 到达后按真实长度重建并落盘，自愈一次。
    eapNrCacheLegacy = true;
    eapNrFrameValid = false;
    P4CAN_SERIAL_PRINTLN("[EAP-NR] legacy 8-byte cache ignored (unknown DLC) — waiting for first stock 0x331");
  }
}

// 每个上电周期最多写一次：0x331 的计数器每帧都变，逐帧落盘会把 flash 写废。
// 长度变了（旧版缓存 → 真实 DLC）必须重写，所以这里比的是长度而不只是「写过没」。
static void feifanEapNrPersistFrame() {
  if (!eapNrFrameValid || eapNrFrameLen == 0) return;
  if (eapNrPersisted && eapNrPersistedLen == eapNrFrameLen) return;
  char hex[17] = {};
  for (uint8_t i = 0; i < eapNrFrameLen && i < 8; i++)
    snprintf(hex + i * 2, 3, "%02X", eapNrFrame[i]);
  Preferences p;
  if (!p.begin(FEIFAN_EAP_NR_NS, false)) return;
  const size_t n = p.putString(FEIFAN_EAP_NR_KEY_HEX, hex);
  if (n > 0) {
    p.putUChar(FEIFAN_EAP_NR_KEY_LEN, eapNrFrameLen);
    eapNrPersisted = true;
    eapNrPersistedLen = eapNrFrameLen;
  }
  p.end();
}

// ── 开关写入：落 NVS，重启后仍然是用户选的状态 ────────────────
// 这是「更多功能」里唯一一个跨上电保持的项 —— 它的全部意义就是
// 「以后每轮上电都不用人再点一次」，所以必须持久化。
static bool feifanEapNrSet(bool on, const char *&note) {
  note = "applied";
  Preferences p;
  if (!p.begin(FEIFAN_EAP_NR_NS, false)) {
    note = "nvs-open-failed";
    return false;
  }
  const size_t n = p.putBool(FEIFAN_EAP_NR_KEY_ON, on);
  p.end();
  if (n == 0) {
    note = "nvs-write-failed";
    return false;
  }
  eapNrEnabled = on;
  if (on) {
    // 打开时重新开窗：用户在车上刚点开，应该立刻开始补发，而不是等下一轮上电。
    // 若本轮已经观察过 0x331（缓存里有 RAM 副本），顺手补一次 NVS，下次上电即可用。
    if (eapNrFrameValid) feifanEapNrPersistFrame();
    eapNrWindowOpen = false;
    eapNrBootArmed = false;
    eapNrWasAsleep = false;
    eapNrStockHold = false;
    eapNrStockMs = 0;
    eapNrFreeRearmPending = false;
    eapNrArmedMs = 0;
    eapNrBurst = 0;
    eapNrArmReason = EAP_NR_ARM_TOGGLE;
  } else {
    eapNrCloseWindow((uint32_t)millis(), EAP_NR_END_DISABLED);
  }
  return true;
}

// ── 车端 0x331 观察：记录「车确实在自己发」，并缓存补丁后的载荷 ──
// 由 can_runtime.h 的 CAN B 分发表调用（紧跟在 doInjectTlsscRestore 之后）。
// 注意：开关关着也要缓存（只写 RAM）。否则用户第一次打开时会因为「还没有
// 缓存帧」而白等一轮上电；关着时缓存不发任何帧，没有副作用。
static void feifanEapNrObserve331(const twai_message_t &f) {
  if (f.extd || f.rtr || f.data_length_code < 1) return;
  const uint32_t now = (uint32_t)millis();
  // 车端真帧在「中断 >= 6 s」后重新出现 = 车机重启过 / 整车重新上电：
  // 这是必须重新铺帧的时刻，由 tick() 免费续窗（不占重开预算）。
  if (eapNrStockMs && (uint32_t)(now - eapNrStockMs) >= FEIFAN_EAP_NR_STOCK_GAP_MS)
    eapNrFreeRearmPending = true;
  eapNrStockRx++;
  eapNrStockMs = now ? now : 1u;
  // 记下车自己那条 0x331 的 byte0：0x1B 说明车本来就没被封禁，补帧无意义。
  bootRecorderStock331(f.data[0]);
  // nr8：不再因为车端说过话就永久放弃补发（见 tick 里的说明）。
  // 只缓存我们真正要用的形状：byte0 高 2 位保留、低 6 位强制 SELF_DRIVING。
  uint8_t patched[8] = {};
  const uint8_t n = f.data_length_code > 8 ? 8 : f.data_length_code;
  for (uint8_t i = 0; i < n; i++) patched[i] = f.data[i];
  patched[0] = (uint8_t)((patched[0] & 0xC0U) | 0x1BU);
  bool changed = (eapNrFrameLen != n) || !eapNrFrameValid;
  for (uint8_t i = 0; i < n && !changed; i++)
    if (eapNrFrame[i] != patched[i]) changed = true;
  if (changed) {
    for (uint8_t i = 0; i < n; i++) eapNrFrame[i] = patched[i];
    for (uint8_t i = n; i < 8; i++) eapNrFrame[i] = 0;   // 清掉旧长度留下的尾巴
    eapNrFrameLen = n;
    eapNrFrameValid = true;
    eapNrCacheLegacy = false;
    // 只有开关打开时才落 NVS：没用这个功能的车不该为它写 flash。
    if (eapNrEnabled) feifanEapNrPersistFrame();
  }
}

// 发一帧缓存的 0x331。返回 true 表示这一帧真的排进了发送队列。
static bool eapNrTransmitOne(bool blind) {
  if (!eapNrFrameValid || eapNrFrameLen == 0) return false;
  twai_message_t out = {};
  out.identifier = 0x331;
  out.extd = 0;
  out.rtr = 0;
  out.data_length_code = eapNrFrameLen;   // 真实 DLC，不是写死的 8
  for (uint8_t i = 0; i < eapNrFrameLen && i < 8; i++) out.data[i] = eapNrFrame[i];

  const uint32_t epoch = canTxEpochSnapshot();
  // 总线静默期走抢发通道。常规通道要求「至少一路总线上有新 RX」，而抢跑时
  // barrier 必然是空的，于是每一帧都被判成 gate-closed —— 实测 tick 补发
  // 53 帧全部失败、burst 白白增长，就是这么来的。抢发通道只校验管理员挂起、
  // 互斥锁和 twaiReady，正是为「还没有任何 RX」这一刻设计的。
  // 非静默期：只要求 CAN B（VH 位）新鲜，并且最多等 5 ms 拿 TX 屏障。
  //  · 原来用 CAN_TX_FRESH_BOTH → 要求三路总线都新鲜。车刚醒时另外两路还睡着，
  //    每一帧都被判 gate-closed，改过的 0x331 根本没上总线，车机于是锁存原厂
  //    那帧「封禁」→ 重启。上游用的就是 CAN_TX_FRESH_VH：这一帧走 CAN B，
  //    绝不能因为等 CAN A 醒而挡掉唤醒窗口。
  //  · 等 5 ms 拿屏障 = 排到灯光/领航前面（它们都是 0 ms 抢锁，抢不到就跳过）。
  const esp_err_t err = blind ? canTxTwaiTransmitBootPrime(&out)
                              : canTxTwaiTransmitPriority(&out, epoch, CAN_TX_FRESH_VH,
                                                         pdMS_TO_TICKS(5));
  eapNrLastErr = (int16_t)err;
  if (err == ESP_ERR_TIMEOUT) {
    // TX 屏障锁被别的注入短暂占用（爆闪/AP/维护等），本周期让位。
    // 这不是「帧发不出去」：不推进节流时间戳、不计入 burst，下一个
    // 周期自然重试。旧版把它当失败上报，页面上就出现「失败 1」。
    eapNrReplayBusy++;
    return false;
  }
  const uint32_t now = (uint32_t)millis();
  eapNrLastReplayMs = now ? now : 1u;
  if (eapNrBurst < 0xFFFFu) eapNrBurst++;
  if (err == ESP_OK) eapNrReplayOk++;
  else eapNrReplayFail++;
  bootRecorderReplay(err == ESP_OK);
  return true;
}

// 上电抢发：setup() 里 CAN 任务起来之后、Wi-Fi/BLE/Web 启动之前调用。
// 目的只有一个 —— 抢在车机锁存配置之前把首帧铺到总线上。
static bool eapNrTransmitOneBootPrime() {
  if (!eapNrFrameValid || eapNrFrameLen == 0) return false;
  twai_message_t out = {};
  out.identifier = 0x331;
  out.extd = 0;
  out.rtr = 0;
  out.data_length_code = eapNrFrameLen;
  for (uint8_t i = 0; i < eapNrFrameLen && i < 8; i++) out.data[i] = eapNrFrame[i];
  const esp_err_t err = canTxTwaiTransmitBootPrime(&out);
  eapNrLastErr = (int16_t)err;
  if (err == ESP_ERR_TIMEOUT) { eapNrReplayBusy++; return false; }
  const uint32_t now = (uint32_t)millis();
  eapNrLastReplayMs = now ? now : 1u;
  if (eapNrBurst < 0xFFFFu) eapNrBurst++;
  if (err == ESP_OK) eapNrReplayOk++;
  else eapNrReplayFail++;
  bootRecorderReplay(err == ESP_OK);
  return true;
}

static void feifanEapNrBootPrime() {
  if (!eapNrEnabled) return;
  if (!bannedCar || !tlsscRestoreEnabled) return;
  // nr5：本唤醒周期车端已经自己发过 0x331（车机已起来）就不再抢发，
  // 否则等于往运行中的车机里塞一条会触发重启的配置。
  if (eapNrStockSeenCycle) return;
  if (!activeCanBIsChassis() || !twaiReady) return;
  if (canTxAdministrativeHold || canUsbPassive()) return;
  if (!eapNrFrameValid || eapNrFrameLen == 0) return;

  // 不再等总线活：抢跑的意义就是趁总线还静默时先把帧铺上去。等 80 ms 只会
  // 每次都扑空（本板 58 ms 就绪、车机 2~3 s 才发报文），开机日志里那两条
  // "boot prime skipped" 就是这么做出来的。这里只发 3 帧，TEC 增量约 24，
  // 离 BUS-OFF（255）很远；后续持续抢跑由 tick 的 TEC 闸门控制节奏。
  const uint32_t t0 = (uint32_t)millis();

  const uint32_t now = (uint32_t)millis();
  if (!eapNrWindowOpen) eapNrOpenWindow(now, EAP_NR_ARM_BOOT, true);
  eapNrBootArmed = true;
  for (uint8_t i = 0; i < FEIFAN_EAP_NR_BOOT_PRIME_FRAMES; i++) {
    if (!eapNrTransmitOneBootPrime()) break;
    delay(FEIFAN_EAP_NR_BOOT_PRIME_GAP_MS);
  }
  P4CAN_SERIAL_PRINTF("[EAP-NR] boot prime done at %lu ms burst=%u len=%u\n",
                      (unsigned long)(millis() - t0), (unsigned)eapNrBurst,
                      (unsigned)eapNrFrameLen);
}

// ── 周期性补发：由 CAN B 任务的 service 段调用 ─────────────────
// 抢跑闸门：TEC 接近 BUS-OFF 时停止发送，等总线活过来再继续。
static bool eapNrTxBudgetOk() {
  if (p4CanBusB() >= P4_CAN_COUNT || !p4CanHandles[p4CanBusB()]) return false;
  twai_status_info_t st = {};
  if (twai_get_status_info_v2(p4CanHandles[p4CanBusB()], &st) != ESP_OK) return false;
  return st.tx_error_counter < FEIFAN_EAP_NR_TEC_LIMIT;
}

static void feifanEapNrTick() {
  const uint32_t now = (uint32_t)millis();
  // 冷启动重初始化 / 「无帧 → 被动等待唤醒」会把 CAN 任务整个停掉再重起。
  // 那段时间本函数不会被调用，总线静默因此看不到；用 tick 间隔把它补上，
  // 否则车醒过来时不会重新开窗（这正是补发漏掉的那一类）。
  const bool tickGapLong = eapNrLastTickMs &&
                           (uint32_t)(now - eapNrLastTickMs) >= FEIFAN_EAP_NR_SLEEP_RESET_MS;
  eapNrLastTickMs = now ? now : 1u;

  // 总线活性：canRxTotal() 变了就算有报文。用总计数而不是某一条 ID，
  // 这样 CAN B 上任何一个节点说话都算「总线活着」。
  const uint32_t rx = canRxTotal();
  if (rx != eapNrLastRxTotal) {
    eapNrLastRxTotal = rx;
    eapNrLastRxChangeMs = now ? now : 1u;
  }
  const bool busAlive = eapNrLastRxChangeMs &&
                        (uint32_t)(now - eapNrLastRxChangeMs) < FEIFAN_EAP_NR_BUS_ALIVE_MS;
  const bool busAsleep = eapNrLastRxChangeMs &&
                         (uint32_t)(now - eapNrLastRxChangeMs) >= FEIFAN_EAP_NR_SLEEP_RESET_MS;

  // 睡着（总线静默 >=60 s）或本任务被停过很久：关窗 + 复位本轮预算，并标记
  // 「下次总线活起来时重新开窗」。绝不向休眠总线补发。放在闸门之前，这样即使
  // 此刻 twaiReady 还没恢复，预算也已经复位，不会把睡醒当成同一轮。
  if (busAsleep || tickGapLong) {
    if (eapNrWindowOpen) eapNrCloseWindow(now, EAP_NR_END_SLEEP);
    eapNrRearms = 0;
    eapNrCycleStartMs = 0;
    eapNrCycleMs = 0;
    eapNrStockHold = false;
    eapNrFreeRearmPending = false;
    eapNrStockSeenCycle = false;   // nr5：整车睡着 → 下一轮唤醒重新允许补发
    eapNrLateRearms = 0;
    eapNrWasAsleep = true;
    return;
  }

  if (!eapNrEnabled || !bannedCar || !tlsscRestoreEnabled) {
    if (eapNrWindowOpen) eapNrCloseWindow(now, EAP_NR_END_DISABLED);
    return;
  }
  if (!activeCanBIsChassis() || !twaiReady) return;
  if (canTxAdministrativeHold || canUsbPassive()) return;

  // 让位条件：车在发 0x331 **而且** 我们上一次改写确实发出去了。
  // 只看到车发帧就停手是错的 —— 那时我们的改写帧可能被 TX 屏障挡掉，
  // 总线上只剩原厂那帧「封禁」，车机就会锁存封禁并重启。
  const bool stockSeen = eapNrStockMs &&
                         (uint32_t)(now - eapNrStockMs) < FEIFAN_EAP_NR_STOCK_GAP_MS;
  const bool echoOk = tlsscRestoreEchoOk;
  const bool stockTalking = stockSeen && echoOk;
  if (stockTalking) {
    // nr6：车端已经在自己发 0x331 —— 车机起来了。这里**不能停手**。
    // 实车开机记录（设备 NVS 里的时间线）：本板 CAN 64 ms 就绪，67 ms 就把
    // 补丁帧发出去了，可那时总线还静（第一帧别的报文 180 ms 才到），帧等于
    // 丢在空总线上；车自己的 0x331 到 413 ms 才出现，车机正是在这前后读 DAS
    // 配置。nr5 恰恰在这里关窗 —— 等于把补丁帧掐在车机开口的那一刻，
    // 车机随后读到的只剩原厂那帧「封禁」配置，于是锁存、重启。
    // 现在窗口开着就一直补发：无论车机什么时候读，读到的都是改过的。
    // 代价：车机在运行中看到配置变化有可能触发它重启。为避免「重启→重开
    // 窗口→再重启」的循环，检测到车机重启（0x331 静默）就**关窗**，而不是
    // 重开窗口；本唤醒周期也只开一次窗口。
    // 让位即可：总线上已经是 stock + patched 成对出现，不用再补。
    // 窗口留着不关 —— 万一改写被挡（echoOk 变 false），下面的条件一变，
    // 补发立刻接管。上游能用的版本就是这个逻辑。
    if (!eapNrStockHold) eapNrStockHold = true;
    eapNrStockYield++;
    eapNrFreeRearmPending = false;
    // nr8：这里原来置 eapNrStockSeenCycle，配合下面的开窗门禁等于「本轮
    // 永久放弃补发」。车辆一直醒着时它只在整车静默 60 s 后才会被清掉，
    // 所以车机中途重启一次之后就再没有任何补发兜底。现在只让位，不放弃。
    return;
  }
  if (eapNrStockHold && !stockSeen) {
    // 0x331 静默 >= 6 s：判定车机重启过 → 记一条事件。
    // nr8（最小修复）：这里原来直接**关窗**。关窗之后本轮再也不会补发，
    // 而车机重启后要重新读一次 DAS 配置 —— 它读到的又是原厂那帧「封禁」，
    // 于是再重启一次。这就是「休眠唤醒后重启两次」的直接来源。
    // 现在只让位、不关窗：窗口还在 60 s 内就让补发自动恢复（此时
    // stockSeen 已为 false，上面的让位块不再拦截）；窗口已经到期的，
    // 仍按 nr7 的规则等下一次车辆唤醒，不主动重开（避免 nr3/nr4 那种
    // 「重开一次换一次重启」）。
    eapNrStockHold = false;
    eapNrRecordRbt(now);
  }

  if (!eapNrWindowOpen) {
    // nr8：去掉了「本列车端说过话就永不再补发」这道门。
    // 上电后的**第一个**窗口不等总线活。抢跑的全部意义就是在车机锁存 DAS
    // 配置之前把帧铺上总线，而那一刻总线通常还是静的 —— 本板上电 58 ms 就绪，
    // 车机要 2~3 s 才开始发报文。nr5 当初把 busAlive 前置放在这里，等于把
    // 唯一抢得到的那次机会挡掉了：开机日志里两次 "boot prime skipped" 之后
    // 就再也没有窗口，车机只能自己去锁存「封禁」状态。
    // 向静默总线发帧的风险由 eapNrTxBudgetOk() 的 TEC 闸门兜住。
    if (!eapNrBootArmed) {
      eapNrBootArmed = true;
      eapNrOpenWindow(now, EAP_NR_ARM_BOOT, true);
    } else if (!busAlive) {
      return;   // 之后的重开窗口仍要求总线活着：不向死总线无限泵
    } else if (eapNrWasAsleep) {
      eapNrWasAsleep = false;
      eapNrOpenWindow(now, EAP_NR_ARM_WAKE, true);
    } else {
      return;
    }
  }

  const uint32_t elapsed = (uint32_t)(now - eapNrWindowStartMs);
  if (elapsed > FEIFAN_EAP_NR_WINDOW_MS) { eapNrCloseWindow(now, EAP_NR_END_TIMEOUT); return; }
  if (eapNrCycleStartMs && (uint32_t)(now - eapNrCycleStartMs) > FEIFAN_EAP_NR_CYCLE_MAX_MS) {
    eapNrCloseWindow(now, EAP_NR_END_TIMEOUT);
    return;
  }
  if (eapNrBurst >= FEIFAN_EAP_NR_MAX_FRAMES) { eapNrCloseWindow(now, EAP_NR_END_FRAMES); return; }
  if (!eapNrFrameValid || eapNrFrameLen == 0) { eapNrReplaySkip++; return; }

  // 总线静默时降速抢跑（2 Hz）：既能把帧尽早铺上总线，又把 TEC 上涨速度
  // 控制在安全范围；一旦车机出现，busAlive 变真，立刻回到正常的 20/10 Hz。
  const uint32_t period = !busAlive ? FEIFAN_EAP_NR_BLIND_PERIOD_MS
                       : (elapsed < FEIFAN_EAP_NR_FAST_MS ? FEIFAN_EAP_NR_FAST_PERIOD_MS
                                                          : FEIFAN_EAP_NR_PERIOD_MS);
  if (eapNrLastAttemptMs && (uint32_t)(now - eapNrLastAttemptMs) < period) return;
  eapNrLastAttemptMs = now ? now : 1u;

  if (!eapNrTxBudgetOk()) { eapNrReplaySkip++; return; }   // TEC 接近上限：让位

  eapNrTransmitOne(!busAlive);
}

static String feifanEapNrConfigJson() {
  const uint32_t now = (uint32_t)millis();
  String j = "{";
  j += "\"enabled\":"; j += eapNrEnabled ? "true" : "false";
  j += ",\"prereq\":";  // 页面据此提示「还要开哪两个开关」
  j += (bannedCar && tlsscRestoreEnabled) ? "true" : "false";
  j += ",\"banned\":"; j += bannedCar ? "true" : "false";
  j += ",\"restore\":"; j += tlsscRestoreEnabled ? "true" : "false";
  j += ",\"cacheValid\":"; j += eapNrFrameValid ? "true" : "false";
  j += ",\"cacheLen\":"; j += String((unsigned)eapNrFrameLen);
  j += ",\"cacheLegacy\":"; j += eapNrCacheLegacy ? "true" : "false";
  j += ",\"cacheHex\":\"";
  if (eapNrFrameValid) {
    for (uint8_t i = 0; i < eapNrFrameLen; i++) {
      char b[3];
      snprintf(b, sizeof(b), "%02X", eapNrFrame[i]);
      j += b;
    }
  }
  j += "\",\"stockRx\":"; j += String((unsigned long)eapNrStockRx);
  j += ",\"stockMs\":"; j += String((unsigned long)eapNrStockMs);
  j += ",\"replayOk\":"; j += String((unsigned long)eapNrReplayOk);
  j += ",\"replayFail\":"; j += String((unsigned long)eapNrReplayFail);
  j += ",\"replayBusy\":"; j += String((unsigned long)eapNrReplayBusy);
  j += ",\"replaySkip\":"; j += String((unsigned long)eapNrReplaySkip);
  j += ",\"burst\":"; j += String((unsigned)eapNrBurst);
  j += ",\"lastMs\":"; j += String((unsigned long)eapNrLastReplayMs);
  j += ",\"lastErr\":"; j += String((int)eapNrLastErr);
  j += ",\"lastErrName\":\"";
  // 0x107 = ESP_ERR_TIMEOUT（锁忙，已单列 busy）；0x103 = INVALID_STATE；
  // 0x10B = ESP_FAIL。页面直接显示名字，不再只给一个截断的数字。
  switch ((uint16_t)eapNrLastErr) {
    case 0: j += "OK"; break;
    case 0x107: j += "TX-busy"; break;
    case 0x103: j += "gate-closed"; break;
    case 0x10B: j += "send-failed"; break;
    default: j += "other"; break;
  }
  j += "\",\"epoch\":\""; j += canTxEpochSnapshot() ? "live" : "boot";
  // ── nr3 诊断 ──────────────────────────────────────────────
  j += "\",\"windowOpen\":"; j += eapNrWindowOpen ? "true" : "false";
  j += ",\"windowMs\":"; j += String((unsigned long)(eapNrWindowOpen
        ? (uint32_t)(now - eapNrWindowStartMs) : 0u));
  j += ",\"windowMaxMs\":"; j += String((unsigned long)FEIFAN_EAP_NR_WINDOW_MS);
  j += ",\"rearms\":"; j += String((unsigned)eapNrRearms);
  j += ",\"maxRearms\":"; j += String((unsigned)FEIFAN_EAP_NR_MAX_REARMS);
  j += ",\"cycleMs\":"; j += String((unsigned long)eapNrCycleMs);
  // nr8：stockSeen 现在恒为 false（不再有「永久放弃」这个状态），改成上报
  // 真实状态：当前是否正在为车端的 0x331 让位。
  j += ",\"stockSeen\":"; j += eapNrStockHold ? "true" : "false";
  j += ",\"canRearm\":"; j += eapNrCanRearm(now) ? "true" : "false";
  j += ",\"stockHold\":"; j += eapNrStockHold ? "true" : "false";
  j += ",\"stockYield\":"; j += String((unsigned long)eapNrStockYield);
  j += ",\"armReason\":\""; j += eapNrArmReasonName(eapNrArmReason); j += "\"";
  j += ",\"endReason\":\""; j += eapNrEndReasonName(eapNrEndReason); j += "\"";
  j += ",\"busAlive\":"; j += (eapNrLastRxChangeMs &&
        (uint32_t)(now - eapNrLastRxChangeMs) < FEIFAN_EAP_NR_BUS_ALIVE_MS) ? "true" : "false";
  j += ",\"events\":[";
  for (uint8_t i = 0; i < eapNrRbtCount; i++) {
    // 新的在前
    const uint8_t idx = (uint8_t)((eapNrRbtHead + FEIFAN_EAP_NR_RBT_CAP - 1u - i) % FEIFAN_EAP_NR_RBT_CAP);
    const EapNrRbtEvent &e = eapNrRbt[idx];
    if (i) j += ',';
    j += "{\"at\":"; j += String((unsigned long)e.atMs);
    j += ",\"silence\":"; j += String((unsigned long)e.silenceMs);
    j += ",\"burst\":"; j += String((unsigned)e.burst);
    j += ",\"ok\":"; j += String((unsigned long)e.replayOk);
    j += ",\"lastAge\":"; j += String((unsigned long)e.lastReplayAgeMs);
    j += ",\"open\":"; j += e.windowOpen ? "true" : "false";
    j += "}";
  }
  j += "]}";
  return j;
}
