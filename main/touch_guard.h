#pragma once

#include <stdbool.h>

/* Take over GT911 polling after the BSP display is up.
 * Returns false if the stock driver should keep running. */
bool touch_guard_start(void);
