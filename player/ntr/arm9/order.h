#ifndef NTR_ORDER_H__
#define NTR_ORDER_H__
#include "../../arm9/source/keycaps.h"

// Short runs of user text only. UI resources are already in display order.
// The return values borrow the keyboard scratch area until the next call.
const key_order_t *ds_order(const char *s, int bytes);
const char *ds_display(const char *s);
int ds_column(const key_order_t *line, int caret, int grid);
int ds_nearest(const key_order_t *line, const char *s, int bytes, int x, int grid);
#endif
