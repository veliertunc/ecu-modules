#include "can_port.h"

#include <string.h>

#include "platform.h"

static can_port_t *s_can[3];

static int slot_of(FDCAN_GlobalTypeDef *f)
{
    if (f == FDCAN1) return 0;
    if (f == FDCAN2) return 1;
    if (f == FDCAN3) return 2;
    return -1;
}

static const IRQn_Type s_irq[3] = {FDCAN1_IT0_IRQn, FDCAN2_IT0_IRQn, FDCAN3_IT0_IRQn};

static uint32_t prescaler_for(uint32_t bitrate)
{
    switch (bitrate) {
    case 1000000: return 10;
    case 500000: return 20;
    case 250000: return 40;
    case 125000: return 80;
    case 100000: return 100;
    case 50000: return 200;
    case 20000: return 500;
    default: return 0;
    }
}

bool can_port_open(can_port_t *c, const board_can_t *hw, uint32_t bitrate)
{
    int slot = slot_of(hw->fdcan);
    uint32_t presc = prescaler_for(bitrate);
    if (slot < 0 || presc == 0) {
        return false;
    }
    memset(c, 0, sizeof(*c));
    c->bitrate = bitrate;
    c->rxq = xQueueCreate(32, sizeof(can_frame_t));
    if (!c->rxq) {
        return false;
    }

    __HAL_RCC_FDCAN_CLK_ENABLE();
    platform_pin_af(hw->rx.port, hw->rx.pin, hw->rx.af, GPIO_MODE_AF_PP, GPIO_NOPULL);
    platform_pin_af(hw->tx.port, hw->tx.pin, hw->tx.af, GPIO_MODE_AF_OD, GPIO_NOPULL);

    FDCAN_HandleTypeDef *h = &c->h;
    h->Instance = hw->fdcan;
    h->Init.ClockDivider = FDCAN_CLOCK_DIV1;
    h->Init.FrameFormat = FDCAN_FRAME_CLASSIC;
    h->Init.Mode = FDCAN_MODE_NORMAL;
    h->Init.AutoRetransmission = ENABLE;
    h->Init.TransmitPause = DISABLE;
    h->Init.ProtocolException = DISABLE;
    h->Init.NominalPrescaler = presc;
    h->Init.NominalSyncJumpWidth = 3;
    h->Init.NominalTimeSeg1 = 13;
    h->Init.NominalTimeSeg2 = 3;
    h->Init.DataPrescaler = presc;
    h->Init.DataSyncJumpWidth = 3;
    h->Init.DataTimeSeg1 = 13;
    h->Init.DataTimeSeg2 = 3;
    h->Init.StdFiltersNbr = 0;
    h->Init.ExtFiltersNbr = 0;
    h->Init.TxFifoQueueMode = FDCAN_TX_FIFO_OPERATION;
    if (HAL_FDCAN_Init(h) != HAL_OK) {
        return false;
    }
    /* accept everything into RX FIFO 0; protocol code filters by id */
    if (HAL_FDCAN_ConfigGlobalFilter(h, FDCAN_ACCEPT_IN_RX_FIFO0, FDCAN_ACCEPT_IN_RX_FIFO0,
                                     FDCAN_REJECT_REMOTE, FDCAN_REJECT_REMOTE) != HAL_OK) {
        return false;
    }
    s_can[slot] = c;
    HAL_NVIC_SetPriority(s_irq[slot], ECU_IRQ_PRIO, 0);
    HAL_NVIC_EnableIRQ(s_irq[slot]);
    if (HAL_FDCAN_ActivateNotification(h, FDCAN_IT_RX_FIFO0_NEW_MESSAGE | FDCAN_IT_BUS_OFF, 0) != HAL_OK ||
        HAL_FDCAN_Start(h) != HAL_OK) {
        return false;
    }
    c->up = true;
    return true;
}

bool can_port_send(can_port_t *c, const can_frame_t *f)
{
    if (!c->up || f->len > 8) {
        return false;
    }
    FDCAN_TxHeaderTypeDef t = {0};
    t.Identifier = f->id;
    t.IdType = f->ext ? FDCAN_EXTENDED_ID : FDCAN_STANDARD_ID;
    t.TxFrameType = FDCAN_DATA_FRAME;
    t.DataLength = f->len;          /* FDCAN_DLC_BYTES_n == n for n <= 8 */
    t.ErrorStateIndicator = FDCAN_ESI_ACTIVE;
    t.BitRateSwitch = FDCAN_BRS_OFF;
    t.FDFormat = FDCAN_CLASSIC_CAN;
    t.TxEventFifoControl = FDCAN_NO_TX_EVENTS;
    t.MessageMarker = 0;
    if (HAL_FDCAN_GetTxFifoFreeLevel(&c->h) == 0 ||
        HAL_FDCAN_AddMessageToTxFifoQ(&c->h, &t, (uint8_t *)f->data) != HAL_OK) {
        c->tx_errors++;
        return false;
    }
    c->tx_frames++;
    return true;
}

bool can_port_recv(can_port_t *c, can_frame_t *f, TickType_t wait)
{
    return c->rxq && xQueueReceive(c->rxq, f, wait) == pdTRUE;
}

uint32_t can_port_error_state(can_port_t *c)
{
    return c->h.Instance->PSR;
}

void HAL_FDCAN_RxFifo0Callback(FDCAN_HandleTypeDef *h, uint32_t its)
{
    BaseType_t woken = pdFALSE;
    if (!(its & FDCAN_IT_RX_FIFO0_NEW_MESSAGE)) {
        return;
    }
    for (int i = 0; i < 3; i++) {
        can_port_t *c = s_can[i];
        if (!c || &c->h != h) {
            continue;
        }
        FDCAN_RxHeaderTypeDef r;
        can_frame_t f;
        while (HAL_FDCAN_GetRxMessage(h, FDCAN_RX_FIFO0, &r, f.data) == HAL_OK) {
            f.id = r.Identifier;
            f.ext = r.IdType == FDCAN_EXTENDED_ID;
            f.len = (uint8_t)(r.DataLength > 8 ? 8 : r.DataLength);
            c->rx_frames++;
            if (xQueueSendFromISR(c->rxq, &f, &woken) != pdTRUE) {
                c->rx_overruns++;
            }
        }
    }
    portYIELD_FROM_ISR(woken);
}

void HAL_FDCAN_ErrorStatusCallback(FDCAN_HandleTypeDef *h, uint32_t its)
{
    for (int i = 0; i < 3; i++) {
        if (s_can[i] && &s_can[i]->h == h && (its & FDCAN_IT_BUS_OFF)) {
            s_can[i]->bus_off++;
            /* leave bus-off: clear INIT, the controller re-syncs after 128 x 11 recessive bits */
            CLEAR_BIT(h->Instance->CCCR, FDCAN_CCCR_INIT);
        }
    }
}

void FDCAN1_IT0_IRQHandler(void) { if (s_can[0]) HAL_FDCAN_IRQHandler(&s_can[0]->h); }
void FDCAN2_IT0_IRQHandler(void) { if (s_can[1]) HAL_FDCAN_IRQHandler(&s_can[1]->h); }
void FDCAN3_IT0_IRQHandler(void) { if (s_can[2]) HAL_FDCAN_IRQHandler(&s_can[2]->h); }
