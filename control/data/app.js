/**
 * app.js - Phase 2 skeleton only.
 *
 * No WebSocket client yet: this just wires up DOM references and makes sure every control
 * starts disabled, since there is no live PSU link to send commands over. Phase 3 adds the
 * /ws telemetry client (populating these elements on every broadcast); Phase 4 adds sending
 * setVSet/setISet/setOutput commands from the Set buttons and the output toggle.
 * See control/CLAUDE.md §7 for the WebSocket JSON schema this will speak.
 */
(function () {
  "use strict";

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

  /**
   * Disables every control until a live WebSocket connection exists (added in Phase 3/4).
   */
  function disableAllControls() {
    elements.vSetApply.disabled = true;
    elements.iSetApply.disabled = true;
    elements.outputToggle.disabled = true;
  }

  disableAllControls();
})();
