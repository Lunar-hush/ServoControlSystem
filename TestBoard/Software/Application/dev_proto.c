/**
    @copyright None
    @file      dev_proto.c
    @brief     被测设备协议层（四个空壳函数，协议全部由你填写）

    ============================================================
    ┌ 下发 ────────────────────────────────────────────
    │ DevProto_SendCan(ch, angle)      角度 → CAN 帧 → 发出去
    │ DevProto_SendRs422(ch, angle)    角度 → RS422 帧 → 发出去
    ├ 接收 ────────────────────────────────────────────
    │ DevProto_RecvCan(id, data, len)      收到一帧 CAN 数据
    │ DevProto_RecvRs422(buf, len)         收到一段 RS422 字节
    └───────────────────────────────────────────────

    ★ 解析出数值后，用下面这一句就能把曲线上的四条线更新：

        ServoLink_UpdateTelemetry(ch, feedback, voltage, current, temp);

      参数单位（与上位机显示/CSV 一致）：
        feedback  位置反馈  0.01°   （500  → 5.00°）
        voltage   母线电压  0.01V   （2400 → 24.00V）
        current   电流      0.01A   （150  → 1.50A）
        temp      温度      0.1℃    （250  → 25.0℃）

      调用一次后：上位机通道 ch 的“控制反馈/电压/电流/温度”四条曲线
      会在下一帧上传时刷新显示。
    ============================================================
*/
#include <MyProject.h>

#include "dev_proto.h"

/* ==================== 1. 下发：CAN（每拍调一次，targets 含 6 通道） ==================== */

void DevProto_SendCan(const int16_t targets[PROTO_CH_COUNT])
{
    /*
       当前调试帧格式（保留你原来的）：固定头 22 03 60 00 + 角度 2 字节 + 保留 2 字节
       单帧只能带 1 个通道角度，所以循环 6 次，节点号 = 0x601 + ch
       （若改用“一帧 4 通道”的协议，把 data[4..7] 直接排 4 个 int16、
         拆成两帧发即可，例如 0x200 帧带通道 1~4、0x201 帧带通道 5~6）
    */
    uint8_t data[8];

		data[0] = 0x22;
		data[1] = 0x03;
		data[2] = 0x60;
		data[3] = 0x00;
		data[4] = (uint8_t)((uint16_t)(targets[0]*0.1) & 0xFFU);
		data[5] = (uint8_t)(((uint16_t)(targets[0]*0.1) >> 8) & 0xFFU);
		data[6] = 0x00;
		data[7] = 0x00;
		can0_send(0x600U, data, 8U);
	
	
		data[0] = 0x40;
		data[1] = 0x02;
		data[2] = 0x60;
		data[3] = 0x00;
		data[4] = 0x00;
		data[5] = 0x00;
		data[6] = 0x00;
		data[7] = 0x00;
		can0_send(0x600U, data, 8U);
	
	
}

/* ==================== 2. 下发：RS422（每拍调一次，一帧发完 6 通道） ==================== */

void DevProto_SendRs422(const int16_t targets[PROTO_CH_COUNT])
{
    /*
       一帧发完 6 通道

       帧格式：AA 55 | ch1L ch1H ch2L ch2H ... ch6L ch6H | SUM
              = 2 + 12 + 1 = 15 字节，走 USART1 DMA
    */
//    uint8_t f[15];
//    uint8_t i;
//    uint8_t sum = 0;

//    f[0] = 0xAAU;
//    f[1] = 0x55U;
//    for (i = 0; i < PROTO_CH_COUNT; i++)
//    {
//        f[2U + i * 2U] = (uint8_t)((uint16_t)targets[i] & 0xFFU);
//        f[3U + i * 2U] = (uint8_t)(((uint16_t)targets[i] >> 8) & 0xFFU);
//    }
//    for (i = 0; i < 14U; i++)
//    {
//        sum = (uint8_t)(sum + f[i]);
//    }
//    f[14] = sum;

//    for (i = 0; i < 15U; i++)
//    {
//        g_rs422_0.tx[i] = f[i];
//    }
//    dma_start(g_rs422_0_tx, g_rs422_0.tx, 15U);
}

/* ==================== 3. 开始查询（收到 0x01 时调用一次） ==================== */

void DevProto_QueryFeedback(void)
{
    /* ------------------------------------------------------------------
       收到上位机“开始测试”后立刻调用一次。
       中位机会等 30ms 再启动波形/下发/上传，这 30ms 内设备应答回包
       就能把遥测缓存填上，使第一帧上传就带真实反馈（第一个点不再是 0）。

       示例（RS422，读状态命令 0x03）：

       uint8_t f[4];
       f[0] = 0xAA;
       f[1] = 0x55;
       f[2] = 0x03;              // 读状态/位置命令
       f[3] = (uint8_t)(f[0] + f[1] + f[2]);
       for (uint8_t i = 0; i < 4U; i++)
           g_rs422_0.tx[i] = f[i];
       dma_start(g_rs422_0_tx, g_rs422_0.tx, 4U);

       示例（CAN，读位置 SDO 请求）：

       uint8_t d[8] = {0x40, 0x64, 0x60, 0x00, 0x00, 0x00, 0x00, 0x00};
       (void)can0_send(0x601U, d, 8U);

       设备应答由 DevProto_RecvCan / DevProto_RecvRs422 解析，
       解析后调 ServoLink_UpdateTelemetry(ch, fb, vol, cur, tmp)。
       ------------------------------------------------------------------ */
				uint8_t data[8];
				data[0] = 0x40;
				data[1] = 0x02;
				data[2] = 0x60;
				data[3] = 0x00;
				data[4] = 0x00;
				data[5] = 0x00;
				data[6] = 0x00;
				data[7] = 0x00;
				can0_send(0x600U, data, 8U);
					 
			 
}

/* ==================== 4. 接收：CAN ==================== */

void DevProto_RecvCan(uint32_t id, const uint8_t *data, uint8_t len)
{
    /* ------------------------------------------------------------------
       示例：反馈帧 ID = 0x300 + ch，8 字节小端
             [0..1] 反馈 0.01°  [2..3] 电压 0.01V
             [4..5] 电流 0.01A  [6..7] 温度 0.1℃

       uint8_t ch;
       int16_t fb, vol, cur, tmp;

       if ((id < 0x300U) || (id >= 0x306U) || (len < 8U))
           return;

       ch  = (uint8_t)(id - 0x300U);
       fb  = (int16_t)((uint16_t)data[0] | ((uint16_t)data[1] << 8));
       vol = (int16_t)((uint16_t)data[2] | ((uint16_t)data[3] << 8));
       cur = (int16_t)((uint16_t)data[4] | ((uint16_t)data[5] << 8));
       tmp = (int16_t)((uint16_t)data[6] | ((uint16_t)data[7] << 8));

       ServoLink_UpdateTelemetry(ch, fb, vol, cur, tmp);   // ← 曲线更新
       ------------------------------------------------------------------ */
	
	
			 uint8_t ch;
       int16_t fb, vol, cur, tmp;

//       if ((id < 0x300U) || (id >= 0x306U) || (len < 8U))
//           return;

//      ch  = (uint8_t)(id - 0x300U);
			if (len==8 && data[0]==0x4b && data[1] == 0x02)
			{
       fb  = (int16_t)((uint16_t)data[4] | ((uint16_t)data[5] << 8))*10;
			}
       vol = 0;
       cur = 0;
       tmp = 0;
       ServoLink_UpdateTelemetry(ch, fb, vol, cur, tmp);   // ← 曲线更新
	
	
//    (void)id;
//    (void)data;
//    (void)len;
}

/* ==================== 5. 参数装订（空壳，由 0x03 命令触发） ==================== */

/*
    读 PI 参数（loop：0 位置 / 1 速度 / 2 电流）

    TODO：向被测设备发“读参数”命令。
    收到设备回复后，将三个系数解析出来并上报：

        Proto_SendPiParam(loop, kp, ki, kd);

    上位机收到 0x03/0x81 后会自动回填对应环路的输入框。
    注意：kp/ki/kd 单位是“放大 1000 倍”的整数（1.5 → 1500）。
*/
void DevProto_ReadPiParam(uint8_t loop)
{
    (void)loop;
}

/*
    写 PI 参数（loop + kp/ki/kd，单位 ×1000）

    TODO：把三个系数按被测设备协议组帧发出去。
    例（RS422，自定义帧）：

        uint8_t f[16];
        f[0] = 0xAA; f[1] = 0x55; f[2] = 0x02; f[3] = loop;
        f[4] = (uint8_t)(kp & 0xFF); f[5] = (uint8_t)(kp >> 8); ...
        dma_start(...);

    写入后如需确认，设备回复时调 Proto_SendPiParam 回读一次。
*/
void DevProto_WritePiParam(uint8_t loop, int32_t kp, int32_t ki, int32_t kd)
{
    (void)loop;
    (void)kp;
    (void)ki;
    (void)kd;
}

/* 设置当前环路（loop：0 位置 / 1 速度 / 2 电流）—— TODO 下发到设备 */
void DevProto_SetLoop(uint8_t loop)
{
    (void)loop;
}

/* 使能—— TODO 下发到设备 */
void DevProto_Enable(void)
{
}

/* 失能—— TODO 下发到设备 */
void DevProto_Disable(void)
{
}

/*
    转子定位（相位对齐）—— TODO 下发到设备
    对齐完成后可调 Proto_SendRotorPos(0) 告知上位机已归零
*/
void DevProto_RotorAlign(void)
{
}

/*
    获取转子位置—— TODO 下发到设备
    收到回复后调 Proto_SendRotorPos(pos)；pos 单位 0.01°（9000 → 90.00°）
*/
void DevProto_GetRotorPos(void)
{
}

/* ==================== 4. 接收：RS422 ==================== */

void DevProto_RecvRs422(const uint8_t *buf, uint16_t len)
{
    /* ------------------------------------------------------------------
       示例：反馈帧 AA 55 ch fbL fbH volL volH curL curH tmpL tmpH SUM（12 字节）
             一段数据里可能有多帧，也可能有垃圾字节，自己循环找帧头

       uint16_t i = 0;
       uint8_t  ch, sum;
       int16_t  fb, vol, cur, tmp;

       while ((uint16_t)(i + 12U) <= len)
       {
           if ((buf[i] != 0xAAU) || (buf[i + 1] != 0x55U))
           {
               i++;
               continue;
           }

           sum = 0;
           for (uint8_t k = 0; k < 11U; k++)
               sum = (uint8_t)(sum + buf[i + k]);
           if (sum != buf[i + 11])        // 校验失败：跳一字节重找
           {
               i++;
               continue;
           }

           ch  = buf[i + 2];
           fb  = (int16_t)((uint16_t)buf[i + 3] | ((uint16_t)buf[i + 4] << 8));
           vol = (int16_t)((uint16_t)buf[i + 5] | ((uint16_t)buf[i + 6] << 8));
           cur = (int16_t)((uint16_t)buf[i + 7] | ((uint16_t)buf[i + 8] << 8));
           tmp = (int16_t)((uint16_t)buf[i + 9] | ((uint16_t)buf[i + 10] << 8));

           if (ch < PROTO_CH_COUNT)
               ServoLink_UpdateTelemetry(ch, fb, vol, cur, tmp);   // ← 曲线更新

           i = (uint16_t)(i + 12U);
       }
       ------------------------------------------------------------------ */
    (void)buf;
    (void)len;
}
