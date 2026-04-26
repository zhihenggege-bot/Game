#ifndef __TFT_H__
#define __TFT_H__

#ifdef __cplusplus
extern "C" {
#endif

#include "main.h"
#include "spi.h"
#include <stdint.h>

/* TFT 屏幕尺寸 (ST7789V2, 240x320) */
#define TFT_WIDTH   240
#define TFT_HEIGHT  320

/* 常用颜色 RGB565（标准编码，配合 INVOFF） */
#define BLACK   0x0000
#define WHITE   0xFFFF
#define RED     0xF800
#define GREEN   0x07E0
#define BLUE    0x001F
#define YELLOW  0xFFE0
#define CYAN    0x07FF
#define MAGENTA 0xF81F
#define ORANGE  0xFD20
#define GRAY    0x8410

/* GPIO 控制宏 */
#define TFT_CS_LOW()    HAL_GPIO_WritePin(CS_TFT_GPIO_Port, CS_TFT_Pin, GPIO_PIN_RESET)
#define TFT_CS_HIGH()   HAL_GPIO_WritePin(CS_TFT_GPIO_Port, CS_TFT_Pin, GPIO_PIN_SET)
#define TFT_DC_LOW()    HAL_GPIO_WritePin(DC_GPIO_Port, DC_Pin, GPIO_PIN_RESET)
#define TFT_DC_HIGH()   HAL_GPIO_WritePin(DC_GPIO_Port, DC_Pin, GPIO_PIN_SET)
#define TFT_RST_LOW()   HAL_GPIO_WritePin(RST_GPIO_Port, RST_Pin, GPIO_PIN_RESET)
#define TFT_RST_HIGH()  HAL_GPIO_WritePin(RST_GPIO_Port, RST_Pin, GPIO_PIN_SET)
#define TFT_BL_ON()     HAL_GPIO_WritePin(BL_GPIO_Port, BL_Pin, GPIO_PIN_SET)   /* active-HIGH */
#define TFT_BL_OFF()    HAL_GPIO_WritePin(BL_GPIO_Port, BL_Pin, GPIO_PIN_RESET)

/* 字体大小 */
typedef enum {
    FONT_SIZE_1 = 1,
    FONT_SIZE_2 = 2,
} FontSize_t;

/* 函数声明 */
void TFT_Init(void);
void TFT_Clear(uint16_t color);
void TFT_SetCursor(uint16_t x, uint16_t y);
void TFT_DrawPixel(uint16_t x, uint16_t y, uint16_t color);
void TFT_DrawLine(uint16_t x0, uint16_t y0, uint16_t x1, uint16_t y1, uint16_t color);
void TFT_DrawRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);
void TFT_FillRect(uint16_t x, uint16_t y, uint16_t w, uint16_t h, uint16_t color);
void TFT_DrawChar(uint16_t x, uint16_t y, char c, uint16_t fg, uint16_t bg, FontSize_t size);
void TFT_DrawString(uint16_t x, uint16_t y, const char *str, uint16_t fg, uint16_t bg, FontSize_t size);
void TFT_DrawNum(uint16_t x, uint16_t y, int32_t num, uint16_t fg, uint16_t bg, FontSize_t size);

/* 全屏图像流式推送（RGB565 大端，每次推一块） */
void TFT_BeginFullscreen(void);                              /* 设置全屏窗口并发 RAMWR */
void TFT_PushPixels(const uint8_t *buf, uint16_t len);      /* 推送 RGB565 数据块 */

#ifdef __cplusplus
}
#endif

#endif /* __TFT_H__ */
