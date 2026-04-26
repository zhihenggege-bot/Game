#ifndef __VOICE_PROTO_H__
#define __VOICE_PROTO_H__

/**
 * ============================================================
 * STM32 ↔ 语音助手  自定义串口协议  (UART2, 115200 8N1)
 * ============================================================
 *
 * 帧格式（固定 4 字节）：
 *   [0xAA] [CMD] [PARAM] [0x55]
 *     │       │     │      └─ 结束标志
 *     │       │     └──────── 参数（关卡编号 1~5 或特殊值）
 *     │       └────────────── 命令字节
 *     └────────────────────── 起始标志
 *
 * 校验规则：frame[0]==0xAA && frame[3]==0x55
 *
 * ──────────────────────────────────────────
 * 命令总表
 * ──────────────────────────────────────────
 *
 * 【语音助手 → STM32】（STM32 接收）
 *  AA A5 5A 55   VA_READY            用户说"准备好了"
 *  AA 02 01 55   VA_START  (N=1)     语音播报第1关完毕，开始检测
 *  AA 02 02 55   VA_START  (N=2)     语音播报第2关完毕，开始检测
 *  AA 02 03 55   VA_START  (N=3)     语音播报第3关完毕，开始检测
 *  AA 02 04 55   VA_START  (N=4)     语音播报第4关完毕，开始检测
 *  AA 02 05 55   VA_ALL_DONE_ACK     全部通关确认
 *
 * 【STM32 → 语音助手】（STM32 发送）
 *  AA 01 01 55   STM_ANNOUNCE_G1     请播报第1关（向前推）说明（仅首次）
 *  AA AF 01 55   STM_SUCCESS (N=1)   第1关通过
 *  AA AF 02 55   STM_SUCCESS (N=2)   第2关通过
 *  AA AF 03 55   STM_SUCCESS (N=3)   第3关通过
 *  AA AF 04 55   STM_SUCCESS (N=4)   第4关通过（全部完成）
 *  AA FA 01 55   STM_FAIL    (N=1)   第1关超时，重试
 *  AA FA 02 55   STM_FAIL    (N=2)   第2关超时，重试
 *  AA FA 03 55   STM_FAIL    (N=3)   第3关超时，重试
 *  AA FA 04 55   STM_FAIL    (N=4)   第4关超时，重试
 *
 * ──────────────────────────────────────────
 * 完整交互时序
 * ──────────────────────────────────────────
 *
 *  上电
 *   语音助手自动播报"欢迎…"            ← 不需要 STM32 触发
 *   用户说"准备好了"
 *   VA→STM32:  AA A5 5A 55  (VA_READY)
 *   STM32→VA:  AA 01 01 55  (请播第1关说明)
 *   VA 播报 "现在开始向前推"
 *   VA→STM32:  AA 02 01 55  (VA_START G1)   ← 开始 10s 检测
 *     成功 → STM32→VA: AA AF 01 55
 *             VA 播报 "完成了你真棒，现在开始向上举"
 *             VA→STM32: AA 02 02 55          ← 开始 G2 检测
 *     超时 → STM32→VA: AA FA 01 55
 *             VA 播报 "不对哦，再来一次吧"
 *             VA→STM32: AA 02 01 55          ← 重试 G1
 *   ... 第2~4关同理 ...
 *   G4成功 → STM32→VA: AA AF 04 55
 *            VA 播报 "真棒全部完成了"
 *            VA→STM32: AA 02 05 55           ← 全部完成确认
 */

#ifdef __cplusplus
extern "C" {
#endif

#include <stdint.h>

/* ── 帧结构 ── */
#define PROTO_SOF   0xAAU   /* 帧头 */
#define PROTO_EOF   0x55U   /* 帧尾 */
#define PROTO_LEN   4U      /* 固定帧长 */

/* ── 语音助手 → STM32 命令字节 ── */
#define VA_READY_CMD        0xA5U   /* 配合 PARAM=0x5A */
#define VA_READY_PARAM      0x5AU
#define VA_START_CMD        0x02U   /* PARAM = 关卡编号 1~4 */
#define VA_ALL_DONE_PARAM   0x05U   /* PARAM=5 表示全部完成确认 */

/* ── STM32 → 语音助手 命令字节 ── */
#define STM_ANNOUNCE_G1_CMD   0x01U   /* 仅第1关使用，PARAM=0x01 */
#define STM_ANNOUNCE_G1_PARAM 0x01U
#define STM_SUCCESS_CMD       0xAFU   /* PARAM = 关卡编号 1~4 */
#define STM_FAIL_CMD          0xFAU   /* PARAM = 关卡编号 1~4 */

/* ── 构建帧到 buf（调用方保证 buf 至少 4 字节）── */
static inline void PROTO_BuildFrame(uint8_t cmd, uint8_t param, uint8_t buf[4])
{
    buf[0] = PROTO_SOF;
    buf[1] = cmd;
    buf[2] = param;
    buf[3] = PROTO_EOF;
}

/* ── 校验接收到的帧，返回 1 有效 / 0 无效 ── */
static inline uint8_t PROTO_ValidateFrame(const uint8_t buf[4])
{
    return (buf[0] == PROTO_SOF) && (buf[3] == PROTO_EOF);
}

/* ── 从帧中提取命令字节 ── */
static inline uint8_t PROTO_GetCmd(const uint8_t buf[4])
{
    return buf[1];
}

/* ── 从帧中提取参数字节 ── */
static inline uint8_t PROTO_GetParam(const uint8_t buf[4])
{
    return buf[2];
}

#ifdef __cplusplus
}
#endif

#endif /* __VOICE_PROTO_H__ */
