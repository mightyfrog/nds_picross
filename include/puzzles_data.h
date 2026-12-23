#ifndef PUZZLES_DATA_H
#define PUZZLES_DATA_H

#include <stdint.h>

#define PUZZLE_COUNT_BEGINNER     10
#define PUZZLE_COUNT_INTERMEDIATE 50
#define PUZZLE_COUNT_ADVANCED     50
#define PUZZLE_COUNT_TOTAL        110

#define PUZZLE_OFFSET_BEGINNER     0
#define PUZZLE_OFFSET_INTERMEDIATE 10
#define PUZZLE_OFFSET_ADVANCED     60

typedef enum {
    DIFF_BEGINNER = 0,
    DIFF_INTERMEDIATE = 1,
    DIFF_ADVANCED = 2
} Difficulty;

typedef enum {
    CAT_ANIMAL = 0,
    CAT_PLANT  = 1,
    CAT_INSECT = 2,
    CAT_FISH   = 3
} PuzzleCategory;

typedef struct {
    const char* name;         // UTF-8 Japanese name
    uint8_t category;         // PuzzleCategory
    uint8_t size;             // 5, 10, or 15
    uint16_t rows[15];        // bit c (0..size-1) = 1 if filled
    uint8_t colors[113];      // 4-bit color index per cell (2 cells per byte, up to 225 cells -> 113 bytes)
} PuzzleData;

extern const PuzzleData g_puzzles[PUZZLE_COUNT_TOTAL];

static inline int puzzle_get_cell(const PuzzleData* p, int r, int c) {
    return (p->rows[r] >> c) & 1;
}

static inline uint8_t puzzle_get_color(const PuzzleData* p, int r, int c) {
    int idx = r * p->size + c;
    uint8_t b = p->colors[idx >> 1];
    return (idx & 1) ? ((b >> 4) & 0x0F) : (b & 0x0F);
}

#endif // PUZZLES_DATA_H
