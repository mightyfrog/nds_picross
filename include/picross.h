#ifndef PICROSS_H
#define PICROSS_H

#include <stdint.h>
#include <stdbool.h>
#include "puzzles_data.h"
#include "save.h"

#define MAX_BOARD  15
#define MAX_CLUES  8

typedef enum {
    CELL_EMPTY = 0,
    CELL_FILLED = 1,
    CELL_X = 2,
    CELL_MAYBE = 3,
    CELL_MISTAKE_X = 4
} CellState;

typedef enum {
    TOOL_FILL = 0,
    TOOL_X = 1,
    TOOL_MAYBE = 2
} ToolMode;

typedef enum {
    ACT_NONE = 0,
    ACT_FILLED,
    ACT_MARKED_X,
    ACT_MARKED_MAYBE,
    ACT_ERASED,
    ACT_MISTAKE,
    ACT_LINE_COMPLETED,
    ACT_PUZZLE_CLEARED
} CellActionResult;

typedef struct {
    int count;
    uint8_t nums[MAX_CLUES];
    bool done[MAX_CLUES];   // Individual clue gray-out state
    bool line_done;         // Whole row/col matches clues completely
} ClueLine;

typedef struct {
    int puzzle_idx;
    const PuzzleData* puzzle;
    int size;

    uint8_t board[MAX_BOARD][MAX_BOARD]; // CellState
    ClueLine row_clues[MAX_BOARD];
    ClueLine col_clues[MAX_BOARD];

    int cursor_r;
    int cursor_c;
    ToolMode tool;

    // 15x15 zoom window (10x10 visible cells)
    bool zoomed;
    int view_r;
    int view_c;

    // Timer & penalty
    uint32_t frame_ticks;     // 60 ticks = 1 sec
    uint32_t penalty_sec;     // Accumulated penalty seconds
    int mistakes;
    int hints_used;
    int penalty_popup_timer;  // Frames remaining to show "+X:00" popup
    int last_penalty_min;     // Last penalty minutes added (2, 4, 8)
    int mistake_flash_r;
    int mistake_flash_c;
    int mistake_flash_timer;

    bool cleared;
    bool new_record;
    uint16_t final_time_sec;
} PicrossGame;

void picross_start(PicrossGame* g, int puzzle_idx);
void picross_recompute_clue_states(PicrossGame* g);
uint32_t picross_elapsed_sec(const PicrossGame* g);

// Apply an action to cell (r, c)
// intent: 0 = erase, 1 = fill, 2 = x, 3 = maybe
CellActionResult picross_apply_cell(PicrossGame* g, int r, int c, int intent, RuleMode rule);

// Roulette hint: reveal one incomplete row or column completely
bool picross_use_roulette_hint(PicrossGame* g);

// Ensure cursor is visible in 15x15 zoomed window
void picross_sync_zoom_to_cursor(PicrossGame* g);

#endif // PICROSS_H
