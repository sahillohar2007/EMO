/*
 * EMO Clock — ESP32 + SH1106 OLED (I2C)  ·  Firmware v10
 * ────────────────────────────────────────────────────────────────
 * MENU (GPIO 4):
 *   Press MENU        → Open menu from any mode
 *   SELECTOR (GPIO 1) → Navigate menu items
 *   SET (GPIO 6)      → Confirm selection
 *   Press MENU again  → Close / go back
 *
 * Menu items: Mood | Show All | Clock | Timer | Stopwatch | Weather | Battery
 *
 * MOOD MODE (default on boot):
 *   Animations chosen by time of day automatically.
 *   After 2 min no touch → boredom sequence begins.
 *
 * Touch sensor (TTP223 on GPIO 5):
 *   Single tap   → Clock for 5s
 *   Double tap   → Happy + fanfare
 *   Hold 5s      → Timer setup / exit timer / dismiss alarm
 *
 * Battery (GPIO 7 via 100k/100k voltage divider):
 *   Menu → Battery shows live % and voltage.
 *   Low-battery popup (≤20%) auto-shows for a few seconds, once,
 *   until the level recovers above the threshold (e.g. charging).
 *
 * Wiring:
 *   SH1106 SDA → GPIO 21 | SCL → GPIO 22
 *   Touch      → GPIO 5  (TTP223 digital output)
 *   Buzzer +   → GPIO 18 (passive only)
 *   Selector   → GPIO 1  (INPUT_PULLUP)
 *   Inc        → GPIO 2  (INPUT_PULLUP)
 *   Menu       → GPIO 4  (INPUT_PULLUP)
 *   Set        → GPIO 6  (INPUT_PULLUP)
 *   Battery    → GPIO 7  (ADC1_CH6, 100k/100k divider midpoint)
 *
 * Libraries: U8g2, ArduinoJson
 * ────────────────────────────────────────────────────────────────
 */

#include "display_wrapper.h"
#include "buzzer.h"
#include "time.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include "esp_wifi.h"



// ════════════════════════════════════════════════════════════════
// USER CONFIGURATION
// ════════════════════════════════════════════════════════════════

const char* ssid           = "Sahil";
const char* password       = "sahil2007";
const char* ntpServer      = "pool.ntp.org";
const long  gmtOffset      = 19800;
const int   daylightOffset = 0;

const char* owmApiKey      = "1e9b036c9b11b4c9894b3344355b25f7";
const char* owmCity        = "Dhayri,IN";
const char* owmUnits       = "metric";

struct tm manualTime = {
  .tm_sec=0,.tm_min=30,.tm_hour=10,
  .tm_mday=26,.tm_mon=2,.tm_year=125
};

// ════════════════════════════════════════════════════════════════
// ①  ENUMS
// ════════════════════════════════════════════════════════════════

enum AppMode {
  MODE_MOOD,
  MODE_SHOW_ALL,
  MODE_CLOCK,
  MODE_HAPPY,
  MODE_TIMER_SETUP,
  MODE_TIMER_RUNNING,
  MODE_TIMER_PAUSED,
  MODE_TIMER_ALARM,
  MODE_STOPWATCH,
  MODE_WEATHER,
  MODE_BATTERY,
  MODE_MENU
};

enum Animation {
  ANIM_NONE      = 0,
  ANIM_WAKEUP,
  ANIM_BLINK,
  ANIM_BLINK_LONG,
  ANIM_MOVE_RIGHT,
  ANIM_MOVE_LEFT,
  ANIM_HAPPY,
  ANIM_SLEEP,
  ANIM_SACCADE,
  ANIM_RESET,
  ANIM_ANGRY,
  ANIM_SURPRISED,
  ANIM_SLEEPY,
  ANIM_CONFUSED,
  ANIM_JINGLE    = 99
};

enum SwState   { SW_STOPPED, SW_RUNNING };
enum MoodState { MOOD_NORMAL, MOOD_BORED };

// ════════════════════════════════════════════════════════════════
// ②  PIN & TIMING CONSTANTS
// ════════════════════════════════════════════════════════════════

const int           SIGNAL_PIN        = 5;
const unsigned long DOUBLE_TAP_WINDOW = 400;
const unsigned long DEBOUNCE_MS       = 50;
const unsigned long CLOCK_TIMEOUT     = 5000;
const unsigned long LONG_PRESS_MS     = 2000;
const unsigned long TIMER_LONG_MS     = 5000;
const unsigned long BOREDOM_MS        = 120000UL;   // 2 min → bored
const unsigned long WEATHER_REFRESH   = 600000UL;   // 10 min weather refresh
const unsigned long WEATHER_TIMEOUT   = 5000UL;     // 5 sec then back to mood

const int BTN_SELECTOR = 1;
const int BTN_INC      = 2;
const int BTN_MENU     = 4;
const int BTN_SET      = 6;

// ════════════════════════════════════════════════════════════════
// ③  STRUCTS
// ════════════════════════════════════════════════════════════════

struct EyeState { int height, width, x, y; };

struct Button {
  int           pin;
  int           lastRaw;
  int           stable;
  unsigned long lastDebounce;
  bool          pressed;
};

// ════════════════════════════════════════════════════════════════
// ⑤  GLOBAL VARIABLES
// ════════════════════════════════════════════════════════════════

const int REF_EYE_HEIGHT        = 40;
const int REF_EYE_WIDTH         = 40;
const int REF_SPACE_BETWEEN_EYE = 10;
const int REF_CORNER_RADIUS     = 10;

EyeState left_eye, right_eye;
int      corner_radius = REF_CORNER_RADIUS;

AppMode       currentMode    = MODE_MOOD;
AppMode       modeBeforeMenu = MODE_MOOD;
unsigned long clockShownAt   = 0;

Animation     currentAnim  = ANIM_NONE;
int           animStep     = 0;
unsigned long animLastStep = 0;
int           showAllIndex = 0;

const Animation FULL_LIST[] = {
  ANIM_WAKEUP, ANIM_RESET, ANIM_MOVE_RIGHT, ANIM_MOVE_LEFT,
  ANIM_BLINK_LONG, ANIM_BLINK, ANIM_HAPPY, ANIM_ANGRY,
  ANIM_SURPRISED, ANIM_SLEEPY, ANIM_CONFUSED, ANIM_SLEEP,
  ANIM_SACCADE, ANIM_JINGLE
};
const int FULL_LIST_LEN = sizeof(FULL_LIST) / sizeof(FULL_LIST[0]);

const Animation MOOD_MORNING[]   = { ANIM_SLEEPY, ANIM_BLINK_LONG, ANIM_BLINK, ANIM_SLEEPY, ANIM_RESET };
const Animation MOOD_DAY[]       = { ANIM_WAKEUP, ANIM_MOVE_RIGHT, ANIM_MOVE_LEFT, ANIM_BLINK,
                                     ANIM_HAPPY, ANIM_SACCADE, ANIM_CONFUSED, ANIM_RESET };
const Animation MOOD_EVENING[]   = { ANIM_CONFUSED, ANIM_SACCADE, ANIM_BLINK_LONG, ANIM_MOVE_LEFT, ANIM_RESET };
const Animation MOOD_NIGHT[]     = { ANIM_SLEEP, ANIM_BLINK_LONG, ANIM_SLEEP, ANIM_RESET };
const Animation MOOD_BORED_SEQ[] = { ANIM_MOVE_RIGHT, ANIM_BLINK_LONG, ANIM_SLEEPY };

const int MOOD_MORNING_LEN  = sizeof(MOOD_MORNING)   / sizeof(MOOD_MORNING[0]);
const int MOOD_DAY_LEN      = sizeof(MOOD_DAY)        / sizeof(MOOD_DAY[0]);
const int MOOD_EVENING_LEN  = sizeof(MOOD_EVENING)    / sizeof(MOOD_EVENING[0]);
const int MOOD_NIGHT_LEN    = sizeof(MOOD_NIGHT)      / sizeof(MOOD_NIGHT[0]);
const int MOOD_BORED_LEN    = sizeof(MOOD_BORED_SEQ)  / sizeof(MOOD_BORED_SEQ[0]);

int           moodAnimIndex  = 0;
int           boredAnimIndex = 0;
MoodState     moodState      = MOOD_NORMAL;
unsigned long lastTouchTime  = 0;

const unsigned long T_BLINK   = 16;
const unsigned long T_WAKEUP  = 20;
const unsigned long T_MOVE    = 18;
const unsigned long T_HAPPY   = 18;
const unsigned long T_SACCADE = 20;
const unsigned long T_EXPR    = 20;
const unsigned long HOLD_1000 = 1000;
const unsigned long HOLD_1500 = 1500;

// Menu labels — index matches menuTargetMode() switch cases
const char* MENU_LABELS[] = {
  "Mood", "Show All", "Clock",
  "Timer", "Stopwatch", "Weather", "Battery"
};
const int MENU_COUNT   = 7;
int       menuSelected = 0;

Button btnSelector = {BTN_SELECTOR, HIGH, HIGH, 0, false};
Button btnInc      = {BTN_INC,      HIGH, HIGH, 0, false};
Button btnMenu     = {BTN_MENU,     HIGH, HIGH, 0, false};
Button btnSet      = {BTN_SET,      HIGH, HIGH, 0, false};

int lastChimeHour = -1;

uint8_t  timerDigits[6]  = {0,0,0,0,0,0};
int      selectedDigit   = 0;
uint32_t timerTotalSecs  = 0;
uint32_t timerRemainSecs = 0;
unsigned long timerLastTick = 0;

unsigned long alarmStartMs = 0;
const unsigned long ALARM_AUTO_DISMISS = 30000;

bool          blinkVisible    = true;
unsigned long lastBlinkToggle = 0;
const unsigned long SETUP_BLINK_MS = 400;
const unsigned long PAUSE_BLINK_MS = 600;

bool          alarmShowFace = true;
unsigned long alarmFlipMs   = 0;
const unsigned long ALARM_FLIP_MS = 600;

bool          showingDone = false;
unsigned long doneStartMs = 0;
const unsigned long DONE_MS = 1500;

SwState       swState        = SW_STOPPED;
uint32_t      swElapsedMs    = 0;
unsigned long swStartedAt    = 0;
bool          swResetHandled = false;
const unsigned long SW_RESET_MS = 2000;

char          wxTemp[8]   = "--";
char          wxDesc[32]  = "Loading...";
int           wxCondCode  = 0;
unsigned long wxLastFetch = 0;
bool          wxFetched   = false;
unsigned long weatherEnteredAt = 0;

// ── Battery ───────────────────────────────────────────────────
const int    BATTERY_ADC_PIN       = 7;     // GPIO7, ADC1_CH6 ← divider midpoint
const float  BATTERY_DIVIDER_RATIO = 2.0f;  // 100k/100k → Vbatt = Vadc * 2
const float  BATTERY_EMPTY_V       = 3.0f;
const float  BATTERY_FULL_V        = 4.2f;
const int    BATTERY_LOW_PCT       = 20;
const unsigned long BATTERY_CHECK_INTERVAL = 30000UL; // re-check every 30s
const unsigned long BATTERY_WARN_MS        = 4000UL;  // popup shown for 4s

int           batteryPercent        = 100;
float         batteryVoltage        = 4.2f;
unsigned long batteryLastCheck      = 0;
unsigned long batteryScreenLastDraw = 0;
bool          batteryLowWarned      = false;  // prevents repeat popups until recovered
bool          showingLowBattery     = false;
unsigned long lowBatteryPopupAt     = 0;

int           lastRaw          = LOW;
int           stableState      = LOW;
unsigned long lastDebounceTime = 0;
int           tapCount         = 0;
unsigned long firstTapTime     = 0;
bool          tapWindowOpen    = false;
bool          touchHeld        = false;
unsigned long touchHeldStart   = 0;
bool          longPressHandled = false;

unsigned long jingleBlinkNext = 0;
int sacc_dx = 0, sacc_dy = 0;
const int AMP_X = 8, AMP_Y = 6, SACC_BLINK = 8;

unsigned long lastClockDraw = 0;

const char* dayNames[]   = {"SUNDAY","MONDAY","TUESDAY","WEDNESDAY",
                             "THURSDAY","FRIDAY","SATURDAY"};
const char* monthNames[] = {"JAN","FEB","MAR","APR","MAY","JUN",
                             "JUL","AUG","SEP","OCT","NOV","DEC"};

// ════════════════════════════════════════════════════════════════
// ⑥  FORWARD DECLARATIONS
// ════════════════════════════════════════════════════════════════

void enterTimerSetup();
void startAnim(Animation a);
bool tickCurrentAnim();
void drawMenu();

// ════════════════════════════════════════════════════════════════
// ⑦  FUNCTIONS
// ════════════════════════════════════════════════════════════════

// ── Button helpers ────────────────────────────────────────────

void updateButton(Button& b) {
  b.pressed = false;
  int raw = digitalRead(b.pin);
  if (raw != b.lastRaw) b.lastDebounce = millis();
  b.lastRaw = raw;
  if (millis() - b.lastDebounce < DEBOUNCE_MS) return;
  if (raw == LOW && b.stable == HIGH) b.pressed = true;
  b.stable = raw;
}

void updateAllButtons() {
  updateButton(btnSelector);
  updateButton(btnInc);
  updateButton(btnMenu);
  updateButton(btnSet);
}

// ── Touch detection ───────────────────────────────────────────

int readTap() {
  int raw = digitalRead(SIGNAL_PIN);
  if (raw != lastRaw) lastDebounceTime = millis();
  lastRaw = raw;
  if (millis() - lastDebounceTime < DEBOUNCE_MS) return 0;

  if (raw == HIGH && stableState == LOW) {
    touchHeld = true; touchHeldStart = millis(); longPressHandled = false;
    lastTouchTime = millis();
  }
  if (raw == LOW && stableState == HIGH) touchHeld = false;

  int result = 0;
  if (raw == HIGH && stableState == LOW) {
    if (!tapWindowOpen) { tapWindowOpen = true; firstTapTime = millis(); tapCount = 1; }
    else tapCount++;
  }
  if (tapWindowOpen && (millis() - firstTapTime) > DOUBLE_TAP_WINDOW + 50) {
    tapWindowOpen = false; result = tapCount; tapCount = 0;
  }
  stableState = raw;
  return result;
}

int checkLongPress() {
  if (!touchHeld || longPressHandled) return 0;
  if (millis() - touchHeldStart >= TIMER_LONG_MS) {
    longPressHandled = true; return 5;
  }
  return 0;
}

void checkSwReset() {
  if (currentMode != MODE_STOPWATCH) return;
  if (touchHeld && !swResetHandled) {
    if (millis() - touchHeldStart >= SW_RESET_MS) {
      swResetHandled = true;
      swState = SW_STOPPED; swElapsedMs = 0; swStartedAt = 0;
      buzzer_beep(NOTE_C4, 60); delay(80); buzzer_beep(NOTE_C4, 60);
      Serial.println("[ SW RESET ]");
    }
  }
  if (!touchHeld) swResetHandled = false;
}

// ── Drawing helpers ───────────────────────────────────────────

int safe_radius(int r, int w, int h) {
  if (w < 2*(r+1)) r = w/2 - 1;
  if (h < 2*(r+1)) r = h/2 - 1;
  return (r < 0) ? 0 : r;
}

void draw_eyes() {
  g_draw_filled_round_rect(
    left_eye.x  - left_eye.width/2,  left_eye.y  - left_eye.height/2,
    left_eye.width,  left_eye.height,
    safe_radius(corner_radius, left_eye.width,  left_eye.height), G_COLOR_WHITE);
  g_draw_filled_round_rect(
    right_eye.x - right_eye.width/2, right_eye.y - right_eye.height/2,
    right_eye.width, right_eye.height,
    safe_radius(corner_radius, right_eye.width, right_eye.height), G_COLOR_WHITE);
}

void draw_frame() { g_clear_display(); draw_eyes(); g_update_display(); }

void reset_eyes(bool update = true) {
  left_eye  = {REF_EYE_HEIGHT, REF_EYE_WIDTH,
               SCREEN_WIDTH/2 - REF_EYE_WIDTH/2 - REF_SPACE_BETWEEN_EYE/2, SCREEN_HEIGHT/2};
  right_eye = {REF_EYE_HEIGHT, REF_EYE_WIDTH,
               SCREEN_WIDTH/2 + REF_EYE_WIDTH/2 + REF_SPACE_BETWEEN_EYE/2, SCREEN_HEIGHT/2};
  corner_radius = REF_CORNER_RADIUS;
  if (update) draw_frame();
}

void drawCentered(int y, const char* str) {
  g_draw_str((SCREEN_WIDTH - g_get_str_width(str)) / 2, y, str);
}

// ── Mood helpers ──────────────────────────────────────────────

void getMoodPlaylist(const Animation** list, int* len) {
  struct tm t;
  if (!getLocalTime(&t)) { *list = MOOD_DAY; *len = MOOD_DAY_LEN; return; }
  int h = t.tm_hour;
  if      (h >= 6  && h < 9)  { *list = MOOD_MORNING; *len = MOOD_MORNING_LEN; }
  else if (h >= 9  && h < 18) { *list = MOOD_DAY;      *len = MOOD_DAY_LEN;    }
  else if (h >= 18 && h < 22) { *list = MOOD_EVENING;  *len = MOOD_EVENING_LEN;}
  else                         { *list = MOOD_NIGHT;    *len = MOOD_NIGHT_LEN;  }
}

void tickMoodMode() {
  unsigned long idle = millis() - lastTouchTime;

  if (idle >= BOREDOM_MS && moodState == MOOD_NORMAL) {
    moodState = MOOD_BORED; boredAnimIndex = 0; currentAnim = ANIM_NONE;
    Serial.println("[ BORED ]");
  }

  if (currentAnim == ANIM_NONE) {
    if (moodState == MOOD_BORED) {
      startAnim(MOOD_BORED_SEQ[boredAnimIndex % MOOD_BORED_LEN]);
    } else {
      const Animation* list; int len;
      getMoodPlaylist(&list, &len);
      Animation next = list[moodAnimIndex % len];
      if (next == ANIM_JINGLE) { moodAnimIndex++; next = list[moodAnimIndex % len]; }
      startAnim(next);
    }
  }

  if (tickCurrentAnim()) {
    if (moodState == MOOD_BORED) boredAnimIndex = (boredAnimIndex + 1) % MOOD_BORED_LEN;
    else                         moodAnimIndex++;
    currentAnim = ANIM_NONE;
  }
}

// ── Menu ──────────────────────────────────────────────────────

// Returns the target AppMode for a given menu index (0-based).
AppMode menuTargetMode(int idx) {
  switch (idx) {
    case 0: return MODE_MOOD;         case 1: return MODE_SHOW_ALL;
    case 2: return MODE_CLOCK;        case 3: return MODE_TIMER_SETUP;
    case 4: return MODE_STOPWATCH;    case 5: return MODE_WEATHER;
    case 6: return MODE_BATTERY;
    default: return MODE_MOOD;
  }
}

void drawMenu() {
  g_clear_display(); g_set_font_small();
  drawCentered(8, "[ MENU ]");
  g_draw_hline(0, 10, SCREEN_WIDTH);
  int startItem = menuSelected >= 4 ? menuSelected - 3 : 0;
  if (startItem + 4 > MENU_COUNT) startItem = MENU_COUNT - 4;
  if (startItem < 0) startItem = 0;
  const int startY = 20, lineH = 11;
  for (int i = 0; i < 4 && (startItem+i) < MENU_COUNT; i++) {
    int idx = startItem+i, y = startY+i*lineH;
    if (idx == menuSelected) g_draw_str(2, y, ">");
    g_draw_str(12, y, MENU_LABELS[idx]);
  }
  if (MENU_COUNT > 4) {
    for (int i = 0; i < MENU_COUNT; i++) {
      int dotX = SCREEN_WIDTH-4, dotY = 12+(int)((float)i/MENU_COUNT*50);
      if (i == menuSelected) g_draw_filled_round_rect(dotX-1,dotY-1,3,3,1,G_COLOR_WHITE);
      else                   g_draw_hline(dotX,dotY,2);
    }
  }
  g_update_display();
}

void openMenu() {
  modeBeforeMenu = currentMode;
  if (currentMode == MODE_TIMER_RUNNING) {
    currentMode = MODE_TIMER_PAUSED; blinkVisible = true; lastBlinkToggle = millis();
  }
  if (currentMode == MODE_STOPWATCH && swState == SW_RUNNING) {
    swElapsedMs += (uint32_t)(millis()-swStartedAt); swState = SW_STOPPED;
  }
  currentMode = MODE_MENU; currentAnim = ANIM_NONE;
  buzzer_beep(NOTE_C5, 40); Serial.println("[ MENU OPEN ]"); drawMenu();
}

void closeMenu() {
  currentMode = modeBeforeMenu; buzzer_beep(NOTE_G4, 40); Serial.println("[ MENU CLOSE ]");
}

// Applies the confirmed menu selection and transitions to the target mode.
void confirmMenuSelection() {
  AppMode target = menuTargetMode(menuSelected);
  buzzer_beep(NOTE_E5,60); delay(80); buzzer_beep(NOTE_G5,100);
  Serial.print("[ MENU SELECT: "); Serial.print(MENU_LABELS[menuSelected]); Serial.println(" ]");
  currentAnim = ANIM_NONE;
  switch (target) {
    case MODE_MOOD:
      currentMode=MODE_MOOD; moodAnimIndex=0; moodState=MOOD_NORMAL; lastTouchTime=millis(); break;
    case MODE_SHOW_ALL:
      currentMode=MODE_SHOW_ALL; showAllIndex=0; break;
    case MODE_CLOCK:
      currentMode=MODE_CLOCK; clockShownAt=millis(); break;
    case MODE_TIMER_SETUP:
      memset(timerDigits,0,sizeof(timerDigits)); enterTimerSetup(); return;
    case MODE_STOPWATCH:
      currentMode=MODE_STOPWATCH; break;
    case MODE_WEATHER:
      currentMode=MODE_WEATHER; weatherEnteredAt=millis();
      if (!wxFetched) wxLastFetch=0; break;
    case MODE_BATTERY:
      currentMode = MODE_BATTERY;
      updateBattery();   // refresh immediately on entry
      break;
    default: currentMode=MODE_MOOD; break;
  }
}

// ── Animation starters ────────────────────────────────────────

void startAnim(Animation a) {
  currentAnim=a; animStep=0; animLastStep=millis();
  switch(a) {
    case ANIM_WAKEUP:
      reset_eyes(false); left_eye.height=right_eye.height=2; corner_radius=0; draw_frame(); break;
    case ANIM_SLEEP:
      reset_eyes(false); left_eye.height=right_eye.height=2;
      left_eye.width=right_eye.width=REF_EYE_WIDTH; corner_radius=0; draw_frame(); break;
    case ANIM_BLINK: case ANIM_BLINK_LONG: case ANIM_MOVE_RIGHT: case ANIM_MOVE_LEFT:
      reset_eyes(false); break;
    default: reset_eyes(true); break;
  }
}

// ── Animation tickers ─────────────────────────────────────────

bool tick_wakeup() {
  if (millis()-animLastStep<T_WAKEUP) return false;
  animLastStep=millis();
  int h=2+animStep*2;
  if (h>REF_EYE_HEIGHT) { reset_eyes(true); return true; }
  left_eye.height=right_eye.height=h;
  corner_radius=min((int)map(h,2,REF_EYE_HEIGHT,1,REF_CORNER_RADIUS),h/2);
  draw_frame(); animStep++; return false;
}

bool tick_blink(bool longVer) {
  const int S=12,W=3;
  if (animStep<3) {
    if (millis()-animLastStep<T_BLINK) return false;
    animLastStep=millis();
    left_eye.height-=S; right_eye.height-=S; left_eye.width+=W; right_eye.width+=W;
    int h=left_eye.height;
    corner_radius=min((int)map(h,4,REF_EYE_HEIGHT,1,REF_CORNER_RADIUS),h/2);
    draw_frame(); animStep++;
  } else if (animStep<6) {
    if (millis()-animLastStep<T_BLINK) return false;
    animLastStep=millis();
    left_eye.height+=S; right_eye.height+=S; left_eye.width-=W; right_eye.width-=W;
    int h=left_eye.height;
    corner_radius=min((int)map(h,4,REF_EYE_HEIGHT,1,REF_CORNER_RADIUS),h/2);
    draw_frame(); animStep++;
  } else {
    if (longVer && millis()-animLastStep<HOLD_1000) return false;
    reset_eyes(true); return true;
  }
  return false;
}

bool tick_move_big(int dir) {
  const int O=1,MA=2,BA=5;
  if (animStep<6) {
    if (millis()-animLastStep<T_MOVE) return false;
    animLastStep=millis(); bool c=(animStep<3);
    left_eye.x+=MA*dir; right_eye.x+=MA*dir;
    left_eye.height+=c?-BA:BA; right_eye.height+=c?-BA:BA;
    EyeState* big=(dir>0)?&right_eye:&left_eye; big->height+=O; big->width+=O;
    draw_frame(); animStep++;
  } else if (animStep==6) {
    if (millis()-animLastStep<HOLD_1000) return false;
    animLastStep=millis(); animStep++;
  } else if (animStep<13) {
    if (millis()-animLastStep<T_MOVE) return false;
    animLastStep=millis(); bool c=(animStep<10);
    left_eye.x-=MA*dir; right_eye.x-=MA*dir;
    left_eye.height+=c?-BA:BA; right_eye.height+=c?-BA:BA;
    EyeState* big=(dir>0)?&right_eye:&left_eye; big->height-=O; big->width-=O;
    draw_frame(); animStep++;
  } else { reset_eyes(true); return true; }
  return false;
}

bool tick_happy() {
  if (animStep<10) {
    if (millis()-animLastStep<T_HAPPY) return false;
    animLastStep=millis(); g_clear_display(); draw_eyes();
    int off=REF_EYE_HEIGHT/2-animStep*2;
    g_draw_filled_triangle(left_eye.x-left_eye.width/2-1,left_eye.y+off,
      left_eye.x+left_eye.width/2+1,left_eye.y+5+off,
      left_eye.x-left_eye.width/2-1,left_eye.y+left_eye.height+off,G_COLOR_BLACK);
    g_draw_filled_triangle(right_eye.x+right_eye.width/2+1,right_eye.y+off,
      right_eye.x-right_eye.width/2-2,right_eye.y+5+off,
      right_eye.x+right_eye.width/2+1,right_eye.y+right_eye.height+off,G_COLOR_BLACK);
    g_update_display(); animStep++;
  } else {
    if (millis()-animLastStep<HOLD_1500) return false;
    reset_eyes(true); return true;
  }
  return false;
}

bool tick_saccade() {
  if (animStep>=80) { reset_eyes(true); return true; }
  if (millis()-animLastStep<T_SACCADE) return false;
  animLastStep=millis();
  int ss=animStep%4;
  if (ss==0) { sacc_dx=random(-1,2); sacc_dy=random(-1,2); }
  int dir=(ss<2)?1:-1, hd=(ss%2==0)?-SACC_BLINK:SACC_BLINK;
  left_eye.x+=AMP_X*sacc_dx*dir; right_eye.x+=AMP_X*sacc_dx*dir;
  left_eye.y+=AMP_Y*sacc_dy*dir; right_eye.y+=AMP_Y*sacc_dy*dir;
  left_eye.height+=hd; right_eye.height+=hd;
  draw_frame(); animStep++; return false;
}

bool tick_sleep() { if (millis()-animLastStep<HOLD_1000) return false; return true; }

bool tick_angry() {
  const int MORPH=8;
  if (animStep<MORPH) {
    if (millis()-animLastStep<T_EXPR) return false;
    animLastStep=millis(); g_clear_display(); draw_eyes();
    float p=(float)animStep/(MORPH-1); int drop=(int)(p*(left_eye.height*0.55f));
    g_draw_filled_triangle(left_eye.x-left_eye.width/2,left_eye.y-left_eye.height/2,
      left_eye.x+left_eye.width/2,left_eye.y-left_eye.height/2+drop,
      left_eye.x-left_eye.width/2,left_eye.y-left_eye.height/2+drop+4,G_COLOR_BLACK);
    g_draw_filled_triangle(right_eye.x+right_eye.width/2,right_eye.y-right_eye.height/2,
      right_eye.x-right_eye.width/2,right_eye.y-right_eye.height/2+drop,
      right_eye.x+right_eye.width/2,right_eye.y-right_eye.height/2+drop+4,G_COLOR_BLACK);
    g_update_display(); animStep++;
  } else if (animStep==MORPH) {
    if (millis()-animLastStep<HOLD_1500) return false;
    animLastStep=millis(); animStep++;
  } else { reset_eyes(true); return true; }
  return false;
}

bool tick_surprised() {
  const int MORPH=6,EXPAND=8;
  if (animStep<MORPH) {
    if (millis()-animLastStep<T_EXPR) return false;
    animLastStep=millis();
    float p=(float)animStep/(MORPH-1); int grow=(int)(p*EXPAND);
    reset_eyes(false);
    left_eye.height+=grow; left_eye.width+=grow;
    right_eye.height+=grow; right_eye.width+=grow;
    left_eye.y-=grow/2; right_eye.y-=grow/2;
    corner_radius=REF_CORNER_RADIUS+grow/2;
    g_clear_display(); draw_eyes();
    int offset=(int)(p*8);
    int ly=left_eye.y-left_eye.height/2-5-offset;
    int ry=right_eye.y-right_eye.height/2-5-offset;
    for(int i=-1;i<=1;i++) g_draw_hline(left_eye.x-left_eye.width/2,ly+i,left_eye.width);
    for(int i=-1;i<=1;i++) g_draw_hline(right_eye.x-right_eye.width/2,ry+i,right_eye.width);
    g_update_display(); animStep++;
  } else if (animStep==MORPH) {
    if (millis()-animLastStep<HOLD_1000) return false;
    animLastStep=millis(); animStep++;
  } else { reset_eyes(true); return true; }
  return false;
}

bool tick_sleepy() {
  if (animStep<10) {
    if (millis()-animLastStep<60) return false;
    animLastStep=millis(); g_clear_display(); draw_eyes();
    float p=(float)animStep/9.0f; int droopH=(int)(p*(left_eye.height*0.6f));
    g_draw_filled_round_rect(left_eye.x-left_eye.width/2,left_eye.y-left_eye.height/2,
      left_eye.width,droopH,3,G_COLOR_BLACK);
    g_update_display(); animStep++;
  } else if (animStep==10) {
    if (millis()-animLastStep<HOLD_1000) return false;
    animLastStep=millis(); animStep++;
  } else if (animStep<15) {
    if (millis()-animLastStep<80) return false;
    animLastStep=millis(); reset_eyes(false);
    int close=(animStep-11)*8;
    left_eye.height=max(2,REF_EYE_HEIGHT-close);
    right_eye.height=max(2,REF_EYE_HEIGHT-close);
    corner_radius=2; draw_frame(); animStep++;
  } else if (animStep==15) {
    if (millis()-animLastStep<HOLD_1500) return false;
    animLastStep=millis(); animStep++;
  } else { reset_eyes(true); return true; }
  return false;
}

bool tick_confused() {
  const int MORPH=8;
  if (animStep<MORPH) {
    if (millis()-animLastStep<T_EXPR) return false;
    animLastStep=millis(); float p=(float)animStep/(MORPH-1);
    reset_eyes(false);
    left_eye.height=REF_EYE_HEIGHT-(int)(p*(REF_EYE_HEIGHT*0.55f));
    left_eye.width=REF_EYE_WIDTH+(int)(p*6);
    right_eye.height=REF_EYE_HEIGHT+(int)(p*10);
    right_eye.width=REF_EYE_WIDTH+(int)(p*6);
    right_eye.y=SCREEN_HEIGHT/2-(int)(p*4);
    corner_radius=(int)map(left_eye.height,4,REF_EYE_HEIGHT,2,REF_CORNER_RADIUS);
    g_clear_display(); draw_eyes();
    if (animStep>3) {
      int dotX=right_eye.x, dotY=right_eye.y-right_eye.height/2-6-(int)(p*4);
      g_draw_filled_round_rect(dotX-2,dotY-2,5,5,2,G_COLOR_WHITE);
    }
    g_update_display(); animStep++;
  } else if (animStep==MORPH) {
    if (millis()-animLastStep<HOLD_1500) return false;
    animLastStep=millis(); animStep++;
  } else { reset_eyes(true); return true; }
  return false;
}

void startJingle() {
  reset_eyes(true); currentAnim=ANIM_JINGLE;
  buzzer_play(SONG_JINGLE_BELLS); jingleBlinkNext=millis()+2000;
}

bool tick_jingle() {
  if (millis()>jingleBlinkNext) {
    jingleBlinkNext=millis()+random(1500,3000);
    for(int i=0;i<3;i++){
      reset_eyes(false);
      left_eye.height=max(4,left_eye.height-12);
      right_eye.height=max(4,right_eye.height-12);
      draw_frame(); delay(14);
    }
    reset_eyes(true);
  }
  return !buzzer_is_playing();
}

bool tickCurrentAnim() {
  switch(currentAnim) {
    case ANIM_WAKEUP:     return tick_wakeup();
    case ANIM_BLINK:      return tick_blink(false);
    case ANIM_BLINK_LONG: return tick_blink(true);
    case ANIM_MOVE_RIGHT: return tick_move_big(1);
    case ANIM_MOVE_LEFT:  return tick_move_big(-1);
    case ANIM_HAPPY:      return tick_happy();
    case ANIM_SLEEP:      return tick_sleep();
    case ANIM_SACCADE:    return tick_saccade();
    case ANIM_RESET:      reset_eyes(true); return true;
    case ANIM_ANGRY:      return tick_angry();
    case ANIM_SURPRISED:  return tick_surprised();
    case ANIM_SLEEPY:     return tick_sleepy();
    case ANIM_CONFUSED:   return tick_confused();
    case ANIM_JINGLE:     return tick_jingle();
    default:              return true;
  }
}

// ── Battery ───────────────────────────────────────────────────

float readBatteryVoltage() {
  const int SAMPLES = 16;
  uint32_t sum = 0;
  for (int i = 0; i < SAMPLES; i++) {
    sum += analogReadMilliVolts(BATTERY_ADC_PIN);
    delayMicroseconds(200);
  }
  float avgMv = sum / (float)SAMPLES;
  return (avgMv / 1000.0f) * BATTERY_DIVIDER_RATIO;
}



void updateBattery() {
  batteryVoltage = readBatteryVoltage();
  
}



void showBattery() {
  g_clear_display(); g_set_font_small();
  drawCentered(8, "BATTERY"); g_draw_hline(0, 11, SCREEN_WIDTH);
  char vBuf[12]; snprintf(vBuf, sizeof(vBuf), "%.2fV", batteryVoltage);
  display.setFont(u8g2_font_logisoso20_tf);   // full ASCII version
  drawCentered(38, vBuf);
  g_update_display();
}
// ── Clock ─────────────────────────────────────────────────────

void showClock() {
  if (millis()-lastClockDraw<100) return;
  lastClockDraw=millis();
  struct tm t; if (!getLocalTime(&t)) return;
  g_clear_display(); g_set_font_small();
  drawCentered(10,dayNames[t.tm_wday]); g_draw_hline(0,13,SCREEN_WIDTH);
  char tb[12]; snprintf(tb,sizeof(tb),"%02d:%02d:%02d",t.tm_hour,t.tm_min,t.tm_sec);
  g_set_font_large_digits(); drawCentered(40,tb);
  g_draw_hline(0,45,SCREEN_WIDTH);
  char db[16]; snprintf(db,sizeof(db),"%02d %s %04d",t.tm_mday,monthNames[t.tm_mon],t.tm_year+1900);
  g_set_font_small(); drawCentered(57,db); g_update_display();
}

void checkHourlyChime() {
  struct tm t; if (!getLocalTime(&t)) return;
  if (t.tm_min==0 && t.tm_sec==0 && t.tm_hour!=lastChimeHour) {
    lastChimeHour=t.tm_hour; buzzer_play(SONG_HOURLY);
  }
}

// ── Weather ───────────────────────────────────────────────────

void fetchWeather() {
  if(WiFi.status()!=WL_CONNECTED){strncpy(wxDesc,"No WiFi",sizeof(wxDesc));return;}
  char url[180];
  snprintf(url,sizeof(url),
    "http://api.openweathermap.org/data/2.5/weather?q=pune,IN&units=metric&APPID=%s",owmApiKey);
  HTTPClient http; http.begin(url); http.setTimeout(10000);
  int code=http.GET();
  if(code==200){
    String payload=http.getString();
    DynamicJsonDocument doc(2048);
    if(!deserializeJson(doc,payload)){
      float temp=doc["main"]["temp"].as<float>();
      int id=doc["weather"][0]["id"].as<int>();
      const char* desc=doc["weather"][0]["description"].as<const char*>();
      snprintf(wxTemp,sizeof(wxTemp),"%.0fC",temp);
      strncpy(wxDesc,desc?desc:"?",sizeof(wxDesc));
      wxCondCode=id; wxFetched=true;
      Serial.print("[ WEATHER: "); Serial.print(wxTemp);
      Serial.print(" "); Serial.print(wxDesc); Serial.println(" ]");
    }
  } else { snprintf(wxDesc,sizeof(wxDesc),"Err %d",code); }
  http.end();
}

void showWeather() {
  if(millis()-weatherEnteredAt>=WEATHER_TIMEOUT){
    currentMode=MODE_MOOD; moodAnimIndex=0; moodState=MOOD_NORMAL;
    lastTouchTime=millis(); currentAnim=ANIM_NONE; return;
  }
  if(!wxFetched||millis()-wxLastFetch>=WEATHER_REFRESH){
    wxLastFetch=millis();
    g_clear_display(); g_set_font_small(); drawCentered(20,"Fetching..."); g_update_display();
    fetchWeather();
  }
  g_clear_display(); g_set_font_small();
  drawCentered(10,"WEATHER"); g_draw_hline(0,13,SCREEN_WIDTH);
  drawCentered(28,"Pune, IN");
  g_set_font_medium(); drawCentered(46,wxTemp);
  g_set_font_small(); drawCentered(58,wxDesc);
  g_update_display();
}

// ── Timer ─────────────────────────────────────────────────────

uint32_t digitsToSecs(){
  return (timerDigits[0]*10+timerDigits[1])*3600
       + (timerDigits[2]*10+timerDigits[3])*60
       +  timerDigits[4]*10+timerDigits[5];
}
void secsToDigits(uint32_t secs){
  uint32_t h=secs/3600;secs%=3600;uint32_t m=secs/60;secs%=60;
  timerDigits[0]=h/10;timerDigits[1]=h%10;timerDigits[2]=m/10;timerDigits[3]=m%10;
  timerDigits[4]=secs/10;timerDigits[5]=secs%10;
}
void validateFields(){
  uint8_t h=timerDigits[0]*10+timerDigits[1];if(h>23){timerDigits[0]=0;timerDigits[1]=0;}
  uint8_t m=timerDigits[2]*10+timerDigits[3];if(m>59){timerDigits[2]=0;timerDigits[3]=0;}
  uint8_t s=timerDigits[4]*10+timerDigits[5];if(s>59){timerDigits[4]=0;timerDigits[5]=0;}
}
void incrementSelected(){timerDigits[selectedDigit]=(timerDigits[selectedDigit]+1)%10;validateFields();}

void enterTimerSetup(){
  buzzer_stop();currentMode=MODE_TIMER_SETUP;selectedDigit=0;
  blinkVisible=true;lastBlinkToggle=millis();currentAnim=ANIM_NONE;
  Serial.println("\n[ TIMER SETUP ]");
}
void startCountdown(){
  timerTotalSecs=digitsToSecs();timerRemainSecs=timerTotalSecs;
  timerLastTick=millis();currentMode=MODE_TIMER_RUNNING;
  Serial.println("[ TIMER RUNNING ]");
}
void triggerAlarm(){
  currentMode=MODE_TIMER_ALARM;alarmStartMs=millis();
  alarmShowFace=true;alarmFlipMs=millis();
  buzzer_play(SONG_TIMER_ALARM);startAnim(ANIM_SURPRISED);
  Serial.println("[ TIMER ALARM ]");
}
void dismissAlarm(){
  buzzer_stop();showingDone=true;doneStartMs=millis();
  currentMode=MODE_MOOD;currentAnim=ANIM_NONE;
  moodAnimIndex=0;moodState=MOOD_NORMAL;lastTouchTime=millis();
  g_clear_display();g_set_font_small();drawCentered(35,"Done!");g_update_display();
  Serial.println("[ TIMER DONE ]");
}
void showTimerSetup(){
  if(millis()-lastBlinkToggle>=SETUP_BLINK_MS){blinkVisible=!blinkVisible;lastBlinkToggle=millis();}
  g_clear_display();g_set_font_small();drawCentered(10,"TIMER");g_draw_hline(0,13,SCREEN_WIDTH);
  char buf[9];
  for(int i=0;i<6;i++) buf[i+(i>=2)+(i>=4)]=(i==selectedDigit&&!blinkVisible)?' ':'0'+timerDigits[i];
  buf[2]=':';buf[5]=':';buf[8]='\0';
  g_set_font_large_digits();drawCentered(40,buf);g_update_display();
}
void showTimerRunning(){
  if(millis()-timerLastTick>=1000){timerLastTick+=1000;
    if(timerRemainSecs>0)timerRemainSecs--;
    if(timerRemainSecs==0){triggerAlarm();return;}
  }
  secsToDigits(timerRemainSecs);
  char buf[9];
  buf[0]='0'+timerDigits[0];buf[1]='0'+timerDigits[1];buf[2]=':';
  buf[3]='0'+timerDigits[2];buf[4]='0'+timerDigits[3];buf[5]=':';
  buf[6]='0'+timerDigits[4];buf[7]='0'+timerDigits[5];buf[8]='\0';
  g_clear_display();g_set_font_small();drawCentered(10,"TIMER");g_draw_hline(0,13,SCREEN_WIDTH);
  g_set_font_large_digits();drawCentered(40,buf);g_update_display();
}
void showTimerPaused(){
  if(millis()-lastBlinkToggle>=PAUSE_BLINK_MS){blinkVisible=!blinkVisible;lastBlinkToggle=millis();}
  secsToDigits(timerRemainSecs);
  char buf[9];
  if(blinkVisible){
    buf[0]='0'+timerDigits[0];buf[1]='0'+timerDigits[1];buf[2]=':';
    buf[3]='0'+timerDigits[2];buf[4]='0'+timerDigits[3];buf[5]=':';
    buf[6]='0'+timerDigits[4];buf[7]='0'+timerDigits[5];buf[8]='\0';
  } else strcpy(buf,"  :  :  ");
  g_clear_display();g_set_font_small();drawCentered(10,"TIMER");g_draw_hline(0,13,SCREEN_WIDTH);
  g_set_font_large_digits();drawCentered(40,buf);g_update_display();
}
void showTimerAlarm(){
  if(millis()-alarmStartMs>=ALARM_AUTO_DISMISS){dismissAlarm();return;}
  if(millis()-alarmFlipMs>=ALARM_FLIP_MS){alarmFlipMs=millis();alarmShowFace=!alarmShowFace;}
  if(alarmShowFace){
    if(currentAnim!=ANIM_SURPRISED) startAnim(ANIM_SURPRISED);
    tickCurrentAnim();
  } else {
    g_clear_display();g_set_font_small();drawCentered(10,"TIMER");g_draw_hline(0,13,SCREEN_WIDTH);
    g_set_font_large_digits();drawCentered(40,"00:00:00");g_update_display();
  }
}

// ── Stopwatch ─────────────────────────────────────────────────

void showStopwatch(){
  uint32_t displayMs=swElapsedMs;
  if(swState==SW_RUNNING) displayMs+=(uint32_t)(millis()-swStartedAt);
  uint32_t totalSecs=displayMs/1000;
  if(totalSecs>359999UL)totalSecs=359999UL;
  uint32_t hh=totalSecs/3600,mm=(totalSecs%3600)/60,ss=totalSecs%60;
  char timeBuf[9];snprintf(timeBuf,sizeof(timeBuf),"%02lu:%02lu:%02lu",hh,mm,ss);
  g_clear_display();g_set_font_small();
  drawCentered(10,"STOPWATCH");g_draw_hline(0,13,SCREEN_WIDTH);
  g_set_font_large_digits();drawCentered(40,timeBuf);
  g_set_font_small();drawCentered(57,swState==SW_RUNNING?"RUNNING":"STOPPED");
  g_update_display();
}

// ════════════════════════════════════════════════════════════════
// SETUP
// ════════════════════════════════════════════════════════════════

void setup() {
  Serial.begin(115200); delay(3000);

  // Full WiFi reset before reconnecting
  esp_wifi_stop();
  esp_wifi_deinit();
  delay(500);

  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  esp_wifi_init(&cfg);
  delay(500);

  WiFi.mode(WIFI_STA);
  WiFi.disconnect(true);
  delay(1000);

  Serial.print("MAC after reset: ");
  Serial.println(WiFi.macAddress());

  Serial.println("Scanning...");
  int n = WiFi.scanNetworks();
  Serial.print("Found networks: ");
  Serial.println(n);

  pinMode(SIGNAL_PIN,   INPUT);
  pinMode(BTN_SELECTOR, INPUT_PULLUP);
  pinMode(BTN_INC,      INPUT_PULLUP);
  pinMode(BTN_MENU,     INPUT_PULLUP);
  pinMode(BTN_SET,      INPUT_PULLUP);

  analogReadResolution(12);
  pinMode(BATTERY_ADC_PIN, INPUT);

  g_init_display(); buzzer_init();

  // Start with minimal eye slit — grows open in wakeup animation
  reset_eyes(false);
  left_eye.height=right_eye.height=2;
  left_eye.width=right_eye.width=REF_EYE_WIDTH;
  corner_radius=0; draw_frame();

  // ── WiFi + NTP ───────────────────────────────────────────────
  WiFi.begin(ssid, password);
  Serial.print("WiFi");
  unsigned long t0=millis();
  while(WiFi.status()!=WL_CONNECTED && millis()-t0<30000){delay(300);Serial.print(".");}
  if(WiFi.status()==WL_CONNECTED){
    Serial.println(" OK");
    configTime(gmtOffset,daylightOffset,ntpServer);
    struct tm t; t0=millis();
    while(!getLocalTime(&t)&&millis()-t0<10000) delay(500);
    Serial.println("NTP synced");
  } else {
    Serial.println(" FAILED");
    // Fall back to manually set time
    time_t e=mktime(&manualTime);
    struct timeval tv={.tv_sec=e}; settimeofday(&tv,NULL);
  }

  // Initial battery reading so the popup logic has a valid baseline
  updateBattery();
  batteryLastCheck = millis();

  // ── Boot sound ───────────────────────────────────────────────
  buzzer_play(SONG_BOOT);

  currentMode=MODE_MOOD; moodAnimIndex=0;
  moodState=MOOD_NORMAL; lastTouchTime=millis();
  startAnim(ANIM_WAKEUP);

  Serial.println("EMO v10 Ready!");
  Serial.println("Touch=gestures");
  Serial.println("Idle 2min=bored");
}

// ════════════════════════════════════════════════════════════════
// MAIN LOOP
// ════════════════════════════════════════════════════════════════

void loop() {
  buzzer_tick();
  updateAllButtons();

  if(showingDone){
    if(millis()-doneStartMs<DONE_MS){
      g_clear_display();g_set_font_small();drawCentered(35,"Done!");g_update_display();return;
    }
    showingDone=false;currentMode=MODE_MOOD;currentAnim=ANIM_NONE;
    moodAnimIndex=0;moodState=MOOD_NORMAL;lastTouchTime=millis();
  }

 if (millis() - batteryLastCheck >= BATTERY_CHECK_INTERVAL) {
    batteryLastCheck = millis();
    updateBattery();
  }

  int  tap=readTap();
  int  longLevel=checkLongPress();
  checkSwReset();

  // Hourly chime skipped while in time-sensitive or UI modes
  if(currentMode!=MODE_TIMER_SETUP  && currentMode!=MODE_TIMER_RUNNING &&
     currentMode!=MODE_TIMER_PAUSED && currentMode!=MODE_TIMER_ALARM   &&
     currentMode!=MODE_MENU){
    checkHourlyChime();
  }

  if(btnMenu.pressed){
    if(currentMode==MODE_MENU) closeMenu(); else openMenu(); return;
  }

  if(currentMode==MODE_MENU){
    if(btnSelector.pressed){menuSelected=(menuSelected+1)%MENU_COUNT;buzzer_beep(NOTE_C5,25);drawMenu();}
    if(btnSet.pressed) confirmMenuSelection(); else drawMenu();
    return;
  }

  if(longLevel==5){
    switch(currentMode){
      case MODE_MOOD: case MODE_SHOW_ALL: case MODE_CLOCK: case MODE_HAPPY:
        buzzer_stop();memset(timerDigits,0,sizeof(timerDigits));enterTimerSetup();return;
      case MODE_TIMER_RUNNING: case MODE_TIMER_PAUSED:
        secsToDigits(timerRemainSecs);buzzer_stop();enterTimerSetup();return;
      case MODE_TIMER_ALARM: dismissAlarm();return;
      default: break;
    }
  }

  if(tap>0){
    if(currentMode==MODE_MOOD && moodState==MOOD_BORED){
      moodState=MOOD_NORMAL;moodAnimIndex=0;currentAnim=ANIM_NONE;
      lastTouchTime=millis();buzzer_beep(NOTE_E5,50);return;
    }
    if(currentMode!=MODE_TIMER_SETUP  && currentMode!=MODE_TIMER_RUNNING &&
       currentMode!=MODE_TIMER_PAUSED && currentMode!=MODE_TIMER_ALARM   &&
       currentMode!=MODE_STOPWATCH    && currentMode!=MODE_MENU){
      if     (tap==2){buzzer_stop();currentMode=MODE_HAPPY;buzzer_play(SONG_HAPPY);startAnim(ANIM_HAPPY);}
      else if(tap==1){buzzer_stop();currentMode=MODE_CLOCK;clockShownAt=millis();currentAnim=ANIM_NONE;buzzer_beep(NOTE_A4,50);}
    }
  }

  switch(currentMode){

    case MODE_MOOD: tickMoodMode(); break;

    case MODE_SHOW_ALL:{
      if(currentAnim==ANIM_NONE){
        Animation next=FULL_LIST[showAllIndex];
        if(next==ANIM_JINGLE) startJingle(); else startAnim(next);
      }
      if(tickCurrentAnim()){
        showAllIndex++;
        if(showAllIndex>=FULL_LIST_LEN){
          currentMode=MODE_MOOD;moodAnimIndex=0;moodState=MOOD_NORMAL;
          lastTouchTime=millis();currentAnim=ANIM_NONE;
        } else currentAnim=ANIM_NONE;
      }
      break;
    }

    case MODE_CLOCK:
      showClock();
      if(millis()-clockShownAt>=CLOCK_TIMEOUT){
        currentMode=MODE_MOOD;moodAnimIndex=0;moodState=MOOD_NORMAL;
        lastTouchTime=millis();currentAnim=ANIM_NONE;
      }
      break;

    case MODE_HAPPY:
      if(tickCurrentAnim()){
        currentMode=MODE_MOOD;moodAnimIndex=0;moodState=MOOD_NORMAL;
        lastTouchTime=millis();currentAnim=ANIM_NONE;
      }
      break;

    case MODE_TIMER_SETUP:{
      if(btnSelector.pressed){selectedDigit=(selectedDigit+1)%6;blinkVisible=true;lastBlinkToggle=millis();buzzer_beep(NOTE_C5,30);}
      if(btnInc.pressed){incrementSelected();buzzer_beep(NOTE_E5,30);}
      if(btnSet.pressed){
        if(digitsToSecs()==0){currentMode=MODE_MOOD;moodAnimIndex=0;moodState=MOOD_NORMAL;lastTouchTime=millis();currentAnim=ANIM_NONE;}
        else startCountdown();
      }
      showTimerSetup();break;
    }

    case MODE_TIMER_RUNNING:{
      if(btnSet.pressed){currentMode=MODE_TIMER_PAUSED;blinkVisible=true;lastBlinkToggle=millis();buzzer_beep(NOTE_G4,40);}
      showTimerRunning();break;
    }

    case MODE_TIMER_PAUSED:{
      if(btnSet.pressed){currentMode=MODE_TIMER_RUNNING;timerLastTick=millis();buzzer_beep(NOTE_E5,40);}
      showTimerPaused();break;
    }

    case MODE_TIMER_ALARM: showTimerAlarm();break;

    case MODE_STOPWATCH:{
      if(btnSet.pressed){
        if(swState==SW_STOPPED){swStartedAt=millis();swState=SW_RUNNING;buzzer_beep(NOTE_E5,60);Serial.println("[ SW START ]");}
        else{swElapsedMs+=(uint32_t)(millis()-swStartedAt);swState=SW_STOPPED;buzzer_beep(NOTE_C5,60);Serial.println("[ SW STOP ]");}
      }
      showStopwatch();break;
    }

    case MODE_WEATHER: showWeather();break;

    case MODE_BATTERY:
      if (millis() - batteryScreenLastDraw >= 1000) {
        batteryScreenLastDraw = millis();
        updateBattery();
      }
      showBattery();
      break;

  }
}
