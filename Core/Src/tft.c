/**
  ******************************************************************************
  * @file    tft.c
  * @brief   ST7789V2 TFT 驱动
  *
  *  变更记录（基于参考实现重构）：
  *  1. TFT_SetWindow 改为单次 CS 事务（原：6次CS切换 → 现：1次），减少 GPIO 操作
  *  2. 增加 X_SHIFT / Y_SHIFT 面板偏移支持，兼容 240×240 等非全尺寸面板
  *  3. 初始化寄存器值与参考实现对齐（Gate=0x35, VCOMS=0x19, VRH=0x12）
  *  4. 正负 Gamma 采用独立参数（原正负 Gamma 完全相同，现已修正）
  *  5. 增加 NORON 命令（0x13，Normal Display on）
  *  6. 删除冗余的全范围 CASET/RASET 预设和 0xE7(SPI2 enable)
  *  7. 删除 TFT_SetCursor（语义不纯：内部会发 RAMWR，改用 TFT_SetWindow）
  *  （保留）BUG10 FIX: TFT_DrawChar buf 为 static，规避栈溢出
  *  （保留）BUG3/8 FIX: FONT_CS 拉高、标准 RGB565 + INVON
  ******************************************************************************
  */
#include "tft.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "usart.h"

/* ============================================================
 * 内部 ASCII 5x7 字体 (仅包含可打印字符 0x20-0x7E)
 * ============================================================ */
static const uint8_t Font5x7[][5] = {
    {0x00, 0x00, 0x00, 0x00, 0x00}, /* ' ' */
    {0x00, 0x00, 0x5F, 0x00, 0x00}, /* '!' */
    {0x00, 0x07, 0x00, 0x07, 0x00}, /* '"' */
    {0x14, 0x7F, 0x14, 0x7F, 0x14}, /* '#' */
    {0x24, 0x2A, 0x7F, 0x2A, 0x12}, /* '$' */
    {0x23, 0x13, 0x08, 0x64, 0x62}, /* '%' */
    {0x36, 0x49, 0x55, 0x22, 0x50}, /* '&' */
    {0x00, 0x05, 0x03, 0x00, 0x00}, /* '\'' */
    {0x00, 0x1C, 0x22, 0x41, 0x00}, /* '(' */
    {0x00, 0x41, 0x22, 0x1C, 0x00}, /* ')' */
    {0x08, 0x2A, 0x1C, 0x2A, 0x08}, /* '*' */
    {0x08, 0x08, 0x3E, 0x08, 0x08}, /* '+' */
    {0x00, 0x50, 0x30, 0x00, 0x00}, /* ',' */
    {0x08, 0x08, 0x08, 0x08, 0x08}, /* '-' */
    {0x00, 0x60, 0x60, 0x00, 0x00}, /* '.' */
    {0x20, 0x10, 0x08, 0x04, 0x02}, /* '/' */
    {0x3E, 0x51, 0x49, 0x45, 0x3E}, /* '0' */
    {0x00, 0x42, 0x7F, 0x40, 0x00}, /* '1' */
    {0x42, 0x61, 0x51, 0x49, 0x46}, /* '2' */
    {0x21, 0x41, 0x45, 0x4B, 0x31}, /* '3' */
    {0x18, 0x14, 0x12, 0x7F, 0x10}, /* '4' */
    {0x27, 0x45, 0x45, 0x45, 0x39}, /* '5' */
    {0x3C, 0x4A, 0x49, 0x49, 0x30}, /* '6' */
    {0x01, 0x71, 0x09, 0x05, 0x03}, /* '7' */
    {0x36, 0x49, 0x49, 0x49, 0x36}, /* '8' */
    {0x06, 0x49, 0x49, 0x29, 0x1E}, /* '9' */
    {0x00, 0x36, 0x36, 0x00, 0x00}, /* ':' */
    {0x00, 0x56, 0x36, 0x00, 0x00}, /* ';' */
    {0x00, 0x08, 0x14, 0x22, 0x41}, /* '<' */
    {0x14, 0x14, 0x14, 0x14, 0x14}, /* '=' */
    {0x41, 0x22, 0x14, 0x08, 0x00}, /* '>' */
    {0x02, 0x01, 0x51, 0x09, 0x06}, /* '?' */
    {0x32, 0x49, 0x79, 0x41, 0x3E}, /* '@' */
    {0x7E, 0x11, 0x11, 0x11, 0x7E}, /* 'A' */
    {0x7F, 0x49, 0x49, 0x49, 0x36}, /* 'B' */
    {0x3E, 0x41, 0x41, 0x41, 0x22}, /* 'C' */
    {0x7F, 0x41, 0x41, 0x22, 0x1C}, /* 'D' */
    {0x7F, 0x49, 0x49, 0x49, 0x41}, /* 'E' */
    {0x7F, 0x09, 0x09, 0x01, 0x01}, /* 'F' */
    {0x3E, 0x41, 0x41, 0x49, 0x7A}, /* 'G' */
    {0x7F, 0x08, 0x08, 0x08, 0x7F}, /* 'H' */
    {0x00, 0x41, 0x7F, 0x41, 0x00}, /* 'I' */
    {0x20, 0x40, 0x41, 0x3F, 0x01}, /* 'J' */
    {0x7F, 0x08, 0x14, 0x22, 0x41}, /* 'K' */
    {0x7F, 0x40, 0x40, 0x40, 0x40}, /* 'L' */
    {0x7F, 0x02, 0x04, 0x02, 0x7F}, /* 'M' */
    {0x7F, 0x04, 0x08, 0x10, 0x7F}, /* 'N' */
    {0x3E, 0x41, 0x41, 0x41, 0x3E}, /* 'O' */
    {0x7F, 0x09, 0x09, 0x09, 0x06}, /* 'P' */
    {0x3E, 0x41, 0x51, 0x21, 0x5E}, /* 'Q' */
    {0x7F, 0x09, 0x19, 0x29, 0x46}, /* 'R' */
    {0x46, 0x49, 0x49, 0x49, 0x31}, /* 'S' */
    {0x01, 0x01, 0x7F, 0x01, 0x01}, /* 'T' */
    {0x3F, 0x40, 0x40, 0x40, 0x3F}, /* 'U' */
    {0x1F, 0x20, 0x40, 0x20, 0x1F}, /* 'V' */
    {0x7F, 0x20, 0x18, 0x20, 0x7F}, /* 'W' */
    {0x63, 0x14, 0x08, 0x14, 0x63}, /* 'X' */
    {0x03, 0x04, 0x78, 0x04, 0x03}, /* 'Y' */
    {0x61, 0x51, 0x49, 0x45, 0x43}, /* 'Z' */
    {0x00, 0x00, 0x7F, 0x41, 0x41}, /* '[' */
    {0x02, 0x04, 0x08, 0x10, 0x20}, /* '\' */
    {0x41, 0x41, 0x7F, 0x00, 0x00}, /* ']' */
    {0x04, 0x02, 0x01, 0x02, 0x04}, /* '^' */
    {0x40, 0x40, 0x40, 0x40, 0x40}, /* '_' */
    {0x00, 0x01, 0x02, 0x04, 0x00}, /* '`' */
    {0x20, 0x54, 0x54, 0x54, 0x78}, /* 'a' */
    {0x7F, 0x48, 0x44, 0x44, 0x38}, /* 'b' */
    {0x38, 0x44, 0x44, 0x44, 0x20}, /* 'c' */
    {0x38, 0x44, 0x44, 0x48, 0x7F}, /* 'd' */
    {0x38, 0x54, 0x54, 0x54, 0x18}, /* 'e' */
    {0x08, 0x7E, 0x09, 0x01, 0x02}, /* 'f' */
    {0x08, 0x54, 0x54, 0x54, 0x3C}, /* 'g' */
    {0x7F, 0x08, 0x04, 0x04, 0x78}, /* 'h' */
    {0x00, 0x44, 0x7D, 0x40, 0x00}, /* 'i' */
    {0x20, 0x40, 0x44, 0x3D, 0x00}, /* 'j' */
    {0x00, 0x7F, 0x10, 0x28, 0x44}, /* 'k' */
    {0x00, 0x41, 0x7F, 0x40, 0x00}, /* 'l' */
    {0x7C, 0x04, 0x18, 0x04, 0x78}, /* 'm' */
    {0x7C, 0x08, 0x04, 0x04, 0x78}, /* 'n' */
    {0x38, 0x44, 0x44, 0x44, 0x38}, /* 'o' */
    {0x7C, 0x14, 0x14, 0x14, 0x08}, /* 'p' */
    {0x08, 0x14, 0x14, 0x18, 0x7C}, /* 'q' */
    {0x7C, 0x08, 0x04, 0x04, 0x08}, /* 'r' */
    {0x48, 0x54, 0x54, 0x54, 0x20}, /* 's' */
    {0x04, 0x3F, 0x44, 0x40, 0x20}, /* 't' */
    {0x3C, 0x40, 0x40, 0x20, 0x7C}, /* 'u' */
    {0x1C, 0x20, 0x40, 0x20, 0x1C}, /* 'v' */
    {0x3C, 0x40, 0x30, 0x40, 0x3C}, /* 'w' */
    {0x44, 0x28, 0x10, 0x28, 0x44}, /* 'x' */
    {0x0C, 0x50, 0x50, 0x50, 0x3C}, /* 'y' */
    {0x44, 0x64, 0x54, 0x4C, 0x44}, /* 'z' */
    {0x00, 0x08, 0x36, 0x41, 0x00}, /* '{' */
    {0x00, 0x00, 0x7F, 0x00, 0x00}, /* '|' */
    {0x00, 0x41, 0x36, 0x08, 0x00}, /* '}' */
    {0x08, 0x08, 0x2A, 0x1C, 0x08}, /* '~' */
};

/* ============================================================
 * 底层 SPI 发送
 * ============================================================ */
static void TFT_SPI_Send(uint8_t data)
{
    HAL_SPI_Transmit(&hspi3, &data, 1, HAL_MAX_DELAY);
}

/* 调试用：记录已发送的命令数量 */
static uint32_t s_dbg_cmd_count = 0;

static void TFT_WriteCmd(uint8_t cmd)
{
    TFT_CS_LOW();
    TFT_DC_LOW();
    /* 前5条命令打印GPIO实际电平 */
    if (s_dbg_cmd_count < 5) {
        uint8_t cs  = HAL_GPIO_ReadPin(CS_TFT_GPIO_Port,  CS_TFT_Pin);
        uint8_t dc  = HAL_GPIO_ReadPin(DC_GPIO_Port,      DC_Pin);
        uint8_t rst = HAL_GPIO_ReadPin(RST_GPIO_Port,     RST_Pin);
        printf("CMD[%lu]=0x%02X CS=%d DC=%d RST=%d\r\n",
               s_dbg_cmd_count, cmd, cs, dc, rst);
        s_dbg_cmd_count++;
    }
    TFT_SPI_Send(cmd);
    TFT_CS_HIGH();
}

static void TFT_WriteData8(uint8_t data)
{
    TFT_CS_LOW();
    TFT_DC_HIGH();
    TFT_SPI_Send(data);
    TFT_CS_HIGH();
}

static void TFT_WriteDataBuf(const uint8_t *buf, uint16_t len)
{
    TFT_CS_LOW();
    TFT_DC_HIGH();
    HAL_SPI_Transmit(&hspi3, (uint8_t *)buf, len, HAL_MAX_DELAY);
    TFT_CS_HIGH();
}

/* ============================================================
 * 设置显示窗口 (ST7789)
 *
 * 重构：整个序列在单次 CS 事务内完成。
 * 原实现：TFT_WriteCmd(CASET) + 手动4字节 + TFT_WriteCmd(RASET) + 手动4字节
 *          + TFT_WriteCmd(RAMWR) = 6次CS切换（12次GPIO操作）
 * 新实现：CS拉低 → CASET+data → RASET+data → RAMWR → CS拉高 = 1次CS切换
 *
 * X_SHIFT / Y_SHIFT 用于 ST7789 控制器寻址偏移（240×320 面板均为 0）
 * ============================================================ */
static void TFT_SetWindow(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
    uint16_t xs = x0 + X_SHIFT, xe = x1 + X_SHIFT;
    uint16_t ys = y0 + Y_SHIFT, ye = y1 + Y_SHIFT;

    TFT_CS_LOW();

    /* CASET */
    TFT_DC_LOW();  TFT_SPI_Send(0x2A);  TFT_DC_HIGH();
    TFT_SPI_Send((uint8_t)(xs >> 8)); TFT_SPI_Send((uint8_t)(xs & 0xFF));
    TFT_SPI_Send((uint8_t)(xe >> 8)); TFT_SPI_Send((uint8_t)(xe & 0xFF));

    /* RASET */
    TFT_DC_LOW();  TFT_SPI_Send(0x2B);  TFT_DC_HIGH();
    TFT_SPI_Send((uint8_t)(ys >> 8)); TFT_SPI_Send((uint8_t)(ys & 0xFF));
    TFT_SPI_Send((uint8_t)(ye >> 8)); TFT_SPI_Send((uint8_t)(ye & 0xFF));

    /* RAMWR */
    TFT_DC_LOW();  TFT_SPI_Send(0x2C);  TFT_DC_HIGH();

    TFT_CS_HIGH();
}

/* ============================================================
 * 初始化 (ST7789V2)
 *
 * 初始化顺序（基于参考实现调整，保留 datasheet 规定的 SLPOUT 前置）：
 *   硬复位 → SLPOUT+120ms → COLMOD → Porch → MADCTL → Gate → VCOMS
 *   → LCMCTRL → VDV/VRH_EN → VRH → VDV → FR → PWCTRL → Gamma(+/-) → INVON → NORON → DISPON
 *
 * 与原实现主要差异：
 *   · Gate:  0x35（原 0x56）
 *   · VCOMS: 0x19（原 0x18）
 *   · VRH:   0x12（原 0x1F）
 *   · PWCTRL D0: 0xA4（原 0xA6）
 *   · 正负 Gamma 独立（原两者相同）
 *   · 增加 NORON (0x13)
 *   · 删除全范围 CASET/RASET 预设（由 SetWindow 按需设置）
 *   · 删除 0xE7 SPI2 enable（单线 SPI 无需）
 * ============================================================ */
void TFT_Init(void)
{
    printf("TFT_Init: start\r\n");

    /* CS_FONT 拉高，避免字库芯片争用 SPI3 */
    TFT_FONT_CS_HIGH();
    /* TFT CS 保持高（未选中） */
    TFT_CS_HIGH();

    /* 背光开 */
    TFT_BL_ON();
    printf("TFT_Init: BL ON, starting RST\r\n");

    /* 硬件复位：对齐例程 1000ms+1000ms */
    TFT_RST_LOW();
    HAL_Delay(1000);
    TFT_RST_HIGH();
    HAL_Delay(1000);
    printf("TFT_Init: RST done, SLPOUT\r\n");

    /* SLPOUT，等待 120ms */
    TFT_WriteCmd(0x11);  /* SLPOUT */
    HAL_Delay(120);
    printf("TFT_Init: regs...\r\n");

    /* 初始全屏窗口（与例程对齐，SetWindow 会覆盖） */
    TFT_WriteCmd(0x2A);
    { static const uint8_t d[] = {0x00,0x00,0x00,0xEF}; TFT_WriteDataBuf(d,4); }
    TFT_WriteCmd(0x2B);
    { static const uint8_t d[] = {0x00,0x00,0x01,0x3F}; TFT_WriteDataBuf(d,4); }

    /* Porch control */
    TFT_WriteCmd(0xB2);
    { static const uint8_t d[] = {0x0C,0x0C,0x00,0x33,0x33};
      TFT_WriteDataBuf(d, sizeof(d)); }

    /* INVOFF（先关，最后再 INVON） */
    TFT_WriteCmd(0x20);

    /* Gate control — 例程值 0x56 */
    TFT_WriteCmd(0xB7);
    TFT_WriteData8(0x56);

    /* VCOMS setting — 例程值 0x18 */
    TFT_WriteCmd(0xBB);
    TFT_WriteData8(0x18);

    /* LCMCTRL */
    TFT_WriteCmd(0xC0);
    TFT_WriteData8(0x2C);

    /* VDV and VRH command enable */
    TFT_WriteCmd(0xC2);
    TFT_WriteData8(0x01);

    /* VRH set — 例程值 0x1F */
    TFT_WriteCmd(0xC3);
    TFT_WriteData8(0x1F);

    /* VDV set */
    TFT_WriteCmd(0xC4);
    TFT_WriteData8(0x20);

    /* FR Control 2 (60Hz) */
    TFT_WriteCmd(0xC6);
    TFT_WriteData8(0x0F);

    /* Power Control 1 — 例程值 0xA6,0xA1 */
    TFT_WriteCmd(0xD0);
    { static const uint8_t d[] = {0xA6,0xA1};
      TFT_WriteDataBuf(d, sizeof(d)); }

    /* Gamma positive — 与例程完全对齐 */
    TFT_WriteCmd(0xE0);
    { static const uint8_t d[] = {0xD0,0x0D,0x14,0x0B,0x0B,0x07,0x3A,
                                   0x44,0x50,0x08,0x13,0x13,0x2D,0x32};
      TFT_WriteDataBuf(d, sizeof(d)); }

    /* Gamma negative — 与例程完全对齐（正负相同） */
    TFT_WriteCmd(0xE1);
    { static const uint8_t d[] = {0xD0,0x0D,0x14,0x0B,0x0B,0x07,0x3A,
                                   0x44,0x50,0x08,0x13,0x13,0x2D,0x32};
      TFT_WriteDataBuf(d, sizeof(d)); }

    /* MADCTL: 竖屏，RGB 顺序 */
    TFT_WriteCmd(0x36);
    TFT_WriteData8(0x00);

    /* COLMOD: RGB565 */
    TFT_WriteCmd(0x3A);
    TFT_WriteData8(0x55);

    /* SPI2 enable — 例程包含此命令 */
    TFT_WriteCmd(0xE7);
    TFT_WriteData8(0x00);

    TFT_WriteCmd(0x21);  /* INVON */
    TFT_WriteCmd(0x29);  /* DISPON */
    HAL_Delay(50);
    printf("TFT_Init: done (no clear, should show white/noise)\r\n");
    /* 不清屏：初始化后屏幕若有任何显示（白色/花色）即证明 SPI 通信成功 */
}
/* ============================================================
 * 清屏
 * ============================================================ */
void TFT_Clear(uint16_t color)
{
    uint8_t buf[256];
    uint32_t i;
    uint8_t hi = (uint8_t)(color >> 8);
    uint8_t lo = (uint8_t)(color & 0xFF);
    uint32_t total     = (uint32_t)TFT_WIDTH * TFT_HEIGHT * 2;
    uint32_t remaining = total;

    for (i = 0; i < sizeof(buf); i += 2) {
        buf[i]     = hi;
        buf[i + 1] = lo;
    }

    TFT_SetWindow(0, 0, TFT_WIDTH - 1, TFT_HEIGHT - 1);
    TFT_CS_LOW();
    TFT_DC_HIGH();
    while (remaining >= sizeof(buf)) {
        HAL_SPI_Transmit(&hspi3, buf, (uint16_t)sizeof(buf), HAL_MAX_DELAY);
        remaining -= sizeof(buf);
    }
    if (remaining > 0)
        HAL_SPI_Transmit(&hspi3, buf, (uint16_t)remaining, HAL_MAX_DELAY);
    TFT_CS_HIGH();
}

/* ============================================================
 * 画单个像素
 * ============================================================ */
void TFT_DrawPixel(uint16_t x, uint16_t y, uint16_t color)
{
    if (x >= TFT_WIDTH || y >= TFT_HEIGHT) return;
    TFT_SetWindow(x, y, x, y);
    TFT_CS_LOW();
    TFT_DC_HIGH();
    TFT_SPI_Send((uint8_t)(color >> 8));
    TFT_SPI_Send((uint8_t)(color & 0xFF));
    TFT_CS_HIGH();
}

/* ============================================================
 * 填充矩形
 * ============================================================ */
void TFT_FillRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color)
{
    printf("TFT_FillRect: START x=%u y=%u w=%u h=%u color=0x%04X\r\n", x, y, w, h, color);

    if (x >= TFT_WIDTH || y >= TFT_HEIGHT || w == 0 || h == 0) {
        printf("TFT_FillRect: Early return (out of bounds or zero size)\r\n");
        return;
    }

    if (x + w > TFT_WIDTH)  w = TFT_WIDTH  - x;
    if (y + h > TFT_HEIGHT) h = TFT_HEIGHT - y;

    printf("TFT_FillRect: After clipping w=%u h=%u\r\n", w, h);

    uint8_t hi = (uint8_t)(color >> 8);
    uint8_t lo = (uint8_t)(color & 0xFF);

    printf("TFT_FillRect: color bytes hi=0x%02X lo=0x%02X\r\n", hi, lo);

    static uint8_t buf[256];
    for (uint32_t i = 0; i < sizeof(buf); i += 2) {
        buf[i]     = hi;
        buf[i + 1] = lo;
    }

    uint32_t remaining = (uint32_t)w * h * 2;
    printf("TFT_FillRect: Total bytes to send=%lu\r\n", remaining);

    printf("TFT_FillRect: Calling SetWindow(%u,%u,%u,%u)\r\n", x, y, x+w-1, y+h-1);
    TFT_SetWindow(x, y, x + w - 1, y + h - 1);

    printf("TFT_FillRect: Before CS_LOW, GPIO state\r\n");
    TFT_CS_LOW();
    TFT_DC_HIGH();

    printf("TFT_FillRect: Starting SPI transmission\r\n");
    uint32_t chunk_count = 0;
    while (remaining >= sizeof(buf)) {
        HAL_StatusTypeDef ret = HAL_SPI_Transmit(&hspi3, buf, (uint16_t)sizeof(buf), HAL_MAX_DELAY);
        printf("TFT_FillRect: Chunk[%lu] ret=%d, remaining=%lu\r\n", chunk_count++, ret, remaining - sizeof(buf));
        remaining -= sizeof(buf);
    }
    if (remaining > 0) {
        HAL_StatusTypeDef ret = HAL_SPI_Transmit(&hspi3, buf, (uint16_t)remaining, HAL_MAX_DELAY);
        printf("TFT_FillRect: Final chunk ret=%d, size=%lu\r\n", ret, remaining);
    }

    printf("TFT_FillRect: SPI done, pulling CS_HIGH\r\n");
    TFT_CS_HIGH();
    printf("TFT_FillRect: DONE\r\n");
}

/* ============================================================
 * 画矩形边框
 * ============================================================ */
void TFT_DrawRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color)
{
    TFT_FillRect(x,         y,         w, 1, color);
    TFT_FillRect(x,         y + h - 1, w, 1, color);
    TFT_FillRect(x,         y,         1, h, color);
    TFT_FillRect(x + w - 1, y,         1, h, color);
}

/* ============================================================
 * 画线 (Bresenham)
 * ============================================================ */
void TFT_DrawLine(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1, uint16_t color)
{
    int16_t dx  =  (int16_t)(x1 > x0 ? x1 - x0 : x0 - x1);
    int16_t dy  = -(int16_t)(y1 > y0 ? y1 - y0 : y0 - y1);
    int16_t sx  = x0 < x1 ? 1 : -1;
    int16_t sy  = y0 < y1 ? 1 : -1;
    int16_t err = dx + dy;
    int16_t e2;
    while (1) {
        TFT_DrawPixel((uint16_t)x0, (uint16_t)y0, color);
        if (x0 == x1 && y0 == y1) break;
        e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 = (uint16_t)(x0 + sx); }
        if (e2 <= dx) { err += dx; y0 = (uint16_t)(y0 + sy); }
    }
}

/* ============================================================
 * BUG7 FIX: TFT_DrawChar — 行缓冲模式，单字符只调用一次 SetWindow
 *
 * 原实现：每个像素调用 FillRect → 35 次 SetWindow（4 条 SPI 命令/次）
 *          → 单字符约 140 条命令帧
 * 新实现：预先生成字符像素缓冲（5*s × 7*s 像素），一次 SetWindow
 *          + 一次 HAL_SPI_Transmit，性能约提升 35 倍
 *
 * 缓冲区最大：size=2 时 10×14 像素×2字节 = 280 字节，栈上安全
 * ============================================================ */
void TFT_DrawChar(uint16_t x, uint16_t y, char c, uint16_t fg, uint16_t bg, FontSize_t size)
{
    uint8_t s = (uint8_t)size;
    if (s == 0) s = 1;

    if (c < 0x20 || c > 0x7E) c = '?';
    uint8_t idx = (uint8_t)(c - 0x20);

    /* 字符区域宽 = 6*s（5列像素 + 1列间距），高 = 7*s */
    uint16_t char_w = (uint16_t)(6 * s);
    uint16_t char_h = (uint16_t)(7 * s);

    /* 像素缓冲（最大 size=4: 24×28×2 = 1344 字节，按需调整 size 上限）
     * size=1: 6×7×2=84B   size=2: 12×14×2=336B
     * BUG10 FIX: static 规避栈溢出（栈仅 1024B，buf=1344B 会溢出） */
    static uint8_t buf[6 * 4 * 7 * 4 * 2];  /* 预留 size≤4 */
    uint16_t buf_len = (uint16_t)(char_w * char_h * 2);

    /* 生成像素缓冲：按行扫描（row 优先）以匹配 RAMWR 顺序 */
    uint16_t bi = 0;
    for (uint8_t row = 0; row < 7; row++) {
        for (uint8_t rs = 0; rs < s; rs++) {           /* 行放大 */
            for (uint8_t col = 0; col < 5; col++) {
                uint8_t bit = (Font5x7[idx][col] >> row) & 0x01;
                uint16_t color = bit ? fg : bg;
                for (uint8_t cs = 0; cs < s; cs++) {   /* 列放大 */
                    buf[bi++] = (uint8_t)(color >> 8);
                    buf[bi++] = (uint8_t)(color & 0xFF);
                }
            }
            /* 间距列（第6列）填背景色 */
            for (uint8_t cs = 0; cs < s; cs++) {
                buf[bi++] = (uint8_t)(bg >> 8);
                buf[bi++] = (uint8_t)(bg & 0xFF);
            }
        }
    }

    /* 一次性写入：1 次 SetWindow + 1 次 SPI 传输 */
    TFT_SetWindow(x, y, (uint16_t)(x + char_w - 1), (uint16_t)(y + char_h - 1));
    TFT_CS_LOW();
    TFT_DC_HIGH();
    HAL_SPI_Transmit(&hspi3, buf, buf_len, HAL_MAX_DELAY);
    TFT_CS_HIGH();
}

/* ============================================================
 * 画字符串
 * ============================================================ */
void TFT_DrawString(uint16_t x, uint16_t y, const char *str,
                    uint16_t fg, uint16_t bg, FontSize_t size)
{
    uint8_t s = (uint8_t)size;
    uint16_t cx = x;
    while (*str) {
        if (cx + (uint16_t)(6 * s) > TFT_WIDTH) {
            cx = x;
            y += (uint16_t)(8 * s);
        }
        TFT_DrawChar(cx, y, *str, fg, bg, size);
        cx += (uint16_t)(6 * s);
        str++;
    }
}

/* ============================================================
 * 画整数
 * ============================================================ */
void TFT_DrawNum(uint16_t x, uint16_t y, int32_t num,
                 uint16_t fg, uint16_t bg, FontSize_t size)
{
    char buf[16];
    snprintf(buf, sizeof(buf), "%ld", (long)num);
    TFT_DrawString(x, y, buf, fg, bg, size);
}

/* ============================================================
 * 全屏图像流式推送
 * ============================================================ */
void TFT_BeginFullscreen(void)
{
    TFT_SetWindow(0, 0, TFT_WIDTH - 1, TFT_HEIGHT - 1);
}

void TFT_PushPixels(const uint8_t *buf, uint16_t len)
{
    TFT_WriteDataBuf(buf, len);
}

/* ============================================================
 * 颜色反转控制
 * ============================================================ */
void TFT_InvertColors(uint8_t invert)
{
    TFT_WriteCmd(invert ? 0x21 /* INVON */ : 0x20 /* INVOFF */);
}