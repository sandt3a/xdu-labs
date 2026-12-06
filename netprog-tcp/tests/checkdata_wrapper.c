/*
 * Build-only wrapper: the provided checkdata.c uses bool without including
 * <stdbool.h>. This header is supplied here so the scoring logic itself is
 * compiled unchanged.
 */
#include <stdbool.h>

#include "checkdata.c"
