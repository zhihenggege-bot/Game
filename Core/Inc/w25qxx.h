#ifndef __W25QXX_H__
#define __W25QXX_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"
#include "spi.h"

/* CS 引脚操作 */
#define W25Q_CS_LOW()   HAL_GPIO_WritePin(F_CS_GPIO_Port, F_CS_Pin, GPIO_PIN_RESET)
#define W25Q_CS_HIGH()  HAL_GPIO_WritePin(F_CS_GPIO_Port, F_CS_Pin, GPIO_PIN_SET)

/* 常用指令 */
#define W25Q_CMD_WRITE_ENABLE   0x06
#define W25Q_CMD_WRITE_DISABLE  0x04
#define W25Q_CMD_READ_SR1       0x05
#define W25Q_CMD_JEDEC_ID       0x9F
#define W25Q_CMD_READ           0x03
#define W25Q_CMD_PAGE_PROG      0x02
#define W25Q_CMD_SECTOR_ERASE   0x20   /* 4KB */
#define W25Q_CMD_BLOCK_ERASE64  0xD8   /* 64KB */
#define W25Q_CMD_CHIP_ERASE     0xC7
#define W25Q_CMD_POWER_UP       0xAB

#define W25Q_SR1_BUSY           0x01

/* Flash 容量参数 (W25Q64 = 8MB) */
#define W25Q_PAGE_SIZE          256U
#define W25Q_SECTOR_SIZE        4096U
#define W25Q_BLOCK_SIZE         65536U
#define W25Q_TOTAL_SIZE         (8UL * 1024 * 1024)  /* 8MB */

/* GIF 存储参数（5个GIF × 5帧 × 240×320 RGB565，4KB 对齐） */
#define GIF_COUNT               5U
#define GIF_FRAME_COUNT         5U
#define GIF_WIDTH               240U
#define GIF_HEIGHT              320U
#define GIF_FRAME_PIXELS        (GIF_WIDTH * GIF_HEIGHT)
#define GIF_FRAME_SIZE_RAW      (GIF_FRAME_PIXELS * 2U)        /* 153600 bytes */
#define GIF_FRAME_SIZE_STOR     (((GIF_FRAME_SIZE_RAW + 4095U) / 4096U) * 4096U)  /* 155648 bytes */
#define GIF_BASE_ADDR           0x000000UL

uint8_t  W25Q_Init(void);
uint32_t W25Q_ReadID(void);
void     W25Q_Read(uint32_t addr, uint8_t *buf, uint32_t len);
void     W25Q_SectorErase(uint32_t addr);
void     W25Q_BlockErase64K(uint32_t addr);
void     W25Q_WritePage(uint32_t addr, const uint8_t *buf, uint16_t len);
void     W25Q_Write(uint32_t addr, const uint8_t *buf, uint32_t len);

/* GIF 帧播放辅助 */
uint32_t W25Q_GifFrameAddr(uint8_t gif_index, uint8_t frame_index);
void     W25Q_ReadGifFrame(uint8_t gif_index, uint8_t frame_index, uint8_t *buf);

/* DMA 非阻塞读（调用方保持 CS，回调中释放 CS）
 *   W25Q_ReadDMA_Start : 发命令（polling 4B）+ 启动 DMA RX，立即返回
 *   W25Q_ReadDMA_Finish: 在 HAL_SPI_RxCpltCallback 里调用，拉高 CS
 */
void W25Q_ReadDMA_Start(uint32_t addr, uint8_t *buf, uint16_t len);
void W25Q_ReadDMA_Finish(void);

#ifdef __cplusplus
}
#endif

#endif /* __W25QXX_H__ */
