/*
 *
 * TINKER Source Code
 *
 *
 *  [2009] - [2026] Samuel Steven Truscott
 *  All Rights Reserved.
 */

/* dlmalloc is third-party and compiled from here (kernel/build.gradle excludes it) so that clang can be told about its
   gcc-only pragmas (GCC optimize, -Wanalyzer-*) and its GNU null pointer arithmetic without editing it */
#pragma clang diagnostic ignored "-Wunknown-pragmas"
#pragma clang diagnostic ignored "-Wunknown-warning-option"
#pragma clang diagnostic ignored "-Wgnu-null-pointer-arithmetic"
#include "dlmalloc/malloc.c"
