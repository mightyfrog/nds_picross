#include "picross.h"
#include <string.h>
#include <stdlib.h>

static void extract_clues(const uint8_t* line, int len, ClueLine* out) {
    out->count = 0;
    int run = 0;
    for (int i = 0; i < len; i++) {
        if (line[i]) {
            run++;
        } else if (run > 0) {
            if (out->count < MAX_CLUES) out->nums[out->count++] = (uint8_t)run;
            run = 0;
        }
    }
    if (run > 0 && out->count < MAX_CLUES) {
        out->nums[out->count++] = (uint8_t)run;
    }
    if (out->count == 0) {
        out->nums[0] = 0;
        out->count = 1;
    }
    for (int i = 0; i < MAX_CLUES; i++) out->done[i] = false;
    out->line_done = false;
}

static bool is_blocker(uint8_t cell) {
    return (cell == CELL_X || cell == CELL_MISTAKE_X);
}

// Evaluate which clues in a line are satisfied (Picross DS / e style auto gray-out)
static void update_clue_line_state(const uint8_t* player_line, int len, ClueLine* cl) {
    for (int i = 0; i < MAX_CLUES; i++) cl->done[i] = false;
    cl->line_done = false;

    // Extract player's filled runs
    uint8_t pruns[MAX_CLUES];
    int pcnt = 0;
    int run = 0;
    for (int i = 0; i < len; i++) {
        if (player_line[i] == CELL_FILLED) {
            run++;
        } else if (run > 0) {
            if (pcnt < MAX_CLUES) pruns[pcnt++] = (uint8_t)run;
            run = 0;
        }
    }
    if (run > 0 && pcnt < MAX_CLUES) pruns[pcnt++] = (uint8_t)run;

    // Special case: clue is [0]
    if (cl->count == 1 && cl->nums[0] == 0) {
        if (pcnt == 0) {
            // Check if all marked X or just count as done if no fills
            bool all_x = true;
            for (int i = 0; i < len; i++) {
                if (!is_blocker(player_line[i])) { all_x = false; break; }
            }
            if (all_x) {
                cl->done[0] = true;
                cl->line_done = true;
            }
        }
        return;
    }

    // Exact match of all runs -> entire line is done!
    if (pcnt == cl->count) {
        bool match = true;
        for (int i = 0; i < cl->count; i++) {
            if (pruns[i] != cl->nums[i]) { match = false; break; }
        }
        if (match) {
            for (int i = 0; i < cl->count; i++) cl->done[i] = true;
            cl->line_done = true;
            return;
        }
    }

    // Partial prefix match from left (stops at first unblocked empty cell)
    int ci = 0;
    int pos = 0;
    while (pos < len && ci < cl->count) {
        while (pos < len && is_blocker(player_line[pos])) pos++;
        if (pos >= len) break;
        if (player_line[pos] != CELL_FILLED) break;
        int rlen = 0;
        while (pos < len && player_line[pos] == CELL_FILLED) { rlen++; pos++; }
        bool bounded_right = (pos >= len || is_blocker(player_line[pos]));
        if (bounded_right && rlen == cl->nums[ci]) {
            cl->done[ci] = true;
            ci++;
        } else {
            break;
        }
    }

    // Partial suffix match from right
    int ri = cl->count - 1;
    pos = len - 1;
    while (pos >= 0 && ri >= ci) {
        while (pos >= 0 && is_blocker(player_line[pos])) pos--;
        if (pos < 0) break;
        if (player_line[pos] != CELL_FILLED) break;
        int rlen = 0;
        while (pos >= 0 && player_line[pos] == CELL_FILLED) { rlen++; pos--; }
        bool bounded_left = (pos < 0 || is_blocker(player_line[pos]));
        if (bounded_left && rlen == cl->nums[ri]) {
            cl->done[ri] = true;
            ri--;
        } else {
            break;
        }
    }
}

void picross_recompute_clue_states(PicrossGame* g) {
    uint8_t line[MAX_BOARD];
    for (int r = 0; r < g->size; r++) {
        for (int c = 0; c < g->size; c++) line[c] = g->board[r][c];
        update_clue_line_state(line, g->size, &g->row_clues[r]);
    }
    for (int c = 0; c < g->size; c++) {
        for (int r = 0; r < g->size; r++) line[r] = g->board[r][c];
        update_clue_line_state(line, g->size, &g->col_clues[c]);
    }
}

static bool check_puzzle_cleared(const PicrossGame* g) {
    for (int r = 0; r < g->size; r++) {
        for (int c = 0; c < g->size; c++) {
            int sol = puzzle_get_cell(g->puzzle, r, c);
            bool filled = (g->board[r][c] == CELL_FILLED);
            if ((sol != 0) != filled) return false;
        }
    }
    return true;
}

void picross_start(PicrossGame* g, int puzzle_idx) {
    memset(g, 0, sizeof(PicrossGame));
    if (puzzle_idx < 0 || puzzle_idx >= PUZZLE_COUNT_TOTAL) puzzle_idx = 0;
    g->puzzle_idx = puzzle_idx;
    g->puzzle = &g_puzzles[puzzle_idx];
    g->size = g->puzzle->size;
    g->tool = TOOL_FILL;
    g->cursor_r = 0;
    g->cursor_c = 0;
    g->zoomed = false;
    g->view_r = 0;
    g->view_c = 0;
    g->mistake_flash_r = -1;
    g->mistake_flash_c = -1;

    uint8_t line[MAX_BOARD];
    for (int r = 0; r < g->size; r++) {
        for (int c = 0; c < g->size; c++) {
            line[c] = (uint8_t)puzzle_get_cell(g->puzzle, r, c);
        }
        extract_clues(line, g->size, &g->row_clues[r]);
    }
    for (int c = 0; c < g->size; c++) {
        for (int r = 0; r < g->size; r++) {
            line[r] = (uint8_t)puzzle_get_cell(g->puzzle, r, c);
        }
        extract_clues(line, g->size, &g->col_clues[c]);
    }

    // Auto-mark all-zero lines with X if any exist (helpful quality-of-life)
    picross_recompute_clue_states(g);
}

uint32_t picross_elapsed_sec(const PicrossGame* g) {
    uint32_t s = (g->frame_ticks / 60) + g->penalty_sec;
    if (s > 5999) s = 5999; // 99:59 cap
    return s;
}

CellActionResult picross_apply_cell(PicrossGame* g, int r, int c, int intent, RuleMode rule) {
    if (g->cleared) return ACT_NONE;
    if (r < 0 || r >= g->size || c < 0 || c >= g->size) return ACT_NONE;

    uint8_t cur = g->board[r][c];
    bool was_row_done = g->row_clues[r].line_done;
    bool was_col_done = g->col_clues[c].line_done;

    if (intent == 0) {
        // Erase
        if (cur == CELL_EMPTY) return ACT_NONE;
        // In Normal rule, confirmed filled cells and confirmed mistake-X cannot be accidentally erased
        if (rule == RULE_NORMAL && (cur == CELL_FILLED || cur == CELL_MISTAKE_X)) {
            return ACT_NONE;
        }
        g->board[r][c] = CELL_EMPTY;
        picross_recompute_clue_states(g);
        return ACT_ERASED;
    }

    if (intent == 1) {
        // Fill cell
        if (cur == CELL_FILLED || cur == CELL_MISTAKE_X) return ACT_NONE;
        // Protect X-marked cells from accidental fill
        if (cur == CELL_X) return ACT_NONE;

        if (rule == RULE_NORMAL) {
            if (puzzle_get_cell(g->puzzle, r, c) == 0) {
                // Mistake! Mark as red X and add Picross DS progressive time penalty (+2m, +4m, +8m)
                g->board[r][c] = CELL_MISTAKE_X;
                g->mistakes++;
                int pen_min = (g->mistakes == 1) ? 2 : (g->mistakes == 2 ? 4 : 8);
                g->penalty_sec += (uint32_t)(pen_min * 60);
                g->last_penalty_min = pen_min;
                g->penalty_popup_timer = 120; // 2 seconds
                g->mistake_flash_r = r;
                g->mistake_flash_c = c;
                g->mistake_flash_timer = 30;
                picross_recompute_clue_states(g);
                return ACT_MISTAKE;
            }
        }

        g->board[r][c] = CELL_FILLED;
        picross_recompute_clue_states(g);

        if (check_puzzle_cleared(g)) {
            g->cleared = true;
            g->final_time_sec = (uint16_t)picross_elapsed_sec(g);
            return ACT_PUZZLE_CLEARED;
        }

        if ((!was_row_done && g->row_clues[r].line_done) ||
            (!was_col_done && g->col_clues[c].line_done)) {
            return ACT_LINE_COMPLETED;
        }
        return ACT_FILLED;
    }

    if (intent == 2) {
        // Mark X
        if (cur == CELL_FILLED || cur == CELL_X || cur == CELL_MISTAKE_X) return ACT_NONE;
        g->board[r][c] = CELL_X;
        picross_recompute_clue_states(g);
        return ACT_MARKED_X;
    }

    if (intent == 3) {
        // Mark maybe dot (temporary memo, no penalty)
        if (cur == CELL_FILLED || cur == CELL_MISTAKE_X || cur == CELL_MAYBE) return ACT_NONE;
        g->board[r][c] = CELL_MAYBE;
        return ACT_MARKED_MAYBE;
    }

    return ACT_NONE;
}

bool picross_use_roulette_hint(PicrossGame* g) {
    if (g->cleared) return false;

    // Collect all rows and columns that still have at least one unrevealed solution cell
    int cands[MAX_BOARD * 2];
    int cand_count = 0;

    for (int r = 0; r < g->size; r++) {
        bool incomplete = false;
        for (int c = 0; c < g->size; c++) {
            int sol = puzzle_get_cell(g->puzzle, r, c);
            if ((sol && g->board[r][c] != CELL_FILLED) || (!sol && g->board[r][c] == CELL_FILLED)) {
                incomplete = true;
                break;
            }
        }
        if (incomplete) cands[cand_count++] = r; // 0..size-1 = row
    }
    for (int c = 0; c < g->size; c++) {
        bool incomplete = false;
        for (int r = 0; r < g->size; r++) {
            int sol = puzzle_get_cell(g->puzzle, r, c);
            if ((sol && g->board[r][c] != CELL_FILLED) || (!sol && g->board[r][c] == CELL_FILLED)) {
                incomplete = true;
                break;
            }
        }
        if (incomplete) cands[cand_count++] = MAX_BOARD + c; // MAX_BOARD.. = col
    }

    if (cand_count == 0) return false;

    int pick = cands[rand() % cand_count];
    if (pick < MAX_BOARD) {
        int r = pick;
        for (int c = 0; c < g->size; c++) {
            g->board[r][c] = puzzle_get_cell(g->puzzle, r, c) ? CELL_FILLED : CELL_X;
        }
    } else {
        int c = pick - MAX_BOARD;
        for (int r = 0; r < g->size; r++) {
            g->board[r][c] = puzzle_get_cell(g->puzzle, r, c) ? CELL_FILLED : CELL_X;
        }
    }

    g->hints_used++;
    picross_recompute_clue_states(g);
    if (check_puzzle_cleared(g)) {
        g->cleared = true;
        g->final_time_sec = (uint16_t)picross_elapsed_sec(g);
    }
    return true;
}

void picross_sync_zoom_to_cursor(PicrossGame* g) {
    if (!g->zoomed || g->size <= 10) {
        g->view_r = 0;
        g->view_c = 0;
        return;
    }
    const int win = 10;
    if (g->cursor_r < g->view_r) g->view_r = g->cursor_r;
    if (g->cursor_r >= g->view_r + win) g->view_r = g->cursor_r - win + 1;
    if (g->cursor_c < g->view_c) g->view_c = g->cursor_c;
    if (g->cursor_c >= g->view_c + win) g->view_c = g->cursor_c - win + 1;
    if (g->view_r < 0) g->view_r = 0;
    if (g->view_c < 0) g->view_c = 0;
    if (g->view_r > g->size - win) g->view_r = g->size - win;
    if (g->view_c > g->size - win) g->view_c = g->size - win;
}
