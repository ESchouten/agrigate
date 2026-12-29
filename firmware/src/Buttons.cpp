#include "Buttons.h"

#include "Ui.h"

namespace buttons {

static constexpr uint8_t kBright = 160, kDim = 20;   // the backlight is far from linear: 64 still looked full
static uint32_t last = 0;
static bool dimmed = true;

static uint32_t beepedAt = 0;

void read() {
  M5.update();
  if (pressed()) wake();
  if (M5.Speaker.isRunning() && !M5.Speaker.isPlaying() && millis() - beepedAt >= 300) M5.Speaker.end();
}

bool pressed() { return at(0).wasPressed() || at(1).wasPressed() || at(2).wasPressed(); }

int pressedOn(uint32_t shown) {
  read();
  for (int i = 0; i < 3; i++)
    if (at(i).wasPressed() && millis() - shown >= kMeantMs) return i;
  return -1;
}

static bool down() { return at(0).isPressed() || at(1).isPressed() || at(2).isPressed(); }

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
  if (!since || !at(i).isPressed() || millis() - since < ui::kHoldMs) return false;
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
  if (!M5.Speaker.isRunning()) M5.Speaker.begin();
  buttons::beepedAt = millis();
  switch (t) {
    case Tone::Heard: return (void)M5.Speaker.tone(1500, 60);
    case Tone::Good: return (void)M5.Speaker.tone(2000, 150);
    case Tone::Wrong: return (void)M5.Speaker.tone(400, 150);
    case Tone::Asks: return (void)M5.Speaker.tone(1200, 120);
  }
}

void beginBeeps() {
  // M5Unified's speaker task and I2S DMA buffers take ~4.5 KB while running. Keep them sized for short
  // beeps and start the speaker only when a beep plays; buttons::read() ends it once silent.
  auto sound = M5.Speaker.config();
  sound.sample_rate = 16000;
  sound.dma_buf_len = 64;
  sound.dma_buf_count = 3;
  M5.Speaker.config(sound);
}
