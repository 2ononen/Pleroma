/* SPDX-License-Identifier: GPL-3.0-only
 * The SDK's retarget.c, built with newlib (the open Andes toolchain) as well as mculib: newlib's stdio.h makes
 * putchar/getchar macros, which would rewrite retarget.c's own definitions. */
#include <stdio.h>
#undef putchar
#undef getchar
#include "retarget.c"
