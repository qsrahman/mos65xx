/*
 * perfect6502's netlist_sim.c, compiled with zeroed allocations. Upstream reads the group count of
 * its malloc'd state before setting it, which overflows a buffer under AddressSanitizer.
 */
#include <stdlib.h>

#define malloc(size) calloc(1, (size))
#include "netlist_sim.c"
