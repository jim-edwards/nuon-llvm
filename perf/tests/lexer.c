/*
 * A tokenizer for a C-like language: character classes, a switch on the
 * current character, keyword lookup and number parsing.
 *
 * Part of the nuon-llvm project, under the Apache License v2.0 with LLVM
 * Exceptions. See the LICENSE file for license information.
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */
#include "perf.h"

/* PERF_EXPECT 352cef45 */

static const char source[] =
  "int main(int argc, char **argv) {\n"
  "  int i, total = 0; /* sum things */\n"
  "  for (i = 0; i < argc; i++) {\n"
  "    if (argv[i][0] == '-' && argv[i][1] != 0x2d)\n"
  "      total += i * 42 + (total >> 2);\n"
  "    else while (total > 1000) total -= 0x3e8;\n"
  "  }\n"
  "  return total == 7 ? 1 : total != 8 || i <= 3;\n"
  "}\n";

enum { T_ID = 1, T_KW, T_NUM, T_CHR, T_OP, T_PUNCT };
static const char *keywords[] = {"int", "char", "for", "if", "else",
                                 "while", "return", 0};

void perf_setup(void) {}

static int is_alpha(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
static int is_digit(int c) { return c >= '0' && c <= '9'; }

static int keyword(const char *s, int n)
{
  int k, i;
  for (k = 0; keywords[k]; k++) {
    for (i = 0; i < n && keywords[k][i] == s[i]; i++)
      ;
    if (i == n && keywords[k][i] == 0)
      return k;
  }
  return -1;
}

static u32 lex(const char *p)
{
  u32 h = HASH0;
  while (*p) {
    int c = *p, type = 0;
    u32 value = 0;
    switch (c) {
    case ' ': case '\n': case '\t':
      p++;
      continue;
    case '/':
      if (p[1] == '*') {
        p += 2;
        while (*p && !(p[0] == '*' && p[1] == '/'))
          p++;
        if (*p)
          p += 2;
        continue;
      }
      type = T_OP;
      value = (u32)*p++;
      break;
    case '\'':
      type = T_CHR;
      value = (u32)p[1];
      p += 3;
      break;
    case '<': case '>': case '=': case '!': case '&': case '|': case '+':
    case '-': case '*':
      type = T_OP;
      value = (u32)*p++;
      if (*p == '=' || *p == value)
        value = value * 256 + (u32)*p++;
      break;
    case '(': case ')': case '{': case '}': case '[': case ']': case ';':
    case ',': case '?': case ':':
      type = T_PUNCT;
      value = (u32)*p++;
      break;
    default:
      if (is_digit(c)) {
        type = T_NUM;
        if (c == '0' && (p[1] == 'x' || p[1] == 'X')) {
          p += 2;
          for (;; p++) {
            if (is_digit(*p)) value = value * 16 + (u32)(*p - '0');
            else if (*p >= 'a' && *p <= 'f') value = value * 16 + (u32)(*p - 'a' + 10);
            else break;
          }
        } else
          while (is_digit(*p))
            value = value * 10 + (u32)(*p++ - '0');
      } else if (is_alpha(c)) {
        const char *s = p;
        while (is_alpha(*p) || is_digit(*p))
          p++;
        value = (u32)keyword(s, (int)(p - s));
        type = value != (u32)-1 ? T_KW : T_ID;
        if (type == T_ID)
          value = (u32)(p - s) * 31 + (u32)s[0];
      } else {
        type = 99;
        value = (u32)*p++;
      }
    }
    MIX(h, type);
    MIX(h, value);
  }
  return h;
}

u32 perf_run(void)
{
  u32 h = HASH0;
  int i;
  for (i = 0; i < 6; i++)
    MIX(h, lex(source + OPAQUE(0)));
  return h;
}
