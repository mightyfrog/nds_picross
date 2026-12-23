#ifndef SAVE_H
#define SAVE_H

#include <stdint.h>
#include <stdbool.h>
#include "puzzles_data.h"

#define SAVE_MAGIC 0x4349504E  // "NPIC"
#define SAVE_VERSION 1

typedef enum {
    CTRL_STYLUS = 0,
    CTRL_BUTTON = 1
} ControlMode;

typedef enum {
    RULE_NORMAL = 0, // Mistake notifies & adds time penalty (Picross DS Normal)
    RULE_FREE   = 1  // No mistake notification (Picross DS Free)
} RuleMode;

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint8_t  control_chosen; // 0 = first boot (ask user!), 1 = saved preference
    uint8_t  control_mode;   // ControlMode
    uint8_t  rule_mode;      // RuleMode
    uint8_t  reserved[3];
    uint8_t  cleared[PUZZLE_COUNT_TOTAL];        // 0 = not cleared, 1 = cleared
    uint16_t best_time_sec[PUZZLE_COUNT_TOTAL];  // Best clear time in seconds (0 = none, max 5999)
    uint32_t checksum;
} SaveData;

extern SaveData g_save;
extern bool g_fat_available;
extern bool g_save_ok;

void save_init_and_load(void);
bool save_write(void);
void save_reset_progress(void);
int  save_count_cleared(Difficulty diff);

#endif // SAVE_H
