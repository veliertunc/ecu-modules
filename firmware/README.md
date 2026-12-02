# Firmware

One firmware image per module, built from a common core. Target STM32G474
(Cortex-M4F, 170 MHz from a 24 MHz crystal), C11, `arm-none-eabi-gcc`, CMake,
STM32G4 HAL and FreeRTOS. See RULES.md section 5.

## Build

```sh
git submodule update --init --recursive
cmake --preset release
cmake --build --preset release
```

Output in `build/release/`: `ecu_<board>.elf`, `.hex`, `.bin`, `.map` for
mcm, ccm, acm, dcm and iom. Build a subset with `-DECU_BOARDS="iom;acm"`.
Flash with STM32CubeProgrammer through the STDC14 connector, e.g.
`STM32_Programmer_CLI -c port=SWD -w build/release/ecu_iom.hex -v -rst`.

## Layout

| Path | Contents |
|------|----------|
| `platform/` | linker script, HAL and FreeRTOS configuration, clock tree, faults, syscalls |
| `core/` | services shared by all boards (see below) |
| `boards/<code>/board.c` | the module application: process image, parameters, I/O |
| `boards/<code>/board_pins.h` | **generated** from the schematic by `hardware/tools/build.py` |
| `lib/` | git submodules: HAL, CMSIS device, CMSIS core, FreeRTOS kernel. Never edit. |
| `tools/gen_hal_conf.py` | regenerates `platform/stm32g4xx_hal_conf.h` from the HAL template |

### Core services

| File | Purpose |
|------|---------|
| `main.c` | start-up, task creation, node address, bus-timeout safe state, LEDs, watchdog |
| `param.c`, `cfg_store.c` | configuration parameters, persisted in the last 4 KB of Flash with CRC |
| `uart_port.c` | interrupt UART driver: RS-232, RS-485 (hardware DE, echo suppression), RS-422 |
| `modbus.c` | Modbus RTU register map and slave (MCM RS-232 service port) |
| `can_port.c`, `can_proto.c` | FDCAN driver (classic CAN, L9616) and the system-bus protocol: heartbeat, PDOs, SDO server |
| `cli.c` | text console on the STDC14 VCP |
| `adc_scan.c` | ADC1 scan with circular DMA and 16× oversampling |

## Configuration

Everything that changes between installations is a **parameter**: node
address, bus and CAN settings, I/O modes, scaling and calibration, safe-state
values, routing (CCM) and polling tables (MCM). Parameters are changed from:

* the CLI on the debug VCP (`list`, `get`, `set`, `save`, `defaults`, `reboot`),
* CAN SDO over the system bus: object `0x2000 + id` (int32), `0x2F00 = 0xA55A`
  to save (any CANopen tool, or `sdo` on the MCM CLI to read),
* on the MCM also Modbus holding registers `0x1000 + 2·id` on the RS-232 service port.

The system bus is CAN1 on every module. The MCM (node 127) collects slave input
images from their TPDOs (or by SDO), and sends output words as RPDOs, as set by
its `pollN.*` and `writeN.*` parameters.

Only non-default values are stored, keyed by parameter id. A firmware update
keeps existing settings, and new parameters start at their defaults. The full
CAN, SDO, register and parameter map is in [docs/bus_map.md](../docs/bus_map.md).

## Pin maps

`boards/<code>/board_pins.h` is generated from the KiCad generator's MCU pin
assignment. GPIO alternate-function numbers come from ST's STM32CubeMX database
(cached in `hardware/lib/stm32g47x_af.json`). Change pins only in
`hardware/tools/boards/<code>.py`, then run `python hardware/tools/build.py`.
