/**
 * @copyright None
 * @file      dma.c
 * @author    grover
 * @date      2023-08-15
 * @brief     串口 DMA 收发控制（USART0 上位机 / USART1 RS422_0）
 */
#include <MyProject.h>

static dma_single_data_parameter_struct dma_init_struct;

static dma_control_def uart_frame[4];

// 控制接口
const dma_control_def * g_uart0_tx = &uart_frame[0];
const dma_control_def * g_uart0_rx = &uart_frame[1];
const dma_control_def * g_rs422_0_tx = &uart_frame[2];
const dma_control_def * g_rs422_0_rx = &uart_frame[3];

void dma_var_init(void)
{
    // DMA Common parameters
    dma_single_data_para_struct_init(&dma_init_struct);
    dma_init_struct.periph_inc = DMA_PERIPH_INCREASE_DISABLE;
    dma_init_struct.memory_inc = DMA_MEMORY_INCREASE_ENABLE;
    dma_init_struct.periph_memory_width = DMA_MEMORY_WIDTH_8BIT;
    dma_init_struct.circular_mode = DMA_CIRCULAR_MODE_DISABLE;
    dma_init_struct.priority = DMA_PRIORITY_MEDIUM;
    // USART0 Transmit Init（DMA1_CH7 / SPB=4）
    uart_frame[0].usart_periph = USART0;
    uart_frame[0].dir = DMA_MEMORY_TO_PERIPH;
    uart_frame[0].channelx = DMA_CH7;
    uart_frame[0].dma_periph = DMA1;
    uart_frame[0].sub_periph = DMA_SUBPERI4;
    // USART0 Receive Init（DMA1_CH2 / SPB=4）
    uart_frame[1].usart_periph = USART0;
    uart_frame[1].dir = DMA_PERIPH_TO_MEMORY;
    uart_frame[1].channelx = DMA_CH2;
    uart_frame[1].dma_periph = DMA1;
    uart_frame[1].sub_periph = DMA_SUBPERI4;
    // USART1 Transmit Init
    uart_frame[2].usart_periph = USART1;
    uart_frame[2].dir = DMA_MEMORY_TO_PERIPH;
    uart_frame[2].channelx = DMA_CH6;
    uart_frame[2].dma_periph = DMA0;
    uart_frame[2].sub_periph = DMA_SUBPERI4;
    // USART1 Receive Init
    uart_frame[3].usart_periph = USART1;
    uart_frame[3].dir = DMA_PERIPH_TO_MEMORY;
    uart_frame[3].channelx = DMA_CH5;
    uart_frame[3].dma_periph = DMA0;
    uart_frame[3].sub_periph = DMA_SUBPERI4;
}

// 启动DMA传输
void dma_start(const dma_control_def * dma_control, void * addr, unsigned short len)
{
    // 等待传输完成
    if (dma_flag_get(dma_control->dma_periph, dma_control->channelx, DMA_FLAG_FTF) == RESET)
    { while (dma_transfer_number_get(dma_control->dma_periph, dma_control->channelx)) {};}

    // 写入传输参数
    dma_init_struct.periph_addr = ((unsigned int)&USART_DATA(dma_control->usart_periph)) ;
    dma_init_struct.memory0_addr = (unsigned int)addr;
    dma_init_struct.direction = dma_control->dir;
    dma_init_struct.number = len;
    // 参数配置
    dma_single_data_mode_init(dma_control->dma_periph, dma_control->channelx, &dma_init_struct);
    // 外设重新连接
    dma_channel_subperipheral_select(dma_control->dma_periph, dma_control->channelx, dma_control->sub_periph);
    // 通道使能
    dma_channel_enable(dma_control->dma_periph, dma_control->channelx);
}
