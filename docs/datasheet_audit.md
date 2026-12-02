# Datasheet application-circuit audit

Date: 2026-12-02. Rule: RULES.md §4.0. Every IC was checked against the
**rendered** application figure in its ST datasheet (not only the extracted
text). This applies to all boards that use the part.

| IC | Reference | Result | Changes made |
|----|-----------|--------|--------------|
| L7983PU50R | DS13354 Rev 1, Fig. 1, Tables 7/8 | Fixed | VBIAS → GND; EN/UVLO → VIN directly (100 k removed); CIN 1 µF; COUT 3.3 µF (was 10 µF + 100 nF). FSW 5.6 k→GND (500 kHz, Table 7) and LNM/LCM high (pin table) are datasheet options and stay. |
| LD1117S33TR | DocID2572 Rev 38, Fig. 4 | Fixed | Dedicated CIN 100 nF at VI; COUT 10 µF; extra 100 nF on output removed. |
| STM32G474 (RE/VE) | AN5093 Rev 2, Fig. 8; Fig. 6 (SWD) | Fixed | VDD bulk 10 µF (was 4.7 µF); VBAT capacitor removed (VBAT tied to VDD); VDDA bead caps 1 µF + 100 nF (was 1 µF + 10 nF), duplicate VDDA pair removed; VREF+ 1 µF + 100 nF unchanged; RESET push button added on NRST; BOOT0 10 k now goes to a 3-pin VDD/GND selector; HSE changed to 24 MHz with 20 pF and 390 Ω in series with OSC_OUT (was 8 MHz, 12 pF). SWD: no external resistors needed (§6.4.2). |
| STR485 | DS12713 Rev 7, Fig. 2, Fig. 5, Tables 2–4, §3 | Fixed | 100 nF on VCC and 100 nF on VL plus 1 µF bulk per device (was a single 100 nF). SLR, termination and enable handling already matched. |
| ST3232 | DocID7454 Rev 12, Fig. 1, Table 2, Fig. 2, Table 9 | OK (pinout now verified) | MPN corrected to ST3232BDR (−40…85 °C; "ST3232ECDR" does not exist). Pumps and bypass 0.1 µF at 3.3 V already matched. |
| VNH5019A-E | DocID15701 Rev 11, Fig. 4 (option A), Table 1 | Fixed | 1 k series on INA, INB, PWM, DIAGA, DIAGB; DIAG pull-ups 3.3 k to +5 V (were 4.7 k to +3V3; MCU pins PC10/PC11/PC12/PD2 are FT per STM32G474 datasheet); CS: 1.5 k to GND at the pin, 10 k series, 33 nF at the MCU (was 1.5 k + 10 nF); CS_DIS 10 k to GND (was direct, Table 1); reverse-battery N-MOSFET STD140N6F7 with gate on CP, source on VBAT, drain on VCC; 470 µF blocking capacitor per bridge on VCC. |
| IPS4260L | DS12305 Rev 7, Fig. 7, §2 | OK, one removal | VZ to supply, RILIM/RCoD to SGND, series resistor on INx, open-drain pull-ups: match. Removed the 100 nF supply capacitor I had added, because the datasheet does not show one. Note: Fig. 5–7 show opto-isolated logic; §2.4 allows direct drive through a series resistor, which is used here. |
| USBLC6-2SC6 | DS4260 Rev 7, Fig. 13 | Fixed | Capacitor on VBUS (device side) added (100 nF). D+ pull-up and series resistors are integrated in the STM32G4 USB FS PHY. |
| M24C02-W | DS9398 Rev 8, Fig. 2, §2.3–2.4 | OK | E0–E2 tied to VSS, WC driven low, 4.7 k I²C pull-ups. |
| TSB572 | DS11248 Rev 9, Fig. 2 | OK (pinout now verified) | — |
| TSV912 | TSV911/912/914 datasheet, Fig. 1 | OK | Pinout of dual SO-8 matches. |
| ESDA14V2SC5 | ESDAxxSCx datasheet, Fig. 1 | OK | Lines on pins 1/3/4/5, common pin 2 to GND. |
| BAT54SFILM | BAT54 datasheet, package figure | OK | SOT-23 series configuration, pin 3 common. |
| STPS3L60U, SM15T36A, SM6T33A | — | OK | Two-terminal parts; polarity checked against the symbol graphics. |
| STD140N6F7 | STD140N6F7 datasheet, p. 1 | OK | G 1, D 2/tab, S 3 match the symbol. |
| L9616 (added 2026-12-02) | DocID7425 Rev 3, Table 2, Table 4, Fig. 3, §4 | New | Pinout Table 2. Fig. 3: TXO/RXO to the controller, RA 120 Ω at each bus end (jumper). ASC to GND (≤ 1 Mbaud, §4). RX1 unused. Level interface required by Table 4 (TXO VIH ≥ 0.7 VS): FDCAN TX open-drain + 2.2 kΩ to VS; all FDCAN pins are FT. No supply capacitor is shown in the datasheet, so none is fitted (same policy as IPS4260L). |

## Still open

* Supply decoupling for IPS4260L and L9616: neither datasheet shows a capacitor,
  so none is fitted under RULES.md §4.0. General practice is 100 nF at VCC/VS;
  adding it needs a decision recorded in RULES.md.
* ACM AOI2: DAC3_CH2 → OPAMP3 follower → PB1 internal routing must be checked in
  RM0440 (reference manual not audited here).
* IPS4260L footprint exposed pad (KiCad EP 2.85 × 4 mm vs. package 3.0 × 4.2 mm).
* VNH5019A-E blocking capacitor: the datasheet suggests about 500 µF per 10 A of
  load. 470 µF per bridge suits about 10 A; scale it for the real motor current.
* Isolation (IPS4260L Fig. 5–7 show optocouplers): not implemented. ST makes no
  optocouplers, so isolated I/O would need an ST digital isolator and an isolated
  supply. This is a design decision for the user.
