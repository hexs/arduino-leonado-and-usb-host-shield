// functions/usb/Keyboard
// https://docs.arduino.cc/language-reference/en/functions/usb/Keyboard/keyboardModifiers/

#include <Arduino.h>
#include <Usb.h>
#include <usbhid.h>
#include <hiduniversal.h>
#include "Keyboard.h"

// ---------- Debug macros (ปิด/เปิด Serial debug ได้จากตรงนี้) ----------
#define DEBUG_SERIAL 0   // 0 = ปิด log, 1 = เปิด log ผ่าน USB Serial

#if DEBUG_SERIAL
  #define DBG_BEGIN(...)   Serial.begin(__VA_ARGS__)
  #define DBG_PRINT(...)   Serial.print(__VA_ARGS__)
  #define DBG_PRINTLN(...) Serial.println(__VA_ARGS__)
#else
  #define DBG_BEGIN(...)
  #define DBG_PRINT(...)
  #define DBG_PRINTLN(...)
#endif

// ---- Extra keycodes not provided by standard Keyboard.h ----
#ifndef KEY_NUM_LOCK
#define KEY_NUM_LOCK      0xDB
#endif
#ifndef KEY_KP_SLASH
#define KEY_KP_SLASH      0xDC
#endif
#ifndef KEY_KP_ASTERISK
#define KEY_KP_ASTERISK   0xDD
#endif
#ifndef KEY_KP_MINUS
#define KEY_KP_MINUS      0xDE
#endif
#ifndef KEY_KP_PLUS
#define KEY_KP_PLUS       0xDF
#endif
#ifndef KEY_KP_ENTER
#define KEY_KP_ENTER      0xE0
#endif
#ifndef KEY_KP_1
#define KEY_KP_1          0xE1
#endif
#ifndef KEY_KP_2
#define KEY_KP_2          0xE2
#endif
#ifndef KEY_KP_3
#define KEY_KP_3          0xE3
#endif
#ifndef KEY_KP_4
#define KEY_KP_4          0xE4
#endif
#ifndef KEY_KP_5
#define KEY_KP_5          0xE5
#endif
#ifndef KEY_KP_6
#define KEY_KP_6          0xE6
#endif
#ifndef KEY_KP_7
#define KEY_KP_7          0xE7
#endif
#ifndef KEY_KP_8
#define KEY_KP_8          0xE8
#endif
#ifndef KEY_KP_9
#define KEY_KP_9          0xE9
#endif
#ifndef KEY_KP_0
#define KEY_KP_0          0xEA
#endif
#ifndef KEY_KP_DOT
#define KEY_KP_DOT        0xEB
#endif
#ifndef KEY_PRINT_SCREEN
#define KEY_PRINT_SCREEN  0xD0
#endif

// ---------------- USB Host Objects ----------------
USB         Usb;
HIDUniversal Hid(&Usb);

// ---------------- Key State ----------------
struct KeyState {
  uint8_t prev_codes[6] = {0, 0, 0, 0, 0, 0};  // previous 6 keycodes
  uint8_t prev_mods     = 0;                   // previous modifier bits
} keystate;

// ---------------- LED State ----------------
// |7|   6    |   5  |  4  |    3     |     2     |    1    |    0   |
// | | Scroll | Caps | Num | swStatus | ScrollVal | CapsVal | NumVal |
// ถ้าบิตที่ 3 == 1 LED จะ แสดงตามบิตที่ 4..6 โดยไม่สนใจบิต 0..2
uint8_t led_state = B00000001;

// ---------- Forward declarations ----------
bool updateKeyboardLEDs();
void setNumLock(int8_t on);
void setCapsLock(int8_t on);
void setScrollLock(int8_t on);

// ---------------- Helpers ----------------

// check if keycode exists in an array of 6
bool containsKey(const uint8_t *arr, uint8_t key) {
  for (uint8_t i = 0; i < 6; i++) {
    if (arr[i] == key) return true;
  }
  return false;
}

// map HID usage (boot keyboard) → Arduino Keyboard() key
// (US Layout, basic subset – เติมเพิ่มได้)
uint8_t hidToKey(uint8_t code, bool isPress) {

  // letters a-z
  if (code >= 0x04 && code <= 0x1D) {          // 4..29
    char c = 'a' + (code - 0x04);
    return (uint8_t)c;
  }

  // numbers 1-9,0
  if (code >= 0x1E && code <= 0x26) {          // 30..38 => '1'..'9'
    char c = '1' + (code - 0x1E);
    return (uint8_t)c;
  }
  if (code == 0x27) {                          // 39 => '0'
    return (uint8_t)'0';
  }

  // ========== symbols (US layout) ==========
  if (code == 0x2C) return ' ';               // Space
  if (code == 0x2D) return '-';               // -
  if (code == 0x2E) return '=';               // =
  if (code == 0x2F) return '[';               // [
  if (code == 0x30) return ']';               // ]
  if (code == 0x31) return '\\';              // \
  if (code == 0x33) return ';';               // ;
  if (code == 0x34) return '\'';              // '
  if (code == 0x35) return '`';               // `
  if (code == 0x36) return ',';               // ,
  if (code == 0x37) return '.';               // .
  if (code == 0x38) return '/';               // /


  // ========== Within the alphanumeric cluster ==========
  if (code == 0x2B) return KEY_TAB;           // 0xB3
  if (code == 0x39) {                         // 0xC1
    if (isPress) setCapsLock(-1);
    return KEY_CAPS_LOCK;
  }
  if (code == 0x2A) return KEY_BACKSPACE;     // 0xB2
  if (code == 0x28) return KEY_RETURN;        // 0xB0 Enter
  // if (code == ...) return KEY_MENU;        // 0xED

  // ========== Navigation cluster ==========
  if (code == 0x49) return KEY_INSERT;        // 0xD1
  if (code == 0x4C) return KEY_DELETE;        // 0xD4
  if (code == 0x4A) return KEY_HOME;          // 0xD2
  if (code == 0x4D) return KEY_END;           // 0xD5
  if (code == 0x4B) return KEY_PAGE_UP;       // 0xD3
  if (code == 0x4E) return KEY_PAGE_DOWN;     // 0xD6
  if (code == 0x52) return KEY_UP_ARROW;      // 0xDA
  if (code == 0x51) return KEY_DOWN_ARROW;    // 0xD9
  if (code == 0x50) return KEY_LEFT_ARROW;    // 0xD8
  if (code == 0x4F) return KEY_RIGHT_ARROW;   // 0xD7

  // ========== Numeric keypad ==========
  if (code == 0x53) {                         // 0xDB
    if (isPress) setNumLock(-1);
    return KEY_NUM_LOCK;
  }
  if (code == 0x54) return KEY_KP_SLASH;      // 0xDC
  if (code == 0x55) return KEY_KP_ASTERISK;   // 0xDD
  if (code == 0x56) return KEY_KP_MINUS;      // 0xDE
  if (code == 0x57) return KEY_KP_PLUS;       // 0xDF
  if (code == 0x58) return KEY_KP_ENTER;      // 0xE0
  if (code == 0x59) return KEY_KP_1;          // 0xE1
  if (code == 0x5A) return KEY_KP_2;          // 0xE2
  if (code == 0x5B) return KEY_KP_3;          // 0xE3
  if (code == 0x5C) return KEY_KP_4;          // 0xE4
  if (code == 0x5D) return KEY_KP_5;          // 0xE5
  if (code == 0x5E) return KEY_KP_6;          // 0xE6
  if (code == 0x5F) return KEY_KP_7;          // 0xE7
  if (code == 0x60) return KEY_KP_8;          // 0xE8
  if (code == 0x61) return KEY_KP_9;          // 0xE9
  if (code == 0x62) return KEY_KP_0;          // 0xEA
  if (code == 0x63) return KEY_KP_DOT;        // 0xEB

  // ======== Escape and function keys ==========
  if (code == 0x29) return KEY_ESC;           // Esc
  if (code >= 0x3A && code <= 0x45) {
    static const uint8_t fkeys[] = {
      KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_F6,
      KEY_F7, KEY_F8, KEY_F9, KEY_F10, KEY_F11, KEY_F12
    };
    return fkeys[code - 0x3A];
  }

  // ========== Function control keys ==========
  if (code == 0x46) return KEY_PRINT_SCREEN;  // 0xD0
  //KEY_SCROLL_LOCK
  //KEY_PAUSE

  // default: not mapped
  return 0;
}

// handle modifier changes: press/release on Keyboard.*
void handleModifiers(uint8_t oldMods, uint8_t newMods) {
  const uint8_t bitMask[8] = {
    0x01, // Left Ctrl
    0x02, // Left Shift
    0x04, // Left Alt
    0x08, // Left GUI (Win)
    0x10, // Right Ctrl
    0x20, // Right Shift
    0x40, // Right Alt
    0x80  // Right GUI (Win)
  };

  const uint8_t keyConst[8] = {
    KEY_LEFT_CTRL,
    KEY_LEFT_SHIFT,
    KEY_LEFT_ALT,
    KEY_LEFT_GUI,
    KEY_RIGHT_CTRL,
    KEY_RIGHT_SHIFT,
    KEY_RIGHT_ALT,
    KEY_RIGHT_GUI
  };

  for (uint8_t i = 0; i < 8; i++) {
    bool wasOn = (oldMods & bitMask[i]) != 0;
    bool isOn  = (newMods & bitMask[i]) != 0;

    if (!wasOn && isOn) {
      Keyboard.press(keyConst[i]);
    } else if (wasOn && !isOn) {
      Keyboard.release(keyConst[i]);
    }
  }
}

// ---------- HID Parser ----------
class KeyParser : public HIDReportParser {
  public:
    void Parse(USBHID *hid, bool is_rpt_id, uint8_t len, uint8_t *buf) override {
      // Boot keyboard report: buf[0]=modifiers, buf[2..7]=keycodes (6 keys)
      if (len < 8) return;

      uint8_t mods = buf[0];

      uint8_t curr[6];
      for (uint8_t i = 0; i < 6; i++) {
        curr[i] = buf[2 + i];
      }

      // --- DEBUG (เปิด/ปิดตามต้องการ) ---
      DBG_PRINT("mods: "); DBG_PRINTLN(mods, HEX);
      DBG_PRINT("curr: ");
      for (int i = 0; i < 6; i++) {
        DBG_PRINT(curr[i], HEX);
        DBG_PRINT(' ');
      }
      DBG_PRINTLN();

      // 1) modifiers (Ctrl / Shift / Alt / GUI)
      handleModifiers(keystate.prev_mods, mods);

      // 2) normal keys
      // 2.1 keydown: curr มี แต่ prev ไม่มี -> press
      for (uint8_t i = 0; i < 6; i++) {
        uint8_t c = curr[i];
        if (c == 0) continue;
        if (!containsKey(keystate.prev_codes, c)) {
          uint8_t k = hidToKey(c, true);
          if (k != 0) {
            Keyboard.press(k);
          }
        }
      }

      // 2.2 keyup: prev มี แต่ curr ไม่มี -> release
      for (uint8_t i = 0; i < 6; i++) {
        uint8_t p = keystate.prev_codes[i];
        if (p == 0) continue;
        if (!containsKey(curr, p)) {
          uint8_t k = hidToKey(p, false);
          if (k != 0) {
            Keyboard.release(k);
          }
        }
      }

      // 3) update state
      for (uint8_t i = 0; i < 6; i++) {
        keystate.prev_codes[i] = curr[i];
      }
      keystate.prev_mods = mods;
    }
} keyParser;

// ---------------- LED control on external USB keyboard ----------------
// ส่ง LED state ไปที่ keyboard (บิต 0..2 ของรายงาน Output)
bool updateKeyboardLEDs() {
  uint8_t leds;

  if (led_state & (1 << 3)) {
    // swStatus = 1 → ใช้ override bits 4..6
    leds = (led_state >> 4) & B00000111;
  } else {
    // swStatus = 0 → ใช้ค่าจริง NumVal/CapsVal/ScrollVal (bits 0..2)
    leds = led_state & B00000111;
  }

  uint8_t buf[1] = { leds };

  // ep = 0 (control endpoint)
  // iface = 0 (ส่วนใหญ่ keyboard ใช้ interface 0 สำหรับ boot keyboard)
  // report_type = 0x02 (OUTPUT)
  // report_id = 0
  // nbytes = 1
  uint8_t rcode = Hid.SetReport(0, 0, 0x02, 0, 1, buf);
  if (rcode) {
    DBG_PRINT(F("SetReport error: "));
    DBG_PRINTLN(rcode, HEX);
    return false;
  }
  return true;
}

// 1=ON, 0=OFF, -1=Toggle  (ใช้กับ bits 0..2)
void setNumLock(int8_t on) {
  if (on == 1)       led_state |= 0x01;   // bit 0
  else if (on == 0)  led_state &= ~0x01;
  else if (on == -1) led_state ^= 0x01;
  updateKeyboardLEDs();
}

void setCapsLock(int8_t on) {
  if (on == 1)       led_state |= 0x02;   // bit 1
  else if (on == 0)  led_state &= ~0x02;
  else if (on == -1) led_state ^= 0x02;
  updateKeyboardLEDs();
}

void setScrollLock(int8_t on) {
  if (on == 1)       led_state |= 0x04;   // bit 2
  else if (on == 0)  led_state &= ~0x04;
  else if (on == -1) led_state ^= 0x04;
  updateKeyboardLEDs();
}

// =========== Setup/Loop ===========
void setup() {
  DBG_BEGIN(115200);
  Keyboard.begin();

  if (Usb.Init() == -1) {
    DBG_PRINTLN(F("USB Host Shield init failed"));
    while (1) {
      delay(1000);
    }
  }

  Hid.SetReportParser(0, &keyParser);

  DBG_PRINTLN(F("Ready: USB keyboard → Leonardo Keyboard passthrough"));

  // ให้ keyboard enumerate ก่อน
  for (int i = 0; i < 20; i++) {
    Usb.Task();
    delay(50);
  }

  // sync LED ครั้งแรกตาม led_state เริ่มต้น
  updateKeyboardLEDs();
}

void loop() {
  Usb.Task();
}
