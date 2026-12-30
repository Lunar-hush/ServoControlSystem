/**
 * @copyright None
 * @file      can.c
 * @author    grover
 * @date      2023-10-13
 * @brief     CAN0 接口初始化（CAN0_TX=PB9 / CAN0_RX=PB8，接原理图 CANH/CANL）
 */
#include <MyProject.h>

/*
    波特率必须与待测设备一致：125k / 250k / 500k / 1M

    时钟依据（与参考工程 EMA_HM_TestBoard_V2.0 一致）：
    系统 240MHz，APB1 = AHB/4 = 60MHz，CAN0 挂 APB1，时钟 = 60MHz
    采样点 10TQ（1 + BS1 7 + BS2 2）
        prescaler = 60MHz / (波特率 × 10)
        125k -> 48（与参考工程相同），250k -> 24，500k -> 12
*/
#define CAN0_PCLK_HZ            60000000U
#define CAN0_BAUDRATE           500000U

/*
    帧格式：与参考工程 EMA_HM_TestBoard_V2.0 保持一致（扩展帧）
    若待测设备/盒子只认标准帧，把这里改为 0
*/
#define CAN0_USE_EXT_FRAME      1

can_receive_message_struct g_can0_rx_msg;
volatile bool g_can0_rx_flag = false;

void can0_init(void)
{
    can_parameter_struct            can_parameter;
    can_filter_parameter_struct     can_filter;

    can_struct_para_init(CAN_INIT_STRUCT, &can_parameter);
    can_struct_para_init(CAN_FILTER_STRUCT, &can_filter);
    can_deinit(CAN0);
    // RCU
    rcu_periph_clock_enable(RCU_CAN0);
    rcu_periph_clock_enable(RCU_GPIOB);
    // GPIO
    gpio_output_options_set(GPIOB, GPIO_OTYPE_PP, GPIO_OSPEED_50MHZ, GPIO_PIN_8 | GPIO_PIN_9);
    gpio_mode_set(GPIOB, GPIO_MODE_AF, GPIO_PUPD_NONE, GPIO_PIN_8 | GPIO_PIN_9);
    gpio_af_set(GPIOB, GPIO_AF_9, GPIO_PIN_8 | GPIO_PIN_9);
    // 基本参数配置：APB1 60MHz / 48 / (1+7+2) = 125kbps（240MHz 为主频，CAN 时钟是 AHB/4）
    can_parameter.time_triggered = DISABLE;
    can_parameter.auto_bus_off_recovery = ENABLE;
    can_parameter.auto_wake_up = DISABLE;
    /*
        串表：无节点 ACK 时不要无限重传
        指令流每个周期都会重新发包，丢掉一帧不影响控制；
        开着重传的话，总线只剩本节点时最后一帧会永久重试，看起来像“停不下来”
    */
    can_parameter.auto_retrans = DISABLE;
    can_parameter.rec_fifo_overwrite = DISABLE;
    can_parameter.trans_fifo_order = DISABLE;
    can_parameter.working_mode = CAN_NORMAL_MODE;
    can_parameter.resync_jump_width = CAN_BT_SJW_1TQ;
    can_parameter.time_segment_1 = CAN_BT_BS1_7TQ;
    can_parameter.time_segment_2 = CAN_BT_BS2_2TQ;
    can_parameter.prescaler = (uint16_t)(CAN0_PCLK_HZ / (CAN0_BAUDRATE * 10U));  /* 125k -> 48 */
    can_init(CAN0, &can_parameter);
    // 滤波器配置：全部接收
    can_filter.filter_number = 0;
    can_filter.filter_mode = CAN_FILTERMODE_MASK;
    can_filter.filter_bits = CAN_FILTERBITS_32BIT;
    can_filter.filter_list_high = 0x0000;
    can_filter.filter_list_low = 0x0000;
    can_filter.filter_mask_high = 0x0000;
    can_filter.filter_mask_low = 0x0000;
    can_filter.filter_fifo_number = CAN_FIFO0;
    can_filter.filter_enable = ENABLE;
    can_filter_init(&can_filter);
    // 中断配置
    nvic_irq_enable(CAN0_RX0_IRQn, 2, 2);
    can_interrupt_enable(CAN0, CAN_INT_RFNE0);
}

/*
    发送一帧标准数据帧
    id：11 位标准帧 ID；data/len：0~8 字节
    返回 1 发送成功，0 没有空邮箱（调用方自行决定是否丢弃本拍）
*/
uint8_t can0_send(uint32_t id, const uint8_t *data, uint8_t len)
{
    can_trasnmit_message_struct tx;          /* 库类型名拼写就是 trasnmit */
    uint8_t i;

    if (len > 8U)
    {
        len = 8U;
    }

    can_struct_para_init(CAN_TX_MESSAGE_STRUCT, &tx);

#if CAN0_USE_EXT_FRAME
    tx.tx_sfid = 0U;
    tx.tx_efid = (uint32_t)(id & 0x1FFFFFFFU);
    tx.tx_ff   = CAN_FF_EXTENDED;
#else
    tx.tx_sfid = (uint32_t)(id & 0x7FFU);
    tx.tx_efid = 0U;
    tx.tx_ff   = CAN_FF_STANDARD;
#endif

    tx.tx_ft   = CAN_FT_DATA;
    tx.tx_dlen = len;

    for (i = 0; i < len; i++)
    {
        tx.tx_data[i] = data[i];
    }

    return (can_message_transmit(CAN0, &tx) != CAN_NOMAILBOX) ? 1U : 0U;
}

/* -------------------- CAN0 接收环形缓冲（变长记录，避免丢帧） -------------------- */

/*
    中断写入格式（每条记录）：
        [len:1B] [id:4B 小端] [data:0~8B]
        len = 4 + dlen（即 ID + 数据的字节数）

    中断只负责写，主循环每次取一条记录；
    缓冲满则丢新帧并计数，不破坏已有数据。
*/
#define CAN0_RXBUF_SIZE         256U        /* 必须是 2 的幂 */
#define CAN0_RXBUF_MASK         (CAN0_RXBUF_SIZE - 1U)
#define CAN0_RX_REC_MAX         13U         /* len + id + 8 数据 */

static uint8_t  s_can_rxbuf[CAN0_RXBUF_SIZE];
static volatile uint16_t s_can_rx_wr = 0;   /* 中断写索引 */
static volatile uint16_t s_can_rx_rd = 0;   /* 主循环读索引 */
volatile uint32_t g_can0_rx_dropped = 0;    /* 缓冲满丢弃计数 */

/* 中断里调用：把一帧按“长度 + ID + 数据”写入环形缓冲 */
void can0_rx_queue_push(const can_receive_message_struct *msg)
{
    uint8_t  rec[CAN0_RX_REC_MAX];
    uint8_t  dlen;
    uint8_t  need;
    uint8_t  i;
    uint16_t used;
    uint16_t wr;
    uint32_t id;

    if (msg == 0)
    {
        return;
    }

    dlen = (msg->rx_dlen > 8U) ? 8U : msg->rx_dlen;
    need = (uint8_t)(5U + dlen);            /* 1 长度 + 4 ID + dlen 数据 */

    /* 空间不足（留 1 字节区分空/满）：丢弃本帧并计数 */
    used = (uint16_t)((s_can_rx_wr - s_can_rx_rd) & CAN0_RXBUF_MASK);
    if ((uint16_t)(CAN0_RXBUF_MASK - used) < need)
    {
        g_can0_rx_dropped++;
        return;
    }

    id = (msg->rx_ff == CAN_FF_EXTENDED) ? msg->rx_efid : msg->rx_sfid;

    rec[0] = (uint8_t)(4U + dlen);          /* 长度 = ID + 数据 */
    rec[1] = (uint8_t)(id & 0xFFU);
    rec[2] = (uint8_t)((id >> 8) & 0xFFU);
    rec[3] = (uint8_t)((id >> 16) & 0xFFU);
    rec[4] = (uint8_t)((id >> 24) & 0xFFU);
    for (i = 0; i < dlen; i++)
    {
        rec[5U + i] = msg->rx_data[i];
    }

    wr = s_can_rx_wr;
    for (i = 0; i < need; i++)
    {
        s_can_rxbuf[wr] = rec[i];
        wr = (uint16_t)((wr + 1U) & CAN0_RXBUF_MASK);
    }
    s_can_rx_wr = wr;
}

/*
    主循环调用：按长度取一条记录
    返回 1 取到一帧；0 缓冲空或记录尚未写完整
*/
uint8_t can0_rx_pop(can0_rx_frame_t *out)
{
    uint16_t avail;
    uint16_t rd;
    uint8_t  len;
    uint8_t  dlen;
    uint8_t  i;

    if (out == 0)
    {
        return 0U;
    }

    avail = (uint16_t)((s_can_rx_wr - s_can_rx_rd) & CAN0_RXBUF_MASK);
    if (avail < 1U)
    {
        return 0U;                          /* 空 */
    }

    rd = s_can_rx_rd;
    len = s_can_rxbuf[rd];

    if ((uint8_t)(len < 4U) || (uint8_t)(len > 12U))
    {
        /* 长度异常：丢 1 字节重找（正常不会发生） */
        s_can_rx_rd = (uint16_t)((rd + 1U) & CAN0_RXBUF_MASK);
        return 0U;
    }
    if ((uint16_t)(1U + len) > avail)
    {
        return 0U;                          /* 记录还没写完整 */
    }

    /* 跳过长度字节，读 ID（小端） */
    rd = (uint16_t)((rd + 1U) & CAN0_RXBUF_MASK);
    out->id = (uint32_t)s_can_rxbuf[rd]
            | ((uint32_t)s_can_rxbuf[(rd + 1U) & CAN0_RXBUF_MASK] << 8)
            | ((uint32_t)s_can_rxbuf[(rd + 2U) & CAN0_RXBUF_MASK] << 16)
            | ((uint32_t)s_can_rxbuf[(rd + 3U) & CAN0_RXBUF_MASK] << 24);
    rd = (uint16_t)((rd + 4U) & CAN0_RXBUF_MASK);

    dlen = (uint8_t)(len - 4U);
    out->dlen = dlen;
    for (i = 0; i < dlen; i++)
    {
        out->data[i] = s_can_rxbuf[rd];
        rd = (uint16_t)((rd + 1U) & CAN0_RXBUF_MASK);
    }

    s_can_rx_rd = rd;
    return 1U;
}
