/*
 * A bytecode interpreter: a dense switch in a loop, a value stack in
 * memory, and a small program (nested loops summing and branching) to run.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "perf.h"

/* PERF_EXPECT 7a2303de */

enum op {
  PUSH, LOAD, STORE, ADD, SUB, MUL, AND, XOR, SHL, SHR, DUP, DROP, SWAP,
  JMP, JZ, JNZ, LT, INC, DEC, HALT
};

static u8 code[64];
static s32 vars[8];

/* for (i = 0; i < 150; i++) for (j = 0; j < 20; j++) acc = (acc * 3 ^ j) + i; */
static const u8 program[] = {
  PUSH, 0, STORE, 0,                       /* i = 0 */
  /* 4 */ PUSH, 0, STORE, 1,               /* j = 0 */
  /* 8 */ LOAD, 2, PUSH, 3, MUL, LOAD, 1, XOR, LOAD, 0, ADD, STORE, 2,
  /* 21 */ LOAD, 1, INC, DUP, STORE, 1, PUSH, 20, LT, JNZ, 8,
  /* 32 */ LOAD, 0, INC, DUP, STORE, 0, PUSH, 150, LT, JNZ, 4,
  /* 43 */ HALT
};

void perf_setup(void)
{
  unsigned i;
  for (i = 0; i < sizeof(program); i++)
    code[i] = program[i];
}

static s32 run(void)
{
  s32 stack[16];
  int sp = 0, pc = 0;
  s32 a, b;
  for (;;) {
    switch (code[pc++]) {
    case PUSH: stack[sp++] = code[pc++]; break;
    case LOAD: stack[sp++] = vars[code[pc++]]; break;
    case STORE: vars[code[pc++]] = stack[--sp]; break;
    case ADD: b = stack[--sp]; a = stack[--sp]; stack[sp++] = a + b; break;
    case SUB: b = stack[--sp]; a = stack[--sp]; stack[sp++] = a - b; break;
    case MUL: b = stack[--sp]; a = stack[--sp]; stack[sp++] = (s32)((u32)a * (u32)b); break;
    case AND: b = stack[--sp]; a = stack[--sp]; stack[sp++] = a & b; break;
    case XOR: b = stack[--sp]; a = stack[--sp]; stack[sp++] = a ^ b; break;
    case SHL: b = stack[--sp]; a = stack[--sp]; stack[sp++] = (s32)((u32)a << (b & 31)); break;
    case SHR: b = stack[--sp]; a = stack[--sp]; stack[sp++] = (s32)((u32)a >> (b & 31)); break;
    case DUP: a = stack[sp - 1]; stack[sp++] = a; break;
    case DROP: sp--; break;
    case SWAP: a = stack[sp - 1]; stack[sp - 1] = stack[sp - 2]; stack[sp - 2] = a; break;
    case JMP: pc = code[pc]; break;
    case JZ: a = stack[--sp]; pc = a ? pc + 1 : code[pc]; break;
    case JNZ: a = stack[--sp]; pc = a ? code[pc] : pc + 1; break;
    case LT: b = stack[--sp]; a = stack[--sp]; stack[sp++] = a < b; break;
    case INC: stack[sp - 1]++; break;
    case DEC: stack[sp - 1]--; break;
    case HALT: return vars[2];
    default: return -1;
    }
  }
}

u32 perf_run(void)
{
  u32 h = HASH0;
  vars[2] = 1;
  MIX(h, run());
  MIX(h, vars[0] + vars[1]);
  return h;
}
