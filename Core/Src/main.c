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
/* USER CODE END 0 */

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
  MX_I2C1_Init();
  MX_SPI1_Init();
  MX_USART1_UART_Init();
  MX_USART2_UART_Init();
  MX_SPI3_Init();
  /* USER CODE BEGIN 2 */
  MPU6050_Init();
  ID = MPU6050_GetID();
  printf("MPU6050 ID: 0x%02X\r\n", ID);
  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
    MPU6050_GetData(&AX, &AY, &AZ, &GX, &GY, &GZ);
    //printf("AccX:%6d  AccY:%6d  AccZ:%6d  GyroX:%6d  GyroY:%6d  GyroZ:%6d\r\n",
        //   AX, AY, AZ, GX, GY, GZ);

      //printf("AccX:%6d  AccY:%6d  AccZ:%6d \r\n",
         //       AX, AY, AZ);
    /* 手势检测：四种手势
     *
     * 向前推: AX > 800, AY < 200, AZ > 1600（静态姿态，手臂前伸重力分量）
     * 向上举: AX > 1800, AY > 400, 200 < AZ < 1000（静态姿态持续 1s）
     * 握手:   GY 在 1500ms 窗口内方向交替 ≥ 4 次（幅值 400~2500）
     *         且 arm_lifted == 0
     * 拍手:   AY 瞬间冲击（ay_delta > 600 且 AY > 1200，排除姿态漂移持续高值）
     *         且 arm_lifted == 0
     *
     * 姿态区分依据（实测）：
     *   - 静止/前推姿态：AccZ ~2000（重力主要在 Z 轴）
     *   - 举手后姿态：AccZ ~0（手臂侧举，重力转移到 AX/AY）
     *   - 握手姿态：AccX < -800, AccY > 1000, AccZ ~0（已侧举手臂握手）
     *   因此 AccZ < 1000 可以识别"已侧举"状态，排除握手产生的大 GY 误触发向上举 */
    {
        static uint32_t last_push_tick     = 0;
        static uint32_t last_lift_tick     = 0;
        static uint32_t last_shake_tick    = 0;
        static uint32_t last_clap_tick     = 0;
        static int8_t   gy_sign_prev       = 0;
        static uint8_t  shake_count        = 0;
        static uint32_t shake_window_start = 0;
        static uint8_t  arm_lifted         = 0;  /* 手臂举起状态标志 */
        static int16_t  AY_prev_clap       = 0;  /* 拍手变化率检测用 */

        uint32_t now = HAL_GetTick();

        /* 向前推：AX > 800, AY < 200, AZ > 1600，500ms 防抖 */
        if (AX > 800 && AY < 500 && AZ > 1600 && now - last_push_tick > 500) {
            printf("\xF0\x9F\x9A\xA9 \xE5\x90\x91\xE5\x89\x8D\xE6\x8E\xA8\r\n");
            last_push_tick = now;
        }

        /* 向上举（静态姿态持续 1s）：
         * AX > 1800, -100 < AY < 1000, -500 < AZ < 1300 同时成立 */
        {
            static uint32_t lift_zone_start = 0;
            static uint8_t  in_lift_zone    = 0;

            int8_t pose_ok = (AX > 1800 && AY > -100 && AY < 1000 && AZ > -500 && AZ < 1300);

            if (pose_ok) {
                if (!in_lift_zone) {
                    lift_zone_start = now;
                    in_lift_zone    = 1;
                } else if (now - lift_zone_start >= 1000 && now - last_lift_tick > 2000) {
                    printf("\xF0\x9F\x9A\xA9 \xE5\x90\x91\xE4\xB8\x8A\xE4\xB8\xBE\r\n");
                    last_lift_tick = now;
                    arm_lifted     = 1;
                    shake_count    = 0;
                    gy_sign_prev   = 0;
                }
            } else {
                in_lift_zone = 0;
            }
        }

        /* 手臂放下：AZ 回升 > 1500（重力重新回到 Z 轴），且距上次触发 > 1.5s */
        if (arm_lifted && AZ > 1500 && now - last_lift_tick > 1500) {
            arm_lifted = 0;
        }

        /* 握手：AX < -800, AY > 1000, -500 < AZ < 1200，持续 1s
         * arm_lifted 期间不检测 */
        if (!arm_lifted) {
            static uint32_t shake_zone_start = 0;
            static uint8_t  in_shake_zone    = 0;

            int8_t shake_ok = (AX < -800 && AY > 1000 && AZ > -500 && AZ < 1200);

            if (shake_ok) {
                if (!in_shake_zone) {
                    shake_zone_start = now;
                    in_shake_zone    = 1;
                } else if (now - shake_zone_start >= 1000 && now - last_shake_tick > 2000) {
                    printf("\xF0\x9F\x9A\xA9 \xE6\x8F\xA1\xE6\x89\x8B\r\n");
                    last_shake_tick = now;
                }
            } else {
                in_shake_zone = 0;
            }
        }

        /* 拍手：AY 瞬间冲击（ay_delta > 600 且 AY > 1200）
         * 举手后的静态姿态 AY 持续高值但 delta ≈ 0，不会触发
         * arm_lifted 期间不检测，排除举手本身的 AY 跳变 */
        {
            int16_t ay_delta = AY - AY_prev_clap;
            if (!arm_lifted && ay_delta > 600 && AY > 1200 && now - last_clap_tick > 500) {
                printf("\xF0\x9F\x9A\xA9 \xE6\x8B\x8D\xE6\x89\x8B\r\n");
                last_clap_tick = now;
            }
            AY_prev_clap = AY;
        }
    }
    AZ_prev = AZ;

    HAL_GPIO_TogglePin(GPIOC, GPIO_PIN_13);
    HAL_Delay(100);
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
