/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.h
  * @brief          : Header for main.c file.
  *                   This file contains the common defines of the application.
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

/* Define to prevent recursive inclusion -------------------------------------*/
#ifndef __MAIN_H
#define __MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include "stm32f4xx_hal.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "FreeRTOS.h"
#include "queue.h"
/* USER CODE END Includes */

/* Exported types ------------------------------------------------------------*/
/* USER CODE BEGIN ET */
typedef enum { CMD_PLAY, CMD_PAUSE, CMD_NEXT, CMD_PREV, CMD_STOP } player_cmd_t;
typedef struct { player_cmd_t cmd; uint32_t index; } player_msg_t;

typedef enum { EV_BTN_PLAY, EV_BTN_PREV, EV_BTN_NEXT, EV_BTN_BACK, EV_ENC_SW,
               EV_PLAYER_READY, EV_PLAYER_STOPPED, EV_PLAYER_ERROR, EV_PLAYER_NO_CARD} ui_event_t;

extern QueueHandle_t uiQ;
extern QueueHandle_t playerQ;
extern TIM_HandleTypeDef htim2;
/* USER CODE END ET */

/* Exported constants --------------------------------------------------------*/
/* USER CODE BEGIN EC */

/* USER CODE END EC */

/* Exported macro ------------------------------------------------------------*/
/* USER CODE BEGIN EM */

/* USER CODE END EM */

void HAL_TIM_MspPostInit(TIM_HandleTypeDef *htim);

/* Exported functions prototypes ---------------------------------------------*/
void Error_Handler(void);

/* USER CODE BEGIN EFP */

/* USER CODE END EFP */

/* Private defines -----------------------------------------------------------*/
#define BTN_BACK_Pin GPIO_PIN_13
#define BTN_BACK_GPIO_Port GPIOC
#define BTN_BACK_EXTI_IRQn EXTI15_10_IRQn
#define BTN_PLAY_Pin GPIO_PIN_0
#define BTN_PLAY_GPIO_Port GPIOC
#define BTN_PLAY_EXTI_IRQn EXTI0_IRQn
#define BTN_PREV_Pin GPIO_PIN_1
#define BTN_PREV_GPIO_Port GPIOC
#define BTN_PREV_EXTI_IRQn EXTI1_IRQn
#define BTN_NEXT_Pin GPIO_PIN_2
#define BTN_NEXT_GPIO_Port GPIOC
#define BTN_NEXT_EXTI_IRQn EXTI2_IRQn
#define USART_TX_Pin GPIO_PIN_2
#define USART_TX_GPIO_Port GPIOA
#define USART_RX_Pin GPIO_PIN_3
#define USART_RX_GPIO_Port GPIOA
#define DISP_CS_Pin GPIO_PIN_6
#define DISP_CS_GPIO_Port GPIOA
#define SD_DETECT_Pin GPIO_PIN_8
#define SD_DETECT_GPIO_Port GPIOA
#define DISP_EN_Pin GPIO_PIN_9
#define DISP_EN_GPIO_Port GPIOA
#define TMS_Pin GPIO_PIN_13
#define TMS_GPIO_Port GPIOA
#define TCK_Pin GPIO_PIN_14
#define TCK_GPIO_Port GPIOA
#define SWO_Pin GPIO_PIN_3
#define SWO_GPIO_Port GPIOB

/* USER CODE BEGIN Private defines */
#define BTN_PLAY_PAUSE  GPIO_PIN_0
#define BTN_PREVIOUS    GPIO_PIN_1
#define BTN_NEXT        GPIO_PIN_2
#define BTN_BACK        GPIO_PIN_13
#define ENC_SW          GPIO_PIN_3
#define DEBOUNCE_MS     200
#define VOL_MAX         32
#define VOL_START       8
/* USER CODE END Private defines */

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
