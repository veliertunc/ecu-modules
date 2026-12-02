/* Common entry point: platform -> parameters -> board -> communication tasks. */
#include <stdarg.h>
#include <stdio.h>

#include "FreeRTOS.h"
#include "board.h"
#include "can_proto.h"
#include "cli.h"
#include "ecu.h"
#include "modbus.h"
#include "param.h"
#include "platform.h"
#include "task.h"

static uart_port_t s_slave_uart;
static mb_slave_t s_slave;
static can_port_t s_can[BOARD_MAX_CAN];
static bool s_can_up[BOARD_MAX_CAN];
static volatile bool s_safe;
static volatile bool s_reboot;
static volatile uint32_t s_alive_mask, s_alive_seen;
static uint8_t s_task_bits;
static volatile uint32_t s_master_ms;
static IWDG_HandleTypeDef s_iwdg;

/* ------------------------------------------------------------------ helpers */
uint8_t ecu_dip_value(void)
{
    uint8_t v = 0;
    for (int i = 0; i < 4; i++) {
        if (board.dip[i].port && HAL_GPIO_ReadPin(board.dip[i].port, board.dip[i].pin) == GPIO_PIN_RESET) {
            v |= (uint8_t)(1U << i);     /* switch ON pulls to GND */
        }
    }
    return v;
}

uint8_t ecu_node_address(void)
{
    int32_t a = param_get(PID_NODE_ADDR);
    if (a > 0) {
        return (uint8_t)a;
    }
    if (board.default_node) {
        return board.default_node;
    }
    uint8_t dip = ecu_dip_value();
    return dip ? dip : 126;           /* unconfigured slave */
}

uint16_t ecu_info_word(uint8_t n)
{
    uint32_t up = platform_millis() / 1000U;
    switch (n) {
    case 0: return board.board_id;
    case 1: return (uint16_t)((ECU_FW_MAJOR << 8) | ECU_FW_MINOR);
    case 2: return ecu_node_address();
    case 3: return (uint16_t)(up >> 16);
    case 4: return (uint16_t)up;
    case 5: return board_faults();
    case 6: return ecu_in_safe_state() ? 1U : 0U;
    default: return (uint16_t)param_count();
    }
}

int ecu_command(uint16_t cmd)
{
    switch (cmd) {
    case 0xA55A: return param_save() ? 0 : -2;
    case 0x5AA5: param_defaults(); return 0;
    case 0xDEAD: ecu_request_reboot(); return 0;
    default: return -1;
    }
}

bool ecu_in_safe_state(void) { return s_safe; }
void ecu_request_reboot(void) { s_reboot = true; }
can_port_t *ecu_can(uint8_t n) { return (n < BOARD_MAX_CAN && s_can_up[n]) ? &s_can[n] : NULL; }
void ecu_note_master_activity(void) { s_master_ms = platform_millis(); }

uint8_t ecu_register_task(void)
{
    taskENTER_CRITICAL();
    uint8_t bit = s_task_bits++;
    s_alive_mask |= 1UL << bit;
    taskEXIT_CRITICAL();
    return bit;
}

void ecu_task_alive(uint8_t bit)
{
    taskENTER_CRITICAL();
    s_alive_seen |= 1UL << bit;
    taskEXIT_CRITICAL();
}

void ecu_printf(void (*print)(const char *), const char *fmt, ...)
{
    char buf[160];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    print(buf);
}

static void led(const board_pin_t *p, bool on)
{
    if (p->port) {
        HAL_GPIO_WritePin(p->port, p->pin, on ? GPIO_PIN_RESET : GPIO_PIN_SET);   /* active low */
    }
}

/* ------------------------------------------------------------------ tasks */
static void slave_task(void *arg)
{
    (void)arg;
    uint8_t bit = ecu_register_task();
    for (;;) {
        mb_slave_poll(&s_slave);
        if (s_slave.last_valid_ms > s_master_ms) {
            s_master_ms = s_slave.last_valid_ms;
        }
        ecu_task_alive(bit);
        vTaskDelay(1);
    }
}

static void supervisor_task(void *arg)
{
    (void)arg;
    bool wdg = param_get(PID_WATCHDOG) != 0;
    if (wdg) {
        /* LSI 32 kHz / 64 / 1000 -> ~2 s timeout */
        s_iwdg.Instance = IWDG;
        s_iwdg.Init.Prescaler = IWDG_PRESCALER_64;
        s_iwdg.Init.Reload = 1000;
        s_iwdg.Init.Window = IWDG_WINDOW_DISABLE;
        wdg = HAL_IWDG_Init(&s_iwdg) == HAL_OK;
    }
    uint32_t tick = 0;
    s_master_ms = platform_millis();
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(50));
        tick++;

        /* bus timeout -> safe state (RULES.md 5.7) */
        uint32_t timeout = (uint32_t)param_get(PID_BUS_TIMEOUT);
        bool lost = board.safe_on_bus_timeout && timeout && (platform_millis() - s_master_ms) > timeout;
        if (lost != s_safe) {
            s_safe = lost;
            board_safe_state(lost);
        }

        /* LEDs: RUN blinks 1 Hz (4 Hz while in safe state), FAULT = any fault or safe state */
        led(&board.led_run, s_safe ? (tick & 1U) : ((tick / 10U) & 1U));
        led(&board.led_fault, s_safe || board_faults() != 0);

        /* watchdog: refresh only when every registered task checked in */
        if (wdg && (s_alive_seen & s_alive_mask) == s_alive_mask) {
            HAL_IWDG_Refresh(&s_iwdg);
            taskENTER_CRITICAL();
            s_alive_seen = 0;
            taskEXIT_CRITICAL();
        }
        if (s_reboot) {
            vTaskDelay(pdMS_TO_TICKS(100));   /* let the SDO / Modbus reply go out */
            platform_reboot();
        }
    }
}

/* ------------------------------------------------------------------ main */
static void pins_init(void)
{
    if (board.led_run.port) platform_pin_out(board.led_run.port, board.led_run.pin, false, true);
    if (board.led_fault.port) platform_pin_out(board.led_fault.port, board.led_fault.pin, false, true);
    for (int i = 0; i < 4; i++) {
        if (board.dip[i].port) {
            platform_pin_in(board.dip[i].port, board.dip[i].pin, GPIO_PULLUP);
        }
    }
}

int main(void)
{
    platform_init();
    pins_init();
    param_init();
    board_init();

    if (board.slave_port.uart) {
        uart_port_open(&s_slave_uart, &board.slave_port, board.slave_port.de.port ? UART_MODE_RS485 : UART_MODE_PLAIN,
                       (uint32_t)param_get(PID_BUS_BAUD), (uint8_t)param_get(PID_BUS_PARITY),
                       (uint8_t)param_get(PID_BUS_STOP), board.slave_half_duplex);
        mb_slave_init(&s_slave, &s_slave_uart, ecu_node_address());
        xTaskCreate(slave_task, "mbslave", 384, NULL, ECU_PRIO_COMM, NULL);
    }
    for (uint8_t n = 0; n < board.can_count; n++) {
        if (param_get(PID_CAN_EN(n))) {
            s_can_up[n] = can_port_open(&s_can[n], &board.can[n], (uint32_t)param_get(PID_CAN_BITRATE(n)));
        }
    }
    can_proto_start();
    cli_start();
    xTaskCreate(board_task, "app", 768, NULL, ECU_PRIO_APP, NULL);
    xTaskCreate(supervisor_task, "super", 256, NULL, ECU_PRIO_SUPERVISOR, NULL);
    vTaskStartScheduler();
    ecu_fatal("scheduler returned");
    return 0;
}
