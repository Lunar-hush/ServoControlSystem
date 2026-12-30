/**
    @copyright None
    @file      waveform.c
    @date      2026-12-07
    @brief     指令波形生成实现

    上位机通过 0x22 帧下发参数后，本模块按指令周期逐个推进，
    生成各通道目标指令（0.01°），再按舵机协议下发。

    【参数含义】（全部 int16 小端，位移/角度单位 0.01°，频率 0.01Hz，时间 1ms）
        单点：P1 目标位置   P2 运动时间                时长 = P2
        阶梯：P1 步进值     P2 停留时长   P3 最大值      时长 = ceil(P3/P1) × P2
        正弦：P1 幅值       P2 频率       P3 周期数  P4 偏置
        方波：同正弦                                    时长 = P3 / 频率
        扫频：P1 起始频率   P2 最大频率   P3 步进频率
              P4 幅值       P5 偏置       P6 每频点周期数  时长 = Σ(P6 / 各频点频率)

    【结束规则】
        到达计算出的测试时长后进入“结束态”：单点停在目标、阶梯停在最后一阶、
        正弦/方波/扫频回到偏置；之后数值不再变化，主循环可用
        Waveform_AllFinished() 判断是否可以停止下发。
*/
#include <MyProject.h>
#include <math.h>
#include <protocol.h>
#include <waveform.h>

#define WAVE_PI     3.14159265f
#define WAVE_2PI    6.28318531f

/* 单通道波形运行状态 */
typedef struct
{
    int32_t tick;          /* 已运行周期数（从 1 开始） */
    int32_t elapsed_ms;    /* 已运行时间(ms) */
    int32_t duration_ms;   /* 本次测试总时长(ms)，由 wave_duration() 算出 */
    int32_t dwell_acc;     /* 阶梯：停留时间累加(ms) */
    int32_t step_idx;      /* 阶梯：当前步序（0 ~ 4N） */
    int32_t gap_ms;        /* 扫频：频点间剩余间隔(ms) */
    int32_t cyc_cnt;       /* 扫频：当前频点已运行周期数 */
    int16_t target;        /* 当前目标指令（0.01°） */
    int16_t freq_cur;      /* 扫频：当前频率（0.01Hz） */
    float   phase;         /* 相位（0~2π） */
    uint8_t finished;      /* 已到达测试时长 */
    uint8_t infinite;      /* 持续运行（单点）：不自动结束，直到上位机发 0x02 */
    uint8_t first_tick;    /* 首帧标志：输出起始值（偏置/0），不推进相位 */
} wave_ch_t;

static wave_ch_t s_ch[PROTO_CH_COUNT];          /* 6 个通道各一份状态 */
static uint8_t   s_running;                     /* 波形是否在推进 */
static uint16_t  s_cycle_ms;                    /* 本次指令周期(ms) */

/* ------------------------- 测试时长计算 ------------------------- */

/*
    频率单位是 0.01Hz，一个周期 = 1/f 秒 = 1000/(freq/100) ms = 100000/freq ms
    例：freq = 100（即 1.00Hz）-> 一个周期 1000ms
*/
#define WAVE_ONE_CYCLE_MS(freq) ((int32_t)100000 / (int32_t)(freq))

/* 扫频：相邻两个频点之间的静止间隔 */
#define WAVE_SWEEP_GAP_MS       500

static int32_t wave_duration(const proto_channel_t * pc)
{
    int32_t ms = 0;
    int32_t steps;
    int32_t f;

    switch (pc->mode)
    {
        /*
            单点：P2 是“斜坡时间”（从 0 爬到目标值的时长），
            并非总运行时长 —— 单点会一直保持目标输出，直到上位机停止
        */
        case PROTO_MODE_SINGLE:
            ms = pc->p[1];
            break;

        /*
            阶梯：完整一个周期 = 0 → +MAX → 0 → -MAX → 0
            步数 N = |最大值| / |步进|（向上取整）
            共 4N 次换步，最后再保持一档“回零点”（否则最后一档 0°
            会刚好撞上“到时完成”而未被上传，曲线停在 -1）
            总时长 = (4N + 1) × 停留时长
        */
        case PROTO_MODE_STEP:
            if ((pc->p[0] != 0) && (pc->p[2] != 0))
            {
                int32_t step_abs = (pc->p[0] < 0) ? -pc->p[0] : pc->p[0];
                int32_t max_abs = (pc->p[2] < 0) ? -pc->p[2] : pc->p[2];

                steps = (max_abs + step_abs - 1) / step_abs;   /* N */
                {
                    int64_t ms64 = (int64_t)(4 * steps + 1) * (int32_t)pc->p[1];
                    ms = (ms64 > 0x7FFFFFF0LL) ? 0x7FFFFFF0 : (int32_t)ms64;
                }
            }
            break;

        /* 正弦 / 方波：周期数 × 单周期时长 */
        case PROTO_MODE_SINE:
        case PROTO_MODE_SQUARE:
            if (pc->p[1] > 0)
            {
                ms = (int32_t)pc->p[2] * WAVE_ONE_CYCLE_MS(pc->p[1]);
            }
            break;

        /*
            扫频：频点从起始频率按步进递增到最大频率，
            每个频点运行 P6 个周期，频点之间停 0.5s（输出偏置）
            总时长 = Σ(每频点 P6 个周期时长 + 0.5s)
        */
        case PROTO_MODE_SWEEP:
            f = pc->p[0];
            if (f <= 0)
            {
                break;                          /* 起始频率非法，时长为 0 */
            }
            for (;;)
            {
                ms += (int32_t)pc->p[5] * WAVE_ONE_CYCLE_MS(f);
                ms += WAVE_SWEEP_GAP_MS;        /* 频点间隔 0.5s */
                if (pc->p[2] <= 0)
                {
                    break;                      /* 无步进：只算起始频点 */
                }
                f += pc->p[2];
                if (f > pc->p[1])
                {
                    break;                      /* 已越过最大频率 */
                }
            }
            break;

        default:
            break;
    }

    return ms;
}

/* ------------------------- 各模式单步推进 ------------------------- */

/*
    单点：按“已运行时间 / 斜坡时间”的比例从 0 线性插值到目标位置，
    到达目标后一直保持目标值（不会超调也不结束，直到上位机停止）
    例：目标 1000（10.00°）、斜坡 15000ms，跑到 7500ms 时输出 500（5.00°）
*/
static void wave_single(wave_ch_t * st, const proto_channel_t * pc)
{
    if (st->duration_ms <= 0)
    {
        st->target = pc->p[0];                  /* 斜坡时间为 0：直接输出目标 */
        return;
    }
    if (st->elapsed_ms >= st->duration_ms)
    {
        st->target = pc->p[0];                  /* 已到达目标：保持 */
        return;
    }
    st->target = (int16_t)(((int32_t)pc->p[0] * st->elapsed_ms) / st->duration_ms);
}

/*
    阶梯：完整一个周期 0 → +MAX → 0 → -MAX → 0
    步进 1.00°、最大值 10.00°、停留 1s ->
    0,1,2...10, 9,8...0, -1,-2...-10, -9,-8...0，共 40 步 40s，之后保持 0
*/
static void wave_step(wave_ch_t * st, const proto_channel_t * pc)
{
    int32_t step = pc->p[0];                    /* 步进值（0.01°） */
    int32_t dwell = pc->p[1];                   /* 停留时长（ms） */
    int32_t maxv = pc->p[2];                    /* 最大值（0.01°） */
    int32_t step_abs;
    int32_t max_abs;
    int32_t n;
    int32_t k;

    if (st->tick == 1)
    {
        st->step_idx = 0;                       /* 从第 0 步开始 */
        st->dwell_acc = 0;
    }
    if (dwell <= 0)
    {
        dwell = 1;                              /* 停留为 0 时按 1ms 处理 */
    }

    step_abs = (step < 0) ? -step : step;
    max_abs = (maxv < 0) ? -maxv : maxv;
    if ((step_abs == 0) || (max_abs == 0))
    {
        st->target = 0;
        return;
    }
    n = (max_abs + step_abs - 1) / step_abs;    /* N：到达最大值的步数 */

    st->dwell_acc += s_cycle_ms;
    if (st->dwell_acc >= dwell)
    {
        st->dwell_acc = 0;
        st->step_idx++;                         /* 每停留时长走一步 */
    }

    /* 四段：上升 → 回零 → 反向 → 回零；超过 4N 后保持 0 */
    k = st->step_idx;
    if (k <= n)
    {
        st->target = (int16_t)(step_abs * k);              /* 0 → +MAX */
    }
    else if (k <= (2 * n))
    {
        st->target = (int16_t)(step_abs * ((2 * n) - k));  /* +MAX → 0 */
    }
    else if (k <= (3 * n))
    {
        st->target = (int16_t)(-step_abs * (k - (2 * n))); /* 0 → -MAX */
    }
    else if (k <= (4 * n))
    {
        st->target = (int16_t)(-step_abs * ((4 * n) - k)); /* -MAX → 0 */
    }
    else
    {
        st->target = 0;                                     /* 周期结束 */
    }
}

/*
    正弦 / 方波：相位累积法
    phase += 2π × f × dt，每个周期回绕一次，这样频率变了波形也连续
    方波直接看相位落在前半周还是后半周
*/
static void wave_osc(wave_ch_t * st, const proto_channel_t * pc, uint8_t is_square)
{
    float f;
    float v;

    f = (float)pc->p[1] / 100.0f;               /* 0.01Hz -> Hz */
    if (f <= 0.0f)
    {
        return;                                 /* 频率非法，保持上次输出 */
    }

    st->phase += WAVE_2PI * f * ((float)s_cycle_ms / 1000.0f);
    if (st->phase >= WAVE_2PI)
    {
        st->phase -= WAVE_2PI;                  /* 回绕到 0~2π，避免浮点越跑越大 */
    }

    if (is_square)
    {
        v = (st->phase < WAVE_PI) ? 1.0f : -1.0f;
    }
    else
    {
        v = sinf(st->phase);                    /* Cortex-M4 有 FPU，单周期占几纳秒 */
    }

    st->target = (int16_t)((float)pc->p[0] * v + (float)pc->p[3]);
}

/*
    扫频：相位累积 + 每 P6 个周期把频率加一个步进
    频率到达最大频率后保持（时长到点由上层统一结束）
*/
static void wave_sweep(wave_ch_t * st, const proto_channel_t * pc)
{
    float f;

    /* 频点间隔：输出偏置、相位不推进；间隔结束后相位清零进下一频点 */
    if (st->gap_ms > 0)
    {
        st->gap_ms -= s_cycle_ms;
        st->target = pc->p[4];                  /* 停在偏置（正弦中心） */
        if (st->gap_ms <= 0)
        {
            st->phase = 0.0f;                   /* 新频点从 0 相位起 */
        }
        return;
    }

    f = (float)st->freq_cur / 100.0f;
    if (f <= 0.0f)
    {
        st->target = pc->p[4];
        return;
    }

    st->phase += WAVE_2PI * f * ((float)s_cycle_ms / 1000.0f);
    if (st->phase >= WAVE_2PI)
    {
        st->cyc_cnt++;                          /* 完成一个完整周期 */

        if ((pc->p[5] > 0) && (st->cyc_cnt >= pc->p[5]))
        {
            /*
                本频点跑满：相位精确归零并立即输出偏置，
                否则这一拍仍按“超出 2π 的残差相位”算 sin，
                曲线会停在偏置上方一点（小尖）
            */
            st->cyc_cnt = 0;
            st->phase = 0.0f;
            st->freq_cur = (int16_t)(st->freq_cur + pc->p[2]);
            if (st->freq_cur > pc->p[1])
            {
                st->freq_cur = pc->p[1];        /* 不超过最大频率 */
            }
            st->gap_ms = WAVE_SWEEP_GAP_MS;
            st->target = pc->p[4];              /* 立即停在偏置 */
            return;
        }

        st->phase -= WAVE_2PI;
    }

    /* 偏置 + 幅值×sin */
    st->target = (int16_t)((float)pc->p[3] * sinf(st->phase) + (float)pc->p[4]);
}

/* 到达测试时长后的结束态：保持最终位置，不再变化 */
static void wave_hold(wave_ch_t * st, const proto_channel_t * pc)
{
    switch (pc->mode)
    {
        case PROTO_MODE_SINGLE:
            st->target = pc->p[0];              /* 停在目标位置 */
            break;

        case PROTO_MODE_STEP:
            /* 完整周期（0→+MAX→0→-MAX→0）跑完，明确回到 0 */
            st->target = 0;
            break;

        case PROTO_MODE_SWEEP:
            st->target = pc->p[4];              /* 扫频结束回到偏置 */
            break;

        default:
            st->target = pc->p[3];              /* 正弦/方波结束回到偏置 */
            break;
    }
}

/* ------------------------- 启动 / 运行 ------------------------- */

/* 开始测试时复位所有通道：清相位、阶梯、频率，并算出各自时长 */
static void wave_start(void)
{
    const proto_config_t * cfg = Proto_GetConfig();
    uint8_t ch;

    s_cycle_ms = (cfg->cycle_ms > 0) ? cfg->cycle_ms : 5;

    for (ch = 0; ch < PROTO_CH_COUNT; ch++)
    {
        memset(&s_ch[ch], 0, sizeof(wave_ch_t));
        s_ch[ch].freq_cur = cfg->ch[ch].p[0];             /* 扫频从起始频率开始 */
        s_ch[ch].duration_ms = wave_duration(&cfg->ch[ch]);/* 按模式算时长（单点=斜坡时间） */
        s_ch[ch].infinite = (cfg->ch[ch].mode == PROTO_MODE_SINGLE) ? 1 : 0;
        s_ch[ch].first_tick = 1;                          /* 首帧输出起点值 */
    }

    s_running = 1;
}

/*
    上传节拍回调：由 TIMER7 中断置标志、主循环调用，每个指令周期执行一次
    （不再内部计时，避免主循环耗时把周期拉长）
*/
void Waveform_Tick(void)
{
    const proto_config_t * cfg;
    uint8_t ch;
    wave_ch_t * st;
    const proto_channel_t * pc;

    /* 上位机发 0x02 停止后不再推进 */
    if (!Proto_IsRunning())
    {
        s_running = 0;
        return;
    }

    /* 首次启动，或收到新的 0x01（重启请求）：从头初始化波形状态 */
    if ((!s_running) || Proto_TakeRestart())
    {
        wave_start();
    }

    cfg = Proto_GetConfig();

    for (ch = 0; ch < PROTO_CH_COUNT; ch++)
    {
        st = &s_ch[ch];
        pc = &cfg->ch[ch];

        /* 已结束：不再累加 tick/elapsed_ms，
           否则 int32 累加器溢出后会变负，导致 finished 判断失效、波形“复活” */
        if (st->finished)
        {
            continue;
        }

        st->tick++;
        st->elapsed_ms += s_cycle_ms;

        /* 单点为“持续运行”：到达斜坡时间后冻结计时，避免 int32 长期累加溢出 */
        if (st->infinite && (st->elapsed_ms > st->duration_ms))
        {
            st->elapsed_ms = st->duration_ms;
        }

        /* 到达测试时长：只做一次“进入结束态”，之后一直保持（单点不参与） */
        if ((!st->infinite) && (st->elapsed_ms >= st->duration_ms))
        {
            st->finished = 1;
            wave_hold(st, pc);
            continue;
        }

        /*
            首帧：只输出起点值，不推进相位
            —— 否则第一帧就是“推进一个周期后”的值：
               正弦从 0.31° 起（应为 0），方波直接跳到 +A
        */
        if (st->first_tick)
        {
            st->first_tick = 0;
            switch (pc->mode)
            {
                case PROTO_MODE_SINE:
                case PROTO_MODE_SQUARE:
                    st->target = pc->p[3];              /* 偏置（P4） */
                    break;
                case PROTO_MODE_SWEEP:
                    st->target = pc->p[4];              /* 偏置（P5） */
                    break;
                default:
                    st->target = 0;                     /* 单点/阶梯从 0 起 */
                    break;
            }
            continue;
        }

        /* 未到时长：按当前模式算本周期目标 */
        switch (pc->mode)
        {
            case PROTO_MODE_SINGLE:
                wave_single(st, pc);
                break;

            case PROTO_MODE_STEP:
                wave_step(st, pc);
                break;

            case PROTO_MODE_SINE:
                wave_osc(st, pc, 0);
                break;

            case PROTO_MODE_SQUARE:
                wave_osc(st, pc, 1);
                break;

            case PROTO_MODE_SWEEP:
                wave_sweep(st, pc);
                break;

            default:
                break;
        }
    }
}

/* 波形是否在推进（上位机已开始且未停止） */
uint8_t Waveform_IsRunning(void)
{
    return s_running;
}

/* 取通道当前目标指令（0.01°），供舵机下发使用 */
int16_t Waveform_GetTarget(uint8_t ch)
{
    if (ch >= PROTO_CH_COUNT)
    {
        return 0;
    }
    return s_ch[ch].target;
}

/* 6 个通道是否都跑完了（主循环据此决定是否停止下发） */
uint8_t Waveform_AllFinished(void)
{
    uint8_t ch;

    if (!s_running)
    {
        return 0;
    }
    for (ch = 0; ch < PROTO_CH_COUNT; ch++)
    {
        if (!s_ch[ch].finished)
        {
            return 0;
        }
    }
    return 1;
}

/* 取通道本次测试时长(ms)，便于调试/打印 */
int32_t Waveform_GetDuration(uint8_t ch)
{
    if (ch >= PROTO_CH_COUNT)
    {
        return 0;
    }
    return s_ch[ch].duration_ms;
}
