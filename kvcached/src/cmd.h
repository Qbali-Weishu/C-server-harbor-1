#ifndef KVC_CMD_H
#define KVC_CMD_H

#include <stdint.h>

#include "conn.h"

struct kvc_server;

#define KVC_MAX_KEY 250

/* Handles one parsed command line.  May switch the connection into body
 * mode (SET). */
void cmd_dispatch(struct kvc_server *srv, kvc_conn *c, int argc, char **argv);

/* Completes a pending SET once its value body has fully arrived. */
void cmd_on_body(struct kvc_server *srv, kvc_conn *c,
                 const char *body, uint32_t vlen);

#endif
