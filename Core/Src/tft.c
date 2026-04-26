#include "tft.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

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

static void TFT_WriteCmd(uint8_t cmd)
{
    TFT_CS_LOW();
    TFT_DC_LOW();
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
 * ============================================================ */
static void TFT_SetWindow(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1)
{
    TFT_WriteCmd(0x2A);  /* CASET */
    TFT_CS_LOW();
    TFT_DC_HIGH();
    TFT_SPI_Send((uint8_t)(x0 >> 8));
    TFT_SPI_Send((uint8_t)(x0 & 0xFF));
    TFT_SPI_Send((uint8_t)(x1 >> 8));
    TFT_SPI_Send((uint8_t)(x1 & 0xFF));
    TFT_CS_HIGH();

    TFT_WriteCmd(0x2B);  /* RASET */
    TFT_CS_LOW();
    TFT_DC_HIGH();
    TFT_SPI_Send((uint8_t)(y0 >> 8));
    TFT_SPI_Send((uint8_t)(y0 & 0xFF));
    TFT_SPI_Send((uint8_t)(y1 >> 8));
    TFT_SPI_Send((uint8_t)(y1 & 0xFF));
    TFT_CS_HIGH();

    TFT_WriteCmd(0x2C);  /* RAMWR */
}

/* ============================================================
 * 初始化 (ST7789V2) - 与原厂驱动一致
 * ============================================================ */
void TFT_Init(void)
{
    /* 背光开 */
    TFT_BL_ON();

    /* 硬件复位 */
    TFT_RST_LOW();
    HAL_Delay(100);
    TFT_RST_HIGH();
    HAL_Delay(100);

    TFT_WriteCmd(0x11);   /* SLPOUT */
    HAL_Delay(120);

    /* CASET: 列 0~239 */
    TFT_WriteCmd(0x2A);
    { static const uint8_t d[] = {0x00, 0x00, 0x00, 0xEF};
      TFT_WriteDataBuf(d, sizeof(d)); }

    /* RASET: 行 0~319 */
    TFT_WriteCmd(0x2B);
    { static const uint8_t d[] = {0x00, 0x00, 0x01, 0x3F};
      TFT_WriteDataBuf(d, sizeof(d)); }

    /* Porch control */
    TFT_WriteCmd(0xB2);
    { static const uint8_t d[] = {0x0C, 0x0C, 0x00, 0x33, 0x33};
      TFT_WriteDataBuf(d, sizeof(d)); }

    /* 0x20 INVOFF / 0x21 INVON: 根据实际图像数据选择，数据为正常RGB565用INVOFF */

    TFT_WriteCmd(0xB7);   /* Gate control */
    TFT_WriteData8(0x56);

    TFT_WriteCmd(0xBB);   /* VCOMS setting */
    TFT_WriteData8(0x18);

    TFT_WriteCmd(0xC0);   /* LCMCTRL */
    TFT_WriteData8(0x2C);

    TFT_WriteCmd(0xC2);   /* VDV and VRH command enable */
    TFT_WriteData8(0x01);

    TFT_WriteCmd(0xC3);   /* VRH set */
    TFT_WriteData8(0x1F);

    TFT_WriteCmd(0xC4);   /* VDV set */
    TFT_WriteData8(0x20);

    TFT_WriteCmd(0xC6);   /* FR Control 2 (60Hz) */
    TFT_WriteData8(0x0F);

    TFT_WriteCmd(0xD0);   /* Power Control 1 */
    TFT_WriteData8(0xA6);
    TFT_WriteData8(0xA1);

    /* Gamma positive */
    TFT_WriteCmd(0xE0);
    { static const uint8_t d[] = {0xD0,0x0D,0x14,0x0B,0x0B,0x07,0x3A,
                                   0x44,0x50,0x08,0x13,0x13,0x2D,0x32};
      TFT_WriteDataBuf(d, sizeof(d)); }

    /* Gamma negative */
    TFT_WriteCmd(0xE1);
    { static const uint8_t d[] = {0xD0,0x0D,0x14,0x0B,0x0B,0x07,0x3A,
                                   0x44,0x50,0x08,0x13,0x13,0x2D,0x32};
      TFT_WriteDataBuf(d, sizeof(d)); }

    TFT_WriteCmd(0x36);   /* MADCTL */
    TFT_WriteData8(0x00);

    TFT_WriteCmd(0x3A);   /* COLMOD: RGB565 */
    TFT_WriteData8(0x55);

    TFT_WriteCmd(0xE7);   /* SPI2 enable */
    TFT_WriteData8(0x00);

    TFT_WriteCmd(0x21);   /* INVON - Flash 数据以 INVON 模式编码，必须开启 */
    TFT_WriteCmd(0x29);   /* DISPON */
    HAL_Delay(50);

    TFT_WriteCmd(0x53);   /* WRCTRLD: BCTRL=1, BL=0（背光由硬件BL引脚控制，不走芯片接管）*/
    TFT_WriteData8(0x20);
    TFT_WriteCmd(0x51);   /* WRDISBV: 内容亮度最大 */
    TFT_WriteData8(0xFF);

    TFT_Clear(BLACK);   /* BLACK(0xFFFF)+INVON=显示黑色 */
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
    if (remaining > 0) {
        HAL_SPI_Transmit(&hspi3, buf, (uint16_t)remaining, HAL_MAX_DELAY);
    }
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
    uint8_t buf[256];
    uint32_t i;
    uint8_t hi = (uint8_t)(color >> 8);
    uint8_t lo = (uint8_t)(color & 0xFF);

    if (x + w > TFT_WIDTH)  w = TFT_WIDTH - x;
    if (y + h > TFT_HEIGHT) h = TFT_HEIGHT - y;

    for (i = 0; i < sizeof(buf); i += 2) {
        buf[i]     = hi;
        buf[i + 1] = lo;
    }

    uint32_t total     = (uint32_t)w * h * 2;
    uint32_t remaining = total;

    TFT_SetWindow(x, y, x + w - 1, y + h - 1);
    TFT_CS_LOW();
    TFT_DC_HIGH();
    while (remaining >= sizeof(buf)) {
        HAL_SPI_Transmit(&hspi3, buf, (uint16_t)sizeof(buf), HAL_MAX_DELAY);
        remaining -= sizeof(buf);
    }
    if (remaining > 0) {
        HAL_SPI_Transmit(&hspi3, buf, (uint16_t)remaining, HAL_MAX_DELAY);
    }
    TFT_CS_HIGH();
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
 * 画字符 (5x7 点阵, 支持缩放)
 * ============================================================ */
void TFT_DrawChar(uint16_t x, uint16_t y, char c, uint16_t fg, uint16_t bg, FontSize_t size)
{
    uint8_t s = (uint8_t)size;
    uint8_t col, row, bit;
    uint8_t b;

    if (c < 0x20 || c > 0x7E) c = '?';
    uint8_t idx = (uint8_t)(c - 0x20);

    for (col = 0; col < 5; col++) {
        b = Font5x7[idx][col];
        for (row = 0; row < 7; row++) {
            bit = (b >> row) & 0x01;
            TFT_FillRect(x + col * s, y + row * s, s, s, bit ? fg : bg);
        }
    }
    /* 字符间距列（空列）*/
    TFT_FillRect(x + 5 * s, y, s, 7 * s, bg);
}

/* ============================================================
 * 画字符串
 * ============================================================ */
void TFT_DrawString(uint16_t x, uint16_t y, const char *str, uint16_t fg, uint16_t bg, FontSize_t size)
{
    uint8_t s = (uint8_t)size;
    uint16_t cx = x;
    while (*str) {
        if (cx + 6 * s > TFT_WIDTH) {
            cx = x;
            y += 8 * s;
        }
        TFT_DrawChar(cx, y, *str, fg, bg, size);
        cx += 6 * s;
        str++;
    }
}

/* ============================================================
 * 画整数
 * ============================================================ */
void TFT_DrawNum(uint16_t x, uint16_t y, int32_t num, uint16_t fg, uint16_t bg, FontSize_t size)
{
    char buf[16];
    snprintf(buf, sizeof(buf), "%ld", (long)num);
    TFT_DrawString(x, y, buf, fg, bg, size);
}

/* ============================================================
 * 设置光标（内部用，保留接口）
 * ============================================================ */
void TFT_SetCursor(uint16_t x, uint16_t y)
{
    TFT_SetWindow(x, y, x, y);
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
