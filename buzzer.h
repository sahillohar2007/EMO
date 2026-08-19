#ifndef BUZZER_H
#define BUZZER_H

/*
 * buzzer.h — Non-blocking passive buzzer for ESP32
 * ─────────────────────────────────────────────────
 * Uses LEDC peripheral (ledcWriteTone) — NOT tone().
 * tone() does not work on ESP32. LEDC does.
 *
 * ESP32 Arduino core v3.x API:
 *   ledcAttach(pin, freq, resolution)  — replaces ledcSetup + ledcAttachPin
 *   ledcWriteTone(pin, freq)           — use PIN directly, not channel number
 *
 * Wiring:
 *   Passive buzzer + leg → ESP32 GPIO 18
 *   Passive buzzer - leg → ESP32 GND
 *
 * Usage:
 *   buzzer_init();               // call once in setup()
 *   buzzer_play(SONG_HAPPY);     // start a song
 *   buzzer_tick();               // call every loop() — non-blocking
 *   buzzer_beep(880, 80);        // one-shot beep (freq Hz, duration ms)
 *   buzzer_stop();               // silence immediately
 *   buzzer_is_playing();         // returns true if song is active
 *   buzzer_alarm_active();       // returns true if alarm loop is running
 * ─────────────────────────────────────────────────
 */

#define BUZZER_PIN 10

// ── Note frequencies (Hz) ────────────────────────────────────────
#define NOTE_B3   247
#define NOTE_C4   262
#define NOTE_CS4  277
#define NOTE_D4   294
#define NOTE_DS4  311
#define NOTE_E4   330
#define NOTE_F4   349
#define NOTE_FS4  370
#define NOTE_G4   392
#define NOTE_GS4  415
#define NOTE_A4   440
#define NOTE_AS4  466
#define NOTE_B4   494
#define NOTE_C5   523
#define NOTE_CS5  554
#define NOTE_D5   587
#define NOTE_DS5  622
#define NOTE_E5   659
#define NOTE_F5   698
#define NOTE_FS5  740
#define NOTE_G5   784
#define NOTE_GS5  831
#define NOTE_A5   880
#define NOTE_REST 0

// ── Song IDs ─────────────────────────────────────────────────────
enum BuzzerSong {
  SONG_NONE = 0,
  SONG_BOOT,           // short rising startup jingle
  SONG_HAPPY,          // cheerful double-tap reward
  SONG_HOURLY,         // soft hourly chime (3 notes)
  SONG_JINGLE_BELLS,   // 8-bar Jingle Bells
  SONG_HAPPY_BIRTHDAY, // Happy Birthday
  SONG_TIMER_ALARM     // repeating 3-beep alert for timer expiry
};

// ── Note struct ──────────────────────────────────────────────────
struct Note { uint16_t freq; uint16_t dur; }; // freq Hz, dur ms

// ════════════════════════════════════════════════════════════════
// SONG DEFINITIONS
// Each song: array of {freq, duration_ms}, terminated by {0,0}
// ════════════════════════════════════════════════════════════════

// Boot jingle — 4 rising notes
static const Note NOTES_BOOT[] = {
  {NOTE_C4, 80}, {NOTE_E4, 80}, {NOTE_G4, 80}, {NOTE_C5, 160},
  {0, 0}
};

// Happy sound — playful 6-note fanfare
static const Note NOTES_HAPPY[] = {
  {NOTE_E5, 100}, {NOTE_E5, 100}, {NOTE_REST, 50},
  {NOTE_E5, 100}, {NOTE_REST, 50},
  {NOTE_C5, 100}, {NOTE_E5, 150}, {NOTE_G5, 300},
  {0, 0}
};

// Hourly chime — 3 descending soft tones
static const Note NOTES_HOURLY[] = {
  {NOTE_G5, 200}, {NOTE_E5, 200}, {NOTE_C5, 400},
  {0, 0}
};

// Jingle Bells — full first verse
static const Note NOTES_JINGLE[] = {
  {NOTE_E4,200},{NOTE_E4,200},{NOTE_E4,400},
  {NOTE_E4,200},{NOTE_E4,200},{NOTE_E4,400},
  {NOTE_E4,200},{NOTE_G4,200},{NOTE_C4,200},{NOTE_D4,200},{NOTE_E4,600},
  {NOTE_REST,100},
  {NOTE_F4,200},{NOTE_F4,200},{NOTE_F4,200},{NOTE_F4,200},
  {NOTE_F4,200},{NOTE_E4,200},{NOTE_E4,200},{NOTE_E4,100},{NOTE_E4,100},
  {NOTE_E4,200},{NOTE_D4,200},{NOTE_D4,200},{NOTE_E4,200},{NOTE_D4,400},
  {NOTE_G4,400},
  {NOTE_REST,100},
  {NOTE_E4,200},{NOTE_E4,200},{NOTE_E4,400},
  {NOTE_E4,200},{NOTE_E4,200},{NOTE_E4,400},
  {NOTE_E4,200},{NOTE_G4,200},{NOTE_C4,200},{NOTE_D4,200},{NOTE_E4,600},
  {NOTE_REST,100},
  {NOTE_F4,200},{NOTE_F4,200},{NOTE_F4,200},{NOTE_F4,200},
  {NOTE_F4,200},{NOTE_E4,200},{NOTE_E4,200},{NOTE_E4,100},{NOTE_E4,100},
  {NOTE_G4,200},{NOTE_G4,200},{NOTE_F4,200},{NOTE_D4,200},{NOTE_C4,600},
  {0, 0}
};

// Happy Birthday
static const Note NOTES_BIRTHDAY[] = {
  {NOTE_C4,200},{NOTE_C4,100},{NOTE_D4,300},{NOTE_C4,300},
  {NOTE_F4,300},{NOTE_E4,600},{NOTE_REST,100},
  {NOTE_C4,200},{NOTE_C4,100},{NOTE_D4,300},{NOTE_C4,300},
  {NOTE_G4,300},{NOTE_F4,600},{NOTE_REST,100},
  {NOTE_C4,200},{NOTE_C4,100},{NOTE_C5,300},{NOTE_A4,300},
  {NOTE_F4,300},{NOTE_E4,300},{NOTE_D4,600},{NOTE_REST,100},
  {NOTE_AS4,200},{NOTE_AS4,100},{NOTE_A4,300},{NOTE_F4,300},
  {NOTE_G4,300},{NOTE_F4,600},
  {0, 0}
};

// Timer alarm — 3 sharp beeps followed by a ~2s silence gap, then auto-repeats.
// The loop is driven by _alarmLooping flag in buzzer_tick() — no external help needed.
// Pattern per cycle: BEEP(80ms) REST(80ms) × 3 + SILENCE(1700ms) = ~2080ms total
static const Note NOTES_TIMER_ALARM[] = {
  {NOTE_A5,  80}, {NOTE_REST, 80},
  {NOTE_A5,  80}, {NOTE_REST, 80},
  {NOTE_A5,  80}, {NOTE_REST, 80},
  {NOTE_REST, 1700},   // silence gap before next repeat
  {0, 0}
};

// ════════════════════════════════════════════════════════════════
// PLAYER STATE  (all static — lives inside this header)
// ════════════════════════════════════════════════════════════════

static const Note*   _currentSong   = nullptr;
static int           _noteIndex     = 0;
static unsigned long _noteStart     = 0;
static bool          _notePlaying   = false;
static unsigned long _beepEnd       = 0;
static bool          _beepActive    = false;
static bool          _alarmLooping  = false;  // true = replay song on end

// ════════════════════════════════════════════════════════════════
// PUBLIC API
// ════════════════════════════════════════════════════════════════

inline void buzzer_init() {
  // ESP32 Arduino core v3.x: single call replaces ledcSetup + ledcAttachPin
  ledcAttach(BUZZER_PIN, 2000, 8);
  ledcWriteTone(BUZZER_PIN, 0);
}

inline void buzzer_stop() {
  ledcWriteTone(BUZZER_PIN, 0);
  _currentSong  = nullptr;
  _noteIndex    = 0;
  _notePlaying  = false;
  _beepActive   = false;
  _alarmLooping = false;
}

// One-shot beep: freq Hz, duration ms.
// Does NOT interrupt a playing song or looping alarm.
inline void buzzer_beep(uint16_t freq, uint16_t dur) {
  if (_currentSong) return;  // song/alarm has priority
  ledcWriteTone(BUZZER_PIN, freq);
  _beepEnd    = millis() + dur;
  _beepActive = true;
}

inline void buzzer_play(BuzzerSong song) {
  buzzer_stop();
  switch (song) {
    case SONG_BOOT:           _currentSong = NOTES_BOOT;         break;
    case SONG_HAPPY:          _currentSong = NOTES_HAPPY;        break;
    case SONG_HOURLY:         _currentSong = NOTES_HOURLY;       break;
    case SONG_JINGLE_BELLS:   _currentSong = NOTES_JINGLE;       break;
    case SONG_HAPPY_BIRTHDAY: _currentSong = NOTES_BIRTHDAY;     break;
    case SONG_TIMER_ALARM:
      _currentSong  = NOTES_TIMER_ALARM;
      _alarmLooping = true;   // auto-replay until buzzer_stop() is called
      break;
    default: return;
  }
  _noteIndex   = 0;
  _notePlaying = false;
  _noteStart   = millis();
}

// Call every loop() — advances song/beep state, never blocks
inline void buzzer_tick() {

  // ── One-shot beep ─────────────────────────────────────────────
  if (_beepActive && !_currentSong) {
    if (millis() >= _beepEnd) {
      ledcWriteTone(BUZZER_PIN, 0);
      _beepActive = false;
    }
    return;
  }

  // ── Song / alarm playback ─────────────────────────────────────
  if (!_currentSong) return;

  const Note& n = _currentSong[_noteIndex];

  if (n.freq == 0 && n.dur == 0) {
    // End-of-song sentinel reached
    if (_alarmLooping) {
      // Restart from note 0 — continuous alarm loop
      _noteIndex   = 0;
      _notePlaying = false;
      _noteStart   = millis();
    } else {
      buzzer_stop();
    }
    return;
  }

  if (!_notePlaying) {
    // Start this note
    ledcWriteTone(BUZZER_PIN, n.freq);
    _noteStart   = millis();
    _notePlaying = true;
  } else if (millis() - _noteStart >= n.dur) {
    // Note duration elapsed — silence briefly then advance
    ledcWriteTone(BUZZER_PIN, 0);
    _noteIndex++;
    _notePlaying = false;
  }
}

// Returns true if any song is currently playing (including looping alarm)
inline bool buzzer_is_playing() {
  return _currentSong != nullptr;
}

// Returns true specifically if the alarm loop is active
inline bool buzzer_alarm_active() {
  return _alarmLooping;
}

#endif // BUZZER_H