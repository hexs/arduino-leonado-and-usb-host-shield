/*
   Perfect HID-Scanner → Keyboard + I2C forwarder
   Boards: Arduino Leonardo + USB Host Shield 2.0
   Libs:  USB Host Shield 2.0 (hiduniversal.h, usbhid.h), Wire, Keyboard
*/

#include <Arduino.h>
#include <Wire.h>
#include <SPI.h>
#include <usbhid.h>
#include <hiduniversal.h>
#include "Keyboard.h"

// for arduino 1
#define SELF_ADDR   0x08
#define TARGET_ADDR 0x09

// for arduino 2
//#define SELF_ADDR   0x09
//#define TARGET_ADDR 0x08

USB Usb;
HIDUniversal Hid(&Usb);

static String scan_line;            // สะสมจากสแกนเนอร์
static volatile bool line_ready = false;

static String i2c_rx_buffer;        // รับจาก I2C
static volatile bool i2c_have_msg = false;

struct KeyState {
  uint8_t prev_codes[6] = {0, 0, 0, 0, 0, 0};
} keystate;

// ---------- Map keycode → char (US layout basic) ----------
static char keycodeToChar(uint8_t kc, bool shift) {
  // Letters
  if (kc >= 0x04 && kc <= 0x1D) {          // A..Z
    char c = 'a' + (kc - 0x04);
    if (shift) c = c - 'a' + 'A';
    return c;
  }
  // Numbers row
  if (kc >= 0x1E && kc <= 0x27) {          // 1..0
    const char noShift[] = "1234567890";
    const char yesShift[] = "!@#$%^&*()";
    uint8_t idx = (kc == 0x27) ? 9 : (kc - 0x1E);
    return shift ? yesShift[idx] : noShift[idx];
  }
  // Special keys
  switch (kc) {
    case 0x2C: return ' ';                 // Space
    case 0x2D: return shift ? '_' : '-';
    case 0x2E: return shift ? '+' : '=';
    case 0x2F: return shift ? '{' : '[';
    case 0x30: return shift ? '}' : ']';
    case 0x31: return shift ? '|' : '\\';
    case 0x33: return shift ? ':' : ';';
    case 0x34: return shift ? '\"' : '\'';
    case 0x35: return shift ? '~' : '`';
    case 0x36: return shift ? '<' : ',';
    case 0x37: return shift ? '>' : '.';
    case 0x38: return shift ? '?' : '/';
    default:   return '\0';
  }
}

// ---------- HID Parser ----------
class ScannerParser : public HIDReportParser {
  public:
    void Parse(USBHID *hid, bool is_rpt_id, uint8_t len, uint8_t *buf) override {
      // Boot keyboard report: buf[0]=modifiers, buf[2..7]=keycodes (6 keys)
      if (len < 8) return;

      uint8_t mods = buf[0];
      bool shift = (mods & 0x22) != 0; // Left(0x02) or Right(0x20) shift

      uint8_t curr[6];
      for (uint8_t i = 0; i < 6; i++) curr[i] = buf[2 + i];

      // process "newly pressed" keys only (ignore repeats)
      for (uint8_t i = 0; i < 6; i++) {
        uint8_t kc = curr[i];
        if (kc == 0) continue;

        bool isNew = true;
        for (uint8_t j = 0; j < 6; j++) {
          if (kc == keystate.prev_codes[j]) {
            isNew = false;
            break;
          }
        }
        if (!isNew) continue;

        // Enter
        if (kc == 0x28) {
          line_ready = true;
        } else {
          char c = keycodeToChar(kc, shift);
          if (c != '\0') {
            scan_line += c;
          }
        }
      }

      // save as previous
      for (uint8_t i = 0; i < 6; i++) keystate.prev_codes[i] = curr[i];
    }
} scannerParser;


// =========== I2C ===========
void onI2CReceive(int numBytes) {
  i2c_rx_buffer = "";
  while (Wire.available()) {
    char ch = (char)Wire.read();
    i2c_rx_buffer += ch;
  }
  i2c_have_msg = true;
}

void I2Csend(const String& msg) {
  if (TARGET_ADDR == SELF_ADDR) return; // guard
  Wire.beginTransmission(TARGET_ADDR);
  // จำกัดขนาดต่อ payload ให้สอดคล้องกับ TWI (32 bytes/transaction) — ส่งเป็นชิ้นๆ
  const size_t CHUNK = 24; // เหลือเผื่อ header/overhead
  for (size_t i = 0; i < msg.length(); i += CHUNK) {
    Wire.beginTransmission(TARGET_ADDR);
    String part = msg.substring(i, i + CHUNK);
    Wire.write((const uint8_t*)part.c_str(), part.length());
    Wire.endTransmission();
    delay(2); // เล็กน้อยให้ฝั่งรับทัน
  }
  // ส่ง newline ปิดท้าย
  Wire.beginTransmission(TARGET_ADDR);
  Wire.write('\n');
  Wire.endTransmission();
}


// =========== Setup/Loop ===========
void setup() {
  Serial.begin(115200);
  while (!Serial) {
    ;
  }
  Keyboard.begin();

  // I2C
  Wire.begin(SELF_ADDR);
  Wire.onReceive(onI2CReceive);

  // USB Host
  if (Usb.Init() == -1) {
    Serial.println(F("USB Host Shield init failed"));
    while (1) {
      delay(1000);
    }
  }
  Hid.SetReportParser(0, &scannerParser);

  Serial.print(F("Start. SELF=0x"));
  Serial.print(SELF_ADDR, HEX);
  Serial.print(F(" -> TARGET=0x"));
  Serial.println(TARGET_ADDR, HEX);
}

void loop() {
  Usb.Task();

  // 1) ถ้าได้บรรทัดจากเครื่องสแกนเนอร์
  if (line_ready) {
    line_ready = false;
    String line = scan_line;
    scan_line = "";

    // พิมพ์ไปยังพีซี + แสดงผล
    Keyboard.print(line);
    Keyboard.write('\n'); // Enter จริง
    Serial.print(F("[LOCAL] "));
    Serial.println(line);

    // ส่งไป I2C
    I2Csend(line);
  }

  // 2) ถ้าได้รับข้อความทาง I2C จากบอร์ดอื่น
  if (i2c_have_msg) {
    i2c_have_msg = false;
    // ตัด trailing '\n' ถ้ามี
    String msg = i2c_rx_buffer;
    if (msg.endsWith("\n")) msg.remove(msg.length() - 1);

    // พิมพ์ออกพีซี + แสดงผล
    Keyboard.print(msg);
    Keyboard.write('\n');
    Serial.print(F("[I2C]   "));
    Serial.println(msg);
  }
}
