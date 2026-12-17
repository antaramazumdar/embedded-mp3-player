/*
 * display.c
 *
 * Handles high-level display operations like running the hardware startup
 * routine and sending the framebuffer. Contains the FreeRTOS display task
 * which schedules display updates based on user controls or scrolling text.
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


/*
 * display driver instance
 */
static u8g2_t u8g2;

/*
 * timer for toggling display COM
 */
extern TIM_HandleTypeDef htim3;

/*
 * display driver porting funcs
 */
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
    	TickType_t wait_time = GUI_IsScrolling() ? pdMS_TO_TICKS(SCROLL_INTERVAL_MS) : pdMS_TO_TICKS(portMAX_DELAY);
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
    }
}

