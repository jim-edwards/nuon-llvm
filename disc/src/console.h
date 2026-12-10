/*
 * A text console: fixed rows at the top, a scrolling log below.
 *
 * Copyright (c) 2026 Jim Edwards. BSD-3-Clause, see LICENSE.
 */
#ifndef LINK_CONSOLE_H
#define LINK_CONSOLE_H

#define CONSOLE_ROWS 30

void console_init(void);

/* Give the screen's memory back (console_init sets it up again, with the
   text it had). */
void console_close(void);

/* Set a fixed row (rows 0..n stay put; the log scrolls below them). */
void console_fix(int row, const char *line);

/* Append a line to the scrolling log. */
void console_line(const char *line);

#endif
