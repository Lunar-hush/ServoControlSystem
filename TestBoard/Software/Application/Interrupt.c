/**
    @copyright None
    @file      Interrupt.c
    @author    grover
    @date      2023-07-31
    @brief     中断服务程序：中断里只收数据/置标志，解析交给协议层
*/
#include <MyProject.h>

volatile unsigned int g_tick_1ms = 0;

/* ------------------------- 时基 ------------------------- */
/*!
 * TIMER6：psc=240、arr=1000 → 计数 1MHz、每 1ms 中断一次
 * g_tick_1ms 直接 ++（真正的 1ms 单位）
 * 下方 LED 心跳 500 次 = 500ms
 */
void TIMER6_IRQHandler(void)
{
    static unsigned short led_cnt = 0;

    if (SET == timer_interrupt_flag_get(TIMER6, TIMER_INT_FLAG_UP))
    {
        timer_interrupt_flag_clear(TIMER6, TIMER_INT_FLAG_UP);

        g_tick_1ms++;                               /* 1kHz 中断 = 1ms */

        /* Run_State 心跳：500ms 翻转一次 */
        if (++led_cnt >= 500)
        {
            led_cnt = 0;
            gpio_bit_toggle(GPIOE, GPIO_PIN_4);
        }
    }
}

/* ------------------------- USART0：上位机（DMA + 空闲中断） ------------------------- */
/*
    空闲中断说明：
      1. 总线上出现一个字节时间的空闲，说明“这一包数据发完了”
      2. 实际收到字节数 = 缓冲长度 - DMA 剩余传输数
      3. 关掉并复位 DMA，防止继续往缓冲里写（覆盖刚收到的数据）
      4. 置 rx_flag，主循环 Proto_Process() 取走数据后会重新 dma_start
    中断里只做“收尾 + 置标志”，不做协议解析，避免长时间占用中断
*/
void USART0_IRQHandler(void)
{
    if (SET == usart_interrupt_flag_get(USART0, USART_INT_FLAG_IDLE))
    {
        USART_DATA(USART0);             // 读数据寄存器清空闲标志

        // 上一帧还没取走时忽略，避免覆盖长度
        if (!g_uart0.rx_flag)
        {
            // 获取接收到的数据长度
            g_uart0.rx_len = UART_RX_Len - dma_transfer_number_get(DMA1, DMA_CH2);
            dma_channel_disable(DMA1, DMA_CH2);
            dma_deinit(DMA1, DMA_CH2);
            // 标志更新
            g_uart0.rx_flag = true;
        }
    }
}

// DMA1_CH7 发送完成：清标志并关闭通道，下一帧由协议层重新 dma_start
void DMA1_Channel7_IRQHandler(void)
{
    if (SET == dma_interrupt_flag_get(DMA1, DMA_CH7, DMA_INT_FLAG_FTF))
    {
        dma_interrupt_flag_clear(DMA1, DMA_CH7, DMA_INT_FLAG_FTF);
        dma_channel_disable(DMA1, DMA_CH7);
    }
}

/* ------------------------- USART1：RS422_0 ------------------------- */
// 发送完成
void DMA0_Channel6_IRQHandler(void)
{
    if (SET == dma_interrupt_flag_get(DMA0, DMA_CH6, DMA_INT_FLAG_FTF))
    {
        dma_interrupt_flag_clear(DMA0, DMA_CH6, DMA_INT_FLAG_FTF);
        dma_channel_disable(DMA0, DMA_CH6);
    }
}

// 空闲中断收帧（协议层处理后需重新 dma_start 才能继续接收）
void USART1_IRQHandler(void)
{
    if (SET == usart_interrupt_flag_get(USART1, USART_INT_FLAG_IDLE))
    {
        USART_DATA(USART1);
        // 获取接收到的数据长度
        g_rs422_0.rx_len = UART_RX_Len - dma_transfer_number_get(DMA0, DMA_CH5);
        dma_channel_disable(DMA0, DMA_CH5);
        dma_deinit(DMA0, DMA_CH5);
        // 标志更新
        g_rs422_0.rx_flag = true;
    }
}

/* ------------------------- USART2：RS485_0 ------------------------- */
void USART2_IRQHandler(void)
{
    if (SET == usart_interrupt_flag_get(USART2, USART_INT_FLAG_RBNE))
    {
        unsigned char dat = (uint8_t)usart_data_receive(USART2);

        // 协议层待补充：此处只做原始字节缓存，rx_len 由协议层清 0
        if (g_rs485_0.rx_len < UART_RX_Len)
        {
            g_rs485_0.rx[g_rs485_0.rx_len++] = dat;
        }
        else
        {
            g_rs485_0.rx_len = 0;
        }
    }
}

/* ------------------------- USART5：RS485_1 ------------------------- */
void USART5_IRQHandler(void)
{
    if (SET == usart_interrupt_flag_get(USART5, USART_INT_FLAG_RBNE))
    {
        unsigned char dat = (uint8_t)usart_data_receive(USART5);

        // 协议层待补充：此处只做原始字节缓存，rx_len 由协议层清 0
        if (g_rs485_1.rx_len < UART_RX_Len)
        {
            g_rs485_1.rx[g_rs485_1.rx_len++] = dat;
        }
        else
        {
            g_rs485_1.rx_len = 0;
        }
    }
}

/* ------------------------- CAN0 ------------------------- */
// 接收中断：FIFO 可能积压多帧，循环取出压入软件队列，避免被后续帧覆盖
void CAN0_RX0_IRQHandler(void)
{
    while (can_receive_message_length_get(CAN0, CAN_FIFO0) > 0U)
    {
        can_message_receive(CAN0, CAN_FIFO0, &g_can0_rx_msg);
        can0_rx_queue_push(&g_can0_rx_msg);
    }
    g_can0_rx_flag = true;      // 兼容旧标志（主循环也可据此快速判断）
}

/* ------------------------- 系统异常 ------------------------- */
void NMI_Handler(void)
{
}

void HardFault_Handler(void)
{
    /* if Hard Fault exception occurs, go to infinite loop */
    while (1)  {  }
}

void MemManage_Handler(void)
{
    /* if Memory Manage exception occurs, go to infinite loop */
    while (1) { }
}

void BusFault_Handler(void)
{
    /* if Bus Fault exception occurs, go to infinite loop */
    while (1)  { }
}

void UsageFault_Handler(void)
{
    /* if Usage Fault exception occurs, go to infinite loop */
    while (1)  { }
}

void DebugMon_Handler(void)
{
}

extern volatile unsigned int delay_cnt;
void SysTick_Handler(void)
{
    if (0U != delay_cnt)
    {
        delay_cnt--;
    }
}
