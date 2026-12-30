/**
    @copyright None
    @file      protocol.c
    @date      2026-12-07
    @brief     上位机协议解析实现（USART0：DMA 接收 + 空闲中断，主循环解析）

    【帧格式】
        帧头 2B(0xAA 0x55) | 一级功能码 1B | 二级功能码 1B | 长度 1B | 数据 xB | 校验 1B
        - 长度：只统计“数据段”的字节数，不含帧头/功能码/长度本身/校验
        - 校验：从帧头到数据段末字节的累加和，取低字节
        - 字节序：小端（多字节参数低字节在前）

    【处理流程】
        1. USART0 空闲中断 -> g_uart0.rx_flag = true（中断里不解析）
        2. 主循环 Proto_Process()：
             拷走 g_uart0.rx 的数据 -> 重启 DMA 接收 -> 追加到累积缓冲
        3. 累积缓冲里按 AA 55 对齐 -> 等够一帧 -> 校验 -> 按“一级+二级”分发
        4. 需要确认的命令回 0xF0/0xC0 通用回应帧（DMA1_CH7 发送）

    【为什么需要累积缓冲】
        空闲中断是按“总线上出现空闲”切段的，一个 109 字节的参数帧可能被切成 2~3 段；
        也可能一次中断里收到两帧（粘包）。所以必须先攒起来再按长度拆帧。
*/
#include <MyProject.h>
#include <protocol.h>
#include "dev_proto.h"

/* 接收累积缓冲：可容纳 3 个最大帧（109B），处理粘包/半包 */
static uint8_t  s_rx_buf[PROTO_RX_BUF_LEN];
static uint16_t s_rx_len;                       /* 累积缓冲中已有字节数 */

/* DMA 发送缓冲：必须是静态存储，DMA 传输期间不能被释放或覆盖 */
static uint8_t  s_tx_buf[PROTO_TX_BUF_LEN];

static proto_config_t  s_config;                /* 当前生效的参数配置 */
static volatile uint8_t s_running;              /* 测试运行标志（0x01 置位，0x02 清零） */
static volatile uint8_t s_restart_req;          /* 波形重启请求（每次 0x01 置位，取走清零） */
static int16_t          s_target[PROTO_CH_COUNT];/* 0x21 下发的实时目标位置（0.01°） */

/* ------------------------- 内部工具 ------------------------- */

/* 小端 int32 读写（参数装订帧用，定义在文件后部） */
static void proto_put_i32(uint8_t *dst, int32_t value);
static int32_t proto_get_i32(const uint8_t *src);

/*
    累加和校验：帧头到数据段全部字节相加，取低字节
    入参 len 应传“5 + 数据段长度”（不含校验字节本身）
*/
static uint8_t proto_sum(const uint8_t *buf, uint16_t len)
{
    uint8_t sum = 0;
    uint16_t i;

    for (i = 0; i < len; i++)
    {
        sum += buf[i];                          /* 自然溢出即取低字节 */
    }
    return sum;
}

/* 丢弃累积缓冲头部的 n 字节（已处理完的数据/垃圾数据） */
static void proto_rx_drop(uint16_t n)
{
    if (n >= s_rx_len)
    {
        s_rx_len = 0;                           /* 全部丢弃，清空 */
        return;
    }
    /* 剩余数据前移，保持后续拆帧从下标 0 开始 */
    memmove(s_rx_buf, &s_rx_buf[n], (size_t)(s_rx_len - n));
    s_rx_len = (uint16_t)(s_rx_len - n);
}

/*
    追加接收数据到累积缓冲
    - 单次数据超过缓冲容量：只保留最后 PROTO_RX_BUF_LEN 字节
    - 追加后超出容量：丢掉最旧的数据，保证新数据完整（新帧优先）
*/
static void proto_rx_feed(const uint8_t *data, uint16_t len)
{
    if (len >= PROTO_RX_BUF_LEN)
    {
        data += (len - PROTO_RX_BUF_LEN);
        len = PROTO_RX_BUF_LEN;
    }
    if ((uint32_t)s_rx_len + (uint32_t)len > PROTO_RX_BUF_LEN)
    {
        proto_rx_drop((uint16_t)((uint32_t)s_rx_len + len - PROTO_RX_BUF_LEN));
    }
    memcpy(&s_rx_buf[s_rx_len], data, (size_t)len);
    s_rx_len = (uint16_t)(s_rx_len + len);
}

/* ------------------------- 发送 ------------------------- */

/*
    组帧并发送（一级码固定 0x02，上位机下发方向）
    用于 0x22 配置回读等“业务帧”，不是通用回应帧
*/
void Proto_SendFrame(uint8_t f2, const uint8_t *payload, uint8_t len)
{
    Proto_SendFrameEx(PROTO_FUNC_SYS, f2, payload, len);
}

/*
    组帧并发送（可指定一级码）
    0xF0/0xC0 通用回应帧走这里

    注意：dma_start() 内部会等待上一帧发送完成，
    所以本函数只能在主循环里调用，不能在中断里调用。
*/
void Proto_SendFrameEx(uint8_t f1, uint8_t f2, const uint8_t *payload, uint8_t len)
{
    uint16_t head_len = 5;                      /* 帧头2 + 一级1 + 二级1 + 长度1 */

    s_tx_buf[0] = PROTO_HEAD0;
    s_tx_buf[1] = PROTO_HEAD1;
    s_tx_buf[2] = f1;
    s_tx_buf[3] = f2;
    s_tx_buf[4] = len;

    if ((payload != 0) && (len > 0))
    {
        memcpy(&s_tx_buf[5], payload, (size_t)len);
    }
    /* 校验：帧头到数据段末 */
    s_tx_buf[head_len + len] = proto_sum(s_tx_buf, (uint16_t)(head_len + len));

    dma_start(g_uart0_tx, s_tx_buf, (unsigned short)(head_len + len + 1));
}

/*
    通用回应帧（0xF0/0xC0）
    数据段 = [下发的一级功能码][下发的二级功能码][结果码]
    上位机据此判断是哪一帧的回复，以及处理结果

    例：回 0x22 参数配置成功 -> AA 55 F0 C0 03 02 22 00 D6
*/
static void proto_send_reply(uint8_t down_f1, uint8_t down_f2, uint8_t result)
{
    uint8_t payload[3];

    payload[0] = down_f1;
    payload[1] = down_f2;
    payload[2] = result;
    Proto_SendFrameEx(PROTO_F1_REPLY, PROTO_F2_REPLY, payload, 3);
}

/*
    回读：按 0x22 相同结构回发当前配置（109 字节）
    上位机收到后逐字节比对，确认参数真的生效
    这里直接把帧写进发送缓冲，避免再开一个 103 字节的临时数组
*/
static void proto_send_config_echo(void)
{
    uint16_t i = 5;
    uint8_t  ch;
    uint8_t  k;
    const proto_channel_t * pc;

    s_tx_buf[0] = PROTO_HEAD0;
    s_tx_buf[1] = PROTO_HEAD1;
    s_tx_buf[2] = PROTO_FUNC_SYS;
    s_tx_buf[3] = PROTO_F2_CONFIG;
    s_tx_buf[4] = PROTO_CFG_PAYLOAD_LEN;

    s_tx_buf[i++] = s_config.cycle_ms;          /* 指令周期 */
    for (ch = 0; ch < PROTO_CH_COUNT; ch++)
    {
        pc = &s_config.ch[ch];
        s_tx_buf[i++] = pc->mode;               /* 指令模式 */
        for (k = 0; k < 8; k++)
        {
            /* 参数槽：小端写入 */
            s_tx_buf[i++] = (uint8_t)(pc->p[k] & 0xFF);
            s_tx_buf[i++] = (uint8_t)((pc->p[k] >> 8) & 0xFF);
        }
    }
    s_tx_buf[i] = proto_sum(s_tx_buf, i);       /* i 此时 = 5 + 103 */

    dma_start(g_uart0_tx, s_tx_buf, (unsigned short)(i + 1));
}

/*
    上传测试数据帧（0x02/0x11）
    数据段（共 68 字节）：
        [0..3]   指令拍号 cmdTick（u32，小端）
        [4..7]   反馈毫秒时刻 fbMs（u32，小端，相对开始测试，精度 1ms）
        [8..67]  6 通道 × 5 个 int16（生成指令/舵机反馈/电压/电流/温度）
    由主循环按指令周期调用，不回应答
*/
void Proto_SendUpload(const int16_t values[PROTO_CH_COUNT][5], uint32_t cmdTick, uint32_t fbMs)
{
    uint16_t i = 5;
    uint8_t ch;
    uint8_t k;

    s_tx_buf[0] = PROTO_HEAD0;
    s_tx_buf[1] = PROTO_HEAD1;
    s_tx_buf[2] = PROTO_FUNC_SYS;
    s_tx_buf[3] = PROTO_F2_UPLOAD;
    s_tx_buf[4] = PROTO_UPLOAD_PAYLOAD_LEN;

    /* 时间戳头 8 字节：cmdTick u32 + fbMs u32（小端） */
    s_tx_buf[i++] = (uint8_t)(cmdTick & 0xFFU);
    s_tx_buf[i++] = (uint8_t)((cmdTick >> 8) & 0xFFU);
    s_tx_buf[i++] = (uint8_t)((cmdTick >> 16) & 0xFFU);
    s_tx_buf[i++] = (uint8_t)((cmdTick >> 24) & 0xFFU);
    s_tx_buf[i++] = (uint8_t)(fbMs & 0xFFU);
    s_tx_buf[i++] = (uint8_t)((fbMs >> 8) & 0xFFU);
    s_tx_buf[i++] = (uint8_t)((fbMs >> 16) & 0xFFU);
    s_tx_buf[i++] = (uint8_t)((fbMs >> 24) & 0xFFU);

    for (ch = 0; ch < PROTO_CH_COUNT; ch++)
    {
        for (k = 0; k < 5; k++)
        {
            /* 小端写入 */
            s_tx_buf[i++] = (uint8_t)(values[ch][k] & 0xFF);
            s_tx_buf[i++] = (uint8_t)((values[ch][k] >> 8) & 0xFF);
        }
    }
    s_tx_buf[i] = proto_sum(s_tx_buf, i);       /* i 此时 = 5 + 68 */

    dma_start(g_uart0_tx, s_tx_buf, (unsigned short)(i + 1));
}

/* ------------------------- 命令处理 ------------------------- */

/*
    0x02/0x22 完整参数配置

    上位机每次点“开始测试”都会先发本帧，所以这里允许在运行中重新下发：
    收到后先把当前测试停掉（s_running = 0），波形/上传会在下一拍自动停止，
    随后收到的 0x01 会从头重新开始（相位、阶梯、时长全部重新初始化）。

    数据段布局（共 103 字节，小端）：
        [0]        指令周期 1~255ms
        [1..17]    通道1：模式(1B) + P1~P8(各 2B)
        [18..34]   通道2
        [35..51]   通道3
        [52..68]   通道4
        [69..85]   通道5
        [86..102]  通道6

    返回：结果码（0 成功 / 1 长度错或状态不允许 / 3 模式非法 / 4 周期越界）
    由 dispatch 统一回 0xF0/0xC0 回应帧
*/
static uint8_t proto_handle_config(const uint8_t *payload, uint8_t len)
{
    uint8_t ch;
    uint8_t k;
    uint8_t mode;
    const uint8_t * pc;
    proto_channel_t * dst;
    proto_channel_t backup[PROTO_CH_COUNT];     /* 旧配置备份，用于整体回滚 */
    uint8_t backup_cycle = s_config.cycle_ms;

    /* 长度必须严格等于 103，否则说明上位机与本固件版本不一致 */
    if (len != PROTO_CFG_PAYLOAD_LEN)
    {
        return PROTO_ACK_LEN_ERR;
    }
    /* 指令周期 1~255ms，0 非法 */
    if (payload[0] == 0)
    {
        return PROTO_ACK_RANGE_ERR;
    }

    /* 先备份，任何一项非法就整体回滚，保证“要么全生效，要么不变” */
    memcpy(backup, s_config.ch, sizeof(backup));

    for (ch = 0; ch < PROTO_CH_COUNT; ch++)
    {
        pc = &payload[1 + ch * PROTO_CH_BYTES];
        mode = pc[0];
        if (mode > PROTO_MODE_SWEEP)
        {
            /* 模式超出 0~4：回滚并报错 */
            memcpy(s_config.ch, backup, sizeof(backup));
            s_config.cycle_ms = backup_cycle;
            return PROTO_ACK_MODE_ERR;
        }

        dst = &s_config.ch[ch];
        dst->mode = mode;
        for (k = 0; k < 8; k++)
        {
            /* P1~P8：两个字节拼成 int16（小端） */
            dst->p[k] = (int16_t)((uint16_t)pc[1 + k * 2] | ((uint16_t)pc[2 + k * 2] << 8));
        }
    }

    s_config.cycle_ms = payload[0];
    s_config.valid = 1;                         /* 标记“已收到过合法配置” */

    /*
        重新配置：若上一轮还在运行，先停掉。
        波形模块会在下一拍检测到未运行而停止，0x01 到达时从头重新开始。
    */
    s_running = 0;

    return PROTO_ACK_OK;
}

/*
    0x02/0x21 实时目标位置：6 通道各 int16（0.01°）
    1ms 周期下发，不回应答，避免上行带宽翻倍
*/
static void proto_handle_realtime(const uint8_t *payload, uint8_t len)
{
    uint8_t ch;

    if (len != PROTO_RT_PAYLOAD_LEN)
    {
        return;                                 /* 长度不对直接忽略 */
    }

    for (ch = 0; ch < PROTO_CH_COUNT; ch++)
    {
        s_target[ch] = (int16_t)((uint16_t)payload[ch * 2]
                                 | ((uint16_t)payload[ch * 2 + 1] << 8));
    }
}

/* 0x02/0x01 开始测试：必须先收到过合法参数配置 */
static uint8_t proto_handle_start(void)
{
    if (!s_config.valid)
    {
        return PROTO_ACK_RANGE_ERR;             /* 参数未就绪，拒绝启动 */
    }

    s_running = 1;
    s_restart_req = 1;                          /* 通知波形模块从头开始 */

    /* 开始后先向设备查询一帧反馈，使首帧上传带上真实数据 */
    DevProto_QueryFeedback();

    return PROTO_ACK_OK;
}

/* 0x02/0x02 停止测试：清运行态与目标值 */
static uint8_t proto_handle_stop(void)
{
    uint8_t ch;

    s_running = 0;
    for (ch = 0; ch < PROTO_CH_COUNT; ch++)
    {
        s_target[ch] = 0;
    }
    return PROTO_ACK_OK;
}

/*
    按“一级功能码 + 二级功能码”分发
    写法与协议表逐行对应：case 0x0222 就是 0x02/0x22 那一行
*/
static void proto_dispatch(uint8_t f1, uint8_t f2, const uint8_t *payload, uint8_t len)
{
    switch ((uint16_t)(((uint16_t)f1 << 8) | (uint16_t)f2))
    {
        // 0x02/0x01：开始测试
        case PROTO_CMD_START:
            proto_send_reply(f1, f2, proto_handle_start());
            break;

        // 0x02/0x02：停止测试（先回应答，再通知“被停止”）
        case PROTO_CMD_STOP:
            proto_send_reply(f1, f2, proto_handle_stop());
            Proto_NotifyFinish(1);
            break;

        // 0x02/0x21：实时目标位置（6 通道，各 int16，0.01°）
        // 1ms 周期下发，不回复，避免占用带宽
        case PROTO_CMD_REALTIME:
            proto_handle_realtime(payload, len);
            break;

        // 0x02/0x22：完整参数配置（指令周期 + 6 通道，共 103 字节）
        case PROTO_CMD_CONFIG:
            proto_send_reply(f1, f2, proto_handle_config(payload, len));
            break;

        // 0x02/0x23：读取当前配置
        // 先按 0x22 同构回发当前配置，再回通用回应
        case PROTO_CMD_READ_CONFIG:
            proto_send_config_echo();
            proto_send_reply(f1, f2, PROTO_ACK_OK);
            break;

        /* ==================== 参数装订 0x03 ====================
           每个 case 只做两件事：
             1) 调 dev_proto.c 的空壳函数（到被测设备的实际下发，由你填）
             2) 回通用应答（结果 0 = 命令已受理）
           读类命令（PI/转子位置）由被测设备异步回复，
           回复后在 dev_proto.c 里调 Proto_SendPiParam / Proto_SendRotorPos 上报
        */

        // 0x03/0x01：读 PI 参数（data: loop）
        case PROTO_CMD_TUNE_READ_PI:
            if (len >= 1U)
            {
                DevProto_ReadPiParam(payload[0]);
                proto_send_reply(f1, f2, PROTO_ACK_OK);
            }
            else
            {
                proto_send_reply(f1, f2, PROTO_ACK_LEN_ERR);
            }
            break;

        // 0x03/0x02：写 PI 参数（data: loop + kp/ki/kd 各 int32）
        case PROTO_CMD_TUNE_WRITE_PI:
            if (len >= 13U)
            {
                DevProto_WritePiParam(payload[0],
                                      proto_get_i32(&payload[1]),
                                      proto_get_i32(&payload[5]),
                                      proto_get_i32(&payload[9]));
                proto_send_reply(f1, f2, PROTO_ACK_OK);
            }
            else
            {
                proto_send_reply(f1, f2, PROTO_ACK_LEN_ERR);
            }
            break;

        // 0x03/0x03：设置当前环路（data: loop）
        case PROTO_CMD_TUNE_SET_LOOP:
            if (len >= 1U)
            {
                DevProto_SetLoop(payload[0]);
                proto_send_reply(f1, f2, PROTO_ACK_OK);
            }
            else
            {
                proto_send_reply(f1, f2, PROTO_ACK_LEN_ERR);
            }
            break;

        // 0x03/0x04：使能
        case PROTO_CMD_TUNE_ENABLE:
            DevProto_Enable();
            proto_send_reply(f1, f2, PROTO_ACK_OK);
            break;

        // 0x03/0x05：失能
        case PROTO_CMD_TUNE_DISABLE:
            DevProto_Disable();
            proto_send_reply(f1, f2, PROTO_ACK_OK);
            break;

        // 0x03/0x06：转子定位（相位对齐）
        case PROTO_CMD_TUNE_ALIGN:
            DevProto_RotorAlign();
            proto_send_reply(f1, f2, PROTO_ACK_OK);
            break;

        // 0x03/0x07：获取转子位置
        case PROTO_CMD_TUNE_GET_ROTOR:
            DevProto_GetRotorPos();
            proto_send_reply(f1, f2, PROTO_ACK_OK);
            break;

        // 默认：不支持的功能码
        default:
            proto_send_reply(f1, f2, PROTO_ACK_MODE_ERR);
            break;
    }
}

/*
    从累积缓冲中拆出完整帧并处理
    步骤：对齐帧头 -> 等够一帧 -> 校验 -> 分发 -> 丢弃已处理字节
*/
static void proto_parse(void)
{
    uint16_t i;
    int16_t  head;
    uint8_t  payload_len;
    uint16_t total;
    uint8_t  sum;

    /* 最短帧 6 字节（无数据段），不足则直接返回等后续数据 */
    while (s_rx_len >= 6)
    {
        /* 1. 找帧头 AA 55，丢掉前面的垃圾字节 */
        head = -1;
        for (i = 0; i + 1 < s_rx_len; i++)
        {
            if ((s_rx_buf[i] == PROTO_HEAD0) && (s_rx_buf[i + 1] == PROTO_HEAD1))
            {
                head = (int16_t)i;
                break;
            }
        }
        if (head < 0)
        {
            s_rx_len = 0;                       /* 全是垃圾，清空 */
            return;
        }
        if (head > 0)
        {
            proto_rx_drop((uint16_t)head);
        }
        if (s_rx_len < 5)
        {
            return;                             /* 长度字段还没到齐 */
        }

        /* 2. 整帧长度 = 5 + 数据段 + 1 校验 */
        payload_len = s_rx_buf[4];
        total = (uint16_t)(5 + payload_len + 1);
        if (s_rx_len < total)
        {
            return;                             /* 半包：等后续数据再拼 */
        }

        /* 3. 校验：失败只丢 1 字节，重新找帧头（避免误判整帧无效） */
        sum = proto_sum(s_rx_buf, (uint16_t)(5 + payload_len));
        if (sum != s_rx_buf[5 + payload_len])
        {
            proto_rx_drop(1);
            continue;
        }

        /* 4. 一级功能码：0x02 系统测试 / 0x03 参数装订，其余忽略 */
        if ((s_rx_buf[2] == PROTO_FUNC_SYS) || (s_rx_buf[2] == PROTO_FUNC_TUNE))
        {
            proto_dispatch(s_rx_buf[2], s_rx_buf[3], &s_rx_buf[5], payload_len);
        }
        proto_rx_drop(total);
    }
}

/* ------------------------- 对外接口 ------------------------- */

/* 初始化：清空状态，默认指令周期 5ms、6 通道均为单点模式 */
void Proto_Init(void)
{
    uint8_t ch;
    uint8_t k;

    s_rx_len = 0;
    memset(&s_config, 0, sizeof(s_config));
    s_config.valid = 0;                         /* 尚未收到上位机配置 */
    s_config.cycle_ms = 5;

    for (ch = 0; ch < PROTO_CH_COUNT; ch++)
    {
        s_config.ch[ch].mode = PROTO_MODE_SINGLE;
        for (k = 0; k < 8; k++)
        {
            s_config.ch[ch].p[k] = 0;
        }
        s_target[ch] = 0;
    }

    s_running = 0;
}

/*
    主循环调用：收取 USART0 数据并解析
    注意顺序：必须先把数据拷进累积缓冲，再重启 DMA 接收，
    否则 DMA 立刻覆盖 g_uart0.rx，数据就丢了
*/
void Proto_Process(void)
{
    uint16_t n;

    if (g_uart0.rx_flag)
    {
        n = g_uart0.rx_len;
        g_uart0.rx_flag = false;                /* 清标志，允许中断再次置位 */

        if (n > 0)
        {
            proto_rx_feed(g_uart0.rx, n);       /* 先拷走数据 */
        }
        g_uart0.rx_len = 0;
        dma_start(g_uart0_rx, g_uart0.rx, UART_RX_Len);   /* 再重启接收 */
    }

    proto_parse();                              /* 从累积缓冲拆帧处理 */
}

/* 当前参数配置（只读指针） */
const proto_config_t * Proto_GetConfig(void)
{
    return &s_config;
}

uint8_t Proto_GetCycleMs(void)
{
    return (s_config.cycle_ms > 0U) ? s_config.cycle_ms : 5U;
}

/*
    本地停止测试（不来自上位机）：
    最大运行时间到时由主循环调用，效果与收到 0x02 一致——
    进入停止态、不再上传数据，下一次 0x01 会重新开始
*/
void Proto_StopLocal(void)
{
    uint8_t ch;

    s_running = 0;
    for (ch = 0; ch < PROTO_CH_COUNT; ch++)
    {
        s_target[ch] = 0;
    }

    Proto_NotifyFinish(0);                      /* 正常跑完，通知上位机 */
}

/*
    测试结束通知（0x02/0x0F）
    数据段：1 字节结束原因，0 正常完成 / 1 被上位机停止
*/
void Proto_NotifyFinish(uint8_t reason)
{
    uint8_t payload[1];

    payload[0] = reason;
    Proto_SendFrame(PROTO_F2_FINISH, payload, 1);
}

/* 小端写入一个 int32 */
static void proto_put_i32(uint8_t *dst, int32_t value)
{
    uint32_t v = (uint32_t)value;
    dst[0] = (uint8_t)(v & 0xFFU);
    dst[1] = (uint8_t)((v >> 8) & 0xFFU);
    dst[2] = (uint8_t)((v >> 16) & 0xFFU);
    dst[3] = (uint8_t)((v >> 24) & 0xFFU);
}

/* 小端读出 int32 */
static int32_t proto_get_i32(const uint8_t *src)
{
    return (int32_t)((uint32_t)src[0]
                     | ((uint32_t)src[1] << 8)
                     | ((uint32_t)src[2] << 16)
                     | ((uint32_t)src[3] << 24));
}

/*
    上报 PI 参数（0x03/0x81）
    data：loop + kp/ki/kd 各 int32（与写入帧同布局）
    在 dev_proto.c 收到被测设备回复后调用
*/
void Proto_SendPiParam(uint8_t loop, int32_t kp, int32_t ki, int32_t kd)
{
    uint8_t payload[13];

    payload[0] = loop;
    proto_put_i32(&payload[1], kp);
    proto_put_i32(&payload[5], ki);
    proto_put_i32(&payload[9], kd);

    Proto_SendFrameEx(PROTO_FUNC_TUNE, PROTO_F2_PI_REPORT, payload, 13U);
}

/*
    上报转子位置（0x03/0x82）
    data：pos，单位 0.01°
    在 dev_proto.c 收到被测设备回复后调用
*/
void Proto_SendRotorPos(int32_t pos)
{
    uint8_t payload[4];

    proto_put_i32(payload, pos);
    Proto_SendFrameEx(PROTO_FUNC_TUNE, PROTO_F2_ROTOR_REPORT, payload, 4U);
}

/* 是否处于测试运行状态 */
uint8_t Proto_IsRunning(void)
{
    return s_running;
}

/*
    取走“波形重启请求”：每次收到 0x01 都会置位，
    波形模块取走后清零并重新初始化相位/阶梯/时长
*/
uint8_t Proto_TakeRestart(void)
{
    if (!s_restart_req)
    {
        return 0;
    }
    s_restart_req = 0;
    return 1;
}

/* 0x21 下发的通道实时目标位置（0.01°） */
int16_t Proto_GetTarget(uint8_t ch)
{
    if (ch >= PROTO_CH_COUNT)
    {
        return 0;
    }
    return s_target[ch];
}
