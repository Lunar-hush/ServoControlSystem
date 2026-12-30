/**
    @copyright None
    @file      timer.c
    @author    grover
    @date      2023-07-31
    @brief     定时器初始化（仅 TIMER6：1ms 系统时基）
*/
#include <MyProject.h>

/*
    TIMER6：1ms 系统时基（全系统唯一的“时间心脏”）

    计数频率 = 120MHz / 120 = 1MHz（1us 一个计数）
    重装值    = 1000 → 每 1ms 中断一次
    中断里 g_tick_1ms++，即 g_tick_1ms 就是“开机以来的毫秒数”：
      - 主循环用它判定波形/上传节拍（周期来自 0x22 配置）
      - 反馈时间戳 fbMs 也基于它计算
*/
void timer6_init(unsigned char psc, unsigned short arr)
{
    // initialize RCU
    timer_internal_clock_config(TIMER6);
    rcu_periph_clock_enable(RCU_TIMER6);
    // initialize
    timer_parameter_struct timer_initpara;
    timer_deinit(TIMER6);
    timer_initpara.prescaler         = psc - 1;
    timer_initpara.alignedmode       = TIMER_COUNTER_EDGE;
    timer_initpara.counterdirection  = TIMER_COUNTER_UP;
    timer_initpara.period            = arr - 1;
    timer_initpara.clockdivision     = TIMER_CKDIV_DIV1;
    timer_init(TIMER6, &timer_initpara);
    timer_enable(TIMER6);
    // initialize NVIC
    timer_interrupt_enable(TIMER6, TIMER_INT_UP);
    nvic_irq_enable(TIMER6_IRQn, 2, 2);
}
