#include "gfx.h"
#include "jp_font.h"
#include <string.h>

static uint16_t s_fb_top[SCREEN_W * SCREEN_H] __attribute__((aligned(32)));
static uint16_t s_fb_bot[SCREEN_W * SCREEN_H] __attribute__((aligned(32)));
static uint16_t* s_vram_top = NULL;
static uint16_t* s_vram_bot = NULL;

// 16-color reveal illustration palette (matches COLOR_MAP in build_puzzles.mjs)
const uint16_t g_clear_palette[16] = {
    COL8(248, 246, 238), // 0: '.' cream background
    COL8(36,  40,  48),  // 1: '#' charcoal/black
    COL8(224, 58,  58),  // 2: 'R' red
    COL8(242, 134, 38),  // 3: 'O' orange
    COL8(246, 208, 42),  // 4: 'Y' yellow
    COL8(54,  156, 72),  // 5: 'G' green
    COL8(134, 206, 86),  // 6: 'L' light green
    COL8(48,  104, 198), // 7: 'B' blue
    COL8(78,  194, 232), // 8: 'C' cyan
    COL8(242, 136, 178), // 9: 'P' pink
    COL8(148, 86,  196), // 10: 'M' purple
    COL8(255, 255, 255), // 11: 'W' white
    COL8(148, 88,  48),  // 12: 'K' brown
    COL8(226, 186, 128), // 13: 'T' tan/beige
    COL8(142, 152, 168), // 14: 'S' gray/silver
    COL8(68,  48,  44),  // 15: 'D' dark brown
};

void gfx_init(void) {
    videoSetMode(MODE_5_2D);
    videoSetModeSub(MODE_5_2D);

    vramSetBankA(VRAM_A_MAIN_BG);
    vramSetBankC(VRAM_C_SUB_BG);

    int bg_main = bgInit(3, BgType_Bmp16, BgSize_B16_256x256, 0, 0);
    int bg_sub  = bgInitSub(3, BgType_Bmp16, BgSize_B16_256x256, 0, 0);

    s_vram_top = bgGetGfxPtr(bg_main);
    s_vram_bot = bgGetGfxPtr(bg_sub);

    // Ensure top screen is Main Engine and bottom (touch) screen is Sub Engine
    lcdMainOnTop();

    gfx_clear(SCREEN_TOP, C_BG_MAIN);
    gfx_clear(SCREEN_BOTTOM, C_BG_MAIN);
    gfx_present(true, true);
}

uint16_t* gfx_buffer(ScreenId scr) {
    return (scr == SCREEN_TOP) ? s_fb_top : s_fb_bot;
}

void gfx_present(bool top_dirty, bool bottom_dirty) {
    if (top_dirty && s_vram_top) {
        DC_FlushRange(s_fb_top, sizeof(s_fb_top));
        dmaCopy(s_fb_top, s_vram_top, sizeof(s_fb_top));
    }
    if (bottom_dirty && s_vram_bot) {
        DC_FlushRange(s_fb_bot, sizeof(s_fb_bot));
        dmaCopy(s_fb_bot, s_vram_bot, sizeof(s_fb_bot));
    }
}

void gfx_clear(ScreenId scr, uint16_t color) {
    uint16_t* fb = gfx_buffer(scr);
    uint32_t pair = ((uint32_t)color << 16) | color;
    uint32_t* p32 = (uint32_t*)fb;
    int count = (SCREEN_W * SCREEN_H) / 2;
    for (int i = 0; i < count; i++) {
        p32[i] = pair;
    }
}

void gfx_pixel(ScreenId scr, int x, int y, uint16_t color) {
    if ((unsigned)x >= SCREEN_W || (unsigned)y >= SCREEN_H) return;
    gfx_buffer(scr)[y * SCREEN_W + x] = color;
}

void gfx_hline(ScreenId scr, int x, int y, int w, uint16_t color) {
    if ((unsigned)y >= SCREEN_H || w <= 0) return;
    if (x < 0) { w += x; x = 0; }
    if (x + w > SCREEN_W) w = SCREEN_W - x;
    if (w <= 0) return;
    uint16_t* row = gfx_buffer(scr) + y * SCREEN_W + x;
    for (int i = 0; i < w; i++) row[i] = color;
}

void gfx_vline(ScreenId scr, int x, int y, int h, uint16_t color) {
    if ((unsigned)x >= SCREEN_W || h <= 0) return;
    if (y < 0) { h += y; y = 0; }
    if (y + h > SCREEN_H) h = SCREEN_H - y;
    if (h <= 0) return;
    uint16_t* p = gfx_buffer(scr) + y * SCREEN_W + x;
    for (int i = 0; i < h; i++) {
        *p = color;
        p += SCREEN_W;
    }
}

void gfx_rect(ScreenId scr, int x, int y, int w, int h, uint16_t color) {
    if (w <= 0 || h <= 0) return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > SCREEN_W) w = SCREEN_W - x;
    if (y + h > SCREEN_H) h = SCREEN_H - y;
    if (w <= 0 || h <= 0) return;

    uint16_t* fb = gfx_buffer(scr);
    for (int j = 0; j < h; j++) {
        uint16_t* row = fb + (y + j) * SCREEN_W + x;
        for (int i = 0; i < w; i++) row[i] = color;
    }
}

void gfx_rect_outline(ScreenId scr, int x, int y, int w, int h, uint16_t color) {
    if (w <= 0 || h <= 0) return;
    gfx_hline(scr, x, y, w, color);
    gfx_hline(scr, x, y + h - 1, w, color);
    gfx_vline(scr, x, y, h, color);
    gfx_vline(scr, x + w - 1, y, h, color);
}

void gfx_round_rect(ScreenId scr, int x, int y, int w, int h, uint16_t fill, uint16_t border) {
    if (w < 4 || h < 4) {
        gfx_rect(scr, x, y, w, h, fill);
        return;
    }
    gfx_rect(scr, x + 1, y + 1, w - 2, h - 2, fill);
    gfx_hline(scr, x + 2, y, w - 4, border);
    gfx_hline(scr, x + 2, y + h - 1, w - 4, border);
    gfx_vline(scr, x, y + 2, h - 4, border);
    gfx_vline(scr, x + w - 1, y + 2, h - 4, border);
    gfx_pixel(scr, x + 1, y + 1, border);
    gfx_pixel(scr, x + w - 2, y + 1, border);
    gfx_pixel(scr, x + 1, y + h - 2, border);
    gfx_pixel(scr, x + w - 2, y + h - 2, border);
}

void gfx_panel(ScreenId scr, int x, int y, int w, int h, uint16_t fill, uint16_t border) {
    // Subtle drop shadow
    gfx_hline(scr, x + 2, y + h, w - 2, C_PANEL_SHADOW);
    gfx_vline(scr, x + w, y + 2, h - 2, C_PANEL_SHADOW);
    gfx_round_rect(scr, x, y, w, h, fill, border);
}

// Decode one UTF-8 character and advance pointer
static uint16_t utf8_next(const char** p) {
    const unsigned char* s = (const unsigned char*)(*p);
    if (!*s) return 0;
    if (s[0] < 0x80) {
        *p += 1;
        return s[0];
    } else if ((s[0] & 0xE0) == 0xC0 && s[1]) {
        uint16_t cp = ((s[0] & 0x1F) << 6) | (s[1] & 0x3F);
        *p += 2;
        return cp;
    } else if ((s[0] & 0xF0) == 0xE0 && s[1] && s[2]) {
        uint16_t cp = ((s[0] & 0x0F) << 12) | ((s[1] & 0x3F) << 6) | (s[2] & 0x3F);
        *p += 3;
        return cp;
    } else {
        *p += 1;
        return '?';
    }
}

int gfx_text_width(const char* utf8) {
    int w = 0;
    const char* p = utf8;
    while (*p) {
        uint16_t cp = utf8_next(&p);
        const JpGlyph* g = jp_font_find(cp);
        if (g) w += g->advance;
        else w += (cp < 0x80 ? 6 : 12);
    }
    return w;
}

void gfx_text(ScreenId scr, int x, int y, const char* utf8, uint16_t color) {
    uint16_t* fb = gfx_buffer(scr);
    const char* p = utf8;
    int cx = x;
    while (*p) {
        uint16_t cp = utf8_next(&p);
        const JpGlyph* g = jp_font_find(cp);
        if (!g) {
            cx += (cp < 0x80 ? 6 : 12);
            continue;
        }
        int gw = g->advance;
        for (int row = 0; row < 12; row++) {
            int py = y + row;
            if ((unsigned)py >= SCREEN_H) continue;
            uint16_t bits = g->rows[row];
            if (!bits) continue;
            uint16_t* dst = fb + py * SCREEN_W;
            for (int col = 0; col < gw; col++) {
                if (bits & (1 << (11 - col))) {
                    int px = cx + col;
                    if ((unsigned)px < SCREEN_W) {
                        dst[px] = color;
                    }
                }
            }
        }
        cx += gw;
    }
}

void gfx_text_shadow(ScreenId scr, int x, int y, const char* utf8, uint16_t color, uint16_t shadow) {
    gfx_text(scr, x + 1, y + 1, utf8, shadow);
    gfx_text(scr, x, y, utf8, color);
}

void gfx_text_centered(ScreenId scr, int cx, int y, const char* utf8, uint16_t color) {
    int w = gfx_text_width(utf8);
    gfx_text(scr, cx - w / 2, y, utf8, color);
}

void gfx_text_right(ScreenId scr, int rx, int y, const char* utf8, uint16_t color) {
    int w = gfx_text_width(utf8);
    gfx_text(scr, rx - w, y, utf8, color);
}

// Crisp 4x6 pixel digits for clues (0..9)
static const uint8_t s_digit4x6[10][6] = {
    { 0x6, 0x9, 0x9, 0x9, 0x9, 0x6 }, // 0
    { 0x2, 0x6, 0x2, 0x2, 0x2, 0x7 }, // 1
    { 0x6, 0x9, 0x1, 0x6, 0x8, 0xF }, // 2
    { 0xE, 0x1, 0x6, 0x1, 0x9, 0x6 }, // 3
    { 0x2, 0x6, 0xA, 0xF, 0x2, 0x2 }, // 4
    { 0xF, 0x8, 0xE, 0x1, 0x9, 0x6 }, // 5
    { 0x6, 0x8, 0xE, 0x9, 0x9, 0x6 }, // 6
    { 0xF, 0x1, 0x2, 0x4, 0x4, 0x4 }, // 7
    { 0x6, 0x9, 0x6, 0x9, 0x9, 0x6 }, // 8
    { 0x6, 0x9, 0x7, 0x1, 0x9, 0x6 }, // 9
};

// Crisp 5x7 pixel digits for larger clues (0..9)
static const uint8_t s_digit5x7[10][7] = {
    { 0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E }, // 0
    { 0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E }, // 1
    { 0x0E, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1F }, // 2
    { 0x1E, 0x01, 0x01, 0x0E, 0x01, 0x11, 0x0E }, // 3
    { 0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02 }, // 4
    { 0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E }, // 5
    { 0x0E, 0x10, 0x1E, 0x11, 0x11, 0x11, 0x0E }, // 6
    { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 }, // 7
    { 0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E }, // 8
    { 0x0E, 0x11, 0x11, 0x0F, 0x01, 0x11, 0x0E }, // 9
};

// Narrow '1' (2x6) for compact 2-digit numbers (10..15) so they fit in 7px width
static const uint8_t s_narrow_one6[6] = { 0x1, 0x3, 0x1, 0x1, 0x1, 0x1 };
static const uint8_t s_narrow_one7[7] = { 0x1, 0x3, 0x1, 0x1, 0x1, 0x1, 0x3 };

static void draw_digit4x6(ScreenId scr, int x, int y, int d, uint16_t col) {
    if (d < 0 || d > 9) return;
    for (int r = 0; r < 6; r++) {
        uint8_t bits = s_digit4x6[d][r];
        for (int c = 0; c < 4; c++) {
            if (bits & (1 << (3 - c))) gfx_pixel(scr, x + c, y + r, col);
        }
    }
}

static void draw_digit5x7(ScreenId scr, int x, int y, int d, uint16_t col) {
    if (d < 0 || d > 9) return;
    for (int r = 0; r < 7; r++) {
        uint8_t bits = s_digit5x7[d][r];
        for (int c = 0; c < 5; c++) {
            if (bits & (1 << (4 - c))) gfx_pixel(scr, x + c, y + r, col);
        }
    }
}

void gfx_draw_clue_num(ScreenId scr, int cx, int cy, int num, uint16_t color, bool compact) {
    if (num < 0 || num > 19) return;
    if (compact) {
        int y = cy - 3;
        if (num < 10) {
            draw_digit4x6(scr, cx - 2, y, num, color);
        } else {
            // Total width: 2 + 1 + 4 = 7px (fits cleanly inside 9px 15x15 cells!)
            int x0 = cx - 3;
            for (int r = 0; r < 6; r++) {
                uint8_t bits = s_narrow_one6[r];
                if (bits & 2) gfx_pixel(scr, x0, y + r, color);
                if (bits & 1) gfx_pixel(scr, x0 + 1, y + r, color);
            }
            draw_digit4x6(scr, x0 + 3, y, num % 10, color);
        }
    } else {
        int y = cy - 3;
        if (num < 10) {
            draw_digit5x7(scr, cx - 2, y, num, color);
        } else {
            // Total width: 2 + 1 + 5 = 8px (fits cleanly inside 13px cells!)
            int x0 = cx - 4;
            for (int r = 0; r < 7; r++) {
                uint8_t bits = s_narrow_one7[r];
                if (bits & 2) gfx_pixel(scr, x0, y + r, color);
                if (bits & 1) gfx_pixel(scr, x0 + 1, y + r, color);
            }
            draw_digit5x7(scr, x0 + 3, y, num % 10, color);
        }
    }
}

void gfx_draw_block_cell(ScreenId scr, int x, int y, int size, uint16_t main_c, uint16_t hi_c, uint16_t sh_c) {
    if (size <= 4) {
        gfx_rect(scr, x, y, size, size, main_c);
        return;
    }
    gfx_rect(scr, x + 1, y + 1, size - 2, size - 2, main_c);
    gfx_hline(scr, x + 1, y + 1, size - 2, hi_c);
    gfx_vline(scr, x + 1, y + 1, size - 2, hi_c);
    gfx_hline(scr, x + 1, y + size - 2, size - 2, sh_c);
    gfx_vline(scr, x + size - 2, y + 1, size - 2, sh_c);
}

void gfx_draw_x_mark(ScreenId scr, int x, int y, int size, uint16_t color) {
    int pad = (size >= 14) ? 4 : (size >= 10 ? 3 : 2);
    int len = size - pad * 2;
    if (len < 3) { pad = 1; len = size - 2; }
    for (int i = 0; i < len; i++) {
        gfx_pixel(scr, x + pad + i, y + pad + i, color);
        gfx_pixel(scr, x + pad + len - 1 - i, y + pad + i, color);
        if (size >= 16 && i + 1 < len) {
            gfx_pixel(scr, x + pad + i + 1, y + pad + i, color);
            gfx_pixel(scr, x + pad + len - 2 - i, y + pad + i, color);
        }
    }
}

void gfx_draw_icon_stylus(ScreenId scr, int x, int y, uint16_t col) {
    // Diagonal stylus pen icon (16x16)
    for (int i = 0; i < 11; i++) {
        gfx_rect(scr, x + 3 + i, y + 11 - i, 3, 3, col);
    }
    // Tip
    gfx_pixel(scr, x + 2, y + 13, col);
    gfx_pixel(scr, x + 1, y + 14, col);
    gfx_pixel(scr, x + 2, y + 14, col);
}

void gfx_draw_icon_dpad(ScreenId scr, int x, int y, uint16_t col) {
    // Classic D-Pad icon (16x16)
    gfx_rect(scr, x + 5, y + 1, 6, 14, col);
    gfx_rect(scr, x + 1, y + 5, 14, 6, col);
    gfx_rect(scr, x + 6, y + 6, 4, 4, C_PANEL_BG);
}

void gfx_draw_icon_zoom(ScreenId scr, int x, int y, bool zoomed, uint16_t col) {
    // Magnifying glass (14x14)
    gfx_rect_outline(scr, x + 2, y + 2, 8, 8, col);
    gfx_hline(scr, x + 4, y + 5, 4, col);
    if (!zoomed) {
        gfx_vline(scr, x + 5, y + 4, 4, col); // '+'
    }
    gfx_pixel(scr, x + 10, y + 10, col);
    gfx_pixel(scr, x + 11, y + 11, col);
    gfx_pixel(scr, x + 12, y + 12, col);
    gfx_pixel(scr, x + 11, y + 10, col);
    gfx_pixel(scr, x + 12, y + 11, col);
}

void gfx_draw_icon_star(ScreenId scr, int x, int y, uint16_t col) {
    static const uint8_t star7[7] = {
        0x08, 0x08, 0x7F, 0x3E, 0x1C, 0x36, 0x63
    };
    for (int r = 0; r < 7; r++) {
        for (int c = 0; c < 7; c++) {
            if (star7[r] & (1 << (6 - c))) {
                gfx_pixel(scr, x + c, y + r, col);
            }
        }
    }
}

void gfx_draw_puzzle_art(ScreenId scr, const PuzzleData* p, const uint8_t player_cells[15][15],
                         int x, int y, int cell_px, bool show_color_solution) {
    int n = p->size;
    int total = n * cell_px;
    gfx_rect(scr, x - 2, y - 2, total + 4, total + 4, C_PANEL_BORDER);
    gfx_rect(scr, x - 1, y - 1, total + 2, total + 2, g_clear_palette[0]);

    for (int r = 0; r < n; r++) {
        for (int c = 0; c < n; c++) {
            int px = x + c * cell_px;
            int py = y + r * cell_px;
            if (show_color_solution) {
                uint8_t ci = puzzle_get_color(p, r, c);
                gfx_rect(scr, px, py, cell_px, cell_px, g_clear_palette[ci]);
            } else {
                bool filled = player_cells ? (player_cells[r][c] == 1) : (puzzle_get_cell(p, r, c) != 0);
                uint16_t col = filled ? C_CELL_FILL : C_CELL_EMPTY;
                gfx_rect(scr, px, py, cell_px, cell_px, col);
            }
        }
    }
}
