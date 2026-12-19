/* Screen placement shared by the renderer, the menus and main.cpp. */
#ifndef DC_SCREEN_H
#define DC_SCREEN_H

#include "dc_types.h"

struct ScreenAdjustments
{
	int32 x1, y1, x2, y2;
	float xscale, yscale;
};

extern ScreenAdjustments screen_adjustments;

#endif
