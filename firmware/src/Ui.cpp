// See Ui.h.
#include "Ui.h"

#include <M5Unified.h>
#include <esp_heap_caps.h>

#include <algorithm>
#include <optional>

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
  Mood mood = Mood::Calm;
  lv_obj_t* screen = nullptr;
  lv_obj_t* key[3] = {};   // above each button, for its presses
  Hold hold[3];
  lv_obj_t* share = nullptr;   // the bar of what is done, and how wide that is
  int width = 0;
};
static Drawn building, shown;   // building.screen: null when none is
static bool armed[3];           // a press is shown only once the button was up

// Shared styles initialized once in begin(): avoids per-object heap-allocated local styles on every widget.
static lv_style_t styleGround, styleOpaque, styleCard, styleKeyPressed;
static lv_style_t styleFonts[6];
static const Font kAllFonts[6] = {kBody, kBold, kTitle, kBig, kHuge, kSmall};

static const lv_style_t* fontStyle(Font f) {
  for (int i = 0; i < 6; i++)
    if (kAllFonts[i] == f) return &styleFonts[i];
  return &styleFonts[0];
}

static Drawn& now() { return building.screen ? building : shown; }
static lv_obj_t* parent() { return now().screen ? now().screen : lv_screen_active(); }

// ---- the head -----------------------------------------------------------------------------
static constexpr Color kDeepRed = 0x9B0C24, kDarkRed = 0xA8200D;
struct Head {
  Color ground, title, words, less, bad;
};
static constexpr Head kHeads[] = {
  {kRed, kWhite, kWhite, 0xF8DFE3, 0xFFE04D},
  {0xD3EFDB, kGreen, kInk, kGrey, kDarkRed},
  {0xFFE6BD, 0xB04A00, kInk, kGrey, kDarkRed},
  {0xFCE1DC, kDarkRed, kInk, kGrey, kDarkRed},
};

/** The red one gets deeper to below: a strip of it, that is laid side by side. The display has few tones: a fine
 *  pattern hides the steps between them. */
struct Strip {
  static constexpr int kWide = 4;
  uint16_t px[kH][kWide] = {};
  constexpr Strip() {
    constexpr int kPattern[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
    for (int y = 0; y < kH; y++)
      for (int x = 0; x < kWide; x++) {
        const auto level = [&](int bit, int most) {   // in sixteenths of a tone
          const int top = kRed >> bit & 255, low = kDeepRed >> bit & 255;
          return ((top * (kH - 1 - y) + low * y) * most / 255 * 16 / (kH - 1) + kPattern[y % 4][x % 4]) / 16;
        };
        px[y][x] = (uint16_t)(level(16, 31) << 11 | level(8, 63) << 5 | level(0, 31));
      }
  }
};

static const lv_image_dsc_t* red() {
  static constexpr Strip strip;
  static lv_image_dsc_t image = {};
  image.header.magic = LV_IMAGE_HEADER_MAGIC;
  image.header.cf = LV_COLOR_FORMAT_RGB565;
  image.header.w = Strip::kWide;
  image.header.h = kH;
  image.header.stride = 2 * Strip::kWide;
  image.data_size = sizeof strip.px;
  image.data = (const uint8_t*)strip.px;
  return &image;
}

static lv_color_t col(Color c) {
  const Head& h = kHeads[(int)now().mood];
  return lv_color_hex(c == kTitleOn ? h.title : c == kWordsOn ? h.words : c == kLessOn ? h.less : c == kBadOn ? h.bad : c);
}

static std::string trim(const std::string& s) {
  const size_t a = s.find_first_not_of(' ');
  return a == std::string::npos ? "" : s.substr(a, s.find_last_not_of(' ') - a + 1);
}

Screen::Screen(const std::string& name, int head, Mood mood) {
  building = Drawn();
  building.name = name;
  building.mood = mood;
  building.screen = lv_obj_create(nullptr);
  lv_obj_remove_flag(building.screen, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_add_style(building.screen, &styleGround, 0);
  if (!head) return;
  lv_obj_t* const o = box(0, 0, kW, head, 0, kHeads[(int)mood].ground);
  if (mood != Mood::Calm) return;
  lv_obj_set_style_bg_image_src(o, red(), 0);
  lv_obj_set_style_bg_image_tiled(o, true, 0);
}

Screen::~Screen() {
  const bool fade = animate && building.name != shown.name && heap_caps_get_largest_free_block(MALLOC_CAP_8BIT) >= 16 * 1024;
  shown = std::move(building);
  building = Drawn();
  std::fill(std::begin(armed), std::end(armed), false);
  lv_screen_load_anim(shown.screen, fade ? LV_SCR_LOAD_ANIM_FADE_IN : LV_SCR_LOAD_ANIM_NONE, fade ? 140 : 0, 0, true);
}

// ---- text ---------------------------------------------------------------------------------
static int spacing(Font f) { return f == kHuge ? -2 : 0; }   // letters that large stand too far apart
int textW(const std::string& s, Font f) { return (int)lv_text_get_width(s.c_str(), (uint32_t)s.size(), f, spacing(f)); }
int fontH(Font f) { return f == kBig ? 32 : f == kHuge ? 45 : (int)lv_font_get_line_height(f); }

static void noRoom(const std::string& s) { say("no room on the screen for: %s", s.c_str()); }   // no test lets that pass

static lv_obj_t* label(lv_obj_t* on, const std::string& s, Font f, Color c) {
  lv_obj_t* o = lv_label_create(on);
  lv_label_set_text(o, s.c_str());
  lv_obj_add_style(o, fontStyle(f), 0);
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

// ---- shapes -------------------------------------------------------------------------------
static lv_obj_t* base(int x, int y, int w, int h, int r) {
  lv_obj_t* o = lv_obj_create(parent());
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  if (r) lv_obj_set_style_radius(o, r, 0);
  return o;
}

lv_obj_t* box(int x, int y, int w, int h, int r, Color fill) {
  Lock l;
  lv_obj_t* o = base(x, y, w, h, r);
  if (fill == kNone) return o;
  lv_obj_add_style(o, &styleOpaque, 0);
  lv_obj_set_style_bg_color(o, col(fill), 0);
  return o;
}

lv_obj_t* card(int x, int y, int w, int h, int r) {
  Lock l;
  lv_obj_t* o = base(x, y, w, h, r);
  lv_obj_add_style(o, &styleCard, 0);
  return o;
}
void tile(int x, int y, int w, int h, int r, bool chosen) { chosen ? box(x, y, w, h, r, kRed) : card(x, y, w, h, r); }

// ---- on the head: what goes on ------------------------------------------------------------
static constexpr int kThick = 6;   // how high the light along the top is

static void slide(lv_obj_t* o, lv_anim_exec_xcb_t what, int from, int to, uint32_t ms, uint32_t times, lv_anim_path_cb_t path) {
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, o);
  lv_anim_set_exec_cb(&a, what);
  lv_anim_set_values(&a, from, to);
  lv_anim_set_duration(&a, ms);
  lv_anim_set_repeat_count(&a, times);
  lv_anim_set_path_cb(&a, path);
  lv_anim_start(&a);
}

/** A bright spot that goes along it: white, and less at both ends. */
static void spot() {
  static constexpr int kHalf = 50;
  lv_obj_t* const o = box(-2 * kHalf, 0, 2 * kHalf, kThick, 0, kNone);
  for (const int side : {0, 1}) {
    lv_obj_t* const half = box(side * kHalf, 0, kHalf, kThick, 0, kWhite);
    lv_obj_set_style_bg_grad_color(half, col(kWhite), 0);
    lv_obj_set_style_bg_grad_dir(half, LV_GRAD_DIR_HOR, 0);
    lv_obj_set_style_bg_main_opa(half, side ? 220 : 0, 0);
    lv_obj_set_style_bg_grad_opa(half, side ? 0 : 220, 0);
    lv_obj_set_parent(half, o);
  }
  slide(o, [](void* o, int32_t x) { lv_obj_set_x((lv_obj_t*)o, x); }, animate ? -2 * kHalf : kW / 2, kW, 1700, animate ? LV_ANIM_REPEAT_INFINITE : 1, lv_anim_path_ease_in_out);
}

static lv_obj_t* glass(int x, int y, int w, int h, int r) {
  lv_obj_t* const o = box(x, y, w, h, r, kWhite);
  lv_obj_set_style_bg_opa(o, 60, 0);
  return o;
}

void moving() {
  Lock l;
  if (now().mood == Mood::Calm) glass(0, 0, kW, kThick, 0);
  else box(0, 0, kW, kThick, 0, kTitleOn);
  spot();
}

void share(int done, int total) {
  Lock l;
  static constexpr int kHigh = 10, kLong = kW - 2 * kMargin;
  Drawn& d = now();
  const int from = shown.share && shown.name == d.name ? shown.width : kHigh, to = std::max(kHigh, kLong * std::min(done, total) / std::max(total, 1));
  if (!d.share) {
    glass(kMargin, kBarY, kLong, kHigh, kHigh / 2);
    d.share = box(kMargin, kBarY, kHigh, kHigh, kHigh / 2, kWhite);
  }
  d.width = to;
  slide(d.share, [](void* o, int32_t w) { lv_obj_set_width((lv_obj_t*)o, w); }, animate ? std::min(from, to) : to, to, 350, 1, lv_anim_path_ease_out);
}

static void cow(const lv_image_dsc_t& of, int x, int y, Color c, Color tile) {
  Lock l;
  const int size = of.header.w;
  lv_obj_t* const o = box(x, y, size, size, size * 27 / 100, tile);
  lv_obj_set_style_bg_image_src(o, &of, 0);
  lv_obj_set_style_bg_image_recolor(o, col(c), 0);
}

void mark(int x, int y) {
  const bool onRed = now().mood == Mood::Calm;
  cow(ui_cow, x, y, onRed ? kRed : kWhite, onRed ? kWhite : kRed);
}

void largeMark(int y) { cow(ui_cow_large, (kW - ui_cow_large.header.w) / 2, y, kTitleOn, kNone); }

void pill(const std::string& s, int right, int y, Color c) {
  Lock l;
  const int w = textW(s, kBold) + 34, x = right - w;
  box(x, y, w, 26, 13, kWhite);
  dot(x + 14, y + 13, 5, c);
  text(s, x + 24, y + 2, kBold, kInk);
}

void dot(int cx, int cy, int r, Color c) { box(cx - r, cy - r, 2 * r, 2 * r, LV_RADIUS_CIRCLE, c); }

void bars(int x, int y, int rssi, Color on, Color off) {
  for (int i = 0; i < 4; i++) box(x + i * 7, y + 12 - i * 4, 5, 4 + i * 4, 1, rssi > -90 + i * 12 ? on : off);
}

void qr(const std::string& data, int x, int y, int size, int margin) {
  Lock l;
  card(x - margin, y - margin, size + 2 * margin, size + 2 * margin, 8);
  lv_obj_t* q = lv_qrcode_create(parent());
  lv_qrcode_set_size(q, size);
  lv_qrcode_set_dark_color(q, lv_color_black());
  lv_qrcode_set_light_color(q, col(kWhite));
  lv_qrcode_update(q, data.c_str(), (uint32_t)data.size());
  lv_obj_set_pos(q, x, y);
}

// ---- the three buttons ----------------------------------------------------------------------
static constexpr int kRound = 15;   // of a key's corners

/** A key: its face, that goes down when it is pressed, on the edge it stands on. */
struct Face {
  Color top, edge, words;
};

void key(int i, int last, int y, Look look, const std::string& what, Font font, const std::string& under) {
  Lock l;
  static constexpr Color kEdgeOfWhite = 0xD3CCCA;
  static const Face faces[] = {{kRed, kDeepRed, kWhite}, {kWhite, kEdgeOfWhite, kInk}, {0xECE8E6, kEdgeOfWhite, kInk}, {kWhite, kEdgeOfWhite, kGreen}, {kWhite, kEdgeOfWhite, kRed}};
  const Face& f = faces[(int)look];
  static constexpr int kEdge = 3;
  const int w = kKeyX[last] + kKeyW - kKeyX[i], h = kKeyEnd - y - kEdge;
  box(kKeyX[i], y + kEdge, w, h, kRound, f.edge);
  lv_obj_t* o = f.top == kWhite ? card(kKeyX[i], y, w, h, kRound) : box(kKeyX[i], y, w, h, kRound, f.top);
  lv_obj_set_style_bg_color(o, col(f.edge), LV_STATE_PRESSED);
  lv_obj_add_style(o, &styleKeyPressed, LV_STATE_PRESSED);
  const int gap = font == kBig ? 4 : font == kTitle ? -5 : 0;   // the smaller ones have some of their own
  int top = (h - fontH(font) - (under.empty() ? 0 : gap + fontH(kSmall))) / 2;
  const auto line = [&](const std::string& s, Font font) {
    if (textW(s, font) > w - 4) noRoom(s);
    lv_obj_align(label(o, s, font, f.words), LV_ALIGN_TOP_MID, 0, top);
    top += fontH(font) + gap;
  };
  line(what, font);
  if (!under.empty()) line(under, kSmall);
  for (; i <= last; i++) now().key[i] = o;
}

void holdKey(int i, int y, int end, const std::string& caption, const std::string& word, uint32_t ms) {
  Lock l;
  const int x = kKeyX[i], cx = x + kKeyW / 2;
  card(x, y, kKeyW, kKeyEnd - y, kRound);   // the key for a tap comes over the lower part of it
  lv_obj_t* fill = box(x, y, 0, std::min(end + kRound, kKeyEnd) - y, kRound, 0xFFCCD2);
  lv_obj_add_flag(fill, LV_OBJ_FLAG_HIDDEN);
  const int top = y + 1 + (end - y - fontH(kSmall) - fontH(kBold)) / 2;
  centred(caption, cx, top, kSmall, kGrey);
  centred(word, cx, top + fontH(kSmall), kBold, kInk);
  now().hold[i] = {fill, 0, ms};
}

/** The keys follow the buttons: pressed while held, and what holding does fills up. */
static void showPresses() {
  static std::optional<uint32_t> since[3];
  m5::Button_Class* const b[3] = {&M5.BtnA, &M5.BtnB, &M5.BtnC};
  bool down[3];
  for (int i = 0; i < 3; i++) {
    if (!b[i]->isPressed()) armed[i] = true;   // the press that opened this screen does not count
    down[i] = armed[i] && b[i]->isPressed();
    if (!down[i]) since[i].reset();
    else if (!since[i]) since[i] = millis();
    Hold& h = shown.hold[i];
    const int w = !h.fill || !since[i] ? 0 : (int)(std::min(millis() - *since[i], h.ms) * kKeyW / h.ms);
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
alignas(4) static uint8_t drawBuf[kW * 4 * 2];   // 4 lines of RGB565 at a time (2.5 KB: wifi and Bluetooth need the RAM)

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
  lv_style_init(&styleGround);
  lv_style_set_bg_opa(&styleGround, LV_OPA_COVER);
  lv_style_set_bg_color(&styleGround, lv_color_hex(kGround));
  lv_style_init(&styleOpaque);
  lv_style_set_bg_opa(&styleOpaque, LV_OPA_COVER);
  lv_style_init(&styleCard);
  lv_style_set_bg_color(&styleCard, lv_color_hex(kWhite));
  lv_style_set_bg_opa(&styleCard, LV_OPA_COVER);
  lv_style_set_border_color(&styleCard, lv_color_hex(kLine));
  lv_style_set_border_width(&styleCard, 1);
  lv_style_init(&styleKeyPressed);
  lv_style_set_translate_y(&styleKeyPressed, 2);
  for (int i = 0; i < 6; i++) {
    lv_style_init(&styleFonts[i]);
    lv_style_set_text_font(&styleFonts[i], kAllFonts[i]);
    if (spacing(kAllFonts[i])) lv_style_set_text_letter_space(&styleFonts[i], spacing(kAllFonts[i]));
  }
  lv_tick_set_cb([]() -> uint32_t { return millis(); });
  lv_display_t* d = lv_display_create(kW, kH);
  lv_display_set_flush_cb(d, flush);
  lv_display_set_buffers(d, drawBuf, nullptr, sizeof drawBuf, LV_DISPLAY_RENDER_MODE_PARTIAL);
  lv_obj_set_style_bg_color(lv_screen_active(), col(kRed), 0);
  lv_obj_set_style_bg_opa(lv_screen_active(), LV_OPA_COVER, 0);
  // On core 0, at a low priority: the robot's own logic (core 1) is never held up by drawing. A key press is
  // "down, 80 ms, up" and the robot's answer has to be read in time; drawn on the same core and before it, a
  // screen stretched both, and the robot no longer followed its keys.
  xTaskCreatePinnedToCore(task, "lvgl", 4096, nullptr, 1, nullptr, 0);
}

void refresh() {
  Lock l;
  lv_refr_now(nullptr);
}
}  // namespace ui
