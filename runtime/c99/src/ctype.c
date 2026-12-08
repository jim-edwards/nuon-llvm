/*===-- ctype.c - C99 ctype functions the NUON SDK lacks ------------------===*
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 *
 *===----------------------------------------------------------------------===*/

#include <ctype.h>

int isblank(int c) { return c == ' ' || c == '\t'; }
