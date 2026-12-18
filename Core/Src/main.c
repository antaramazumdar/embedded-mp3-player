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
#include "cmsis_os.h"
#include "fatfs.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include <stdio.h>
#include <string.h>
#include "mp3_player.h"
#include "display.h"
#include "FreeRTOS.h"
#include "task.h"
#include "timers.h"
#include "queue.h"
#include "semphr.h"
#include "event_groups.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
#define BTN_PLAY_PAUSE  GPIO_PIN_0    /* A0: select song / pause-play */
#define BTN_PREVIOUS    GPIO_PIN_1    /* A1 */
#define BTN_NEXT        GPIO_PIN_2    /* A2 */
#define BTN_BACK        GPIO_PIN_13   /* blue button: back to song list */
#define DEBOUNCE_MS     200
#define ENC_SW          GPIO_PIN_3    /* KY-040 push switch: mute toggle */
#define VOL_MAX         32            /* 32 steps; each step is 8 of 256 */
#define VOL_START       8

#define SCROLL_INTERVAL_MS 5

/* Task health bits */
#define WD_HEALTH_PLAYER   (1U << 0)
#define WD_HEALTH_UI       (1U << 1)
#define WD_HEALTH_DISPLAY  (1U << 2)
#define WD_HEALTH_ALL (WD_HEALTH_PLAYER | WD_HEALTH_UI | WD_HEALTH_DISPLAY)

#define WATCHDOG_CHECK_INTERVAL_MS  500U
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
I2S_HandleTypeDef hi2s2;
DMA_HandleTypeDef hdma_spi2_tx;

IWDG_HandleTypeDef hiwdg;

SD_HandleTypeDef hsd;
DMA_HandleTypeDef hdma_sdio_rx;
DMA_HandleTypeDef hdma_sdio_tx;

SPI_HandleTypeDef hspi1;

TIM_HandleTypeDef htim2;
TIM_HandleTypeDef htim3;

/* Definitions for WatchdogTask */
osThreadId_t WatchdogTaskHandle;
const osThreadAttr_t WatchdogTask_attributes = {
  .name = "WatchdogTask",
  .stack_size = 1024 * 4,
  .priority = (osPriority_t) osPriorityNormal,
};
/* Definitions for PlayerTask */
osThreadId_t PlayerTaskHandle;
const osThreadAttr_t PlayerTask_attributes = {
  .name = "PlayerTask",
  .stack_size = 2048 * 4,
  .priority = (osPriority_t) osPriorityAboveNormal,
};
/* Definitions for UiTask */
osThreadId_t UiTaskHandle;
const osThreadAttr_t UiTask_attributes = {
  .name = "UiTask",
  .stack_size = 768 * 4,
  .priority = (osPriority_t) osPriorityNormal,
};
/* Definitions for DisplayTask */
osThreadId_t DisplayTaskHandle;
const osThreadAttr_t DisplayTask_attributes = {
  .name = "DisplayTask",
  .stack_size = 1024 * 4,
  .priority = (osPriority_t) osPriorityNormal,
};
/* USER CODE BEGIN PV */
static volatile uint8_t uiPlaying;          /* 1 while a song is playing */
//static volatile uint8_t evSelect, evPrev, evNext;   /* set by buttons in the list screen */
//static uint32_t cursor;                     /* highlighted song in the list */
static volatile uint8_t evMute;       /* set by the switch interrupt */
//static uint8_t  muted;
//static int32_t  volLevel = VOL_START;
uint32_t reset_flags_save;

QueueHandle_t uiQ;
QueueHandle_t playerQ;
DisplayState display_state;
SemaphoreHandle_t display_state_mutex;
EventGroupHandle_t health_event_group = NULL;
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_DMA_Init(void);
static void MX_SDIO_SD_Init(void);
static void MX_I2S2_Init(void);
static void MX_TIM2_Init(void);
static void MX_TIM3_Init(void);
static void MX_SPI1_Init(void);
static void MX_IWDG_Init(void);
void StartWatchdogTask(void *argument);
void StartPlayerTask(void *argument);
void StartUiTask(void *argument);
void StartDisplayTask(void *argument);

/* USER CODE BEGIN PFP */

/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */
static int accepted(uint8_t slot)
{
  static uint32_t last[5];
  uint32_t now = HAL_GetTick();
  if (now - last[slot] < DEBOUNCE_MS) return 0;
  last[slot] = now;
  return 1;
}
static void sendCmd(player_cmd_t c, uint32_t idx)
{
  player_msg_t m = { c, idx };
  /* A stop must not be dropped; the player empties the queue every few ms. */
  TickType_t wait = (c == CMD_STOP) ? pdMS_TO_TICKS(50) : 0;
  xQueueSend(playerQ, &m, wait);
}

#define MAX_TRACKS  48      /* menu shows the first 48 files */
#define NAME_LEN    80

//TaskHandle_t display_task_handle;

static char        trackName[MAX_TRACKS][NAME_LEN];
static const char *trackPtr[MAX_TRACKS];
static uint32_t    trackTotal;

typedef struct {
  GUIScreen screen;
  uint16_t  count, sel, idx;
  uint32_t  elapsed, dur;
  uint8_t   vol, playing;
} ui_view_t;

/* Reads the card's file names into the menu (UI task, player idle only) */
static void loadTrackList(void)
{
  TCHAR path[300];
  uint32_t n = MP3P_TrackCount(SDPath);
  trackTotal = (n > MAX_TRACKS) ? MAX_TRACKS : n;

  for (uint32_t i = 0; i < trackTotal; i++) {
    trackName[i][0] = '\0';
    if (MP3P_GetTrackPath(SDPath, i, path)) {
      const char *name = (const char *)path;
      for (const char *p = (const char *)path; *p; p++) {
        if (*p == '/') name = p + 1;          /* strip the folder part */
      }
      strncpy(trackName[i], name, NAME_LEN - 1);
      trackName[i][NAME_LEN - 1] = '\0';
    }
    trackPtr[i] = trackName[i];
  }
}

static void publishDisplay(const ui_view_t *v)
{
  if (xSemaphoreTake(display_state_mutex, portMAX_DELAY) == pdTRUE) {
    display_state.screen              = v->screen;
    display_state.menu_items          = trackPtr;
    display_state.menu_item_count     = v->count;
    display_state.menu_selected_index = v->sel;
    display_state.song_title          = (v->idx < v->count) ? trackPtr[v->idx] : "";
    display_state.song_artist         = "";
    display_state.elapsed_seconds     = v->elapsed;
    display_state.duration_seconds    = v->dur;
    display_state.volume              = v->vol;
    display_state.is_playing          = v->playing;
    xSemaphoreGive(display_state_mutex);
  }
  xTaskNotifyGive(DisplayTaskHandle);
}

/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */
  reset_flags_save = RCC->CSR;
  __HAL_RCC_CLEAR_RESET_FLAGS();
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
  MX_DMA_Init();
  MX_SDIO_SD_Init();
  MX_FATFS_Init();
  MX_I2S2_Init();
  MX_TIM2_Init();
  MX_TIM3_Init();
  MX_SPI1_Init();
  /* USER CODE BEGIN 2 */
  HAL_NVIC_SetPriority(SDIO_IRQn,         6, 0);
  HAL_NVIC_SetPriority(DMA2_Stream3_IRQn, 6, 0);
  HAL_NVIC_SetPriority(DMA2_Stream6_IRQn, 6, 0);
  HAL_GPIO_WritePin(GPIOA, DISP_EN_Pin, GPIO_PIN_SET);
  HAL_TIM_PWM_Start(&htim3, TIM_CHANNEL_2);

  Display_Init();
//Display_SelfTest();

  display_state_mutex = xSemaphoreCreateMutex();
  display_state.screen      = GUI_SCREEN_MENU;
  display_state.menu_items  = trackPtr;
  display_state.song_artist = "";

  health_event_group = xEventGroupCreate();
  /* USER CODE END 2 */

  /* Init scheduler */
  osKernelInitialize();

  /* USER CODE BEGIN RTOS_MUTEX */
  /* add mutexes, ... */
  /* USER CODE END RTOS_MUTEX */

  /* USER CODE BEGIN RTOS_SEMAPHORES */
  /* add semaphores, ... */
  /* USER CODE END RTOS_SEMAPHORES */

  /* USER CODE BEGIN RTOS_TIMERS */
  /* start timers, add new ones, ... */
  /* USER CODE END RTOS_TIMERS */

  /* USER CODE BEGIN RTOS_QUEUES */
  uiQ     = xQueueCreate(16, sizeof(ui_event_t));
  playerQ = xQueueCreate(4,  sizeof(player_msg_t));
  /* USER CODE END RTOS_QUEUES */

  /* Create the thread(s) */
  /* creation of WatchdogTask */
  WatchdogTaskHandle = osThreadNew(StartWatchdogTask, NULL, &WatchdogTask_attributes);

  /* creation of PlayerTask */
  PlayerTaskHandle = osThreadNew(StartPlayerTask, NULL, &PlayerTask_attributes);

  /* creation of UiTask */
  UiTaskHandle = osThreadNew(StartUiTask, NULL, &UiTask_attributes);

  /* creation of DisplayTask */
  DisplayTaskHandle = osThreadNew(StartDisplayTask, NULL, &DisplayTask_attributes);

  /* USER CODE BEGIN RTOS_THREADS */
//  xTaskCreate(DisplayTask, "Display", 1024, NULL, 24, &display_task_handle);

  /* USER CODE END RTOS_THREADS */

  /* USER CODE BEGIN RTOS_EVENTS */
  /* add events, ... */
  MX_IWDG_Init();
  /* USER CODE END RTOS_EVENTS */

  /* Start scheduler */
  osKernelStart();

  /* We should never get here as control is now taken by the scheduler */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {

    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
//	    uint32_t total = MP3P_TrackCount(SDPath);
//	    if (total == 0) {
//	      printf("No .mp3 files found on the card\r\n");
//	      HAL_Delay(2000);
//	      continue;
//	    }
//	    if (cursor >= total) cursor = 0;
//
//	    /* List screen: Prev/Next move the cursor, Play selects */
//	    printf("Song list (%lu files)\r\n", (unsigned long)total);
//	    show_track(cursor);
//	    while (!evSelect) {
//	      if (evPrev) { evPrev = 0; cursor = (cursor == 0) ? total - 1 : cursor - 1; show_track(cursor); }
//	      if (evNext) { evNext = 0; cursor = (cursor + 1) % total;                  show_track(cursor); }
//	      MP3P_Tick();
//	      HAL_Delay(10);
//	    }
//	    evSelect = 0;
//
//	    /* Playback: Play = pause/resume, Prev/Next = skip, Blue = back to list.
//	       Returns when Blue is pressed (MP3P_Stop) or when the folder can't be read. */
//	    uiPlaying = 1;
//	    mp3p_result_t r = MP3P_PlayFolder(SDPath, cursor, 1);
//	    uiPlaying = 0;
//	    printf("Back to song list (result %d)\r\n", r);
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
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_LSI|RCC_OSCILLATORTYPE_HSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_BYPASS;
  RCC_OscInitStruct.LSIState = RCC_LSI_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLM = 4;
  RCC_OscInitStruct.PLL.PLLN = 180;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = 8;
  RCC_OscInitStruct.PLL.PLLR = 2;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Activate the Over-Drive mode
  */
  if (HAL_PWREx_EnableOverDrive() != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV4;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV2;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_5) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief I2S2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_I2S2_Init(void)
{

  /* USER CODE BEGIN I2S2_Init 0 */

  /* USER CODE END I2S2_Init 0 */

  /* USER CODE BEGIN I2S2_Init 1 */

  /* USER CODE END I2S2_Init 1 */
  hi2s2.Instance = SPI2;
  hi2s2.Init.Mode = I2S_MODE_MASTER_TX;
  hi2s2.Init.Standard = I2S_STANDARD_PHILIPS;
  hi2s2.Init.DataFormat = I2S_DATAFORMAT_16B;
  hi2s2.Init.MCLKOutput = I2S_MCLKOUTPUT_DISABLE;
  hi2s2.Init.AudioFreq = I2S_AUDIOFREQ_44K;
  hi2s2.Init.CPOL = I2S_CPOL_LOW;
  hi2s2.Init.ClockSource = I2S_CLOCK_PLL;
  hi2s2.Init.FullDuplexMode = I2S_FULLDUPLEXMODE_DISABLE;
  if (HAL_I2S_Init(&hi2s2) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN I2S2_Init 2 */

  /* USER CODE END I2S2_Init 2 */

}

/**
  * @brief IWDG Initialization Function
  * @param None
  * @retval None
  */
static void MX_IWDG_Init(void)
{

  /* USER CODE BEGIN IWDG_Init 0 */

  /* USER CODE END IWDG_Init 0 */

  /* USER CODE BEGIN IWDG_Init 1 */

  /* USER CODE END IWDG_Init 1 */
  hiwdg.Instance = IWDG;
  hiwdg.Init.Prescaler = IWDG_PRESCALER_128;
  hiwdg.Init.Reload = 999;
  if (HAL_IWDG_Init(&hiwdg) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN IWDG_Init 2 */

  /* USER CODE END IWDG_Init 2 */

}

/**
  * @brief SDIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_SDIO_SD_Init(void)
{

  /* USER CODE BEGIN SDIO_Init 0 */

  /* USER CODE END SDIO_Init 0 */

  /* USER CODE BEGIN SDIO_Init 1 */

  /* USER CODE END SDIO_Init 1 */
  hsd.Instance = SDIO;
  hsd.Init.ClockEdge = SDIO_CLOCK_EDGE_RISING;
  hsd.Init.ClockBypass = SDIO_CLOCK_BYPASS_DISABLE;
  hsd.Init.ClockPowerSave = SDIO_CLOCK_POWER_SAVE_DISABLE;
  hsd.Init.BusWide = SDIO_BUS_WIDE_1B;
  hsd.Init.HardwareFlowControl = SDIO_HARDWARE_FLOW_CONTROL_DISABLE;
  hsd.Init.ClockDiv = 1;
  /* USER CODE BEGIN SDIO_Init 2 */
  hsd.Init.BusWide = SDIO_BUS_WIDE_1B;   /* card must be identified in 1-bit; BSP switches to 4-bit */
  /* USER CODE END SDIO_Init 2 */

}

/**
  * @brief SPI1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_SPI1_Init(void)
{

  /* USER CODE BEGIN SPI1_Init 0 */

  /* USER CODE END SPI1_Init 0 */

  /* USER CODE BEGIN SPI1_Init 1 */

  /* USER CODE END SPI1_Init 1 */
  /* SPI1 parameter configuration*/
  hspi1.Instance = SPI1;
  hspi1.Init.Mode = SPI_MODE_MASTER;
  hspi1.Init.Direction = SPI_DIRECTION_2LINES;
  hspi1.Init.DataSize = SPI_DATASIZE_8BIT;
  hspi1.Init.CLKPolarity = SPI_POLARITY_LOW;
  hspi1.Init.CLKPhase = SPI_PHASE_1EDGE;
  hspi1.Init.NSS = SPI_NSS_SOFT;
  hspi1.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_64;
  hspi1.Init.FirstBit = SPI_FIRSTBIT_MSB;
  hspi1.Init.TIMode = SPI_TIMODE_DISABLE;
  hspi1.Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
  hspi1.Init.CRCPolynomial = 10;
  if (HAL_SPI_Init(&hspi1) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN SPI1_Init 2 */

  /* USER CODE END SPI1_Init 2 */

}

/**
  * @brief TIM2 Initialization Function
  * @param None
  * @retval None
  */
static void MX_TIM2_Init(void)
{

  /* USER CODE BEGIN TIM2_Init 0 */

  /* USER CODE END TIM2_Init 0 */

  TIM_Encoder_InitTypeDef sConfig = {0};
  TIM_MasterConfigTypeDef sMasterConfig = {0};

  /* USER CODE BEGIN TIM2_Init 1 */

  /* USER CODE END TIM2_Init 1 */
  htim2.Instance = TIM2;
  htim2.Init.Prescaler = 0;
  htim2.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim2.Init.Period = 4294967295;
  htim2.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim2.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  sConfig.EncoderMode = TIM_ENCODERMODE_TI1;
  sConfig.IC1Polarity = TIM_ICPOLARITY_RISING;
  sConfig.IC1Selection = TIM_ICSELECTION_DIRECTTI;
  sConfig.IC1Prescaler = TIM_ICPSC_DIV1;
  sConfig.IC1Filter = 0;
  sConfig.IC2Polarity = TIM_ICPOLARITY_RISING;
  sConfig.IC2Selection = TIM_ICSELECTION_DIRECTTI;
  sConfig.IC2Prescaler = TIM_ICPSC_DIV1;
  sConfig.IC2Filter = 0;
  if (HAL_TIM_Encoder_Init(&htim2, &sConfig) != HAL_OK)
  {
    Error_Handler();
  }
  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim2, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN TIM2_Init 2 */

  /* USER CODE END TIM2_Init 2 */

}

/**
  * @brief TIM3 Initialization Function
  * @param None
  * @retval None
  */
static void MX_TIM3_Init(void)
{

  /* USER CODE BEGIN TIM3_Init 0 */

  /* USER CODE END TIM3_Init 0 */

  TIM_MasterConfigTypeDef sMasterConfig = {0};
  TIM_OC_InitTypeDef sConfigOC = {0};

  /* USER CODE BEGIN TIM3_Init 1 */

  /* USER CODE END TIM3_Init 1 */
  htim3.Instance = TIM3;
  htim3.Init.Prescaler = 8999;
  htim3.Init.CounterMode = TIM_COUNTERMODE_UP;
  htim3.Init.Period = 9999;
  htim3.Init.ClockDivision = TIM_CLOCKDIVISION_DIV1;
  htim3.Init.AutoReloadPreload = TIM_AUTORELOAD_PRELOAD_DISABLE;
  if (HAL_TIM_PWM_Init(&htim3) != HAL_OK)
  {
    Error_Handler();
  }
  sMasterConfig.MasterOutputTrigger = TIM_TRGO_RESET;
  sMasterConfig.MasterSlaveMode = TIM_MASTERSLAVEMODE_DISABLE;
  if (HAL_TIMEx_MasterConfigSynchronization(&htim3, &sMasterConfig) != HAL_OK)
  {
    Error_Handler();
  }
  sConfigOC.OCMode = TIM_OCMODE_PWM1;
  sConfigOC.Pulse = 5000;
  sConfigOC.OCPolarity = TIM_OCPOLARITY_HIGH;
  sConfigOC.OCFastMode = TIM_OCFAST_DISABLE;
  if (HAL_TIM_PWM_ConfigChannel(&htim3, &sConfigOC, TIM_CHANNEL_2) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN TIM3_Init 2 */

  /* USER CODE END TIM3_Init 2 */
  HAL_TIM_MspPostInit(&htim3);

}

/**
  * Enable DMA controller clock
  */
static void MX_DMA_Init(void)
{

  /* DMA controller clock enable */
  __HAL_RCC_DMA1_CLK_ENABLE();
  __HAL_RCC_DMA2_CLK_ENABLE();

  /* DMA interrupt init */
  /* DMA1_Stream4_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(DMA1_Stream4_IRQn, 5, 0);
  HAL_NVIC_EnableIRQ(DMA1_Stream4_IRQn);
  /* DMA2_Stream3_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(DMA2_Stream3_IRQn, 5, 0);
  HAL_NVIC_EnableIRQ(DMA2_Stream3_IRQn);
  /* DMA2_Stream6_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(DMA2_Stream6_IRQn, 5, 0);
  HAL_NVIC_EnableIRQ(DMA2_Stream6_IRQn);

}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  /* USER CODE BEGIN MX_GPIO_Init_1 */

  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOH_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();
  __HAL_RCC_GPIOB_CLK_ENABLE();
  __HAL_RCC_GPIOD_CLK_ENABLE();

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(GPIOA, DISP_CS_Pin|DISP_EN_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pin : PC13 */
  GPIO_InitStruct.Pin = GPIO_PIN_13;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_RISING;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  /*Configure GPIO pins : BTN_BACK_Pin BTN_PLAY_Pin BTN_PREV_Pin BTN_NEXT_Pin
                           PC3 */
  GPIO_InitStruct.Pin = BTN_BACK_Pin|BTN_PLAY_Pin|BTN_PREV_Pin|BTN_NEXT_Pin
                          |GPIO_PIN_3;
  GPIO_InitStruct.Mode = GPIO_MODE_IT_FALLING;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  /*Configure GPIO pins : USART_TX_Pin USART_RX_Pin */
  GPIO_InitStruct.Pin = USART_TX_Pin|USART_RX_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_AF_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_VERY_HIGH;
  GPIO_InitStruct.Alternate = GPIO_AF7_USART2;
  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /*Configure GPIO pins : DISP_CS_Pin DISP_EN_Pin */
  GPIO_InitStruct.Pin = DISP_CS_Pin|DISP_EN_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /*Configure GPIO pin : SD_DETECT_Pin */
  GPIO_InitStruct.Pin = SD_DETECT_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(SD_DETECT_GPIO_Port, &GPIO_InitStruct);

  /* EXTI interrupt init*/
  HAL_NVIC_SetPriority(EXTI0_IRQn, 5, 0);
  HAL_NVIC_EnableIRQ(EXTI0_IRQn);

  HAL_NVIC_SetPriority(EXTI1_IRQn, 5, 0);
  HAL_NVIC_EnableIRQ(EXTI1_IRQn);

  HAL_NVIC_SetPriority(EXTI2_IRQn, 5, 0);
  HAL_NVIC_EnableIRQ(EXTI2_IRQn);

  HAL_NVIC_SetPriority(EXTI3_IRQn, 5, 0);
  HAL_NVIC_EnableIRQ(EXTI3_IRQn);

  HAL_NVIC_SetPriority(EXTI15_10_IRQn, 5, 0);
  HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);

  HAL_NVIC_SetPriority(EXTI15_10_IRQn, 5, 0);
  HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);

  /* USER CODE BEGIN MX_GPIO_Init_2 */

  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */
void HAL_GPIO_EXTI_Callback(uint16_t pin)
{
	if (uiQ == NULL) return;
  ui_event_t ev;
  switch (pin) {
    case BTN_PLAY_PAUSE: if (!accepted(0)) return; ev = EV_BTN_PLAY; break;
    case BTN_PREVIOUS:   if (!accepted(1)) return; ev = EV_BTN_PREV; break;
    case BTN_NEXT:       if (!accepted(2)) return; ev = EV_BTN_NEXT; break;
    case BTN_BACK:       if (!accepted(3)) return; ev = EV_BTN_BACK; break;
    case ENC_SW:         if (!accepted(4)) return; ev = EV_ENC_SW;   break;
    default: return;
  }
  BaseType_t woken = pdFALSE;
  xQueueSendFromISR(uiQ, &ev, &woken);
  portYIELD_FROM_ISR(woken);
}


/*
 * Initialize the watchdog software subsystem.
 */
void Watchdog_Init(void)
{
    health_event_group = xEventGroupCreate();

    if (health_event_group == NULL)
    {
        Error_Handler();
    }
}


/*
 * Called by application tasks after completing
 * a healthy iteration.
 */
void Watchdog_Heartbeat(EventBits_t task_bit)
{
    if (health_event_group != NULL)
    {
        xEventGroupSetBits(health_event_group, task_bit);
    }
}


//
//void MP3P_Tick(void)
//{
//  int32_t level = (int32_t)__HAL_TIM_GET_COUNTER(&htim2) >> 2;   /* 4 counts per detent */
//  if (level < 0 || level > VOL_MAX) {
//    level = (level < 0) ? 0 : VOL_MAX;
//    __HAL_TIM_SET_COUNTER(&htim2, level * 4);                    /* stop it running past the limits */
//  }
//  if (level != volLevel) {
//    volLevel = level;
//    if (!muted) MP3P_SetVolume(volLevel * 8);
//    printf("Volume %ld\r\n", (long)volLevel);
//  }
//  if (evMute) {
//    evMute = 0;
//    muted = !muted;
//    MP3P_SetVolume(muted ? 0 : volLevel * 8);
//    printf(muted ? "Muted\r\n" : "Unmuted\r\n");
//  }
//}
/* USER CODE END 4 */

/* USER CODE BEGIN Header_StartWatchdogTask */
/**
  * @brief  Function implementing the WatchdogTask thread.
  * @param  argument: Not used
  * @retval None
  */
/* USER CODE END Header_StartWatchdogTask */
void StartWatchdogTask(void *argument)
{
  /* USER CODE BEGIN 5 */
	/*
	 * Allow application tasks to begin running and
	 * report their initial health.
	 */
	vTaskDelay(pdMS_TO_TICKS(1000U));

	TickType_t last_wake_time = xTaskGetTickCount();

	for (;;)
	{
		/*
		 * Run the health check every 500 ms.
		 */
		vTaskDelayUntil(
			&last_wake_time,
			pdMS_TO_TICKS(WATCHDOG_CHECK_INTERVAL_MS)
		);

		/*
		 * Retrieve and clear the health bits.
		 *
		 * A bit indicates that its corresponding
		 * task reported healthy during this interval.
		 */
		EventBits_t health = xEventGroupWaitBits(
			health_event_group,
			WD_HEALTH_ALL,
			pdTRUE,     // Clear bits when returned
			pdFALSE,    // Wait for any bit, not all
			0           // Do not block
		);

		/*
		 * Only refresh IWDG if every application
		 * task reported healthy.
		 */
		if ((health & WD_HEALTH_ALL) == WD_HEALTH_ALL)
		{
			HAL_IWDG_Refresh(&hiwdg);
		}
		else
		{
			/*
			 * At least one task failed to report
			 * healthy progress.
			 *
			 * Do not refresh IWDG.
			 * The hardware watchdog will reset
			 * the processor automatically.
			 */
			for (;;)
			{
				vTaskDelay(portMAX_DELAY);
			}
		}
	}
  /* USER CODE END 5 */
}

/* USER CODE BEGIN Header_StartPlayerTask */
/**
* @brief Function implementing the PlayerTask thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartPlayerTask */
void StartPlayerTask(void *argument)
{
  /* USER CODE BEGIN StartPlayerTask */
	  ui_event_t ev;
	  player_msg_t m;

	  uint8_t card_ready = 0;

	  for (;;) {
		  /* Check whether an SD card is inserted. */
		  GPIO_PinState detect =
			  HAL_GPIO_ReadPin(SD_DETECT_GPIO_Port, SD_DETECT_Pin);

		  /* Card removed. */
		  if (detect == GPIO_PIN_RESET)
		  {
			  if (card_ready)
			  {
				  card_ready = 0;

				  f_mount(NULL, SDPath, 0);

				  ev = EV_PLAYER_NO_CARD;
				  xQueueSend(uiQ, &ev, portMAX_DELAY);
			  }

			  vTaskDelay(pdMS_TO_TICKS(100));
			  Watchdog_Heartbeat(WD_HEALTH_PLAYER);
			  continue;
		  }

		  /* Card inserted: attempt to mount it. */
		  if (!card_ready)
		  {
			  FRESULT fr = f_mount(&SDFatFS, SDPath, 1);

			  if (fr == FR_OK && MP3P_Init() == MP3P_OK)
			  {
				  card_ready = 1;

				  ev = EV_PLAYER_READY;
				  xQueueSend(uiQ, &ev, portMAX_DELAY);
			  }
			  else
			  {
				  vTaskDelay(pdMS_TO_TICKS(250));
				  Watchdog_Heartbeat(WD_HEALTH_PLAYER);
				  continue;
			  }
		  }

		  /* Process playback commands only when the card is ready. */
		  if (xQueueReceive(playerQ, &m, pdMS_TO_TICKS(100)) == pdTRUE)
		  {
			  if (m.cmd == CMD_PLAY)
			  {
				  xQueueReset(playerQ);

				  mp3p_result_t result =
					  MP3P_PlayFolder(SDPath, m.index, 1);

				  switch (result)
				  {
					  case MP3P_STOPPED:
					  case MP3P_SKIPPED:
						  ev = EV_PLAYER_STOPPED;
						  break;

					  case MP3P_ERR_READ:
					  case MP3P_ERR_OPEN:
						  ev = EV_PLAYER_NO_CARD;
						  card_ready = 0;
						  break;

					  default:
						  ev = EV_PLAYER_ERROR;
						  break;
				  }

				  xQueueSend(uiQ, &ev, portMAX_DELAY);
			  }
		  }

	    if (xQueueReceive(playerQ, &m, 200) == pdTRUE && m.cmd == CMD_PLAY) {
	      xQueueReset(playerQ);                     /* drop commands sent before this song */

//	      MP3P_PlayFolder(SDPath, m.index, 1);      /* returns on CMD_STOP */
//	      ev = EV_PLAYER_STOPPED;
//	      xQueueSend(uiQ, &ev, portMAX_DELAY);

	      mp3p_result_t result;

	      result = MP3P_PlayFolder(SDPath, m.index, 1);

	      switch (result)
	      {
	          case MP3P_STOPPED:
	          case MP3P_SKIPPED:
	              ev = EV_PLAYER_STOPPED;
	              break;

	          case MP3P_ERR_READ:
	          case MP3P_ERR_OPEN:
	              ev = EV_PLAYER_NO_CARD;
	              break;

	          default:
	              ev = EV_PLAYER_ERROR;
	              break;
	      }

	      xQueueSend(uiQ, &ev, portMAX_DELAY);
	    }

	    Watchdog_Heartbeat(WD_HEALTH_PLAYER);
	  }
  /* USER CODE END StartPlayerTask */
}

/* USER CODE BEGIN Header_StartUiTask */
/**
* @brief Function implementing the UiTask thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartUiTask */
void StartUiTask(void *argument)
{
  /* USER CODE BEGIN StartUiTask */
  ui_event_t ev;
  uint32_t cursor = 0, playIdx = 0;
  uint8_t playing = 0, paused = 0, muted = 0;
  int32_t volLevel = VOL_START;
  ui_view_t last;
  uint8_t card_present = 0;

  memset(&last, 0, sizeof last);

  HAL_TIM_Encoder_Start(&htim2, TIM_CHANNEL_ALL);
  __HAL_TIM_SET_COUNTER(&htim2, VOL_START * 4);
  MP3P_SetVolume(VOL_START * 8);

  for (;;) {
	if (xQueueReceive(uiQ, &ev, pdMS_TO_TICKS(200)) == pdTRUE) {
	  switch (ev) {

		case EV_PLAYER_READY:
		  card_present = 1;
		  loadTrackList();
		  cursor = 0;
		  printf("Song list (%lu files)\r\n", (unsigned long)trackTotal);
		  break;

		case EV_BTN_PLAY:
		  if (trackTotal == 0) break;
		  if (!playing) {
			playIdx = cursor;
			sendCmd(CMD_PLAY, cursor);
			playing = 1;
			paused  = 0;
		  } else {
			sendCmd(CMD_PAUSE, 0);
			paused = !paused;
		  }
		  break;

		case EV_BTN_PREV:
		  if (playing) sendCmd(CMD_PREV, 0);
		  else if (trackTotal) cursor = (cursor == 0) ? trackTotal - 1 : cursor - 1;
		  break;

		case EV_BTN_NEXT:
		  if (playing) sendCmd(CMD_NEXT, 0);
		  else if (trackTotal) cursor = (cursor + 1) % trackTotal;
		  break;

		case EV_BTN_BACK:
		  if (playing) sendCmd(CMD_STOP, 0);
		  break;

		case EV_ENC_SW:
		  muted = !muted;
		  MP3P_SetVolume(muted ? 0 : volLevel * 8);
		  printf(muted ? "Muted\r\n" : "Unmuted\r\n");
		  break;

		case EV_PLAYER_STOPPED:
		  playing = 0;
		  paused  = 0;
		  if (card_present)
		  {
			  loadTrackList();                       /* player is idle, card is free */
			  cursor = (playIdx < trackTotal) ? playIdx : 0;
		  }
		  printf("Back to song list\r\n");
		  break;

		case EV_PLAYER_NO_CARD:
			card_present = 0;

			playing = 0;
			paused = 0;

			trackTotal = 0;
			cursor = 0;

			printf("SD card removed or unavailable\r\n");

			break;


		case EV_PLAYER_ERROR:
		  printf("SD card or decoder error\r\n");
		  break;
	  }
	}

	/* Encoder: volume */
	int32_t level = (int32_t)__HAL_TIM_GET_COUNTER(&htim2) >> 2;
	if (level < 0 || level > VOL_MAX) {
	  level = (level < 0) ? 0 : VOL_MAX;
	  __HAL_TIM_SET_COUNTER(&htim2, level * 4);
	}
	if (level != volLevel) {
	  volLevel = level;
	  if (!muted) MP3P_SetVolume(volLevel * 8);
	  printf("Volume %ld\r\n", (long)volLevel);
	}

	/* Build the view from real player values; push only when it changed */
	if (playing) {
	  playIdx = MP3P_GetCurrentIndex();
	}

	ui_view_t v;
	memset(&v, 0, sizeof v);
	if (!card_present)
	{
	    v.screen = GUI_SCREEN_NO_SDCARD;
	}
	else
	{
	    v.screen = playing ? GUI_SCREEN_PLAYBACK : GUI_SCREEN_MENU;
	}
	v.count   = (uint16_t)trackTotal;
	v.sel     = (uint16_t)cursor;
	v.idx     = (uint16_t)playIdx;
	v.vol     = muted ? 0 : (uint8_t)volLevel;
	v.playing = (playing && !paused);
	if (playing) {
	  v.elapsed = MP3P_GetElapsedSeconds();
	  v.dur     = MP3P_GetDurationSeconds();
	}

	if (memcmp(&v, &last, sizeof v) != 0) {
	  last = v;
	  publishDisplay(&v);
	}

	Watchdog_Heartbeat(WD_HEALTH_UI);
  }
  /* USER CODE END StartUiTask */
}

/* USER CODE BEGIN Header_StartDisplayTask */
/**
* @brief Function implementing the DisplayTask thread.
* @param argument: Not used
* @retval None
*/
/* USER CODE END Header_StartDisplayTask */
void StartDisplayTask(void *argument)
{
  /* USER CODE BEGIN StartDisplayTask */

	/*
	 * schedules display updates based on user controls or scrolling text.
	 */

	/*
	 * idea is to copy the display state in a "snapshot" and release mutex
	 * immediately so other tasks aren't waiting to access display state
	 */
	DisplayState state_snapshot;

	/*
	 * save initial display state and release mutex
	 */
	if (xSemaphoreTake(display_state_mutex, portMAX_DELAY) == pdTRUE) {
		state_snapshot = display_state;
		xSemaphoreGive(display_state_mutex);
	}

	Display_Render(&state_snapshot);

	for (;;) {
		/*
		 * if there is scrolling text on screen, refresh every scroll interval
		 * otherwise wait for a task notification
		 */
		TickType_t wait_time = GUI_IsScrolling() ? pdMS_TO_TICKS(SCROLL_INTERVAL_MS) : pdMS_TO_TICKS(200);
		uint32_t notifications = ulTaskNotifyTake(pdTRUE, wait_time);

		/*
		 * if task notification wait time has expired / a task notification
		 * arrived the task notification value will clear to 0
		 */
		if (notifications == 0) {
			GUI_AdvanceAnimations(); // scroll any text that needs scrolling
		}

		// save the snapshot and release mutex
		if (xSemaphoreTake(display_state_mutex, portMAX_DELAY) == pdTRUE) {
			state_snapshot = display_state;
			xSemaphoreGive(display_state_mutex);
		}

		Display_Render(&state_snapshot);

		Watchdog_Heartbeat(WD_HEALTH_DISPLAY);
	}
  /* USER CODE END StartDisplayTask */
}

/**
  * @brief  Period elapsed callback in non blocking mode
  * @note   This function is called  when TIM6 interrupt took place, inside
  * HAL_TIM_IRQHandler(). It makes a direct call to HAL_IncTick() to increment
  * a global variable "uwTick" used as application time base.
  * @param  htim : TIM handle
  * @retval None
  */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
  /* USER CODE BEGIN Callback 0 */

  /* USER CODE END Callback 0 */
  if (htim->Instance == TIM6)
  {
    HAL_IncTick();
  }
  /* USER CODE BEGIN Callback 1 */

  /* USER CODE END Callback 1 */
}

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
