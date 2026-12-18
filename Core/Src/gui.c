/*
 * gui.c
 *
 *  The role of gui is to tell the display what content it should render.
 *  It is responsible for drawing all of the visual elements like text
 *  widgets, icons, and shapes to the framebuffer.
 */

#include "gui.h"
#include "main.h"
#include "images.h"
#include <stdio.h>
#include <string.h>

#define LCD_WIDTH 400
#define LCD_HEIGHT 240

#define MENU_VISIBLE_ITEMS 6
#define MENU_ITEM_X        26
#define MENU_ITEM_Y        50
#define MENU_ITEM_SPACING  30
#define MENU_ITEM_WIDTH    348

static GUIScreen active_screen = GUI_SCREEN_MENU;


/*
 * make custom text widgets for title, artist, and menu
 */

static TextWidget title_widget = {
    .x = 25,
    .y = 75,
    .width = 350,
    .font = u8g2_font_profont29_tr,
    .alignment = TEXT_ALIGN_CENTER,
    .scroll_mode = TEXT_SCROLL_HORIZONTAL,
    .scroll_speed = 1,
    .scroll_gap = 30
};

static TextWidget artist_widget = {
    .x = 25,
    .y = 108,
    .width = 350,
    .font = u8g2_font_profont22_tr,
    .alignment = TEXT_ALIGN_CENTER,
    .scroll_mode = TEXT_SCROLL_HORIZONTAL,
    .scroll_speed = 1,
    .scroll_gap = 30
};

static TextWidget menu_widgets[MENU_VISIBLE_ITEMS] = {
    {
        .x = MENU_ITEM_X,
        .y = MENU_ITEM_Y,
        .width = MENU_ITEM_WIDTH,
        .font = u8g2_font_profont22_tr,
        .alignment = TEXT_ALIGN_LEFT,
        .scroll_mode = TEXT_SCROLL_NONE,
        .scroll_speed = 1,
        .scroll_gap = 30
    },
    {
        .x = MENU_ITEM_X,
        .y = MENU_ITEM_Y + MENU_ITEM_SPACING,
        .width = MENU_ITEM_WIDTH,
        .font = u8g2_font_profont22_tr,
        .alignment = TEXT_ALIGN_LEFT,
        .scroll_mode = TEXT_SCROLL_NONE,
        .scroll_speed = 1,
        .scroll_gap = 30
    },
    {
        .x = MENU_ITEM_X,
        .y = MENU_ITEM_Y + MENU_ITEM_SPACING * 2,
        .width = MENU_ITEM_WIDTH,
        .font = u8g2_font_profont22_tr,
        .alignment = TEXT_ALIGN_LEFT,
        .scroll_mode = TEXT_SCROLL_NONE,
        .scroll_speed = 1,
        .scroll_gap = 30
    },
    {
        .x = MENU_ITEM_X,
        .y = MENU_ITEM_Y + MENU_ITEM_SPACING * 3,
        .width = MENU_ITEM_WIDTH,
        .font = u8g2_font_profont22_tr,
        .alignment = TEXT_ALIGN_LEFT,
        .scroll_mode = TEXT_SCROLL_NONE,
        .scroll_speed = 1,
        .scroll_gap = 30
    },
    {
        .x = MENU_ITEM_X,
        .y = MENU_ITEM_Y + MENU_ITEM_SPACING * 4,
        .width = MENU_ITEM_WIDTH,
        .font = u8g2_font_profont22_tr,
        .alignment = TEXT_ALIGN_LEFT,
        .scroll_mode = TEXT_SCROLL_NONE,
        .scroll_speed = 1,
        .scroll_gap = 30
    },
    {
        .x = MENU_ITEM_X,
        .y = MENU_ITEM_Y + MENU_ITEM_SPACING * 5,
        .width = MENU_ITEM_WIDTH,
        .font = u8g2_font_profont22_tr,
        .alignment = TEXT_ALIGN_LEFT,
        .scroll_mode = TEXT_SCROLL_NONE,
        .scroll_speed = 1,
        .scroll_gap = 30
    }
};


/*
 * text widget funcs
 */

void TextWidget_Init(TextWidget *widget)
{
    widget->text = "";
    widget->scroll_offset = 0;
    widget->text_width = 0;
    widget->initialized = false;
}

void TextWidget_Update(TextWidget *widget, const char *text)
{
    if (text == NULL) {
        text = "";
    }

    if (widget->text == NULL || strcmp(widget->text, text) != 0) {
        widget->text = text;
        widget->scroll_offset = 0;
        widget->initialized = false;
    }
}

void TextWidget_Advance(TextWidget *widget)
{
    if (widget->scroll_mode != TEXT_SCROLL_HORIZONTAL ||
        widget->text_width <= widget->width) {
        return;
    }

    widget->scroll_offset += widget->scroll_speed;

    uint16_t cycle_length = widget->text_width + widget->scroll_gap;

    if (widget->scroll_offset >= cycle_length) {
        widget->scroll_offset -= cycle_length;
    }
}

void TextWidget_Draw(u8g2_t *u8g2, TextWidget *widget)
{
    if (widget->text == NULL) {
        return;
    }

    u8g2_SetFont(u8g2, widget->font);

    // Calculate text width once per initialization/update.
    if (!widget->initialized) {
        widget->text_width = u8g2_GetStrWidth(u8g2, widget->text);
        widget->initialized = true;
    }

    u8g2_SetClipWindow(
        u8g2,
        widget->x,
        widget->y - u8g2_GetAscent(u8g2),
        widget->x + widget->width - 1,
        widget->y - u8g2_GetDescent(u8g2)
    );

    // Text fits: apply alignment.
    if (widget->text_width <= widget->width) {
        // Text fits: draw normally with alignment.
        int16_t x = widget->x;

        if (widget->alignment == TEXT_ALIGN_CENTER) {
            x += (widget->width - widget->text_width) / 2;
        }
        else if (widget->alignment == TEXT_ALIGN_RIGHT) {
            x += widget->width - widget->text_width;
        }

        u8g2_DrawStr(u8g2, x, widget->y, widget->text);
    }

    else if (widget->scroll_mode == TEXT_SCROLL_HORIZONTAL) {
        // Text is too long: scroll it.
        int16_t x = widget->x - widget->scroll_offset;

        u8g2_DrawStr(u8g2, x, widget->y, widget->text);

        // Draw second copy for seamless scrolling.
        u8g2_DrawStr(
            u8g2,
            x + widget->text_width + widget->scroll_gap,
            widget->y,
            widget->text
        );
    }

    else {
        // Text is too long but should not scroll.
        // It will be clipped at the widget's right boundary.
        u8g2_DrawStr(u8g2, widget->x, widget->y, widget->text);
    }

    u8g2_SetMaxClipWindow(u8g2);
}


/*
 * playback GUI
 */
static void DrawSongInformation(
    u8g2_t *u8g2,
    const DisplayState *state)
{
	/*
	displays song title, artist, and timer
	*/

    char time_string[16];

    uint32_t elapsed_min = state->elapsed_seconds / 60;
    uint32_t elapsed_sec = state->elapsed_seconds % 60;

    uint32_t duration_min = state->duration_seconds / 60;
    uint32_t duration_sec = state->duration_seconds % 60;

    snprintf(
        time_string,
        sizeof(time_string),
        "%lu:%02lu / %lu:%02lu",
        (unsigned long)elapsed_min,
        (unsigned long)elapsed_sec,
        (unsigned long)duration_min,
        (unsigned long)duration_sec
    );

    TextWidget_Update(&title_widget, state->song_title);
    TextWidget_Draw(u8g2, &title_widget);

    TextWidget_Update(&artist_widget, state->song_artist);
	TextWidget_Draw(u8g2, &artist_widget);

    // song timer
	u8g2_SetFont(u8g2, u8g2_font_profont22_tr);
    u8g2_DrawStr(u8g2, 135, 166, time_string);
}


static void DrawPlaybackControls(
    u8g2_t *u8g2,
    const DisplayState *state)
{
	// next
	u8g2_DrawXBM(u8g2, 233, 184, 29, 30, image_next_bits);

	// prev
	u8g2_DrawXBM(u8g2, 137, 184, 29, 30, image_prev_bits);

	// play/pause
	u8g2_DrawXBM(u8g2, 186, 184, 29, 30,
	             state->is_playing ? image_pause_bits : image_play_bits);
}


static void DrawProgressBar(
    u8g2_t *u8g2,
    const DisplayState *state)
{
    #define PROGRESS_X       70
    #define PROGRESS_Y       129
    #define PROGRESS_WIDTH   260
    #define PROGRESS_HEIGHT  8

    // Draw the outline.
    u8g2_DrawFrame(
        u8g2,
        PROGRESS_X,
        PROGRESS_Y,
        PROGRESS_WIDTH,
        PROGRESS_HEIGHT
    );

    // Avoid division by zero.
    if (state->duration_seconds == 0) {
        return;
    }

    // Clamp elapsed time to the song duration.
    uint32_t elapsed = state->elapsed_seconds;

    if (elapsed > state->duration_seconds) {
        elapsed = state->duration_seconds;
    }

    // Calculate the filled width.
    uint16_t fill_width = (uint32_t)PROGRESS_WIDTH * elapsed / state->duration_seconds;

    // Draw the filled portion.
    if (fill_width > 0) {
        u8g2_DrawBox(u8g2, PROGRESS_X, PROGRESS_Y, fill_width, PROGRESS_HEIGHT);
    }
}


static void DrawVolumeControls(
    u8g2_t *u8g2,
    const DisplayState *state)
{
    #define VOLUME_X       383
    #define VOLUME_Y       60
    #define VOLUME_WIDTH   7
    #define VOLUME_HEIGHT  112

    #define VOLUME_MAX     32

    // Draw the outline.
    u8g2_DrawFrame(
        u8g2,
        VOLUME_X,
        VOLUME_Y,
        VOLUME_WIDTH,
        VOLUME_HEIGHT
    );

    // Clamp volume to the valid range.
    uint8_t volume = state->volume;

    if (volume > VOLUME_MAX) {
        volume = VOLUME_MAX;
    }

    // Calculate filled height.
    uint16_t fill_height = (uint32_t)VOLUME_HEIGHT * volume / VOLUME_MAX;

    // Calculate the starting Y coordinate.
    uint16_t fill_y = VOLUME_Y + VOLUME_HEIGHT - fill_height;

    // Draw from the bottom upward.
    if (fill_height > 0) {
        u8g2_DrawBox(u8g2, VOLUME_X, fill_y, VOLUME_WIDTH, fill_height);
    }
}


/*
 * menu GUI
 */

static void DrawMenu(u8g2_t *u8g2, const DisplayState *state)
{
    u8g2_SetBitmapMode(u8g2, 1);
    u8g2_SetFontMode(u8g2, 1);

    if (state->menu_item_count == 0 ||
        state->menu_items == NULL) {
        return;
    }

    // Determine the first visible menu item.
    uint16_t first_visible = 0;

    if (state->menu_selected_index >= MENU_VISIBLE_ITEMS) {
        first_visible =
            state->menu_selected_index - MENU_VISIBLE_ITEMS + 1;
    }

    // Keep the last page aligned with the end of the list.
    if (first_visible + MENU_VISIBLE_ITEMS > state->menu_item_count) {
        first_visible =
            state->menu_item_count > MENU_VISIBLE_ITEMS
            ? state->menu_item_count - MENU_VISIBLE_ITEMS
            : 0;
    }

    // Determine which visible row is selected.
    uint16_t selected_row =
        state->menu_selected_index - first_visible;

    // Update and draw the visible menu entries.
    for (uint16_t i = 0; i < MENU_VISIBLE_ITEMS; i++) {

        uint16_t item_index = first_visible + i;

        if (item_index < state->menu_item_count) {

            TextWidget *widget = &menu_widgets[i];

            TextWidget_Update(widget, state->menu_items[item_index]);

            // Only scroll the selected item.
            TextScrollMode scroll_mode =
                (i == selected_row)
                ? TEXT_SCROLL_HORIZONTAL
                : TEXT_SCROLL_NONE;

            if (widget->scroll_mode != scroll_mode) {
                widget->scroll_mode = scroll_mode;
                widget->scroll_offset = 0;
            }

            TextWidget_Draw(u8g2, widget);
        }
        else {
            TextWidget_Update(&menu_widgets[i], "");
        }
    }

    // Selection box.
    uint16_t selection_y = 29 + selected_row * MENU_ITEM_SPACING;

    u8g2_DrawRFrame(u8g2, 15, selection_y, 370, 30, 5);
    u8g2_DrawRFrame(u8g2, 16, selection_y + 1, 368, 28, 5);

    // Fill selection box gaps.
    u8g2_DrawXBM(u8g2, 16, selection_y + 1, 3, 28, image_paint_29_bits);

    u8g2_DrawXBM(u8g2, 381, selection_y + 1, 3, 28, image_paint_30_bits);

    // Scroll indicators.
    if (first_visible > 0) {
        u8g2_DrawXBM(
            u8g2, 186, 7,
            26, 15, image_ButtonUp_bits
        );
    }

    if (first_visible + MENU_VISIBLE_ITEMS < state->menu_item_count) {
        u8g2_DrawXBM(
            u8g2, 187, 219,
            26, 15, image_ButtonDown_bits
        );
    }
}


/*
 * no sd card detected screen
 */

static void DrawNoCard(u8g2_t *u8g2)
{
    u8g2_SetFont(u8g2, u8g2_font_profont29_tr);

    const char *message = "No microsd card detected";

    uint16_t width = u8g2_GetStrWidth(u8g2, message);

    u8g2_DrawStr(
        u8g2,
        (LCD_WIDTH - width) / 2,
        105,
        message
    );

    u8g2_SetFont(u8g2, u8g2_font_profont22_tr);

    message = "Insert a microsd to continue";

    width = u8g2_GetStrWidth(u8g2, message);

    u8g2_DrawStr(
        u8g2,
        (LCD_WIDTH - width) / 2,
        140,
        message
    );
}

/*
 * public functions
 */
void GUI_AdvanceAnimations(void)
{
    switch (active_screen) {

    case GUI_SCREEN_PLAYBACK:
        TextWidget_Advance(&title_widget);
        TextWidget_Advance(&artist_widget);
        break;

    case GUI_SCREEN_MENU:
        for (uint16_t i = 0; i < MENU_VISIBLE_ITEMS; i++) {
            TextWidget_Advance(&menu_widgets[i]);
        }
        break;

    }
}

bool GUI_IsScrolling(void)
{
    switch (active_screen) {

    case GUI_SCREEN_PLAYBACK:
        return
            (title_widget.scroll_mode == TEXT_SCROLL_HORIZONTAL &&
             title_widget.text_width > title_widget.width) ||

            (artist_widget.scroll_mode == TEXT_SCROLL_HORIZONTAL &&
             artist_widget.text_width > artist_widget.width);

    case GUI_SCREEN_MENU:
        for (uint16_t i = 0; i < MENU_VISIBLE_ITEMS; i++) {
            if (menu_widgets[i].scroll_mode == TEXT_SCROLL_HORIZONTAL &&
                menu_widgets[i].text_width > menu_widgets[i].width) {
                return true;
            }
        }
        break;

    }

    return false;
}

void GUIRender(u8g2_t *u8g2, const DisplayState *state)
{
    active_screen = state->screen;

    switch (state->screen) {

    case GUI_SCREEN_PLAYBACK:
        DrawSongInformation(u8g2, state);
        DrawPlaybackControls(u8g2, state);
        DrawVolumeControls(u8g2, state);
        DrawProgressBar(u8g2, state);
        break;

    case GUI_SCREEN_MENU:
        DrawMenu(u8g2, state);
        break;

    case GUI_SCREEN_NO_SDCARD:
    	DrawNoCard(u8g2);
    	break;
    }
}

