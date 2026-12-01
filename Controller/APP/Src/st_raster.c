#include "st_ui.h"
#include <string.h>
static const struct
{
    char code;
    uint8_t columns[5];
} glyphs[] = {{'A', {0x7e, 0x09, 0x09, 0x09, 0x7e}}, {'B', {0x7f, 0x49, 0x49, 0x49, 0x36}},
              {'C', {0x3e, 0x41, 0x41, 0x41, 0x41}}, {'D', {0x7f, 0x41, 0x41, 0x41, 0x3e}},
              {'E', {0x7f, 0x49, 0x49, 0x49, 0x41}}, {'F', {0x7f, 0x09, 0x09, 0x09, 0x01}},
              {'G', {0x3e, 0x41, 0x49, 0x49, 0x79}}, {'H', {0x7f, 0x08, 0x08, 0x08, 0x7f}},
              {'I', {0x41, 0x41, 0x7f, 0x41, 0x41}}, {'J', {0x30, 0x40, 0x41, 0x3f, 0x01}},
              {'K', {0x7f, 0x08, 0x14, 0x22, 0x41}}, {'L', {0x7f, 0x40, 0x40, 0x40, 0x40}},
              {'M', {0x7f, 0x02, 0x0c, 0x02, 0x7f}}, {'N', {0x7f, 0x02, 0x04, 0x08, 0x7f}},
              {'O', {0x3e, 0x41, 0x41, 0x41, 0x3e}}, {'P', {0x7f, 0x09, 0x09, 0x09, 0x06}},
              {'Q', {0x3e, 0x41, 0x51, 0x21, 0x5e}}, {'R', {0x7f, 0x09, 0x19, 0x29, 0x46}},
              {'S', {0x46, 0x49, 0x49, 0x49, 0x31}}, {'T', {0x01, 0x01, 0x7f, 0x01, 0x01}},
              {'U', {0x3f, 0x40, 0x40, 0x40, 0x3f}}, {'V', {0x1f, 0x20, 0x40, 0x20, 0x1f}},
              {'W', {0x7f, 0x20, 0x18, 0x20, 0x7f}}, {'X', {0x63, 0x14, 0x08, 0x14, 0x63}},
              {'Y', {0x03, 0x04, 0x78, 0x04, 0x03}}, {'Z', {0x61, 0x51, 0x49, 0x45, 0x43}},
              {'0', {0x3e, 0x51, 0x49, 0x45, 0x3e}}, {'1', {0x00, 0x42, 0x7f, 0x40, 0x00}},
              {'2', {0x42, 0x61, 0x51, 0x49, 0x46}}, {'3', {0x41, 0x49, 0x49, 0x49, 0x36}},
              {'4', {0x18, 0x14, 0x12, 0x7f, 0x10}}, {'5', {0x4f, 0x49, 0x49, 0x49, 0x31}},
              {'6', {0x3e, 0x49, 0x49, 0x49, 0x30}}, {'7', {0x01, 0x71, 0x09, 0x05, 0x03}},
              {'8', {0x36, 0x49, 0x49, 0x49, 0x36}}, {'9', {0x06, 0x49, 0x49, 0x49, 0x3e}},
              {'+', {0x08, 0x08, 0x3e, 0x08, 0x08}}, {'!', {0x00, 0x00, 0x5f, 0x00, 0x00}},
              {'>', {0x41, 0x22, 0x14, 0x08, 0x00}}, {'-', {0x08, 0x08, 0x08, 0x08, 0x08}},
              {'.', {0x00, 0x00, 0x60, 0x60, 0x00}}, {'/', {0x40, 0x30, 0x08, 0x06, 0x01}},
              {'g', {0x18, 0xa4, 0xa4, 0xa4, 0x7c}}, {'k', {0x7f, 0x10, 0x28, 0x44, 0x00}},
              {'f', {0x08, 0x7e, 0x09, 0x01, 0x02}},
              {'m', {0x7c, 0x04, 0x18, 0x04, 0x78}}, {'s', {0x48, 0x54, 0x54, 0x54, 0x20}},
              {'z', {0x44, 0x64, 0x54, 0x4c, 0x44}},
              {'c', {0x38, 0x44, 0x44, 0x44, 0x28}}, {'o', {0x38, 0x44, 0x44, 0x44, 0x38}},
              {'u', {0x3c, 0x40, 0x40, 0x20, 0x7c}}, {'n', {0x7c, 0x08, 0x04, 0x04, 0x78}},
              {'t', {0x04, 0x3f, 0x44, 0x40, 0x20}}, {'=', {0x14, 0x14, 0x14, 0x14, 0x14}},
              {':', {0x00, 0x00, 0x24, 0x00, 0x00}}, {'?', {0x02, 0x01, 0x51, 0x09, 0x06}},
              {' ', {0x00, 0x00, 0x00, 0x00, 0x00}}};
#include "st_font_subset.inc"
static bool Ui_ReadCodepoint(const char **cursor, uint32_t *value)
{
    const unsigned char *s = (const unsigned char *)*cursor;
    if (!*s)
        return false;
    unsigned count = *s < 0x80                  ? 1
                     : *s >= 0xC2 && *s <= 0xDF ? 2
                     : *s >= 0xE0 && *s <= 0xEF ? 3
                     : *s >= 0xF0 && *s <= 0xF4 ? 4
                                                : 0;
    if (!count)
    {
        *value = UINT32_MAX;
        (*cursor)++;
        return true;
    }
    uint32_t code = count == 1 ? *s : (uint32_t)(*s & ((1u << (7u - count)) - 1u));
    for (unsigned i = 1; i < count; i++)
    {
        if (!s[i] || (s[i] & 0xC0u) != 0x80u)
        {
            *value = UINT32_MAX;
            (*cursor)++;
            return true;
        }
        code = (code << 6) | (s[i] & 0x3Fu);
    }
    if ((count == 2 && code < 0x80) || (count == 3 && code < 0x800) ||
        (count == 4 && code < 0x10000) || (code >= 0xD800 && code <= 0xDFFF) || code > 0x10FFFF)
    {
        *value = UINT32_MAX;
        (*cursor)++;
        return true;
    }
    *value = code;
    *cursor += count;
    return true;
}
static const uint8_t *Ui_FindGlyph(uint32_t code, unsigned *width)
{
    *width = 6;
    if (code < 128)
    {
        for (unsigned i = 0; i < sizeof glyphs / sizeof glyphs[0]; i++)
            if ((uint32_t)(unsigned char)glyphs[i].code == code)
                return glyphs[i].columns;
        return NULL;
    }
    *width = 12;
    for (unsigned i = 0; i < sizeof cjk_glyphs / sizeof cjk_glyphs[0]; i++)
        if (cjk_glyphs[i].code == code)
            return cjk_glyphs[i].columns;
    return NULL;
}
UiTextResult Ui_ValidateText(const char *text, unsigned *pixels)
{
    if (!text || !pixels)
        return UI_TEXT_INVALID;
    *pixels = 0;
    uint32_t code;
    while (Ui_ReadCodepoint(&text, &code))
    {
        if (code == UINT32_MAX)
            return UI_TEXT_INVALID;
        unsigned width;
        const uint8_t *glyph = Ui_FindGlyph(code, &width);
        if (!glyph)
            return UI_TEXT_MISSING_GLYPH;
        *pixels += width;
    }
    return *pixels > ST_OLED_WIDTH ? UI_TEXT_TOO_WIDE : UI_TEXT_OK;
}
enum
{
    UI_TEXT_INSET = 3,
    UI_ACQUISITION_VOLTAGE_X = 53,
    UI_LINK_STATUS_X = 104,
    UI_LIST_RIGHT = 125,
    UI_TILE_WIDTH = 62,
    UI_TILE_SECOND_X = 65,
    UI_HOME_TILE_Y = 17,
    UI_HOME_TILE_HEIGHT = 22,
    UI_HOME_ROW_PITCH = 24
};
static void Ui_SetPixel(uint8_t frame[1024], unsigned x, unsigned y)
{
    if (x < ST_OLED_WIDTH && y < ST_OLED_HEIGHT)
        frame[(y / 8u) * ST_OLED_WIDTH + x] |= (uint8_t)(1u << (y % 8u));
}
static void Ui_DrawText(uint8_t frame[1024], const char *text, unsigned x, unsigned y,
                        unsigned right)
{
    uint32_t code;
    while (Ui_ReadCodepoint(&text, &code))
    {
        unsigned width;
        const uint8_t *glyph = Ui_FindGlyph(code, &width);
        if (!glyph)
        {
            code = '?';
            glyph = Ui_FindGlyph(code, &width);
        }
        if (x + width > right)
            break;
        bool ascii = code < 128;
        for (unsigned column = 0; column < (ascii ? 5u : 12u); column++)
            /* ASCII bit 7 is the descender, drawn in the last two rows of the cell. */
            for (unsigned row = 0; row < 14u; row++)
            {
                bool on = ascii ? ((glyph[column] >> (row * 7u / 12u)) & 1u) != 0
                                : (((unsigned)glyph[column * 2u] |
                                    ((unsigned)glyph[column * 2u + 1u] << 8)) &
                                   (1u << row)) != 0;
                if (on)
                    Ui_SetPixel(frame, x + column, y + (ascii ? 2u : 1u) + row);
            }
        x += width;
    }
}
static void Ui_InvertRect(uint8_t frame[1024], unsigned x, unsigned y, unsigned width,
                           unsigned height)
{
    for (unsigned row = y; row < y + height; row++)
        for (unsigned column = x; column < x + width; column++)
            frame[(row / 8u) * ST_OLED_WIDTH + column] ^= (uint8_t)(1u << (row % 8u));
}
static void Ui_DrawBox(uint8_t frame[1024], unsigned x, unsigned y, unsigned width,
                        unsigned height)
{
    for (unsigned column = x; column < x + width; column++)
    {
        Ui_SetPixel(frame, column, y);
        Ui_SetPixel(frame, column, y + height - 1u);
    }
    for (unsigned row = y + 1u; row < y + height - 1u; row++)
    {
        Ui_SetPixel(frame, x, row);
        Ui_SetPixel(frame, x + width - 1u, row);
    }
}
static void Ui_DrawTopBar(const st_ui_model *model, uint8_t frame[1024])
{
    static const char *const status[] = {"--", "OK", "LAG", "OFF", "ERR"};
    unsigned health = (unsigned)model->link_health;
    if (health >= sizeof status / sizeof status[0])
        health = ST_LINK_WAIT;
    Ui_DrawText(frame, model->controller_voltage, 2, 0, UI_ACQUISITION_VOLTAGE_X - 1u);
    Ui_DrawText(frame, model->acquisition_voltage, UI_ACQUISITION_VOLTAGE_X, 0,
                UI_LINK_STATUS_X - 1u);
    unsigned status_width = (unsigned)strlen(status[health]) * 6u;
    unsigned status_x = UI_LINK_STATUS_X + (ST_OLED_WIDTH - UI_LINK_STATUS_X - status_width) / 2u;
    Ui_DrawText(frame, status[health], status_x, 0, ST_OLED_WIDTH);
    if (health == ST_LINK_OK)
        Ui_InvertRect(frame, UI_LINK_STATUS_X, 0, ST_OLED_WIDTH - UI_LINK_STATUS_X,
                       ST_OLED_ROW_HEIGHT - 1u);
    for (unsigned x = 0; x < ST_OLED_WIDTH; x++)
        Ui_SetPixel(frame, x, ST_OLED_ROW_HEIGHT - 1u);
}
static void Ui_DrawTiles(const st_ui_model *model, uint8_t frame[1024], unsigned top,
                          unsigned height, unsigned pitch)
{
    for (unsigned item = 0; item < model->item_count && item < ST_OLED_ROWS; item++)
    {
        unsigned x = item % 2u == 0 ? 1u : UI_TILE_SECOND_X;
        unsigned y = top + item / 2u * pitch;
        unsigned text_x = x + 2u;
        unsigned width;
        if (Ui_ValidateText(model->rows[item], &width) == UI_TEXT_OK && width <= UI_TILE_WIDTH - 2u)
            text_x = x + (UI_TILE_WIDTH - width) / 2u;
        unsigned text_y = y + (height - ST_OLED_ROW_HEIGHT) / 2u;
        Ui_DrawText(frame, model->rows[item], text_x, text_y, x + UI_TILE_WIDTH - 1u);
        if (model->inverse && model->inverse_row == item)
            Ui_InvertRect(frame, x, y, UI_TILE_WIDTH, height);
        else
            Ui_DrawBox(frame, x, y, UI_TILE_WIDTH, height);
    }
}
static void Ui_DrawList(const st_ui_model *model, uint8_t frame[1024])
{
    unsigned y = ST_OLED_ROW_HEIGHT;
    if (model->title)
    {
        Ui_DrawText(frame, model->title, UI_TEXT_INSET, y, UI_LIST_RIGHT);
        y += ST_OLED_ROW_HEIGHT;
    }
    for (unsigned row = 0; row < ST_UI_LIST_ROWS && y < ST_OLED_HEIGHT &&
                           model->first_item + row < model->item_count; row++, y += ST_OLED_ROW_HEIGHT)
    {
        Ui_DrawText(frame, model->rows[row], UI_TEXT_INSET, y, UI_LIST_RIGHT);
        if (model->inverse && model->inverse_row == row)
            Ui_InvertRect(frame, 0, y + 1u, UI_LIST_RIGHT, ST_OLED_ROW_HEIGHT - 1u);
    }
    if (model->item_count > ST_UI_LIST_ROWS)
    {
        const unsigned track = ST_OLED_HEIGHT - ST_OLED_ROW_HEIGHT;
        unsigned thumb = track * ST_UI_LIST_ROWS / model->item_count;
        unsigned start = ST_OLED_ROW_HEIGHT +
                         (track - thumb) * model->first_item / (model->item_count - ST_UI_LIST_ROWS);
        for (unsigned row = start; row < start + thumb; row++)
            Ui_SetPixel(frame, ST_OLED_WIDTH - 1u, row);
    }
}
static void Ui_DrawLegacyRows(const st_ui_model *model, uint8_t frame[1024])
{
    for (unsigned row = 0; row < ST_OLED_ROWS; row++)
        Ui_DrawText(frame, model->rows[row], 0, row * ST_OLED_ROW_HEIGHT, ST_OLED_WIDTH);
    if (model->inverse && model->inverse_row < ST_OLED_ROWS)
    {
        unsigned start = model->inverse_digit ? (unsigned)model->inverse_column * 6u : 0;
        unsigned end = model->inverse_digit ? start + 6u : ST_OLED_WIDTH;
        if (end > ST_OLED_WIDTH)
            end = ST_OLED_WIDTH;
        if (start < end)
            Ui_InvertRect(frame, start, (unsigned)model->inverse_row * ST_OLED_ROW_HEIGHT,
                           end - start, ST_OLED_ROW_HEIGHT);
    }
}
void st_ui_raster(const st_ui_model *model, uint8_t frame[1024])
{
    memset(frame, 0, 1024);
    if (model->layout == ST_UI_LAYOUT_ROWS)
    {
        Ui_DrawLegacyRows(model, frame);
        return;
    }
    Ui_DrawTopBar(model, frame);
    if (model->layout == ST_UI_LAYOUT_HOME)
        Ui_DrawTiles(model, frame, UI_HOME_TILE_Y, UI_HOME_TILE_HEIGHT, UI_HOME_ROW_PITCH);
    else if (model->layout == ST_UI_LAYOUT_TASK)
    {
        unsigned width = 0;
        (void)Ui_ValidateText(model->task_state, &width);
        unsigned state_x = width <= ST_OLED_WIDTH / 2u - UI_TEXT_INSET
                               ? ST_OLED_WIDTH - width - UI_TEXT_INSET
                               : ST_OLED_WIDTH / 2u;
        Ui_DrawText(frame, model->title, UI_TEXT_INSET, ST_OLED_ROW_HEIGHT, state_x);
        Ui_DrawText(frame, model->task_state, state_x, ST_OLED_ROW_HEIGHT, ST_OLED_WIDTH);
        Ui_DrawTiles(model, frame, ST_OLED_ROW_HEIGHT * 2u, ST_OLED_ROW_HEIGHT,
                      ST_OLED_ROW_HEIGHT);
    }
    else
        Ui_DrawList(model, frame);
}
