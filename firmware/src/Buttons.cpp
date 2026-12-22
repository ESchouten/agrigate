#include "Buttons.h"

#include "Ui.h"

namespace buttons {

m5::Button_Class* const all[3] = {&M5.BtnA, &M5.BtnB, &M5.BtnC};

static constexpr uint8_t kBright = 160, kDim = 20;   // the backlight is far from linear: 64 still looked full
static uint32_t last = 0;
static bool dimmed = true;

void read() {
  M5.update();
  if (pressed()) wake();
}

bool pressed() { return all[0]->wasPressed() || all[1]->wasPressed() || all[2]->wasPressed(); }

int pressedOn(uint32_t shown) {
  read();
  for (int i = 0; i < 3; i++)
    if (all[i]->wasPressed() && millis() - shown >= kMeantMs) return i;
  return -1;
}

static bool down() { return all[0]->isPressed() || all[1]->isPressed() || all[2]->isPressed(); }

void release() {
  while (down()) {
    read();
    delay(10);
  }
  read();   // that it came up is no news any more
}

bool wait(uint32_t ms) {
  for (const uint32_t t0 = millis(); millis() - t0 < ms;) {
    read();
    if (pressed()) {
      release();
      return true;
    }
    delay(10);
  }
  return false;
}

bool held(int i, uint32_t since) {
  if (!since || !all[i]->isPressed() || millis() - since < ui::kHoldMs) return false;
  beep(Tone::Heard);
  return true;
}

void wake() {
  if (dimmed) M5.Display.setBrightness(kBright);
  dimmed = false;
  last = millis();
}

void dim() {
  if (dimmed || millis() - last < 60000) return;
  M5.Display.setBrightness(kDim);
  dimmed = true;
}

bool inUse() { return millis() - last < 120000; }

}  // namespace buttons

void beep(Tone t) {
  switch (t) {
    case Tone::Heard: return (void)M5.Speaker.tone(1500, 60);
    case Tone::Good: return (void)M5.Speaker.tone(2000, 150);
    case Tone::Wrong: return (void)M5.Speaker.tone(400, 150);
    case Tone::Asks: return (void)M5.Speaker.tone(1200, 120);
  }
}
