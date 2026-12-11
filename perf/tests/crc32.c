/*
 * CRC-32 of a buffer, by table and bit by bit: loads, shifts, xors and a
 * tight loop.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "perf.h"

/* PERF_EXPECT 35eaa421 */

static u32 table[256];
static u8 data[4096];

void perf_setup(void)
{
  u32 i, x = 12345;
  for (i = 0; i < sizeof(data); i++) {
    x = x * 1103515245u + 12345u;
    data[i] = (u8)(x >> 16);
  }
}

static void make_table(void)
{
  u32 i, j, c;
  for (i = 0; i < 256; i++) {
    c = i;
    for (j = 0; j < 8; j++)
      c = (c & 1) ? 0xedb88320u ^ (c >> 1) : c >> 1;
    table[i] = c;
  }
}

static u32 crc_table(const u8 *p, u32 n, u32 crc)
{
  crc = ~crc;
  while (n--)
    crc = table[(crc ^ *p++) & 0xff] ^ (crc >> 8);
  return ~crc;
}

static u32 crc_bits(const u8 *p, u32 n, u32 crc)
{
  u32 k;
  crc = ~crc;
  while (n--) {
    crc ^= *p++;
    for (k = 0; k < 8; k++)
      crc = (crc >> 1) ^ (0xedb88320u & -(crc & 1));
  }
  return ~crc;
}

u32 perf_run(void)
{
  u32 h = HASH0, i;
  make_table();
  for (i = 0; i < 4; i++)
    MIX(h, crc_table(data, sizeof(data), i));
  MIX(h, crc_bits(data, 1024, h));
  return h;
}
