#include "uart_port.h"

#include <string.h>

#include "FreeRTOSConfig.h"
#include "platform.h"

/* instance -> port, for the IRQ handlers below */
static uart_port_t *s_ports[6];

static int slot_of(USART_TypeDef *u)
{
    if (u == USART1) return 0;
    if (u == USART2) return 1;
    if (u == USART3) return 2;
    if (u == UART4) return 3;
    if (u == UART5) return 4;
    if (u == LPUART1) return 5;
    return -1;
}

static IRQn_Type irq_of(USART_TypeDef *u)
{
    if (u == USART1) return USART1_IRQn;
    if (u == USART2) return USART2_IRQn;
    if (u == USART3) return USART3_IRQn;
    if (u == UART4) return UART4_IRQn;
    if (u == UART5) return UART5_IRQn;
    return LPUART1_IRQn;
}

static void clock_on(USART_TypeDef *u)
{
    if (u == USART1) { __HAL_RCC_USART1_CLK_ENABLE(); }
    else if (u == USART2) { __HAL_RCC_USART2_CLK_ENABLE(); }
    else if (u == USART3) { __HAL_RCC_USART3_CLK_ENABLE(); }
    else if (u == UART4) { __HAL_RCC_UART4_CLK_ENABLE(); }
    else if (u == UART5) { __HAL_RCC_UART5_CLK_ENABLE(); }
    else if (u == LPUART1) { __HAL_RCC_LPUART1_CLK_ENABLE(); }
}

bool uart_port_open(uart_port_t *p, const board_uart_t *hw, uart_mode_t mode, uint32_t baud, uint8_t parity,
                    uint8_t stop, bool echo_suppress)
{
    int slot = slot_of(hw->uart);
    if (slot < 0) {
        return false;
    }
    memset(p, 0, sizeof(*p));
    p->mode = mode;
    p->echo_suppress = echo_suppress && mode == UART_MODE_RS485;
    p->baud = baud;
    p->parity = parity;
    p->stop = stop;

    clock_on(hw->uart);
    platform_pin_af(hw->tx.port, hw->tx.pin, hw->tx.af, GPIO_MODE_AF_PP, GPIO_NOPULL);
    platform_pin_af(hw->rx.port, hw->rx.pin, hw->rx.af, GPIO_MODE_AF_PP, GPIO_PULLUP);
    if (hw->de.port) {
        if (mode == UART_MODE_RS485) {
            platform_pin_af(hw->de.port, hw->de.pin, hw->de.af, GPIO_MODE_AF_PP, GPIO_PULLDOWN);
        } else if (mode == UART_MODE_RS422) {
            platform_pin_out(hw->de.port, hw->de.pin, false, true);   /* driver always on */
        } else {
            platform_pin_out(hw->de.port, hw->de.pin, false, false);
        }
    }

    UART_HandleTypeDef *h = &p->h;
    h->Instance = hw->uart;
    h->Init.BaudRate = baud;
    h->Init.WordLength = parity ? UART_WORDLENGTH_9B : UART_WORDLENGTH_8B;  /* 8 data + parity */
    h->Init.StopBits = stop == 2 ? UART_STOPBITS_2 : UART_STOPBITS_1;
    h->Init.Parity = parity == 1 ? UART_PARITY_ODD : parity == 2 ? UART_PARITY_EVEN : UART_PARITY_NONE;
    h->Init.Mode = UART_MODE_TX_RX;
    h->Init.HwFlowCtl = UART_HWCONTROL_NONE;
    h->Init.OverSampling = UART_OVERSAMPLING_16;
    h->Init.OneBitSampling = UART_ONE_BIT_SAMPLE_DISABLE;
    h->Init.ClockPrescaler = UART_PRESCALER_DIV1;
    h->AdvancedInit.AdvFeatureInit = UART_ADVFEATURE_NO_INIT;

    HAL_StatusTypeDef st;
    if (mode == UART_MODE_RS485 && hw->de.port) {
        /* DE assertion/de-assertion time in sample periods (1/16 bit): 8 = half a bit. */
        st = HAL_RS485Ex_Init(h, UART_DE_POLARITY_HIGH, 8, 8);
    } else {
        st = HAL_UART_Init(h);
    }
    if (st != HAL_OK) {
        return false;
    }
    HAL_UARTEx_DisableFifoMode(h);

    s_ports[slot] = p;
    SET_BIT(hw->uart->CR1, USART_CR1_RXNEIE_RXFNEIE | USART_CR1_PEIE);
    SET_BIT(hw->uart->CR3, USART_CR3_EIE);
    HAL_NVIC_SetPriority(irq_of(hw->uart), ECU_IRQ_PRIO, 0);
    HAL_NVIC_EnableIRQ(irq_of(hw->uart));
    return true;
}

uint32_t uart_port_char_us(const uart_port_t *p)
{
    uint32_t bits = 1U + 8U + (p->parity ? 1U : 0U) + p->stop;
    return (bits * 1000000UL + p->baud - 1U) / p->baud;
}

size_t uart_port_available(const uart_port_t *p)
{
    return (uint16_t)(p->rx_head - p->rx_tail) % UART_RX_SIZE;
}

size_t uart_port_read(uart_port_t *p, uint8_t *buf, size_t max)
{
    size_t n = 0;
    while (n < max && p->rx_tail != p->rx_head) {
        buf[n++] = p->rx[p->rx_tail];
        p->rx_tail = (uint16_t)((p->rx_tail + 1U) % UART_RX_SIZE);
    }
    return n;
}

void uart_port_flush_rx(uart_port_t *p)
{
    p->rx_tail = p->rx_head;
}

bool uart_port_busy(const uart_port_t *p)
{
    return p->tx_busy;
}

bool uart_port_write(uart_port_t *p, const uint8_t *data, size_t len)
{
    if (p->tx_busy || len == 0 || len > UART_TX_SIZE) {
        return false;
    }
    memcpy(p->tx, data, len);
    p->tx_pos = 0;
    p->tx_len = (uint16_t)len;
    p->tx_busy = true;
    SET_BIT(p->h.Instance->CR1, USART_CR1_TXEIE_TXFNFIE);
    return true;
}

static void irq(uart_port_t *p)
{
    if (!p) {
        return;
    }
    USART_TypeDef *u = p->h.Instance;
    uint32_t isr = u->ISR;

    if (isr & (USART_ISR_ORE | USART_ISR_FE | USART_ISR_NE | USART_ISR_PE)) {
        if (isr & USART_ISR_ORE) {
            p->overruns++;
        }
        p->errors++;
        u->ICR = USART_ICR_ORECF | USART_ICR_FECF | USART_ICR_NECF | USART_ICR_PECF;
    }
    if (isr & USART_ISR_RXNE_RXFNE) {
        uint8_t b = (uint8_t)(u->RDR & 0xFFU);
        p->last_rx_us = platform_micros();
        if (!(p->echo_suppress && p->tx_busy)) {
            uint16_t next = (uint16_t)((p->rx_head + 1U) % UART_RX_SIZE);
            if (next != p->rx_tail) {
                p->rx[p->rx_head] = b;
                p->rx_head = next;
                p->rx_bytes++;
            } else {
                p->overruns++;
            }
        }
    }
    if ((u->CR1 & USART_CR1_TXEIE_TXFNFIE) && (isr & USART_ISR_TXE_TXFNF)) {
        if (p->tx_pos < p->tx_len) {
            u->TDR = p->tx[p->tx_pos++];
            p->tx_bytes++;
        } else {
            CLEAR_BIT(u->CR1, USART_CR1_TXEIE_TXFNFIE);
            u->ICR = USART_ICR_TCCF;
            SET_BIT(u->CR1, USART_CR1_TCIE);
        }
    }
    if ((u->CR1 & USART_CR1_TCIE) && (isr & USART_ISR_TC)) {
        CLEAR_BIT(u->CR1, USART_CR1_TCIE);
        u->ICR = USART_ICR_TCCF;
        p->tx_busy = false;     /* last stop bit sent, DE released by hardware */
    }
}

void USART1_IRQHandler(void) { irq(s_ports[0]); }
void USART2_IRQHandler(void) { irq(s_ports[1]); }
void USART3_IRQHandler(void) { irq(s_ports[2]); }
void UART4_IRQHandler(void) { irq(s_ports[3]); }
void UART5_IRQHandler(void) { irq(s_ports[4]); }
void LPUART1_IRQHandler(void) { irq(s_ports[5]); }
