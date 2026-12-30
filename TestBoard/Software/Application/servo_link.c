/**
    @copyright None
    @file      servo_link.c
    @brief     中位机 <-> 被测设备 通信中间层（总线初始化 / 遥测缓存 / 反馈接收）

    ★ 下发协议不在这里，请到 dev_proto.c 实现：
        DevProto_SendCan / DevProto_SendRs422

    总线选择：servo_link.h 的 SERVO_BUS_SELECT
        SERVO_BUS_CAN      CAN0  PB8/PB9（扩展帧）
        SERVO_BUS_RS422    USART1 PD5/PD6（ADM3490，DMA 收发）
*/
#include <MyProject.h>

#include "servo_link.h"
#include "dev_proto.h"

/* 6 个通道的遥测缓存 */
static servo_telemetry_t s_tele[PROTO_CH_COUNT];

/* 上传帧时间戳：指令拍号 / 反馈毫秒时刻（0x01 时由 main 清零/记录基准） */
volatile uint32_t g_sl_tick = 0;
volatile uint32_t g_sl_start_ms = 0;
volatile uint32_t g_sl_fb_ms = 0;

/* ---------------------------- 初始化 ---------------------------- */

void ServoLink_Init(void)
{
    uint8_t ch;

    for (ch = 0; ch < PROTO_CH_COUNT; ch++)
    {
        s_tele[ch].feedback = 0;
        s_tele[ch].voltage  = 0;
        s_tele[ch].current  = 0;
        s_tele[ch].temp     = 0;
        s_tele[ch].valid    = 0;
    }

#if (SERVO_BUS_SELECT == SERVO_BUS_CAN)
    can0_init();
#else
    Uart1_RS422_0_Init(RS422_0_BAUDRATE);
    dma_start(g_rs422_0_rx, g_rs422_0.rx, UART_RX_Len);     /* 启动接收 DMA */
#endif
}

/* ---------------------------- 下发 ---------------------------- */

void ServoLink_SendTargets(const int16_t targets[PROTO_CH_COUNT])
{
    if (targets == 0)
    {
        return;
    }

#if (SERVO_BUS_SELECT == SERVO_BUS_CAN)
    DevProto_SendCan(targets);          /* 每拍只调一次，协议层自己拆帧 */
#else
    DevProto_SendRs422(targets);        /* 每拍只调一次，6 通道一帧发完 */
#endif
}

/* ---------------------------- 反馈接收 ---------------------------- */

void ServoLink_Poll(void)
{
#if (SERVO_BUS_SELECT == SERVO_BUS_CAN)
    {
        can0_rx_frame_t f;

        /* 每次调用只取一条记录（按长度读取）；主循环会反复进入本函数，
           自然把积压的帧一帧一帧处理完 */
        if (can0_rx_pop(&f))
        {
            DevProto_RecvCan(f.id, f.data, f.dlen);
        }
        g_can0_rx_flag = false;
    }
#else
    {
        if (!g_rs422_0.rx_flag)
        {
            return;
        }
        g_rs422_0.rx_flag = false;

        /* 整段字节流交给协议层组帧解析 */
        DevProto_RecvRs422(g_rs422_0.rx, g_rs422_0.rx_len);

        g_rs422_0.rx_len = 0;
        dma_start(g_rs422_0_rx, g_rs422_0.rx, UART_RX_Len); /* 重启接收 */
    }
#endif
}

/* ---------------------------- 遥测访问 ---------------------------- */

void ServoLink_UpdateTelemetry(uint8_t ch, int16_t feedback,
                               int16_t voltage, int16_t current, int16_t temp)
{
    if (ch >= PROTO_CH_COUNT)
    {
        return;
    }

    s_tele[ch].feedback = feedback;
    s_tele[ch].voltage  = voltage;
    s_tele[ch].current  = current;
    s_tele[ch].temp     = temp;
    s_tele[ch].valid    = 1;

    /*
        记下这帧反馈的真实毫秒时刻（相对开始测试）。
        精度 1ms，不受指令周期长短影响；上位机按这个时刻画反馈点。
    */
    g_sl_fb_ms = g_tick_1ms - g_sl_start_ms;
}

const servo_telemetry_t * ServoLink_GetTelemetry(uint8_t ch)
{
    static const servo_telemetry_t empty = {0, 0, 0, 0, 0};

    return (ch < PROTO_CH_COUNT) ? &s_tele[ch] : &empty;
}

servo_bus_type_t ServoLink_Bus(void)
{
    return (servo_bus_type_t)SERVO_BUS_SELECT;
}
