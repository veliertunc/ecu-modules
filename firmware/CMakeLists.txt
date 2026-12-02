# ecu_modules firmware: one image per module.
#
#   cmake --preset release && cmake --build --preset release
# builds build/release/ecu_<board>.elf/.hex/.bin for every board in ECU_BOARDS.
cmake_minimum_required(VERSION 3.22)

project(ecu_modules C ASM)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS ON)

set(ECU_BOARDS "mcm;ccm;acm;dcm;iom" CACHE STRING "Boards to build")

set(LIB ${CMAKE_CURRENT_SOURCE_DIR}/lib)
set(HAL ${LIB}/stm32g4xx_hal_driver)
set(RTOS ${LIB}/FreeRTOS-Kernel)

if(NOT EXISTS ${HAL}/Inc/stm32g4xx_hal.h)
    message(FATAL_ERROR "Submodules missing: run 'git submodule update --init --recursive'")
endif()

set(COMMON_DEFS STM32G474xx USE_HAL_DRIVER HSE_VALUE=24000000UL)
set(COMMON_INCS
    ${CMAKE_CURRENT_SOURCE_DIR}/platform
    ${CMAKE_CURRENT_SOURCE_DIR}/core
    ${HAL}/Inc
    ${LIB}/cmsis_device_g4/Include
    ${LIB}/cmsis_core/CMSIS/Core/Include
    ${RTOS}/include
    ${RTOS}/portable/GCC/ARM_CM4F)

# ------------------------------------------------------------------ libraries (shared by all boards)
set(HAL_MODULES hal hal_cortex hal_rcc hal_rcc_ex hal_pwr hal_pwr_ex hal_gpio hal_dma hal_dma_ex hal_exti
    hal_flash hal_flash_ex hal_flash_ramfunc hal_uart hal_uart_ex hal_fdcan hal_adc hal_adc_ex
    hal_dac hal_dac_ex hal_opamp hal_opamp_ex hal_tim hal_tim_ex hal_iwdg hal_i2c hal_i2c_ex)
set(HAL_SRCS)
foreach(m ${HAL_MODULES})
    list(APPEND HAL_SRCS ${HAL}/Src/stm32g4xx_${m}.c)
endforeach()

add_library(ecu_libs STATIC
    ${HAL_SRCS}
    ${LIB}/cmsis_device_g4/Source/Templates/system_stm32g4xx.c
    ${RTOS}/tasks.c ${RTOS}/queue.c ${RTOS}/list.c ${RTOS}/event_groups.c ${RTOS}/stream_buffer.c
    ${RTOS}/portable/GCC/ARM_CM4F/port.c
    ${RTOS}/portable/MemMang/heap_4.c)
target_compile_definitions(ecu_libs PUBLIC ${COMMON_DEFS})
target_include_directories(ecu_libs PUBLIC ${COMMON_INCS})
target_compile_options(ecu_libs PRIVATE -Os -g -w)

# ------------------------------------------------------------------ one image per board
set(CORE_SRCS
    platform/platform.c platform/syscalls.c
    core/main.c core/param.c core/cfg_store.c core/crc.c core/uart_port.c core/modbus.c
    core/can_port.c core/can_proto.c core/cli.c core/adc_scan.c)

set(LDSCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/platform/STM32G474xE_FLASH.ld)

foreach(b ${ECU_BOARDS})
    string(TOUPPER ${b} B)
    set(t ecu_${b})
    file(GLOB BOARD_SRCS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/boards/${b}/*.c)
    # The TIM6 timebase must be linked as an object, not from the archive: HAL's weak
    # HAL_InitTick would otherwise satisfy the reference and SysTick (owned by FreeRTOS)
    # would be used as the HAL tick.
    add_executable(${t}
        ${LIB}/cmsis_device_g4/Source/Templates/gcc/startup_stm32g474xx.s
        ${HAL}/Src/stm32g4xx_hal_timebase_tim_template.c
        ${CORE_SRCS} ${BOARD_SRCS})
    target_compile_definitions(${t} PRIVATE BOARD_${B}=1)
    target_include_directories(${t} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/boards/${b})
    target_compile_options(${t} PRIVATE -Os -g3 -Wall -Wextra -Wshadow -Wno-unused-parameter
        $<$<COMPILE_LANGUAGE:C>:-Wstrict-prototypes>)
    target_link_libraries(${t} PRIVATE ecu_libs)
    target_link_options(${t} PRIVATE -T${LDSCRIPT} -Wl,-Map=${t}.map)
    set_target_properties(${t} PROPERTIES LINK_DEPENDS ${LDSCRIPT} SUFFIX ".elf")
    set_source_files_properties(${HAL}/Src/stm32g4xx_hal_timebase_tim_template.c PROPERTIES COMPILE_OPTIONS "-w")
    add_custom_command(TARGET ${t} POST_BUILD
        COMMAND ${CMAKE_OBJCOPY} -O ihex $<TARGET_FILE:${t}> ${t}.hex
        COMMAND ${CMAKE_OBJCOPY} -O binary $<TARGET_FILE:${t}> ${t}.bin
        COMMAND ${CMAKE_SIZE} $<TARGET_FILE:${t}>
        VERBATIM)
endforeach()
