# RULES.md — Rules for AI agents working in this repository

These rules are binding for every AI assistant (and human) that changes this
repository. Read this file completely before making any change. When a rule
here conflicts with a convenience, the rule wins. When a rule must change,
change it here first, in its own commit, with the reason.

---

## 1. Project scope

`ecu_modules` is a family of modular electronic control units for **industrial
(24 V DC, IEC 61131-2 style) and automotive (12 V / 24 V vehicle) applications**.

| Code | Module                       | MCU             | Key function                                          |
|------|------------------------------|-----------------|-------------------------------------------------------|
| MCM  | Master Controller Module     | STM32G474VETx   | CAN system bus master (CAN1, CAN2 = 2 segments), field CAN3, RS-232 service, USB |
| CCM  | Communication Module         | STM32G474RETx   | All-in-one gateway: 2× RS-232, 2× RS-485/RS-422, 3× CAN (CAN1 = system bus) |
| ACM  | Analog Control Module        | STM32G474RETx   | 8× AI (0–10 V / 4–20 mA), 2× AO 0–10 V, 2× AO 4–20 mA, 1× CAN |
| DCM  | Digital Control Module       | STM32G474RETx   | 2× H-bridge (VNH5019A-E), 4× encoder/frequency in, 4× low-side out, 1× CAN |
| IOM  | IO Module                    | STM32G474RETx   | 16× digital in, 8× protected low-side out (IPS4260L), 1× CAN |

All modules share:

* **System bus**: CAN (L9616, classic CAN, default 500 kbit/s) with a
  CANopen-style protocol (heartbeat, PDOs, expedited SDOs). Daisy-chained
  4-pin connector `VIN, GND, CAN1_H, CAN1_L` (IN and OUT connectors on every
  slave, OUT only on the MCM segments, 120 Ω termination by jumper). CAN1 is the
  system bus port on every module. Node id from a 4-position DIP switch or the
  `node.addr` parameter. RS-485 is not used for node communication; it remains
  a field interface of the CCM only.
* **Power input**: 9–30 V DC nominal (12 V and 24 V systems), reverse-polarity
  protected, TVS clamped, L7983 buck to +5 V, LDO to +3V3.
* **CAN**: every module has at least one CAN port; MCM and CCM have three
  (one per STM32G474 FDCAN instance). See §4.5.
* **Debug**: ST STDC14 connector (STLINK-V3 compatible) with SWD + VCP.
* **Status LEDs**: RUN (green), FAULT (red).

## 2. Component policy — STMicroelectronics ICs only

1. **Every integrated circuit must be an STMicroelectronics part.** This covers
   MCUs, regulators, transceivers, op-amps, power switches, protection arrays,
   memories and transistors where ST offers one.
2. Passives (R, C, L, ferrites, crystals), connectors, switches, LEDs and fuses
   are not ICs and may come from any manufacturer.
3. Use only parts from the approved list below. Adding a part means adding it to
   this table in the same commit, with the reason.
4. Prefer parts that already exist in the **official KiCad 9 library**, because
   their pinouts are reviewed by the KiCad librarians. A part that is not in the
   KiCad library goes into `hardware/lib/symbols/ecu_st.kicad_sym`, and its row
   below must say `custom` and give the datasheet table the pinout was taken from.
5. Prefer AEC-Q100/Q101 qualified variants (suffix `-E`, `Y`, `W..Y`) for
   automotive builds; the schematic value names the base part.

### Approved parts

| Function                    | ST part           | KiCad symbol                              | Notes |
|-----------------------------|-------------------|-------------------------------------------|-------|
| MCU (modules)               | STM32G474RET6     | MCU_ST_STM32G4:STM32G474RETx              | LQFP-64. Support circuit per AN5093 Fig. 8: 100 nF/VDD + 10 µF, VBAT = VDD, VDDA/VREF+ via bead 1 µF + 100 nF each, NRST 100 nF + button, BOOT0 10 k to selector, HSE 24 MHz 20 pF + 390 Ω |
| MCU (master)                | STM32G474VET6     | MCU_ST_STM32G4:STM32G474VETx              | LQFP-100 |
| Buck regulator 5 V          | L7983PU50R        | Regulator_Switching:L7983PU50R            | 3.5–60 V in, 300 mA, DFN-10. Fig. 1: EN/UVLO = VIN, VBIAS = GND, EP = GND. 500 kHz: RFSW 5.6 kΩ→GND, L 100 µH (DS13354 Table 7/8) |
| LDO 3.3 V                   | LD1117S33TR       | Regulator_Linear:LD1117S33TR_SOT223       | 800 mA. DocID2572 Fig. 4: CIN 100 nF, COUT 10 µF |
| RS-485 / RS-422 transceiver | STR485            | Interface_UART:STR485                     | VCC 3.0–3.6 V, VL 1.65–3.6 V, SLR: GND=20 Mbps, VL=250 kbps. 100 nF on VCC and on VL + 1 µF (DS12713 Fig. 2, §3) |
| RS-232 transceiver          | ST3232BDR         | ecu_st:ST3232 (custom)                    | −40…85 °C, SO-16. Pinout verified: DocID7454 Rev 12 Table 2. Fig. 2 / Table 9 at 3.3 V: C1–C4 and Cbypass 0.1 µF |
| Op-amp 3.3 V RRIO           | TSV912IDT         | Amplifier_Operational:TSV912IDT           | AI buffers |
| Op-amp 36 V RRIO            | TSB572IDT         | ecu_st:TSB572 (custom)                    | AO stages. Pinout verified: DS11248 Rev 9 Fig. 2 |
| H-bridge                    | VNH5019A-E        | Driver_Motor:VNH5019A-E                   | DocID15701 Fig. 4 (option A): 1 k on INA/INB/PWM/DIAG, DIAG 3.3 k to +5 V, CS 1.5 k + 10 k + 33 nF, CS_DIS 10 k to GND (Table 1), reverse-battery MOSFET on CP |
| Reverse-battery MOSFET      | STD140N6F7        | ecu_st:STD140N6F7 (custom)                | 60 V, 3.8 mΩ, DPAK (G 1, D 2/tab, S 3). Meets Fig. 4 note: BVdss > 20 V, RDS(on) < 1/3 of bridge (18 mΩ) |
| Quad low-side switch        | IPS4260L          | ecu_st:IPS4260L (custom)                  | 8–50 V, 0.5 A/ch, HTSSOP-20. Pinout DS12305 Rev 7 Table 1; wiring Fig. 7 (VZ to supply) |
| NPN / PNP (AO 4–20 mA)      | BD139 / BD140     | Transistor_BJT:BD139 / BD140              | TO-126 |
| Schottky clamp              | BAT54SFILM        | Diode:BAT54S                              | SOT-23, DI/AI clamps |
| Reverse-polarity diode      | STPS3L60U         | Device:D_Schottky                         | 60 V 3 A SMB |
| Input TVS                   | SM15T36A          | Diode:SM15T36A                            | 1500 W, VRM 30.8 V |
| Analog-supply TVS           | SM6T33A           | Diode:SM6T33A                             | 600 W |
| ESD array (14 V lines)      | ESDA14V2SC5       | Power_Protection:ESDA14V2SC5              | AI / AO terminals |
| USB ESD                     | USBLC6-2SC6       | Power_Protection:USBLC6-2SC6              | DS4260 Fig. 13: capacitor on VBUS |
| CAN transceiver             | L9616             | ecu_st:L9616 (custom)                     | AEC-Q100, ISO 11898, ≤ 1 Mbaud, VS 4.5–5.5 V, 80 mA dominant. Pinout DocID7425 Rev 3 Table 2; wiring Fig. 3 |
| EEPROM                      | M24C02-WMN6TP     | Memory_EEPROM:M24C02-WMN                  | Master configuration storage |

Parts that were evaluated and **rejected** (do not re-introduce without updating this file):

* `CLT03-2Q3`: the non-isolated application circuit could not be confirmed from
  the datasheet text. Digital inputs use the discrete stage in §4.4 instead.
* `ST232E` / `ST202E`: 5 V only. Logic is 3.3 V, so ST3232 is used.
* `LM2904`: its input common-mode range does not reach V+, which the high-side
  4–20 mA stage needs. TSB572 is used.

## 3. Repository layout

```
RULES.md                 this file
README.md                overview
docs/                    architecture, pin maps, bus protocol
hardware/
  tools/                 schematic generator (Python, no dependencies)
    sexpr.py             S-expression reader/writer
    kigen.py             schematic generation engine
    boards/*.py          one file per board: parts + nets
    build.py             generates all KiCad projects and firmware pin headers
    fwpins.py            board_pins.h generator (AF numbers from STM32CubeMX DB)
  lib/symbols/           kicad9_cache.kicad_sym + ecu_st.kicad_sym (custom ST parts)
  lib/stm32g47x_af.json  cached GPIO alternate-function table (from CubeMX)
  boards/<code>/         one KiCad 9 project per module (GENERATED)
firmware/
  platform/              linker script, HAL/FreeRTOS config, clocks, faults
  core/                  shared services: params, CAN protocol, Modbus, UART, CLI, supervisor
  boards/<code>/         board.c (application) + board_pins.h (GENERATED)
  lib/                   git submodules: never edit
    stm32g4xx_hal_driver STMicroelectronics/stm32g4xx-hal-driver
    cmsis_device_g4      STMicroelectronics/cmsis-device-g4
    cmsis_core           STMicroelectronics/cmsis-core
    FreeRTOS-Kernel      FreeRTOS/FreeRTOS-Kernel
```

## 4. Hardware design rules

### 4.0 Datasheet connections are mandatory

* Every IC pin must be connected exactly as the ST datasheet's **typical
  application circuit** shows, with the component values given there.
* Deviate only where the datasheet itself offers the alternative (a pin table
  option, a selection table, a reference design table). In that case, cite the
  figure or table next to the connection in the board source.
* "Common practice" or efficiency arguments are never a reason to deviate.
  If the datasheet text and its application figure disagree, follow the figure
  and record the conflict as `TODO(verify)` in `docs/architecture.md`.
* Before adding or changing a part, read its typical application circuit and
  check every pin against it, including EN, bias, mode and exposed-pad pins.
* **Decoupling exception** (decided 2026-12-02): when an IC's datasheet shows no
  supply capacitor at all, fit one 100 nF X7R at each supply pin, rated for that
  rail's maximum voltage. Currently applied to L9616 (VS) and IPS4260L (VCC,
  100 V part). This never overrides capacitors the datasheet does specify.

### 4.1 Schematics are generated

* The KiCad schematics under `hardware/boards/` are **generated** by
  `python hardware/tools/build.py`. Change the board description in
  `hardware/tools/boards/<code>.py`, regenerate, and commit both the source and
  the output. Never hand-edit a generated `.kicad_sch`; it will be overwritten.
  (Layout `.kicad_pcb` files are hand-made and are never overwritten.)
* The generator refuses to build when:
  * an MCU pin is given a function that the KiCad symbol does not list as an
    alternate function for that pin;
  * an MCU pin is used twice;
  * a net has only one connection (unless it is listed as `nc`);
  * a symbol pin is neither connected nor marked no-connect.
* Target **KiCad 9.0** file format. Symbols are copied from the official
  KiCad 9.0.9.1 library tag, so the schematics open without extra libraries.

### 4.2 Net naming

* UPPER_SNAKE_CASE. Power nets: `VIN`, `VIN_PROT`, `+5V`, `+3V3`, `+3V3A`,
  `AVDD` (op-amp supply), `GND`, `AGND`.
* Function first, then index: `AI1_RAW`, `AI1_ADC`, `DO3_OUT`, `RS485_1_DE`.
* A net that crosses sheets becomes a global label; a net that stays inside one
  sheet uses a local label. The generator decides this; do not override it.

### 4.3 Power and protection (every module)

1. Input: polyfuse → series Schottky STPS3L60U (reverse polarity) → SM15T36A
   TVS to GND → bulk capacitor (≥ 47 µF/63 V) → `VIN_PROT`.
2. `VIN_PROT` → L7983PU50R → `+5V` (max 300 mA total) → LD1117S33 → `+3V3`.
3. Analog supply `+3V3A` = `+3V3` through a ferrite bead + 1 µF + 10 nF.
4. Every IC power pin gets a 100 nF X7R within 2 mm in layout; every MCU VDD
   pin gets its own 100 nF, plus 4.7 µF bulk per MCU.
5. Power budget must be updated in `docs/power_budget.md` when loads are added.
   +5 V is limited to 300 mA by the L7983.
6. Voltage ratings: capacitors on `VIN`/`VIN_PROT` ≥ 63 V; on `AVDD` ≥ 50 V.

### 4.4 IO stages

* **Digital input (12/24 V, sinking, "PNP sensor")**: terminal → 10 kΩ 1206
  wetting resistor to GND → 47 kΩ series → node with 10 kΩ to GND, 10 nF to GND
  and BAT54S clamp between GND and +3V3 → MCU pin. Thresholds: ≈ 1.6 V at 9 V in,
  ≈ 2.1 V at 12 V. Firmware applies debounce.
* **Analog input**: terminal → ESDA14V2SC5 → selectable 150 Ω burden
  (jumper, 4–20 mA mode) → 22 kΩ / 10 kΩ divider (0–10 V → 0–3.125 V) →
  1 kΩ + 100 nF RC → BAT54S clamp → TSV912 follower → ADC.
* **Analog output 0–10 V**: DAC → TSB572 non-inverting gain 3.2
  (22 kΩ / 10 kΩ) → 100 Ω series → terminal. Needs VIN ≥ 12 V for full scale.
* **Analog output 4–20 mA (current source)**: two-stage TSB572 + BD139/BD140.
  Iout = Vdac × (R2 / (R1 × R3)) with R1 = 2.49 kΩ, R2 = 1 kΩ, R3 = 49.9 Ω
  → 8.05 mA/V, so 20 mA = 2.48 V DAC.
* **Low-side output**: IPS4260L, RILIM = 60 kΩ (1.0 A), RCoD = 120 kΩ (1 ms),
  2.2 kΩ series resistor on each INx (the INx pin is also an open-drain
  diagnostic, so the MCU reads it back). VZ pins tied to `VIN_PROT`.
* **H-bridge**: VNH5019A-E. Drive INA/INB/PWM from the MCU; EN/DIAG pulled up
  to +3V3 (4.7 kΩ) and read back; CS through 1.5 kΩ to GND with 10 nF → ADC.

### 4.5 Communication

* Each RS-485/RS-422 port on the CCM uses **two STR485**: transceiver T drives
  pair Y/Z (TX), transceiver R listens on pair A/B (RX).
  * RS-422 (4-wire full duplex): T has DE driven by the MCU, R has DE = 0, /RE = 0.
  * RS-485 (2-wire): link Y-A and Z-B on the connector (or with jumpers JP_x),
    and firmware ignores its own echo. The USART uses hardware DE (`USARTx_DE`).
* RS-232 ports use ST3232 with TX, RX, RTS and CTS.
* Every bus pair has a 120 Ω termination on a jumper. No external fail-safe
  bias is fitted: the STR485 receiver is fail-safe for open, idle and shorted
  buses (DS12713). Add bias only if a non-ST transceiver shares the bus.
* STR485 SLR: CCM ports drive SLR from a GPIO.
* MCU UART pins must use the hardware `USARTx_DE` alternate function for RS-485
  driver enable wherever the pin map allows it.

* **CAN** (L9616, DocID7425 Rev 3): Figure 3 wiring, 120 Ω termination on a
  jumper at each bus end, ASC tied to GND (≤ 1 Mbaud), RX1 unconnected.
  * L9616 needs TXO ≥ 0.7 × VS (Table 4), so the FDCAN TX pin runs as
    open-drain with a 2.2 kΩ pull-up to the transceiver's VS. RXO swings to VS.
  * Therefore **every FDCAN RX/TX pin must be 5 V tolerant (FT, FT_a, FT_c,
    FT_f, FT_u)**. PB12/PB13 are TT_a and must never carry CAN.
  * L9616 draws up to 80 mA dominant. Boards with three ports (MCM, CCM) get
    a second L7983PU50R for `+5V_CAN`; single-port boards use `+5V`.
  * ST offers no standalone CAN FD transceiver, so the FDCAN peripherals run
    in classic CAN mode (≤ 1 Mbaud).
  * **System bus port**: CAN1 of every module uses `can_port(..., bus=...)`:
    4-pin connectors `VIN, GND, CAN1_H, CAN1_L`, IN and OUT on slaves (the
    module is powered from `VIN` of the bus), OUT on each MCM segment (CAN1,
    CAN2). Field CAN ports use a 3-pin `H, L, GND` connector. Fit the TERM
    jumper only on the two physical ends of each segment.

### 4.6 MCU pin rules (STM32G474)

* `PG10` = NRST (100 nF to GND, pulled up internally). `PB8` = BOOT0: 10 kΩ to GND.
  Do not use either as GPIO.
* `PA13`/`PA14` = SWD, `PB3` = SWO: reserved on every board.
* `PF0`/`PF1` = 8 MHz HSE crystal. `PC14`/`PC15` reserved for a 32.768 kHz LSE
  (populated on MCM only).
* `PA11`/`PA12` = USB on MCM; elsewhere they are free.
* VREF+ is tied to `+3V3A` (VREFBUF off) unless the board says otherwise.
* Record every board's pin assignment in `docs/pinmap_<code>.md`. The generator
  writes this file; do not edit it by hand.

## 5. Firmware rules

1. Language: C11, built with `arm-none-eabi-gcc` and CMake. No vendor IDE
   project files are committed.
2. **Libraries are git submodules under `firmware/lib/` and are never edited.**
   Update them only with `git submodule update --remote <path>` in a dedicated
   commit that names the new tag. Pin submodules to release tags.
3. HAL: use STM32G4 HAL/LL from `stm32g4xx_hal_driver`.
   `platform/stm32g4xx_hal_conf.h` is generated from the HAL template by
   `firmware/tools/gen_hal_conf.py`; enable a module there, not by hand.
4. RTOS: FreeRTOS kernel, port `portable/GCC/ARM_CM4F`, heap_4.
   `platform/FreeRTOSConfig.h` is shared by all boards. Interrupts that call
   FreeRTOS `FromISR` APIs use priority `ECU_IRQ_PRIO` (6), which is below
   `configMAX_SYSCALL_INTERRUPT_PRIORITY` (5). The HAL timebase is TIM6, because
   FreeRTOS owns SysTick. `stm32g4xx_hal_timebase_tim_template.c` must be
   compiled into each executable, not the library archive: otherwise HAL's weak
   `HAL_InitTick` wins and `HAL_GetTick()` never advances.
5. No dynamic allocation after the scheduler starts. No blocking calls in ISRs.
6. The system bus is CAN (port 0 = CAN1) with the CANopen-style protocol in
   `core/can_proto.h`: heartbeat, TPDO/RPDO process data and expedited SDOs for
   parameters, commands and image access. The MCM is the master (node 127).
   Modbus RTU is used only on the MCM RS-232 service port. `docs/bus_map.md`
   is the single source of truth for CAN ids, SDO objects, registers and
   parameter ids. Any change to an image layout or parameter must update it in
   the same commit.
7. Safety: every output module has a bus-timeout watchdog. If no RPDO or SDO
   request for the node and no master heartbeat (`bus.master`) arrives for
   `bus.timeout_ms` (default 500 ms), all
   outputs go to their safe state (off / 0 V / 4 mA, configurable), and the
   FAULT LED is lit. Output modules also start in the safe state until the first
   master command. The IWDG is on by default (`wdg.enable`) and is refreshed only
   when every registered task has checked in.
8. **Pins come from the schematic.** `firmware/boards/<code>/board_pins.h` is
   generated by `hardware/tools/build.py`. Never hard-code a port, pin or AF
   number in firmware: use the `PIN_<NET>_*` macros. A pin change starts in
   `hardware/tools/boards/<code>.py`.
9. **Configuration is data.** Anything that differs between installations is a
   parameter (`core/param.h`), never a `#define`:
   * Parameter ids are stable: never renumber or reuse an id; retire it instead.
     Common ids 1–99 live in `core/param.c`; board ids are 100 and up.
   * Every parameter has a range, a default and a help text. Use `PF_REBOOT` when
     a change only takes effect after a restart.
   * Board code reads parameters through `param_get()` at use time, so runtime
     changes apply without a restart wherever the hardware allows it.
10. Every board implements the `core/board.h` contract and exposes its I/O only
    through the input/output image. CAN (PDO/SDO), the CLI and Modbus then
    work for it with no extra code.
11. Build all boards (`cmake --build --preset release`) with zero compiler
    warnings before committing firmware changes.

## 6. Workflow rules for AI agents

1. **Never invent pinouts, register addresses or electrical limits.** Take them
   from the KiCad library symbol or from the ST datasheet, and cite the
   datasheet document number (e.g. DS12305) in the symbol or in a comment.
   If a value cannot be confirmed, write `TODO(verify)` and list it in the PR
   description. Do not hide uncertainty.
2. Run `python hardware/tools/build.py` after every hardware change. It must
   finish with no errors before you commit.
3. Then run KiCad's ERC on every changed board:
   `kicad-cli sch erc --severity-all hardware/boards/<code>/<code>.kicad_sch`.
   Zero errors is mandatory. Warnings must be fixed or explained in the PR.
   (If kicad-cli crashes on start-up because the KiCad documents folder is on
   an unavailable cloud drive, set `KICAD_DOCUMENTS_HOME` to a local folder.)
4. If you have a KiCad library checkout, run the build with
   `--footprints <list>` so every footprint name is validated.
5. Keep changes small and focused. One module or one concern per commit.
   Commit messages: `<area>: <imperative summary>`, e.g. `iom: add DI LEDs`.
6. Never commit generated build output (`build/`, `*.bak`, `*-backups/`,
   `fp-info-cache`, `*.lck`).
7. Do not modify files under `firmware/lib/`.
8. Update `docs/` and this file when behaviour, pin maps or the approved-parts
   list change.
