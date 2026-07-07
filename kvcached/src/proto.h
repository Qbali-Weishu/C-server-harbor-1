#ifndef KVC_PROTO_H
#define KVC_PROTO_H

#define PROTO_MAX_ARGS 8

/* Splits a NUL-terminated command line on spaces/tabs, in place.
 * Returns the argument count, or -1 if there are more than max args. */
int proto_split_line(char *line, char **argv, int max);

#endif
