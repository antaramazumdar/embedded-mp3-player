/*
 * u8g2_stm32f4.c
 *
 *  Created on: Dec 5, 2026
 *      Author: tanvu
 */

// reference: https://github.com/olikraus/u8g2/wiki/Porting-to-new-MCU-platform

#include "main.h"
#include "stm32f4xx_hal.h"
#include "u8g2.h"

#define SPI_TIMEOUT 100

extern SPI_HandleTypeDef hspi1;

uint8_t u8x8_gpio_and_delay(u8x8_t *u8x8, uint8_t msg, uint8_t arg_int, void *arg_ptr)
{
	switch(msg)
	{
	case U8X8_MSG_DELAY_MILLI:
	  HAL_Delay(arg_int);
	  break;

	case U8X8_MSG_GPIO_CS:
	  HAL_GPIO_WritePin(DISP_CS_GPIO_Port, DISP_CS_Pin, arg_int);
	  break;

	}
	return 1;
}


uint8_t u8x8_spi(u8x8_t *u8x8, uint8_t msg, uint8_t arg_int, void *arg_ptr)
{
	switch(msg)
	{
	case U8X8_MSG_BYTE_SEND:
		if (HAL_SPI_Transmit(&hspi1, (uint8_t *) arg_ptr, arg_int, SPI_TIMEOUT) != HAL_OK) {
			return 0;
		}
		break;
	case U8X8_MSG_BYTE_START_TRANSFER:
		HAL_GPIO_WritePin(DISP_CS_GPIO_Port, DISP_CS_Pin, GPIO_PIN_SET);
		break;
	case U8X8_MSG_BYTE_END_TRANSFER:
		HAL_GPIO_WritePin(DISP_CS_GPIO_Port, DISP_CS_Pin, GPIO_PIN_RESET);
		break;
	default:
		return 0;
	}
	return 1;
}
