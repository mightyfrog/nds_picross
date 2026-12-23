#include <nds.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "puzzles_data.h"
#include "gfx.h"
#include "sfx.h"
#include "save.h"
#include "picross.h"

typedef enum {
    STATE_CONTROL_SELECT = 0,
    STATE_TITLE,
    STATE_STAGE_SELECT,
    STATE_PLAYING,
    STATE_PAUSE,
    STATE_SETTINGS,
    STATE_CLEAR
} AppState;

typedef struct {
    int vis;       // Visible cells along one axis (5, 10, or 15)
    int cell;      // Cell size in px (24, 13, or 9)
    int bx, by;    // Top-left pixel of board grid
    int bw, bh;    // Grid width & height in px
    bool compact;  // True for 4x6 compact clue digits
} BoardLayout;

static AppState g_state = STATE_CONTROL_SELECT;
static AppState g_prev_state = STATE_TITLE;
static PicrossGame g_game;

static bool g_top_dirty = true;
static bool g_bot_dirty = true;

// UI selection state
static int g_ctrl_sel = 0;       // 0=Stylus, 1=Button
static int g_title_sel = 0;      // 0=Beginner, 1=Intermediate, 2=Advanced, 3=Settings
static Difficulty g_cur_diff = DIFF_BEGINNER;
static int g_stage_page = 0;     // 0..4 (10 stages per page)
static int g_stage_cursor = 0;   // 0..9 within page
static int g_pause_sel = 0;      // 0..5
static int g_settings_sel = 0;   // 0..3
static int g_clear_sel = 0;      // 0=Next, 1=Stage Select
static int g_reset_confirm = 0;  // 0=normal, 1=confirm reset

static uint32_t g_frame_counter = 0;
static int g_save_toast_timer = 0;

// D-pad auto-repeat state
static uint32_t g_dpad_held_frames = 0;
static uint32_t g_last_dpad_dir = 0;

// Stroke (drag / continuous button paint) state
static bool g_stroke_active = false;
static int  g_stroke_intent = 0; // 0=erase, 1=fill, 2=x, 3=maybe
static int  g_stroke_start_r = -1;
static int  g_stroke_start_c = -1;
static int  g_stroke_last_r = -1;
static int  g_stroke_last_c = -1;
static int  g_stroke_axis = 0;   // 0=free, 1=vertical (col locked), 2=horizontal (row locked)
static bool g_was_touching = false;
static uint32_t g_last_displayed_sec = 0xFFFFFFFF;

static const char* category_name(uint8_t cat) {
    switch (cat) {
        case CAT_ANIMAL: return "動物";
        case CAT_PLANT:  return "植物";
        case CAT_INSECT: return "昆虫";
        case CAT_FISH:   return "魚・水生";
        default:         return "動植物";
    }
}

static uint16_t category_color(uint8_t cat) {
    switch (cat) {
        case CAT_ANIMAL: return C_ACCENT_ORG;
        case CAT_PLANT:  return C_ACCENT_GREEN;
        case CAT_INSECT: return C_ACCENT_PINK;
        case CAT_FISH:   return C_ACCENT_CYAN;
        default:         return C_ACCENT_BLUE;
    }
}

static const char* diff_name(Difficulty d) {
    switch (d) {
        case DIFF_BEGINNER:     return "初級";
        case DIFF_INTERMEDIATE: return "中級";
        case DIFF_ADVANCED:     return "上級";
        default:                return "";
    }
}

static int diff_offset(Difficulty d) {
    if (d == DIFF_BEGINNER) return PUZZLE_OFFSET_BEGINNER;
    if (d == DIFF_INTERMEDIATE) return PUZZLE_OFFSET_INTERMEDIATE;
    return PUZZLE_OFFSET_ADVANCED;
}

static int diff_count(Difficulty d) {
    if (d == DIFF_BEGINNER) return PUZZLE_COUNT_BEGINNER;
    if (d == DIFF_INTERMEDIATE) return PUZZLE_COUNT_INTERMEDIATE;
    return PUZZLE_COUNT_ADVANCED;
}

static int diff_pages(Difficulty d) {
    return (diff_count(d) + 9) / 10;
}

static void format_time(char* buf, size_t sz, uint32_t sec) {
    if (sec > 5999) sec = 5999;
    snprintf(buf, sz, "%02lu:%02lu", (unsigned long)(sec / 60), (unsigned long)(sec % 60));
}

static bool point_in_rect(int px, int py, int x, int y, int w, int h) {
    return (px >= x && px < x + w && py >= y && py < y + h);
}

static BoardLayout get_board_layout(const PicrossGame* g) {
    BoardLayout L;
    if (g->size == 5) {
        L.vis = 5;
        L.cell = 24;
        L.bx = 112;
        L.by = 62;
        L.compact = false;
    } else if (g->size == 10) {
        L.vis = 10;
        L.cell = 13;
        L.bx = 118;
        L.by = 56;
        L.compact = false;
    } else if (g->zoomed) {
        // 15x15 zoomed 10x10 window
        L.vis = 10;
        L.cell = 13;
        L.bx = 108;
        L.by = 52;
        L.compact = true;
    } else {
        // 15x15 full board view
        L.vis = 15;
        L.cell = 9;
        L.bx = 116;
        L.by = 52;
        L.compact = true;
    }
    L.bw = L.vis * L.cell;
    L.bh = L.vis * L.cell;
    return L;
}

static void mark_all_dirty(void) {
    g_top_dirty = true;
    g_bot_dirty = true;
}

static void handle_action_sfx(CellActionResult res) {
    switch (res) {
        case ACT_FILLED:         sfx_play(SFX_FILL); break;
        case ACT_MARKED_X:       sfx_play(SFX_MARK_X); break;
        case ACT_MARKED_MAYBE:   sfx_play(SFX_MARK_X); break;
        case ACT_ERASED:         sfx_play(SFX_ERASE); break;
        case ACT_LINE_COMPLETED: sfx_play(SFX_LINE_DONE); break;
        case ACT_MISTAKE:        sfx_play(SFX_MISTAKE); break;
        case ACT_PUZZLE_CLEARED: sfx_play(SFX_CLEAR); break;
        default: break;
    }
}

static void on_puzzle_cleared(void) {
    int idx = g_game.puzzle_idx;
    uint16_t t = g_game.final_time_sec;
    if (t == 0) t = 1;
    g_game.new_record = (!g_save.cleared[idx] || g_save.best_time_sec[idx] == 0 || t < g_save.best_time_sec[idx]);
    g_save.cleared[idx] = 1;
    if (g_game.new_record) {
        g_save.best_time_sec[idx] = t;
    }
    save_write();
    g_clear_sel = 0;
    g_stroke_active = false;
    g_state = STATE_CLEAR;
    mark_all_dirty();
}

static int compute_stroke_intent(const PicrossGame* g, int r, int c, ToolMode tool, RuleMode rule) {
    uint8_t cur = g->board[r][c];
    if (tool == TOOL_FILL) {
        if (cur == CELL_FILLED) return (rule == RULE_FREE) ? 0 : -1;
        if (cur == CELL_X || cur == CELL_MISTAKE_X) return -1;
        return 1;
    } else if (tool == TOOL_X) {
        if (cur == CELL_X) return 0;
        if (cur == CELL_FILLED || cur == CELL_MISTAKE_X) return -1;
        return 2;
    } else {
        if (cur == CELL_MAYBE) return 0;
        if (cur == CELL_FILLED || cur == CELL_MISTAKE_X) return -1;
        return 3;
    }
}

// Returns D-Pad direction with clean auto-repeat (initial 14 frames, then every 4 frames)
static uint32_t get_dpad_repeat(uint32_t kdown, uint32_t kheld) {
    uint32_t dir_mask = KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT;
    uint32_t down_dir = kdown & dir_mask;
    uint32_t held_dir = kheld & dir_mask;
    if (down_dir) {
        g_last_dpad_dir = down_dir;
        g_dpad_held_frames = 0;
        return down_dir;
    }
    if (held_dir && held_dir == g_last_dpad_dir) {
        g_dpad_held_frames++;
        if (g_dpad_held_frames >= 14 && ((g_dpad_held_frames - 14) % 4) == 0) {
            return held_dir;
        }
    } else {
        g_last_dpad_dir = held_dir;
        g_dpad_held_frames = 0;
    }
    return 0;
}

static void draw_header_bar(ScreenId scr, const char* title, const char* right_text) {
    gfx_rect(scr, 0, 0, SCREEN_W, 24, C_BG_HEADER);
    gfx_hline(scr, 0, 24, SCREEN_W, C_BG_HEADER2);
    gfx_text_shadow(scr, 10, 6, title, C_TEXT_WHITE, COL8(24, 48, 86));
    if (right_text && right_text[0]) {
        gfx_text_right(scr, SCREEN_W - 10, 6, right_text, COL8(216, 232, 255));
    }
}

// =========================================================================
// RENDER: STATE_CONTROL_SELECT (First boot control scheme selection)
// =========================================================================
static void render_control_select(void) {
    // Top screen
    gfx_clear(SCREEN_TOP, C_BG_WARM);
    draw_header_bar(SCREEN_TOP, "ピクロスDS", "動植物コレクション");

    // Decorative mini animal & plant illustrations on top screen
    gfx_draw_puzzle_art(SCREEN_TOP, &g_puzzles[0], NULL, 18, 36, 5, true);  // りんご
    gfx_draw_puzzle_art(SCREEN_TOP, &g_puzzles[2], NULL, 212, 36, 5, true); // さかな

    gfx_panel(SCREEN_TOP, 54, 34, 148, 34, C_PANEL_BG, C_ACCENT_BLUE);
    gfx_text_centered(SCREEN_TOP, 128, 39, "ピクロスDS へようこそ！", C_ACCENT_BLUE);
    gfx_text_centered(SCREEN_TOP, 128, 53, "全110問 動植物・昆虫・魚類", C_TEXT_MUTED);

    gfx_panel(SCREEN_TOP, 14, 78, 228, 96, C_PANEL_BG, C_PANEL_BORDER);
    gfx_text_centered(SCREEN_TOP, 128, 88, "最初にプレイする操作方法を", C_TEXT_DARK);
    gfx_text_centered(SCREEN_TOP, 128, 104, "選んでください", C_ACCENT_BLUE);

    gfx_hline(SCREEN_TOP, 28, 122, 200, C_GRID_THIN);
    gfx_text_centered(SCREEN_TOP, 128, 130, "選んだ設定は自動で保存されます", C_TEXT_DARK);
    gfx_text_centered(SCREEN_TOP, 128, 146, "あとから設定画面やポーズ画面で", C_TEXT_MUTED);
    gfx_text_centered(SCREEN_TOP, 128, 158, "いつでも変更できます", C_TEXT_MUTED);

    // Bottom screen
    gfx_clear(SCREEN_BOTTOM, C_BG_MAIN);
    draw_header_bar(SCREEN_BOTTOM, "操作方法を選択", "タッチ / 十字キー+A");

    // Card 0: Stylus
    bool sel0 = (g_ctrl_sel == 0);
    gfx_panel(SCREEN_BOTTOM, 14, 34, 228, 66,
              sel0 ? COL8(232, 244, 255) : C_PANEL_BG,
              sel0 ? C_ACCENT_BLUE : C_PANEL_BORDER);
    if (sel0) gfx_rect_outline(SCREEN_BOTTOM, 15, 35, 226, 64, C_ACCENT_BLUE);
    gfx_round_rect(SCREEN_BOTTOM, 22, 46, 36, 36, sel0 ? C_ACCENT_BLUE : C_CLUE_BG, C_PANEL_BORDER);
    gfx_draw_icon_stylus(SCREEN_BOTTOM, 32, 56, sel0 ? C_TEXT_WHITE : C_ACCENT_BLUE);
    gfx_text(SCREEN_BOTTOM, 66, 42, "スタイラス操作", sel0 ? C_ACCENT_BLUE : C_TEXT_DARK);
    gfx_text(SCREEN_BOTTOM, 66, 58, "タッチペンで直感的に塗る・×", C_TEXT_DARK);
    gfx_text(SCREEN_BOTTOM, 66, 74, "十字キー上/下でツール併用OK", C_TEXT_MUTED);

    // Card 1: D-Pad + Buttons
    bool sel1 = (g_ctrl_sel == 1);
    gfx_panel(SCREEN_BOTTOM, 14, 110, 228, 66,
              sel1 ? COL8(232, 244, 255) : C_PANEL_BG,
              sel1 ? C_ACCENT_BLUE : C_PANEL_BORDER);
    if (sel1) gfx_rect_outline(SCREEN_BOTTOM, 15, 111, 226, 64, C_ACCENT_BLUE);
    gfx_round_rect(SCREEN_BOTTOM, 22, 122, 36, 36, sel1 ? C_ACCENT_BLUE : C_CLUE_BG, C_PANEL_BORDER);
    gfx_draw_icon_dpad(SCREEN_BOTTOM, 32, 132, sel1 ? C_TEXT_WHITE : C_ACCENT_BLUE);
    gfx_text(SCREEN_BOTTOM, 66, 118, "十字キー＋ボタン操作", sel1 ? C_ACCENT_BLUE : C_TEXT_DARK);
    gfx_text(SCREEN_BOTTOM, 66, 134, "十字キーで移動  A:塗る  B:×", C_TEXT_DARK);
    gfx_text(SCREEN_BOTTOM, 66, 150, "大きな盤面も正確に操作OK", C_TEXT_MUTED);
}

// =========================================================================
// RENDER: STATE_TITLE (Title & Difficulty Selection)
// =========================================================================
static void render_title(void) {
    int c_beg = save_count_cleared(DIFF_BEGINNER);
    int c_mid = save_count_cleared(DIFF_INTERMEDIATE);
    int c_adv = save_count_cleared(DIFF_ADVANCED);
    int c_all = c_beg + c_mid + c_adv;

    // Top screen
    gfx_clear(SCREEN_TOP, C_BG_WARM);
    draw_header_bar(SCREEN_TOP, "ピクロスDS", "動植物・昆虫・魚類");

    // Showcase 4 colorful sprites (Animal, Plant, Insect, Fish)
    gfx_draw_puzzle_art(SCREEN_TOP, &g_puzzles[10], NULL, 16,  34, 3, true); // うさぎ (10x10 -> 30px)
    gfx_draw_puzzle_art(SCREEN_TOP, &g_puzzles[28], NULL, 208, 34, 3, true); // ひまわり
    gfx_draw_puzzle_art(SCREEN_TOP, &g_puzzles[40], NULL, 16,  78, 3, true); // カブトムシ
    gfx_draw_puzzle_art(SCREEN_TOP, &g_puzzles[50], NULL, 208, 78, 3, true); // キンギョ

    // Title emblem center
    gfx_panel(SCREEN_TOP, 56, 34, 144, 74, C_PANEL_BG, C_ACCENT_BLUE);
    gfx_text_centered(SCREEN_TOP, 128, 42, "ピクロスDS", C_ACCENT_BLUE);
    gfx_text_centered(SCREEN_TOP, 128, 58, "動植物コレクション", C_ACCENT_GREEN);
    gfx_hline(SCREEN_TOP, 68, 75, 120, C_GRID_THIN);

    char prog[48];
    snprintf(prog, sizeof(prog), "合計 %d / %d クリア", c_all, PUZZLE_COUNT_TOTAL);
    gfx_text_centered(SCREEN_TOP, 128, 84, prog, C_TEXT_DARK);

    // Status panel at bottom of top screen
    gfx_panel(SCREEN_TOP, 14, 120, 228, 60, C_PANEL_BG, C_PANEL_BORDER);
    char line1[64], line2[64];
    snprintf(line1, sizeof(line1), "操作方法：%s",
             g_save.control_mode == CTRL_STYLUS ? "スタイラス操作" : "十字キー＋ボタン");
    snprintf(line2, sizeof(line2), "ルール：%s",
             g_save.rule_mode == RULE_NORMAL ? "ノーマル（ミス判定あり）" : "フリー（ミス判定なし）");
    gfx_text(SCREEN_TOP, 24, 128, line1, C_TEXT_DARK);
    gfx_text(SCREEN_TOP, 24, 144, line2, C_TEXT_DARK);

    if (g_save_toast_timer > 0) {
        gfx_text(SCREEN_TOP, 24, 162, "設定を保存しました！", C_ACCENT_GREEN);
    } else if (g_fat_available) {
        gfx_text(SCREEN_TOP, 24, 162, "セーブデータ：自動保存 あり", C_TEXT_MUTED);
    } else {
        gfx_text(SCREEN_TOP, 24, 162, "セーブ保存先なし（メモリ動作中）", C_TEXT_MUTED);
    }

    // Bottom screen: 3 difficulty cards + Settings button
    gfx_clear(SCREEN_BOTTOM, C_BG_MAIN);
    draw_header_bar(SCREEN_BOTTOM, "難易度を選択",
                    g_save.control_mode == CTRL_STYLUS ? "タッチで選択" : "十字キー+A");

    struct {
        const char* title;
        const char* sub;
        int cleared;
        int total;
        uint16_t badge;
    } items[3] = {
        { "初級  (5×5)",   "かんたん入門 10ステージ", c_beg, PUZZLE_COUNT_BEGINNER,     C_ACCENT_GREEN },
        { "中級  (10×10)", "定番パズル 50ステージ",   c_mid, PUZZLE_COUNT_INTERMEDIATE, C_ACCENT_BLUE  },
        { "上級  (15×15)", "やりごたえ 50ステージ",   c_adv, PUZZLE_COUNT_ADVANCED,     C_ACCENT_ORG   },
    };

    for (int i = 0; i < 3; i++) {
        int y = 32 + i * 42;
        bool sel = (g_title_sel == i);
        gfx_panel(SCREEN_BOTTOM, 14, y, 228, 36,
                  sel ? COL8(232, 244, 255) : C_PANEL_BG,
                  sel ? items[i].badge : C_PANEL_BORDER);
        if (sel) gfx_rect_outline(SCREEN_BOTTOM, 15, y + 1, 226, 34, items[i].badge);
        gfx_rect(SCREEN_BOTTOM, 16, y + 4, 5, 28, items[i].badge);

        gfx_text(SCREEN_BOTTOM, 28, y + 4, items[i].title, C_TEXT_DARK);
        gfx_text(SCREEN_BOTTOM, 28, y + 19, items[i].sub, C_TEXT_MUTED);

        char cnt[24];
        snprintf(cnt, sizeof(cnt), "%d/%d", items[i].cleared, items[i].total);
        gfx_text_right(SCREEN_BOTTOM, 232, y + 12, cnt,
                       items[i].cleared == items[i].total ? C_TEXT_GOLD : items[i].badge);
    }

    // Settings button
    bool sel_set = (g_title_sel == 3);
    gfx_panel(SCREEN_BOTTOM, 14, 160, 228, 26,
              sel_set ? COL8(232, 244, 255) : C_PANEL_BG,
              sel_set ? C_ACCENT_BLUE : C_PANEL_BORDER);
    gfx_text_centered(SCREEN_BOTTOM, 128, 167, "操作方法・ルール設定",
                      sel_set ? C_ACCENT_BLUE : C_TEXT_DARK);
}

// =========================================================================
// RENDER: STATE_STAGE_SELECT (Stage Grid & Encyclopedia Preview)
// =========================================================================
static void render_stage_select(void) {
    int base = diff_offset(g_cur_diff);
    int total = diff_count(g_cur_diff);
    int pages = diff_pages(g_cur_diff);
    int local_idx = g_stage_page * 10 + g_stage_cursor;
    if (local_idx >= total) local_idx = total - 1;
    int pidx = base + local_idx;
    const PuzzleData* p = &g_puzzles[pidx];
    bool is_cleared = (g_save.cleared[pidx] != 0);

    // Top screen: Preview & Info of selected stage
    gfx_clear(SCREEN_TOP, C_BG_WARM);
    char hdr[48], right[32];
    snprintf(hdr, sizeof(hdr), "%s ステージ選択", diff_name(g_cur_diff));
    snprintf(right, sizeof(right), "クリア %d/%d", save_count_cleared(g_cur_diff), total);
    draw_header_bar(SCREEN_TOP, hdr, right);

    // Preview box on left
    gfx_panel(SCREEN_TOP, 10, 34, 104, 108, C_PANEL_BG, C_PANEL_BORDER);
    if (is_cleared) {
        int cpx = (p->size == 5) ? 16 : (p->size == 10 ? 9 : 6);
        int art_w = p->size * cpx;
        int ax = 10 + (104 - art_w) / 2;
        int ay = 34 + (108 - art_w) / 2;
        gfx_draw_puzzle_art(SCREEN_TOP, p, NULL, ax, ay, cpx, true);
    } else {
        gfx_rect(SCREEN_TOP, 20, 46, 84, 84, C_CLUE_BG);
        gfx_text_centered(SCREEN_TOP, 62, 72, "？", C_TEXT_MUTED);
        gfx_text_centered(SCREEN_TOP, 62, 94, "未クリア", C_TEXT_MUTED);
    }

    // Details panel on right
    gfx_panel(SCREEN_TOP, 120, 34, 126, 108, C_PANEL_BG, C_PANEL_BORDER);
    char st_lbl[32], sz_lbl[32];
    snprintf(st_lbl, sizeof(st_lbl), "ステージ %02d", local_idx + 1);
    snprintf(sz_lbl, sizeof(sz_lbl), "サイズ：%d×%d", p->size, p->size);
    gfx_text(SCREEN_TOP, 128, 42, st_lbl, C_ACCENT_BLUE);
    gfx_text(SCREEN_TOP, 128, 58, sz_lbl, C_TEXT_DARK);

    // Category badge
    uint16_t cat_col = category_color(p->category);
    gfx_round_rect(SCREEN_TOP, 128, 76, 68, 18, cat_col, cat_col);
    gfx_text_centered(SCREEN_TOP, 162, 79, category_name(p->category), C_TEXT_WHITE);

    if (is_cleared) {
        gfx_text(SCREEN_TOP, 128, 100, p->name, C_TEXT_DARK);
        char tbuf[32], tstr[16];
        format_time(tstr, sizeof(tstr), g_save.best_time_sec[pidx]);
        snprintf(tbuf, sizeof(tbuf), "ベスト %s", tstr);
        gfx_text(SCREEN_TOP, 128, 118, tbuf, C_ACCENT_GREEN);
    } else {
        gfx_text(SCREEN_TOP, 128, 102, "名前：？？？", C_TEXT_MUTED);
        gfx_text(SCREEN_TOP, 128, 118, "掘って確かめよう", C_TEXT_MUTED);
    }

    // Bottom hint bar on top screen
    gfx_panel(SCREEN_TOP, 14, 150, 228, 32, C_PANEL_BG, C_PANEL_BORDER);
    if (g_save.control_mode == CTRL_STYLUS) {
        gfx_text_centered(SCREEN_TOP, 128, 154, "タッチでステージ開始  L/R:ページ切替", C_TEXT_DARK);
        gfx_text_centered(SCREEN_TOP, 128, 167, "Bボタン / 戻る でタイトルへ", C_TEXT_MUTED);
    } else {
        gfx_text_centered(SCREEN_TOP, 128, 154, "十字キー:選択  A:スタート  B:戻る", C_TEXT_DARK);
        gfx_text_centered(SCREEN_TOP, 128, 167, "L / R ボタンでページ切り替え", C_TEXT_MUTED);
    }

    // Bottom screen: 2x5 stage grid
    gfx_clear(SCREEN_BOTTOM, C_BG_MAIN);
    char pstr[32];
    snprintf(pstr, sizeof(pstr), "ページ %d / %d", g_stage_page + 1, pages);
    draw_header_bar(SCREEN_BOTTOM, diff_name(g_cur_diff), pstr);

    for (int i = 0; i < 10; i++) {
        int s_local = g_stage_page * 10 + i;
        if (s_local >= total) break;
        int s_pidx = base + s_local;
        const PuzzleData* sp = &g_puzzles[s_pidx];
        bool cleared = (g_save.cleared[s_pidx] != 0);
        bool sel = (i == g_stage_cursor);

        int col = i % 5;
        int row = i / 5;
        int cx = 10 + col * 48;
        int cy = 32 + row * 60;

        gfx_panel(SCREEN_BOTTOM, cx, cy, 44, 54,
                  sel ? COL8(232, 244, 255) : C_PANEL_BG,
                  sel ? C_CURSOR_BORDER : (cleared ? C_ACCENT_GREEN : C_PANEL_BORDER));
        if (sel) gfx_rect_outline(SCREEN_BOTTOM, cx + 1, cy + 1, 42, 52, C_CURSOR_BORDER);

        char num[16];
        snprintf(num, sizeof(num), "%02d", s_local + 1);
        gfx_text_centered(SCREEN_BOTTOM, cx + 22, cy + 3, num,
                          cleared ? C_ACCENT_GREEN : C_TEXT_DARK);

        if (cleared) {
            int mpx = (sp->size == 5) ? 5 : (sp->size == 10 ? 3 : 2);
            int mw = sp->size * mpx;
            int mx = cx + (44 - mw) / 2;
            int my = cy + 18 + (32 - mw) / 2;
            gfx_draw_puzzle_art(SCREEN_BOTTOM, sp, NULL, mx, my, mpx, true);
        } else {
            gfx_rect(SCREEN_BOTTOM, cx + 8, cy + 20, 28, 26, C_CLUE_BG);
            gfx_text_centered(SCREEN_BOTTOM, cx + 22, cy + 27, "？", C_TEXT_MUTED);
        }
    }

    // Bottom navigation bar: [戻る] [◀ 前] [次 ▶] [開始]
    gfx_round_rect(SCREEN_BOTTOM, 10, 158, 56, 26, C_PANEL_BG, C_PANEL_BORDER);
    gfx_text_centered(SCREEN_BOTTOM, 38, 165, "戻る", C_TEXT_DARK);

    if (pages > 1) {
        bool has_prev = (g_stage_page > 0);
        bool has_next = (g_stage_page + 1 < pages);
        gfx_round_rect(SCREEN_BOTTOM, 74, 158, 44, 26,
                       has_prev ? C_PANEL_BG : C_CLUE_BG, C_PANEL_BORDER);
        gfx_text_centered(SCREEN_BOTTOM, 96, 165, "◀", has_prev ? C_ACCENT_BLUE : C_TEXT_MUTED);

        gfx_round_rect(SCREEN_BOTTOM, 124, 158, 44, 26,
                       has_next ? C_PANEL_BG : C_CLUE_BG, C_PANEL_BORDER);
        gfx_text_centered(SCREEN_BOTTOM, 146, 165, "▶", has_next ? C_ACCENT_BLUE : C_TEXT_MUTED);
    }

    gfx_round_rect(SCREEN_BOTTOM, 176, 158, 70, 26, C_ACCENT_BLUE, C_BG_HEADER);
    gfx_text_centered(SCREEN_BOTTOM, 211, 165, "遊ぶ！", C_TEXT_WHITE);
}

// =========================================================================
// RENDER: STATE_PLAYING (Top status + preview, Bottom Picross board)
// =========================================================================
static void render_playing_top(void) {
    gfx_clear(SCREEN_TOP, C_BG_WARM);

    Difficulty d = (g_game.puzzle_idx < PUZZLE_OFFSET_INTERMEDIATE) ? DIFF_BEGINNER
                 : (g_game.puzzle_idx < PUZZLE_OFFSET_ADVANCED ? DIFF_INTERMEDIATE : DIFF_ADVANCED);
    int local_num = g_game.puzzle_idx - diff_offset(d) + 1;
    char hdr[48], rtxt[32];
    snprintf(hdr, sizeof(hdr), "%s #%02d (%d×%d)", diff_name(d), local_num, g_game.size, g_game.size);
    snprintf(rtxt, sizeof(rtxt), "%s", category_name(g_game.puzzle->category));
    draw_header_bar(SCREEN_TOP, hdr, rtxt);

    // Left: Live Puzzle Preview Panel
    gfx_panel(SCREEN_TOP, 12, 34, 108, 108, C_PANEL_BG, C_PANEL_BORDER);
    int pcell = (g_game.size == 5) ? 16 : (g_game.size == 10 ? 9 : 6);
    int pw = g_game.size * pcell;
    int px = 12 + (108 - pw) / 2;
    int py = 34 + (108 - pw) / 2;
    gfx_draw_puzzle_art(SCREEN_TOP, g_game.puzzle, g_game.board, px, py, pcell, false);

    // If 15x15 zoomed, show orange viewport rectangle on top preview!
    if (g_game.zoomed && g_game.size == 15) {
        int vx = px + g_game.view_c * pcell;
        int vy = py + g_game.view_r * pcell;
        gfx_rect_outline(SCREEN_TOP, vx, vy, 10 * pcell, 10 * pcell, C_CURSOR_BORDER);
        gfx_rect_outline(SCREEN_TOP, vx - 1, vy - 1, 10 * pcell + 2, 10 * pcell + 2, C_CURSOR_BORDER);
    }

    // Right: Timer & Info panel
    gfx_panel(SCREEN_TOP, 128, 34, 116, 108, C_PANEL_BG, C_PANEL_BORDER);
    gfx_text(SCREEN_TOP, 136, 40, "経過タイム", C_TEXT_MUTED);

    char tbuf[16];
    format_time(tbuf, sizeof(tbuf), picross_elapsed_sec(&g_game));
    gfx_text(SCREEN_TOP, 136, 56, tbuf,
             g_game.penalty_popup_timer > 0 ? C_ACCENT_RED : C_TEXT_DARK);

    if (g_game.penalty_popup_timer > 0) {
        char pen[24];
        snprintf(pen, sizeof(pen), "+%d:00 ミス!", g_game.last_penalty_min);
        gfx_text(SCREEN_TOP, 174, 56, pen, C_ACCENT_RED);
    }

    gfx_hline(SCREEN_TOP, 136, 74, 100, C_GRID_THIN);

    char mbuf[32];
    snprintf(mbuf, sizeof(mbuf), "ミス：%d回", g_game.mistakes);
    gfx_text(SCREEN_TOP, 136, 80, mbuf, g_game.mistakes > 0 ? C_ACCENT_RED : C_TEXT_DARK);

    gfx_text(SCREEN_TOP, 136, 98,
             g_save.rule_mode == RULE_NORMAL ? "ノーマルルール" : "フリールール",
             C_ACCENT_BLUE);

    const char* tool_str = (g_game.tool == TOOL_FILL) ? "現在：■ 塗る"
                         : (g_game.tool == TOOL_X ? "現在：× バツ" : "現在：・ 仮マーク");
    gfx_text(SCREEN_TOP, 136, 118, tool_str, C_ACCENT_ORG);

    // Bottom operation guide strip on top screen
    gfx_panel(SCREEN_TOP, 12, 150, 232, 34, C_PANEL_BG, C_PANEL_BORDER);
    if (g_save.control_mode == CTRL_STYLUS) {
        gfx_text_centered(SCREEN_TOP, 128, 154, "ペン:塗る/×  十字上:■  十字下:×", C_TEXT_DARK);
        gfx_text_centered(SCREEN_TOP, 128, 168, "左:切替 SELECT:ヒント START:ポーズ", C_TEXT_MUTED);
    } else {
        gfx_text_centered(SCREEN_TOP, 128, 154, "十字:移動  A:塗る  B:×  Y:仮マーク", C_TEXT_DARK);
        gfx_text_centered(SCREEN_TOP, 128, 168, "X:ズーム  L:ヒント  START:ポーズ", C_TEXT_MUTED);
    }
}

static void render_playing_bottom(void) {
    gfx_clear(SCREEN_BOTTOM, C_BG_MAIN);
    BoardLayout L = get_board_layout(&g_game);

    // --- Left Toolbar (x=2..30) ---
    // 0: Fill (y=6), 1: X (y=42), 2: Maybe (y=78), 3: Zoom (y=114), 4: Menu (y=150)
    int tb_y[5] = { 6, 42, 78, 114, 150 };
    for (int i = 0; i < 5; i++) {
        bool active = false;
        bool enabled = true;
        if (i == 0) active = (g_game.tool == TOOL_FILL);
        if (i == 1) active = (g_game.tool == TOOL_X);
        if (i == 2) active = (g_game.tool == TOOL_MAYBE);
        if (i == 3) { active = g_game.zoomed; enabled = (g_game.size == 15); }

        uint16_t bg = active ? C_ACCENT_BLUE : (enabled ? C_PANEL_BG : C_CLUE_BG);
        uint16_t bd = active ? C_BG_HEADER : C_PANEL_BORDER;
        gfx_round_rect(SCREEN_BOTTOM, 3, tb_y[i], 28, 30, bg, bd);

        if (i == 0) {
            gfx_draw_block_cell(SCREEN_BOTTOM, 9, tb_y[i] + 7, 16,
                                active ? C_TEXT_WHITE : C_CELL_FILL,
                                active ? C_TEXT_WHITE : C_CELL_FILL_HI,
                                active ? C_CLUE_BG : C_CELL_FILL_SH);
        } else if (i == 1) {
            gfx_draw_x_mark(SCREEN_BOTTOM, 8, tb_y[i] + 6, 18,
                            active ? C_TEXT_WHITE : C_X_MARK);
        } else if (i == 2) {
            gfx_rect(SCREEN_BOTTOM, 14, tb_y[i] + 12, 6, 6,
                     active ? C_TEXT_WHITE : C_CELL_MAYBE);
            gfx_rect_outline(SCREEN_BOTTOM, 10, tb_y[i] + 8, 14, 14,
                             active ? C_TEXT_WHITE : C_PANEL_BORDER);
        } else if (i == 3) {
            gfx_draw_icon_zoom(SCREEN_BOTTOM, 10, tb_y[i] + 8, g_game.zoomed,
                               !enabled ? C_TEXT_MUTED : (active ? C_TEXT_WHITE : C_ACCENT_BLUE));
        } else if (i == 4) {
            // Hamburger menu icon
            for (int k = 0; k < 3; k++) {
                gfx_rect(SCREEN_BOTTOM, 9, tb_y[i] + 9 + k * 5, 16, 2, C_TEXT_DARK);
            }
        }
    }

    // --- Clue Backgrounds (Top & Left) ---
    int clue_left_x = 34;
    int clue_left_w = L.bx - clue_left_x - 1;
    int clue_top_y  = 2;
    int clue_top_h  = L.by - clue_top_y - 1;

    // Row clue strips
    for (int vr = 0; vr < L.vis; vr++) {
        int r = g_game.view_r + vr;
        int ry = L.by + vr * L.cell;
        bool is_cur = (r == g_game.cursor_r);
        gfx_rect(SCREEN_BOTTOM, clue_left_x, ry, clue_left_w, L.cell,
                 is_cur ? C_CLUE_BG_HI : C_CLUE_BG);
        gfx_hline(SCREEN_BOTTOM, clue_left_x, ry, clue_left_w,
                  (r % 5 == 0) ? C_GRID_MAJOR : C_GRID_THIN);

        const ClueLine* cl = &g_game.row_clues[r];
        int step_x = L.compact ? 11 : (g_game.size == 5 ? 16 : 13);
        int right_anchor = L.bx - 3 - (step_x / 2);
        for (int i = 0; i < cl->count; i++) {
            int idx_from_right = cl->count - 1 - i;
            int cx = right_anchor - idx_from_right * step_x;
            int cy = ry + L.cell / 2;
            uint16_t col = cl->done[i] ? C_CLUE_DONE : C_CLUE_ACTIVE;
            gfx_draw_clue_num(SCREEN_BOTTOM, cx, cy, cl->nums[i], col, L.compact);
        }
    }
    gfx_hline(SCREEN_BOTTOM, clue_left_x, L.by + L.bh, clue_left_w, C_GRID_MAJOR);

    // Column clue strips
    for (int vc = 0; vc < L.vis; vc++) {
        int c = g_game.view_c + vc;
        int cx = L.bx + vc * L.cell;
        bool is_cur = (c == g_game.cursor_c);
        gfx_rect(SCREEN_BOTTOM, cx, clue_top_y, L.cell, clue_top_h,
                 is_cur ? C_CLUE_BG_HI : C_CLUE_BG);
        gfx_vline(SCREEN_BOTTOM, cx, clue_top_y, clue_top_h,
                  (c % 5 == 0) ? C_GRID_MAJOR : C_GRID_THIN);

        const ClueLine* cl = &g_game.col_clues[c];
        int step_y = L.compact ? 8 : (g_game.size == 5 ? 12 : 10);
        int bot_anchor = L.by - 2 - (step_y / 2);
        for (int i = 0; i < cl->count; i++) {
            int idx_from_bot = cl->count - 1 - i;
            int cy = bot_anchor - idx_from_bot * step_y;
            int ncx = cx + L.cell / 2;
            uint16_t col = cl->done[i] ? C_CLUE_DONE : C_CLUE_ACTIVE;
            gfx_draw_clue_num(SCREEN_BOTTOM, ncx, cy, cl->nums[i], col, L.compact);
        }
    }
    gfx_vline(SCREEN_BOTTOM, L.bx + L.bw, clue_top_y, clue_top_h, C_GRID_MAJOR);

    // Top-left corner info box (shows zoom scroll indicators or size)
    gfx_rect(SCREEN_BOTTOM, clue_left_x, clue_top_y, clue_left_w, clue_top_h, C_BG_MAIN);
    if (g_game.zoomed && g_game.size == 15) {
        // Touch-friendly 4-way scroll pad inside top-left corner when zoomed!
        gfx_round_rect(SCREEN_BOTTOM, 58, 4, 24, 14,
                       g_game.view_r > 0 ? C_PANEL_BG : C_CLUE_BG, C_PANEL_BORDER);
        gfx_text_centered(SCREEN_BOTTOM, 70, 5, "▲", g_game.view_r > 0 ? C_ACCENT_BLUE : C_TEXT_MUTED);

        gfx_round_rect(SCREEN_BOTTOM, 58, 34, 24, 14,
                       g_game.view_r < 5 ? C_PANEL_BG : C_CLUE_BG, C_PANEL_BORDER);
        gfx_text_centered(SCREEN_BOTTOM, 70, 35, "▼", g_game.view_r < 5 ? C_ACCENT_BLUE : C_TEXT_MUTED);

        gfx_round_rect(SCREEN_BOTTOM, 36, 18, 22, 16,
                       g_game.view_c > 0 ? C_PANEL_BG : C_CLUE_BG, C_PANEL_BORDER);
        gfx_text_centered(SCREEN_BOTTOM, 47, 20, "◀", g_game.view_c > 0 ? C_ACCENT_BLUE : C_TEXT_MUTED);

        gfx_round_rect(SCREEN_BOTTOM, 82, 18, 22, 16,
                       g_game.view_c < 5 ? C_PANEL_BG : C_CLUE_BG, C_PANEL_BORDER);
        gfx_text_centered(SCREEN_BOTTOM, 93, 20, "▶", g_game.view_c < 5 ? C_ACCENT_BLUE : C_TEXT_MUTED);
    } else {
        char dim[16];
        snprintf(dim, sizeof(dim), "%d×%d", g_game.size, g_game.size);
        gfx_text_centered(SCREEN_BOTTOM, clue_left_x + clue_left_w / 2,
                          clue_top_y + clue_top_h / 2 - 6, dim, C_TEXT_MUTED);
    }

    // --- Board Cells ---
    for (int vr = 0; vr < L.vis; vr++) {
        int r = g_game.view_r + vr;
        for (int vc = 0; vc < L.vis; vc++) {
            int c = g_game.view_c + vc;
            int px = L.bx + vc * L.cell;
            int py = L.by + vr * L.cell;
            bool hi = (r == g_game.cursor_r || c == g_game.cursor_c);
            uint16_t bg = hi ? C_CELL_HILIGHT : C_CELL_EMPTY;

            if (g_game.mistake_flash_timer > 0 &&
                r == g_game.mistake_flash_r && c == g_game.mistake_flash_c &&
                (g_game.mistake_flash_timer & 4)) {
                bg = COL8(255, 200, 200);
            }

            gfx_rect(SCREEN_BOTTOM, px, py, L.cell, L.cell, bg);

            uint8_t st = g_game.board[r][c];
            if (st == CELL_FILLED) {
                gfx_draw_block_cell(SCREEN_BOTTOM, px, py, L.cell,
                                    C_CELL_FILL, C_CELL_FILL_HI, C_CELL_FILL_SH);
            } else if (st == CELL_X) {
                gfx_draw_x_mark(SCREEN_BOTTOM, px, py, L.cell, C_X_MARK);
            } else if (st == CELL_MISTAKE_X) {
                gfx_draw_x_mark(SCREEN_BOTTOM, px, py, L.cell, C_X_MISTAKE);
            } else if (st == CELL_MAYBE) {
                int dot = (L.cell >= 16) ? 6 : (L.cell >= 12 ? 4 : 3);
                gfx_rect(SCREEN_BOTTOM, px + (L.cell - dot) / 2, py + (L.cell - dot) / 2,
                         dot, dot, C_CELL_MAYBE);
            }
        }
    }

    // --- Grid Lines (thin + 5-cell major lines) ---
    for (int vr = 0; vr <= L.vis; vr++) {
        int r = g_game.view_r + vr;
        int y = L.by + vr * L.cell;
        bool major = (r % 5 == 0) || (vr == 0) || (vr == L.vis);
        gfx_hline(SCREEN_BOTTOM, L.bx, y, L.bw + 1, major ? C_GRID_MAJOR : C_GRID_THIN);
    }
    for (int vc = 0; vc <= L.vis; vc++) {
        int c = g_game.view_c + vc;
        int x = L.bx + vc * L.cell;
        bool major = (c % 5 == 0) || (vc == 0) || (vc == L.vis);
        gfx_vline(SCREEN_BOTTOM, x, L.by, L.bh + 1, major ? C_GRID_MAJOR : C_GRID_THIN);
    }

    // --- Active Cursor Box ---
    if (g_game.cursor_r >= g_game.view_r && g_game.cursor_r < g_game.view_r + L.vis &&
        g_game.cursor_c >= g_game.view_c && g_game.cursor_c < g_game.view_c + L.vis) {
        int cx = L.bx + (g_game.cursor_c - g_game.view_c) * L.cell;
        int cy = L.by + (g_game.cursor_r - g_game.view_r) * L.cell;
        gfx_rect_outline(SCREEN_BOTTOM, cx, cy, L.cell + 1, L.cell + 1, C_CURSOR_BORDER);
        if (L.cell >= 12) {
            gfx_rect_outline(SCREEN_BOTTOM, cx + 1, cy + 1, L.cell - 1, L.cell - 1, C_CURSOR_BORDER);
        }
    }
}

// =========================================================================
// RENDER: STATE_PAUSE & STATE_SETTINGS
// =========================================================================
static void render_pause(void) {
    render_playing_top();

    gfx_clear(SCREEN_BOTTOM, C_BG_MAIN);
    draw_header_bar(SCREEN_BOTTOM, "ポーズメニュー", "B:戻る");

    char ctrl_lbl[48], rule_lbl[48];
    snprintf(ctrl_lbl, sizeof(ctrl_lbl), "操作方法：%s",
             g_save.control_mode == CTRL_STYLUS ? "スタイラス" : "十字キー＋ボタン");
    snprintf(rule_lbl, sizeof(rule_lbl), "ルール：%s",
             g_save.rule_mode == RULE_NORMAL ? "ノーマル" : "フリー");

    const char* labels[6] = {
        "ゲームに戻る",
        "ルーレットヒント（1列開示）",
        "最初からやり直す",
        ctrl_lbl,
        rule_lbl,
        "ステージ選択へ戻る"
    };

    for (int i = 0; i < 6; i++) {
        int y = 30 + i * 26;
        bool sel = (g_pause_sel == i);
        gfx_round_rect(SCREEN_BOTTOM, 18, y, 220, 22,
                       sel ? C_ACCENT_BLUE : C_PANEL_BG,
                       sel ? C_BG_HEADER : C_PANEL_BORDER);
        gfx_text_centered(SCREEN_BOTTOM, 128, y + 5, labels[i],
                          sel ? C_TEXT_WHITE : C_TEXT_DARK);
    }
}

static void render_settings(void) {
    // Top screen
    gfx_clear(SCREEN_TOP, C_BG_WARM);
    draw_header_bar(SCREEN_TOP, "設定", "自動保存");
    gfx_panel(SCREEN_TOP, 16, 36, 224, 140, C_PANEL_BG, C_PANEL_BORDER);
    gfx_text(SCREEN_TOP, 26, 46, "・スタイラス操作", C_ACCENT_BLUE);
    gfx_text(SCREEN_TOP, 32, 60, "タッチで塗る/×。十字上/下併用OK", C_TEXT_DARK);
    gfx_text(SCREEN_TOP, 26, 80, "・十字キー＋ボタン操作", C_ACCENT_BLUE);
    gfx_text(SCREEN_TOP, 32, 94, "十字キー移動  A:塗る  B:×  Y:仮", C_TEXT_DARK);
    gfx_text(SCREEN_TOP, 26, 114, "・ルール設定", C_ACCENT_GREEN);
    gfx_text(SCREEN_TOP, 32, 128, "ノーマル:ミス時にペナルティ通知", C_TEXT_DARK);
    gfx_text(SCREEN_TOP, 32, 142, "フリー:ミス通知なしの本格派", C_TEXT_DARK);

    if (g_save_toast_timer > 0) {
        gfx_text_centered(SCREEN_TOP, 128, 160, "設定を保存しました！", C_ACCENT_GREEN);
    }

    // Bottom screen
    gfx_clear(SCREEN_BOTTOM, C_BG_MAIN);
    draw_header_bar(SCREEN_BOTTOM, "操作・ルール設定", "B:タイトルへ");

    char item0[48], item1[48];
    snprintf(item0, sizeof(item0), "操作方法：%s",
             g_save.control_mode == CTRL_STYLUS ? "スタイラス操作" : "十字キー＋ボタン");
    snprintf(item1, sizeof(item1), "ルール：%s",
             g_save.rule_mode == RULE_NORMAL ? "ノーマルルール" : "フリールール");

    const char* item2 = g_reset_confirm ? "本当に全記録を消去しますか？(押す)" : "全クリア記録をリセット";
    const char* items[4] = { item0, item1, item2, "タイトルへ戻る" };

    for (int i = 0; i < 4; i++) {
        int y = 38 + i * 34;
        bool sel = (g_settings_sel == i);
        uint16_t fill = sel ? (i == 2 && g_reset_confirm ? C_ACCENT_RED : C_ACCENT_BLUE) : C_PANEL_BG;
        uint16_t txt  = sel ? C_TEXT_WHITE : (i == 2 && g_reset_confirm ? C_ACCENT_RED : C_TEXT_DARK);
        gfx_panel(SCREEN_BOTTOM, 16, y, 224, 28, fill, sel ? C_BG_HEADER : C_PANEL_BORDER);
        gfx_text_centered(SCREEN_BOTTOM, 128, y + 8, items[i], txt);
    }
}

// =========================================================================
// RENDER: STATE_CLEAR (Colorful Animal/Plant Reveal Celebration!)
// =========================================================================
static void render_clear(void) {
    const PuzzleData* p = g_game.puzzle;

    // Top screen: Grand reveal!
    gfx_clear(SCREEN_TOP, C_BG_WARM);
    draw_header_bar(SCREEN_TOP, "クリア おめでとう！", category_name(p->category));

    // Big colorful revealed pixel art
    gfx_panel(SCREEN_TOP, 10, 34, 106, 112, C_PANEL_BG, C_TEXT_GOLD);
    int cpx = (p->size == 5) ? 18 : (p->size == 10 ? 9 : 6);
    int aw = p->size * cpx;
    int ax = 10 + (106 - aw) / 2;
    int ay = 34 + (112 - aw) / 2;
    gfx_draw_puzzle_art(SCREEN_TOP, p, NULL, ax, ay, cpx, true);

    // Reveal info card
    gfx_panel(SCREEN_TOP, 122, 34, 124, 112, C_PANEL_BG, C_PANEL_BORDER);
    gfx_text(SCREEN_TOP, 130, 42, "掘り出したもの", C_TEXT_MUTED);
    gfx_text(SCREEN_TOP, 130, 58, p->name, C_ACCENT_BLUE);

    uint16_t cat_col = category_color(p->category);
    gfx_round_rect(SCREEN_TOP, 130, 76, 68, 18, cat_col, cat_col);
    gfx_text_centered(SCREEN_TOP, 164, 79, category_name(p->category), C_TEXT_WHITE);

    char tstr[16], tline[32];
    format_time(tstr, sizeof(tstr), g_game.final_time_sec);
    snprintf(tline, sizeof(tline), "タイム %s", tstr);
    gfx_text(SCREEN_TOP, 130, 102, tline, C_TEXT_DARK);

    if (g_game.new_record) {
        gfx_text(SCREEN_TOP, 130, 120, "★ 新記録！", C_TEXT_GOLD);
    }

    // Bottom celebration banner on top screen
    gfx_panel(SCREEN_TOP, 14, 154, 230, 28, C_PANEL_BG, C_ACCENT_GREEN);
    Difficulty d = (g_game.puzzle_idx < PUZZLE_OFFSET_INTERMEDIATE) ? DIFF_BEGINNER
                 : (g_game.puzzle_idx < PUZZLE_OFFSET_ADVANCED ? DIFF_INTERMEDIATE : DIFF_ADVANCED);
    char sum[64];
    snprintf(sum, sizeof(sum), "%sクリア数：%d / %d",
             diff_name(d), save_count_cleared(d), diff_count(d));
    gfx_text_centered(SCREEN_TOP, 129, 162, sum, C_ACCENT_GREEN);

    // Bottom screen: Colorful full-size board + Next / Back buttons
    gfx_clear(SCREEN_BOTTOM, C_BG_MAIN);
    draw_header_bar(SCREEN_BOTTOM, p->name, "カラーイラスト完成！");

    int bcpx = (p->size == 5) ? 20 : (p->size == 10 ? 11 : 7);
    int baw = p->size * bcpx;
    gfx_draw_puzzle_art(SCREEN_BOTTOM, p, NULL, (SCREEN_W - baw) / 2, 34, bcpx, true);

    bool has_next = (g_game.puzzle_idx + 1 < diff_offset(d) + diff_count(d));
    if (has_next) {
        bool s0 = (g_clear_sel == 0);
        bool s1 = (g_clear_sel == 1);
        gfx_panel(SCREEN_BOTTOM, 16, 154, 106, 28,
                  s0 ? C_ACCENT_BLUE : C_PANEL_BG, s0 ? C_BG_HEADER : C_PANEL_BORDER);
        gfx_text_centered(SCREEN_BOTTOM, 69, 162, "次のステージへ", s0 ? C_TEXT_WHITE : C_TEXT_DARK);

        gfx_panel(SCREEN_BOTTOM, 134, 154, 106, 28,
                  s1 ? C_ACCENT_BLUE : C_PANEL_BG, s1 ? C_BG_HEADER : C_PANEL_BORDER);
        gfx_text_centered(SCREEN_BOTTOM, 187, 162, "ステージ選択へ", s1 ? C_TEXT_WHITE : C_TEXT_DARK);
    } else {
        gfx_panel(SCREEN_BOTTOM, 48, 154, 160, 28, C_ACCENT_BLUE, C_BG_HEADER);
        gfx_text_centered(SCREEN_BOTTOM, 128, 162, "ステージ選択へ戻る", C_TEXT_WHITE);
    }
}

// =========================================================================
// UPDATE HANDLERS
// =========================================================================
static void update_control_select(uint32_t kdown, bool touch_down, touchPosition touch) {
    if (kdown & (KEY_UP | KEY_DOWN)) {
        g_ctrl_sel ^= 1;
        sfx_play(SFX_CURSOR);
        g_bot_dirty = true;
    }
    if (kdown & KEY_A) {
        g_save.control_mode = (uint8_t)g_ctrl_sel;
        g_save.control_chosen = 1;
        save_write();
        g_save_toast_timer = 150;
        sfx_play(SFX_SELECT);
        g_state = STATE_TITLE;
        mark_all_dirty();
        return;
    }
    if (touch_down) {
        if (point_in_rect(touch.px, touch.py, 14, 34, 228, 66)) {
            g_ctrl_sel = 0;
            g_save.control_mode = CTRL_STYLUS;
            g_save.control_chosen = 1;
            save_write();
            g_save_toast_timer = 150;
            sfx_play(SFX_SELECT);
            g_state = STATE_TITLE;
            mark_all_dirty();
        } else if (point_in_rect(touch.px, touch.py, 14, 110, 228, 66)) {
            g_ctrl_sel = 1;
            g_save.control_mode = CTRL_BUTTON;
            g_save.control_chosen = 1;
            save_write();
            g_save_toast_timer = 150;
            sfx_play(SFX_SELECT);
            g_state = STATE_TITLE;
            mark_all_dirty();
        }
    }
}

static void enter_difficulty(Difficulty d) {
    g_cur_diff = d;
    g_stage_page = 0;
    g_stage_cursor = 0;
    // Jump to first uncleared stage for convenience!
    int base = diff_offset(d);
    int cnt = diff_count(d);
    for (int i = 0; i < cnt; i++) {
        if (!g_save.cleared[base + i]) {
            g_stage_page = i / 10;
            g_stage_cursor = i % 10;
            break;
        }
    }
    sfx_play(SFX_SELECT);
    g_state = STATE_STAGE_SELECT;
    mark_all_dirty();
}

static void update_title(uint32_t kdown, bool touch_down, touchPosition touch) {
    if (kdown & KEY_UP) {
        g_title_sel = (g_title_sel + 3) % 4;
        sfx_play(SFX_CURSOR);
        g_bot_dirty = true;
    } else if (kdown & KEY_DOWN) {
        g_title_sel = (g_title_sel + 1) % 4;
        sfx_play(SFX_CURSOR);
        g_bot_dirty = true;
    } else if (kdown & KEY_A) {
        if (g_title_sel < 3) {
            enter_difficulty((Difficulty)g_title_sel);
        } else {
            g_settings_sel = 0;
            g_reset_confirm = 0;
            sfx_play(SFX_SELECT);
            g_state = STATE_SETTINGS;
            mark_all_dirty();
        }
        return;
    }

    if (touch_down) {
        for (int i = 0; i < 3; i++) {
            if (point_in_rect(touch.px, touch.py, 14, 32 + i * 42, 228, 36)) {
                g_title_sel = i;
                enter_difficulty((Difficulty)i);
                return;
            }
        }
        if (point_in_rect(touch.px, touch.py, 14, 160, 228, 26)) {
            g_title_sel = 3;
            g_settings_sel = 0;
            g_reset_confirm = 0;
            sfx_play(SFX_SELECT);
            g_state = STATE_SETTINGS;
            mark_all_dirty();
        }
    }
}

static void launch_selected_stage(void) {
    int pidx = diff_offset(g_cur_diff) + g_stage_page * 10 + g_stage_cursor;
    picross_start(&g_game, pidx);
    g_stroke_active = false;
    g_last_displayed_sec = 0xFFFFFFFF;
    sfx_play(SFX_SELECT);
    g_state = STATE_PLAYING;
    mark_all_dirty();
}

static void update_stage_select(uint32_t kdown, bool touch_down, touchPosition touch) {
    int pages = diff_pages(g_cur_diff);

    if (kdown & KEY_B) {
        sfx_play(SFX_CANCEL);
        g_state = STATE_TITLE;
        mark_all_dirty();
        return;
    }
    if (kdown & KEY_L) {
        if (g_stage_page > 0) {
            g_stage_page--;
            sfx_play(SFX_CURSOR);
            mark_all_dirty();
        }
        return;
    }
    if (kdown & KEY_R) {
        if (g_stage_page + 1 < pages) {
            g_stage_page++;
            sfx_play(SFX_CURSOR);
            mark_all_dirty();
        }
        return;
    }
    if (kdown & KEY_LEFT) {
        if (g_stage_cursor % 5 > 0) {
            g_stage_cursor--;
        } else if (g_stage_page > 0) {
            g_stage_page--;
            g_stage_cursor += 4;
        }
        sfx_play(SFX_CURSOR);
        mark_all_dirty();
    } else if (kdown & KEY_RIGHT) {
        if (g_stage_cursor % 5 < 4) {
            g_stage_cursor++;
        } else if (g_stage_page + 1 < pages) {
            g_stage_page++;
            g_stage_cursor -= 4;
        }
        sfx_play(SFX_CURSOR);
        mark_all_dirty();
    } else if (kdown & (KEY_UP | KEY_DOWN)) {
        g_stage_cursor = (g_stage_cursor + 5) % 10;
        sfx_play(SFX_CURSOR);
        mark_all_dirty();
    } else if (kdown & KEY_A) {
        launch_selected_stage();
        return;
    }

    if (touch_down) {
        // Check 10 stage cards
        for (int i = 0; i < 10; i++) {
            int col = i % 5;
            int row = i / 5;
            int cx = 10 + col * 48;
            int cy = 32 + row * 60;
            if (point_in_rect(touch.px, touch.py, cx, cy, 44, 54)) {
                if (g_stage_cursor == i) {
                    // Tapping already-selected stage launches immediately!
                    launch_selected_stage();
                } else {
                    g_stage_cursor = i;
                    sfx_play(SFX_CURSOR);
                    mark_all_dirty();
                }
                return;
            }
        }
        // Bottom nav buttons
        if (point_in_rect(touch.px, touch.py, 10, 158, 56, 26)) {
            sfx_play(SFX_CANCEL);
            g_state = STATE_TITLE;
            mark_all_dirty();
        } else if (pages > 1 && point_in_rect(touch.px, touch.py, 74, 158, 44, 26)) {
            if (g_stage_page > 0) {
                g_stage_page--;
                sfx_play(SFX_CURSOR);
                mark_all_dirty();
            }
        } else if (pages > 1 && point_in_rect(touch.px, touch.py, 124, 158, 44, 26)) {
            if (g_stage_page + 1 < pages) {
                g_stage_page++;
                sfx_play(SFX_CURSOR);
                mark_all_dirty();
            }
        } else if (point_in_rect(touch.px, touch.py, 176, 158, 70, 26)) {
            launch_selected_stage();
        }
    }
}

static void apply_stroke_step(int r, int c) {
    if (!g_stroke_active) return;
    if (r < 0 || r >= g_game.size || c < 0 || c >= g_game.size) return;

    // 1-axis stroke lock after moving off the starting cell
    if (g_stroke_axis == 0 && (r != g_stroke_start_r || c != g_stroke_start_c)) {
        int dr = abs(r - g_stroke_start_r);
        int dc = abs(c - g_stroke_start_c);
        g_stroke_axis = (dr > dc) ? 1 : 2;
    }
    if (g_stroke_axis == 1) c = g_stroke_start_c;
    else if (g_stroke_axis == 2) r = g_stroke_start_r;

    if (r == g_stroke_last_r && c == g_stroke_last_c) return;

    // Interpolate along locked axis so fast stylus drags never skip cells!
    int cr = (g_stroke_last_r >= 0) ? g_stroke_last_r : r;
    int cc = (g_stroke_last_c >= 0) ? g_stroke_last_c : c;
    int step_r = (r > cr) ? 1 : (r < cr ? -1 : 0);
    int step_c = (c > cc) ? 1 : (c < cc ? -1 : 0);

    while (true) {
        if (cr != r) cr += step_r;
        else if (cc != c) cc += step_c;

        g_game.cursor_r = cr;
        g_game.cursor_c = cc;
        CellActionResult res = picross_apply_cell(&g_game, cr, cc, g_stroke_intent, (RuleMode)g_save.rule_mode);
        if (res != ACT_NONE) {
            handle_action_sfx(res);
            mark_all_dirty();
            if (res == ACT_MISTAKE) {
                // Stop stroke immediately on mistake to prevent chained penalties!
                g_stroke_active = false;
                return;
            }
            if (res == ACT_PUZZLE_CLEARED) {
                on_puzzle_cleared();
                return;
            }
        }
        if (cr == r && cc == c) break;
    }

    g_stroke_last_r = r;
    g_stroke_last_c = c;
    g_bot_dirty = true;
}

static void toggle_zoom(void) {
    if (g_game.size != 15) return;
    g_game.zoomed = !g_game.zoomed;
    picross_sync_zoom_to_cursor(&g_game);
    sfx_play(SFX_SELECT);
    mark_all_dirty();
}

static void update_playing(uint32_t kdown, uint32_t kheld, bool touch_down, bool touch_held, touchPosition touch) {
    // Advance timer
    g_game.frame_ticks++;
    uint32_t cur_sec = picross_elapsed_sec(&g_game);
    if (cur_sec != g_last_displayed_sec) {
        g_last_displayed_sec = cur_sec;
        g_top_dirty = true;
    }
    if (g_game.penalty_popup_timer > 0) {
        g_game.penalty_popup_timer--;
        if (g_game.penalty_popup_timer == 0) g_top_dirty = true;
    }
    if (g_game.mistake_flash_timer > 0) {
        g_game.mistake_flash_timer--;
        g_bot_dirty = true;
    }

    // Pause menu via START
    if (kdown & KEY_START) {
        g_pause_sel = 0;
        g_stroke_active = false;
        sfx_play(SFX_SELECT);
        g_state = STATE_PAUSE;
        mark_all_dirty();
        return;
    }

    // Zoom toggle via X
    if (kdown & KEY_X) {
        toggle_zoom();
    }

    // Roulette Hint via SELECT (both modes) or L (Button mode)
    if ((kdown & KEY_SELECT) || ((kdown & KEY_L) && g_save.control_mode == CTRL_BUTTON)) {
        if (picross_use_roulette_hint(&g_game)) {
            sfx_play(SFX_HINT);
            mark_all_dirty();
            if (g_game.cleared) {
                sfx_play(SFX_CLEAR);
                on_puzzle_cleared();
                return;
            }
        }
    }

    BoardLayout L = get_board_layout(&g_game);

    // --- Touch Toolbar & Zoom Scroll Pad (always accessible via touch) ---
    if (touch_down) {
        int tb_y[5] = { 6, 42, 78, 114, 150 };
        for (int i = 0; i < 5; i++) {
            if (point_in_rect(touch.px, touch.py, 2, tb_y[i], 30, 32)) {
                if (i == 0) { g_game.tool = TOOL_FILL; sfx_play(SFX_CURSOR); mark_all_dirty(); }
                else if (i == 1) { g_game.tool = TOOL_X; sfx_play(SFX_CURSOR); mark_all_dirty(); }
                else if (i == 2) { g_game.tool = TOOL_MAYBE; sfx_play(SFX_CURSOR); mark_all_dirty(); }
                else if (i == 3) { toggle_zoom(); }
                else if (i == 4) {
                    g_pause_sel = 0;
                    g_stroke_active = false;
                    sfx_play(SFX_SELECT);
                    g_state = STATE_PAUSE;
                    mark_all_dirty();
                }
                return;
            }
        }

        // Top-left zoom scroll buttons when zoomed in 15x15
        if (g_game.zoomed && g_game.size == 15) {
            if (point_in_rect(touch.px, touch.py, 58, 2, 24, 16) && g_game.view_r > 0) {
                g_game.view_r--;
                if (g_game.cursor_r >= g_game.view_r + 10) g_game.cursor_r = g_game.view_r + 9;
                sfx_play(SFX_CURSOR); mark_all_dirty(); return;
            }
            if (point_in_rect(touch.px, touch.py, 58, 34, 24, 16) && g_game.view_r < 5) {
                g_game.view_r++;
                if (g_game.cursor_r < g_game.view_r) g_game.cursor_r = g_game.view_r;
                sfx_play(SFX_CURSOR); mark_all_dirty(); return;
            }
            if (point_in_rect(touch.px, touch.py, 35, 18, 23, 18) && g_game.view_c > 0) {
                g_game.view_c--;
                if (g_game.cursor_c >= g_game.view_c + 10) g_game.cursor_c = g_game.view_c + 9;
                sfx_play(SFX_CURSOR); mark_all_dirty(); return;
            }
            if (point_in_rect(touch.px, touch.py, 82, 18, 23, 18) && g_game.view_c < 5) {
                g_game.view_c++;
                if (g_game.cursor_c < g_game.view_c) g_game.cursor_c = g_game.view_c;
                sfx_play(SFX_CURSOR); mark_all_dirty(); return;
            }
        }
    }

    // --- Stylus Board Input (active in Stylus mode) ---
    if (g_save.control_mode == CTRL_STYLUS) {
        if (touch_down) {
            if (point_in_rect(touch.px, touch.py, L.bx, L.by, L.bw, L.bh)) {
                int vc = (touch.px - L.bx) / L.cell;
                int vr = (touch.py - L.by) / L.cell;
                int r = g_game.view_r + vr;
                int c = g_game.view_c + vc;

                // Picross DS signature hybrid: hold D-pad UP for Fill, DOWN/LEFT/RIGHT or L/R for X!
                ToolMode eff_tool = g_game.tool;
                if (kheld & KEY_UP) eff_tool = TOOL_FILL;
                else if (kheld & (KEY_DOWN | KEY_LEFT | KEY_RIGHT | KEY_L | KEY_R)) eff_tool = TOOL_X;

                g_game.cursor_r = r;
                g_game.cursor_c = c;
                int intent = compute_stroke_intent(&g_game, r, c, eff_tool, (RuleMode)g_save.rule_mode);
                if (intent >= 0) {
                    g_stroke_active = true;
                    g_stroke_intent = intent;
                    g_stroke_start_r = r;
                    g_stroke_start_c = c;
                    g_stroke_last_r = -1;
                    g_stroke_last_c = -1;
                    g_stroke_axis = 0;
                    apply_stroke_step(r, c);
                } else {
                    g_bot_dirty = true;
                }
            }
        } else if (touch_held && g_stroke_active) {
            if (point_in_rect(touch.px, touch.py, L.bx, L.by, L.bw, L.bh)) {
                int vc = (touch.px - L.bx) / L.cell;
                int vr = (touch.py - L.by) / L.cell;
                apply_stroke_step(g_game.view_r + vr, g_game.view_c + vc);
            }
        } else if (!touch_held) {
            g_stroke_active = false;
        }

        // In zoomed 15x15 Stylus mode, D-pad scrolls viewport if not touching
        if (g_game.zoomed && !touch_held) {
            uint32_t d = get_dpad_repeat(kdown, kheld);
            if (d & KEY_UP && g_game.view_r > 0) { g_game.view_r--; sfx_play(SFX_CURSOR); mark_all_dirty(); }
            if (d & KEY_DOWN && g_game.view_r < 5) { g_game.view_r++; sfx_play(SFX_CURSOR); mark_all_dirty(); }
            if (d & KEY_LEFT && g_game.view_c > 0) { g_game.view_c--; sfx_play(SFX_CURSOR); mark_all_dirty(); }
            if (d & KEY_RIGHT && g_game.view_c < 5) { g_game.view_c++; sfx_play(SFX_CURSOR); mark_all_dirty(); }
        }
        return;
    }

    // --- D-Pad + Button Input (active in Button mode) ---
    // Start button stroke on A / B / Y press
    if (kdown & KEY_A) {
        g_game.tool = TOOL_FILL;
        int intent = compute_stroke_intent(&g_game, g_game.cursor_r, g_game.cursor_c,
                                           TOOL_FILL, (RuleMode)g_save.rule_mode);
        if (intent >= 0) {
            g_stroke_active = true;
            g_stroke_intent = intent;
            g_stroke_start_r = g_game.cursor_r;
            g_stroke_start_c = g_game.cursor_c;
            g_stroke_last_r = -1;
            g_stroke_last_c = -1;
            g_stroke_axis = 0;
            apply_stroke_step(g_game.cursor_r, g_game.cursor_c);
        }
        mark_all_dirty();
        if (g_state != STATE_PLAYING) return;
    } else if (kdown & KEY_B) {
        g_game.tool = TOOL_X;
        int intent = compute_stroke_intent(&g_game, g_game.cursor_r, g_game.cursor_c,
                                           TOOL_X, (RuleMode)g_save.rule_mode);
        if (intent >= 0) {
            g_stroke_active = true;
            g_stroke_intent = intent;
            g_stroke_start_r = g_game.cursor_r;
            g_stroke_start_c = g_game.cursor_c;
            g_stroke_last_r = -1;
            g_stroke_last_c = -1;
            g_stroke_axis = 0;
            apply_stroke_step(g_game.cursor_r, g_game.cursor_c);
        }
        mark_all_dirty();
        if (g_state != STATE_PLAYING) return;
    } else if (kdown & KEY_Y) {
        g_game.tool = TOOL_MAYBE;
        int intent = compute_stroke_intent(&g_game, g_game.cursor_r, g_game.cursor_c,
                                           TOOL_MAYBE, (RuleMode)g_save.rule_mode);
        if (intent >= 0) {
            g_stroke_active = true;
            g_stroke_intent = intent;
            g_stroke_start_r = g_game.cursor_r;
            g_stroke_start_c = g_game.cursor_c;
            g_stroke_last_r = -1;
            g_stroke_last_c = -1;
            g_stroke_axis = 0;
            apply_stroke_step(g_game.cursor_r, g_game.cursor_c);
        }
        mark_all_dirty();
        if (g_state != STATE_PLAYING) return;
    }

    if (!(kheld & (KEY_A | KEY_B | KEY_Y))) {
        g_stroke_active = false;
    }

    uint32_t d = get_dpad_repeat(kdown, kheld);
    if (d) {
        int nr = g_game.cursor_r;
        int nc = g_game.cursor_c;
        if (d & KEY_UP)    nr = (nr > 0) ? nr - 1 : (g_stroke_active ? 0 : g_game.size - 1);
        if (d & KEY_DOWN)  nr = (nr < g_game.size - 1) ? nr + 1 : (g_stroke_active ? g_game.size - 1 : 0);
        if (d & KEY_LEFT)  nc = (nc > 0) ? nc - 1 : (g_stroke_active ? 0 : g_game.size - 1);
        if (d & KEY_RIGHT) nc = (nc < g_game.size - 1) ? nc + 1 : (g_stroke_active ? g_game.size - 1 : 0);

        if (nr != g_game.cursor_r || nc != g_game.cursor_c) {
            if (g_stroke_active) {
                apply_stroke_step(nr, nc);
            } else {
                g_game.cursor_r = nr;
                g_game.cursor_c = nc;
                sfx_play(SFX_CURSOR);
            }
            picross_sync_zoom_to_cursor(&g_game);
            mark_all_dirty();
        }
    }
}

static void execute_pause_item(int idx) {
    if (idx == 0) {
        sfx_play(SFX_CANCEL);
        g_state = STATE_PLAYING;
        mark_all_dirty();
    } else if (idx == 1) {
        if (picross_use_roulette_hint(&g_game)) {
            sfx_play(SFX_HINT);
            g_state = STATE_PLAYING;
            mark_all_dirty();
            if (g_game.cleared) {
                sfx_play(SFX_CLEAR);
                on_puzzle_cleared();
            }
        }
    } else if (idx == 2) {
        picross_start(&g_game, g_game.puzzle_idx);
        g_last_displayed_sec = 0xFFFFFFFF;
        sfx_play(SFX_SELECT);
        g_state = STATE_PLAYING;
        mark_all_dirty();
    } else if (idx == 3) {
        g_save.control_mode = (g_save.control_mode == CTRL_STYLUS) ? CTRL_BUTTON : CTRL_STYLUS;
        g_save.control_chosen = 1;
        save_write();
        sfx_play(SFX_SELECT);
        mark_all_dirty();
    } else if (idx == 4) {
        g_save.rule_mode = (g_save.rule_mode == RULE_NORMAL) ? RULE_FREE : RULE_NORMAL;
        save_write();
        sfx_play(SFX_SELECT);
        mark_all_dirty();
    } else if (idx == 5) {
        sfx_play(SFX_CANCEL);
        g_state = STATE_STAGE_SELECT;
        mark_all_dirty();
    }
}

static void update_pause(uint32_t kdown, bool touch_down, touchPosition touch) {
    if (kdown & (KEY_B | KEY_START)) {
        sfx_play(SFX_CANCEL);
        g_state = STATE_PLAYING;
        mark_all_dirty();
        return;
    }
    if (kdown & KEY_UP) {
        g_pause_sel = (g_pause_sel + 5) % 6;
        sfx_play(SFX_CURSOR);
        g_bot_dirty = true;
    } else if (kdown & KEY_DOWN) {
        g_pause_sel = (g_pause_sel + 1) % 6;
        sfx_play(SFX_CURSOR);
        g_bot_dirty = true;
    } else if (kdown & KEY_A) {
        execute_pause_item(g_pause_sel);
        return;
    }
    if (touch_down) {
        for (int i = 0; i < 6; i++) {
            if (point_in_rect(touch.px, touch.py, 18, 30 + i * 26, 220, 22)) {
                g_pause_sel = i;
                execute_pause_item(i);
                return;
            }
        }
    }
}

static void execute_settings_item(int idx) {
    if (idx == 0) {
        g_save.control_mode = (g_save.control_mode == CTRL_STYLUS) ? CTRL_BUTTON : CTRL_STYLUS;
        g_save.control_chosen = 1;
        save_write();
        g_save_toast_timer = 120;
        g_reset_confirm = 0;
        sfx_play(SFX_SELECT);
        mark_all_dirty();
    } else if (idx == 1) {
        g_save.rule_mode = (g_save.rule_mode == RULE_NORMAL) ? RULE_FREE : RULE_NORMAL;
        save_write();
        g_save_toast_timer = 120;
        g_reset_confirm = 0;
        sfx_play(SFX_SELECT);
        mark_all_dirty();
    } else if (idx == 2) {
        if (!g_reset_confirm) {
            g_reset_confirm = 1;
            sfx_play(SFX_MISTAKE);
            mark_all_dirty();
        } else {
            save_reset_progress();
            g_reset_confirm = 0;
            g_save_toast_timer = 120;
            sfx_play(SFX_SELECT);
            mark_all_dirty();
        }
    } else if (idx == 3) {
        g_reset_confirm = 0;
        sfx_play(SFX_CANCEL);
        g_state = STATE_TITLE;
        mark_all_dirty();
    }
}

static void update_settings(uint32_t kdown, bool touch_down, touchPosition touch) {
    if (kdown & KEY_B) {
        g_reset_confirm = 0;
        sfx_play(SFX_CANCEL);
        g_state = STATE_TITLE;
        mark_all_dirty();
        return;
    }
    if (kdown & KEY_UP) {
        g_settings_sel = (g_settings_sel + 3) % 4;
        g_reset_confirm = 0;
        sfx_play(SFX_CURSOR);
        g_bot_dirty = true;
    } else if (kdown & KEY_DOWN) {
        g_settings_sel = (g_settings_sel + 1) % 4;
        g_reset_confirm = 0;
        sfx_play(SFX_CURSOR);
        g_bot_dirty = true;
    } else if (kdown & KEY_A) {
        execute_settings_item(g_settings_sel);
        return;
    }
    if (touch_down) {
        for (int i = 0; i < 4; i++) {
            if (point_in_rect(touch.px, touch.py, 16, 38 + i * 34, 224, 28)) {
                g_settings_sel = i;
                execute_settings_item(i);
                return;
            }
        }
    }
}

static void update_clear(uint32_t kdown, bool touch_down, touchPosition touch) {
    Difficulty d = (g_game.puzzle_idx < PUZZLE_OFFSET_INTERMEDIATE) ? DIFF_BEGINNER
                 : (g_game.puzzle_idx < PUZZLE_OFFSET_ADVANCED ? DIFF_INTERMEDIATE : DIFF_ADVANCED);
    bool has_next = (g_game.puzzle_idx + 1 < diff_offset(d) + diff_count(d));

    if (has_next && (kdown & (KEY_LEFT | KEY_RIGHT))) {
        g_clear_sel ^= 1;
        sfx_play(SFX_CURSOR);
        g_bot_dirty = true;
    }
    if (kdown & KEY_B) {
        sfx_play(SFX_CANCEL);
        g_state = STATE_STAGE_SELECT;
        mark_all_dirty();
        return;
    }
    if (kdown & KEY_A) {
        if (has_next && g_clear_sel == 0) {
            int next_idx = g_game.puzzle_idx + 1;
            int local = next_idx - diff_offset(d);
            g_stage_page = local / 10;
            g_stage_cursor = local % 10;
            picross_start(&g_game, next_idx);
            g_last_displayed_sec = 0xFFFFFFFF;
            sfx_play(SFX_SELECT);
            g_state = STATE_PLAYING;
            mark_all_dirty();
        } else {
            sfx_play(SFX_SELECT);
            g_state = STATE_STAGE_SELECT;
            mark_all_dirty();
        }
        return;
    }

    if (touch_down) {
        if (has_next) {
            if (point_in_rect(touch.px, touch.py, 16, 154, 106, 28)) {
                int next_idx = g_game.puzzle_idx + 1;
                int local = next_idx - diff_offset(d);
                g_stage_page = local / 10;
                g_stage_cursor = local % 10;
                picross_start(&g_game, next_idx);
                g_last_displayed_sec = 0xFFFFFFFF;
                sfx_play(SFX_SELECT);
                g_state = STATE_PLAYING;
                mark_all_dirty();
            } else if (point_in_rect(touch.px, touch.py, 134, 154, 106, 28)) {
                sfx_play(SFX_SELECT);
                g_state = STATE_STAGE_SELECT;
                mark_all_dirty();
            }
        } else {
            if (point_in_rect(touch.px, touch.py, 48, 154, 160, 28)) {
                sfx_play(SFX_SELECT);
                g_state = STATE_STAGE_SELECT;
                mark_all_dirty();
            }
        }
    }
}

// =========================================================================
// MAIN LOOP
// =========================================================================
int main(void) {
    srand((unsigned int)time(NULL) ^ 0x5A17C3u);

    gfx_init();
    sfx_init();
    save_init_and_load();

    // If first boot (no saved control preference), ask Stylus vs D-Pad+Button first!
    if (!g_save.control_chosen) {
        g_ctrl_sel = 0;
        g_state = STATE_CONTROL_SELECT;
    } else {
        g_state = STATE_TITLE;
    }
    mark_all_dirty();

    while (pmMainLoop()) {
        g_frame_counter++;
        if (g_save_toast_timer > 0) {
            g_save_toast_timer--;
            if (g_save_toast_timer == 0) g_top_dirty = true;
        }

        scanKeys();
        uint32_t kdown = keysDown();
        uint32_t kheld = keysHeld();

        touchPosition touch = { 0 };
        bool touch_held = (kheld & KEY_TOUCH) != 0;
        if (touch_held) {
            touchRead(&touch);
            // Ignore spurious (0,0) reads from DS digitizer lift
            if (touch.px == 0 && touch.py == 0) {
                touch_held = false;
            }
        }
        bool touch_down = touch_held && !g_was_touching;
        g_was_touching = touch_held;

        g_prev_state = g_state;
        switch (g_state) {
            case STATE_CONTROL_SELECT: update_control_select(kdown, touch_down, touch); break;
            case STATE_TITLE:          update_title(kdown, touch_down, touch); break;
            case STATE_STAGE_SELECT:   update_stage_select(kdown, touch_down, touch); break;
            case STATE_PLAYING:        update_playing(kdown, kheld, touch_down, touch_held, touch); break;
            case STATE_PAUSE:          update_pause(kdown, touch_down, touch); break;
            case STATE_SETTINGS:       update_settings(kdown, touch_down, touch); break;
            case STATE_CLEAR:          update_clear(kdown, touch_down, touch); break;
        }

        if (g_top_dirty || g_bot_dirty) {
            switch (g_state) {
                case STATE_CONTROL_SELECT: render_control_select(); break;
                case STATE_TITLE:          render_title(); break;
                case STATE_STAGE_SELECT:   render_stage_select(); break;
                case STATE_PLAYING:
                    if (g_top_dirty) render_playing_top();
                    if (g_bot_dirty) render_playing_bottom();
                    break;
                case STATE_PAUSE:          render_pause(); break;
                case STATE_SETTINGS:       render_settings(); break;
                case STATE_CLEAR:          render_clear(); break;
            }
        }

        swiWaitForVBlank();
        if (g_top_dirty || g_bot_dirty) {
            gfx_present(g_top_dirty, g_bot_dirty);
            g_top_dirty = false;
            g_bot_dirty = false;
        }
        sfx_update();
    }

    return 0;
}
