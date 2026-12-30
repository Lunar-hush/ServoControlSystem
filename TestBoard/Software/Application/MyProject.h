/**
    @copyright None
    @file      MyProject.h
    @author    grover
    @date      2023-07-31
    @brief     工程统一头文件
*/
#ifndef __MY_PROJECT_H
#define __MY_PROJECT_H

///<! sys_lib
#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

///<! gd32_lib
#include <gd32f4xx.h>
///<! device_header
#include <device.h>

///<! 延时（SysTick 1ms 基准）
void delay_1ms(unsigned int count);

#endif
