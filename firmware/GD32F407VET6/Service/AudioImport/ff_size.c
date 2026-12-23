/* Keep the startup-only filesystem within each existing 128 KiB app slot. */
#ifdef __clang__
#pragma clang attribute push (__attribute__((minsize)), apply_to=function)
#endif
#include "ff.c"
#ifdef __clang__
#pragma clang attribute pop
#endif
