# ecu_modules

Modular control units for industrial (24 V) and automotive (12/24 V) use, built
only from STMicroelectronics ICs. Read [RULES.md](RULES.md) before changing anything.

| Module | Project | Function |
|--------|---------|----------|
| MCM — Master Controller | [hardware/boards/mcm](hardware/boards/mcm) | STM32G474VET6, CAN system bus master (2 segments) + field CAN, RS-232 service, USB |
| CCM — Communication | [hardware/boards/ccm](hardware/boards/ccm) | 2× RS-232, 2× RS-485/RS-422, 3× CAN (CAN1 = system bus), gateway |
| ACM — Analog Control | [hardware/boards/acm](hardware/boards/acm) | 8× AI, 2× AO 0–10 V, 2× AO 4–20 mA, 1× CAN |
| DCM — Digital Control | [hardware/boards/dcm](hardware/boards/dcm) | 2× H-bridge, 2× encoder, 4× DO, 1× CAN |
| IOM — IO | [hardware/boards/iom](hardware/boards/iom) | 16× DI, 8× DO, 1× CAN |

See [docs/architecture.md](docs/architecture.md) for the system view and
`docs/pinmap_<code>.md` for each MCU pin map.

## Getting started

```sh
git clone --recurse-submodules <repo-url>
# or, in an existing clone:
git submodule update --init --recursive
```

### Hardware

The KiCad 9 schematics are generated from Python board descriptions:

```sh
python hardware/tools/build.py            # regenerate all boards
python hardware/tools/build.py iom acm    # selected boards
```

Open `hardware/boards/<code>/<code>.kicad_pro` in KiCad 9 or newer. Each project
also gets `<code>_bom.csv` and `<code>_netlist.txt`.

### Firmware libraries (git submodules)

| Path | Upstream |
|------|----------|
| `firmware/lib/stm32g4xx_hal_driver` | STMicroelectronics/stm32g4xx-hal-driver |
| `firmware/lib/cmsis_device_g4` | STMicroelectronics/cmsis-device-g4 |
| `firmware/lib/cmsis_core` | STMicroelectronics/cmsis-core |
| `firmware/lib/FreeRTOS-Kernel` | FreeRTOS/FreeRTOS-Kernel |
