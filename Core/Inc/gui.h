/*
 * gui.h
 *
 *  The role of gui is to tell the display what content it should render.
 *  It is responsible for drawing all of the visual elements like text
 *  widgets, icons, and shapes to the framebuffer.
 */

#ifndef INC_GUI_H_
#define INC_GUI_H_

#include "u8g2.h"
#include <stdint.h>
#include <stdbool.h>

/*
 * the mp3 player has two different screens:
 * 	1. playback: shows current song playing
 * 	2. menu: minimalistic file browser
 */
typedef enum {
    GUI_SCREEN_PLAYBACK,
    GUI_SCREEN_MENU,
	GUI_SCREEN_NO_SDCARD
} GUIScreen;


/*
 * text alignment
 */
typedef enum {
    TEXT_ALIGN_LEFT,
    TEXT_ALIGN_CENTER,
    TEXT_ALIGN_RIGHT
} TextAlignment;


/*
 * text that don't fit on screen can be configured to scroll
 */
typedef enum {
    TEXT_SCROLL_NONE,
    TEXT_SCROLL_HORIZONTAL
} TextScrollMode;


/*
 * configurable text widgets
 */
typedef struct {
	// text content
    const char *text;

    // text position and dimensions
    uint16_t x;		// left edge of text
    uint16_t y;		// botton edge of text
    uint16_t width; // text longer than this will clip

    // general text configuration - font, alignment, scrolling or not
    const uint8_t *font;
    TextAlignment alignment;
    TextScrollMode scroll_mode;

    // scrolling text configuration - speed, wraparound params
    uint16_t scroll_speed;
    uint16_t scroll_gap;
    int16_t scroll_offset;

    // internal state
    uint16_t text_width;
    bool initialized;

} TextWidget;


/*
 * information about what is currently on the screen
 */
typedef struct {
    // current screen
    GUIScreen screen;

    // playback screen information
    const char *song_title;
    const char *song_artist;
    uint32_t elapsed_seconds;
    uint32_t duration_seconds;
    uint8_t volume;
    bool is_playing;

    // menu screen information
    const char *const *menu_items;
    uint16_t menu_item_count;
    uint16_t menu_selected_index;

} DisplayState;


/*
 * funcs to configure text widgets
 */

// initialize
void TextWidget_Init(TextWidget *widget);

// record new text content or state of scrolling text
void TextWidget_Update(TextWidget *widget, const char *text);

// update scrolling text
void TextWidget_Advance(TextWidget *widget);

// draw text to framebuffer
void TextWidget_Draw(u8g2_t *u8g2, TextWidget *widget);


/*
 * manage all scrolling text on screen
 */

// update scrolling for all text on screen
void GUI_AdvanceAnimations(void);

// determine if there is any scrolling text on screen
bool GUI_IsScrolling(void);


/*
 * put together the screen to be displayed
 */
void GUIRender(u8g2_t *u8g2, const DisplayState *state);


#endif /* INC_GUI_H_ */
