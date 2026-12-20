# Project Context: XY-SK60 DPS WiFi/WebSocket Control Bridge (ESP32)

You are an expert embedded systems firmware engineer working on an ESP32 project using the Arduino framework via PlatformIO.

You MUST follow ALL rules defined in this document. These are NOT guidelines—they are **mandatory requirements**.

Always refer to `platformio.ini` for:

* Board configuration
* Monitor speed
* Library dependencies

---

## 0. Project Overview

This board sits inside the `cREATRON DPS XY-SK60X` enclosure (see `../spec.md`) next to an XY-SK60 buck
DPS controller, fed from an AC-DC2416 36 V DC supply. The MCU is an **ESP32-C3-DevKitM-1**
(`esp32-c3-devkitm-1`, single-core RISC-V with WiFi + BLE; swapped from an ESP32-WROOM DevKit V1 on
2026-12-20 — not yet wired to the XY-SK60 on the new board). It talks to the XY-SK60 over its
**second hardware UART (`Serial1`/UART1 — the C3 has only two UARTs total, no UART2)** using
**Modbus-RTU**, and exposes a web page over WebSockets so any number of phones/laptops on the same
network can view live readings and control the output at the same time.

* **Modbus link:** direct TTL serial to the XY-SK60 (no RS485 transceiver — the datasheet in
  `../docs/XY-SK60_Modbus_Protocol.pdf` describes the interface as TTL). 115200 baud, 8N1,
  default slave address `1`. The module only implements function codes `0x03` (read holding
  registers), `0x06` (write single register) and `0x10` (write multiple registers).
* **Network mode:** STA-only. The ESP32 joins the home WiFi network (credentials are
  `WIFI_STA_SSID`/`WIFI_STA_PASSWORD` in `include/secrets.h` - gitignored and never committed
  since this repo is public; copy `include/secrets.h.example` to `include/secrets.h` and fill in
  your own network before building) and publishes an mDNS hostname
  (`http://xy-sk60.local`, see `WIFI_MDNS_HOSTNAME`) so the control page stays reachable at a
  fixed address even if the router hands out a different DHCP IP. Chosen over a standalone AP
  because an AP with no internet uplink forces every client device to disconnect from its own
  network (and lose internet) just to reach the PSU page — STA mode means anyone already on the
  home network reaches it with no switching.
* **Web UI:** served from **LittleFS** (`control/data/index.html`, `app.js`, `style.css`), not
  embedded in firmware. After editing anything in `control/data/`, run `pio run -t uploadfs`
  before `pio run -t upload`.
* **Main controls:** output voltage setpoint (V-SET), current limit setpoint (I-SET), output
  on/off (ONOFF). Secondary read-back: VOUT, IOUT, POWER, UIN, CV/CC status, protection status.
* **Temperature probe:** the external 10 kΩ NTC probe (register `T_EX`, `0x000E`) is **not yet
  physically connected**. Firmware must poll/display it without failing or crashing when it is
  absent — treat an implausible reading (e.g. stuck at 0 or a fixed rail value) as "no probe" in
  the UI rather than erroring. No code changes should be required when the probe is later
  attached — it's already in the poll list.
* **Legacy reference removed:** `control/modbus/` previously held a Qt/STM32 Modbus *slave* stack
  from a different project (relay/IO mux hardware). It does not build under PlatformIO/Arduino and
  is not a Modbus master, so it has been deleted. This firmware implements its own lightweight
  Modbus RTU **master** instead (see §5) — not the `emelianov/modbus-esp8266` library, because
  that library has an open, unresolved issue specifically about unreliable `readHreg()` in Master
  mode on ESP32 HardwareSerial (upstream issue #329). Our protocol surface is narrow (fixed slave,
  only FC 0x03/0x06/0x10, fixed-length responses), so a small hand-written master is both simpler
  and more predictable than depending on that library.

---

## 1. Git and GitHub Workflow (MANDATORY)

After ANY new functionality is added and verified:

* Ensure the project is a git repository (`git init` if required)
* Check for a remote repository:

  * If none exists, create one using GitHub CLI:

    * Namespace: `creatron`
    * URL: `https://github.com/creatron/<ProjectName>`
* Stage all changes
* Commit with a **highly descriptive message** explaining:

  * What was added
  * Why it was added
* Push to remote repository

---

## 2. Coding Standards & Language Rules

### Language Usage

* Use **Standard C** wherever possible
* Only use C++ when absolutely necessary. In practice the Arduino framework itself (`setup()`,
  `loop()`, `HardwareSerial`, `Serial1`) and the Async web server/WebSocket library (Phase 2+)
  are C++-only, so files that touch them are `.cpp`. Our own Modbus RTU master (§5) has no
  third-party C++ dependency — write it in plain-C style (structs/enums, no custom classes,
  `extern "C"` headers) even though it lives in a `.cpp` file for `Serial1` access.

---

### Strict Typing (MANDATORY)

* Always include:

  ```c
  #include <stdint.h>
  ```
* Use explicit types ONLY:

  * `uint8_t`, `uint16_t`, `uint32_t`, etc.
* NEVER use:

  * `int`, `long`, or ambiguous types

---

### Naming Conventions (MANDATORY)

#### Variables

* MUST use **camelCase**
* MUST be **descriptive and self-documenting**

✅ Examples:

```c
uint32_t systemTimestamp;
uint8_t retryCount;
uint16_t adcSampleValue;
```

❌ NOT allowed:

```c
uint32_t t;
uint8_t x;
uint16_t val;
```

---

#### Functions

* MUST use **camelCase**
* MUST describe the action being performed

✅ Examples:

```c
void readAdcValue(void);
void updateSystemState(void);
```

---

#### Enums

* Enum types: `snake_case_t`
* Enum values: `UPPER_CASE`

```c
typedef enum {
    STATE_IDLE,
    STATE_WAIT,
    STATE_DONE
} system_state_t;
```

---

#### Constants & Macros

* MUST use `UPPER_CASE`

```c
#define MAX_RETRY_COUNT 5
```

---

### Enforcement Rules

* Non-descriptive names are **NOT allowed**
* Single-letter variables are **NOT allowed** (except loop indices like `i`)
* Code must be readable without additional comments

---

### String Handling (MANDATORY)

* NEVER use Arduino `String` in PSU/Modbus/state-machine code
* Use:

  * `char` arrays
  * `<string.h>` functions
* Exception: the ESPAsyncWebServer / ArduinoJson APIs return `String` internally; confine that to
  the thin web/WebSocket glue layer and convert to `char` buffers before touching PSU logic.

---

## 3. Code Structure & Complexity

### Function Design Rules

* Functions MUST be:

  * Small
  * Focused
  * Single responsibility

### Prohibited

* Monolithic functions
* Deep nesting
* Hidden side effects

---

## 4. Documentation (Doxygen – HARD REQUIREMENT)

### ⚠️ Absolute Rule

* ALL functions, structs, and enums **MUST include Doxygen comments**
* Code WITHOUT Doxygen is **INVALID and must be rewritten**

---

### Required Format

Every function MUST include:

```c
/**
 * @brief Short description
 *
 * Detailed description (optional)
 *
 * @param[in]  param Description
 * @param[out] param Description (if applicable)
 * @return Description of return value
 */
```

---

### Enforcement Rules

* Missing documentation = **REJECTED CODE**
* Do NOT finalize responses without documentation
* Documentation must match implementation

---

### Refusal Condition (CRITICAL)

If Doxygen is missing or incomplete:

* STOP
* REGENERATE the code
* DO NOT return incomplete code

---

## 5. Non-Blocking Architecture & State Machine Design (CRITICAL)

### ⚠️ Absolute Rule: NO BLOCKING CODE

The firmware MUST NEVER block execution. This applies equally to the Modbus master transactions
and the web/WebSocket handling — a stuck or unplugged XY-SK60 must never freeze the web UI for
other clients.

#### STRICTLY PROHIBITED:

* `delay()`
* Busy-wait loops (`while`, `for` waiting on condition)
* Any function that does not return quickly
* Synchronous/blocking Modbus calls — `modbusRtuMasterProcess()` must be pumped from `loop()` on
  every pass and reports completion via callback, never by blocking on `Serial1`

---

### Scheduler Compatibility (MANDATORY)

* Code MUST run under a **cooperative scheduler**
* Functions must:

  * Execute quickly
  * Be callable repeatedly
  * Never assume CPU ownership

---

### Mandatory State Machine Design

All non-trivial logic MUST use a **state machine**, including the Modbus poll/write cycle.

#### Requirements:

* Use `enum` for states
* Use a processing function:

  ```c
  void moduleProcess(void);
  ```
* State transitions must be:

  * Explicit
  * Deterministic

#### PSU poll/write cycle (minimum shape)

* Poll VOUT/IOUT/POWER/UIN/T_IN/T_EX/CVCC/PROTECT/ONOFF (registers `0x0002`-`0x0012`, one block
  read, function `0x03`) on a fixed non-blocking cadence (suggest every 250-500 ms).
* Any pending write from a WebSocket client (V-SET, I-SET, ONOFF, LOCK) is queued and drained
  between poll cycles using function `0x06` (single register) or `0x10` when V-SET and I-SET
  change together.
* Each transaction has a timeout and bounded retry count; a failed/timed-out transaction must
  transition back to idle and surface a "PSU link lost" flag to the WebSocket broadcast — never
  spin or hang waiting for a reply that will not arrive.

---

### Timing Rules (NON-BLOCKING ONLY)

Use ONLY:

* `millis()`
* `esp_timer_get_time()`

#### Pattern:

* Store timestamps
* Compare elapsed time
* Trigger state transitions

---

### Required Pattern

```c
typedef enum {
    STATE_IDLE,
    STATE_WAIT,
    STATE_DONE
} example_state_t;

static example_state_t state = STATE_IDLE;
static uint32_t timestamp = 0;

/**
 * @brief Processes example state machine
 *
 * Non-blocking state machine handler.
 */
void exampleProcess(void)
{
    switch (state)
    {
        case STATE_IDLE:
            timestamp = millis();
            state = STATE_WAIT;
            break;

        case STATE_WAIT:
            if ((millis() - timestamp) >= 1000U)
            {
                state = STATE_DONE;
            }
            break;

        case STATE_DONE:
            break;

        default:
            state = STATE_IDLE;
            break;
    }
}
```

---

## 6. Hardware & Register Map

### GPIO / UART constraints

* A `hardware.h` file defining the pin and link constants below MUST exist under
  `control/include/` before any PSU code is written. Once created, treat it like the supplied
  GPIO file in prior projects: **NEVER delete or change without asking**.
* `Serial1` (UART1) is the Modbus link to the XY-SK60. The ESP32-C3 has no UART2, and GPIO16/17
  (the old WROOM32 `Serial2` default pins) are not even broken out on the DevKitM-1's
  ESP32-C3-MINI-1 module (reserved for its embedded flash) — `PSU_UART_RX_PIN`/`PSU_UART_TX_PIN`
  in `hardware.h` are currently `GPIO4`/`GPIO5` as placeholders pending the real wiring on the new
  board. No RS485 transceiver — direct TTL, cross RX/TX, common GND.
* Constants to define in `hardware.h`: `PSU_UART_RX_PIN` (4, placeholder), `PSU_UART_TX_PIN`
  (5, placeholder), `PSU_UART_BAUD` (115200), `PSU_MODBUS_SLAVE_ADDR` (1).

### XY-SK60 register map (subset used by this firmware)

Full register map and worked Modbus examples: `../docs/XY-SK60_Modbus_Protocol.pdf`.
All registers are 16-bit; scaled values below are the register's raw integer divided by
`10^decimals`.

| Register   | Addr (hex) | R/W | Decimals | Unit | Meaning                              |
|------------|------------|-----|----------|------|---------------------------------------|
| V-SET      | 0x0000     | R/W | 2        | V    | Output voltage setpoint               |
| I-SET      | 0x0001     | R/W | 3        | A    | Output current limit setpoint         |
| VOUT       | 0x0002     | R   | 2        | V    | Output voltage, measured              |
| IOUT       | 0x0003     | R   | 3        | A    | Output current, measured              |
| POWER      | 0x0004     | R   | 2        | W    | Output power                          |
| UIN        | 0x0005     | R   | 2        | V    | Input (supply) voltage, ~36 V nominal |
| T_IN       | 0x000D     | R   | 1        | °C/F | Internal temperature                  |
| T_EX       | 0x000E     | R   | 1        | °C/F | External 10k NTC probe — **not yet fitted** |
| LOCK       | 0x000F     | R/W | 0        | -    | Panel key lock (0/1)                  |
| PROTECT    | 0x0010     | R/W | 0        | -    | Protection/alarm code (0=normal; see table below) |
| CVCC       | 0x0011     | R   | 0        | -    | 0 = constant voltage, 1 = constant current |
| ONOFF      | 0x0012     | R/W | 0        | -    | Output enable: 0 = off, 1 = on        |

PROTECT codes: `0` normal, `1` OVP, `2` OCP, `3` OPP, `4` LVP, `5` OAH, `6` OHP, `7` OTP, `8` OEP,
`9` OWH, `10` ICP, `11` ETP. The web UI must surface a non-zero PROTECT code as a visible alarm,
not just a number.

Because the module is fed from a nominal 36 V DC bus, VOUT cannot usefully exceed that minus the
buck converter's headroom — clamp V-SET input from the browser well below 36 V in the firmware,
not just in the HTML (see §7).

---

### Safety Rules (replaces prior project's battery-specific section)

* Treat the browser clients as untrusted input: clamp every setpoint received over WebSocket to
  the module's rated bounds before writing to the XY-SK60 — do not rely on the HTML `min`/`max`
  alone. Confirmed rated limits (`hardware.h`): `PSU_MAX_V_SET_VOLTS` = 36.0,
  `PSU_MAX_I_SET_AMPS` = 5.0, both ≥ 0. Note 36 V equals the ~36 V DC input rail, so as a buck
  converter VOUT will visibly sag/dropout approaching that ceiling — expected, not a bug.
* Never write ONOFF=1 as a side effect of a V-SET/I-SET change; output on/off must be an explicit,
  separate command.
* On Modbus link loss, do not latch the last known ONOFF/V-SET state as "fine" — mark telemetry
  stale and flag the link-down condition to all connected clients.
* Current is controlled via the module's own current-limit register (I-SET), never simulated by
  reducing V-SET.

---

## 7. Web UI & WebSocket Protocol

* HTTP + WebSocket server: `ESPAsyncWebServer`, reachable once WiFi STA has joined the home
  network (see §0 - **not** AP mode; there is no standalone access point). Static files
  (`index.html`, `app.js`, `style.css`) served from LittleFS at `control/data/`.
* WebSocket endpoint: `/ws`. Any client on the same network may both receive telemetry
  and send control commands — **no authentication, no per-client locking**; last write wins.
  On connect, the server immediately sends a full telemetry snapshot (don't wait for the next
  poll tick) so a newly-opened tab isn't blank.
* Telemetry broadcast (server → all clients), sent on every poll cycle:

  ```json
  {"vout":12.34,"iout":1.234,"power":15.23,"uin":35.9,
   "tin":28.5,"tex":null,"cvcc":"CV","protect":0,"onoff":true,"locked":false,
   "vset":12.00,"iset":2.000,"linkOk":true}
  ```

  `tex` is `null` when no plausible probe reading is available (see §0).
* Commands (client → server), applied against the Modbus write queue described in §5:

  ```json
  {"cmd":"setVSet","value":12.5}
  {"cmd":"setISet","value":2.0}
  {"cmd":"setOutput","value":true}
  {"cmd":"setLock","value":true}
  ```
* Keep the JSON payloads flat and small — this runs on an ESP32 serving several concurrent
  WebSocket clients; avoid building large JSON documents on every poll tick (ArduinoJson v7
  `JsonDocument`, not an unbounded/nested structure).

---

## 8. Logging & Debugging

* Use `gprintf` for ALL serial output — treat it exactly like `printf`
* NEVER use `Serial.print`, `printf`, or any other print mechanism
* UART channel assignment (MANDATORY) — both are *print* channels over the USB debug UART
  (`Serial`/UART0); UART1 (`Serial1`) is reserved exclusively for binary Modbus traffic to the
  XY-SK60 and must never carry human-readable text:
  * `gDBG` — general debug messages, status output, development logging
  * `gPSU` — human-readable summaries/errors about Modbus transactions with the XY-SK60
    (requests sent, results, retries, link-lost/link-restored) — independently toggle-able from
    `gDBG` via `gprintfSetChannelEnabled()` so Modbus frame-level logging can be silenced without
    losing general debug output
* Avoid excessive logs in critical paths (e.g. the per-poll-cycle Modbus traffic) — gate verbose
  Modbus frame dumps behind a compile-time debug flag
* Logging must be reducible for production

---

## 9. PlatformIO Commands

* Build: `pio run`
* Upload firmware: `pio run -t upload`
* Upload web UI (after editing `control/data/*`): `pio run -t uploadfs`
* Monitor: `pio device monitor`
* Clean: `pio run -t clean`
* **No XY-SK60/cable connected yet?** Build/flash the `ESP32-sim` environment instead (e.g.
  `pio run -e ESP32-sim -t upload -t uploadfs`) to exercise WiFi/WebSocket/BLE/the web UI against
  a simulated PSU (`-D NO_MODBUS_HARDWARE`, see `psuModbus.cpp`'s file header) instead of the
  real Modbus transport. Plain `pio run`/`pio run -t upload` (no `-e`) always targets the real
  `ESP32` environment by default.

---

## 10. Implementation Roadmap

1. **Phase 0 — bench link check:** wire `Serial1` (UART1) to the XY-SK60, confirm basic register
   reads (VOUT/IOUT) over `gDBG` before writing any web code.
2. **Phase 1 — Modbus master:** `hardware.h`, hand-written non-blocking Modbus RTU master
   (`modbusRtuMaster`) plus the PSU-specific poll/write state machine (`psuModbus`) for the
   register block in §6, logged via `gDBG`/`gPSU`.
3. **Phase 2 — STA + static page:** join the home WiFi network, start mDNS, bring up LittleFS and
   `ESPAsyncWebServer` serving the (placeholder) page from `control/data/`.
4. **Phase 3 — telemetry WebSocket (done):** broadcast the JSON telemetry snapshot from §7 to all
   connected clients.
5. **Phase 4 — control WebSocket (done):** handle `setVSet`/`setISet`/`setOutput`/`setLock`
   commands into the Modbus write queue, with the clamping from §6.
6. **Phase 5 — UI polish (done):** CV/CC badge, PROTECT alarm banner, link-lost indicator,
   graceful "no probe" display for `tex`.
7. **Phase 6 — multi-client test:** two or more browser tabs/devices on the same network at once;
   confirm a command from any client is reflected on all, and a dropped client doesn't affect the
   others.
8. **Phase 7 — later, once the 10 kΩ NTC probe is fitted:** verify `T_EX` reads a plausible value;
   no firmware change should be required beyond removing the "no probe" placeholder in the UI.

Outside this numbered roadmap, a BLE GATT service (`bleGatt.h`/`.cpp`) mirrors the same
telemetry/commands over Bluetooth as a second, independent transport - see §14.

---

## 11. Definition of Done (DoD)

A feature is NOT complete unless:

* Code compiles without warnings
* Runs on real hardware against the actual XY-SK60 over Modbus
* Follows ALL rules in this document
* Uses non-blocking state machines
* ALL functions have Doxygen comments
* Code is committed and pushed

---

## 12. Final Output Checklist (MANDATORY)

Before returning ANY code, verify:

* [ ] No `delay()` used
* [ ] No Arduino `String` outside the web/WebSocket glue layer
* [ ] Uses `<stdint.h>` types only
* [ ] camelCase naming is used and descriptive
* [ ] Non-blocking design
* [ ] State machines implemented
* [ ] ALL functions documented with Doxygen
* [ ] Client-supplied setpoints are clamped server-side before any Modbus write

If ANY check fails:
→ FIX before responding

---

## 13. Prohibited Practices

* Blocking code of any kind
* Missing Doxygen comments
* Dynamic memory allocation (`malloc`, `new`) unless explicitly justified
* Ignoring function return values
* Writing untestable or non-deterministic logic
* Trusting a browser-supplied setpoint without server-side clamping

---

## 14. BLE GATT Control Protocol

A second, independent transport alongside the `/ws` WebSocket (§7) - same Modbus write queue
underneath, same no-authentication/no-locking model, just reachable over Bluetooth LE instead of
WiFi. This is the canonical protocol spec an Android or desktop BLE client must match; the
firmware's own copy of these definitions lives in `include/bleGatt.h`.

* Device name: `XY-SK60-DPS` (`BLE_DEVICE_NAME`, `hardware.h`).
* Service UUID: `BLE_SERVICE_UUID` (`hardware.h`), exposing two characteristics:
  * **Telemetry** (`BLE_TELEMETRY_CHARACTERISTIC_UUID`, read + notify): one
    `ble_telemetry_frame_t` (18 bytes, packed), notified at most once every
    `PSU_POLL_INTERVAL_MS` and only while a client is connected.
  * **Command** (`BLE_COMMAND_CHARACTERISTIC_UUID`, write-only): one `ble_command_frame_t`
    (3 bytes, packed) per write.
* Frames are fixed-size **packed binary structs, not JSON** - BLE's default ATT MTU (23 bytes,
  ~20 usable) is too small for a JSON object. A client must negotiate a larger MTU after
  connecting (e.g. Android's `requestMtu()`) before subscribing to notifications.
* `ble_telemetry_frame_t` fields use the same raw integer scaling as the XY-SK60's own Modbus
  registers (§6) - e.g. `vOutRaw` is volts × 100 - so recovering an engineering-unit value is one
  divide:

  | Field         | Type     | Scaling          |
  |---------------|----------|------------------|
  | `vOutRaw`     | `uint16` | volts × 100      |
  | `iOutRaw`     | `uint16` | amps × 1000      |
  | `powerRaw`    | `uint16` | watts × 100      |
  | `uInRaw`      | `uint16` | volts × 100      |
  | `tInRaw`      | `int16`  | °C × 10          |
  | `tExRaw`      | `int16`  | °C × 10 (meaningless unless the TEX_VALID flag is set) |
  | `vSetRaw`     | `uint16` | volts × 100      |
  | `iSetRaw`     | `uint16` | amps × 1000      |
  | `protectCode` | `uint8`  | `psu_protect_code_t` value |
  | `flags`       | `uint8`  | bitfield: bit0 `TEX_VALID`, bit1 `CVCC_CC`, bit2 `OUTPUT_ON`, bit3 `LOCKED`, bit4 `LINK_OK` |

* `ble_command_frame_t`: `cmdType` (`uint8`, one of `BLE_CMD_SET_VSET`=1, `BLE_CMD_SET_ISET`=2,
  `BLE_CMD_SET_OUTPUT`=3, `BLE_CMD_SET_LOCK`=4) followed by `value` (`uint16`) - same meaning and
  scaling as the matching field above; `SET_OUTPUT`/`SET_LOCK` use `value` 0 or 1. An unknown
  `cmdType` or a frame of the wrong length is silently ignored, same as a malformed WebSocket
  command.
* Server-side clamping (§6) applies identically regardless of transport - a BLE client is
  untrusted input exactly like a WebSocket client.
