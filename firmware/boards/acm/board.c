/* ACM - Analog Control Module: 8 AI (0-10 V / 4-20 mA), 2 AO 0-10 V, 2 AO 4-20 mA, 1x CAN.
 *
 * Input image                                   Output image
 *   [0..7] AI1..AI8: mV (voltage mode) or uA    [0] AOV1 setpoint, mV (0..10000)
 *          (current mode), 0 when off           [1] AOV2 setpoint, mV
 *   [8]    status: bit n = AIn+1 under range    [2] AOI1 setpoint, uA (0..20000)
 *          (< 3.6 mA wire break in mA mode),    [3] AOI2 setpoint, uA
 *          bit 8+n = AIn+1 over range
 *   [9]    raw ADC of the channel selected by "ai.raw_select" (diagnostics)
 *
 * Scaling follows the schematic (RULES.md 4.4):
 *   AI voltage: 22k/10k divider, Vin = Vadc * 3.2
 *   AI current: 150R burden || 32k divider, I = Vin/150 + Vin/32000
 *   AO voltage: TSB572 gain 1 + 22k/10k = 3.2
 *   AO current: 8.05 mA per volt of DAC output (R1 2.49k, R2 1k, R3 49.9R)
 * AOI2 uses DAC3 CH2 -> OPAMP3 follower -> PB1 (HAL: OPAMP_NONINVERTINGINPUT_DAC
 * connects DAC3_CH2 to OPAMP3). */
#include <string.h>

#include "adc_scan.h"
#include "board_util.h"
#include "ecu.h"
#include "platform.h"

#define N_AI 8
#define VREF_MV 3300
#define ADC_FS 4095

enum {
    PID_AI_MODE = 100,   /* +ch: 0 off, 1 voltage, 2 current */
    PID_AI_FILTER = 110, /* +ch: IIR shift 0..8 */
    PID_AI_GAIN = 120,   /* +ch: ppm */
    PID_AI_OFFSET = 130, /* +ch: mV or uA */
    PID_AO_SAFE = 140,   /* +out */
    PID_AO_GAIN = 150,   /* +out: ppm */
    PID_AO_OFFSET = 160, /* +out: DAC counts */
    PID_AI_RAW_SEL = 170,
};

#define AI_PARAMS(n, s)                                                                              \
    {PID_AI_MODE + (n), "ai" s ".mode", 1, 0, 2, PF_RW, 0, "0 off, 1 0-10 V, 2 4-20 mA (fit jumper)"}, \
    {PID_AI_FILTER + (n), "ai" s ".filter", 3, 0, 8, PF_RW, 0, "IIR filter, time constant 2^n ms"},    \
    {PID_AI_GAIN + (n), "ai" s ".gain_ppm", 1000000, 900000, 1100000, PF_RW, 0, "calibration gain"},  \
    {PID_AI_OFFSET + (n), "ai" s ".offset", 0, -2000, 2000, PF_RW, 0, "calibration offset (mV / uA)"}

#define AO_PARAMS(n, s, def, max, unit)                                                                 \
    {PID_AO_SAFE + (n), s ".safe", def, 0, max, PF_RW, 0, "value in safe state (" unit ")"},            \
    {PID_AO_GAIN + (n), s ".gain_ppm", 1000000, 900000, 1100000, PF_RW, 0, "calibration gain"},         \
    {PID_AO_OFFSET + (n), s ".offset", 0, -200, 200, PF_RW, 0, "calibration offset (DAC counts)"}

static const param_desc_t s_params[] = {
    AI_PARAMS(0, "1"), AI_PARAMS(1, "2"), AI_PARAMS(2, "3"), AI_PARAMS(3, "4"),
    AI_PARAMS(4, "5"), AI_PARAMS(5, "6"), AI_PARAMS(6, "7"), AI_PARAMS(7, "8"),
    AO_PARAMS(0, "aov1", 0, 10000, "mV"), AO_PARAMS(1, "aov2", 0, 10000, "mV"),
    AO_PARAMS(2, "aoi1", 4000, 20000, "uA"), AO_PARAMS(3, "aoi2", 4000, 20000, "uA"),
    {PID_AI_RAW_SEL, "ai.raw_select", 1, 1, 8, PF_RW, 0, "channel shown in input word 9"},
};

#define IN_WORDS 10
#define OUT_WORDS 4
static volatile uint16_t s_in[IN_WORDS];
static volatile uint16_t s_out[OUT_WORDS];
static const char *const s_in_names[IN_WORDS] = {"ai1", "ai2", "ai3", "ai4", "ai5", "ai6", "ai7", "ai8",
                                                  "status", "raw"};
static const char *const s_out_names[OUT_WORDS] = {"aov1_mv", "aov2_mv", "aoi1_ua", "aoi2_ua"};

const board_desc_t board = {
    .code = "ACM",
    .name = "Analog Control Module",
    .board_id = 3,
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
    .can = {{FDCAN3, BPIN_AF(CAN1_TXD), BPIN_AF(CAN1_RXD)}},
    .led_run = BPIN(LED_RUN),
    .led_fault = BPIN(LED_FAULT),
    .dip = {BPIN(ADDR0), BPIN(ADDR1), BPIN(ADDR2), BPIN(ADDR3)},
    .safe_on_bus_timeout = true,
};

static const board_pin_t s_ai_pin[N_AI] = {BPIN(AI1_ADC), BPIN(AI2_ADC), BPIN(AI3_ADC), BPIN(AI4_ADC),
                                           BPIN(AI5_ADC), BPIN(AI6_ADC), BPIN(AI7_ADC), BPIN(AI8_ADC)};
static const uint32_t s_ai_chan[N_AI] = {
    PIN_AI1_ADC_ADC_CHANNEL, PIN_AI2_ADC_ADC_CHANNEL, PIN_AI3_ADC_ADC_CHANNEL, PIN_AI4_ADC_ADC_CHANNEL,
    PIN_AI5_ADC_ADC_CHANNEL, PIN_AI6_ADC_ADC_CHANNEL, PIN_AI7_ADC_ADC_CHANNEL, PIN_AI8_ADC_ADC_CHANNEL};

static volatile uint16_t s_raw[N_AI];
static int32_t s_filt[N_AI];         /* raw << 8 */
static DAC_HandleTypeDef s_dac1, s_dac2, s_dac3;
static OPAMP_HandleTypeDef s_opamp3;
static volatile bool s_safe;
static bool s_hw_ok = true;

/* ------------------------------------------------------------------ outputs */
static bool dac_channel(DAC_HandleTypeDef *h, DAC_TypeDef *inst, uint32_t ch, bool internal)
{
    DAC_ChannelConfTypeDef c = {0};
    h->Instance = inst;
    if (h->State == HAL_DAC_STATE_RESET && HAL_DAC_Init(h) != HAL_OK) {
        return false;
    }
    c.DAC_HighFrequency = DAC_HIGH_FREQUENCY_INTERFACE_MODE_AUTOMATIC;
    c.DAC_DMADoubleDataMode = DISABLE;
    c.DAC_SignedFormat = DISABLE;
    c.DAC_SampleAndHold = DAC_SAMPLEANDHOLD_DISABLE;
    c.DAC_Trigger = DAC_TRIGGER_NONE;
    c.DAC_Trigger2 = DAC_TRIGGER_NONE;
    c.DAC_OutputBuffer = internal ? DAC_OUTPUTBUFFER_DISABLE : DAC_OUTPUTBUFFER_ENABLE;
    c.DAC_ConnectOnChipPeripheral = internal ? DAC_CHIPCONNECT_INTERNAL : DAC_CHIPCONNECT_EXTERNAL;
    c.DAC_UserTrimming = DAC_TRIMMING_FACTORY;
    if (HAL_DAC_ConfigChannel(h, &c, ch) != HAL_OK) {
        return false;
    }
    HAL_DAC_SetValue(h, ch, DAC_ALIGN_12B_R, 0);
    return HAL_DAC_Start(h, ch) == HAL_OK;
}

static int32_t clamp(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }

static uint32_t to_code(int out, int32_t value)
{
    /* value: mV at the terminal (AOV) or uA (AOI) -> DAC millivolts */
    int64_t dac_mv = out < 2 ? (int64_t)value * 10 / 32 : (int64_t)value * 100 / 805;
    int64_t code = dac_mv * ADC_FS / VREF_MV;
    code = code * param_get(PID_AO_GAIN + out) / 1000000 + param_get(PID_AO_OFFSET + out);
    return (uint32_t)clamp((int32_t)code, 0, ADC_FS);
}

static void apply_outputs(void)
{
    static const int32_t max[4] = {10000, 10000, 20000, 20000};
    for (int i = 0; i < 4; i++) {
        int32_t v = s_safe ? param_get(PID_AO_SAFE + i) : clamp(s_out[i], 0, max[i]);
        uint32_t code = to_code(i, v);
        switch (i) {
        case 0: HAL_DAC_SetValue(&s_dac1, DAC_CHANNEL_1, DAC_ALIGN_12B_R, code); break;
        case 1: HAL_DAC_SetValue(&s_dac1, DAC_CHANNEL_2, DAC_ALIGN_12B_R, code); break;
        case 2: HAL_DAC_SetValue(&s_dac2, DAC_CHANNEL_1, DAC_ALIGN_12B_R, code); break;
        default: HAL_DAC_SetValue(&s_dac3, DAC_CHANNEL_2, DAC_ALIGN_12B_R, code); break;
        }
    }
}

/* ------------------------------------------------------------------ board API */
void board_init(void)
{
    for (int i = 0; i < N_AI; i++) {
        platform_pin_analog(s_ai_pin[i].port, s_ai_pin[i].pin);
    }
    platform_pin_analog(PIN_AOV1_SET_PORT, PIN_AOV1_SET_PIN);
    platform_pin_analog(PIN_AOV2_SET_PORT, PIN_AOV2_SET_PIN);
    platform_pin_analog(PIN_AOI1_SET_PORT, PIN_AOI1_SET_PIN);
    platform_pin_analog(PIN_AOI2_SET_PORT, PIN_AOI2_SET_PIN);

    __HAL_RCC_DAC1_CLK_ENABLE();
    __HAL_RCC_DAC2_CLK_ENABLE();
    __HAL_RCC_DAC3_CLK_ENABLE();
    __HAL_RCC_SYSCFG_CLK_ENABLE();
    s_hw_ok &= dac_channel(&s_dac1, PIN_AOV1_SET_DAC, PIN_AOV1_SET_DAC_CHANNEL, false);
    s_hw_ok &= dac_channel(&s_dac1, PIN_AOV2_SET_DAC, PIN_AOV2_SET_DAC_CHANNEL, false);
    s_hw_ok &= dac_channel(&s_dac2, PIN_AOI1_SET_DAC, PIN_AOI1_SET_DAC_CHANNEL, false);
    s_hw_ok &= dac_channel(&s_dac3, DAC3, DAC_CHANNEL_2, true);

    s_opamp3.Instance = OPAMP3;
    s_opamp3.Init.PowerMode = OPAMP_POWERMODE_NORMALSPEED;
    s_opamp3.Init.Mode = OPAMP_FOLLOWER_MODE;
    s_opamp3.Init.NonInvertingInput = OPAMP_NONINVERTINGINPUT_DAC;   /* DAC3_CH2 for OPAMP3 */
    s_opamp3.Init.InternalOutput = DISABLE;                          /* output on PB1 */
    s_opamp3.Init.TimerControlledMuxmode = OPAMP_TIMERCONTROLLEDMUXMODE_DISABLE;
    s_opamp3.Init.UserTrimming = OPAMP_TRIMMING_FACTORY;
    s_hw_ok &= HAL_OPAMP_Init(&s_opamp3) == HAL_OK && HAL_OPAMP_Start(&s_opamp3) == HAL_OK;

    s_safe = true;            /* outputs at safe values until the first master frame */
    apply_outputs();
    s_hw_ok &= adc_scan_start(s_ai_chan, N_AI, s_raw);
}

void board_safe_state(bool on)
{
    s_safe = on;
    apply_outputs();
}

void board_outputs_changed(void)
{
    s_safe = ecu_in_safe_state();
    apply_outputs();
}

void board_param_changed(uint16_t id) { (void)id; apply_outputs(); }

uint16_t board_faults(void)
{
    return (uint16_t)((s_hw_ok ? 0U : 0x8000U) | (s_in[8] & 0x00FFU));
}

bool board_cli(int argc, char **argv, void (*print)(const char *))
{
    if (argc == 1 && !strcmp(argv[0], "help")) {
        print("adc   raw ADC counts of all inputs\r\n");
        return true;
    }
    if (argc == 1 && !strcmp(argv[0], "adc")) {
        for (int i = 0; i < N_AI; i++) {
            ecu_printf(print, "ai%d raw %4u  value %5u  mode %ld\r\n", i + 1, s_raw[i], s_in[i],
                       (long)param_get(PID_AI_MODE + i));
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
    for (int i = 0; i < N_AI; i++) {
        s_filt[i] = (int32_t)s_raw[i] << 8;
    }
    for (;;) {
        vTaskDelayUntil(&wake, 1);
        uint16_t status = 0;
        for (int i = 0; i < N_AI; i++) {
            int32_t shift = param_get(PID_AI_FILTER + i);
            s_filt[i] += (((int32_t)s_raw[i] << 8) - s_filt[i]) >> shift;
            int64_t raw = s_filt[i];        /* counts * 256 */
            int32_t mode = param_get(PID_AI_MODE + i);
            int64_t v;
            if (mode == 1) {
                /* mV at the terminal: raw * 3300 / 4095 * 3.2 */
                v = raw * VREF_MV * 32 / ((int64_t)ADC_FS * 10 * 256);
            } else if (mode == 2) {
                int64_t vin_uv = raw * VREF_MV * 1000 * 32 / ((int64_t)ADC_FS * 10 * 256);
                v = vin_uv / 150 + vin_uv / 32000;   /* uA */
            } else {
                v = 0;
            }
            v = v * param_get(PID_AI_GAIN + i) / 1000000 + param_get(PID_AI_OFFSET + i);
            v = clamp((int32_t)v, 0, 65535);
            s_in[i] = (uint16_t)v;
            if (mode == 2 && v < 3600) status |= (uint16_t)(1U << i);          /* NAMUR NE43 wire break */
            if ((mode == 2 && v > 21000) || (mode == 1 && v > 10500)) status |= (uint16_t)(0x100U << i);
        }
        s_in[8] = status;
        s_in[9] = s_raw[param_get(PID_AI_RAW_SEL) - 1];
        ecu_task_alive(bit);
    }
}
