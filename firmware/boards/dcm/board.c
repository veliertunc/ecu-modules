/* DCM - Digital Control Module: 2x VNH5019A-E H-bridge, 2x quadrature encoder,
 * 4x low-side output (IPS4260L), 1x CAN.
 *
 * Input image                                  Output image
 *   [0] ENC1 position low   [1] high            [0] DO command, bit n = DOn+1 (coils)
 *   [2] ENC2 position low   [3] high            [1] HB1 duty, permille, signed (-1000..1000)
 *   [4] ENC1 speed, counts/s (int16, clipped)   [2] HB2 duty, permille, signed
 *   [5] ENC2 speed                               [3] command: b0 HB1 brake, b1 HB2 brake,
 *   [6] HB1 current mA   [7] HB2 current mA            b7 clear trips (self clearing)
 *   [8] HB1 applied duty [9] HB2 applied duty
 *   [10] status: b0..b3 DIAG HB1A/HB1B/HB2A/HB2B low (fault), b4/b5 HB1/HB2 overcurrent trip,
 *        b6 DO open load, b7 DO fault, b8 safe state
 *   [11] DO state
 *
 * VNH5019A-E (DocID15701): INA=1/INB=0 forward, INA=0/INB=1 reverse; PWM low turns
 * both low sides off (coast with INA=INB=0); INA=INB=0 with PWM high brakes to GND.
 * Current sense: I = V_CS / R_CS * K (K typ. 7000, Table "K0..K3"). PWM <= 20 kHz. */
#include <stdlib.h>
#include <string.h>

#include "adc_scan.h"
#include "board_util.h"
#include "ecu.h"
#include "platform.h"

enum {
    PID_PWM_HZ = 100,
    PID_RAMP = 101,          /* permille per second, 0 = immediate */
    PID_ILIM1 = 102,         /* mA, 0 = no trip */
    PID_ILIM2 = 103,
    PID_CS_K = 104,
    PID_CS_R = 105,          /* ohm */
    PID_SAFE_MODE = 106,     /* 0 coast, 1 brake */
    PID_ENC1_INV = 107,
    PID_ENC2_INV = 108,
    PID_DO_SAFE = 109,
    PID_TRIP_MS = 110,
};

static const param_desc_t s_params[] = {
    {PID_PWM_HZ, "hb.pwm_hz", 20000, 1000, 20000, PF_REBOOT, 0, "PWM frequency (VNH5019A-E max 20 kHz)"},
    {PID_RAMP, "hb.ramp", 2000, 0, 100000, PF_RW, 0, "duty ramp, permille per second, 0 = step"},
    {PID_ILIM1, "hb1.ilimit_ma", 10000, 0, 30000, PF_RW, 0, "over-current trip, 0 = off"},
    {PID_ILIM2, "hb2.ilimit_ma", 10000, 0, 30000, PF_RW, 0, "over-current trip, 0 = off"},
    {PID_CS_K, "hb.cs_ratio", 7000, 4000, 11000, PF_RW, 0, "IOUT/ISENSE (datasheet K, typ 7000)"},
    {PID_CS_R, "hb.cs_res", 1500, 100, 10000, PF_RW, 0, "current-sense resistor, ohm"},
    {PID_SAFE_MODE, "hb.safe_mode", 0, 0, 1, PF_RW, 0, "safe state: 0 coast, 1 brake"},
    {PID_ENC1_INV, "enc1.invert", 0, 0, 1, PF_RW, 0, "reverse count direction"},
    {PID_ENC2_INV, "enc2.invert", 0, 0, 1, PF_RW, 0, "reverse count direction"},
    {PID_DO_SAFE, "do.safe", 0, 0, 0x0F, PF_RW, 0, "outputs ON in safe state"},
    {PID_TRIP_MS, "hb.trip_ms", 50, 1, 5000, PF_RW, 0, "over-current duration before trip"},
};

#define IN_WORDS 12
#define OUT_WORDS 4
static volatile uint16_t s_in[IN_WORDS];
static volatile uint16_t s_out[OUT_WORDS];
static const char *const s_in_names[IN_WORDS] = {"enc1_lo", "enc1_hi", "enc2_lo", "enc2_hi", "enc1_cps",
                                                 "enc2_cps", "hb1_ma", "hb2_ma", "hb1_duty", "hb2_duty",
                                                 "status", "do_state"};
static const char *const s_out_names[OUT_WORDS] = {"do", "hb1_duty", "hb2_duty", "command"};

const board_desc_t board = {
    .code = "DCM",
    .name = "Digital Control Module",
    .board_id = 4,
    .params = s_params,
    .param_count = ECU_ARRAY_SIZE(s_params),
    .in_img = s_in,
    .in_words = IN_WORDS,
    .out_img = s_out,
    .out_words = OUT_WORDS,
    .in_names = s_in_names,
    .out_names = s_out_names,
    .slave_port = {NULL, BPIN_NONE, BPIN_NONE, BPIN_NONE},   /* system bus is CAN1 */
    .slave_half_duplex = false,
    .cli_port = {USART3, BPIN_AF(VCP_TX), BPIN_AF(VCP_RX), BPIN_NONE},
    .can_count = 1,
    .can = {{FDCAN2, BPIN_AF(CAN1_TXD), BPIN_AF(CAN1_RXD)}},
    .led_run = BPIN(LED_RUN),
    .led_fault = BPIN(LED_FAULT),
    .dip = {BPIN(ADDR0), BPIN(ADDR1), BPIN(ADDR2), BPIN(ADDR3)},
    .safe_on_bus_timeout = true,
};

typedef struct {
    board_pin_t ina, inb, diag_a, diag_b;
    uint32_t tim_channel;
    int32_t duty;       /* applied, permille */
    bool tripped;
    uint32_t over_ms;
} bridge_t;

static bridge_t s_hb[2] = {
    {BPIN(HB1_INA), BPIN(HB1_INB), BPIN(HB1_DIAGA), BPIN(HB1_DIAGB), TIM_CHANNEL_1, 0, false, 0},
    {BPIN(HB2_INA), BPIN(HB2_INB), BPIN(HB2_DIAGA), BPIN(HB2_DIAGB), TIM_CHANNEL_2, 0, false, 0},
};
static const board_pin_t s_do[4] = {BPIN(DO1_CTL), BPIN(DO2_CTL), BPIN(DO3_CTL), BPIN(DO4_CTL)};
static const board_pin_t s_do_ol = BPIN(DO_OL), s_do_flt = BPIN(DO_FLT);
static const uint32_t s_cs_chan[2] = {PIN_HB1_CS_ADC_CHANNEL, PIN_HB2_CS_ADC_CHANNEL};

static TIM_HandleTypeDef s_pwm, s_enc1, s_enc2;
static volatile uint16_t s_cs_raw[2];
static volatile bool s_safe;
static bool s_hw_ok = true;

/* ------------------------------------------------------------------ hardware */
static bool pwm_init(void)
{
    uint32_t hz = (uint32_t)param_get(PID_PWM_HZ);
    uint32_t ticks = PLATFORM_SYSCLK_HZ / hz;            /* TIM1 clock = 170 MHz */
    uint32_t psc = ticks / 65536U;
    __HAL_RCC_TIM1_CLK_ENABLE();
    platform_pin_af(PIN_HB1_PWM_PORT, PIN_HB1_PWM_PIN, PIN_HB1_PWM_AF, GPIO_MODE_AF_PP, GPIO_PULLDOWN);
    platform_pin_af(PIN_HB2_PWM_PORT, PIN_HB2_PWM_PIN, PIN_HB2_PWM_AF, GPIO_MODE_AF_PP, GPIO_PULLDOWN);
    s_pwm.Instance = TIM1;
    s_pwm.Init.Prescaler = psc;
    s_pwm.Init.CounterMode = TIM_COUNTERMODE_UP;
    s_pwm.Init.Period = ticks / (psc + 1U) - 1U;
    s_pwm.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
    s_pwm.Init.RepetitionCounter = 0;
    s_pwm.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_ENABLE;
    if (HAL_TIM_PWM_Init(&s_pwm) != HAL_OK) {
        return false;
    }
    TIM_OC_InitTypeDef oc = {0};
    oc.OCMode = TIM_OCMODE_PWM1;
    oc.Pulse = 0;
    oc.OCPolarity = TIM_OCPOLARITY_HIGH;
    oc.OCNPolarity = TIM_OCNPOLARITY_HIGH;
    oc.OCFastMode = TIM_OCFAST_DISABLE;
    oc.OCIdleState = TIM_OCIDLESTATE_RESET;
    oc.OCNIdleState = TIM_OCNIDLESTATE_RESET;
    for (int i = 0; i < 2; i++) {
        if (HAL_TIM_PWM_ConfigChannel(&s_pwm, &oc, s_hb[i].tim_channel) != HAL_OK ||
            HAL_TIM_PWM_Start(&s_pwm, s_hb[i].tim_channel) != HAL_OK) {
            return false;
        }
    }
    return true;
}

static bool encoder_init(TIM_HandleTypeDef *h, TIM_TypeDef *inst, bool invert)
{
    TIM_Encoder_InitTypeDef e = {0};
    h->Instance = inst;
    h->Init.Prescaler = 0;
    h->Init.CounterMode = TIM_COUNTERMODE_UP;
    h->Init.Period = inst == TIM2 ? 0xFFFFFFFFUL : 0xFFFFU;
    h->Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
    h->Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
    e.EncoderMode = TIM_ENCODERMODE_TI12;           /* x4 decoding */
    e.IC1Polarity = invert ? TIM_ICPOLARITY_FALLING : TIM_ICPOLARITY_RISING;
    e.IC1Selection = TIM_ICSELECTION_DIRECTTI;
    e.IC1Prescaler = TIM_ICPSC_DIV1;
    e.IC1Filter = 6;
    e.IC2Polarity = TIM_ICPOLARITY_RISING;
    e.IC2Selection = TIM_ICSELECTION_DIRECTTI;
    e.IC2Prescaler = TIM_ICPSC_DIV1;
    e.IC2Filter = 6;
    return HAL_TIM_Encoder_Init(h, &e) == HAL_OK && HAL_TIM_Encoder_Start(h, TIM_CHANNEL_ALL) == HAL_OK;
}

static void bridge_drive(bridge_t *b, int32_t duty, bool brake)
{
    uint32_t arr = __HAL_TIM_GET_AUTORELOAD(&s_pwm) + 1U;
    if (duty > 0) {
        bpin_write(&b->ina, true);
        bpin_write(&b->inb, false);
    } else if (duty < 0) {
        bpin_write(&b->ina, false);
        bpin_write(&b->inb, true);
    } else {
        bpin_write(&b->ina, false);
        bpin_write(&b->inb, false);
    }
    uint32_t mag = (uint32_t)(duty < 0 ? -duty : duty);
    if (duty == 0 && brake) {
        mag = 1000;          /* both low sides on: brake to GND */
    }
    __HAL_TIM_SET_COMPARE(&s_pwm, b->tim_channel, arr * mag / 1000U);
}

static void apply_do(void)
{
    uint16_t want = (s_safe ? (uint16_t)param_get(PID_DO_SAFE) : s_out[0]) & 0x0FU;
    for (int i = 0; i < 4; i++) {
        bpin_write(&s_do[i], (want >> i) & 1U);
    }
    s_in[11] = want;
}

/* ------------------------------------------------------------------ board API */
void board_init(void)
{
    for (int i = 0; i < 2; i++) {
        platform_pin_out(s_hb[i].ina.port, s_hb[i].ina.pin, false, false);
        platform_pin_out(s_hb[i].inb.port, s_hb[i].inb.pin, false, false);
        /* EN/DIAG: open drain on the VNH side, 3.3k pull-up to +5 V, 1k series (FT pins) */
        platform_pin_in(s_hb[i].diag_a.port, s_hb[i].diag_a.pin, GPIO_NOPULL);
        platform_pin_in(s_hb[i].diag_b.port, s_hb[i].diag_b.pin, GPIO_NOPULL);
    }
    for (int i = 0; i < 4; i++) {
        platform_pin_out(s_do[i].port, s_do[i].pin, false, false);
    }
    platform_pin_in(s_do_ol.port, s_do_ol.pin, GPIO_NOPULL);
    platform_pin_in(s_do_flt.port, s_do_flt.pin, GPIO_NOPULL);
    platform_pin_analog(PIN_HB1_CS_PORT, PIN_HB1_CS_PIN);
    platform_pin_analog(PIN_HB2_CS_PORT, PIN_HB2_CS_PIN);
    platform_pin_af(PIN_ENC1_A_MCU_PORT, PIN_ENC1_A_MCU_PIN, PIN_ENC1_A_MCU_AF, GPIO_MODE_AF_PP, GPIO_NOPULL);
    platform_pin_af(PIN_ENC1_B_MCU_PORT, PIN_ENC1_B_MCU_PIN, PIN_ENC1_B_MCU_AF, GPIO_MODE_AF_PP, GPIO_NOPULL);
    platform_pin_af(PIN_ENC2_A_MCU_PORT, PIN_ENC2_A_MCU_PIN, PIN_ENC2_A_MCU_AF, GPIO_MODE_AF_PP, GPIO_NOPULL);
    platform_pin_af(PIN_ENC2_B_MCU_PORT, PIN_ENC2_B_MCU_PIN, PIN_ENC2_B_MCU_AF, GPIO_MODE_AF_PP, GPIO_NOPULL);

    __HAL_RCC_TIM2_CLK_ENABLE();
    __HAL_RCC_TIM3_CLK_ENABLE();
    s_hw_ok &= pwm_init();
    s_hw_ok &= encoder_init(&s_enc1, TIM2, param_get(PID_ENC1_INV) != 0);
    s_hw_ok &= encoder_init(&s_enc2, TIM3, param_get(PID_ENC2_INV) != 0);
    s_hw_ok &= adc_scan_start(s_cs_chan, 2, s_cs_raw);
    s_safe = true;           /* bridges off until the first master command */
    apply_do();
}

void board_safe_state(bool on)
{
    s_safe = on;
    apply_do();
}

void board_outputs_changed(void)
{
    s_safe = ecu_in_safe_state();
    apply_do();
}

void board_param_changed(uint16_t id) { (void)id; apply_do(); }

uint16_t board_faults(void)
{
    return (uint16_t)((s_hw_ok ? 0U : 0x8000U) | (s_in[10] & 0x00FFU));
}

bool board_cli(int argc, char **argv, void (*print)(const char *))
{
    if (argc == 1 && !strcmp(argv[0], "help")) {
        print("hb    bridge state\r\n");
        return true;
    }
    if (argc == 1 && !strcmp(argv[0], "hb")) {
        for (int i = 0; i < 2; i++) {
            ecu_printf(print, "hb%d duty %ld  %u mA  diag %d/%d  trip %d\r\n", i + 1, (long)s_hb[i].duty,
                       s_in[6 + i], bpin_read(&s_hb[i].diag_a), bpin_read(&s_hb[i].diag_b), s_hb[i].tripped);
        }
        return true;
    }
    return false;
}

void board_task(void *arg)
{
    (void)arg;
    uint8_t bit = ecu_register_task();
    TickType_t wake = xTaskGetTickCount();
    uint32_t last_enc[2] = {0, 0};
    int32_t enc2_ext = 0;
    uint16_t enc2_last = 0;
    uint32_t loops = 0;
    for (;;) {
        vTaskDelayUntil(&wake, 1);   /* 1 ms control loop */
        loops++;

        uint16_t cmd = s_out[3];
        if (cmd & 0x80U) {
            s_hb[0].tripped = s_hb[1].tripped = false;
            s_out[3] = (uint16_t)(cmd & ~0x80U);
        }
        int32_t ramp = param_get(PID_RAMP);
        uint16_t status = 0;
        for (int i = 0; i < 2; i++) {
            bridge_t *b = &s_hb[i];
            /* current: mV * K / R */
            uint32_t mv = (uint32_t)s_cs_raw[i] * 3300U / 4095U;
            uint32_t ma = mv * (uint32_t)param_get(PID_CS_K) / (uint32_t)param_get(PID_CS_R);
            s_in[6 + i] = (uint16_t)(ma > 65535U ? 65535U : ma);
            uint32_t lim = (uint32_t)param_get(i ? PID_ILIM2 : PID_ILIM1);
            if (lim && ma > lim) {
                if (++b->over_ms >= (uint32_t)param_get(PID_TRIP_MS)) {
                    b->tripped = true;
                }
            } else {
                b->over_ms = 0;
            }

            int32_t target = (int16_t)s_out[1 + i];
            if (target > 1000) target = 1000;
            if (target < -1000) target = -1000;
            bool brake = (cmd >> i) & 1U;
            if (s_safe || b->tripped) {
                target = 0;
                brake = s_safe && !b->tripped && param_get(PID_SAFE_MODE) == 1;
            }
            int32_t step = ramp ? (ramp + 999) / 1000 : 2000;    /* permille per ms */
            if (target > b->duty) b->duty = target - b->duty > step ? b->duty + step : target;
            if (target < b->duty) b->duty = b->duty - target > step ? b->duty - step : target;
            bridge_drive(b, b->duty, brake);
            s_in[8 + i] = (uint16_t)(int16_t)b->duty;

            if (!bpin_read(&b->diag_a)) status |= (uint16_t)(1U << (2 * i));
            if (!bpin_read(&b->diag_b)) status |= (uint16_t)(1U << (2 * i + 1));
            if (b->tripped) status |= (uint16_t)(1U << (4 + i));
        }
        if (!bpin_read(&s_do_ol)) status |= 1U << 6;
        if (!bpin_read(&s_do_flt)) status |= 1U << 7;
        if (s_safe) status |= 1U << 8;
        s_in[10] = status;

        /* encoders: TIM2 is 32 bit, TIM3 16 bit extended in software */
        uint32_t e1 = __HAL_TIM_GET_COUNTER(&s_enc1);
        uint16_t c2 = (uint16_t)__HAL_TIM_GET_COUNTER(&s_enc2);
        enc2_ext += (int16_t)(c2 - enc2_last);
        enc2_last = c2;
        s_in[0] = (uint16_t)e1;
        s_in[1] = (uint16_t)(e1 >> 16);
        s_in[2] = (uint16_t)enc2_ext;
        s_in[3] = (uint16_t)((uint32_t)enc2_ext >> 16);
        if (loops % 100U == 0U) {    /* speed over 100 ms */
            int32_t d1 = (int32_t)(e1 - last_enc[0]) * 10;
            int32_t d2 = (int32_t)((uint32_t)enc2_ext - last_enc[1]) * 10;
            last_enc[0] = e1;
            last_enc[1] = (uint32_t)enc2_ext;
            s_in[4] = (uint16_t)(int16_t)(d1 > 32767 ? 32767 : d1 < -32768 ? -32768 : d1);
            s_in[5] = (uint16_t)(int16_t)(d2 > 32767 ? 32767 : d2 < -32768 ? -32768 : d2);
        }
        ecu_task_alive(bit);
    }
}
