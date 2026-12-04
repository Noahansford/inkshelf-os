#include "BootActivity.h"

#include <GfxRenderer.h>
#include <I18n.h>

#include "fontIds.h"
#include "activities/inkshelf/RendererCanvas.h"
#include "inkshelf/InkshelfBrand.h"

void BootActivity::onEnter() {
  Activity::onEnter();

  const auto pageWidth = renderer.getScreenWidth();
  const auto pageHeight = renderer.getScreenHeight();

  renderer.clearScreen();
  RendererCanvas canvas(renderer, /*hints=*/false);
  ink::drawLockScreen(canvas, tr(STR_BOOTING));
  (void)pageWidth;
  (void)pageHeight;
  renderer.displayBuffer();
}
