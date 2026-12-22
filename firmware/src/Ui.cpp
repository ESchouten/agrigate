// See Ui.h.
#include "Ui.h"

#include <M5Unified.h>

#include <algorithm>
#include <cstring>

#include "Log.h"

LV_IMAGE_DECLARE(ui_logo);

namespace ui {
static auto& D = M5.Display;
bool animate = true;

static SemaphoreHandle_t mutex = nullptr;
Lock::Lock() { xSemaphoreTakeRecursive(mutex, portMAX_DELAY); }
Lock::~Lock() { xSemaphoreGiveRecursive(mutex); }

// ---- what is being built, and what is shown ----------------------------------------------
static lv_obj_t* building = nullptr;   // the screen being built (not on the display yet)
static lv_obj_t* shown = nullptr;      // the screen on the display
static char buildTitle[48], shownTitle[48];
static lv_obj_t *buildPill[3], *shownPill[3];   // labels above the buttons, for the presses
static bool armed[3];                            // a press is shown only once the button was up
// Hold keys (holdKey): the outline and the fill that grows while the button is held.
struct Hold {
  lv_obj_t *key = nullptr, *fill = nullptr, *caption = nullptr;
  int w = 0, full = 0;
  uint32_t ms = kHoldMs;
};
static Hold buildHold[3], shownHold[3];
static lv_obj_t *buildBar = nullptr, *shownBar = nullptr;
static int buildBarV = -1, buildBarT = -1, shownBarV = -1, shownBarT = -1;

static lv_obj_t* parent() { return building ? building : shown ? shown : lv_screen_active(); }

static lv_color_t col(Color c) { return lv_color_hex(c & 0xFFFFFF); }

static lv_obj_t* plain(lv_obj_t* p) {
  lv_obj_t* o = lv_obj_create(p);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
  return o;
}

static std::string trim(const std::string& s) {
  const size_t a = s.find_first_not_of(' ');
  return a == std::string::npos ? "" : s.substr(a, s.find_last_not_of(' ') - a + 1);
}

// ---- text ---------------------------------------------------------------------------------
int textW(const std::string& s, Font f) { return (int)lv_text_get_width(s.c_str(), (uint32_t)s.size(), f, 0); }
int fontH(Font f) { return (int)lv_font_get_line_height(f); }

static void noRoom(const std::string& s) { say("no room on the screen for: %s", s.c_str()); }   // no test lets that pass

lv_obj_t* text(const std::string& s, int x, int y, Font f, Color c) {
  Lock l;
  if (x < 4 || x + textW(s, f) > kW - 14) noRoom(s);
  lv_obj_t* o = lv_label_create(parent());
  lv_label_set_text(o, s.c_str());
  lv_obj_set_style_text_font(o, f, 0);
  lv_obj_set_style_text_color(o, col(c), 0);
  lv_obj_set_pos(o, x, y);
  return o;
}

void centred(const std::string& s, int cx, int y, Font f, Color c) { text(s, cx - textW(s, f) / 2, y, f, c); }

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
lv_obj_t* box(int x, int y, int w, int h, int r, Color fill, Color border, int bw) {
  Lock l;
  lv_obj_t* o = plain(parent());
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, w, h);
  lv_obj_set_style_radius(o, r, 0);
  if (fill != kNone) {
    lv_obj_set_style_bg_color(o, col(fill), 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
  }
  if (border != kNone) {
    lv_obj_set_style_border_color(o, col(border), 0);
    lv_obj_set_style_border_width(o, bw, 0);
  }
  return o;
}

void redden(lv_obj_t* o) {
  lv_obj_set_style_bg_grad_color(o, col(kRedDeep), 0);
  lv_obj_set_style_bg_grad_dir(o, LV_GRAD_DIR_VER, 0);
}

void card(int x, int y, int w, int h, Color fill, bool border) {
  Lock l;
  lv_obj_t* o = box(x, y, w, h, 12, fill, border ? kLine : kNone);
  if (border) {
    lv_obj_set_style_shadow_width(o, 12, 0);
    lv_obj_set_style_shadow_offset_y(o, 2, 0);
    lv_obj_set_style_shadow_color(o, lv_color_black(), 0);
    lv_obj_set_style_shadow_opa(o, LV_OPA_10, 0);
  }
}

// The app's mark (src/ui/ui_logo.c, 30 px).
static void logo(int x, int y) {
  Lock l;
  lv_obj_t* o = lv_image_create(parent());
  lv_image_set_src(o, &ui_logo);
  lv_obj_set_pos(o, x, y);
}

// ---- a screen -----------------------------------------------------------------------------
Screen::Screen(const std::string& title) {
  std::strncpy(buildTitle, title.c_str(), sizeof buildTitle - 1);
  building = lv_obj_create(nullptr);
  lv_obj_remove_flag(building, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_bg_color(building, col(kBg), 0);
  lv_obj_set_style_bg_opa(building, LV_OPA_COVER, 0);
  for (auto& p : buildPill) p = nullptr;
  for (auto& h : buildHold) h = Hold();
  buildBar = nullptr;
  lv_obj_t* h = box(0, 0, kW, kHeaderH, 0, kRed);   // brand gradient, like the app's header
  redden(h);
  logo(10, 9);
  text(title, 50, (kHeaderH - fontH(kTitle)) / 2, kTitle, kWhite);
}

Screen::~Screen() {
  bool same = std::strcmp(buildTitle, shownTitle) == 0;
  shown = building;
  building = nullptr;
  std::strcpy(shownTitle, buildTitle);
  for (int i = 0; i < 3; i++) {
    shownPill[i] = buildPill[i];
    shownHold[i] = buildHold[i];
    armed[i] = false;
  }
  shownBar = buildBar;
  shownBarV = buildBarV;
  shownBarT = buildBarT;
  bool fade = animate && !same;
  lv_screen_load_anim(shown, fade ? LV_SCR_LOAD_ANIM_FADE_IN : LV_SCR_LOAD_ANIM_NONE, fade ? 140 : 0, 0, true);
}

// ---- the labels above the buttons ----------------------------------------------------------
void pills(const std::string (&label)[3], const Pill (&style)[3], int y, int h, Font font) {
  Lock l;
  static const lv_style_prop_t props[] = {LV_STYLE_BG_COLOR, LV_STYLE_TRANSLATE_Y, LV_STYLE_PROP_INV};
  static lv_style_transition_dsc_t trans;
  static bool init = false;
  if (!init) {
    lv_style_transition_dsc_init(&trans, props, lv_anim_path_ease_out, 90, 0, nullptr);
    init = true;
  }
  for (int i = 0; i < 3; i++) {
    if (label[i].empty()) continue;
    bool primary = style[i] == Pill::Primary;
    lv_obj_t* o = box(kBtnX[i] - 47, y, 94, h, h >= 40 ? 14 : h / 2, primary ? kRed : kCard, primary ? kNone : kLine);
    if (primary) {   // a little depth, like the app's buttons
      lv_obj_set_style_bg_grad_color(o, col(0xB00D28), 0);
      lv_obj_set_style_bg_grad_dir(o, LV_GRAD_DIR_VER, 0);
      lv_obj_set_style_bg_grad_color(o, col(kRedDeep), LV_STATE_PRESSED);
    }
    // held down: a shade darker and 2 px lower, as if pressed into the screen
    lv_obj_set_style_bg_color(o, col(primary ? kRedDeep : kChip), LV_STATE_PRESSED);
    lv_obj_set_style_translate_y(o, 2, LV_STATE_PRESSED);
    lv_obj_set_style_transition(o, &trans, 0);
    lv_obj_set_style_transition(o, &trans, LV_STATE_PRESSED);
    // too wide for the pill: drop the icon, keep the word
    std::string l = label[i];
    if (textW(l, font) > 84 && l.size() > 4) {
      if (l[0] == '\xEF') l.erase(0, 3);
      else if (l[l.size() - 3] == '\xEF') l.resize(l.size() - 3);
      l = trim(l);
    }
    lv_obj_t* t = lv_label_create(o);
    lv_label_set_text(t, l.c_str());
    lv_obj_set_style_text_font(t, font, 0);
    lv_obj_set_style_text_color(t, col(primary ? kWhite : kInk), 0);
    lv_obj_center(t);
    if (building) buildPill[i] = o;
    else shownPill[i] = o;
  }
}

void hint(const std::string& s) { centred(s, kW / 2, kFooterY + 12, kBody, kMuted); }

void closeHint(const std::string& s, uint32_t ms) {
  Lock l;
  centred(s, kW / 2, kFooterY + 6, kBody, kMuted);
  lv_obj_t* b = lv_bar_create(parent());
  lv_obj_remove_flag(b, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_pos(b, kW / 2 - 60, kFooterY + 30);
  lv_obj_set_size(b, 120, 4);
  lv_obj_set_style_radius(b, 2, 0);
  lv_obj_set_style_bg_color(b, col(kLine), 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(b, 2, LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(b, col(kMuted), LV_PART_INDICATOR);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_PART_INDICATOR);
  lv_bar_set_range(b, 0, 1000);
  lv_bar_set_value(b, 1000, LV_ANIM_OFF);
  if (animate) {
    lv_obj_set_style_anim_duration(b, ms, 0);
    lv_bar_set_value(b, 0, LV_ANIM_ON);
  }
}

void holdKey(int i, int y, int h, const char* caption, const char* icon, const std::string& word, uint32_t ms) {
  Lock l;
  std::string w = *icon && h < 50 ? std::string(icon) + " " + word : word;
  int width = 94;
  if (h < 50) {
    int need = textW(caption, kSmall) + 8 + textW(w, kBold) + 24;
    if (need > width) width = need;
  }
  int x = kBtnX[i] - width / 2, r = h >= 50 ? 12 : h / 2;
  Hold k;
  k.ms = ms;
  k.key = box(x, y, width, h, r, kCard, kLine);
  k.fill = box(x + 1, y + 1, 0, h - 2, r - 1, kRedFill);   // inside the outline
  k.full = width - 2;
  lv_obj_add_flag(k.fill, LV_OBJ_FLAG_HIDDEN);
  if (h >= 50) {
    k.caption = text(caption, kBtnX[i] - textW(caption, kSmall) / 2, y + 6, kSmall, kMuted);
    if (*icon) centred(icon, kBtnX[i], y + 21, kBold, kRed);
    centred(w, kBtnX[i], y + (*icon ? 39 : 26), kBold, kInk);
  } else {
    int cw = textW(caption, kSmall), tw = textW(w, kBold), x0 = kBtnX[i] - (cw + 8 + tw) / 2;
    k.caption = text(caption, x0, y + (h - fontH(kSmall)) / 2 + 1, kSmall, kMuted);
    text(w, x0 + cw + 8, y + (h - fontH(kBold)) / 2, kBold, kInk);
  }
  if (building) buildHold[i] = k;
  else shownHold[i] = k;
}

void disc(int x, int y, int d, const char* icon, Color fill, Color ink) {
  Lock l;
  lv_obj_t* o = box(x, y, d, d, LV_RADIUS_CIRCLE, fill);
  lv_obj_t* t = lv_label_create(o);
  lv_label_set_text(t, icon);
  lv_obj_set_style_text_font(t, d >= 40 ? kIcon : kBold, 0);
  lv_obj_set_style_text_color(t, col(ink), 0);
  lv_obj_center(t);
}

int iconText(const char* icon, const std::string& s, int x, int y, Font f, Color c, Color ic, int gap) {
  text(icon, x, y, f, ic);
  int w = textW(icon, f);
  int iw = w < 18 ? 18 : w;   // icons differ in width: keep the texts in line
  text(s, x + iw + gap, y, f, c);
  return x + iw + gap + textW(s, f);
}

void qr(const std::string& data, int x, int y, int size, int margin) {
  box(x - margin, y - margin, size + 2 * margin, size + 2 * margin, 4, kWhite);
  lv_obj_t* q = lv_qrcode_create(parent());
  lv_qrcode_set_size(q, size);
  lv_qrcode_set_dark_color(q, col(kInk));
  lv_qrcode_set_light_color(q, col(kWhite));
  lv_qrcode_update(q, data.c_str(), (uint32_t)data.size());
  lv_obj_set_pos(q, x, y);
}

void dot(int cx, int cy, int r, Color c) { box(cx - r, cy - r, 2 * r, 2 * r, LV_RADIUS_CIRCLE, c); }

// A busy indicator that turns (LVGL spinner) in brand red on a light ring.
void spinner(int x, int y, int d) {
  Lock l;
  lv_obj_t* o = lv_spinner_create(parent());
  lv_spinner_set_anim_params(o, 1000, 240);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, d, d);
  lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(o, 5, LV_PART_MAIN);
  lv_obj_set_style_arc_color(o, col(kChip), LV_PART_MAIN);
  lv_obj_set_style_arc_width(o, 5, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(o, col(kRed), LV_PART_INDICATOR);
  lv_obj_set_style_arc_rounded(o, true, LV_PART_INDICATOR);
}

void progressBar(int x, int y, int w, int done, int total) {
  Lock l;
  int t = total > 0 ? total : 1;
  int v = done < 0 ? 0 : done < t ? done : t;
  if (!building && shownBar) {
    lv_bar_set_range(shownBar, 0, t);
    lv_bar_set_value(shownBar, v, animate ? LV_ANIM_ON : LV_ANIM_OFF);
    shownBarV = v;
    shownBarT = t;
    return;
  }
  lv_obj_t* b = lv_bar_create(parent());
  lv_obj_remove_flag(b, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_pos(b, x, y);
  lv_obj_set_size(b, w, 10);
  lv_obj_set_style_radius(b, 5, 0);
  lv_obj_set_style_bg_color(b, col(kChip), 0);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(b, 5, LV_PART_INDICATOR);
  lv_obj_set_style_bg_color(b, col(kRed), LV_PART_INDICATOR);
  lv_obj_set_style_bg_opa(b, LV_OPA_COVER, LV_PART_INDICATOR);
  lv_obj_set_style_anim_duration(b, 350, 0);
  lv_bar_set_range(b, 0, t);
  bool goesOn = building && shownBar && shownBarT == t && shownBarV <= v && std::strcmp(buildTitle, shownTitle) == 0;
  if (goesOn && animate) {
    lv_bar_set_value(b, shownBarV, LV_ANIM_OFF);
    lv_bar_set_value(b, v, LV_ANIM_ON);
  } else {
    lv_bar_set_value(b, v, LV_ANIM_OFF);
  }
  if (building) {
    buildBar = b;
    buildBarV = v;
    buildBarT = t;
  } else {
    shownBar = b;
    shownBarV = v;
    shownBarT = t;
  }
}

// ---- LVGL itself ---------------------------------------------------------------------------
alignas(4) static uint8_t drawBuf[kW * 8 * 2];   // 8 lines of RGB565 at a time (5 KB: wifi and Bluetooth need the RAM)

static void flush(lv_display_t* d, const lv_area_t* a, uint8_t* px) {
  D.pushImage(a->x1, a->y1, a->x2 - a->x1 + 1, a->y2 - a->y1 + 1, (const m5gfx::rgb565_t*)px);
  lv_display_flush_ready(d);
}

void fillHold(int i, uint32_t heldMs) {
  Hold& k = shownHold[i];
  if (!k.key) return;
  int w = heldMs >= k.ms ? k.full : (int)(heldMs * k.full / k.ms);
  if (w == k.w) return;
  bool was = k.w > 0;
  k.w = w;
  lv_obj_set_width(k.fill, w);
  if (w > 0 && !was) {
    lv_obj_remove_flag(k.fill, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_border_color(k.key, col(kRed), 0);
    lv_obj_set_style_text_color(k.caption, col(kRed), 0);
  } else if (w == 0) {
    lv_obj_add_flag(k.fill, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_style_border_color(k.key, col(kLine), 0);
    lv_obj_set_style_text_color(k.caption, col(kMuted), 0);
  }
}

// The labels above the buttons follow the buttons: pressed while held; hold keys fill up.
static void showPresses() {
  static uint32_t since[3];
  m5::Button_Class* b[3] = {&M5.BtnA, &M5.BtnB, &M5.BtnC};
  for (int i = 0; i < 3; i++) {
    bool down = b[i]->isPressed();
    if (!down) armed[i] = true;   // the press that opened this screen does not count
    if (down && armed[i] && !since[i]) since[i] = millis() | 1;
    if (!down || !armed[i]) since[i] = 0;
    fillHold(i, since[i] ? millis() - since[i] : 0);
    lv_obj_t* p = shownPill[i];
    if (!p) continue;
    bool show = down && armed[i];
    if (show != lv_obj_has_state(p, LV_STATE_PRESSED)) {
      if (show) lv_obj_add_state(p, LV_STATE_PRESSED);
      else lv_obj_remove_state(p, LV_STATE_PRESSED);
    }
  }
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
  xTaskCreatePinnedToCore(task, "lvgl", 6144, nullptr, 1, nullptr, 0);
}

void refresh() {
  Lock l;
  lv_refr_now(nullptr);
}
}  // namespace ui
