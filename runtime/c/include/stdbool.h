/* stdbool.h for NUON C: bool as the VM Labs SDK's stdbool.h defines it, so
   that C built by clang and by mgcc agree on the size and layout of
   structures and arrays that hold one. It is an enum of 4 bytes, not C99's
   1-byte _Bool, and converting a value to it keeps the value (bool b = 2
   stays 2), as in mgcc.

   In C23 bool, true and false are keywords and _Bool cannot be replaced;
   C++ has its own bool. In both this header defines nothing more. */

#ifndef __NUON_STDBOOL_H
#define __NUON_STDBOOL_H

#if !defined(__cplusplus) && \
    (!defined(__STDC_VERSION__) || __STDC_VERSION__ < 202311L)
typedef enum { false = 0, true = 1 } bool;
#define false false
#define true true
#endif

#define __bool_true_false_are_defined 1

#endif
