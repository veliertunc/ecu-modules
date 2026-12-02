/* Platform layer: clock tree, DWT time base, faults and RTOS hooks. */
#include "platform.h"

#include "FreeRTOS.h"
#include "task.h"

static const char *s_reset_cause = "unknown";

static void clock_config(void)
{
    RCC_OscInitTypeDef osc = {0};
    RCC_ClkInitTypeDef clk = {0};
    RCC_PeriphCLKInitTypeDef pclk = {0};

    /* Range 1 boost mode is required above 150 MHz (RM0440 6.1.5). */
    HAL_PWREx_ControlVoltageScaling(PWR_REGULATOR_VOLTAGE_SCALE1_BOOST);

    /* HSE 24 MHz / M=6 -> 4 MHz, x N=85 -> 340 MHz VCO, / R=2 -> 170 MHz. */
    osc.OscillatorType = RCC_OSCILLATORTYPE_HSE | RCC_OSCILLATORTYPE_LSI;
    osc.HSEState = RCC_HSE_ON;
    osc.LSIState = RCC_LSI_ON;                 /* IWDG */
    osc.PLL.PLLState = RCC_PLL_ON;
    osc.PLL.PLLSource = RCC_PLLSOURCE_HSE;
    osc.PLL.PLLM = RCC_PLLM_DIV6;
    osc.PLL.PLLN = 85;
    osc.PLL.PLLP = RCC_PLLP_DIV2;
    osc.PLL.PLLQ = RCC_PLLQ_DIV2;
    osc.PLL.PLLR = RCC_PLLR_DIV2;
    if (HAL_RCC_OscConfig(&osc) != HAL_OK) {
        ecu_fatal("HSE/PLL start failed");
    }

    clk.ClockType = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    clk.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
    clk.AHBCLKDivider = RCC_SYSCLK_DIV1;
    clk.APB1CLKDivider = RCC_HCLK_DIV1;
    clk.APB2CLKDivider = RCC_HCLK_DIV1;
    if (HAL_RCC_ClockConfig(&clk, FLASH_LATENCY_4) != HAL_OK) {
        ecu_fatal("clock config failed");
    }

    /* FDCAN kernel clock = PCLK1 (170 MHz): bit timing in core/can_port.c.
     * ADC12/345 kernel clock = SYSCLK, divided in the ADC init. */
    pclk.PeriphClockSelection = RCC_PERIPHCLK_FDCAN | RCC_PERIPHCLK_ADC12 | RCC_PERIPHCLK_ADC345;
    pclk.FdcanClockSelection = RCC_FDCANCLKSOURCE_PCLK1;
    pclk.Adc12ClockSelection = RCC_ADC12CLKSOURCE_SYSCLK;
    pclk.Adc345ClockSelection = RCC_ADC345CLKSOURCE_SYSCLK;
    if (HAL_RCCEx_PeriphCLKConfig(&pclk) != HAL_OK) {
        ecu_fatal("peripheral clock config failed");
    }
}

static void read_reset_cause(void)
{
    if (__HAL_RCC_GET_FLAG(RCC_FLAG_IWDGRST)) {
        s_reset_cause = "watchdog";
    } else if (__HAL_RCC_GET_FLAG(RCC_FLAG_SFTRST)) {
        s_reset_cause = "software";
    } else if (__HAL_RCC_GET_FLAG(RCC_FLAG_BORRST)) {
        s_reset_cause = "brown-out";
    } else if (__HAL_RCC_GET_FLAG(RCC_FLAG_PINRST)) {
        s_reset_cause = "reset pin";
    }
    __HAL_RCC_CLEAR_RESET_FLAGS();
}

void platform_init(void)
{
    read_reset_cause();
    HAL_Init();
    clock_config();
    /* DWT cycle counter for microsecond timestamps (Modbus inter-frame gaps). */
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
}

uint32_t platform_micros(void)
{
    return DWT->CYCCNT / (PLATFORM_SYSCLK_HZ / 1000000UL);
}

uint32_t platform_millis(void)
{
    return HAL_GetTick();
}

void platform_reboot(void)
{
    NVIC_SystemReset();
}

const char *platform_reset_cause(void)
{
    return s_reset_cause;
}

void platform_uid(uint32_t uid[3])
{
    uid[0] = HAL_GetUIDw0();
    uid[1] = HAL_GetUIDw1();
    uid[2] = HAL_GetUIDw2();
}

void platform_gpio_clock(GPIO_TypeDef *port)
{
    if (port == GPIOA) { __HAL_RCC_GPIOA_CLK_ENABLE(); }
    else if (port == GPIOB) { __HAL_RCC_GPIOB_CLK_ENABLE(); }
    else if (port == GPIOC) { __HAL_RCC_GPIOC_CLK_ENABLE(); }
    else if (port == GPIOD) { __HAL_RCC_GPIOD_CLK_ENABLE(); }
    else if (port == GPIOE) { __HAL_RCC_GPIOE_CLK_ENABLE(); }
    else if (port == GPIOF) { __HAL_RCC_GPIOF_CLK_ENABLE(); }
    else if (port == GPIOG) { __HAL_RCC_GPIOG_CLK_ENABLE(); }
}

void platform_pin_af(GPIO_TypeDef *port, uint16_t pin, uint8_t af, uint32_t mode, uint32_t pull)
{
    GPIO_InitTypeDef g = {0};
    platform_gpio_clock(port);
    g.Pin = pin;
    g.Mode = mode;
    g.Pull = pull;
    g.Speed = GPIO_SPEED_FREQ_HIGH;
    g.Alternate = af;
    HAL_GPIO_Init(port, &g);
}

void platform_pin_out(GPIO_TypeDef *port, uint16_t pin, bool open_drain, bool level)
{
    GPIO_InitTypeDef g = {0};
    platform_gpio_clock(port);
    HAL_GPIO_WritePin(port, pin, level ? GPIO_PIN_SET : GPIO_PIN_RESET);
    g.Pin = pin;
    g.Mode = open_drain ? GPIO_MODE_OUTPUT_OD : GPIO_MODE_OUTPUT_PP;
    g.Pull = GPIO_NOPULL;
    g.Speed = GPIO_SPEED_FREQ_LOW;
    HAL_GPIO_Init(port, &g);
}

void platform_pin_in(GPIO_TypeDef *port, uint16_t pin, uint32_t pull)
{
    GPIO_InitTypeDef g = {0};
    platform_gpio_clock(port);
    g.Pin = pin;
    g.Mode = GPIO_MODE_INPUT;
    g.Pull = pull;
    HAL_GPIO_Init(port, &g);
}

void platform_pin_analog(GPIO_TypeDef *port, uint16_t pin)
{
    GPIO_InitTypeDef g = {0};
    platform_gpio_clock(port);
    g.Pin = pin;
    g.Mode = GPIO_MODE_ANALOG;
    g.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(port, &g);
}

/* ------------------------------------------------------------------ faults */
void ecu_fatal(const char *why)
{
    (void)why;              /* visible in a debugger */
    __disable_irq();
    for (;;) {
        /* the IWDG (if started) resets the MCU; otherwise halt here */
    }
}

void ecu_assert_failed(const char *file, int line)
{
    (void)file;
    (void)line;
    ecu_fatal("assert");
}

#ifdef USE_FULL_ASSERT
void assert_failed(uint8_t *file, uint32_t line)
{
    ecu_assert_failed((const char *)file, (int)line);
}
#endif

void vApplicationStackOverflowHook(TaskHandle_t task, char *name)
{
    (void)task;
    (void)name;
    ecu_fatal("stack overflow");
}

void vApplicationMallocFailedHook(void)
{
    ecu_fatal("heap exhausted");
}

void NMI_Handler(void) { ecu_fatal("NMI"); }
void HardFault_Handler(void) { ecu_fatal("HardFault"); }
void MemManage_Handler(void) { ecu_fatal("MemManage"); }
void BusFault_Handler(void) { ecu_fatal("BusFault"); }
void UsageFault_Handler(void) { ecu_fatal("UsageFault"); }
void DebugMon_Handler(void) {}
