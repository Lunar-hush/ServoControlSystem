#ifndef DEV_PROTO_H
#define DEV_PROTO_H

#include <stdint.h>

#include "servo_link.h"     /* servo_telemetry_t / ServoLink_UpdateTelemetry */

/*
    ============================================================
    被测设备协议层（空壳函数，协议全部由你填写）

    一、运动控制（已有）
        DevProto_SendCan / SendRs422      下发指令角度
        DevProto_RecvCan / RecvRs422      接收反馈（解析后调 ServoLink_UpdateTelemetry）

    二、参数装订（本组为空壳，收到 0x03 命令时被调用）
        DevProto_ReadPiParam(loop)               读 PI 参数
        DevProto_WritePiParam(loop,kp,ki,kd)     写 PI 参数
        DevProto_SetLoop(loop)                   设置当前环路
        DevProto_Enable() / Disable()            使能 / 失能
        DevProto_RotorAlign()                    转子定位（相位对齐）
        DevProto_GetRotorPos()                   获取转子位置

        loop：0 位置环 / 1 速度环 / 2 电流环
        KP/KI/KD 单位为“放大 1000 倍”的整数（1.5 → 1500）

    三、把结果回给上位机（在被测设备回复后调用）
        Proto_SendPiParam(loop, kp, ki, kd)      → 0x03/0x81（界面自动回填）
        Proto_SendRotorPos(pos)                  → 0x03/0x82（pos 单位 0.01°）
    ============================================================
*/

/* ---- 运动控制 ---- */

/*!
 * 下发 6 通道指令（每个指令周期只调一次）
 * targets：通道 0~5 目标值（0.01°）
 *   RS422：可在一帧内发完 6 通道
 *   CAN：  单帧数据段最多 8 字节（4 通道），可自行拆成两帧
 */
void DevProto_SendCan(const int16_t targets[PROTO_CH_COUNT]);
void DevProto_SendRs422(const int16_t targets[PROTO_CH_COUNT]);

/*!
 * 查询一帧反馈（收到 0x01 开始指令时调用一次）
 * 目的：开始后 30ms 内先让设备回一帧，使第一帧上传就带真实反馈
 * 设备应答后由 RecvCan / RecvRs422 解析并调 ServoLink_UpdateTelemetry()
 */
void DevProto_QueryFeedback(void);
void DevProto_RecvCan(uint32_t id, const uint8_t *data, uint8_t len);
void DevProto_RecvRs422(const uint8_t *buf, uint16_t len);

/* ---- 参数装订（空壳，内部注释有示例） ---- */
void DevProto_ReadPiParam(uint8_t loop);
void DevProto_WritePiParam(uint8_t loop, int32_t kp, int32_t ki, int32_t kd);
void DevProto_SetLoop(uint8_t loop);
void DevProto_Enable(void);
void DevProto_Disable(void);
void DevProto_RotorAlign(void);
void DevProto_GetRotorPos(void);

#endif /* DEV_PROTO_H */
