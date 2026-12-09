#pragma once

// Protocol v2: physical bus numbers 1=BODY, 2=CHASSIS, 3=PARTY.
static size_t canUsbFormatControllers(char *line, size_t capacity, uint32_t session) {
  return (size_t)snprintf(line, capacity,
      "@CTRL,%lu,%lu,1,%lu,%lu,2,%lu,%lu,3,%lu,%lu\n",
      (unsigned long)session, (unsigned long)canUsbControllerEpoch,
      (unsigned long)p4CanMissed[0], (unsigned long)p4CanOverrun[0],
      (unsigned long)p4CanMissed[1], (unsigned long)p4CanOverrun[1],
      (unsigned long)p4CanMissed[2], (unsigned long)p4CanOverrun[2]);
}

  // 判断一行是不是控制台命令：已知前缀之一，且整行是 ASCII 可见字符。
  static bool consoleLooksLikeCommand(const char *line) {
    static const char *const prefixes[] = {
      "LOGGER ", "DUMP ", "STATUS", "PROFILE ", "HELP",
    };
    if (!line || !line[0]) return false;
    for (size_t i = 0; i < sizeof(line); i++) {
      const char c = line[i];
      if (c == '\0') break;
      if ((unsigned char)c < 0x20 || (unsigned char)c > 0x7E) return false;
    }
    for (size_t i = 0; i < sizeof(prefixes) / sizeof(prefixes[0]); i++) {
      const size_t n = strlen(prefixes[i]);
      if (strncmp(line, prefixes[i], n) == 0) return true;
    }
    return false;
  }

// 大块内容分片写：一次 printf %s 几 KB 会把 usbCAN 任务的栈撑爆
// （v3.41.6 实测：DUMP BOOTREC 直接把板子打到 PANIC 重启）。
static void canUsbPrintChunked(const char *prefix, const String &body) {
  Serial.print(prefix);
  const size_t chunk = 192;
  for (size_t off = 0; off < body.length(); off += chunk) {
    const size_t n = (body.length() - off) < chunk ? (body.length() - off) : chunk;
    Serial.write((const uint8_t *)body.c_str() + off, n);
    delay(2);   // 让 UART 发送缓冲喘口气
  }
}

static void canUsbPrintChunked(const char *text) {
  Serial.print(text);
}

static void canUsbTask(void *) {
  char command[64] = {}, line[400] = {}, initialControllers[160] = {};
  size_t commandLength = 0, length = 0, offset = 0;
  bool commandOverflow = false, stopping = false;
  uint64_t emitted = 0;
  uint32_t lastStatus = 0;
  uint8_t burst = 0;
  bool wasConnected = false, controllersDue = false, reportDue = false;
  // This task is the sole protocol writer; diagnostics builds must not mix it.
  for (;;) {
    if (!Serial) {
      // The hardware mode is deliberately retained on unplug, including PASSIVE.
      portENTER_CRITICAL(&canUsbMux);
      canUsbQueue.active = false;
      canUsbQueue.count = 0;
      __atomic_store_n(&canUsbCapturing, false, __ATOMIC_RELEASE);
      portEXIT_CRITICAL(&canUsbMux);
      length = offset = commandLength = 0;
      commandOverflow = stopping = controllersDue = reportDue = false;
      if (wasConnected) Serial.flush(); // HW CDC discards TX buffering when disconnected
      wasConnected = false;
      vTaskDelay(pdMS_TO_TICKS(10));
      continue;
    }
    if (!wasConnected) {
      wasConnected = true;
      length = (size_t)snprintf(line, sizeof(line), "\n@HELLO,2,%s\n", FW_VERSION);
    }
  // Send a complete line before accepting commands or selecting the next line.
    if (length) {
      const int space = Serial.availableForWrite();
      if (space > 0) {
        size_t chunk = length - offset;
        if (chunk > (size_t)space) chunk = (size_t)space;
        offset += Serial.write((const uint8_t *)line + offset, chunk);
        if (offset == length) { length = offset = 0; }
      }
      if (length || ++burst >= 32) {
        burst = 0;
        vTaskDelay(pdMS_TO_TICKS(1));
      }
      continue;
    }
    size_t budget = 64;
    while (budget-- && Serial.available()) {
      const char c = (char)Serial.read();
      if (c == '\r') continue;
      if (c != '\n') {
        if (commandLength + 1 < sizeof(command)) command[commandLength++] = c;
        else commandOverflow = true;
        continue;
      }
      command[commandLength] = 0;
      if (commandOverflow) {
        length = (size_t)snprintf(line, sizeof(line), "@ERROR,command_too_long\n");
      } else if (strcmp(command, "LOGGER HELLO") == 0) {
        length = (size_t)snprintf(line, sizeof(line), "@HELLO,2,%s\n", FW_VERSION);
      } else if (strcmp(command, "LOGGER START PASSIVE") == 0 ||
                 strcmp(command, "LOGGER START ACTIVE") == 0) {
        bool active; size_t pending;
        portENTER_CRITICAL(&canUsbMux);
        active = canUsbQueue.active; pending = canUsbQueue.count;
        portEXIT_CRITICAL(&canUsbMux);
        if (active || pending || stopping) {
          length = (size_t)snprintf(line, sizeof(line), "@ERROR,session_busy\n");
        } else {
          const bool passive = strcmp(command, "LOGGER START PASSIVE") == 0;
          if (!canUsbRequestMode(passive)) {
            length = (size_t)snprintf(line, sizeof(line), "@ERROR,mode_transition_failed\n");
          } else {
            // Baseline precedes capture admission, so early controller loss is
            // not hidden in a snapshot taken after frames have already queued.
            uint32_t nextSession = canUsbQueue.session + 1U;
            if (!nextSession) ++nextSession;
            canUsbFormatControllers(initialControllers, sizeof(initialControllers), nextSession);
            portENTER_CRITICAL(&canUsbMux);
            canUsbQueue.start(); emitted = 0;
            __atomic_store_n(&canUsbCapturing, true, __ATOMIC_RELEASE);
            const uint32_t session = canUsbQueue.session;
            portEXIT_CRITICAL(&canUsbMux);
            length = (size_t)snprintf(line, sizeof(line), "@START,%lu,%s\n",
                (unsigned long)session, passive ? "PASSIVE" : "ACTIVE");
            lastStatus = (uint32_t)millis();
            controllersDue = true;
          }
        }
      } else if (strcmp(command, "LOGGER STOP") == 0) {
        portENTER_CRITICAL(&canUsbMux);
        canUsbQueue.active = false;
        __atomic_store_n(&canUsbCapturing, false, __ATOMIC_RELEASE);
        portEXIT_CRITICAL(&canUsbMux);
        stopping = true;
      } else if (strcmp(command, "LOGGER STATUS") == 0) {
        lastStatus = (uint32_t)millis() - 1000U;
      } else if (strcmp(command, "STATUS") == 0) {
        // Added for this unit. The dashboard is only reachable over the board's
        // own AP and this board's USB is a CH343 UART (no IP), so the serial
        // console is the only way to read the 0x331 chain from a laptop. The
        // stock protocol has no feature commands at all — every unknown line
        // just answered @ERROR,unknown_command.
        length = (size_t)snprintf(line, sizeof(line),
            "@STATUS,banned=%d,restore=%d,nr=%d,nrValid=%d,stock=%lu,stockAge=%lu,"
            "repOk=%lu,repFail=%lu,repBusy=%lu,repSkip=%lu,burst=%u,"
            "tx=%lu/%lu/%lu,rej=%lu/%lu/%lu,rx=%lu,up=%lu\n",
            bannedCar ? 1 : 0, tlsscRestoreEnabled ? 1 : 0, eapNrEnabled ? 1 : 0,
            eapNrFrameValid ? 1 : 0,
            (unsigned long)eapNrStockRx,
            (unsigned long)(eapNrStockMs ? (uint32_t)millis() - eapNrStockMs : 0u),
            (unsigned long)eapNrReplayOk, (unsigned long)eapNrReplayFail,
            (unsigned long)eapNrReplayBusy, (unsigned long)eapNrReplaySkip,
            (unsigned)eapNrBurst,
            (unsigned long)p4CanTxAccepted[0], (unsigned long)p4CanTxAccepted[1],
            (unsigned long)p4CanTxAccepted[2],
            (unsigned long)p4CanTxRejected[0], (unsigned long)p4CanTxRejected[1],
            (unsigned long)p4CanTxRejected[2],
            (unsigned long)canRxTotal(), (unsigned long)(millis() / 1000));
      } else if (strcmp(command, "FEAT BANNED ON") == 0 || strcmp(command, "FEAT BANNED OFF") == 0) {
        // Same sequence as POST /api/features/banned, minus the HTTP plumbing.
        const bool on = strcmp(command, "FEAT BANNED ON") == 0;
        if (on && !activeProfileBannedCarSupported()) {
          length = (size_t)snprintf(line, sizeof(line), "@ERR,banned-unsupported\n");
        } else {
          FeatureCfgSnapshot next = featureCfgRuntimeSnapshot();
          next.banned = on;
          if (!on) next.restore = false;
          setCanTxAdministrativeHold(true);
          const bool saved = featureCfgPersistCandidate(next);
          if (saved) featureCfgRuntimeRestore(next);
          setCanTxAdministrativeHold(false);
          length = (size_t)snprintf(line, sizeof(line), "@FEAT,banned=%d,saved=%d\n",
                                    on ? 1 : 0, saved ? 1 : 0);
        }
      } else if (strcmp(command, "FEAT RESTORE ON") == 0 || strcmp(command, "FEAT RESTORE OFF") == 0) {
        const bool on = strcmp(command, "FEAT RESTORE ON") == 0;
        if (on && (!activeProfileBannedCarSupported() || !bannedCar ||
                   !activeProfileTlsscRestoreSupported())) {
          length = (size_t)snprintf(line, sizeof(line), "@ERR,restore-not-allowed\n");
        } else {
          FeatureCfgSnapshot next = featureCfgRuntimeSnapshot();
          next.restore = on;
          if (!featureCfgPersistCandidate(next)) {
            length = (size_t)snprintf(line, sizeof(line), "@ERR,save-failed\n");
          } else {
            featureCfgRuntimeRestore(next);
            length = (size_t)snprintf(line, sizeof(line), "@FEAT,restore=%d,saved=1\n", on ? 1 : 0);
          }
        }
      } else if (strcmp(command, "FEAT NR ON") == 0 || strcmp(command, "FEAT NR OFF") == 0) {
        const char *note = "";
        const bool on = strcmp(command, "FEAT NR ON") == 0;
        const bool ok = feifanEapNrSet(on, note);
        length = (size_t)snprintf(line, sizeof(line), "@FEAT,nr=%d,ok=%d,note=%s\n",
                                  on ? 1 : 0, ok ? 1 : 0, note);
      } else if (strcmp(command, "DUMP HWINFO") == 0) {
        // 硬件与系统状态：和 GET /api/system/hwinfo 同一份数据，
        // 方便没有网口/没连 AP 时从串口核对（只读）。
        String j = systemHwInfoJson();
        canUsbPrintChunked("[DUMP] system/hwinfo ", j);
        canUsbPrintChunked("\n[DUMP] end\n");
        length = (size_t)snprintf(line, sizeof(line), "@DUMP,hwinfo=%u\n", (unsigned)j.length());      } else if (strcmp(command, "DUMP PROFILE") == 0) {
        // Print exactly what GET /api/profile/status sends, so the body can be
        // validated without a phone on the AP. The dashboard's boot() throws
        // when this will not parse or setupMode is not a boolean, and then
        // never starts polling.
        String j = vehicleProfileStatusJson();
        canUsbPrintChunked("[DUMP] profile/status ", j);
        canUsbPrintChunked("\n[DUMP] end\n");
        length = (size_t)snprintf(line, sizeof(line), "@DUMP,profile=%u\n",
                                  (unsigned)j.length());
      } else if (strcmp(command, "DUMP BOOTREC") == 0) {
        // 开机记录：本次上电的实时时间线 + 上一次落盘的摘要（断电也在）。
        // 车里没有手机连热点时，用这条命令就能把上车那几秒的时间线取走。
        String j = "{\"current\":";
        j += bootRecorderJson(BOOTREC_ID_CAP, BOOTREC_TIMELINE_CAP);
        j += ",\"last\":";
        j += bootRecorderLastJson();
        j += "}";
        // 大块内容必须分片写：一次 printf %s 几 KB 会把本任务的栈撑爆。
        canUsbPrintChunked("[DUMP] system/bootrecorder ", j);
        canUsbPrintChunked("\n[DUMP] end\n");
        length = (size_t)snprintf(line, sizeof(line), "@DUMP,bootrec=%u\n",
                                  (unsigned)j.length());
      } else if (strcmp(command, "DUMP BATT") == 0) {
        // 电池：只读，和 GET /api/battery/stats 同一份数据。
        String j = batteryStatsToJson();
        canUsbPrintChunked("[DUMP] battery/stats ", j);
        canUsbPrintChunked("\n[DUMP] end\n");
        length = (size_t)snprintf(line, sizeof(line), "@DUMP,batt=%u\n",
                                  (unsigned)j.length());
      } else if (strncmp(command, "PROFILE ", 8) == 0) {
        // Write the vehicle profile from the console. Needed because the
        // recovery path is: factory reset -> profile gone -> board sits in
        // profile setup mode, and the dashboard that would normally select it
        // is the thing that keeps dropping the AP. The profile is locked at
        // boot, so this reboots afterwards — same as the dashboard's select.
        //   PROFILE <id> [topology] [turn]
        //   id       1=Model Y L  2=Model Y Juniper  3=Model Y Legacy
        //            4=Model 3 Highland  5=Model 3 Legacy
        //   topology 1=TRIPLE_YL  2=TRIPLE_STANDARD  3=PARTY+CHASSIS (default: per profile)
        //   turn     0=unset  1=stalk  2=stalkless (default: per profile)
        unsigned id = 0, topo = 0, turn = 0;
        const int fields = sscanf(command + 8, "%u %u %u", &id, &topo, &turn);
        if (fields < 1 || !vehicleProfileValid((uint8_t)id)) {
          length = (size_t)snprintf(line, sizeof(line),
                                    "@ERR,profile-invalid id=%u\n", id);
        } else {
          const VehicleProfileSpec *spec = vehicleProfileSpec((uint8_t)id);
          if (fields < 2 || topo == 0) topo = (unsigned)spec->defaultTopology;
          if (fields < 3) turn = (unsigned)spec->defaultTurn;
          const bool saved = vehicleProfileSave((uint8_t)id, (uint8_t)topo, (uint8_t)turn);
          length = (size_t)snprintf(line, sizeof(line),
                                    "@PROFILE,id=%u,topo=%u,turn=%u,saved=%d\n",
                                    id, topo, turn, saved ? 1 : 0);
          if (saved) {
            Serial.printf("[PROFILE] saved id=%u topo=%u turn=%u from console, rebooting\n",
                          id, topo, turn);
            Serial.flush();
            vTaskDelay(pdMS_TO_TICKS(250));
            restartP4CanSafely();
          }
        }
      } else if (strncmp(command, "NVS ERASE ", 10) == 0) {
        // Erase one namespace. This board carries NVS written by the previous
        // firmware generation (a 3.35.x fork) and the two schemas disagree, so
        // the only way to get a clean read is to drop the inherited blob. The
        // dashboard's own factory reset is unreachable when the phone keeps
        // dropping the AP, hence the console path.
        const char *ns = command + 10;
        nvs_handle_t handle = 0;
        const esp_err_t openErr = nvs_open(ns, NVS_READWRITE, &handle);
        if (openErr != ESP_OK) {
          length = (size_t)snprintf(line, sizeof(line), "@NVS,erase=%s,ok=0,err=%s\n",
                                    ns, esp_err_to_name(openErr));
        } else {
          const esp_err_t eraseErr = nvs_erase_all(handle);
          const esp_err_t commitErr = eraseErr == ESP_OK ? nvs_commit(handle) : eraseErr;
          nvs_close(handle);
          length = (size_t)snprintf(line, sizeof(line), "@NVS,erase=%s,ok=%d,err=%s\n",
                                    ns, commitErr == ESP_OK ? 1 : 0,
                                    esp_err_to_name(commitErr));
        }
      } else if (strcmp(command, "FACTORY RESET") == 0) {
        // Whole-partition erase, then reboot. Same effect as the dashboard's
        // "Erase all settings" — profile, Wi-Fi and every feature toggle go
        // with it, so the board comes back in profile setup mode.
        length = (size_t)snprintf(line, sizeof(line), "@NVS,factory=1,rebooting\n");
        Serial.println("[NVS] factory reset requested from console");
        Serial.flush();
        vTaskDelay(pdMS_TO_TICKS(250));
        nvs_flash_erase();
        nvs_flash_init();
        restartP4CanSafely();
      } else if (consoleLooksLikeCommand(command)) {
        length = (size_t)snprintf(line, sizeof(line), "@ERROR,unknown_command\n");
      } else {
        // 固件自己的串口日志也走同一个 UART。不是命令就安静地丢掉，
        // 否则每行启动日志都会回一条 @ERROR，串口就没法看了。
        length = 0;
      }
      commandLength = 0; commandOverflow = false;
      if (length) break;
    }
    if (length) continue;
    const uint32_t now = (uint32_t)millis();
    uint32_t session; uint64_t seen, queued, dropped; size_t pending;
    bool active;
    portENTER_CRITICAL(&canUsbMux);
    session = canUsbQueue.session; seen = canUsbQueue.seen;
    queued = canUsbQueue.queued; dropped = canUsbQueue.dropped;
    pending = canUsbQueue.count; active = canUsbQueue.active;
    portEXIT_CRITICAL(&canUsbMux);
    if (controllersDue || (!reportDue && ((active && (uint32_t)(now - lastStatus) >= 1000U) || (stopping && !pending)))) {
      if (controllersDue) {
        length = strlen(initialControllers);
        memcpy(line, initialControllers, length + 1U);
      } else length = canUsbFormatControllers(line, sizeof(line), session);
      reportDue = !controllersDue;
      controllersDue = false;
      continue;
    }
    if (reportDue) {
      const bool finalStop = stopping && !pending;
      length = (size_t)snprintf(line, sizeof(line), "@%s,%lu,%llu,%llu,%llu,%llu\n",
          finalStop ? "STOP" : "STAT", (unsigned long)session,
          (unsigned long long)seen, (unsigned long long)queued,
          (unsigned long long)dropped, (unsigned long long)(queued - emitted));
      if (finalStop) stopping = false;
      reportDue = false; lastStatus = now;
      continue;
    }
    CanUsbFrame frame = {};
    portENTER_CRITICAL(&canUsbMux);
    const bool popped = canUsbQueue.pop(frame);
    portEXIT_CRITICAL(&canUsbMux);
    if (popped) {
      length = canUsbFormatFrame(line, sizeof(line), frame);
      if (length) ++emitted; // next selection happens only after the line is sent
    } else vTaskDelay(pdMS_TO_TICKS(2));
  }
}
