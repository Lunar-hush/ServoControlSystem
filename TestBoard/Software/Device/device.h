/**
    @copyright None
    @file      device.h
    @author    grover
    @date      2023-08-08
    @brief     板级接口定义（与 mcu.pdf 原理图一一对应，只保留接口初始化）
*/
#ifndef __DEVICE_H_
#define __DEVICE_H_

#include <stdbool.h>
#include "gd32f4xx_dma.h"
#include "gd32f4xx_can.h"

/* ------------------------- 波特率配置（协议确定后按需修改） ------------------------- */
#define UART0_BAUDRATE      921600U     // USART0  上位机  PB6/PB7  921600-8-N-1
#define RS422_0_BAUDRATE    921600U     // USART1  RS422_0  PD5/PD6  -> ADM3490
#define RS485_0_BAUDRATE    460800U     // USART2  RS485_0  PD8/PD9  -> RS485_0_DE(PD10)
#define RS485_1_BAUDRATE    460800U     // USART5  RS485_1  PA11/PA12 -> USART5_EN(PA10)

/* USART0 收发测试开关（串口助手 921600,8,N,1；正式协议接入后可置 0） */
#define UART0_TEST_ENABLE   1

/* ------------------------- 缓冲区配置 ------------------------- */
#define UART_RX_Len         256         // 串口接收缓冲区长度（需容纳 0x22 参数帧 109B）
#define UART_TX_Len         128         // 串口发送缓冲区长度

/*
    串口端口控制块
    USART0：DMA 接收 + 空闲中断收帧；其余串口：RBNE 中断逐字节收
    中断只负责收数据/置标志，协议层从 rx/rx_len/rx_flag 取数据后自行清标志
*/
typedef struct
{
    unsigned char rx[UART_RX_Len];      // 接收缓冲区
    unsigned char tx[UART_TX_Len];      // 发送缓冲区
    volatile unsigned short rx_len;     // 已接收字节数
    volatile bool rx_flag;              // 接收完成标志（协议层处理后清零）
} uart_port_def;

extern uart_port_def g_uart0;           // USART0
extern uart_port_def g_rs422_0;         // USART1 RS422_0
extern uart_port_def g_rs485_0;         // USART2 RS485_0
extern uart_port_def g_rs485_1;         // USART5 RS485_1

/* ------------------------- DMA 通道控制 ------------------------- */
typedef struct
{
    unsigned int usart_periph;
    unsigned int dma_periph;
    unsigned int dir;
    dma_channel_enum channelx;
    dma_subperipheral_enum sub_periph;
} dma_control_def;

extern const dma_control_def * g_uart0_tx;     // USART0 TX -> DMA1_CH7
extern const dma_control_def * g_uart0_rx;     // USART0 RX -> DMA1_CH2
extern const dma_control_def * g_rs422_0_tx;
extern const dma_control_def * g_rs422_0_rx;

/* ------------------------- CAN0 接收 ------------------------- */
extern can_receive_message_struct g_can0_rx_msg;   // 最近一帧
extern volatile bool g_can0_rx_flag;               // 接收完成标志

/* ------------------------- 时基 ------------------------- */
extern volatile uint32_t g_tick_1ms;                 // 1ms 系统时基（TIMER6 递增：节拍/时间戳共用）

/* ------------------------- 接口初始化 ------------------------- */
void gpio_init(void);

void Uart0_Init(unsigned int baudrate);
void Uart1_RS422_0_Init(unsigned int baudrate);
void Uart2_RS485_0_Init(unsigned int baudrate);
void Uart5_RS485_1_Init(unsigned int baudrate);

/* USART0 收发测试（串口助手 921600,8,N,1） */
void Uart0_Test_Start(void);
void Uart0_Test_Process(void);

void can0_init(void);

/*! 发送一帧标准/扩展数据帧（id 随 CAN0_USE_EXT_FRAME，data 0~8 字节）；返回 1 成功、0 无空邮箱 */
uint8_t can0_send(uint32_t id, const uint8_t *data, uint8_t len);

/* ---- CAN0 接收环形缓冲（中断写、主循环读，避免丢帧） ----
       缓冲内每条记录格式：[len:1B] [id:4B 小端] [data:0~8B]
       len = 4 + dlen */
typedef struct
{
    uint32_t id;        /* 已按帧格式取好的 ID（扩展帧为 29 位） */
    uint8_t  dlen;      /* 数据长度 0~8 */
    uint8_t  data[8];
} can0_rx_frame_t;

/*! 中断里调用：把一帧按“长度 + ID + 数据”写入缓冲（满则丢弃并计数） */
void can0_rx_queue_push(const can_receive_message_struct *msg);

/*! 主循环调用：按长度取一条记录，返回 1 取到；0 空或未写完整 */
uint8_t can0_rx_pop(can0_rx_frame_t *out);

/*! 缓冲满导致丢弃的帧数（排查用） */
extern volatile uint32_t g_can0_rx_dropped;

void dma_var_init(void);
void dma_start(const dma_control_def * dma_control, void * addr, unsigned short len);

void timer6_init(unsigned char psc, unsigned short arr);

#endif
