/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "i2c.h"
#include "spi.h"
#include "usart.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "MPU6050.h"
#include "tft.h"
#include "w25qxx.h"
#include "flash_loader.h"
#include "game_fsm.h"
#include <stdio.h>
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */
uint8_t ID;
int16_t AX, AY, AZ, GX, GY, GZ;
int16_t AZ_prev = 0;
static uint8_t s_mpu_ok = 0;   /* MPU6050 是否成功初始化 */
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
/* 重定向 printf 到 USART1 */
int __io_putchar(int ch)
{
    HAL_UART_Transmit(&huart1, (uint8_t *)&ch, 1, HAL_MAX_DELAY);
    return ch;
}

extern DMA_HandleTypeDef hdma_spi3_tx;
static volatile uint8_t tft_tx_done   = 0;
static volatile uint8_t flash_rx_done = 0;

/* SPI3 TX DMA 完成（TFT 一块发完） */
void HAL_SPI_TxCpltCallback(SPI_HandleTypeDef *hspi)
{
    if (hspi->Instance == SPI3)
        tft_tx_done = 1;
}

/* SPI1 RX DMA 完成（Flash 一块读完），拉高 Flash CS */
void HAL_SPI_RxCpltCallback(SPI_HandleTypeDef *hspi)
{
    if (hspi->Instance == SPI1) {
        W25Q_ReadDMA_Finish();   /* CS_HIGH */
        flash_rx_done = 1;
    }
}

/* UART2 单字节接收完成：转发给 FSM，然后重启下一次接收 */
static uint8_t s_uart2_rx_byte = 0;
void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if (huart->Instance == USART2) {
        FSM_OnUart2Byte(s_uart2_rx_byte);
        HAL_UART_Receive_IT(&huart2, &s_uart2_rx_byte, 1);
    }
}
/* USER CODE END 0 */

static void print_tft_pin_states(const char *tag)
{
    printf("[GPIO] %s CS=%d FONT_CS=%d DC=%d RST=%d BL=%d LED=%d\r\n",
           tag,
           (int)HAL_GPIO_ReadPin(CS_TFT_GPIO_Port, CS_TFT_Pin),
           (int)HAL_GPIO_ReadPin(CS_FONT_GPIO_Port, CS_FONT_Pin),
           (int)HAL_GPIO_ReadPin(DC_GPIO_Port, DC_Pin),
           (int)HAL_GPIO_ReadPin(RST_GPIO_Port, RST_Pin),
           (int)HAL_GPIO_ReadPin(BL_GPIO_Port, BL_Pin),
           (int)HAL_GPIO_ReadPin(GPIOC, GPIO_PIN_13));
}

/**
 * @brief  从 W25Q64 读取一帧并推送到 TFT（纯 polling，无 DMA）
 */
void TFT_ShowImage(uint8_t gif_idx, uint8_t frame_idx)
{
    static uint8_t buf[4096];

    uint32_t base      = W25Q_GifFrameAddr(gif_idx, frame_idx);
    uint32_t remaining = GIF_FRAME_SIZE_RAW;
    uint32_t offset    = 0;

    TFT_BeginFullscreen();

    while (remaining > 0) {
        uint16_t sz = (remaining > sizeof(buf)) ? (uint16_t)sizeof(buf) : (uint16_t)remaining;
        W25Q_Read(base + offset, buf, sz);
        TFT_PushPixels(buf, sz);
        offset    += sz;
        remaining -= sz;
    }
}

/**
 * @brief  底部 4 行紧凑数据条（y=284~319，每行 8px，FONT_SIZE_1）
 *         300ms 节流，直接覆写（不清屏），避免闪烁
 *         IDLE       : 6轴原始数据 + 等待提示
 *         ANNOUNCING/DETECTING : 当前关姿态判定（绿=满足，红=不满足）
 *         SUCCESS/ALL_DONE : 仅显示原始值，不干扰成功动画
 */
static void draw_mpu_overlay(int16_t ax, int16_t ay, int16_t az,
                              int16_t gx, int16_t gy, int16_t gz)
{
    static uint32_t   s_ov_ts    = 0;
    static FsmState_t s_ov_last  = (FsmState_t)0xFF;

    uint32_t   now   = HAL_GetTick();
    FsmState_t st    = FSM_GetState();
    uint8_t    level = FSM_GetLevel();

    /* 300ms 节流；状态切换时立即刷新 */
    if (now - s_ov_ts < 300U && st == s_ov_last) return;
    s_ov_ts   = now;
    s_ov_last = st;

    /* ── 4行布局（y=284/292/300/310）── */
    char ln[4][42];

    /* 行0/1：始终显示 6 轴原始数据，固定宽度避免残影 */
    snprintf(ln[0], sizeof(ln[0]), "AX:%+5d AY:%+5d AZ:%+5d", (int)ax, (int)ay, (int)az);
    snprintf(ln[1], sizeof(ln[1]), "GX:%+5d GY:%+5d GZ:%+5d", (int)gx, (int)gy, (int)gz);

    /* 行2/3：根据状态显示不同内容 */
    if (st == FSM_IDLE) {
        snprintf(ln[2], sizeof(ln[2]), "Status: IDLE  wait READY");
        ln[3][0] = '\0';

    } else if (st == FSM_ANNOUNCING || st == FSM_DETECTING) {
        uint8_t ok = 0;
        switch (level) {
        case 0:  /* 向前推 AX>800 AY<500 AZ>1600 */
            ok = (ax > 800 && ay < 500 && az > 1600);
            snprintf(ln[2], sizeof(ln[2]), "Lv1:AX>800%c AY<500%c AZ>1600%c",
                ax>800?'+':'-', ay<500?'+':'-', az>1600?'+':'-');
            break;
        case 1:  /* 向上举 AX>1800 -100<AY<1000 -500<AZ<1300 */
            ok = (ax > 1800 && ay > -100 && ay < 1000 && az > -500 && az < 1300);
            snprintf(ln[2], sizeof(ln[2]), "Lv2:AX>1800%c AY[-100~1000]%c AZ%c",
                ax>1800?'+':'-', (ay>-100&&ay<1000)?'+':'-',
                (az>-500&&az<1300)?'+':'-');
            break;
        case 2:  /* 握手 AX<-800 AY>1000 -500<AZ<1200 */
            ok = (ax < -800 && ay > 1000 && az > -500 && az < 1200);
            snprintf(ln[2], sizeof(ln[2]), "Lv3:AX<-800%c AY>1000%c AZ%c",
                ax<-800?'+':'-', ay>1000?'+':'-',
                (az>-500&&az<1200)?'+':'-');
            break;
        case 3:  /* 拍手 AY>1200 瞬间冲击 */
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

    } else { /* FSM_ALL_DONE */
        snprintf(ln[2], sizeof(ln[2]), "  ** ALL DONE! **           ");
        ln[3][0] = '\0';
    }

    /* ── 输出 4 行，背景填黑自动覆盖旧数据 ── */
    uint16_t y = 284;
    TFT_DrawString(0, y,      ln[0], YELLOW, BLACK, FONT_SIZE_1);
    TFT_DrawString(0, y +  8, ln[1], CYAN,   BLACK, FONT_SIZE_1);
    if (ln[2][0])
        TFT_DrawString(0, y + 16, ln[2],
                       (st==FSM_IDLE) ? WHITE : YELLOW, BLACK, FONT_SIZE_1);
    if (ln[3][0]) {
        uint8_t in_range = (ln[3][1] == '>');
        TFT_DrawString(0, y + 24, ln[3], in_range ? GREEN : RED, BLACK, FONT_SIZE_1);
    }
}

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  /* [DEBUG] 立即开背光 + 闪3下 LED 验证 MCU 在跑 */
  HAL_GPIO_WritePin(GPIOB, GPIO_PIN_14, GPIO_PIN_SET); /* BL ON (active-HIGH) */
  for (int _i = 0; _i < 3; _i++) {
      HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_RESET); HAL_Delay(150);
      HAL_GPIO_WritePin(GPIOC, GPIO_PIN_13, GPIO_PIN_SET);  HAL_Delay(150);
  }
  MX_I2C1_Init();
  MX_SPI1_Init();
  MX_SPI3_Init();
  MX_USART1_UART_Init();
  MX_USART2_UART_Init();
  /* USER CODE BEGIN 2 */
  printf("\r\n[BOOT] System start\r\n");
  printf("[BOOT] SYSCLK=100MHz HCLK=%lu PCLK1=%lu PCLK2=%lu\r\n",
         HAL_RCC_GetHCLKFreq(),
         HAL_RCC_GetPCLK1Freq(),
         HAL_RCC_GetPCLK2Freq());
  print_tft_pin_states("after peripheral init");
  MPU6050_Init();
  ID = MPU6050_GetID();
  s_mpu_ok = (ID == 0x68);   /* WHO_AM_I 正常返回 0x68 */
  printf("MPU6050 ID: 0x%02X %s\r\n", ID, s_mpu_ok ? "OK" : "NOT FOUND");
  uint8_t w25q_ok = W25Q_Init();
  uint32_t flash_id = W25Q_ReadID();
  printf("W25Q ID: 0x%06lX %s\r\n", flash_id, w25q_ok ? "OK" : "FAIL");
  /* 读 Flash 前4字节确认是否有图像数据 */
  uint8_t fhdr[4] = {0};
  W25Q_Read(0, fhdr, 4);
  printf("Flash[0..3]: %02X %02X %02X %02X\r\n", fhdr[0], fhdr[1], fhdr[2], fhdr[3]);
  print_tft_pin_states("before TFT_Init");
  TFT_Init();
  print_tft_pin_states("after TFT_Init");
  HAL_GPIO_WritePin(GPIOB, GPIO_PIN_14, GPIO_PIN_SET);

  /* 彩色屏幕测试 - 240x320分辨率 */
  printf("[TEST] Fill RED\r\n");
  TFT_Clear(RED);
  HAL_Delay(1000);

  printf("[TEST] Fill GREEN\r\n");
  TFT_Clear(GREEN);
  HAL_Delay(1000);

  printf("[TEST] Fill BLUE\r\n");
  TFT_Clear(BLUE);
  HAL_Delay(1000);

  printf("[TEST] Fill WHITE\r\n");
  TFT_Clear(WHITE);
  HAL_Delay(1000);

  printf("[TEST] Fill BLACK + text\r\n");
  TFT_Clear(BLACK);
  TFT_DrawString(36, 120, "hello", WHITE, BLACK, FONT_SIZE_2);
  TFT_DrawString(36, 144, "world", WHITE, BLACK, FONT_SIZE_2);
  printf("[BOOT] hello world drawn\r\n");
  FSM_Init();           /* 启动游戏状态机 */
  HAL_UART_Receive_IT(&huart2, &s_uart2_rx_byte, 1); /* 启动 UART2 中断接收 */
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */
    /* USER CODE BEGIN 3 */
    static uint32_t s_hb_ts = 0;
    if (s_mpu_ok)
        MPU6050_GetData(&AX, &AY, &AZ, &GX, &GY, &GZ);
    FSM_Tick(AX, AY, AZ);
    draw_mpu_overlay(AX, AY, AZ, GX, GY, GZ);
    if (HAL_GetTick() - s_hb_ts >= 1000U) {
        s_hb_ts = HAL_GetTick();
        HAL_GPIO_WritePin(GPIOB, GPIO_PIN_14, GPIO_PIN_SET);
        printf("[HB] tick=%lu state=%d level=%u AX=%d AY=%d AZ=%d SPI3_state=%d SPI3_err=0x%08lX\r\n",
               s_hb_ts,
               (int)FSM_GetState(),
               (unsigned)FSM_GetLevel(),
               AX, AY, AZ,
               (int)HAL_SPI_GetState(&hspi3),
               (unsigned long)hspi3.ErrorCode);
    }
    HAL_GPIO_TogglePin(GPIOC, GPIO_PIN_13);
    HAL_Delay(20);   /* 约 50Hz 主循环 */
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
  */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSI;
  RCC_OscInitStruct.PLL.PLLM = 8;
  RCC_OscInitStruct.PLL.PLLN = 100;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = 4;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV2;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV1;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_3) != HAL_OK)
  {
    Error_Handler();
  }
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */
