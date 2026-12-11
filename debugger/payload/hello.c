/*
 * A linkboot payload: says hello on the tty and returns its argument + 1.
 *
 * Copyright (c) 2026 Jim Edwards. BSD-3-Clause, see LICENSE.
 */
#include <nuon/bios.h>

long lb_entry(long tty, long arg)
{
    static const char msg[] = "hello from a payload\r\n";
    int err = 0;

    _FileWrite(tty, (char *)msg, sizeof msg - 1, &err);
    return arg + 1;
}
