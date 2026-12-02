# System architecture

```
                 9-30 V
                   |
            +------+------+  BUS1 (RS-485, Modbus-RTU)   +-----+   +-----+   +-----+
 PC/HMI --- |     MCM     |=============================| ACM |===| IOM |===| ... |
 RS-232/USB | STM32G474VE |                             +-----+   +-----+   +-----+
            |             |  BUS2 (RS-485, Modbus-RTU)   +-----+   +-----+
            +-------------+=============================| DCM |===| CCM |--- RS-232 x2
                                                        +-----+   +-----+--- RS-485/422 x2
```

* Bus cable: 4 wires `VIN, GND, BUS_A, BUS_B`. Every slave has an IN and an OUT
  connector, so modules daisy-chain. Fit the TERM jumper on the last module of
  each segment (the MCM end is terminated by its own jumper).
* Node address: 4-position DIP switch on each slave (0 = unconfigured).
* The MCM passes its `VIN` to both bus connectors. Size the upstream fuse and the
  cable for the whole segment.

## Common circuits (every board)

| Block | Parts |
|-------|-------|
| Input protection | Polyfuse, SM15T36A TVS, STPS3L60U reverse-polarity Schottky |
| 5 V | L7983PU50R per DS13354 Fig. 1 (VBIAS = GND, EN = VIN), 500 kHz, 100 µH, 300 mA max |
| 3.3 V | LD1117S33TR, ferrite-filtered +3V3A for VDDA/VREF+ |
| MCU | STM32G474 per AN5093 Fig. 8, 24 MHz HSE, SWD + VCP on STDC14 |
| Bus | STR485, SLR tied high (250 kbps), 120 Ω termination jumper |
| CAN | L9616 per DocID7425 Fig. 3, 120 Ω termination jumper, FDCAN TX open-drain + 2.2 kΩ to 5 V. MCM/CCM: 3 ports on a dedicated +5V_CAN L7983 |

## Power budget (+5 V rail, L7983 limit 300 mA)

The LDO passes its load current straight through, so the +3V3 load equals the
+5 V load. Values are typical worst-case estimates.

| Load | mA | MCM | CCM | ACM | DCM | IOM |
|------|---:|:---:|:---:|:---:|:---:|:---:|
| STM32G474 at 170 MHz | 50 | 1 | 1 | 1 | 1 | 1 |
| STR485 driving 54 Ω | 40 | 2 | 3 | 1 | 1 | 1 |
| ST3232 with 2 loaded drivers | 6 | 1 | 2 | – | – | – |
| LED | 2 | 4 | 2 | 2 | 2 | 2 |
| TSV912 (dual) | 1 | – | – | 4 | – | – |
| EEPROM, misc. | 5 | 1 | 1 | 1 | 1 | 1 |
| L9616 dominant (on +5V) | 80 | – | – | 1 | 1 | 1 |
| VNH5019A-E DIAG pull-ups | 6 | – | – | – | 1 | – |
| **Total +5V (mA)** | | **149** | **191** | **183** | **185** | **179** |
| L9616 dominant on separate +5V_CAN (mA) | 80 | 3 → **240** | 3 → **240** | – | – | – |

Field loads (IPS4260L outputs, VNH5019A-E bridges, ACM op-amps) are fed from
`VDO`, `VMOT` or `AVDD`, not from +5 V.

## Open items — TODO(verify)

See [datasheet_audit.md](datasheet_audit.md) for the full per-IC audit against ST
application circuits. Remaining items:

1. DCM current sense: with RCS = 1.5 kΩ (VNH5019A-E Fig. 4) and K ≈ 7000, V_CS reaches
   3.3 V at about 15 A and up to 4.3 V at 20 A. The 10 kΩ series resistor limits the
   injected current into PA2/PA3, but readings above ~15 A saturate. Firmware trips at
   `hbN.ilimit_ma` (default 10 A). Check the injection limits, or lower RCS, for higher currents.
2. IPS4260L footprint: KiCad `EP2.85x4mm` against the package EP of 3.0 × 4.2 mm
   (DS12305 Table 10). Check the land pattern.
3. VNH5019A-E blocking capacitor (470 µF per bridge) is sized for about 10 A.
4. HSE crystal: 24 MHz with 20 pF per AN5093 Fig. 8; confirm against the
   chosen crystal's load capacitance. LSE 6.8 pF per the same figure.
