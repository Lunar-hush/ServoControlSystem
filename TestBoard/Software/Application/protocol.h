/**
    @copyright None
    @file      protocol.h
    @date      2026-12-07
    @brief     上位机串口协议解析（USART0，对应《舵系统软件协议定义表V2.0》）

    帧结构：帧头 2B(0xAA 0x55) -> 一级功能码 1B -> 二级功能码 1B
            -> 长度 1B（数据段字节数）-> 数据 xB -> 校验 1B（累加和取低字节）
    字节序：小端；通道固定 6 个，顺序为通道1~通道6。
*/
#ifndef __PROTOCOL_H_
#define __PROTOCOL_H_

#include <stdint.h>
#include <stdbool.h>

/* ------------------------- 协议常量 ------------------------- */
#define PROTO_HEAD0             0xAA
#define PROTO_HEAD1             0x55
#define PROTO_FUNC_SYS          0x02    // 一级功能码：系统测试（上位机下发）
#define PROTO_FUNC_TUNE         0x03    // 一级功能码：参数装订（上位机下发 / 中位机回读）
#define PROTO_F1_REPLY          0xF0    // 一级功能码：通用回应（下位机上传）
#define PROTO_F2_REPLY          0xC0    // 二级功能码：通用回应

#define PROTO_F2_START          0x01    // 开始测试
#define PROTO_F2_STOP           0x02    // 停止测试
#define PROTO_F2_FINISH         0x0F    // 测试结束通知（下位机->上位机）
#define PROTO_F2_UPLOAD         0x11    // 测试数据上传（下位机->上位机）
#define PROTO_F2_REALTIME       0x21    // 实时目标位置
#define PROTO_F2_CONFIG         0x22    // 完整参数配置
#define PROTO_F2_READ_CONFIG    0x23    // 读取当前配置
#define PROTO_F2_ACK            0xA0    // 应答

/* 应答结果码 */
#define PROTO_ACK_OK            0       // 成功
#define PROTO_ACK_LEN_ERR       1       // 长度错 / 当前状态不允许
#define PROTO_ACK_SUM_ERR       2       // 校验错
#define PROTO_ACK_MODE_ERR      3       // 二级功能码不支持 / 模式非法
#define PROTO_ACK_RANGE_ERR     4       // 参数越界

/*
    一级功能码 + 二级功能码 合并后的命令字
    switch 时直接写 0x0201 这种形式，与协议表逐行对应，看起来直观
*/
#define PROTO_CMD_START         0x0201u // 0x02/0x01 开始测试
#define PROTO_CMD_STOP          0x0202u // 0x02/0x02 停止测试
#define PROTO_CMD_FINISH        0x020Fu // 0x02/0x0F 测试结束通知（下位机->上位机）
#define PROTO_CMD_UPLOAD        0x0211u // 0x02/0x11 测试数据上传（下位机->上位机）
#define PROTO_CMD_REALTIME      0x0221u // 0x02/0x21 实时目标位置
#define PROTO_CMD_CONFIG        0x0222u // 0x02/0x22 完整参数配置
#define PROTO_CMD_READ_CONFIG   0x0223u // 0x02/0x23 读取当前配置
#define PROTO_CMD_ACK           0x02A0u // 0x02/0xA0 应答（已由 0xF0/0xC0 通用回应取代）
#define PROTO_CMD_REPLY         0xF0C0u // 0xF0/0xC0 通用回应（下位机->上位机）

/* ---- 参数装订 0x03 ---- */
#define PROTO_CMD_TUNE_READ_PI   0x0301u // 读 PI 参数（data: loop）
#define PROTO_CMD_TUNE_WRITE_PI  0x0302u // 写 PI 参数（data: loop + kp/ki/kd 各 int32）
#define PROTO_CMD_TUNE_SET_LOOP  0x0303u // 设置当前环路（data: loop）
#define PROTO_CMD_TUNE_ENABLE    0x0304u // 使能
#define PROTO_CMD_TUNE_DISABLE   0x0305u // 失能
#define PROTO_CMD_TUNE_ALIGN     0x0306u // 转子定位（相位对齐）
#define PROTO_CMD_TUNE_GET_ROTOR 0x0307u // 获取转子位置
#define PROTO_F2_PI_REPORT       0x81U  // 上行：PI 参数回读（同写入布局）
#define PROTO_F2_ROTOR_REPORT    0x82U  // 上行：转子位置（int32，0.01°）

#define PROTO_CH_COUNT          6       // 固定 6 通道
#define PROTO_CH_BYTES          17      // 模式 1B + P1~P8 各 2B
#define PROTO_CFG_PAYLOAD_LEN   103     // 指令周期 1B + 6 x 17B
#define PROTO_RT_PAYLOAD_LEN    12      // 6 x int16
#define PROTO_UPLOAD_CH_BYTES   10      // 上传帧：每通道 5 x int16（指令/反馈/电压/电流/温度）
#define PROTO_UPLOAD_HEAD_BYTES 8       // 上传帧头：指令拍号 u32 + 反馈毫秒时刻 u32
#define PROTO_UPLOAD_PAYLOAD_LEN (PROTO_UPLOAD_HEAD_BYTES + PROTO_CH_COUNT * PROTO_UPLOAD_CH_BYTES) // 68
#define PROTO_RX_BUF_LEN        384     // 接收累积缓冲（可容纳多帧）
#define PROTO_TX_BUF_LEN        192     // 发送缓冲（最长帧 109B）

/* 指令模式 */
#define PROTO_MODE_SINGLE       0       // 单点
#define PROTO_MODE_STEP         1       // 阶梯
#define PROTO_MODE_SINE         2       // 正弦
#define PROTO_MODE_SQUARE       3       // 方波
#define PROTO_MODE_SWEEP        4       // 扫频

/* 单通道参数（P1~P8 含义随模式变化，见协议表） */
typedef struct
{
    uint8_t mode;
    int16_t p[8];
} proto_channel_t;

/* 当前生效的参数配置 */
typedef struct
{
    uint8_t         valid;                  // 是否已收到过合法配置
    uint8_t         cycle_ms;               // 指令周期 1~255ms
    proto_channel_t ch[PROTO_CH_COUNT];
} proto_config_t;

/* ------------------------- 接口 ------------------------- */

/*! 初始化（清零配置，默认指令周期 5ms、全通道单点） */
void Proto_Init(void);

/*! 主循环调用：取走 USART0 收到的数据并解析 */
void Proto_Process(void);

/*! 组帧并发送（一级码固定 0x02，上位机下发方向） */
void Proto_SendFrame(uint8_t f2, const uint8_t *payload, uint8_t len);

/*! 组帧并发送（可指定一级码，用于 0xF0/0xC0 通用回应） */
void Proto_SendFrameEx(uint8_t f1, uint8_t f2, const uint8_t *payload, uint8_t len);

/*!
 * 上传测试数据帧（0x02/0x11）
 * values[ch][0..4] = 生成指令 / 舵机反馈 / 电压 / 电流 / 温度
 * 开始测试后按指令周期由主循环调用
 */
/*!
 * 上传测试数据（0x02/0x11）
 * 数据段：cmdTick(u32) + fbMs(u32) + 6 通道 × 5 × int16 = 68 字节
 */
void Proto_SendUpload(const int16_t values[PROTO_CH_COUNT][5], uint32_t cmdTick, uint32_t fbMs);

/*! 当前参数配置（只读） */
const proto_config_t * Proto_GetConfig(void);

/*! 当前指令周期（ms，1~255，默认 5） */
uint8_t Proto_GetCycleMs(void);

/*! 是否处于测试运行状态 */
uint8_t Proto_IsRunning(void);

/*! 本地停止测试（最大运行时间到时由主循环调用，效果等同收到 0x02） */
void Proto_StopLocal(void);

/*! 发送测试结束通知（0x02/0x0F）：reason 0 正常完成 / 1 被停止 */
void Proto_NotifyFinish(uint8_t reason);

/* ---- 参数装订：上报到上位机（由 dev_proto.c 在收到被测设备数据后调用） ---- */

/*! 上报 PI 参数（0x03/0x81）：kp/ki/kd 为你实际写入/读到的值 */
void Proto_SendPiParam(uint8_t loop, int32_t kp, int32_t ki, int32_t kd);

/*! 上报转子位置（0x03/0x82）：pos 单位 0.01° */
void Proto_SendRotorPos(int32_t pos);

/*! 取走波形重启请求（每次 0x01 置位，取走清零） */
uint8_t Proto_TakeRestart(void);

/*! 取指定通道最新目标位置（0.01°），ch = 0~5 */
int16_t Proto_GetTarget(uint8_t ch);

#endif
