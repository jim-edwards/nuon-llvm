/*
 * A text console: 30 rows on a 720x480 screen, scrolling.
 *
 * Copyright (c) 2026 Jim Edwards. BSD-3-Clause, see LICENSE.
 */
#include <nuon/dma.h>
#include <nuon/mutil.h>
#include <nuon/mml2d.h>
#include <nuon/msprintf.h>
#include <nuon/video.h>
#include <string.h>
#include "console.h"

#define SCREEN_W 720
#define SCREEN_H 480
#define X0       24
#define Y0       16
#define ROW_H    14
#define COLS     84

#define COL_BACK 0x10808000
#define COL_TEXT 0xEB808000

static mmlSysResources sys_res;
static mmlGC gc;
static mmlDisplayPixmap screen;
static char text[CONSOLE_ROWS][COLS + 1];
static int next_row;
static int fixed_rows;

static void fill(int x, int y, int w, int h)
{
    _DMABiLinear(screen.dmaFlags | DMA_DIRECT_BIT, screen.memP,
                 (w << 16) | x, (h << 16) | y, (void *)COL_BACK);
}

static void draw_row(int r)
{
    int x, y = Y0 + r * ROW_H;

    for (x = 16; x < SCREEN_W - 16; x += 8) {
        fill(x, y, 8, 8);
        fill(x, y + 6, 8, 8);
    }
    DebugWS(screen.dmaFlags, screen.memP, X0, y + 1, COL_TEXT, text[r]);
}

void console_init(void)
{
    int x, y;

    mmlPowerUpGraphics(&sys_res);
    mmlInitGC(&gc, &sys_res);
    mmlInitDisplayPixmaps(&screen, &sys_res, SCREEN_W, SCREEN_H, e888Alpha, 1, 0);
    for (y = 0; y < SCREEN_H; y += 8)
        for (x = 0; x < SCREEN_W; x += 8)
            fill(x, y, 8, 8);
    mmlSimpleVideoSetup(&screen, &sys_res, eTwoTapVideoFilter);
    for (x = 0; x < CONSOLE_ROWS; x++)
        if (text[x][0])
            draw_row(x);
}

void console_close(void)
{
    mmlReleasePixmaps((mmlPixmap *)&screen, &sys_res, 1);
}

void console_fix(int row, const char *line)
{
    if (row < 0 || row >= CONSOLE_ROWS)
        return;
    strncpy(text[row], line, COLS);
    text[row][COLS] = 0;
    draw_row(row);
    if (row >= fixed_rows)
        fixed_rows = row + 1;
    if (next_row < fixed_rows)
        next_row = fixed_rows;
}

void console_line(const char *line)
{
    int r;

    if (next_row >= CONSOLE_ROWS) {
        for (r = fixed_rows; r < CONSOLE_ROWS - 1; r++) {
            memcpy(text[r], text[r + 1], COLS + 1);
            draw_row(r);
        }
        next_row = CONSOLE_ROWS - 1;
    }
    strncpy(text[next_row], line, COLS);
    text[next_row][COLS] = 0;
    draw_row(next_row);
    next_row++;
}
