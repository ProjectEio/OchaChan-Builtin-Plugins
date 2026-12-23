/* Original WjCryptLib MD5, pinned at ea5d1887671b69a0d2c8673b0cdb74572acb94ec.
 * Used only to verify the trailing checksum of CD resources. */
#include <stdint.h>
#include <stdio.h>
#include <memory.h>
#ifdef __ANDROID__
#pragma GCC visibility push(hidden)
#endif
#include "../vendor/WjCryptLib_Md5.c"
#ifdef __ANDROID__
#pragma GCC visibility pop
#endif
