#ifndef SERVO_LINK_H
#define SERVO_LINK_H

#include <stdint.h>

#include "protocol.h"       /* PROTO_CH_COUNT */

/*
    中位机 <-> 被测设备 通信中间层（总线可切换）

    ★ 换项目时只需要改下面一行：SERVO_BUS_SELECT
        SERVO_BUS_CAN      CAN0，PB8/PB9，扩展帧（下发协议在 dev_proto.c）
        SERVO_BUS_RS422    USART1，PD5/PD6（ADM3490 全双工，下发协议在 dev_proto.c）

    下发协议：请到 dev_proto.c 实现 DevProto_SendCan / DevProto_SendRs422
    波特率：device.h 的 RS422_0_BAUDRATE；can.c 的 CAN0_BAUDRATE
*/
typedef enum
{
    SERVO_BUS_NONE = 0,
    SERVO_BUS_CAN,          /* CAN0  PB8/PB9，扩展帧 */
    SERVO_BUS_RS422         /* USART1 PD5/PD6（ADM3490） */
} servo_bus_type_t;

/* ★★★ 项目切换点：选择与被测设备通信的总线 ★★★ */
#ifndef SERVO_BUS_SELECT
#define SERVO_BUS_SELECT        SERVO_BUS_CAN
#endif

/*! 单通道遥测（字段与 0x02/0x11 上传帧完全一致） */
typedef struct
{
    int16_t feedback;   /* 位置反馈   0.01° */
    int16_t voltage;    /* 母线电压   0.01V */
    int16_t current;    /* 电流       0.01A */
    int16_t temp;       /* 温度       0.1℃  */
    uint8_t valid;      /* 是否收到过有效数据（0 时上传帧填 0） */
} servo_telemetry_t;

/*! 初始化所选总线（Hardware_Init 里调用一次） */
void ServoLink_Init(void);

/*! 主循环轮询：处理被测设备回传数据 */
void ServoLink_Poll(void);

/*!
 * 把本拍生成的 6 通道指令一次性交给协议层（每个指令周期只调用一次）
 * targets：通道 0~5 的目标值（0.01°）
 * 协议层在 DevProto_SendCan / DevProto_SendRs422 里自行决定组几帧：
 *   RS422：6 通道可一帧发完（如 AA 55 + 6×int16 + SUM）
 *   CAN：  数据段最多 8 字节 = 4 通道，可自行拆成两帧
 */
void ServoLink_SendTargets(const int16_t targets[PROTO_CH_COUNT]);

/*!
 * 更新某通道遥测（一般由本模块解析后调用；也可外部直接调用）
 * 单位：反馈 0.01°、电压 0.01V、电流 0.01A、温度 0.1℃
 */
void ServoLink_UpdateTelemetry(uint8_t ch, int16_t feedback,
                               int16_t voltage, int16_t current, int16_t temp);

/*! 取某通道遥测（上传帧组包用） */
const servo_telemetry_t * ServoLink_GetTelemetry(uint8_t ch);

/*! 当前使用的总线类型 */
servo_bus_type_t ServoLink_Bus(void);

/* ---- 0x11 上传帧时间戳（反馈对齐用，0x01 开始时清零） ---- */

/*! 当前指令拍号：每完成一拍 +1，延迟窗口内不递增 */
extern volatile uint32_t g_sl_tick;

/*! 开始测试时的毫秒基准（main 在 0x01 时记录 g_tick_1ms） */
extern volatile uint32_t g_sl_start_ms;

/*! 最近一次收到反馈时的毫秒时刻（相对 g_sl_start_ms，精度 1ms） */
extern volatile uint32_t g_sl_fb_ms;

#endif /* SERVO_LINK_H */
