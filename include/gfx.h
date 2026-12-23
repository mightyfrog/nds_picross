#ifndef GFX_H
#define GFX_H

#include <nds.h>
#include <stdint.h>
#include <stdbool.h>
#include "puzzles_data.h"

#define SCREEN_W 256
#define SCREEN_H 192

typedef enum {
    SCREEN_TOP = 0,
    SCREEN_BOTTOM = 1
} ScreenId;

// Helper to build RGB555 with alpha bit set (for libnds 16-bit BMP mode)
#define COL15(r, g, b) ((uint16_t)(RGB15((r), (g), (b)) | BIT(15)))
#define COL8(r, g, b)  COL15((r) >> 3, (g) >> 3, (b) >> 3)

// Picross DS inspired warm, clean color palette
#define C_BG_MAIN      COL8(244, 246, 250)
#define C_BG_WARM      COL8(248, 244, 232)
#define C_BG_HEADER    COL8(52, 92, 148)
#define C_BG_HEADER2   COL8(72, 118, 178)
#define C_PANEL_BG     COL8(255, 255, 255)
#define C_PANEL_BORDER COL8(168, 184, 206)
#define C_PANEL_SHADOW COL8(206, 214, 226)

#define C_TEXT_DARK    COL8(36, 46, 64)
#define C_TEXT_MUTED   COL8(120, 134, 154)
#define C_TEXT_WHITE   COL8(255, 255, 255)
#define C_TEXT_GOLD    COL8(216, 148, 20)

#define C_ACCENT_BLUE  COL8(46, 112, 204)
#define C_ACCENT_CYAN  COL8(44, 168, 198)
#define C_ACCENT_GREEN COL8(56, 164, 88)
#define C_ACCENT_ORG   COL8(232, 132, 36)
#define C_ACCENT_RED   COL8(216, 62, 68)
#define C_ACCENT_PINK  COL8(224, 96, 148)

// Board colors
#define C_CELL_EMPTY     COL8(252, 253, 255)
#define C_CELL_HILIGHT   COL8(224, 240, 255)
#define C_CELL_FILL      COL8(44, 72, 116)
#define C_CELL_FILL_HI   COL8(78, 114, 166)
#define C_CELL_FILL_SH   COL8(26, 46, 80)
#define C_CELL_MAYBE     COL8(146, 178, 214)
#define C_GRID_THIN      COL8(186, 200, 218)
#define C_GRID_MAJOR     COL8(58, 86, 128)
#define C_CLUE_BG        COL8(232, 238, 247)
#define C_CLUE_BG_HI     COL8(204, 226, 252)
#define C_CLUE_ACTIVE    COL8(34, 48, 74)
#define C_CLUE_DONE      COL8(168, 180, 198)
#define C_X_MARK         COL8(102, 126, 162)
#define C_X_MISTAKE      COL8(220, 54, 62)
#define C_CURSOR_BORDER  COL8(242, 140, 24)

extern const uint16_t g_clear_palette[16];

void gfx_init(void);
uint16_t* gfx_buffer(ScreenId scr);
void gfx_present(bool top_dirty, bool bottom_dirty);

void gfx_clear(ScreenId scr, uint16_t color);
void gfx_pixel(ScreenId scr, int x, int y, uint16_t color);
void gfx_hline(ScreenId scr, int x, int y, int w, uint16_t color);
void gfx_vline(ScreenId scr, int x, int y, int h, uint16_t color);
void gfx_rect(ScreenId scr, int x, int y, int w, int h, uint16_t color);
void gfx_rect_outline(ScreenId scr, int x, int y, int w, int h, uint16_t color);
void gfx_round_rect(ScreenId scr, int x, int y, int w, int h, uint16_t fill, uint16_t border);
void gfx_panel(ScreenId scr, int x, int y, int w, int h, uint16_t fill, uint16_t border);

int  gfx_text_width(const char* utf8);
void gfx_text(ScreenId scr, int x, int y, const char* utf8, uint16_t color);
void gfx_text_shadow(ScreenId scr, int x, int y, const char* utf8, uint16_t color, uint16_t shadow);
void gfx_text_centered(ScreenId scr, int cx, int y, const char* utf8, uint16_t color);
void gfx_text_right(ScreenId scr, int rx, int y, const char* utf8, uint16_t color);

// Crisp pixel digits for Picross clues (0..15)
void gfx_draw_clue_num(ScreenId scr, int cx, int cy, int num, uint16_t color, bool compact);

// Board cell helpers
void gfx_draw_block_cell(ScreenId scr, int x, int y, int size, uint16_t main_c, uint16_t hi_c, uint16_t sh_c);
void gfx_draw_x_mark(ScreenId scr, int x, int y, int size, uint16_t color);

// Icons
void gfx_draw_icon_stylus(ScreenId scr, int x, int y, uint16_t col);
void gfx_draw_icon_dpad(ScreenId scr, int x, int y, uint16_t col);
void gfx_draw_icon_zoom(ScreenId scr, int x, int y, bool zoomed, uint16_t col);
void gfx_draw_icon_star(ScreenId scr, int x, int y, uint16_t col);

// Puzzle preview / reveal art
// player_cells: optional 15x15 array of player cell states (1=filled); if NULL, renders solution
void gfx_draw_puzzle_art(ScreenId scr, const PuzzleData* p, const uint8_t player_cells[15][15],
                         int x, int y, int cell_px, bool show_color_solution);

#endif // GFX_H
