#include "w25qxx.h"
#include <string.h>

/* ------------------------------------------------------------------ */
/* 内部辅助                                                            */
/* ------------------------------------------------------------------ */

static uint8_t W25Q_SPI_Transfer(uint8_t data)
{
    uint8_t rx;
    HAL_SPI_TransmitReceive(&hspi1, &data, &rx, 1, HAL_MAX_DELAY);
    return rx;
}

static void W25Q_WaitBusy(void)
{
    W25Q_CS_LOW();
    W25Q_SPI_Transfer(W25Q_CMD_READ_SR1);
    while (W25Q_SPI_Transfer(0xFF) & W25Q_SR1_BUSY)
        ;
    W25Q_CS_HIGH();
}

static void W25Q_WriteEnable(void)
{
    W25Q_CS_LOW();
    W25Q_SPI_Transfer(W25Q_CMD_WRITE_ENABLE);
    W25Q_CS_HIGH();
}

/* ------------------------------------------------------------------ */
/* 公开接口                                                            */
/* ------------------------------------------------------------------ */

/**
 * @brief 初始化，唤醒 Flash 并读 JEDEC ID 验证
 * @return 1=成功, 0=失败(未检测到 W25Q 系列)
 */
uint8_t W25Q_Init(void)
{
    /* 先拉高 CS，确保初始状态正确 */
    W25Q_CS_HIGH();
    HAL_Delay(5);

    /* 上电唤醒 */
    W25Q_CS_LOW();
    W25Q_SPI_Transfer(W25Q_CMD_POWER_UP);
    W25Q_CS_HIGH();
    HAL_Delay(1);

    /* 读 JEDEC ID：Winbond = 0xEF */
    uint32_t id = W25Q_ReadID();
    uint8_t mfr = (uint8_t)(id >> 16);
    /* 接受 Winbond(0xEF) 和 PUYA(0x85) 兼容片 */
    return (mfr == 0xEF || mfr == 0x85) ? 1 : 0;
}

/**
 * @brief 读 JEDEC ID (3字节)
 * @return 例如 W25Q64 = 0xEF4017
 */
uint32_t W25Q_ReadID(void)
{
    uint32_t id = 0;
    W25Q_CS_LOW();
    W25Q_SPI_Transfer(W25Q_CMD_JEDEC_ID);
    id |= (uint32_t)W25Q_SPI_Transfer(0xFF) << 16;
    id |= (uint32_t)W25Q_SPI_Transfer(0xFF) << 8;
    id |= (uint32_t)W25Q_SPI_Transfer(0xFF);
    W25Q_CS_HIGH();
    return id;
}

/**
 * @brief 从指定地址读取数据
 */
void W25Q_Read(uint32_t addr, uint8_t *buf, uint32_t len)
{
    uint8_t cmd[4] = {
        W25Q_CMD_READ,
        (addr >> 16) & 0xFF,
        (addr >>  8) & 0xFF,
         addr        & 0xFF
    };
    uint8_t rxcmd[4];
    W25Q_CS_LOW();
    HAL_SPI_TransmitReceive(&hspi1, cmd, rxcmd, 4, HAL_MAX_DELAY);
    /* 批量接收：HAL_SPI_Receive 全双工模式自动发送 0xFF dummy */
    HAL_SPI_Receive(&hspi1, buf, (uint16_t)(len > 65535U ? 65535U : len), HAL_MAX_DELAY);
    /* 处理 len > 65535 的情况（大帧分段接收） */
    if (len > 65535U) {
        uint32_t remain = len - 65535U;
        uint32_t done   = 65535U;
        while (remain > 0) {
            uint16_t sz = (remain > 65535U) ? 65535U : (uint16_t)remain;
            HAL_SPI_Receive(&hspi1, buf + done, sz, HAL_MAX_DELAY);
            done   += sz;
            remain -= sz;
        }
    }
    W25Q_CS_HIGH();
}

/**
 * @brief 启动 DMA 非阻塞读 Flash，返回前 CS 保持 LOW
 *        读完后在 HAL_SPI_RxCpltCallback 中调用 W25Q_ReadDMA_Finish()
 * @note  len 不超过 65535
 */
void W25Q_ReadDMA_Start(uint32_t addr, uint8_t *buf, uint16_t len)
{
    uint8_t cmd[4] = {
        W25Q_CMD_READ,
        (addr >> 16) & 0xFF,
        (addr >>  8) & 0xFF,
         addr        & 0xFF
    };
    uint8_t rxcmd[4];
    W25Q_CS_LOW();
    /* 命令字节少，用 polling 即可 */
    HAL_SPI_TransmitReceive(&hspi1, cmd, rxcmd, 4, HAL_MAX_DELAY);
    /* 启动 DMA RX，HAL 会同时用 TX DMA 发 dummy 0xFF */
    HAL_SPI_Receive_DMA(&hspi1, buf, len);
    /* CS 在 DMA 完成回调中拉高 */
}

void W25Q_ReadDMA_Finish(void)
{
    W25Q_CS_HIGH();
}

/**
 * @brief 擦除一个扇区 (4KB)，addr 会自动对齐到扇区边界
 */
void W25Q_SectorErase(uint32_t addr)
{
    addr &= ~(W25Q_SECTOR_SIZE - 1U);
    W25Q_WriteEnable();
    W25Q_CS_LOW();
    W25Q_SPI_Transfer(W25Q_CMD_SECTOR_ERASE);
    W25Q_SPI_Transfer((addr >> 16) & 0xFF);
    W25Q_SPI_Transfer((addr >>  8) & 0xFF);
    W25Q_SPI_Transfer( addr        & 0xFF);
    W25Q_CS_HIGH();
    W25Q_WaitBusy();
}

/**
 * @brief 擦除一个 64KB Block，addr 对齐到 64KB 边界
 */
void W25Q_BlockErase64K(uint32_t addr)
{
    addr &= ~(W25Q_BLOCK_SIZE - 1U);
    W25Q_WriteEnable();
    W25Q_CS_LOW();
    W25Q_SPI_Transfer(W25Q_CMD_BLOCK_ERASE64);
    W25Q_SPI_Transfer((addr >> 16) & 0xFF);
    W25Q_SPI_Transfer((addr >>  8) & 0xFF);
    W25Q_SPI_Transfer( addr        & 0xFF);
    W25Q_CS_HIGH();
    W25Q_WaitBusy();
}

/**
 * @brief 写一页 (最多 256 字节)，调用者须保证 addr 在同一页内
 */
void W25Q_WritePage(uint32_t addr, const uint8_t *buf, uint16_t len)
{
    if (len == 0 || len > W25Q_PAGE_SIZE) return;
    W25Q_WriteEnable();
    W25Q_CS_LOW();
    W25Q_SPI_Transfer(W25Q_CMD_PAGE_PROG);
    W25Q_SPI_Transfer((addr >> 16) & 0xFF);
    W25Q_SPI_Transfer((addr >>  8) & 0xFF);
    W25Q_SPI_Transfer( addr        & 0xFF);
    for (uint16_t i = 0; i < len; i++)
        W25Q_SPI_Transfer(buf[i]);
    W25Q_CS_HIGH();
    W25Q_WaitBusy();
}

/**
 * @brief 跨页安全写入任意长度数据（自动分页，不自动擦除）
 */
void W25Q_Write(uint32_t addr, const uint8_t *buf, uint32_t len)
{
    while (len > 0)
    {
        /* 当前页内剩余字节 */
        uint16_t page_remain = W25Q_PAGE_SIZE - (addr & (W25Q_PAGE_SIZE - 1U));
        if (page_remain > len) page_remain = (uint16_t)len;
        W25Q_WritePage(addr, buf, page_remain);
        addr += page_remain;
        buf  += page_remain;
        len  -= page_remain;
    }
}

/* ------------------------------------------------------------------ */
/* GIF 帧辅助                                                          */
/* ------------------------------------------------------------------ */

uint32_t W25Q_GifFrameAddr(uint8_t gif_index, uint8_t frame_index)
{
    return GIF_BASE_ADDR + ((uint32_t)(gif_index * GIF_FRAME_COUNT + frame_index)) * GIF_FRAME_SIZE_STOR;
}

void W25Q_ReadGifFrame(uint8_t gif_index, uint8_t frame_index, uint8_t *buf)
{
    W25Q_Read(W25Q_GifFrameAddr(gif_index, frame_index), buf, GIF_FRAME_SIZE_RAW);
}
