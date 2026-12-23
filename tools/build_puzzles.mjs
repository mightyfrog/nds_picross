// Nonogram Solver, Uniqueness Validator & C Data Generator for NDS Picross
// Verifies all 110 puzzles (10 Beginner 5x5, 50 Intermediate 10x10, 50 Advanced 15x15)
// Checks that every puzzle has a UNIQUE solution (no ambiguity) and exports C source/header.

import fs from 'fs';
import path from 'path';
import { fileURLToPath } from 'url';
import { BEGINNER_PUZZLES } from './puzzles_beginner.mjs';
import { INTERMEDIATE_PUZZLES } from './puzzles_intermediate.mjs';
import { ADVANCED_PUZZLES } from './puzzles_advanced.mjs';

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const PROJECT_ROOT = path.resolve(__dirname, '..');

// Category enum:
// 0 = 動物 (Animal)
// 1 = 植物 (Plant)
// 2 = 昆虫 (Insect)
// 3 = 魚・水生 (Fish/Aquatic)

// Standard color palette (RGB555-friendly indices 0..15)
// '.' = background (unfilled in puzzle)
// Any non-'.' char in grid is a FILLED puzzle cell, mapped to a rich clear-color!
// Lowercase letters can optionally be background color accents on clear (unfilled in puzzle).
// Let's keep it super clean:
//   '.' = empty cell (clear color: pale cream/white)
//   ' ' = empty cell
//   Upper-case / symbols = FILLED cell with specific reveal color:
//     '#' = dark charcoal/black (outline/eyes/body)
//     'R' = red (apple, ladybug, flower, goldfish)
//     'O' = orange (fox, carrot, goldfish, tiger, monarch)
//     'Y' = yellow (sunflower, bee, chick, banana, star)
//     'G' = green (leaf, frog, cactus, stem, mantis)
//     'L' = light green (sprout, melon, caterpillar)
//     'B' = blue (whale, dolphin, water, morpho, jay)
//     'C' = cyan/sky blue (fish, jellyfish, ice, penguin accent)
//     'P' = pink (sakura, pig, flamingo, peach, tulip)
//     'M' = purple/magenta (grape, hydrangea, beetle, iris)
//     'W' = white/ivory (sheep, rabbit, panda, swan, mushroom)
//     'K' = brown (dog, bear, deer, acorn, beetle, stem)
//     'T' = tan/beige (lion, giraffe, cat, dog, bamboo shoot)
//     'S' = silver/gray (elephant, shark, wolf, seal, koala)
//     'D' = dark brown/navy (outline, dark fur, stag beetle)
//     'E' = emerald/teal (peacock, turtle, dragonfly, beetle)
//   Lowercase letters (optional) = UNFILLED in puzzle, colored background/eye highlight on clear!
//     'w' = white eye/highlight (unfilled in puzzle, white on clear)
//     'c' = water/sky tint (unfilled in puzzle)
//     'g' = grass tint (unfilled in puzzle)

const COLOR_MAP = {
  '.': 0,  // cream/paper background
  '#': 1,  // charcoal
  'R': 2,  // red
  'O': 3,  // orange
  'Y': 4,  // yellow
  'G': 5,  // green
  'L': 6,  // light green
  'B': 7,  // blue
  'C': 8,  // cyan
  'P': 9,  // pink
  'M': 10, // purple
  'W': 11, // pure white
  'K': 12, // brown
  'T': 13, // tan / warm beige
  'S': 14, // gray / silver
  'D': 15, // dark brown / navy
  'E': 5,  // emerald -> green
  'w': 11, // unfilled white highlight
  'c': 8,  // unfilled cyan
  'g': 6,  // unfilled light green
};

function isFilledChar(ch) {
  if (ch === '.' || ch === ' ') return false;
  if (ch >= 'a' && ch <= 'z') return false;
  return true;
}

function getClues(line) {
  const clues = [];
  let run = 0;
  for (let i = 0; i < line.length; i++) {
    if (line[i]) {
      run++;
    } else if (run > 0) {
      clues.push(run);
      run = 0;
    }
  }
  if (run > 0) clues.push(run);
  return clues.length ? clues : [0];
}

// Generate all valid bitmasks (as integer for N <= 15) matching clues for a line of length N
function generateLinePatterns(n, clues) {
  if (clues.length === 1 && clues[0] === 0) return [0];
  const results = [];
  const k = clues.length;
  const suffixMin = new Array(k + 1).fill(0);
  for (let i = k - 1; i >= 0; i--) {
    suffixMin[i] = clues[i] + (i < k - 1 ? 1 + suffixMin[i + 1] : 0);
  }
  function dfs(idx, pos, mask) {
    if (idx === k) {
      results.push(mask);
      return;
    }
    const len = clues[idx];
    const maxStart = n - suffixMin[idx];
    const blockMask = ((1 << len) - 1);
    for (let s = pos; s <= maxStart; s++) {
      dfs(idx + 1, s + len + 1, mask | (blockMask << s));
    }
  }
  dfs(0, 0, 0);
  return results;
}

// Nonogram solver: returns { solutionsCount (capped at 2), pureLogicSolvable, solutions }
function solveNonogram(grid) {
  const n = grid.length;
  const rowClues = [];
  const colClues = [];
  for (let r = 0; r < n; r++) rowClues.push(getClues(grid[r]));
  for (let c = 0; c < n; c++) {
    const col = [];
    for (let r = 0; r < n; r++) col.push(grid[r][c]);
    colClues.push(getClues(col));
  }

  const rowPats = rowClues.map(cl => generateLinePatterns(n, cl));
  const colPats = colClues.map(cl => generateLinePatterns(n, cl));

  // State: known1[r] (bitmask of cells known to be 1), known0[r] (bitmask of cells known to be 0)
  const fullMask = (1 << n) - 1;

  function propagate(k1, k0) {
    let changed = true;
    while (changed) {
      changed = false;
      // Rows
      for (let r = 0; r < n; r++) {
        const must1 = k1[r];
        const must0 = k0[r];
        let and1 = fullMask;
        let and0 = fullMask;
        let count = 0;
        const pats = rowPats[r];
        for (let i = 0; i < pats.length; i++) {
          const p = pats[i];
          if ((p & must1) === must1 && (p & must0) === 0) {
            and1 &= p;
            and0 &= (~p & fullMask);
            count++;
          }
        }
        if (count === 0) return false;
        if ((and1 & ~must1) !== 0 || (and0 & ~must0) !== 0) {
          k1[r] |= and1;
          k0[r] |= and0;
          changed = true;
        }
      }
      // Cols
      for (let c = 0; c < n; c++) {
        const bit = 1 << c;
        let must1 = 0, must0 = 0;
        for (let r = 0; r < n; r++) {
          if (k1[r] & bit) must1 |= (1 << r);
          if (k0[r] & bit) must0 |= (1 << r);
        }
        let and1 = fullMask;
        let and0 = fullMask;
        let count = 0;
        const pats = colPats[c];
        for (let i = 0; i < pats.length; i++) {
          const p = pats[i];
          if ((p & must1) === must1 && (p & must0) === 0) {
            and1 &= p;
            and0 &= (~p & fullMask);
            count++;
          }
        }
        if (count === 0) return false;
        const new1 = and1 & ~must1;
        const new0 = and0 & ~must0;
        if (new1 || new0) {
          for (let r = 0; r < n; r++) {
            if (new1 & (1 << r)) k1[r] |= bit;
            if (new0 & (1 << r)) k0[r] |= bit;
          }
          changed = true;
        }
      }
    }
    return true;
  }

  const initK1 = new Int32Array(n);
  const initK0 = new Int32Array(n);
  if (!propagate(initK1, initK0)) {
    return { solutionsCount: 0, pureLogic: false, solutions: [] };
  }

  let isSolved = true;
  for (let r = 0; r < n; r++) {
    if ((initK1[r] | initK0[r]) !== fullMask) { isSolved = false; break; }
  }
  if (isSolved) {
    return { solutionsCount: 1, pureLogic: true, solutions: [Array.from(initK1)] };
  }

  // Backtrack to verify uniqueness (up to 2 solutions)
  const solutions = [];
  function backtrack(k1, k0) {
    if (solutions.length >= 2) return;
    // Find first unknown cell (prefer row with fewest unknowns)
    let bestR = -1, bestC = -1, bestUnknown = 999;
    for (let r = 0; r < n; r++) {
      const unk = fullMask & ~(k1[r] | k0[r]);
      if (unk) {
        let cnt = 0, tmp = unk;
        while (tmp) { tmp &= tmp - 1; cnt++; }
        if (cnt < bestUnknown) {
          bestUnknown = cnt;
          bestR = r;
          for (let c = 0; c < n; c++) {
            if (unk & (1 << c)) { bestC = c; break; }
          }
        }
      }
    }
    if (bestR === -1) {
      solutions.push(Array.from(k1));
      return;
    }
    // Try 1 then 0
    for (const val of [1, 0]) {
      const nk1 = new Int32Array(k1);
      const nk0 = new Int32Array(k0);
      if (val === 1) nk1[bestR] |= (1 << bestC);
      else nk0[bestR] |= (1 << bestC);
      if (propagate(nk1, nk0)) {
        backtrack(nk1, nk0);
      }
      if (solutions.length >= 2) return;
    }
  }

  backtrack(initK1, initK0);
  return { solutionsCount: solutions.length, pureLogic: false, solutions };
}

// If a puzzle has multiple solutions, find the minimal 1 or 2-cell tweak in the ambiguous cells
// to break the switching component while preserving the visual artwork!
function fixAmbiguityIfNeeded(puzzle, size) {
  let rows = puzzle.art.map(s => s.split(''));
  const toGrid = (rs) => rs.map(row => row.map(ch => isFilledChar(ch) ? 1 : 0));

  let res = solveNonogram(toGrid(rows));
  if (res.solutionsCount === 1) {
    return { rows, pureLogic: res.pureLogic, tweaked: 0 };
  }

  // Determine dominant color in artwork for adding a pixel if needed
  const freq = {};
  for (const r of rows) for (const ch of r) if (isFilledChar(ch)) freq[ch] = (freq[ch] || 0) + 1;
  let domColor = '#';
  let maxF = 0;
  for (const [ch, f] of Object.entries(freq)) {
    if (f > maxF) { maxF = f; domColor = ch; }
  }

  const getNeighborColor = (r, c) => {
    const dirs = [[-1,0],[1,0],[0,-1],[0,1],[-1,-1],[-1,1],[1,-1],[1,1]];
    for (const [dr, dc] of dirs) {
      const nr = r + dr, nc = c + dc;
      if (nr >= 0 && nr < size && nc >= 0 && nc < size && isFilledChar(rows[nr][nc])) {
        return rows[nr][nc];
      }
    }
    return domColor;
  };

  // Iterative minimal repair (up to 6 single-cell adjustments among differing cells between solutions[0] and solutions[1])
  for (let step = 1; step <= 6; step++) {
    if (res.solutions.length < 2) break;
    const s0 = res.solutions[0];
    const s1 = res.solutions[1];
    const diffCells = [];
    for (let r = 0; r < size; r++) {
      const diff = s0[r] ^ s1[r];
      for (let c = 0; c < size; c++) {
        if (diff & (1 << c)) diffCells.push([r, c]);
      }
    }
    // Also consider cells adjacent to diffCells that share row or col
    const candidates = new Map();
    for (const [r, c] of diffCells) {
      candidates.set(`${r},${c}`, [r, c, 0]);
    }
    for (const [r, c] of diffCells) {
      for (let k = 0; k < size; k++) {
        if (!candidates.has(`${r},${k}`)) candidates.set(`${r},${k}`, [r, k, 1]);
        if (!candidates.has(`${k},${c}`)) candidates.set(`${k},${c}`, [k, c, 1]);
      }
    }
    const candList = Array.from(candidates.values()).sort((a, b) => a[2] - b[2]);

    let foundUnique = false;
    let bestPure = null;
    let bestUnique = null;

    for (const [r, c] of candList) {
      const orig = rows[r][c];
      rows[r][c] = isFilledChar(orig) ? '.' : getNeighborColor(r, c);
      const testRes = solveNonogram(toGrid(rows));
      if (testRes.solutionsCount === 1) {
        if (testRes.pureLogic) {
          bestPure = [r, c, rows[r][c]];
          rows[r][c] = orig;
          break;
        } else if (!bestUnique) {
          bestUnique = [r, c, rows[r][c]];
        }
      }
      rows[r][c] = orig;
    }

    if (bestPure) {
      rows[bestPure[0]][bestPure[1]] = bestPure[2];
      return { rows, pureLogic: true, tweaked: step };
    }
    if (bestUnique) {
      rows[bestUnique[0]][bestUnique[1]] = bestUnique[2];
      return { rows, pureLogic: false, tweaked: step };
    }

    // Otherwise greedily pick a diff cell that reduces ambiguity (flip one diff cell)
    if (diffCells.length > 0) {
      // Pick diff cell that is currently empty if possible (adding 1 pixel breaks switching)
      let picked = diffCells[0];
      for (const [r, c] of diffCells) {
        if (!isFilledChar(rows[r][c])) { picked = [r, c]; break; }
      }
      const [r, c] = picked;
      rows[r][c] = isFilledChar(rows[r][c]) ? '.' : getNeighborColor(r, c);
      res = solveNonogram(toGrid(rows));
      if (res.solutionsCount === 1) {
        return { rows, pureLogic: res.pureLogic, tweaked: step };
      }
    }
  }

  return { rows, pureLogic: res.pureLogic, tweaked: -1, solutionsCount: res.solutionsCount };
}

function validateAndProcess(list, expectedCount, expectedSize, label) {
  if (list.length !== expectedCount) {
    throw new Error(`${label}: expected ${expectedCount} puzzles, got ${list.length}`);
  }
  const processed = [];
  let pureCount = 0;
  let tweakedCount = 0;
  let failed = [];

  for (let i = 0; i < list.length; i++) {
    const p = list[i];
    if (p.art.length !== expectedSize) {
      throw new Error(`${label} #${i + 1} (${p.name}): height ${p.art.length} != ${expectedSize}`);
    }
    for (let r = 0; r < expectedSize; r++) {
      if (p.art[r].length !== expectedSize) {
        throw new Error(`${label} #${i + 1} (${p.name}) row ${r}: width ${p.art[r].length} != ${expectedSize}`);
      }
    }
    const fixed = fixAmbiguityIfNeeded(p, expectedSize);
    if (fixed.tweaked < 0) {
      failed.push(`#${i + 1} ${p.name} (solutions=${fixed.solutionsCount})`);
    } else {
      if (fixed.pureLogic) pureCount++;
      if (fixed.tweaked > 0) tweakedCount++;
    }
    const grid = fixed.rows.map(row => row.map(ch => isFilledChar(ch) ? 1 : 0));
    const colors = fixed.rows.map(row => row.map(ch => COLOR_MAP[ch] ?? 1));

    // Check max clue count
    let maxRowClues = 0, maxColClues = 0;
    for (let r = 0; r < expectedSize; r++) {
      maxRowClues = Math.max(maxRowClues, getClues(grid[r]).length);
    }
    for (let c = 0; c < expectedSize; c++) {
      const col = [];
      for (let r = 0; r < expectedSize; r++) col.push(grid[r][c]);
      maxColClues = Math.max(maxColClues, getClues(col).length);
    }

    processed.push({
      name: p.name,
      category: p.category,
      size: expectedSize,
      grid,
      colors,
      maxRowClues,
      maxColClues,
      pureLogic: fixed.pureLogic,
    });
  }

  console.log(`[${label}] ${list.length} puzzles verified | Pure-logic: ${pureCount}/${list.length} | Auto-disambiguated: ${tweakedCount} | Failed: ${failed.length}`);
  if (failed.length > 0) {
    console.error('FAILED PUZZLES:', failed);
    process.exit(1);
  }
  return processed;
}

const beg = validateAndProcess(BEGINNER_PUZZLES, 10, 5, 'BEGINNER (5x5)');
const mid = validateAndProcess(INTERMEDIATE_PUZZLES, 50, 10, 'INTERMEDIATE (10x10)');
const adv = validateAndProcess(ADVANCED_PUZZLES, 50, 15, 'ADVANCED (15x15)');

const allPuzzles = [...beg, ...mid, ...adv];
console.log(`Total puzzles: ${allPuzzles.length}`);

// Check unique names
const namesSet = new Set();
for (const p of allPuzzles) {
  if (namesSet.has(p.name)) {
    console.warn(`Duplicate name warning: ${p.name}`);
  }
  namesSet.add(p.name);
}

// Compute max clues per tier
const maxBegC = Math.max(...beg.map(p => Math.max(p.maxRowClues, p.maxColClues)));
const maxMidC = Math.max(...mid.map(p => Math.max(p.maxRowClues, p.maxColClues)));
const maxAdvC = Math.max(...adv.map(p => Math.max(p.maxRowClues, p.maxColClues)));
console.log(`Max clue count -> Beginner: ${maxBegC}, Intermediate: ${maxMidC}, Advanced: ${maxAdvC}`);

// Emit C header and source
const headerContent = `#ifndef PUZZLES_DATA_H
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
`;

let srcLines = [];
srcLines.push('#include "puzzles_data.h"');
srcLines.push('');
srcLines.push('const PuzzleData g_puzzles[PUZZLE_COUNT_TOTAL] = {');

function escapeUtf8C(str) {
  const buf = Buffer.from(str, 'utf8');
  let out = '"';
  for (const byte of buf) {
    if (byte >= 0x20 && byte <= 0x7E && byte !== 0x22 && byte !== 0x5C) {
      out += String.fromCharCode(byte);
    } else {
      out += '\\x' + byte.toString(16).padStart(2, '0');
    }
  }
  out += '"';
  return out;
}

for (let i = 0; i < allPuzzles.length; i++) {
  const p = allPuzzles[i];
  const rowMasks = [];
  for (let r = 0; r < 15; r++) {
    let m = 0;
    if (r < p.size) {
      for (let c = 0; c < p.size; c++) {
        if (p.grid[r][c]) m |= (1 << c);
      }
    }
    rowMasks.push('0x' + m.toString(16).padStart(4, '0'));
  }
  const colorBytes = new Uint8Array(113);
  for (let r = 0; r < p.size; r++) {
    for (let c = 0; c < p.size; c++) {
      const idx = r * p.size + c;
      const col = p.colors[r][c] & 0x0F;
      if (idx & 1) colorBytes[idx >> 1] |= (col << 4);
      else colorBytes[idx >> 1] |= col;
    }
  }
  const usedBytes = Math.ceil((p.size * p.size) / 2);
  const colHex = [];
  for (let b = 0; b < usedBytes; b++) {
    colHex.push('0x' + colorBytes[b].toString(16).padStart(2, '0'));
  }

  srcLines.push(`  /* #${i} ${p.name} (${p.size}x${p.size}) */`);
  srcLines.push(`  { ${escapeUtf8C(p.name)}, ${p.category}, ${p.size}, { ${rowMasks.join(', ')} }, { ${colHex.join(', ')} } },`);
}

srcLines.push('};');
srcLines.push('');

fs.writeFileSync(path.join(PROJECT_ROOT, 'include', 'puzzles_data.h'), headerContent, 'utf8');
fs.writeFileSync(path.join(PROJECT_ROOT, 'source', 'puzzles_data.c'), srcLines.join('\n'), 'utf8');

// Also dump all puzzle names to a manifest text file for Japanese bitmap font baking
const namesText = allPuzzles.map(p => p.name).join('\n');
fs.writeFileSync(path.join(__dirname, 'puzzle_names.txt'), namesText, 'utf8');

console.log('Successfully generated include/puzzles_data.h, source/puzzles_data.c, and tools/puzzle_names.txt!');
