/*
 * gui.h
 *
 *  Created on: Dec 15, 2026
 *      Author: tanvu
 */

#ifndef INC_GUI_H_
#define INC_GUI_H_

#include "u8g2.h"
#include <stdint.h>
#include <stdbool.h>


typedef enum {
    GUI_SCREEN_PLAYBACK,
    GUI_SCREEN_MENU
} GUIScreen;


typedef enum {
    TEXT_ALIGN_LEFT,
    TEXT_ALIGN_CENTER,
    TEXT_ALIGN_RIGHT
} TextAlignment;


typedef enum {
    TEXT_SCROLL_NONE,
    TEXT_SCROLL_HORIZONTAL
} TextScrollMode;


typedef struct {
    const char *text;

    // position and dimensions
    uint16_t x;
    uint16_t y;
    uint16_t width;

    // general configuration
    const uint8_t *font;
    TextAlignment alignment;
    TextScrollMode scroll_mode;

    // scroll configuration
    uint16_t scroll_speed;
    uint16_t scroll_gap;
    int16_t scroll_offset;

    // internal state
    uint16_t text_width;
    bool initialized;
} TextWidget;


typedef struct {
    // Current screen
    GUIScreen screen;

    // Playback information
    const char *song_title;
    const char *song_artist;
    uint32_t elapsed_seconds;
    uint32_t duration_seconds;
    uint8_t volume;
    bool is_playing;

    // Menu information
    const char *const *menu_items;
    uint16_t menu_item_count;
    uint16_t menu_selected_index;

} DisplayState;



void TextWidget_Init(TextWidget *widget);
void TextWidget_Update(TextWidget *widget, const char *text);
void TextWidget_Advance(TextWidget *widget);
void TextWidget_Draw(u8g2_t *u8g2, TextWidget *widget);

void GUI_AdvanceAnimations(void);
bool GUI_IsScrolling(void);
void GUIRender(u8g2_t *u8g2, const DisplayState *state);


#endif /* INC_GUI_H_ */
