/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  *
  *  修复记录：
  *  BUG4 FIX: TFT_ShowImage 双缓冲竞争 — XOR 取反移至两路 DMA 均完成后执行
  *  BUG6 FIX: MPU6050 全局数据竞争 — 读取时关中断，保护 int16_t 三元组
  *  BUG8 FIX: BLACK 宏注释已在 tft.h/tft.c 中修正（0x0000 为黑，非 0xFFFF）
  *  BUG9 FIX: FlashLoader_Run() 移至 TFT_Init 之后，可先显示启动画面再等待
  *            并在调试版本中条件编译，正式固件跳过 2 秒等待
  ******************************************************************************
  */
/* USER CODE END Header */
#include "main.h"
#include "i2c.h"
#include "spi.h"
#include "usart.h"
#include "gpio.h"

/* USER CODE BEGIN Includes */
#include "MPU6050.h"
#include "tft.h"
#include "w25qxx.h"
#include "flash_loader.h"
#include "game_fsm.h"
#include <stdio.h>
/* USER CODE END Includes */

/* USER CODE BEGIN PV */
uint8_t  ID;

/*
 * BUG6 FIX: MPU 数据保护
 *   AX/AY/AZ/GX/GY/GZ 由主循环写入，可能被 UART2 中断（FSM）读取，
 *   Cortex-M4 上 int16_t 非原子，读写需用临界区保护。
 *   对外暴露的快照变量加 volatile，中断只读快照，主循环写完整三元组后再更新快照。
 */
static int16_t s_raw_ax = 0, s_raw_ay = 0, s_raw_az = 0;
static int16_t s_raw_gx = 0, s_raw_gy = 0, s_raw_gz = 0;

/* 供 FSM / draw_mpu_overlay 安全读取的原子快照 */
volatile int16_t AX = 0, AY = 0, AZ = 0;
volatile int16_t GX = 0, GY = 0, GZ = 0;

static uint8_t s_mpu_ok = 0;
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);

/* USER CODE BEGIN 0 */
int __io_putchar(int ch)
{
    HAL_UART_Transmit(&huart1, (uint8_t *)&ch, 1, HAL_MAX_DELAY);
    return ch;
}

extern DMA_HandleTypeDef hdma_spi3_tx;
static volatile uint8_t tft_tx_done   = 0;
static volatile uint8_t flash_rx_done = 0;

void HAL_SPI_TxCpltCallback(SPI_HandleTypeDef *hspi)
{
    if (hspi->Instance == SPI3)
        tft_tx_done = 1;
}

void HAL_SPI_RxCpltCallback(SPI_HandleTypeDef *hspi)
{
    if (hspi->Instance == SPI1) {
        W25Q_ReadDMA_Finish();
        flash_rx_done = 1;
    }
}

static uint8_t s_uart2_rx_byte = 0;
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART2) {
        FSM_OnUart2Byte(s_uart2_rx_byte);
        HAL_UART_Receive_IT(&huart2, &s_uart2_rx_byte, 1);
    }
}
/* USER CODE END 0 */

/**
 * @brief  从 W25Q64 流式读取一帧并通过 SPI3 DMA 推送到 TFT（双缓冲）
 *
 * BUG4 FIX：原代码在 tft_tx_done 检查后、flash_rx_done 检查前就执行 XOR 取反，
 *           若 Flash DMA 比 TFT DMA 先完成，下一轮传输前缓冲区已被反转，出现花屏。
 *
 * 修复策略：将 XOR 取反严格放在两路 DMA **均完成**之后，保证缓冲区不被提前修改。
 * 流程：
 *   1. 等 TFT TX DMA 完成
 *   2. 等 Flash RX DMA 完成（若有下一块）
 *   3. 对新读入的块执行 XOR 取反
 *   4. 交换缓冲区，循环
 */
void TFT_ShowImage(uint8_t gif_idx, uint8_t frame_idx)
{
    static uint8_t __attribute__((aligned(4))) buf[2][4096];

    uint32_t base      = W25Q_GifFrameAddr(gif_idx, frame_idx);
    uint32_t remaining = GIF_FRAME_SIZE_RAW;
    uint32_t offset    = 0;
    uint8_t  active    = 0;

    TFT_BeginFullscreen();
    TFT_CS_LOW();
    TFT_DC_HIGH();

    /* 预读第 0 块 */
    uint16_t sz = (remaining > 4096U) ? 4096U : (uint16_t)remaining;
    flash_rx_done = 0;
    W25Q_ReadDMA_Start(base + offset, buf[0], sz);
    while (!flash_rx_done) {}
    /* 取反：INVON 补偿 */
    for (uint16_t i = 0; i < sz; i++) buf[0][i] ^= 0xFF;
    offset    += sz;
    remaining -= sz;

    while (1) {
        uint16_t next_sz = 0;

        /* 启动 TFT TX DMA 发送当前块 */
        tft_tx_done = 0;
        HAL_SPI_Transmit_DMA(&hspi3, buf[active], sz);

        /* 同时启动 Flash RX DMA 读取下一块 */
        if (remaining > 0) {
            next_sz = (remaining > 4096U) ? 4096U : (uint16_t)remaining;
            flash_rx_done = 0;
            W25Q_ReadDMA_Start(base + offset, buf[active ^ 1], next_sz);
            offset    += next_sz;
            remaining -= next_sz;
        }

        /* BUG4 FIX: 先等 TFT TX 完成 */
        while (!tft_tx_done) {}

        /* BUG4 FIX: 再等 Flash RX 完成，然后才做 XOR 取反
         * 保证取反操作不会与正在进行的 TFT DMA 发送竞争同一缓冲区 */
        if (next_sz > 0) {
            while (!flash_rx_done) {}
            /* 此时 TFT 已经发完当前块，buf[active^1] 不再被任何 DMA 使用，安全取反 */
            for (uint16_t i = 0; i < next_sz; i++) buf[active ^ 1][i] ^= 0xFF;
        }

        if (next_sz == 0) break;
        active ^= 1;
        sz      = next_sz;
    }

    TFT_CS_HIGH();
}

/**
 * @brief  底部数据条覆写（300ms 节流）
 *         BUG6 FIX: 读取 AX/AY/AZ 时使用原子快照（volatile），避免撕裂读
 */
static void draw_mpu_overlay(int16_t ax, int16_t ay, int16_t az,
                              int16_t gx, int16_t gy, int16_t gz)
{
    static uint32_t   s_ov_ts   = 0;
    static FsmState_t s_ov_last = (FsmState_t)0xFF;

    uint32_t   now   = HAL_GetTick();
    FsmState_t st    = FSM_GetState();
    uint8_t    level = FSM_GetLevel();

    if (now - s_ov_ts < 300U && st == s_ov_last) return;
    s_ov_ts   = now;
    s_ov_last = st;

    char ln[4][42];

    snprintf(ln[0], sizeof(ln[0]), "AX:%+5d AY:%+5d AZ:%+5d", (int)ax, (int)ay, (int)az);
    snprintf(ln[1], sizeof(ln[1]), "GX:%+5d GY:%+5d GZ:%+5d", (int)gx, (int)gy, (int)gz);

    if (st == FSM_IDLE) {
        snprintf(ln[2], sizeof(ln[2]), "Status: IDLE  wait READY");
        ln[3][0] = '\0';

    } else if (st == FSM_ANNOUNCING || st == FSM_DETECTING) {
        uint8_t ok = 0;
        switch (level) {
        case 0:
            ok = (ax > 800 && ay < 500 && az > 1600);
            snprintf(ln[2], sizeof(ln[2]), "Lv1:AX>800%c AY<500%c AZ>1600%c",
                ax>800?'+':'-', ay<500?'+':'-', az>1600?'+':'-');
            break;
        case 1:
            ok = (ax > 1800 && ay > -100 && ay < 1000 && az > -500 && az < 1300);
            snprintf(ln[2], sizeof(ln[2]), "Lv2:AX>1800%c AY[-100~1000]%c AZ%c",
                ax>1800?'+':'-', (ay>-100&&ay<1000)?'+':'-',
                (az>-500&&az<1300)?'+':'-');
            break;
        case 2:
            ok = (ax < -800 && ay > 1000 && az > -500 && az < 1200);
            snprintf(ln[2], sizeof(ln[2]), "Lv3:AX<-800%c AY>1000%c AZ%c",
                ax<-800?'+':'-', ay>1000?'+':'-',
                (az>-500&&az<1200)?'+':'-');
            break;
        case 3:
            ok = (ay > 1200);
            snprintf(ln[2], sizeof(ln[2]), "Lv4:AY>1200%c  (clap impulse)",
                ay>1200?'+':'-');
            break;
        default:
            snprintf(ln[2], sizeof(ln[2]), "Lv?");
            break;
        }
        snprintf(ln[3], sizeof(ln[3]), ok ? "  >> IN RANGE <<            "
                                          : "  -- out of range --        ");

    } else if (st == FSM_SUCCESS) {
        snprintf(ln[2], sizeof(ln[2]), "  ** Lv%d SUCCESS! **       ", level + 1);
        ln[3][0] = '\0';

    } else {
        snprintf(ln[2], sizeof(ln[2]), "  ** ALL DONE! **           ");
        ln[3][0] = '\0';
    }

    uint16_t y = 284;
    TFT_DrawString(0, y,      ln[0], YELLOW, BLACK, FONT_SIZE_1);
    TFT_DrawString(0, y +  8, ln[1], CYAN,   BLACK, FONT_SIZE_1);
    if (ln[2][0])
        TFT_DrawString(0, y + 16, ln[2],
                       (st == FSM_IDLE) ? WHITE : YELLOW, BLACK, FONT_SIZE_1);
    if (ln[3][0]) {
        uint8_t in_range = (ln[3][1] == '>');
        TFT_DrawString(0, y + 24, ln[3], in_range ? GREEN : RED, BLACK, FONT_SIZE_1);
    }
}

/**
  * @brief  The application entry point.
  */
int main(void)
{
    HAL_Init();
    SystemClock_Config();

    MX_GPIO_Init();

    /* 立即开背光 + 闪 3 下 LED 验证 MCU 在跑 */
    HAL_GPIO_WritePin(GPIOB, GPIO_PIN_14, GPIO_PIN_SET);
    for (int i = 0; i < 3; i++) {
        HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_RESET); HAL_Delay(150);
        HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_SET);   HAL_Delay(150);
    }

    MX_I2C1_Init();
    MX_SPI1_Init();
    MX_SPI3_Init();
    MX_USART1_UART_Init();
    MX_USART2_UART_Init();

    /* ── 外设初始化 ── */
    MPU6050_Init();
    ID       = MPU6050_GetID();
    s_mpu_ok = (ID == 0x68);
    printf("MPU6050 ID: 0x%02X %s\r\n", ID, s_mpu_ok ? "OK" : "NOT FOUND");

    uint8_t  w25q_ok  = W25Q_Init();
    uint32_t flash_id = W25Q_ReadID();
    printf("W25Q ID: 0x%06lX %s\r\n", flash_id, w25q_ok ? "OK" : "FAIL");

    uint8_t fhdr[4] = {0};
    W25Q_Read(0, fhdr, 4);
    printf("Flash[0..3]: %02X %02X %02X %02X\r\n",
           fhdr[0], fhdr[1], fhdr[2], fhdr[3]);

    /* GPIO电平自检：确认各引脚初始状态 */
    printf("GPIO check before TFT_Init:\r\n");
    printf("  CS_TFT(PB12)=%d  DC(PA8)=%d  RST(PA15)=%d  BL(PB14)=%d\r\n",
        HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_12),
        HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_8),
        HAL_GPIO_ReadPin(GPIOA, GPIO_PIN_15),
        HAL_GPIO_ReadPin(GPIOB, GPIO_PIN_14));

    /* BUG3 FIX: TFT_Init 内部已将 CS_FONT(PB13) 拉高，此处不再重复 */
    TFT_Init();

    /* 诊断阶段：直接调 HAL 发一字节，检查返回值 */
    {
        uint8_t test = 0xAA;
        HAL_GPIO_WritePin(CS_TFT_GPIO_Port, CS_TFT_Pin, GPIO_PIN_RESET);
        HAL_GPIO_WritePin(DC_GPIO_Port, DC_Pin, GPIO_PIN_RESET);
        HAL_StatusTypeDef ret = HAL_SPI_Transmit(&hspi3, &test, 1, 100);
        HAL_GPIO_WritePin(CS_TFT_GPIO_Port, CS_TFT_Pin, GPIO_PIN_SET);
        printf("SPI3 raw test ret=%d (0=OK)\r\n", (int)ret);
        printf("SPI3 state=%d\r\n", (int)HAL_SPI_GetState(&hspi3));
    }

    printf("Fill RED\r\n");
    TFT_FillRect(0, 0, 240, 320, RED);
    HAL_Delay(2000);
    printf("Fill BLUE\r\n");
    TFT_FillRect(0, 0, 240, 320, BLUE);
    HAL_Delay(2000);
    printf("Fill WHITE\r\n");
    TFT_FillRect(0, 0, 240, 320, WHITE);
    TFT_DrawString(20, 150, "SPI OK!", BLACK, WHITE, FONT_SIZE_2);
    HAL_Delay(3000);

    /*
     * BUG9 FIX: FlashLoader_Run() 移至 TFT_Init + 首帧显示之后
     *   - 用户上电可先看到图像，再等待烧录握手（体验改善）
     *   - 正式固件用条件编译跳过 2 秒等待（定义 SKIP_FLASH_LOADER 宏）
     */
#ifndef SKIP_FLASH_LOADER
    FlashLoader_Run();
#endif

    FSM_Init();
    HAL_UART_Receive_IT(&huart2, &s_uart2_rx_byte, 1);

    /* ── 主循环 ── */
    while (1)
    {
        if (s_mpu_ok) {
            /*
             * BUG6 FIX: MPU 数据竞争保护
             *   先读入临时局部变量，再关中断一次性更新全局快照，
             *   保证 FSM/UART 中断看到一致的三元组，不会读到中途更新的值。
             */
            int16_t lax, lay, laz, lgx, lgy, lgz;
            MPU6050_GetData(&lax, &lay, &laz, &lgx, &lgy, &lgz);

            uint32_t primask = __get_PRIMASK();
            __disable_irq();
            AX = lax; AY = lay; AZ = laz;
            GX = lgx; GY = lgy; GZ = lgz;
            __set_PRIMASK(primask);

            s_raw_ax = lax; s_raw_ay = lay; s_raw_az = laz;
            s_raw_gx = lgx; s_raw_gy = lgy; s_raw_gz = lgz;
        }

        FSM_Tick(AX, AY, AZ);
        draw_mpu_overlay(s_raw_ax, s_raw_ay, s_raw_az,
                         s_raw_gx, s_raw_gy, s_raw_gz);

        HAL_GPIO_TogglePin(GPIOC, GPIO_PIN_13);
        HAL_Delay(20);  /* ~50Hz 主循环 */
    }
}

/**
  * @brief System Clock Configuration
  */
void SystemClock_Config(void)
{
    RCC_OscInitTypeDef RCC_OscInitStruct = {0};
    RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

    __HAL_RCC_PWR_CLK_ENABLE();
    __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

    RCC_OscInitStruct.OscillatorType      = RCC_OSCILLATORTYPE_HSI;
    RCC_OscInitStruct.HSIState            = RCC_HSI_ON;
    RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
    RCC_OscInitStruct.PLL.PLLState        = RCC_PLL_ON;
    RCC_OscInitStruct.PLL.PLLSource       = RCC_PLLSOURCE_HSI;
    RCC_OscInitStruct.PLL.PLLM            = 8;
    RCC_OscInitStruct.PLL.PLLN            = 100;
    RCC_OscInitStruct.PLL.PLLP            = RCC_PLLP_DIV2;
    RCC_OscInitStruct.PLL.PLLQ            = 4;
    if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
        Error_Handler();

    RCC_ClkInitStruct.ClockType      = RCC_CLOCKTYPE_HCLK | RCC_CLOCKTYPE_SYSCLK
                                     | RCC_CLOCKTYPE_PCLK1 | RCC_CLOCKTYPE_PCLK2;
    RCC_ClkInitStruct.SYSCLKSource   = RCC_SYSCLKSOURCE_PLLCLK;
    RCC_ClkInitStruct.AHBCLKDivider  = RCC_SYSCLK_DIV1;
    RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
    RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;
    if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_3) != HAL_OK)
        Error_Handler();
}

/* USER CODE BEGIN 4 */
/* USER CODE END 4 */

void Error_Handler(void)
{
    __disable_irq();
    while (1) {}
}

#ifdef USE_FULL_ASSERT
void assert_failed(uint8_t *file, uint32_t line)
{
    /* printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
}
#endif