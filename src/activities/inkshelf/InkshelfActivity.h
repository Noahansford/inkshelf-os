#pragma once

#include <memory>

#include "activities/Activity.h"
#include "inkshelf/InkshelfUi.h"
#include "util/ButtonNavigator.h"

// Inkshelf OS home: your Inkshelf library, shelves, ratings, tier list and
// reading stats, from /.inkshelf-library.txt written by the Inkshelf PC app.
// Named "Home" so the rest of the firmware treats it as the home screen.
// Reading, files, Wi-Fi transfer and settings are CrossPoint's own screens.
class InkshelfActivity final : public Activity {
 public:
  InkshelfActivity(GfxRenderer& renderer, MappedInputManager& mappedInput, HomeMenuItem from);
  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;
  bool isHomeActivity() const override { return true; }

  // True when the card has a library file (otherwise CrossPoint's home is used).
  static bool available();

 private:
  void handle(ink::Key key);
  void act(ink::Action a);

  std::unique_ptr<ink::Ui> ui;
  ButtonNavigator buttonNavigator;
  HomeMenuItem from;
  bool fullRefreshNext = true;
  // A button still held from the screen before must not act here when released.
  bool swallowBack = false;
  bool swallowConfirm = false;
};
