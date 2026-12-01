# Firmware

Target: STM32G474 (Cortex-M4F), C11, `arm-none-eabi-gcc`, CMake. See RULES.md section 5.

`lib/` holds the third-party libraries as git submodules. Never edit them.

| Submodule | Contents | Used for |
|-----------|----------|----------|
| `lib/stm32g4xx_hal_driver` | STM32G4 HAL + LL drivers | peripherals |
| `lib/cmsis_device_g4` | `stm32g474xx.h`, startup files, `system_stm32g4xx.c` | device support |
| `lib/cmsis_core` | CMSIS-Core (Cortex-M) headers | core support |
| `lib/FreeRTOS-Kernel` | FreeRTOS kernel, port `portable/GCC/ARM_CM4F`, heap_4 | RTOS |

Applications (one per module: `app/mcm`, `app/ccm`, ...) will provide their own
`stm32g4xx_hal_conf.h` and `FreeRTOSConfig.h`.
