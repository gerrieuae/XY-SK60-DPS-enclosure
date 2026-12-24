/**
 * app.js - Phase 3/4: /ws telemetry + control client.
 *
 * Connects to the ESP32's /ws WebSocket, renders every broadcast telemetry snapshot (see
 * control/CLAUDE.md §7 for the JSON schema) into the readouts, and sends setVSet/setISet/
 * setOutput commands from the Set/output buttons. Reconnects automatically if the link drops;
 * controls are disabled whenever the socket isn't open.
 */
(function () {
  "use strict";

  var RECONNECT_DELAY_MS = 2000;

  var elements = {
    linkStatus: document.getElementById("linkStatus"),
    protectBanner: document.getElementById("protectBanner"),
    protectText: document.getElementById("protectText"),
    vOutValue: document.getElementById("vOutValue"),
    iOutValue: document.getElementById("iOutValue"),
    powerValue: document.getElementById("powerValue"),
    uInValue: document.getElementById("uInValue"),
    tInValue: document.getElementById("tInValue"),
    tExValue: document.getElementById("tExValue"),
    cvccBadge: document.getElementById("cvccBadge"),
    vSetInput: document.getElementById("vSetInput"),
    vSetApply: document.getElementById("vSetApply"),
    iSetInput: document.getElementById("iSetInput"),
    iSetApply: document.getElementById("iSetApply"),
    outputToggle: document.getElementById("outputToggle"),
    lockToggle: document.getElementById("lockToggle")
  };

  var activeSocket = null;
  var reconnectTimerId = null;
  var lastKnownOutputOn = false;
  var lastKnownLocked = false;

  /* True while a set box holds a value changed (arrows or typing) but not sent with Set yet:
   * telemetry must not overwrite it, even when the box isn't focused. */
  var unsentEdit = { vSetInput: false, iSetInput: false };

  /* After Set, the box keeps the sent value until this time (ms), so a reading taken before
   * the supply applied it doesn't briefly show the old value. After that the box shows the
   * supply's own value again, so a write that failed is visible. */
  var SENT_HOLD_MS = 1500;
  var holdUntil = { vSetInput: 0, iSetInput: 0 };

  /**
   * @brief True if telemetry may write into a set box: not focused, no unsent change, and
   * not just sent.
   * @param {HTMLInputElement} input The V-SET or I-SET box.
   * @returns {boolean}
   */
  function mayRefresh(input) {
    return document.activeElement !== input && !unsentEdit[input.id] && Date.now() >= holdUntil[input.id];
  }

  /**
   * @brief Disables every control (socket not open: nothing to send to).
   */
  function disableAllControls() {
    elements.vSetApply.disabled = true;
    elements.iSetApply.disabled = true;
    elements.outputToggle.disabled = true;
    elements.lockToggle.disabled = true;
  }

  /**
   * @brief Enables every control once the socket is open.
   */
  function enableAllControls() {
    elements.vSetApply.disabled = false;
    elements.iSetApply.disabled = false;
    elements.outputToggle.disabled = false;
    elements.lockToggle.disabled = false;
  }

  /**
   * @brief Sends one command frame (control/CLAUDE.md §7 schema) if the socket is open.
   * @param {string} cmd   One of "setVSet", "setISet", "setOutput".
   * @param {number|boolean} value Command payload.
   */
  function sendCommand(cmd, value) {
    if (!activeSocket || activeSocket.readyState !== WebSocket.OPEN) {
      return;
    }
    activeSocket.send(JSON.stringify({ cmd: cmd, value: value }));
  }

  /**
   * @brief Sets the topbar pill's style and text.
   * @param {string} state One of "unknown", "ok", "down" (matches the pill-<state> CSS classes).
   * @param {string} text  Text to display in the pill.
   */
  function setLinkStatus(state, text) {
    elements.linkStatus.className = "pill pill-" + state;
    elements.linkStatus.textContent = text;
  }

  /**
   * @brief Formats a telemetry field for display, tolerating a missing/non-numeric value.
   * @param {*} value         Value to format.
   * @param {number} decimals Decimal places to show.
   * @returns {string} The formatted value, or "--" if value is not a number.
   */
  function formatNumber(value, decimals) {
    return (typeof value === "number") ? value.toFixed(decimals) : "--";
  }

  /**
   * @brief Renders one telemetry snapshot (control/CLAUDE.md §7 schema) into the page.
   * @param {Object} telemetry Parsed JSON snapshot from the server.
   */
  function applyTelemetry(telemetry) {
    elements.vOutValue.textContent = formatNumber(telemetry.vout, 2);
    elements.iOutValue.textContent = formatNumber(telemetry.iout, 3);
    elements.powerValue.textContent = formatNumber(telemetry.power, 2);
    elements.uInValue.textContent = formatNumber(telemetry.uin, 2);
    elements.tInValue.textContent = formatNumber(telemetry.tin, 1);
    elements.tExValue.textContent =
      (telemetry.tex === null || telemetry.tex === undefined)
        ? "no probe"
        : formatNumber(telemetry.tex, 1) + " °C";
    elements.cvccBadge.textContent = telemetry.cvcc || "--";

    /* Don't clobber a value the user is actively editing - harmless now (Set buttons are
     * disabled until Phase 4), but keeps this code correct once they're not. */
    if (mayRefresh(elements.vSetInput)) {
      elements.vSetInput.value = formatNumber(telemetry.vset, 2);
    }
    if (mayRefresh(elements.iSetInput)) {
      elements.iSetInput.value = formatNumber(telemetry.iset, 3);
    }

    lastKnownOutputOn = !!telemetry.onoff;
    elements.outputToggle.textContent = lastKnownOutputOn ? "ON" : "OFF";
    elements.outputToggle.className = "btn btn-output " + (lastKnownOutputOn ? "btn-on" : "btn-off");

    lastKnownLocked = !!telemetry.locked;
    elements.lockToggle.textContent = lastKnownLocked ? "LOCKED" : "UNLOCKED";
    elements.lockToggle.className = "btn btn-output " + (lastKnownLocked ? "btn-on" : "btn-off");

    if (telemetry.protect) {
      elements.protectBanner.classList.remove("hidden");
      elements.protectText.textContent = "code " + telemetry.protect;
    } else {
      elements.protectBanner.classList.add("hidden");
    }

    setLinkStatus(
      telemetry.linkOk ? "ok" : "down",
      telemetry.linkOk ? "PSU link OK" : "PSU link down - check cabling"
    );
  }

  /**
   * @brief Queues a single reconnect attempt after RECONNECT_DELAY_MS, if one isn't pending.
   */
  function scheduleReconnect() {
    if (reconnectTimerId !== null) {
      return;
    }
    reconnectTimerId = window.setTimeout(function () {
      reconnectTimerId = null;
      connectWebSocket();
    }, RECONNECT_DELAY_MS);
  }

  /**
   * @brief Opens the /ws WebSocket and wires up its event handlers; reconnects on close/error.
   */
  function connectWebSocket() {
    var wsUrl = "ws://" + window.location.host + "/ws";

    setLinkStatus("unknown", "Connecting…");
    activeSocket = new WebSocket(wsUrl);

    activeSocket.onopen = function () {
      setLinkStatus("unknown", "Connected - waiting for telemetry…");
      enableAllControls();
    };

    activeSocket.onmessage = function (event) {
      var telemetry;
      try {
        telemetry = JSON.parse(event.data);
      } catch (parseError) {
        return;
      }
      applyTelemetry(telemetry);
    };

    activeSocket.onclose = function () {
      setLinkStatus("down", "WebSocket disconnected - reconnecting…");
      disableAllControls();
      scheduleReconnect();
    };

    activeSocket.onerror = function () {
      activeSocket.close();
    };
  }

  elements.vSetInput.addEventListener("input", function () { unsentEdit.vSetInput = true; });
  elements.iSetInput.addEventListener("input", function () { unsentEdit.iSetInput = true; });
  elements.vSetApply.addEventListener("click", function () {
    sendCommand("setVSet", parseFloat(elements.vSetInput.value));
    unsentEdit.vSetInput = false;
    holdUntil.vSetInput = Date.now() + SENT_HOLD_MS;
  });
  elements.iSetApply.addEventListener("click", function () {
    sendCommand("setISet", parseFloat(elements.iSetInput.value));
    unsentEdit.iSetInput = false;
    holdUntil.iSetInput = Date.now() + SENT_HOLD_MS;
  });
  elements.outputToggle.addEventListener("click", function () {
    sendCommand("setOutput", !lastKnownOutputOn);
  });
  elements.lockToggle.addEventListener("click", function () {
    sendCommand("setLock", !lastKnownLocked);
  });

  disableAllControls();
  connectWebSocket();
})();
