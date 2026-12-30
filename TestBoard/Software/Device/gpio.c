/**
    @copyright None
    @file      gpio.c
    @author    grover
    @date      2023-08-08
    @brief     GPIO 初始化（mcu.pdf：Run_State 指示灯 PE4、USB_RST PE9）
*/
#include <MyProject.h>

// 指示灯：PE4 = Run_State（TIMER6 中断里 500ms 翻转一次，用作运行心跳）
#define LED_RUN_PORT        GPIOE
#define LED_RUN_PIN         GPIO_PIN_4

// CP2102N 复位：PE9 = USB_RST -> CP2102N RSTb（板上 4.7K 上拉到 VDD_CP2102）
// 上电明确输出高电平，确保 USB 转串口芯片处于工作状态
#define USB_RST_PORT        GPIOE
#define USB_RST_PIN         GPIO_PIN_9

void gpio_init(void)
{
    rcu_periph_clock_enable(RCU_GPIOE);

    // 指示灯
    gpio_mode_set(LED_RUN_PORT, GPIO_MODE_OUTPUT, GPIO_PUPD_NONE, LED_RUN_PIN);
    gpio_output_options_set(LED_RUN_PORT, GPIO_OTYPE_PP, GPIO_OSPEED_25MHZ, LED_RUN_PIN);
    gpio_bit_reset(LED_RUN_PORT, LED_RUN_PIN);

    // 释放 CP2102N 复位
    gpio_mode_set(USB_RST_PORT, GPIO_MODE_OUTPUT, GPIO_PUPD_NONE, USB_RST_PIN);
    gpio_output_options_set(USB_RST_PORT, GPIO_OTYPE_PP, GPIO_OSPEED_25MHZ, USB_RST_PIN);
    gpio_bit_set(USB_RST_PORT, USB_RST_PIN);
}
