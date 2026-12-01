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
| 5 V | L7983PU50R, 500 kHz, 100 µH, 300 mA max |
| 3.3 V | LD1117S33TR, ferrite-filtered +3V3A for VDDA/VREF+ |
| MCU | STM32G474, 8 MHz HSE, SWD + VCP on STDC14 |
| Bus | STR485, SLR tied high (250 kbps), 120 Ω termination jumper |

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
| **Total (mA)** | | **149** | **191** | **103** | **99** | **99** |

Field loads (IPS4260L outputs, VNH5019A-E bridges, ACM op-amps) are fed from
`VDO`, `VMOT` or `AVDD`, not from +5 V.

## Open items — TODO(verify)

1. ST3232 SO-16 pinout: taken from the ST202E/MAX232 family. Check it against
   the current ST3232 datasheet (the old st.com PDF link returns 404).
2. TSB572 SO-8 pinout: standard dual op-amp pinout. Check it against the datasheet.
3. ACM AOI2: DAC3_CH2 → OPAMP3 follower → PB1 (RM0440 internal routing).
4. DCM: VNH5019A-E reverse-battery MOSFET on CP is not fitted. VMOT needs
   external polarity protection and fusing.
5. IPS4260L footprint: KiCad `EP2.85x4mm` against the package EP of 3.0 × 4.2 mm
   (DS12305 Table 10). Check the land pattern.
6. Crystal load capacitors (12 pF / 6.8 pF) depend on the chosen crystals.
