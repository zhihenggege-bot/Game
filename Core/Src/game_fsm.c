/**
 * @file    game_fsm.c
 * @brief   游戏主状态机
 *          管理：语音协议收发、TFT 动画切换、手势检测触发
 */

#include "game_fsm.h"
#include "voice_proto.h"
#include "w25qxx.h"
#include "tft.h"
#include "usart.h"
#include "stm32f4xx_hal.h"
#include <string.h>
#include <stdio.h>

/* ─────────────────────────────────────────────────────────────── */
/* 常量                                                            */
/* ─────────────────────────────────────────────────────────────── */

#define TOTAL_LEVELS        4U
#define DETECT_TIMEOUT_MS   10000U   /* 每关检测窗口 10 s */
#define SUCCESS_HOLD_MS     2000U    /* 成功 GIF 展示时长 */
#define GIF_FRAME_INTERVAL  150U     /* 帧间隔 ms */
#define SUCCESS_GIF_IDX     4U       /* GIF 组索引 4 = 第5组（成功动画）*/

/* 协议帧 CMD/PARAM 均通过宏定义动态构建，无需静态数组 */

/* ─────────────────────────────────────────────────────────────── */
/* 内部状态                                                        */
/* ─────────────────────────────────────────────────────────────── */

static FsmState_t  s_state       = FSM_IDLE;
static uint8_t     s_level       = 0;   /* 当前关卡 0~4 */
static uint32_t    s_detect_start = 0;  /* 检测开始时刻 */
static uint32_t    s_success_ts  = 0;   /* 成功触发时刻 */

/* TFT 动画状态 */
static uint8_t     s_gif_idx     = 0;
static uint8_t     s_frame_idx   = 0;
static uint32_t    s_frame_ts    = 0;

/* 手势持续时间辅助（向上举/握手需持续 1s）*/
static uint32_t    s_lift_zone_start  = 0;
static uint8_t     s_in_lift_zone     = 0;
static uint32_t    s_shake_zone_start = 0;
static uint8_t     s_in_shake_zone    = 0;
static uint8_t     s_arm_lifted       = 0;
static int16_t     s_AY_prev_clap     = 0;

/* UART2 接收缓冲（滑动窗口，4 字节）*/
static uint8_t     s_rx_buf[4]   = {0};
/* 注意：单字节接收暂存由 main.c 的 s_uart2_rx_byte 管理，HAL_UART_Receive_IT 在 main.c 启动 */

/* 指示是否收到有效命令（CMD + PARAM 各一字节）*/
static volatile uint8_t s_pending_cmd   = 0;
static volatile uint8_t s_pending_param = 0;

/* ─────────────────────────────────────────────────────────────── */
/* 内部函数                                                        */
/* ─────────────────────────────────────────────────────────────── */

/** 通过 UART2 发送协议帧 */
static void send_frame(uint8_t cmd, uint8_t param)
{
    uint8_t frame[PROTO_LEN];
    PROTO_BuildFrame(cmd, param, frame);
    HAL_UART_Transmit(&huart2, frame, PROTO_LEN, 100);
}

/** 显示指定 GIF 组的当前帧，驱动 TFT */
static void show_frame(uint8_t gif_idx, uint8_t frame_idx)
{
    extern void TFT_ShowImage(uint8_t gif_idx, uint8_t frame_idx);
    TFT_ShowImage(gif_idx, frame_idx);
}

/** 切换到新关卡：设置 GIF，等待 VA_START_Gn
 *  level==0 时主动发 AA 01 01 55；level>0 时 VA 在上一关 success 后自动播报 */
static void enter_announcing(uint8_t level)
{
    s_level    = level;
    s_state    = FSM_ANNOUNCING;
    s_gif_idx  = level;           /* 关卡 N 对应 GIF 组索引 N */
    s_frame_idx = 0;
    s_frame_ts  = HAL_GetTick();
    show_frame(s_gif_idx, s_frame_idx);
    if (level == 0) {
        send_frame(STM_ANNOUNCE_G1_CMD, STM_ANNOUNCE_G1_PARAM); /* AA 01 01 55 */
    }
    printf("[FSM] Lv%u: ANNOUNCING\r\n", level + 1);
}

/** 收到 VA_START_Gn：开始检测 */
static void enter_detecting(void)
{
    s_state        = FSM_DETECTING;
    s_detect_start = HAL_GetTick();
    /* 重置手势辅助状态 */
    s_lift_zone_start  = 0; s_in_lift_zone  = 0;
    s_shake_zone_start = 0; s_in_shake_zone = 0;
    s_arm_lifted       = 0;
    printf("[FSM] Lv%u: DETECTING (10s)\r\n", s_level + 1);
}

/** 手势成功：切换成功 GIF，通知 VA 当前关通过 */
static void enter_success(void)
{
    s_state      = FSM_SUCCESS;
    s_success_ts = HAL_GetTick();
    s_gif_idx    = SUCCESS_GIF_IDX;
    s_frame_idx  = 0;
    s_frame_ts   = HAL_GetTick();
    show_frame(s_gif_idx, s_frame_idx);
    send_frame(STM_SUCCESS_CMD, (uint8_t)(s_level + 1)); /* AA AF 0n 55 */
    printf("[FSM] Lv%u: SUCCESS\r\n", s_level + 1);
}

/** 超时失败：通知 VA 重试同一关，等待 VA 再次发 AA 02 0n 55 */
static void on_timeout(void)
{
    send_frame(STM_FAIL_CMD, (uint8_t)(s_level + 1)); /* AA FA 0n 55 */
    s_state = FSM_ANNOUNCING;   /* 等 VA 播报"不对哦"后再发 AA 02 0n 55 */
    printf("[FSM] Lv%u: TIMEOUT -> RETRY\r\n", s_level + 1);
}

/**
 * @brief 检测当前关卡对应的手势，返回 1 = 成功
 *        关卡索引：0=向前推, 1=向上举, 2=握手, 3=拍手, 4=自定义
 */
static uint8_t check_gesture(uint8_t level, int16_t AX, int16_t AY, int16_t AZ,
                              uint32_t now)
{
    switch (level) {
    /* ── 关卡0：向前推 ── */
    case 0:
        if (AX > 800 && AY < 500 && AZ > 1600)
            return 1;
        break;

    /* ── 关卡1：向上举（静态持续 1s）── */
    case 1: {
        int8_t ok = (AX > 1800 && AY > -100 && AY < 1000 && AZ > -500 && AZ < 1300);
        if (ok) {
            if (!s_in_lift_zone) { s_lift_zone_start = now; s_in_lift_zone = 1; }
            else if (now - s_lift_zone_start >= 1000) { s_arm_lifted = 1; return 1; }
        } else { s_in_lift_zone = 0; }
        break;
    }

    /* ── 关卡2：握手（持续 1s）── */
    case 2: {
        int8_t ok = (AX < -800 && AY > 1000 && AZ > -500 && AZ < 1200);
        if (ok) {
            if (!s_in_shake_zone) { s_shake_zone_start = now; s_in_shake_zone = 1; }
            else if (now - s_shake_zone_start >= 1000) return 1;
        } else { s_in_shake_zone = 0; }
        break;
    }

    /* ── 关卡3：拍手（AY 瞬间冲击）── */
    case 3: {
        int16_t delta = AY - s_AY_prev_clap;
        s_AY_prev_clap = AY;
        if (delta > 600 && AY > 1200)
            return 1;
        break;
    }

    default: break;
    }
    return 0;
}

/* ─────────────────────────────────────────────────────────────── */
/* 公开接口                                                        */
/* ─────────────────────────────────────────────────────────────── */

void FSM_Init(void)
{
    s_state   = FSM_IDLE;
    s_level   = 0;
    s_pending_cmd   = 0;
    s_pending_param = 0;
    /* HAL_UART_Receive_IT 由 main.c 在 FSM_Init() 之后统一启动，
       避免与 main.c 的接收缓冲 s_uart2_rx_byte 不一致 */
    printf("[FSM] Init, waiting for VA_READY\r\n");
}

void FSM_OnUart2Byte(uint8_t byte)
{
    /* 滑动窗口：将新字节推入末位 */
    s_rx_buf[0] = s_rx_buf[1];
    s_rx_buf[1] = s_rx_buf[2];
    s_rx_buf[2] = s_rx_buf[3];
    s_rx_buf[3] = byte;

    if (PROTO_ValidateFrame(s_rx_buf)) {
        s_pending_cmd   = PROTO_GetCmd(s_rx_buf);
        s_pending_param = PROTO_GetParam(s_rx_buf);
        /* 清缓冲避免重复触发 */
        s_rx_buf[0] = 0;
    }
}

void FSM_Tick(int16_t AX, int16_t AY, int16_t AZ)
{
    uint32_t now = HAL_GetTick();

    /* ── 处理待命令（先取出再处理，避免重入覆盖）── */
    uint8_t cmd_byte  = s_pending_cmd;
    uint8_t cmd_param = s_pending_param;
    s_pending_cmd   = 0;
    s_pending_param = 0;

    switch (s_state) {

    /* ────────────────────────── IDLE ────────────────────────── */
    case FSM_IDLE:
        /* 等待 AA A5 5A 55 (用户说"准备好了") */
        if (cmd_byte == VA_READY_CMD && cmd_param == VA_READY_PARAM)
            enter_announcing(0);
        break;

    /* ─────────────────────── ANNOUNCING ─────────────────────── */
    case FSM_ANNOUNCING:
        /* TFT 继续播动画 */
        if (now - s_frame_ts >= GIF_FRAME_INTERVAL) {
            s_frame_idx = (s_frame_idx + 1) % GIF_FRAME_COUNT;
            show_frame(s_gif_idx, s_frame_idx);
            s_frame_ts = now;
        }
        /* 等待 AA 02 0n 55 (VA_START_Gn，n = s_level+1) */
        if (cmd_byte == VA_START_CMD && cmd_param == (uint8_t)(s_level + 1))
            enter_detecting();
        break;

    /* ─────────────────────── DETECTING ─────────────────────── */
    case FSM_DETECTING:
        /* TFT 继续播动画 */
        if (now - s_frame_ts >= GIF_FRAME_INTERVAL) {
            s_frame_idx = (s_frame_idx + 1) % GIF_FRAME_COUNT;
            show_frame(s_gif_idx, s_frame_idx);
            s_frame_ts = now;
        }
        /* 检测超时 */
        if (now - s_detect_start >= DETECT_TIMEOUT_MS) {
            on_timeout();
            break;
        }
        /* 检测手势 */
        if (check_gesture(s_level, AX, AY, AZ, now))
            enter_success();
        break;

    /* ──────────────────────── SUCCESS ──────────────────────── */
    case FSM_SUCCESS:
        /* 播放成功 GIF，等 VA 播完后发 VA_START_G(n+1) 或 VA_ALL_DONE_ACK */
        if (now - s_frame_ts >= GIF_FRAME_INTERVAL) {
            s_frame_idx = (s_frame_idx + 1) % GIF_FRAME_COUNT;
            show_frame(SUCCESS_GIF_IDX, s_frame_idx);
            s_frame_ts = now;
        }
        if (cmd_byte == VA_START_CMD) {
            uint8_t next = s_level + 1;
            if (next < TOTAL_LEVELS && cmd_param == (uint8_t)(next + 1)) {
                /* 进入下一关：切换 GIF 到关卡动画，开始检测 */
                s_level     = next;
                s_gif_idx   = s_level;
                s_frame_idx = 0;
                s_frame_ts  = now;
                enter_detecting();
            } else if (next >= TOTAL_LEVELS && cmd_param == VA_ALL_DONE_PARAM) {
                /* 全部完成确认 */
                s_state = FSM_ALL_DONE;
                printf("[FSM] ALL DONE!\r\n");
            }
        }
        break;

    /* ──────────────────────── ALL_DONE ─────────────────────── */
    case FSM_ALL_DONE:
        /* 继续循环播成功 GIF */
        if (now - s_frame_ts >= GIF_FRAME_INTERVAL) {
            s_frame_idx = (s_frame_idx + 1) % GIF_FRAME_COUNT;
            show_frame(SUCCESS_GIF_IDX, s_frame_idx);
            s_frame_ts = now;
        }
        break;

    default: break;
    }
}

FsmState_t FSM_GetState(void) { return s_state; }
uint8_t    FSM_GetLevel(void) { return s_level; }
