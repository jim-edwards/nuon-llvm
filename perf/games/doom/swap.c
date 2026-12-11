/*
 * The out-of-line copies of the port's byte swaps, which m_swap.h declares
 * extern inline (GNU C89: inline only), for builds that do not inline
 * them (-O0).
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
unsigned short SwapSHORT(unsigned short s)
{
  return ((s & 0x00ff) << 8) | ((s >> 8) & 0x00ff);
}

unsigned long SwapLONG(unsigned long s)
{
  return ((s & 0x00ff) << 24) | (((s >> 8) & 0x00ff) << 16) |
         (((s >> 16) & 0x00ff) << 8) | ((s >> 24) & 0x00ff);
}
