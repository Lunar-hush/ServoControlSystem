/**
    @copyright None
    @file      uart.c
    @author    grover
    @date      2023-07-31
    @brief     串口接口初始化（按 mcu.pdf：USART0 / USART1-RS422_0 / USART2-RS485_0 / USART5-RS485_1）
*/
#include <MyProject.h>

uart_port_def g_uart0;      // USART0
uart_port_def g_rs422_0;    // USART1
uart_port_def g_rs485_0;    // USART2
uart_port_def g_rs485_1;    // USART5

/*
    USART0：PB6(TX) / PB7(RX)，TTL 电平，上位机接口
    接收：DMA1_CH2 + 空闲中断；发送：DMA1_CH7 + 发送完成中断
*/
void Uart0_Init(unsigned int baudrate)
{
    // RCU
    rcu_periph_clock_enable(RCU_GPIOB);
    rcu_periph_clock_enable(RCU_USART0);
    rcu_periph_clock_enable(RCU_DMA1);      // USART0 的 DMA 请求固定在 DMA1
    // GPIO - TX/RX
    gpio_af_set(GPIOB, GPIO_AF_7, GPIO_PIN_6 | GPIO_PIN_7);
    gpio_mode_set(GPIOB, GPIO_MODE_AF, GPIO_PUPD_PULLUP, GPIO_PIN_6 | GPIO_PIN_7);
    gpio_output_options_set(GPIOB, GPIO_OTYPE_PP, GPIO_OSPEED_50MHZ, GPIO_PIN_6 | GPIO_PIN_7);
    // USART
    usart_deinit(USART0);
    usart_baudrate_set(USART0, baudrate);
    usart_parity_config(USART0, USART_PM_NONE);
    usart_word_length_set(USART0, USART_WL_8BIT);
    usart_stop_bit_set(USART0, USART_STB_1BIT);
    usart_receive_config(USART0, USART_RECEIVE_ENABLE);
    usart_transmit_config(USART0, USART_TRANSMIT_ENABLE);
    usart_dma_receive_config(USART0, USART_RECEIVE_DMA_ENABLE);
    usart_dma_transmit_config(USART0, USART_TRANSMIT_DMA_ENABLE);
    // INTERRUPT（空闲中断收帧，DMA 通道由 dma_start 启动）
    usart_interrupt_enable(USART0, USART_INT_IDLE);
    nvic_irq_enable(USART0_IRQn, 2, 2);
    // DMA 发送完成中断（清标志/停通道，下一帧由主循环重新启动）
    dma_interrupt_enable(DMA1, DMA_CH7, DMA_CHXCTL_FTFIE);
    nvic_irq_enable(DMA1_Channel7_IRQn, 2, 2);
    // START
    usart_enable(USART0);
}

/*
    USART1：RS422_0，PD5(TX) / PD6(RX) -> ADM3490 全双工
    DMA 收发：TX = DMA0_CH6，RX = DMA0_CH5，接收由 IDLE 中断收帧
*/
void Uart1_RS422_0_Init(unsigned int baudrate)
{
    // RCU
    rcu_periph_clock_enable(RCU_GPIOD);
    rcu_periph_clock_enable(RCU_USART1);
    rcu_periph_clock_enable(RCU_DMA0);
    // GPIO - TX/RX
    gpio_af_set(GPIOD, GPIO_AF_7, GPIO_PIN_5 | GPIO_PIN_6);
    gpio_mode_set(GPIOD, GPIO_MODE_AF, GPIO_PUPD_PULLUP, GPIO_PIN_5 | GPIO_PIN_6);
    gpio_output_options_set(GPIOD, GPIO_OTYPE_PP, GPIO_OSPEED_50MHZ, GPIO_PIN_5 | GPIO_PIN_6);
    // USART
    usart_deinit(USART1);
    usart_baudrate_set(USART1, baudrate);
    usart_parity_config(USART1, USART_PM_NONE);
    usart_word_length_set(USART1, USART_WL_8BIT);
    usart_stop_bit_set(USART1, USART_STB_1BIT);
    usart_receive_config(USART1, USART_RECEIVE_ENABLE);
    usart_transmit_config(USART1, USART_TRANSMIT_ENABLE);
    usart_dma_transmit_config(USART1, USART_TRANSMIT_DMA_ENABLE);
    usart_dma_receive_config(USART1, USART_RECEIVE_DMA_ENABLE);
    // INTERRUPT
    usart_interrupt_enable(USART1, USART_INT_IDLE);
    dma_interrupt_enable(DMA0, DMA_CH6, DMA_CHXCTL_FTFIE);
    nvic_irq_enable(USART1_IRQn, 2, 2);
    nvic_irq_enable(DMA0_Channel6_IRQn, 2, 2);
    // START
    usart_enable(USART1);
}

/*
    USART2：RS485_0，PD8(TX) / PD9(RX)，方向控制 RS485_0_DE = PD10
*/
void Uart2_RS485_0_Init(unsigned int baudrate)
{
    // RCU
    rcu_periph_clock_enable(RCU_GPIOD);
    rcu_periph_clock_enable(RCU_USART2);
    // GPIO - TX/RX
    gpio_af_set(GPIOD, GPIO_AF_7, GPIO_PIN_8 | GPIO_PIN_9);
    gpio_mode_set(GPIOD, GPIO_MODE_AF, GPIO_PUPD_PULLUP, GPIO_PIN_8 | GPIO_PIN_9);
    gpio_output_options_set(GPIOD, GPIO_OTYPE_PP, GPIO_OSPEED_50MHZ, GPIO_PIN_8 | GPIO_PIN_9);
    // GPIO - DE（默认低：接收态；发送前由协议层拉高）
    gpio_mode_set(GPIOD, GPIO_MODE_OUTPUT, GPIO_PUPD_PULLDOWN, GPIO_PIN_10);
    gpio_output_options_set(GPIOD, GPIO_OTYPE_PP, GPIO_OSPEED_50MHZ, GPIO_PIN_10);
    gpio_bit_reset(GPIOD, GPIO_PIN_10);
    // USART
    usart_deinit(USART2);
    usart_baudrate_set(USART2, baudrate);
    usart_parity_config(USART2, USART_PM_NONE);
    usart_word_length_set(USART2, USART_WL_8BIT);
    usart_stop_bit_set(USART2, USART_STB_1BIT);
    usart_receive_config(USART2, USART_RECEIVE_ENABLE);
    usart_transmit_config(USART2, USART_TRANSMIT_ENABLE);
    // INTERRUPT
    usart_interrupt_enable(USART2, USART_INT_RBNE);
    nvic_irq_enable(USART2_IRQn, 2, 2);
    // START
    usart_enable(USART2);
}

/*
    USART5：RS485_1（原理图网络 DATA），PA11(TX) / PA12(RX)，方向控制 USART5_EN = PA10
*/
void Uart5_RS485_1_Init(unsigned int baudrate)
{
    // RCU
    rcu_periph_clock_enable(RCU_GPIOA);
    rcu_periph_clock_enable(RCU_USART5);
    // GPIO - TX/RX
    gpio_af_set(GPIOA, GPIO_AF_8, GPIO_PIN_11 | GPIO_PIN_12);
    gpio_mode_set(GPIOA, GPIO_MODE_AF, GPIO_PUPD_PULLUP, GPIO_PIN_11 | GPIO_PIN_12);
    gpio_output_options_set(GPIOA, GPIO_OTYPE_PP, GPIO_OSPEED_50MHZ, GPIO_PIN_11 | GPIO_PIN_12);
    // GPIO - EN（默认低：接收态）
    gpio_mode_set(GPIOA, GPIO_MODE_OUTPUT, GPIO_PUPD_PULLDOWN, GPIO_PIN_10);
    gpio_output_options_set(GPIOA, GPIO_OTYPE_PP, GPIO_OSPEED_50MHZ, GPIO_PIN_10);
    gpio_bit_reset(GPIOA, GPIO_PIN_10);
    // USART
    usart_deinit(USART5);
    usart_baudrate_set(USART5, baudrate);
    usart_parity_config(USART5, USART_PM_NONE);
    usart_word_length_set(USART5, USART_WL_8BIT);
    usart_stop_bit_set(USART5, USART_STB_1BIT);
    usart_receive_config(USART5, USART_RECEIVE_ENABLE);
    usart_transmit_config(USART5, USART_TRANSMIT_ENABLE);
    // INTERRUPT
    usart_interrupt_enable(USART5, USART_INT_RBNE);
    nvic_irq_enable(USART5_IRQn, 2, 2);
    // START
    usart_enable(USART5);
}



