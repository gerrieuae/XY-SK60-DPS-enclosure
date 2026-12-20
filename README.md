# 36 V Bench Power Supply Enclosure

A 3D-printed enclosure for a 36 V / 5 A bench power supply, modelled in SolidCraft.
Inside: an AC-DC2416 open-frame supply, an XY-SK60 controller with display, a front mains rocker switch, a Schurter C14 inlet with fuse and switch, three 4 mm banana sockets, and a 50 mm fan (5 V, 12 V or 24 V) powered from the 36 V supply by an LM2596HV buck module.

**Size:** 120 × 150 × 85 mm. It prints in two halves that snap together with 10 clips and need no screws.

The full design specification is in **[spec.md](spec.md)**: dimensions, positions, wiring, clearances and open items.

![The finished build: printed in grey and light blue, display showing 12.03 V, test leads in the POS and NEG sockets](pictures/photo.jpg)

CAD renders:

![Assembled enclosure: XY-SK60 display, MAINS rocker and the NEG / EARTH / POS banana sockets on the front](pictures/DPS_iso.jpg)

| Inside | Top half (lid down) | Bottom half |
|---|---|---|
| ![Inside: AC-DC2416 supply, fan under the lid, LM2596 on the rear wall, IEC inlet](pictures/DPS_inner.jpg) | ![Top half seen from below: front panel cut-outs, recessed labels, lid vents and the LM2596 posts](pictures/DPS_top.jpg) | ![Bottom half: PSU standoffs for heat-set inserts, floor vents, snap clips and the banana holes](pictures/DPS_bot.jpg) |

Test prints, to run before the full enclosure:

| Clip test box (`clipTest.sc`) | Insert test (`insertTest.sc`) |
|---|---|
| ![Clip test box: 40 × 50 × 28 with the same lip and seam as the enclosure (picture shows the first 6-clip version)](pictures/clipTest.jpg) | ![Insert test: four standoffs with Ø3.9 / 4.0 / 4.1 / 4.2 holes and lead-in chamfers, sizes recessed in the plate](pictures/insertTest.jpg) |

## Files

| File | What it is |
|---|---|
| `PSU_Enclosure_120x85.sc` | **Main design.** Enclosure plus all components, parametric |
| `parameters.csv` | Parameter table exported from the main design (name, unit, expression, value, comment) |
| `Enclosure_Top.3mf`, `Enclosure_Bottom.3mf` | Print-ready halves, exported from the main design |
| `insertTest.sc`, `insertTest.3mf` | Four test standoffs with Ø3.9 / 4.0 / 4.1 / 4.2 holes (1 mm lead-in chamfer) for the M3 heat-set inserts used in the PSU and LM2596 mounts |
| `clipTest.sc`, `clipTest_Top.3mf`, `clipTest_Bottom.3mf` | 40 × 50 × 28 test box with the same wall, lip, seam and clips (10, the same size) as the main design (split at Z 13); print it to tune the clips first |
| `AC-DC2416.sc` | AC-DC supply model (board, heatsinks, terminals, wiring keep-out spaces) |
| `XY-SK60.sc` | Controller model (bezel, body, tabs, heatsink, rear connectors) |
| `C14_Schurter_KM00-1205-11.sc` | IEC inlet, imported from the vendor STEP |
| `Rocker_Switch_KCD1-101.sc` | Mains rocker switch KCD1-101, from the datasheet (used) |
| `Rocker_Switch_15x21.sc` | Rocker switch modelled from measurements, 15 × 21 flange (not used) |
| `Rocker_Switch.sc` | Smaller rocker switch, first guess (not used) |
| `Banana_4mm_Black/Red/Green.sc` | 4 mm banana sockets (ST-351B), own parametric model with the plastic split either side of the panel (used) |
| `iec-v14-wide.sc` | Earlier sketch of a Qualtek 764-00/002 inlet (not used) |
| `iec-c14-17361.sc`, `iec-c14-17362.sc`, `iec-c14-352181.sc` | Alternative IEC C14 inlets imported from vendor STEP files (sources in `stepFiles/IEC-C14_*.stp`); not used |
| `backup/PSU_Enclosure2.sc`, `backup/PSU_Enclosure_110x80.sc` | Two early designs kept for history (not used). Other old versions (layout v2, 110 × 85, pre-parametric 120 × 85) are only in git history |
| `pictures/` | Renders of the assembled enclosure, the inside, the two halves and the two test prints (shown above) |
| `stepFiles/` | Vendor STEP sources (fan, LM2596, IEC C14 inlets, banana socket); already embedded in the `.sc` files, kept for re-import |

## Printing

| Part | Orientation |
|---|---|
| `Enclosure_Bottom.3mf` | Upright, so the clip arms print vertically and can flex |
| `Enclosure_Top.3mf` | Upside down, lid on the bed |

- **Test the clips first:** print `clipTest_Bottom.3mf` and `clipTest_Top.3mf` (a 40 × 50 × 28 box with the same lip, seam and 10 clips) in the same orientations. If the clips are too stiff or too loose, adjust `clip_hook`, `clip_arm_t` or the `clip_pocket_*` values in `clipTest.sc`, reprint, then copy the values into the main design. See [spec.md §2.3a](spec.md#23a-clip-test-box-cliptestsc).
- **Test the insert holes:** print `insertTest.3mf` and press an M3 heat-set insert into each of the four holes (Ø3.9–4.2). Use the size that works for `psu_boss_hole` and `lm_boss_hole` (now 4.2, the size that tested best). See [spec.md §2.3b](spec.md#23b-insert-test-inserttestsc).
- **Material:** PETG, or ASA for more heat margin.
- **Settings:** 2.5 mm walls; no supports needed.

## Assembly notes

- **Fan buck module:** posts for both the original LM2596 board (48 × 23) and the smaller one (23.5 × 43.5, holes 30 × 15.8) are on the rear wall; use whichever you have.
- **Fan supply:** the fan does not use the XY-SK60's own fan output, which measured only about 3 V. The LM2596HV takes its input from the AC-DC2416's 36 V output instead, so a 5 V, 12 V or 24 V fan works. Set the LM2596HV output before connecting the fan: no higher than the fan's rated voltage, and lower for a quieter fan. I run a 24 V fan at 18 V: slower, but very quiet.
- **IEC inlet:** the Schurter KM00 latches are made for a 1.0 mm panel, so the rear wall is thinned to 1.0 mm from the inside at the four latches only (the rest stays 2.5 mm against plug torque). Push the inlet in from the outside until the latches click.
- **Mains switching:** the front rocker switches the mains, and the IEC module's switch on the back also works.
- **Earth:** bond the green ⏚ banana to mains earth (PE).
- **Wire slack:** wires cross the split at Z 23, so leave enough slack to open the case.
- **Mains safety:** the AC-DC2416 is open-frame, so the inside is **live when plugged in**. Build and test with mains-safety precautions.

## Editing the design

- **Parameters:** open `PSU_Enclosure_120x85.sc` in SolidCraft. The main parameters (`enc_w`, `enc_d`, `enc_h`, `ctl_z`, `slot_bridge`, …) are listed in [spec.md §7](spec.md#7-parameters-main-ones-in-psu_enclosure_120x85sc).
- **Changing the box size:** change `enc_w`, `enc_d`, `enc_h` (and `split_z`, `wall`, `corner_r` if needed). The shell, lip, groove, seam, clips, vents, feet and standoffs follow. The imported components (PSU, controller, rocker, IEC inlet, bananas, fan, LM2596) are placed by fixed transforms, so move them to the new walls by hand afterwards (see [spec.md §7](spec.md#7-parameters-psu_enclosure_120x85sc)).

## Roadmap: remote control

1. **ESP32-C3 Super Mini controller with web page control** (underway). The code is written; testing waits for the connector harness.
2. **Qt controller**, the same control from a Qt application (underway). The code is written; testing waits for the connector harness.
3. **BLE with Android control.** The ESP32 code already has a BLE GATT service; testing waits for the connector harness. The Android app is a long-term plan.

The harness uses JST ZH connectors (1.5 mm pitch) with pre-crimped leads, so no JST crimp tool is needed. The parts are on order (see `DPS_XY_60_harness.txt`):

| Part | Manufacturer part no. | RS stock no. |
|---|---|---|
| JST ZH female housing, 4-way, 1 row, straight | ZHR-4 | 820-1655 |
| JST ZH pre-crimped lead, contact both ends, 300 mm | 01SZHSZH-30L-300 | 820-1649 |

## Credits

The models of the fan (Pelonis, via TraceParts), the LM2596 module, the ST-351B banana socket and the Schurter inlet come from their makers' or contributors' STEP files and remain theirs. Check their licences before publishing this repository.
