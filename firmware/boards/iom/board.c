/* IOM - IO Module: 16 digital inputs, 8 low-side outputs (2x IPS4260L), 1x CAN.
 *
 * Input image                         Output image
 *   [0]     DI state, bit n = DIn+1     [0] DO command, bit n = DOn+1
 *   [1]     DO state actually driven    [1] DI counter reset mask (self clearing)
 *   [2]     status: b0 DOA open load, b1 DOA fault, b2 DOB open load, b3 DOB fault, b4 safe state
 *   [3..18] DI1..DI16 edge counters (16 bit, wrap)
 */
#include <string.h>

#include "board_util.h"
#include "ecu.h"
#include "platform.h"

enum {
    PID_DI_DEBOUNCE = 100,   /* ms */
    PID_DI_INVERT = 101,     /* bit mask */
    PID_DI_COUNT_EDGE = 102, /* 0 rising, 1 falling, 2 both */
    PID_DO_SAFE = 103,       /* DO pattern in safe state */
    PID_DO_ENABLE = 104,     /* outputs that may be switched */
};

static const param_desc_t s_params[] = {
    {PID_DI_DEBOUNCE, "di.debounce_ms", 10, 0, 1000, PF_RW, 0, "input debounce time"},
    {PID_DI_INVERT, "di.invert", 0, 0, 0xFFFF, PF_RW, 0, "bit mask: invert input"},
    {PID_DI_COUNT_EDGE, "di.count_edge", 0, 0, 2, PF_RW, 0, "counter edge: 0 rising, 1 falling, 2 both"},
    {PID_DO_SAFE, "do.safe", 0, 0, 0xFF, PF_RW, 0, "outputs ON in safe state (bus timeout)"},
    {PID_DO_ENABLE, "do.enable", 0xFF, 0, 0xFF, PF_RW, 0, "bit mask: output may be switched"},
};

#define IN_WORDS 19
#define OUT_WORDS 2
static volatile uint16_t s_in[IN_WORDS];
static volatile uint16_t s_out[OUT_WORDS];

static const char *const s_in_names[IN_WORDS] = {
    "di", "do_state", "status", "cnt1", "cnt2", "cnt3", "cnt4", "cnt5", "cnt6", "cnt7", "cnt8",
    "cnt9", "cnt10", "cnt11", "cnt12", "cnt13", "cnt14", "cnt15", "cnt16"};
static const char *const s_out_names[OUT_WORDS] = {"do", "cnt_reset"};

const board_desc_t board = {
    .code = "IOM",
    .name = "IO Module",
    .board_id = 5,
    .params = s_params,
    .param_count = ECU_ARRAY_SIZE(s_params),
    .in_img = s_in,
    .in_words = IN_WORDS,
    .out_img = s_out,
    .out_words = OUT_WORDS,
    .in_names = s_in_names,
    .out_names = s_out_names,
    .slave_port = {USART1, BPIN_AF(BUS_TX), BPIN_AF(BUS_RX), BPIN_AF(BUS_DE)},
    .slave_half_duplex = true,
    .cli_port = {NULL, BPIN_NONE, BPIN_NONE, BPIN_NONE},   /* VCP not routed on the IOM */
    .can_count = 1,
    .can = {{FDCAN3, BPIN_AF(CAN1_TXD), BPIN_AF(CAN1_RXD)}},
    .led_run = BPIN(LED_RUN),
    .led_fault = BPIN(LED_FAULT),
    .dip = {BPIN(ADDR0), BPIN(ADDR1), BPIN(ADDR2), BPIN(ADDR3)},
    .safe_on_bus_timeout = true,
};

static const board_pin_t s_di[16] = {
    BPIN(DI1_MCU), BPIN(DI2_MCU), BPIN(DI3_MCU), BPIN(DI4_MCU), BPIN(DI5_MCU), BPIN(DI6_MCU),
    BPIN(DI7_MCU), BPIN(DI8_MCU), BPIN(DI9_MCU), BPIN(DI10_MCU), BPIN(DI11_MCU), BPIN(DI12_MCU),
    BPIN(DI13_MCU), BPIN(DI14_MCU), BPIN(DI15_MCU), BPIN(DI16_MCU)};
static const board_pin_t s_do[8] = {
    BPIN(DO1_CTL), BPIN(DO2_CTL), BPIN(DO3_CTL), BPIN(DO4_CTL),
    BPIN(DO5_CTL), BPIN(DO6_CTL), BPIN(DO7_CTL), BPIN(DO8_CTL)};
static const board_pin_t s_diag[4] = {BPIN(DOA_OL), BPIN(DOA_FLT), BPIN(DOB_OL), BPIN(DOB_FLT)};

static volatile bool s_safe;

static void apply_outputs(void)
{
    uint16_t want = s_safe ? (uint16_t)param_get(PID_DO_SAFE) : s_out[0];
    want &= (uint16_t)param_get(PID_DO_ENABLE);
    for (int i = 0; i < 8; i++) {
        bpin_write(&s_do[i], (want >> i) & 1U);   /* IPS4260L INx high = output ON */
    }
    s_in[1] = want & 0xFFU;
}

void board_init(void)
{
    for (int i = 0; i < 16; i++) {
        platform_pin_in(s_di[i].port, s_di[i].pin, GPIO_NOPULL);    /* external divider */
    }
    for (int i = 0; i < 8; i++) {
        platform_pin_out(s_do[i].port, s_do[i].pin, false, false);
    }
    for (int i = 0; i < 4; i++) {
        platform_pin_in(s_diag[i].port, s_diag[i].pin, GPIO_NOPULL); /* open drain, 10k pull-up */
    }
}

void board_safe_state(bool on)
{
    s_safe = on;
    apply_outputs();
}

void board_outputs_changed(void) { apply_outputs(); }
void board_param_changed(uint16_t id) { (void)id; apply_outputs(); }
bool board_cli(int argc, char **argv, void (*print)(const char *)) { (void)argc; (void)argv; (void)print; return false; }

uint16_t board_faults(void)
{
    return s_in[2] & 0x0FU;
}

void board_task(void *arg)
{
    (void)arg;
    uint8_t bit = ecu_register_task();
    uint16_t stable = 0, last_raw = 0;
    uint16_t since[16] = {0};
    TickType_t wake = xTaskGetTickCount();
    apply_outputs();
    for (;;) {
        vTaskDelayUntil(&wake, 1);    /* 1 ms scan */

        uint16_t raw = 0;
        for (int i = 0; i < 16; i++) {
            if (bpin_read(&s_di[i])) {
                raw |= (uint16_t)(1U << i);
            }
        }
        raw ^= (uint16_t)param_get(PID_DI_INVERT);
        uint16_t deb = (uint16_t)param_get(PID_DI_DEBOUNCE);
        uint8_t edge = (uint8_t)param_get(PID_DI_COUNT_EDGE);
        uint16_t prev = stable;
        for (int i = 0; i < 16; i++) {
            uint16_t m = (uint16_t)(1U << i);
            if ((raw ^ last_raw) & m) {
                since[i] = 0;
            } else if (since[i] < 0xFFFF) {
                since[i]++;
            }
            if (since[i] >= deb && ((raw ^ stable) & m)) {
                stable ^= m;
            }
        }
        last_raw = raw;
        uint16_t rise = (uint16_t)(stable & ~prev), fall = (uint16_t)(~stable & prev);
        uint16_t counted = edge == 0 ? rise : edge == 1 ? fall : (uint16_t)(rise | fall);
        uint16_t reset = s_out[1];
        s_out[1] = 0;
        for (int i = 0; i < 16; i++) {
            if (reset & (1U << i)) {
                s_in[3 + i] = 0;
            }
            if (counted & (1U << i)) {
                s_in[3 + i]++;
            }
        }
        s_in[0] = stable;

        /* IPS4260L OL / FLT are active-low open-drain outputs (DS12305 section 2.6/2.7) */
        uint16_t st = 0;
        for (int i = 0; i < 4; i++) {
            if (!bpin_read(&s_diag[i])) {
                st |= (uint16_t)(1U << i);
            }
        }
        if (s_safe) {
            st |= 1U << 4;
        }
        s_in[2] = st;
        ecu_task_alive(bit);
    }
}
