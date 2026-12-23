/* Duktape 2.7.0, unmodified distribution in ../vendor/duktape.
 * Enable the interpreter interrupt hook after its default configuration. */
#define DUK_COMPILING_DUKTAPE
#include "../vendor/duktape/duktape.h"
extern int srpg_expired(void *);
#define DUK_USE_INTERRUPT_COUNTER
#define DUK_USE_EXEC_TIMEOUT_CHECK(udata) srpg_expired(udata)
#include "../vendor/duktape/duktape.c"
