# Generates 12x12 Japanese + ASCII 1-bit bitmap font for Nintendo DS
# Uses MS Gothic via .NET System.Drawing (built into Windows)

param(
    [string]$ProjectRoot = (Split-Path -Parent $PSScriptRoot)
)

Add-Type -AssemblyName System.Drawing

$namesFile = Join-Path $ProjectRoot "tools\puzzle_names.txt"
$puzzleNames = Get-Content -Path $namesFile -Encoding UTF8 -Raw
$mainSrcFile = Join-Path $ProjectRoot "source\main.c"
$mainSrcText = if (Test-Path $mainSrcFile) { Get-Content -Path $mainSrcFile -Encoding UTF8 -Raw } else { "" }

# All UI strings used in the game (comprehensive set so no glyph is ever missing)
$uiText = @"
ピクロスＤＳ ピクロス 動植物 昆虫 魚類 水生 生き物 図鑑 コレクション
初級 中級 上級 難易度 選択 ステージ ページ クリア 達成 合計 完了 未クリア
操作方法 を えらんでください 選んでください 最初に プレイする
スタイラス操作 タッチペン 十字キー＋ボタン操作 ボタン操作
あとから 設定 で 変更 できます 保存 しました セーブ ロード 完了
ノーマルルール フリールール ミス 判定 あり なし 時間 ペナルティ
タイム 経過時間 ベスト 記録 新記録 おめでとう！ 掘り出したもの
動物 植物 魚・水生 すべて の ステージ を クリア しました！
つぎへ 次へ もどる 戻る 再開 やり直す 最初から タイトル へ ポーズ メニュー
塗る バツ 消す 拡大 縮小 ズーム 全体 ヒント ルーレット 設定 決定 キャンセル
押す タッチ ドラッグ 移動 切替 切り替え 操作 ガイド ヘルプ 説明
上 下 左 右 十字キー ボタンを押しながら 画面 左側 アイコン
開始 スタート 遊ぶ プレイ 続ける 終了 確認 はい いいえ
保存先 なし メモリ 動作中 自動 消去 リセット 全記録
０１２３４５６７８９：／＋－・！？（）「」『』【】×○●■□▲▼◀▶★☆♪→←↑↓、。，．…〜～
ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789
!"#$%&'()*+,-./:;<=>?@[\]^_`{|}~
あいうえおかきくけこさしすせそたちつてとなにぬねのはひふへほまみむめもやゆよらりるれろわをん
ぁぃぅぇぉっゃゅょがぎぐげござじずぜぞだぢづでどばびぶべぼぱぴぷぺぽ
アイウエオカキクケコサシスセソタチツテトナニヌネノハヒフヘホマミムメモヤユヨラリルレロワヲン
ァィゥェォッャュョガギグゲゴザジズゼゾダヂヅデドバビブベボパピプペポヴー
"@

$allText = $uiText + "`n" + $puzzleNames + "`n" + $mainSrcText

# Collect unique sorted Unicode codepoints (excluding CR/LF/TAB)
$cpSet = New-Object 'System.Collections.Generic.SortedSet[int]'
foreach ($ch in $allText.ToCharArray()) {
    $code = [int][char]$ch
    if ($code -ge 0x20 -and $code -ne 0xFEFF) {
        [void]$cpSet.Add($code)
    }
}

Write-Output "Total unique glyphs to bake: $($cpSet.Count)"

$font = New-Object System.Drawing.Font("MS Gothic", 12, [System.Drawing.FontStyle]::Regular, [System.Drawing.GraphicsUnit]::Pixel)
$bmp = New-Object System.Drawing.Bitmap(16, 16, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
$g = [System.Drawing.Graphics]::FromImage($bmp)
$g.TextRenderingHint = [System.Drawing.Text.TextRenderingHint]::SingleBitPerPixelGridFit
$g.Clear([System.Drawing.Color]::Black)
$brush = [System.Drawing.Brushes]::White
$sf = [System.Drawing.StringFormat]::GenericTypographic
$sf.FormatFlags = [System.Drawing.StringFormatFlags]::MeasureTrailingSpaces

$glyphEntries = New-Object System.Collections.Generic.List[string]

foreach ($cp in $cpSet) {
    $str = [char]$cp
    $isHalf = ($cp -lt 0x80)
    $adv = if ($isHalf) { 6 } else { 12 }

    $g.Clear([System.Drawing.Color]::Black)
    if ($cp -ne 0x20 -and $cp -ne 0x3000) {
        $g.DrawString($str, $font, $brush, 0, 0, $sf)
    }

    # Extract 12 rows of 12 bits (MSB = x=0)
    $rows = @()
    for ($y = 0; $y -lt 12; $y++) {
        $bits = 0
        for ($x = 0; $x -lt 12; $x++) {
            $px = $bmp.GetPixel($x, $y)
            if ($px.R -gt 128) {
                $bits = $bits -bor (1 -shl (11 - $x))
            }
        }
        $rows += ("0x{0:X3}" -f $bits)
    }

    $rowStr = $rows -join ","
    $glyphEntries.Add("    { 0x$("{0:X4}" -f $cp), $adv, { $rowStr } },")
}

$g.Dispose()
$bmp.Dispose()
$font.Dispose()

$header = @"
#ifndef JP_FONT_H
#define JP_FONT_H

#include <stdint.h>

typedef struct {
    uint16_t codepoint;
    uint8_t advance;
    uint16_t rows[12]; // 12-bit row mask, bit 11 = leftmost pixel
} JpGlyph;

extern const JpGlyph g_jp_font[];
extern const int g_jp_font_count;

const JpGlyph* jp_font_find(uint16_t cp);

#endif // JP_FONT_H
"@

$sourceLines = New-Object System.Collections.Generic.List[string]
$sourceLines.Add('#include "jp_font.h"')
$sourceLines.Add('')
$sourceLines.Add("const int g_jp_font_count = $($cpSet.Count);")
$sourceLines.Add('')
$sourceLines.Add('const JpGlyph g_jp_font[] = {')
foreach ($e in $glyphEntries) {
    $sourceLines.Add($e)
}
$sourceLines.Add('};')
$sourceLines.Add('')
$sourceLines.Add('const JpGlyph* jp_font_find(uint16_t cp) {')
$sourceLines.Add('    int lo = 0, hi = g_jp_font_count - 1;')
$sourceLines.Add('    while (lo <= hi) {')
$sourceLines.Add('        int mid = (lo + hi) >> 1;')
$sourceLines.Add('        uint16_t m = g_jp_font[mid].codepoint;')
$sourceLines.Add('        if (m == cp) return &g_jp_font[mid];')
$sourceLines.Add('        if (m < cp) lo = mid + 1;')
$sourceLines.Add('        else hi = mid - 1;')
$sourceLines.Add('    }')
$sourceLines.Add('    return 0;')
$sourceLines.Add('}')

[System.IO.File]::WriteAllText((Join-Path $ProjectRoot "include\jp_font.h"), $header, (New-Object System.Text.UTF8Encoding($false)))
[System.IO.File]::WriteAllText((Join-Path $ProjectRoot "source\jp_font.c"), ($sourceLines -join "`n"), (New-Object System.Text.UTF8Encoding($false)))

Write-Output "Generated include/jp_font.h and source/jp_font.c successfully!"
