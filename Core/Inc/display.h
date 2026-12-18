/*
 * display.h
 *
 * Handles high-level display operations like running the hardware startup
 * routine and sending the framebuffer.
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



#endif /* INC_DISPLAY_H_ */
