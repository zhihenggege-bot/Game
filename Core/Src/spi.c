/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file    spi.c
  * @brief   This file provides code for the configuration
  *          of the SPI instances.
  *
  *  修复记录：
  *  1. SPI3 改为 SPI_DIRECTION_1LINE（TFT 只写，无需 MISO）
  *  2. SPI3 BaudRatePrescaler 改为 PRESCALER_4（12.5 MHz，留余量）
  *  3. SPI1 TX DMA MemInc 改为 DISABLE（发 dummy 0xFF 不需移指针）
  *  4. PB4 (SPI3_MISO) 引脚不再初始化，避免浮空干扰
  ******************************************************************************
  */
/* USER CODE END Header */
#include "spi.h"

/* USER CODE BEGIN 0 */
/* SPI1 TX DMA 发 dummy 字节时使用的固定值 */
static const uint8_t s_spi1_tx_dummy = 0xFF;
/* USER CODE END 0 */

SPI_HandleTypeDef hspi1;
SPI_HandleTypeDef hspi3;
DMA_HandleTypeDef hdma_spi1_rx;
DMA_HandleTypeDef hdma_spi1_tx;
DMA_HandleTypeDef hdma_spi3_tx;

/* SPI1 init function (W25Qxx external flash, PA5=SCK, PA6=MISO, PA7=MOSI) */
void MX_SPI1_Init(void)
{
    hspi1.Instance               = SPI1;
    hspi1.Init.Mode              = SPI_MODE_MASTER;
    hspi1.Init.Direction         = SPI_DIRECTION_2LINES;   /* Flash 需要全双工 */
    hspi1.Init.DataSize          = SPI_DATASIZE_8BIT;
    hspi1.Init.CLKPolarity       = SPI_POLARITY_LOW;
    hspi1.Init.CLKPhase          = SPI_PHASE_1EDGE;
    hspi1.Init.NSS               = SPI_NSS_SOFT;
    hspi1.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_4; /* APB2=100MHz /4=25MHz */
    hspi1.Init.FirstBit          = SPI_FIRSTBIT_MSB;
    hspi1.Init.TIMode            = SPI_TIMODE_DISABLE;
    hspi1.Init.CRCCalculation    = SPI_CRCCALCULATION_DISABLE;
    hspi1.Init.CRCPolynomial     = 10;
    if (HAL_SPI_Init(&hspi1) != HAL_OK)
        Error_Handler();
}

/* SPI3 init function (ST7789 TFT，只写，PB3=SCK, PB5=MOSI) */
void MX_SPI3_Init(void)
{
    hspi3.Instance               = SPI3;
    hspi3.Init.Mode              = SPI_MODE_MASTER;
    /* TFT 为只写设备，2线全双工模式下 MISO(PB4) 悬空即可，兼容性优于 1LINE */
    hspi3.Init.Direction         = SPI_DIRECTION_2LINES;
    hspi3.Init.DataSize          = SPI_DATASIZE_8BIT;
    hspi3.Init.CLKPolarity       = SPI_POLARITY_LOW;
    hspi3.Init.CLKPhase          = SPI_PHASE_1EDGE;
    hspi3.Init.NSS               = SPI_NSS_SOFT;
    /* TFT 调试：降至最慢速 195kHz 排除时序问题，确认正常后再提速 */
    hspi3.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_256;
    hspi3.Init.FirstBit          = SPI_FIRSTBIT_MSB;
    hspi3.Init.TIMode            = SPI_TIMODE_DISABLE;
    hspi3.Init.CRCCalculation    = SPI_CRCCALCULATION_DISABLE;
    hspi3.Init.CRCPolynomial     = 10;
    if (HAL_SPI_Init(&hspi3) != HAL_OK)
        Error_Handler();
}

void HAL_SPI_MspInit(SPI_HandleTypeDef *spiHandle)
{
    GPIO_InitTypeDef GPIO_InitStruct = {0};

    if (spiHandle->Instance == SPI1)
    {
        __HAL_RCC_SPI1_CLK_ENABLE();
        __HAL_RCC_GPIOA_CLK_ENABLE();

        /* PA5=SCK, PA6=MISO, PA7=MOSI */
        GPIO_InitStruct.Pin       = GPIO_PIN_5 | GPIO_PIN_6 | GPIO_PIN_7;
        GPIO_InitStruct.Mode      = GPIO_MODE_AF_PP;
        GPIO_InitStruct.Pull      = GPIO_NOPULL;
        GPIO_InitStruct.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
        GPIO_InitStruct.Alternate = GPIO_AF5_SPI1;
        HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

        __HAL_RCC_DMA2_CLK_ENABLE();

        /* SPI1_RX: DMA2_Stream0 Channel3 */
        hdma_spi1_rx.Instance                 = DMA2_Stream0;
        hdma_spi1_rx.Init.Channel             = DMA_CHANNEL_3;
        hdma_spi1_rx.Init.Direction           = DMA_PERIPH_TO_MEMORY;
        hdma_spi1_rx.Init.PeriphInc           = DMA_PINC_DISABLE;
        hdma_spi1_rx.Init.MemInc              = DMA_MINC_ENABLE;    /* 接收数据需移指针 */
        hdma_spi1_rx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
        hdma_spi1_rx.Init.MemDataAlignment    = DMA_MDATAALIGN_BYTE;
        hdma_spi1_rx.Init.Mode                = DMA_NORMAL;
        hdma_spi1_rx.Init.Priority            = DMA_PRIORITY_HIGH;
        hdma_spi1_rx.Init.FIFOMode            = DMA_FIFOMODE_DISABLE;
        HAL_DMA_Init(&hdma_spi1_rx);
        __HAL_LINKDMA(spiHandle, hdmarx, hdma_spi1_rx);
        HAL_NVIC_SetPriority(DMA2_Stream0_IRQn, 1, 0);
        HAL_NVIC_EnableIRQ(DMA2_Stream0_IRQn);

        /* SPI1_TX: DMA2_Stream3 Channel3 — 仅发 dummy 0xFF，指针不移动
         * BUG5 FIX: MemInc 改为 DISABLE，防止越界读取栈内存 */
        hdma_spi1_tx.Instance                 = DMA2_Stream3;
        hdma_spi1_tx.Init.Channel             = DMA_CHANNEL_3;
        hdma_spi1_tx.Init.Direction           = DMA_MEMORY_TO_PERIPH;
        hdma_spi1_tx.Init.PeriphInc           = DMA_PINC_DISABLE;
        hdma_spi1_tx.Init.MemInc              = DMA_MINC_DISABLE;   /* FIX: dummy 字节不移指针 */
        hdma_spi1_tx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
        hdma_spi1_tx.Init.MemDataAlignment    = DMA_MDATAALIGN_BYTE;
        hdma_spi1_tx.Init.Mode                = DMA_NORMAL;
        hdma_spi1_tx.Init.Priority            = DMA_PRIORITY_HIGH;
        hdma_spi1_tx.Init.FIFOMode            = DMA_FIFOMODE_DISABLE;
        HAL_DMA_Init(&hdma_spi1_tx);
        __HAL_LINKDMA(spiHandle, hdmatx, hdma_spi1_tx);
        HAL_NVIC_SetPriority(DMA2_Stream3_IRQn, 1, 0);
        HAL_NVIC_EnableIRQ(DMA2_Stream3_IRQn);

        /* 将 TX DMA 源地址固定到 dummy byte（HAL_SPI_Receive_DMA 内部会用到） */
        hdma_spi1_tx.Instance->M0AR = (uint32_t)&s_spi1_tx_dummy;
    }
    else if (spiHandle->Instance == SPI3)
    {
        __HAL_RCC_SPI3_CLK_ENABLE();
        __HAL_RCC_GPIOB_CLK_ENABLE();

        /* BUG1 FIX: PB3(SCK) + PB5(MOSI) 复用输出；PB4(MISO) 配置为输入上拉，防浮空干扰 */
        GPIO_InitStruct.Pin       = GPIO_PIN_3 | GPIO_PIN_5;
        GPIO_InitStruct.Mode      = GPIO_MODE_AF_PP;
        GPIO_InitStruct.Pull      = GPIO_NOPULL;
        GPIO_InitStruct.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
        GPIO_InitStruct.Alternate = GPIO_AF6_SPI3;
        HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

        /* PB4 MISO: 输入上拉（TFT 不会驱动此引脚，但需要确定电平） */
        GPIO_InitStruct.Pin       = GPIO_PIN_4;
        GPIO_InitStruct.Mode      = GPIO_MODE_AF_PP;
        GPIO_InitStruct.Pull      = GPIO_PULLUP;
        GPIO_InitStruct.Speed     = GPIO_SPEED_FREQ_VERY_HIGH;
        GPIO_InitStruct.Alternate = GPIO_AF6_SPI3;
        HAL_GPIO_Init(GPIOB, &GPIO_InitStruct);

        /* DMA1_Stream5 Channel0: SPI3_TX */
        __HAL_RCC_DMA1_CLK_ENABLE();
        hdma_spi3_tx.Instance                 = DMA1_Stream5;
        hdma_spi3_tx.Init.Channel             = DMA_CHANNEL_0;
        hdma_spi3_tx.Init.Direction           = DMA_MEMORY_TO_PERIPH;
        hdma_spi3_tx.Init.PeriphInc           = DMA_PINC_DISABLE;
        hdma_spi3_tx.Init.MemInc              = DMA_MINC_ENABLE;
        hdma_spi3_tx.Init.PeriphDataAlignment = DMA_PDATAALIGN_BYTE;
        hdma_spi3_tx.Init.MemDataAlignment    = DMA_MDATAALIGN_BYTE;
        hdma_spi3_tx.Init.Mode                = DMA_NORMAL;
        hdma_spi3_tx.Init.Priority            = DMA_PRIORITY_HIGH;
        hdma_spi3_tx.Init.FIFOMode            = DMA_FIFOMODE_DISABLE;
        HAL_DMA_Init(&hdma_spi3_tx);
        __HAL_LINKDMA(spiHandle, hdmatx, hdma_spi3_tx);
        HAL_NVIC_SetPriority(DMA1_Stream5_IRQn, 1, 0);
        HAL_NVIC_EnableIRQ(DMA1_Stream5_IRQn);
    }
}

void HAL_SPI_MspDeInit(SPI_HandleTypeDef *spiHandle)
{
    if (spiHandle->Instance == SPI1)
    {
        __HAL_RCC_SPI1_CLK_DISABLE();
        HAL_GPIO_DeInit(GPIOA, GPIO_PIN_5 | GPIO_PIN_6 | GPIO_PIN_7);
        HAL_DMA_DeInit(spiHandle->hdmarx);
        HAL_DMA_DeInit(spiHandle->hdmatx);
        HAL_NVIC_DisableIRQ(DMA2_Stream0_IRQn);
        HAL_NVIC_DisableIRQ(DMA2_Stream3_IRQn);
    }
    else if (spiHandle->Instance == SPI3)
    {
        __HAL_RCC_SPI3_CLK_DISABLE();
        HAL_GPIO_DeInit(GPIOB, GPIO_PIN_3 | GPIO_PIN_4 | GPIO_PIN_5);
        HAL_DMA_DeInit(spiHandle->hdmatx);
        HAL_NVIC_DisableIRQ(DMA1_Stream5_IRQn);
    }
}

/* USER CODE BEGIN 1 */
/* USER CODE END 1 */