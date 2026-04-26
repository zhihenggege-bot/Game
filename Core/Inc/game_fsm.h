#ifndef __GAME_FSM_H__
#define __GAME_FSM_H__

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

/* ── 游戏状态 ── */
typedef enum {
    FSM_IDLE        = 0,  /* 等待语音助手发 VA_READY */
    FSM_ANNOUNCING,       /* 已发 STM_ANNOUNCE_Gn，等待 VA_START_Gn */
    FSM_DETECTING,        /* 正在检测手势，10s 倒计时 */
    FSM_SUCCESS,          /* 本关成功，显示成功 GIF，等 2s 后进入下一关 */
    FSM_ALL_DONE,         /* 全部 5 关通过 */
} FsmState_t;

/* ── 初始化（上电调用一次）── */
void FSM_Init(void);

/* ── 主循环中每次调用，传入当前 MPU6050 数据（未接入时传 0）── */
void FSM_Tick(int16_t AX, int16_t AY, int16_t AZ);

/* ── UART2 中断收到 1 字节时调用 ── */
void FSM_OnUart2Byte(uint8_t byte);

/* ── 查询当前状态（供外部显示调试用）── */
FsmState_t FSM_GetState(void);

/* ── 查询当前关卡（0~TOTAL_LEVELS-1）── */
uint8_t FSM_GetLevel(void);

#ifdef __cplusplus
}
#endif

#endif /* __GAME_FSM_H__ */
