#include "adc_scan.h"

#include "FreeRTOSConfig.h"
#include "stm32g4xx_hal.h"

static ADC_HandleTypeDef s_adc;
static DMA_HandleTypeDef s_dma;

static const uint32_t s_rank[ADC_SCAN_MAX] = {
    ADC_REGULAR_RANK_1, ADC_REGULAR_RANK_2, ADC_REGULAR_RANK_3, ADC_REGULAR_RANK_4,
    ADC_REGULAR_RANK_5, ADC_REGULAR_RANK_6, ADC_REGULAR_RANK_7, ADC_REGULAR_RANK_8,
    ADC_REGULAR_RANK_9, ADC_REGULAR_RANK_10, ADC_REGULAR_RANK_11, ADC_REGULAR_RANK_12,
    ADC_REGULAR_RANK_13, ADC_REGULAR_RANK_14, ADC_REGULAR_RANK_15, ADC_REGULAR_RANK_16};

bool adc_scan_start(const uint32_t *channels, uint8_t count, volatile uint16_t *results)
{
    if (count == 0 || count > ADC_SCAN_MAX) {
        return false;
    }
    __HAL_RCC_ADC12_CLK_ENABLE();
    __HAL_RCC_DMAMUX1_CLK_ENABLE();
    __HAL_RCC_DMA1_CLK_ENABLE();

    s_dma.Instance = DMA1_Channel1;
    s_dma.Init.Request = DMA_REQUEST_ADC1;
    s_dma.Init.Direction = DMA_PERIPH_TO_MEMORY;
    s_dma.Init.PeriphInc = DMA_PINC_DISABLE;
    s_dma.Init.MemInc = DMA_MINC_ENABLE;
    s_dma.Init.PeriphDataAlignment = DMA_PDATAALIGN_HALFWORD;
    s_dma.Init.MemDataAlignment = DMA_MDATAALIGN_HALFWORD;
    s_dma.Init.Mode = DMA_CIRCULAR;
    s_dma.Init.Priority = DMA_PRIORITY_MEDIUM;
    if (HAL_DMA_Init(&s_dma) != HAL_OK) {
        return false;
    }
    __HAL_LINKDMA(&s_adc, DMA_Handle, s_dma);
    HAL_NVIC_SetPriority(DMA1_Channel1_IRQn, ECU_IRQ_PRIO, 0);
    HAL_NVIC_EnableIRQ(DMA1_Channel1_IRQn);

    s_adc.Instance = ADC1;
    s_adc.Init.ClockPrescaler = ADC_CLOCK_ASYNC_DIV4;            /* 170 / 4 = 42.5 MHz */
    s_adc.Init.Resolution = ADC_RESOLUTION_12B;
    s_adc.Init.DataAlign = ADC_DATAALIGN_RIGHT;
    s_adc.Init.GainCompensation = 0;
    s_adc.Init.ScanConvMode = ADC_SCAN_ENABLE;
    s_adc.Init.EOCSelection = ADC_EOC_SEQ_CONV;
    s_adc.Init.LowPowerAutoWait = DISABLE;
    s_adc.Init.ContinuousConvMode = ENABLE;
    s_adc.Init.NbrOfConversion = count;
    s_adc.Init.DiscontinuousConvMode = DISABLE;
    s_adc.Init.ExternalTrigConv = ADC_SOFTWARE_START;
    s_adc.Init.ExternalTrigConvEdge = ADC_EXTERNALTRIGCONVEDGE_NONE;
    s_adc.Init.DMAContinuousRequests = ENABLE;
    s_adc.Init.Overrun = ADC_OVR_DATA_OVERWRITTEN;
    s_adc.Init.OversamplingMode = ENABLE;
    s_adc.Init.Oversampling.Ratio = ADC_OVERSAMPLING_RATIO_16;
    s_adc.Init.Oversampling.RightBitShift = ADC_RIGHTBITSHIFT_4;
    s_adc.Init.Oversampling.TriggeredMode = ADC_TRIGGEREDMODE_SINGLE_TRIGGER;
    s_adc.Init.Oversampling.OversamplingStopReset = ADC_REGOVERSAMPLING_CONTINUED_MODE;
    if (HAL_ADC_Init(&s_adc) != HAL_OK) {
        return false;
    }
    for (uint8_t i = 0; i < count; i++) {
        ADC_ChannelConfTypeDef c = {0};
        c.Channel = channels[i];
        c.Rank = s_rank[i];
        c.SamplingTime = ADC_SAMPLETIME_247CYCLES_5;   /* high-impedance-tolerant, filtered inputs */
        c.SingleDiff = ADC_SINGLE_ENDED;
        c.OffsetNumber = ADC_OFFSET_NONE;
        c.Offset = 0;
        if (HAL_ADC_ConfigChannel(&s_adc, &c) != HAL_OK) {
            return false;
        }
    }
    if (HAL_ADCEx_Calibration_Start(&s_adc, ADC_SINGLE_ENDED) != HAL_OK) {
        return false;
    }
    return HAL_ADC_Start_DMA(&s_adc, (uint32_t *)results, count) == HAL_OK;
}

void DMA1_Channel1_IRQHandler(void)
{
    HAL_DMA_IRQHandler(&s_dma);
}
