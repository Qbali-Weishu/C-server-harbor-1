#ifndef KVC_UTIL_H
#define KVC_UTIL_H

#include <stdint.h>

/* Wall clock in milliseconds.  Expiration deadlines are stored as absolute
 * values of this clock. */
int64_t util_now_ms(void);

#endif
