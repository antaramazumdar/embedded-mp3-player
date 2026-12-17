/*
 * display.h
 *
 *  Created on: Dec 15, 2026
 *      Author: tanvu
 */

#ifndef INC_DISPLAY_H_
#define INC_DISPLAY_H_

#include "gui.h"

void Display_Init(void);
void Display_Render(const DisplayState *state);
void DisplayTask(void *argument);
void Display_SelfTest(void);
#endif /* INC_DISPLAY_H_ */
