/*
 * display.c
 *
 *  Created on: Dec 15, 2026
 *      Author: tanvu
 */


#include "display.h"
#include "main.h"
#include "u8g2.h"
#include "FreeRTOS.h"
#include "semphr.h"
#include "event_groups.h"

#define LCD_WIDTH 400
#define LCD_HEIGHT 240
#define SCROLL_INTERVAL_MS 5

static u8g2_t u8g2;

extern TIM_HandleTypeDef htim3;

extern uint8_t u8x8_gpio_and_delay(u8x8_t *u8x8, uint8_t msg, uint8_t arg_int, void *arg_ptr);
extern uint8_t u8x8_spi(u8x8_t *u8x8, uint8_t msg, uint8_t arg_int, void *arg_ptr);

extern DisplayState display_state;
extern SemaphoreHandle_t display_state_mutex;


void Display_Init(void)
{
	u8g2_Setup_ls027b7dh01_m0_400x240_f(&u8g2, U8G2_R0, u8x8_spi, u8x8_gpio_and_delay);
	u8g2_InitDisplay(&u8g2); // send init sequence to the display, display is in sleep mode after this,

	// enable display hardware
	HAL_GPIO_WritePin(GPIOA, DISP_EN_Pin, GPIO_PIN_SET);

	// start the COM pwm
	HAL_TIM_PWM_Start(&htim3, TIM_CHANNEL_2);

	// wake up display
	u8g2_SetPowerSave(&u8g2, 0);

	u8g2_ClearDisplay(&u8g2);

	// draw white background
	u8g2_SetDrawColor(&u8g2,1);
	u8g2_DrawBox(&u8g2, 0, 0, 400, 240);

	// draw black text
	u8g2_SetDrawColor(&u8g2,0);
}


void Display_Render(const DisplayState *state)
{
    u8g2_ClearBuffer(&u8g2);

    // draw white background
    u8g2_SetDrawColor(&u8g2, 1);
    u8g2_DrawBox(&u8g2, 0, 0, LCD_WIDTH, LCD_HEIGHT);

    // draw black text
    u8g2_SetDrawColor(&u8g2, 0);

    GUIRender(&u8g2, state);
    u8g2_SendBuffer(&u8g2);
}


void DisplayTask(void *argument)
{

    DisplayState state_snapshot;

    if (xSemaphoreTake(display_state_mutex, portMAX_DELAY) == pdTRUE) {
        state_snapshot = display_state;
        xSemaphoreGive(display_state_mutex);
    }

    Display_Render(&state_snapshot);

    for (;;) {
    	TickType_t wait_time = GUI_IsScrolling() ? pdMS_TO_TICKS(SCROLL_INTERVAL_MS)
    	                                         : pdMS_TO_TICKS(500);
        uint32_t notifications = ulTaskNotifyTake(pdTRUE, wait_time);

        if (notifications == 0) {
            GUI_AdvanceAnimations();
        }

        if (xSemaphoreTake(display_state_mutex, portMAX_DELAY) == pdTRUE) {
            state_snapshot = display_state;
            xSemaphoreGive(display_state_mutex);
        }

        Display_Render(&state_snapshot);
    }
}

