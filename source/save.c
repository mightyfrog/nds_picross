#include "save.h"
#include <fat.h>
#include <stdio.h>
#include <string.h>

#define SAVE_FILENAME "picross_ds.sav"

SaveData g_save;
bool g_fat_available = false;
bool g_save_ok = false;

static uint32_t compute_checksum(const SaveData* s) {
    const uint8_t* p = (const uint8_t*)s;
    size_t len = sizeof(SaveData) - sizeof(uint32_t);
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < len; i++) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

static void save_set_defaults(void) {
    memset(&g_save, 0, sizeof(g_save));
    g_save.magic = SAVE_MAGIC;
    g_save.version = SAVE_VERSION;
    g_save.control_chosen = 0; // Prompt user on first boot!
    g_save.control_mode = CTRL_STYLUS;
    g_save.rule_mode = RULE_NORMAL;
    g_save.checksum = compute_checksum(&g_save);
}

void save_init_and_load(void) {
    save_set_defaults();
    g_fat_available = fatInitDefault();
    g_save_ok = false;

    if (!g_fat_available) {
        return;
    }

    FILE* fp = fopen(SAVE_FILENAME, "rb");
    if (!fp) {
        fp = fopen("/" SAVE_FILENAME, "rb");
    }
    if (!fp) {
        return;
    }

    SaveData tmp;
    size_t rd = fread(&tmp, 1, sizeof(tmp), fp);
    fclose(fp);

    if (rd == sizeof(tmp) &&
        tmp.magic == SAVE_MAGIC &&
        tmp.version == SAVE_VERSION &&
        tmp.checksum == compute_checksum(&tmp)) {
        if (tmp.control_mode > CTRL_BUTTON) tmp.control_mode = CTRL_STYLUS;
        if (tmp.rule_mode > RULE_FREE) tmp.rule_mode = RULE_NORMAL;
        g_save = tmp;
        g_save_ok = true;
    }
}

bool save_write(void) {
    g_save.magic = SAVE_MAGIC;
    g_save.version = SAVE_VERSION;
    g_save.checksum = compute_checksum(&g_save);

    if (!g_fat_available) {
        g_save_ok = false;
        return false;
    }

    FILE* fp = fopen(SAVE_FILENAME, "wb");
    if (!fp) {
        fp = fopen("/" SAVE_FILENAME, "wb");
    }
    if (!fp) {
        g_save_ok = false;
        return false;
    }

    size_t wr = fwrite(&g_save, 1, sizeof(g_save), fp);
    fflush(fp);
    fclose(fp);

    g_save_ok = (wr == sizeof(g_save));
    return g_save_ok;
}

void save_reset_progress(void) {
    memset(g_save.cleared, 0, sizeof(g_save.cleared));
    memset(g_save.best_time_sec, 0, sizeof(g_save.best_time_sec));
    save_write();
}

int save_count_cleared(Difficulty diff) {
    int start = 0, count = 0;
    if (diff == DIFF_BEGINNER) {
        start = PUZZLE_OFFSET_BEGINNER;
        count = PUZZLE_COUNT_BEGINNER;
    } else if (diff == DIFF_INTERMEDIATE) {
        start = PUZZLE_OFFSET_INTERMEDIATE;
        count = PUZZLE_COUNT_INTERMEDIATE;
    } else {
        start = PUZZLE_OFFSET_ADVANCED;
        count = PUZZLE_COUNT_ADVANCED;
    }
    int c = 0;
    for (int i = 0; i < count; i++) {
        if (g_save.cleared[start + i]) c++;
    }
    return c;
}
