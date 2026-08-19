#ifndef DISPLAY_WRAPPER_H
#define DISPLAY_WRAPPER_H

#include "config.h"

// ====================================================================================
// == SECTION 1 : Library inclusion and object instantiation                         ==
// ====================================================================================

#if defined(USE_U8G2)
    #include <U8g2lib.h>
    // SH1106 128x64 over hardware I2C
    // ESP32-S3 Super Mini I2C pins: GPIO 8 (SDA), GPIO 9 (SCL)
    U8G2_SH1106_128X64_NONAME_F_HW_I2C display(U8G2_R0, /* reset=*/ U8X8_PIN_NONE, /* clock=*/ 9, /* data=*/ 8);

    const int G_COLOR_WHITE = 1;
    const int G_COLOR_BLACK = 0;

#elif defined(USE_ADAFRUIT_SSD1306)
    #include <Wire.h>
    #include <Adafruit_GFX.h>
    #include <Adafruit_SSD1306.h>

    #define OLED_RESET -1
    Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

    const int G_COLOR_WHITE = SSD1306_WHITE;
    const int G_COLOR_BLACK = SSD1306_BLACK;

#else
    #error "No display library defined in config.h. Please choose one."
#endif

// ====================================================================================
// == SECTION 2 : Generic Wrapper Functions                                          ==
// ====================================================================================

inline void g_init_display() {
#if defined(USE_U8G2)
    display.begin();
#elif defined(USE_ADAFRUIT_SSD1306)
    // ESP32-S3 Super Mini: explicitly set I2C pins before begin
    Wire.begin(8, 9); // SDA=8, SCL=9
    display.begin(SSD1306_SWITCHCAPVCC, 0x3C);
#endif
}

// ... rest of file unchanged

inline void g_clear_display() {
#if defined(USE_U8G2)
    display.clearBuffer();
#elif defined(USE_ADAFRUIT_SSD1306)
    display.clearDisplay();
#endif
}

inline void g_update_display() {
#if defined(USE_U8G2)
    display.sendBuffer();
#elif defined(USE_ADAFRUIT_SSD1306)
    display.display();
#endif
}

inline void g_draw_filled_round_rect(int x, int y, int w, int h, int r, int color) {
#if defined(USE_U8G2)
    display.setDrawColor(color);
    display.drawRBox(x, y, w, h, r);
#elif defined(USE_ADAFRUIT_SSD1306)
    display.fillRoundRect(x, y, w, h, r, color);
#endif
}

inline void g_draw_filled_triangle(int x0, int y0, int x1, int y1, int x2, int y2, int color) {
#if defined(USE_U8G2)
    display.setDrawColor(color);
    display.drawTriangle(x0, y0, x1, y1, x2, y2);
#elif defined(USE_ADAFRUIT_SSD1306)
    display.fillTriangle(x0, y0, x1, y1, x2, y2, color);
#endif
}

// ── Clock-specific helpers (used only in clock mode) ──────────────────────────

inline void g_set_font_small() {
#if defined(USE_U8G2)
    display.setFont(u8g2_font_helvB08_tr);
#endif
}

inline void g_set_font_large_digits() {
#if defined(USE_U8G2)
    display.setFont(u8g2_font_logisoso20_tn);
#endif
}

inline void g_set_font_medium() {
    #if defined(USE_U8G2)
    //display.setFont(u8g2_font_9x15_tf);   // slightly bigger than 7x13
     display.setFont(u8g2_font_10x20_tf);  // even bigger
    // display.setFont(u8g2_font_logisoso16_tf); // bold, good for numbers
    #endif
}

inline void g_draw_hline(int x, int y, int w) {
#if defined(USE_U8G2)
    display.setDrawColor(G_COLOR_WHITE);
    display.drawHLine(x, y, w);
#elif defined(USE_ADAFRUIT_SSD1306)
    display.drawFastHLine(x, y, w, G_COLOR_WHITE);
#endif
}

inline int g_get_str_width(const char* str) {
#if defined(USE_U8G2)
    return display.getStrWidth(str);
#else
    return 0; // Adafruit doesn't have a simple equivalent here
#endif
}

inline void g_draw_str(int x, int y, const char* str) {
#if defined(USE_U8G2)
    display.setDrawColor(G_COLOR_WHITE);
    display.drawStr(x, y, str);
#elif defined(USE_ADAFRUIT_SSD1306)
    display.setCursor(x, y);
    display.setTextColor(G_COLOR_WHITE);
    display.print(str);
#endif
}

#endif