// See Ui.h.
#include "Ui.h"

#include <M5Unified.h>

#include <algorithm>

#include "Log.h"

namespace ui {
static auto& D = M5.Display;
bool animate = true;

static SemaphoreHandle_t mutex = nullptr;
Lock::Lock() { xSemaphoreTakeRecursive(mutex, portMAX_DELAY); }
Lock::~Lock() { xSemaphoreGiveRecursive(mutex); }

// ---- what is being built, and what is shown ----------------------------------------------
/** What holding a button does (holdKey): its fill grows while the button is held. */
struct Hold {
  lv_obj_t* fill = nullptr;
  int w = 0;
  uint32_t ms = kHoldMs;
};
/** A screen, and what still moves on it once it is there. */
struct Drawn {
  std::string name;
  lv_obj_t* screen = nullptr;
  lv_obj_t* key[3] = {};   // above each button, for its presses
  Hold hold[3];
  lv_obj_t* bar = nullptr;
  int value = 0, total = 0;   // of the bar
};
static Drawn building, shown;   // building.screen: null when none is
static bool armed[3];           // a press is shown only once the button was up

static Drawn& now() { return building.screen ? building : shown; }
static lv_obj_t* parent() { return now().screen ? now().screen : lv_screen_active(); }
static lv_color_t col(Color c) { return lv_color_hex(c & 0xFFFFFF); }

static std::string trim(const std::string& s) {
  const size_t a = s.find_first_not_of(' ');
  return a == std::string::npos ? "" : s.substr(a, s.find_last_not_of(' ') - a + 1);
}

Screen::Screen(const std::string& name) {
  building = Drawn();
  building.name = name;
  building.screen = lv_obj_create(nullptr);
  lv_obj_remove_flag(building.screen, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_color(building.screen, col(kBg), 0);
  lv_obj_set_style_bg_opa(building.screen, LV_OPA_COVER, 0);
}

Screen::~Screen() {
  const bool fade = animate && building.name != shown.name;
  shown = std::move(building);
  building = Drawn();
  std::fill(std::begin(armed), std::end(armed), false);
  lv_screen_load_anim(shown.screen, fade ? LV_SCR_LOAD_ANIM_FADE_IN : LV_SCR_LOAD_ANIM_NONE, fade ? 140 : 0, 0, true);
}

// ---- text ---------------------------------------------------------------------------------
int textW(const std::string& s, Font f) { return (int)lv_text_get_width(s.c_str(), (uint32_t)s.size(), f, 0); }
int fontH(Font f) { return f == kBig ? 32 : (int)lv_font_get_line_height(f); }

static void noRoom(const std::string& s) { say("no room on the screen for: %s", s.c_str()); }   // no test lets that pass

static lv_obj_t* label(lv_obj_t* on, const std::string& s, Font f, Color c) {
  lv_obj_t* o = lv_label_create(on);
  lv_label_set_text(o, s.c_str());
  lv_obj_set_style_text_font(o, f, 0);
  lv_obj_set_style_text_color(o, col(c), 0);
  return o;
}

void text(const std::string& s, int x, int y, Font f, Color c) {
  Lock l;
  if (x < 4 || x + textW(s, f) > kW - 4) noRoom(s);
  lv_obj_set_pos(label(parent(), s, f, c), x, y);
}

void centred(const std::string& s, int cx, int y, Font f, Color c) { text(s, cx - textW(s, f) / 2, y, f, c); }
void before(const std::string& s, int right, int y, Font f, Color c) { text(s, right - textW(s, f), y, f, c); }

std::string fit(std::string s, Font f, int w) {
  if (textW(s, f) <= w) return s;
  const auto part = [&s] { return (s.back() & 0xC0) == 0x80; };   // of a character in several bytes
  while (s.size() > 1 && (textW(s + "...", f) > w || s.back() == '.' || s.back() == ' ')) {
    while (s.size() > 1 && part()) s.pop_back();
    s.pop_back();
  }
  return s + "...";
}

int wrap(const std::string& s, int x, int y, int w, Font f, Color c, int maxY) {
  const int lineH = fontH(f);   // Inter's line height already has room between lines
  for (size_t from = 0; from <= s.size();) {
    const size_t nl = std::min(s.find('\n', from), s.size());
    std::string para = s.substr(from, nl - from);
    do {
      std::string line = para;
      while (line.size() > 1 && textW(line, f) > w) {
        const size_t cut = line.rfind(' ', line.size() - 2);
        line.resize(cut != std::string::npos && cut > 0 ? cut : line.size() - 1);
      }
      para = trim(para.substr(line.size()));
      if (y + lineH > maxY) {
        noRoom(line);
        return y;
      }
      text(line, x, y, f, c);
      y += lineH;
    } while (!para.empty());
    from = nl + 1;
  }
  return y;
}

// ---- pictures -----------------------------------------------------------------------------
void art(const Art& a) {
  Lock l;
  lv_obj_t* o = lv_image_create(parent());
  lv_image_set_src(o, &a.image);
  lv_obj_set_pos(o, a.x, a.y);
}

void film(const Art* first, int n, uint32_t ms) {
  if (!animate) return art(*first);
  Lock l;
  lv_obj_t* o = lv_image_create(parent());
  lv_obj_set_pos(o, first->x, first->y);
  lv_obj_set_user_data(o, (void*)first);
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, o);
  lv_anim_set_exec_cb(&a, [](void* o, int32_t i) {
    const lv_image_dsc_t* const now = &((const Art*)lv_obj_get_user_data((lv_obj_t*)o))[i].image;
    if (lv_image_get_src((lv_obj_t*)o) != now) lv_image_set_src((lv_obj_t*)o, now);
  });
  lv_anim_set_values(&a, 0, n);
  lv_anim_set_path_cb(&a, [](const lv_anim_t* a) { return std::min(a->act_time * a->end_value / a->duration, a->end_value - 1); });
  lv_anim_set_duration(&a, n * ms);
  lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
  lv_anim_start(&a);
}

// ---- shapes -------------------------------------------------------------------------------
static void fade(lv_obj_t* o, Color top, Color low, lv_style_selector_t when = 0) {
  lv_obj_set_style_bg_color(o, col(top), when);
  lv_obj_set_style_bg_grad_color(o, col(low), when);
  lv_obj_set_style_bg_grad_dir(o, LV_GRAD_DIR_VER, when);
}

lv_obj_t* box(int x, int y, int w, int h, int r, Color fill, Color border, Color low) {
  Lock l;
  lv_obj_t* o = lv_obj_create(parent());
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_radius(o, r, 0);
  if (fill != kNone) {
    lv_obj_set_style_bg_color(o, col(fill), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    if (low != kNone) fade(o, fill, low);
  }
  if (border != kNone) {
    lv_obj_set_style_border_color(o, col(border), 0);
    lv_obj_set_style_border_width(o, 1, 0);
  }
  return o;
}

static constexpr Color kTile = 0x262B32, kTileLow = 0x14171B, kKey = 0xFFFFFF, kKeyLow = 0xCDD2D9;

void tile(int x, int y, int w, int h, int r, bool chosen) {
  if (chosen) box(x, y, w, h, r, kKey, kNone, kKeyLow);
  else box(x, y, w, h, r, kTile, kLine, kTileLow);
}

void dot(int cx, int cy, int r, Color c) { box(cx - r, cy - r, 2 * r, 2 * r, LV_RADIUS_CIRCLE, c); }

void bars(int x, int y, int rssi, Color on, Color off) {
  for (int i = 0; i < 4; i++) box(x + i * 7, y + 12 - i * 4, 5, 4 + i * 4, 1, rssi > -90 + i * 12 ? on : off);
}

void qr(const std::string& data, int x, int y, int size, int margin) {
  Lock l;
  box(x - margin, y - margin, size + 2 * margin, size + 2 * margin, 4, kWhite);
  lv_obj_t* q = lv_qrcode_create(parent());
  lv_qrcode_set_size(q, size);
  lv_qrcode_set_dark_color(q, col(kInk));
  lv_qrcode_set_light_color(q, col(kWhite));
  lv_qrcode_update(q, data.c_str(), (uint32_t)data.size());
  lv_obj_set_pos(q, x, y);
}

void spinner(int x, int y, int d) {
  Lock l;
  lv_obj_t* o = lv_spinner_create(parent());
  lv_spinner_set_anim_params(o, 1000, 240);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, d, d);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
  for (const auto part : {LV_PART_MAIN, LV_PART_INDICATOR}) {
    lv_obj_set_style_arc_width(o, 5, part);
    lv_obj_set_style_arc_color(o, col(part == LV_PART_MAIN ? kSoft : kWhite), part);
  }
  lv_obj_set_style_arc_rounded(o, true, LV_PART_INDICATOR);
}

void progressBar(int x, int y, int w, int done, int total) {
  Lock l;
  Drawn& d = now();
  const int from = shown.bar && shown.total == total && shown.name == d.name ? shown.value : done;   // it slides on from there
  if (!d.bar) {
    d.bar = lv_bar_create(parent());
    lv_obj_remove_flag(d.bar, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_pos(d.bar, x, y);
    lv_obj_set_size(d.bar, w, 10);
    for (const auto part : {LV_PART_MAIN, LV_PART_INDICATOR}) {
      lv_obj_set_style_radius(d.bar, 5, part);
      lv_obj_set_style_bg_color(d.bar, col(part == LV_PART_MAIN ? kSoft : kWhite), part);
      lv_obj_set_style_bg_opa(d.bar, LV_OPA_COVER, part);
    }
    lv_obj_set_style_anim_duration(d.bar, 350, 0);
  }
  lv_bar_set_range(d.bar, 0, std::max(total, 1));
  lv_bar_set_value(d.bar, from, LV_ANIM_OFF);
  lv_bar_set_value(d.bar, done, animate && from < done ? LV_ANIM_ON : LV_ANIM_OFF);
  d.value = done;
  d.total = total;
}

// ---- the three buttons ----------------------------------------------------------------------
static constexpr int kRound = 15;   // of a key's corners

/** A key: its face, that goes down when it is pressed, on the edge it stands on. */
struct Face {
  Color top, low, edge, ink;
};

void key(int i, int last, int y, Look look, const std::string& what, Font font, const std::string& under) {
  Lock l;
  static const Face faces[] = {{kKey, kKeyLow, 0x858C96, kInk}, {kTile, kTileLow, kTileLow, kWhite}, {0x1FA455, 0x0E6E37, 0x063C1C, kWhite}, {0xEA2541, 0xAE0B25, 0x5E0714, kWhite}};
  const Face& f = faces[(int)look];
  static constexpr int kEdge = 3;
  const int w = kKeyX[last] + kKeyW - kKeyX[i], h = kKeyEnd - y - kEdge;
  if (look != Look::Plain) box(kKeyX[i], y + kEdge, w, h, kRound, f.edge);
  lv_obj_t* o = box(kKeyX[i], y, w, look == Look::Plain ? h + kEdge : h, kRound, f.top, look == Look::Plain ? kLine : kNone, f.low);
  fade(o, f.low, f.low, LV_STATE_PRESSED);
  if (look != Look::Plain) lv_obj_set_style_translate_y(o, 2, LV_STATE_PRESSED);
  const int gap = font == kBig ? 4 : 0;   // the others have some of their own
  int top = (h - fontH(font) - (under.empty() ? 0 : gap + fontH(kSmall))) / 2;
  const auto line = [&](const std::string& s, Font font) {
    if (textW(s, font) > w - 4) noRoom(s);
    lv_obj_align(label(o, s, font, f.ink), LV_ALIGN_TOP_MID, 0, top);
    top += fontH(font) + gap;
  };
  line(what, font);
  if (!under.empty()) line(under, kSmall);
  for (; i <= last; i++) now().key[i] = o;
}

void holdKey(int i, int y, int end, const char* caption, const std::string& word, uint32_t ms) {
  Lock l;
  const int x = kKeyX[i], cx = x + kKeyW / 2;
  box(x, y, kKeyW, kKeyEnd - y, kRound, kTile, kLine, kTileLow);   // the key for a tap comes over the lower part of it
  lv_obj_t* fill = box(x + 1, y + 1, 0, end - y - 1 + kRound, kRound - 1, 0x6B7480);
  lv_obj_add_flag(fill, LV_OBJ_FLAG_HIDDEN);
  const int top = y + 1 + (end - y - fontH(kSmall) - fontH(kBold)) / 2;
  centred(caption, cx, top, kSmall, kMuted);
  centred(word, cx, top + fontH(kSmall), kBold, kWhite);
  now().hold[i] = {fill, 0, ms};
}

/** The keys follow the buttons: pressed while held, and what holding does fills up. */
static void showPresses() {
  static uint32_t since[3];
  m5::Button_Class* const b[3] = {&M5.BtnA, &M5.BtnB, &M5.BtnC};
  bool down[3];
  for (int i = 0; i < 3; i++) {
    if (!b[i]->isPressed()) armed[i] = true;   // the press that opened this screen does not count
    down[i] = armed[i] && b[i]->isPressed();
    if (!down[i]) since[i] = 0;
    else if (!since[i]) since[i] = millis() | 1;
    Hold& h = shown.hold[i];
    const int full = kKeyW - 2;
    const int w = !h.fill || !since[i] ? 0 : (int)(std::min(millis() - since[i], h.ms) * full / h.ms);
    if (!h.fill || w == h.w) continue;
    h.w = w;
    lv_obj_set_width(h.fill, w);
    if (w) lv_obj_remove_flag(h.fill, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(h.fill, LV_OBJ_FLAG_HIDDEN);
  }
  for (lv_obj_t* key : shown.key) {
    if (!key) continue;
    bool pressed = false;   // by any of its buttons
    for (int i = 0; i < 3; i++) pressed = pressed || (down[i] && shown.key[i] == key);
    if (pressed == lv_obj_has_state(key, LV_STATE_PRESSED)) continue;
    if (pressed) lv_obj_add_state(key, LV_STATE_PRESSED);
    else lv_obj_remove_state(key, LV_STATE_PRESSED);
  }
}

// ---- LVGL itself ---------------------------------------------------------------------------
alignas(4) static uint8_t drawBuf[kW * 8 * 2];   // 8 lines of RGB565 at a time (5 KB: wifi and Bluetooth need the RAM)

static void flush(lv_display_t* d, const lv_area_t* a, uint8_t* px) {
  D.pushImage(a->x1, a->y1, a->x2 - a->x1 + 1, a->y2 - a->y1 + 1, (const m5gfx::rgb565_t*)px);
  lv_display_flush_ready(d);
}

static void task(void*) {
  for (;;) {
    {
      Lock l;
      showPresses();
      lv_timer_handler();
    }
    vTaskDelay(pdMS_TO_TICKS(5));
  }
}

void begin() {
  mutex = xSemaphoreCreateRecursiveMutex();
  lv_init();
  lv_tick_set_cb([]() -> uint32_t { return millis(); });
  lv_display_t* d = lv_display_create(kW, kH);
  lv_display_set_flush_cb(d, flush);
  lv_display_set_buffers(d, drawBuf, nullptr, sizeof drawBuf, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_obj_set_style_bg_color(lv_screen_active(), col(kBg), 0);
  lv_obj_set_style_bg_opa(lv_screen_active(), LV_OPA_COVER, 0);
  // On core 0, at the firmware's own priority: the robot logic (loop task, core 1) is never
  // held up by drawing. A key press is "down, 80 ms, up" and the robot's answer has to be read
  // in time; with this task above the loop task on the same core, a screen being drawn stretched
  // both and the robot stopped following the keys (seen 2026-11-12: planning did not switch).
  xTaskCreatePinnedToCore(task, "lvgl", 7168, nullptr, 1, nullptr, 0);
}

void refresh() {
  Lock l;
  lv_refr_now(nullptr);
}
}  // namespace ui
