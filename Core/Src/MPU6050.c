#include "MPU6050.h"
#include "MPU6050_Reg.h"
#include "i2c.h"

/* MPU6050 I2C地址 (AD0接GND时为0x68，左移一位为0xD0供HAL使用) */
#define MPU6050_ADDRESS     0xD0

static void MPU6050_WriteReg(uint8_t RegAddress, uint8_t Data)
{
    HAL_I2C_Mem_Write(&hi2c1, MPU6050_ADDRESS, RegAddress,
                      I2C_MEMADD_SIZE_8BIT, &Data, 1, HAL_MAX_DELAY);
}

static uint8_t MPU6050_ReadReg(uint8_t RegAddress)
{
    uint8_t Data;
    HAL_I2C_Mem_Read(&hi2c1, MPU6050_ADDRESS, RegAddress,
                     I2C_MEMADD_SIZE_8BIT, &Data, 1, HAL_MAX_DELAY);
    return Data;
}

void MPU6050_Init(void)
{
    MPU6050_WriteReg(MPU6050_PWR_MGMT_1,  0x01); /* 退出睡眠，使用陀螺仪时钟 */
    MPU6050_WriteReg(MPU6050_PWR_MGMT_2,  0x00); /* 所有轴启用 */
    MPU6050_WriteReg(MPU6050_SMPLRT_DIV,  0x09); /* 采样率分频 */
    MPU6050_WriteReg(MPU6050_CONFIG,       0x06); /* 低通滤波 */
    MPU6050_WriteReg(MPU6050_GYRO_CONFIG,  0x18); /* 陀螺仪满量程 ±2000°/s */
    MPU6050_WriteReg(MPU6050_ACCEL_CONFIG, 0x18); /* 加速度计满量程 ±16g */
}

uint8_t MPU6050_GetID(void)
{
    return MPU6050_ReadReg(MPU6050_WHO_AM_I);
}

void MPU6050_GetData(int16_t *AccX, int16_t *AccY, int16_t *AccZ,
                     int16_t *GyroX, int16_t *GyroY, int16_t *GyroZ)
{
    uint8_t DataH, DataL;

    DataH = MPU6050_ReadReg(MPU6050_ACCEL_XOUT_H);
    DataL = MPU6050_ReadReg(MPU6050_ACCEL_XOUT_L);
    *AccX = (int16_t)((DataH << 8) | DataL);

    DataH = MPU6050_ReadReg(MPU6050_ACCEL_YOUT_H);
    DataL = MPU6050_ReadReg(MPU6050_ACCEL_YOUT_L);
    *AccY = (int16_t)((DataH << 8) | DataL);

    DataH = MPU6050_ReadReg(MPU6050_ACCEL_ZOUT_H);
    DataL = MPU6050_ReadReg(MPU6050_ACCEL_ZOUT_L);
    *AccZ = (int16_t)((DataH << 8) | DataL);

    DataH = MPU6050_ReadReg(MPU6050_GYRO_XOUT_H);
    DataL = MPU6050_ReadReg(MPU6050_GYRO_XOUT_L);
    *GyroX = (int16_t)((DataH << 8) | DataL);

    DataH = MPU6050_ReadReg(MPU6050_GYRO_YOUT_H);
    DataL = MPU6050_ReadReg(MPU6050_GYRO_YOUT_L);
    *GyroY = (int16_t)((DataH << 8) | DataL);

    DataH = MPU6050_ReadReg(MPU6050_GYRO_ZOUT_H);
    DataL = MPU6050_ReadReg(MPU6050_GYRO_ZOUT_L);
    *GyroZ = (int16_t)((DataH << 8) | DataL);
}
