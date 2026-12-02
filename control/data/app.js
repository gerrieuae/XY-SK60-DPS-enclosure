/**
 * app.js - Phase 3: /ws telemetry client.
 *
 * Connects to the ESP32's /ws WebSocket and renders every broadcast telemetry snapshot (see
 * control/CLAUDE.md §7 for the JSON schema) into the readouts. Reconnects automatically if the
 * link drops. Controls stay disabled: sending setVSet/setISet/setOutput commands is Phase 4.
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
    outputToggle: document.getElementById("outputToggle")
  };

  var activeSocket = null;
  var reconnectTimerId = null;

  /**
   * @brief Disables every control until command sending exists (Phase 4).
   */
  function disableAllControls() {
    elements.vSetApply.disabled = true;
    elements.iSetApply.disabled = true;
    elements.outputToggle.disabled = true;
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
    if (document.activeElement !== elements.vSetInput) {
      elements.vSetInput.value = formatNumber(telemetry.vset, 2);
    }
    if (document.activeElement !== elements.iSetInput) {
      elements.iSetInput.value = formatNumber(telemetry.iset, 3);
    }

    elements.outputToggle.textContent = telemetry.onoff ? "ON" : "OFF";
    elements.outputToggle.className = "btn btn-output " + (telemetry.onoff ? "btn-on" : "btn-off");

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
      scheduleReconnect();
    };

    activeSocket.onerror = function () {
      activeSocket.close();
    };
  }

  disableAllControls();
  connectWebSocket();
})();
