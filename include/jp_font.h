#ifndef JP_FONT_H
#define JP_FONT_H

#include <stdint.h>

typedef struct {
    uint16_t codepoint;
    uint8_t advance;
    uint16_t rows[12]; // 12-bit row mask, bit 11 = leftmost pixel
} JpGlyph;

extern const JpGlyph g_jp_font[];
extern const int g_jp_font_count;

const JpGlyph* jp_font_find(uint16_t cp);

#endif // JP_FONT_H