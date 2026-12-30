/**
    @copyright None
    @file      main.c
    @author    grover
    @date      2023-07-31
    @brief     中位机主程序：只做接口初始化，协议层待正式协议补充
*/
#include <MyProject.h>
#include <protocol.h>
#include <waveform.h>
#include <servo_link.h>

static void Hardware_Init(void);
static void Upload_Send(void);

volatile unsigned int delay_cnt;

/* 上传数据缓冲：[通道][生成指令/舵机反馈/电压/电流/温度] */
static int16_t s_upload[PROTO_CH_COUNT][5];

/*
    主流程：
      1. 设置中断优先级分组与 SysTick（1ms 时基，供 delay 与波形计时用）
      2. 初始化各硬件接口：指示灯 / 4 路串口 / CAN / DMA 参数 / TIMER6(100us)
      3. 先启动 USART0、RS422_0 的接收 DMA，之后由中断收帧
      4. 主循环：协议解析（Proto_Process） + 波形推进（Waveform_Process）
*/
int main(void)
{
    // 中断优先级分组
    nvic_priority_group_set(NVIC_PRIGROUP_PRE2_SUB2);
    ///<! systick : 1ms
    SysTick_Config(SystemCoreClock / 1000U);
    NVIC_SetPriority(SysTick_IRQn, 0x00U);

    // 硬件接口初始化
    Hardware_Init();

    // 协议状态初始化（参数配置清零，默认指令周期 5ms）
    Proto_Init();

    static uint8_t  s_was_running = 0;      /* 上一圈的运行状态（检测上升沿） */
    static uint32_t s_next_tick_ms = 0;     /* 下一拍的时间点（g_tick_1ms 基准） */

    while (1)
    {
        // 取走 USART0 收到的数据并解析（应答在本函数内通过 DMA 发出）
        Proto_Process();

        uint8_t now_running = Proto_IsRunning();

        /* 开始测试的瞬间：记录拍号/毫秒基准，下一拍从现在开始计 */
        if (now_running && (!s_was_running))
        {
            g_sl_tick = 0;                      /* 拍号从 0 开始 */
            g_sl_start_ms = g_tick_1ms;         /* 毫秒时间基准 */
            g_sl_fb_ms = 0;
            s_next_tick_ms = g_tick_1ms;        /* 立即执行第一拍 */
        }
        s_was_running = now_running;

        /*
            上传/波形节拍：用 1ms 软件时基（g_tick_1ms）判定，
            不再依赖 TIMER7 硬件周期（实测 5ms 档不准，会变成 1ms）。
            周期由 0x22 配置（1~255ms）。
        */
        if (now_running && ((int32_t)(g_tick_1ms - s_next_tick_ms) >= 0))
        {
            s_next_tick_ms = g_tick_1ms + (uint32_t)Proto_GetCycleMs();

            Waveform_Tick();        // 波形推进（未运行/已跑完则内部直接返回）

            // 把本拍生成的 6 通道指令一次性交给协议层（每拍只调一次）
            if (Proto_IsRunning() && (!Waveform_AllFinished()))
            {
                int16_t targets[PROTO_CH_COUNT];
                uint8_t ch;

                for (ch = 0; ch < PROTO_CH_COUNT; ch++)
                {
                    targets[ch] = Waveform_GetTarget(ch);
                }
                ServoLink_SendTargets(targets);
            }

            Upload_Send();          // 上传 0x02/0x11

            // 最大运行时间到（所有通道跑完）：自动回到停止态
            if (Proto_IsRunning() && Waveform_AllFinished())
            {
                Proto_StopLocal();
            }

            g_sl_tick++;            // 本拍结束，拍号 +1
        }

        // 处理待测设备回传数据（解析后更新遥测缓存）
        ServoLink_Poll();
    }
}

/*
    测试数据上传：由主循环按拍调用（周期来自 0x22 配置），发送 0x02/0x11
    通道内 5 个值：生成指令 / 位置反馈 / 电压 / 电流 / 温度
    后 4 项来自 ServoLink（待测设备回传），未收到时填 0
*/
static void Upload_Send(void)
{
    uint8_t ch;

    if ((!Proto_IsRunning()) || Waveform_AllFinished())
    {
        return;                                 /* 未运行或已跑完，不上传 */
    }

    for (ch = 0; ch < PROTO_CH_COUNT; ch++)
    {
        const servo_telemetry_t * tele = ServoLink_GetTelemetry(ch);

        s_upload[ch][0] = Waveform_GetTarget(ch);   /* 生成指令（0.01°） */

        if (tele->valid)
        {
            s_upload[ch][1] = tele->feedback;       /* 位置反馈（0.01°） */
            s_upload[ch][2] = tele->voltage;        /* 电压（0.01V） */
            s_upload[ch][3] = tele->current;        /* 电流（0.01A） */
            s_upload[ch][4] = tele->temp;           /* 温度（0.1℃） */
        }
        else
        {
            s_upload[ch][1] = 0;                    /* 尚未收到待测设备数据 */
            s_upload[ch][2] = 0;
            s_upload[ch][3] = 0;
            s_upload[ch][4] = 0;
        }
    }

    Proto_SendUpload(s_upload, g_sl_tick, g_sl_fb_ms);
}

// 接口初始化（与 mcu.pdf 原理图对应）
static void Hardware_Init(void)
{
    // 指示灯
    gpio_init();

    // 串口接口
    Uart0_Init(UART0_BAUDRATE);             // USART0   上位机（DMA1_CH2 + 空闲中断）
    Uart1_RS422_0_Init(RS422_0_BAUDRATE);   // USART1   RS422_0
    Uart2_RS485_0_Init(RS485_0_BAUDRATE);   // USART2   RS485_0
    Uart5_RS485_1_Init(RS485_1_BAUDRATE);   // USART5   RS485_1

    // CAN 接口
    can0_init();

    // DMA 参数
    dma_var_init();

    /*
        1ms 系统时基（g_tick_1ms）。
        实测本板 TIMER6 计数时钟为 120MHz：
        120MHz / 120 = 1MHz，ARR 1000 → 1kHz = 1ms
        （之前写 240 时实测只有 500Hz，fbMs 慢一倍）
    */
    timer6_init(120, 1000);

    // 与待测设备（下位机）的通信中间层
    ServoLink_Init();

    // USART0（上位机）接收 DMA 就绪
    dma_start(g_uart0_rx, g_uart0.rx, UART_RX_Len);

    // RS422_0 接收 DMA 就绪
    dma_start(g_rs422_0_rx, g_rs422_0.rx, UART_RX_Len);
}

void delay_1ms(unsigned int count)
{
    delay_cnt = count;

    while (0U != delay_cnt)
    {
    }
}
