/**
 * flash_loader.c
 *
 * 通过 USART1 接收 RGB565 帧数据，写入片外 W25Q64 Flash。
 *
 * 协议（PC → STM32）：
 *   握手：    PC 发 "GIF_PROG"(8B) → STM32 回 "READY\n"
 *   每块：    [0xAA][addr_h][addr_m][addr_l][len_h][len_l][data×len][crc_h][crc_l]
 *              → STM32 回 0x06(ACK) 或 0x15(NAK，请重发)
 *   结束：    PC 发 [0xFF×5] → STM32 回 "DONE\n" 并复位
 *
 * Flash 地址布局：
 *   GIF[i] Frame[j] @ (i*5 + j) * 155648
 */

#include "flash_loader.h"
#include "w25qxx.h"
#include "usart.h"
#include <string.h>

/* 使用 USART1（PA9=TX / PA10=RX，连接 CH340） */
#define FL_UART         huart1

/* CRC16-CCITT（多项式 0x1021，初始值 0xFFFF） */
static uint16_t crc16_ccitt(const uint8_t *data, uint16_t len)
{
    uint16_t crc = 0xFFFF;
    for (uint16_t i = 0; i < len; i++) {
        crc ^= (uint16_t)data[i] << 8;
        for (int j = 0; j < 8; j++)
            crc = (crc & 0x8000U) ? ((crc << 1) ^ 0x1021U) : (crc << 1);
    }
    return crc;
}

static void fl_tx(const uint8_t *buf, uint16_t len)
{
    HAL_UART_Transmit(&FL_UART, (uint8_t *)buf, len, 1000);
}

static void fl_tx_str(const char *s)
{
    fl_tx((const uint8_t *)s, (uint16_t)strlen(s));
}

static HAL_StatusTypeDef fl_rx(uint8_t *buf, uint16_t len, uint32_t timeout_ms)
{
    return HAL_UART_Receive(&FL_UART, buf, len, timeout_ms);
}

uint8_t FlashLoader_Run(void)
{
    uint8_t magic[8] = {0};

    /* 等待握手魔数 "GIF_PROG"，超时 2000ms */
    if (fl_rx(magic, 8, 2000) != HAL_OK) return 0;
    if (memcmp(magic, "GIF_PROG", 8) != 0) return 0;

    fl_tx_str("READY\n");

    static uint8_t chunk_buf[4096];
    const uint8_t ACK = 0x06;
    const uint8_t NAK = 0x15;
    uint8_t ff_count = 0;

    while (1)
    {
        uint8_t hdr = 0;
        /* 等待包头，超时 30s（PC 可能在转换帧，较慢） */
        if (fl_rx(&hdr, 1, 30000) != HAL_OK) break;

        /* 结束标志：连续 5 个 0xFF */
        if (hdr == 0xFF) {
            ff_count++;
            if (ff_count >= 5) {
                fl_tx_str("DONE\n");
                HAL_Delay(200);
                NVIC_SystemReset(); /* 不会返回 */
            }
            continue;
        }
        ff_count = 0;

        if (hdr != 0xAA) {
            fl_tx(&NAK, 1);
            continue;
        }

        /* addr(3B) + len(2B) */
        uint8_t meta[5];
        if (fl_rx(meta, 5, 1000) != HAL_OK) { fl_tx(&NAK, 1); continue; }

        uint32_t addr = ((uint32_t)meta[0] << 16)
                      | ((uint32_t)meta[1] <<  8)
                      |  (uint32_t)meta[2];
        uint16_t dlen = ((uint16_t)meta[3] << 8) | meta[4];

        if (dlen == 0 || dlen > 4096) { fl_tx(&NAK, 1); continue; }

        /* 数据（最多 4096B @ 115200bps ≈ 360ms，给 2000ms 余量） */
        if (fl_rx(chunk_buf, dlen, 2000) != HAL_OK) { fl_tx(&NAK, 1); continue; }

        /* CRC16 校验 */
        uint8_t crc_rx[2];
        if (fl_rx(crc_rx, 2, 500) != HAL_OK) { fl_tx(&NAK, 1); continue; }
        uint16_t crc_exp = ((uint16_t)crc_rx[0] << 8) | crc_rx[1];
        if (crc16_ccitt(chunk_buf, dlen) != crc_exp) { fl_tx(&NAK, 1); continue; }

        /* addr 对齐到 sector 边界时先擦除该 4KB sector */
        if ((addr & 0xFFFU) == 0U) {
            W25Q_SectorErase(addr);
        }

        W25Q_Write(addr, chunk_buf, dlen);
        fl_tx(&ACK, 1);
    }

    return 1;
}
