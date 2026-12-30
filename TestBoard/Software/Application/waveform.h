/**
    @copyright None
    @file      waveform.h
    @date      2026-12-07
    @brief     指令波形生成（下位机按上位机下发的参数自行生成目标指令）

    单点 / 阶梯 / 正弦 / 方波 / 扫频，按指令周期逐个推进，
    生成的目标值（0.01°）通过 Waveform_GetTarget() 取出，再按舵机协议下发。
*/
#ifndef __WAVEFORM_H_
#define __WAVEFORM_H_

#include <stdint.h>

/*! 定时器节拍回调：每个指令周期调用一次（由 TIMER7 中断标志驱动主循环调用） */
void Waveform_Tick(void);

/*! 是否在运行 */
uint8_t Waveform_IsRunning(void);

/*! 取通道当前目标指令（0.01°），ch = 0~5 */
int16_t Waveform_GetTarget(uint8_t ch);

/*! 所有通道是否都已到达测试时长（主循环可据此停止下发） */
uint8_t Waveform_AllFinished(void);

/*! 取通道本次测试时长(ms)，便于调试/日志 */
int32_t Waveform_GetDuration(uint8_t ch);

#endif
