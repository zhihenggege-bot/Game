#ifndef __FLASH_LOADER_H__
#define __FLASH_LOADER_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"

/**
 * @brief 上电后检测 UART1 握手，收到 "GIF_PROG" 则进入 Flash 烧录模式。
 *        烧录完成后系统自动复位，本函数不会返回。
 *        若 2 秒内无握手则立即返回 0，继续正常运行。
 * @return 0 = 无握手，继续正常运行
 */
uint8_t FlashLoader_Run(void);

#ifdef __cplusplus
}
#endif

#endif /* __FLASH_LOADER_H__ */
