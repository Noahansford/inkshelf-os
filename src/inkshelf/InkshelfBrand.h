#pragma once

#include "InkCanvas.h"

// The Inkshelf mark (the app icon: an open book with a bookmark on a shelf)
// and the lock screen, drawn with plain shapes so they're sharp at any size.

namespace ink {

// The icon in an s×s square at (x, y).
void drawIcon(Canvas& c, int x, int y, int s);
// The lock / sleep screen. `line` is an optional line under the name.
void drawLockScreen(Canvas& c, const char* line);

}  // namespace ink
