/*
 * display.h
 *
 * Handles high-level display operations like running the hardware startup
 * routine and sending the framebuffer. Contains the FreeRTOS display task
 * which schedules display updates based on user controls or scrolling text.
 */

#ifndef INC_DISPLAY_H_
#define INC_DISPLAY_H_

#include "gui.h"

/*
 * run hardware startup sequence
 */
void Display_Init(void);

/*
 * draw the framebuffer and send it to display
 */
void Display_Render(const DisplayState *state);

/*
 * render to the display when user control sends a task notification
 * or scrolling update is scheduled
 */
void DisplayTask(void *argument);


#endif /* INC_DISPLAY_H_ */
