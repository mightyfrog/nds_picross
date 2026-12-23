#include "sfx.h"
#include <nds.h>
#include <stdint.h>

typedef struct {
    uint16_t freq;     // Hz, 0 = rest
    uint8_t  frames;   // duration in VBlanks (60fps)
    uint8_t  vol;      // 0..127
    DutyCycle duty;
} NoteStep;

static const NoteStep s_seq_cursor[]    = { { 880,  2, 40, DutyCycle_25 } };
static const NoteStep s_seq_select[]    = { { 660,  3, 65, DutyCycle_50 }, { 990, 5, 70, DutyCycle_50 } };
static const NoteStep s_seq_cancel[]    = { { 440,  3, 55, DutyCycle_50 }, { 330, 5, 55, DutyCycle_50 } };
static const NoteStep s_seq_fill[]      = { { 523,  2, 70, DutyCycle_50 }, { 784, 3, 65, DutyCycle_25 } };
static const NoteStep s_seq_mark_x[]    = { { 420,  2, 50, DutyCycle_12 } };
static const NoteStep s_seq_erase[]     = { { 360,  2, 45, DutyCycle_25 } };
static const NoteStep s_seq_line_done[] = { { 784,  4, 65, DutyCycle_50 }, { 1046, 6, 75, DutyCycle_50 } };
static const NoteStep s_seq_mistake[]   = { { 185,  8, 85, DutyCycle_50 }, { 147, 14, 85, DutyCycle_50 } };
static const NoteStep s_seq_hint[]      = { { 587,  3, 65, DutyCycle_25 }, { 880, 3, 65, DutyCycle_25 }, { 1175, 6, 75, DutyCycle_50 } };
static const NoteStep s_seq_clear[]     = {
    { 523,  7, 80, DutyCycle_50 },
    { 659,  7, 80, DutyCycle_50 },
    { 784,  7, 80, DutyCycle_50 },
    { 1046, 12, 85, DutyCycle_50 },
    { 784,  6, 70, DutyCycle_50 },
    { 1046, 24, 90, DutyCycle_50 },
};

static const NoteStep* s_cur_seq = NULL;
static int s_seq_len = 0;
static int s_seq_idx = 0;
static int s_step_timer = 0;
static int s_channel = -1;

void sfx_init(void) {
    soundEnable();
    s_cur_seq = NULL;
    s_seq_len = 0;
    s_seq_idx = 0;
    s_step_timer = 0;
    s_channel = -1;
}

static void sfx_stop_channel(void) {
    if (s_channel >= 0) {
        soundKill(s_channel);
        s_channel = -1;
    }
}

static void start_step(void) {
    sfx_stop_channel();
    if (!s_cur_seq || s_seq_idx >= s_seq_len) {
        s_cur_seq = NULL;
        return;
    }
    const NoteStep* st = &s_cur_seq[s_seq_idx];
    s_step_timer = st->frames;
    if (st->freq > 0 && st->vol > 0) {
        s_channel = soundPlayPSG(st->duty, st->freq, st->vol, 64);
    }
}

void sfx_play(SfxId id) {
    switch (id) {
        case SFX_CURSOR:    s_cur_seq = s_seq_cursor;    s_seq_len = 1; break;
        case SFX_SELECT:    s_cur_seq = s_seq_select;    s_seq_len = 2; break;
        case SFX_CANCEL:    s_cur_seq = s_seq_cancel;    s_seq_len = 2; break;
        case SFX_FILL:      s_cur_seq = s_seq_fill;      s_seq_len = 2; break;
        case SFX_MARK_X:    s_cur_seq = s_seq_mark_x;    s_seq_len = 1; break;
        case SFX_ERASE:     s_cur_seq = s_seq_erase;     s_seq_len = 1; break;
        case SFX_LINE_DONE: s_cur_seq = s_seq_line_done; s_seq_len = 2; break;
        case SFX_MISTAKE:   s_cur_seq = s_seq_mistake;   s_seq_len = 2; break;
        case SFX_HINT:      s_cur_seq = s_seq_hint;      s_seq_len = 3; break;
        case SFX_CLEAR:     s_cur_seq = s_seq_clear;     s_seq_len = 6; break;
        default: return;
    }
    s_seq_idx = 0;
    start_step();
}

void sfx_update(void) {
    if (!s_cur_seq) return;
    if (--s_step_timer <= 0) {
        s_seq_idx++;
        start_step();
    }
}
