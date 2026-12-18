// Helko SpotPear 1.28 BOX: visual-only bring-up based on Lumo (GPL-3.0).
// Never use this build with a different ESP32-S3 board or display pinout.
// Hardware mapping from 78/xiaozhi-esp32/main/boards/spotpear/sp-esp32-s3-1.28-box/config.h.

#include <Arduino.h>
#include <Wire.h>
#include <Preferences.h>
#include <Arduino_GFX_Library.h>
#include "emotion.h"
#include "eye_engine.h"

namespace hw {
constexpr int8_t SPI_CLK = 4;
constexpr int8_t SPI_MOSI = 2;
constexpr int8_t SPI_CS = 5;
constexpr int8_t SPI_DC = 47;
constexpr int8_t LCD_RST = 38;
constexpr int8_t LCD_BACKLIGHT = 42; // Active LOW on SpotPear
constexpr int8_t POWER_HOLD = 3;     // Power latch; keep HIGH while running
constexpr int8_t BOOT_BUTTON = 0;    // Active LOW
constexpr int16_t WIDTH = 240;
constexpr int16_t HEIGHT = 240;
}

constexpr uint32_t SLEEP_TIMEOUT_MS = 5UL * 60UL * 1000UL;
constexpr uint32_t DEBOUNCE_MS = 35;
constexpr uint32_t LONG_PRESS_MS = 1200;
constexpr uint32_t FRAME_INTERVAL_MS = 45;

// SPI GC9A01 (NOT Waveshare's QSPI CO5300).
static Arduino_DataBus* bus =
    new Arduino_ESP32SPI(hw::SPI_DC, hw::SPI_CS, hw::SPI_CLK,
                        hw::SPI_MOSI, GFX_NOT_DEFINED, FSPI, false);
static Arduino_GFX* panel =
    new Arduino_GC9A01(bus, hw::LCD_RST, 0, true, hw::WIDTH, hw::HEIGHT);
static Arduino_Canvas* canvas =
    new Arduino_Canvas(hw::WIDTH, hw::HEIGHT, panel);
static EyeEngine eyes(canvas);

static bool asleep = false;
static bool button_raw = false;
static bool button_stable = false;
static uint32_t button_raw_changed_ms = 0;
static uint32_t button_down_ms = 0;
static uint32_t last_interaction_ms = 0;
static uint32_t emotion_until_ms = 0;
static uint32_t last_frame_ms = 0;
static uint32_t next_look_ms = 0;
static uint8_t emotion_index = 0;

static constexpr Emotion kEmotions[] = {
    Emotion::NEUTRAL, Emotion::HAPPY, Emotion::SURPRISED,
    Emotion::ANGRY, Emotion::SLEEPY, Emotion::SCARED, Emotion::LOVE
};

static void showLabel(const char* label, int16_t y, uint8_t size, uint16_t color) {
  canvas->setTextColor(color);
  canvas->setTextSize(size);
  int16_t x = (hw::WIDTH - static_cast<int16_t>(strlen(label) * 6 * size)) / 2;
  canvas->setCursor(x, y);
  canvas->print(label);
}

// Lumo's existing presets were designed for 466x466. Scale all dimensions;
// the separate helko_eye_engine.cpp also scales the heart sprite and motion.
static uint16_t selectedColor = 0x7DFF;
static EyeParams spotpearPreset(Emotion e) {
  EyeParams p = presetFor(e);
  constexpr float k = 0.49f;
  p.radius_x = static_cast<int16_t>(p.radius_x * k);
  p.radius_y = static_cast<int16_t>(p.radius_y * k);
  p.eye_spacing = static_cast<int16_t>(p.eye_spacing * k);
  p.vertical_off = static_cast<int16_t>(p.vertical_off * k);
  p.color_bg = 0x0000;
  if (e != Emotion::ANGRY && e != Emotion::LOVE) {
    p.color_eye = selectedColor; // Professional soft cyan, RGB565
  }
  return p;
}

static void applyEmotion(Emotion e, bool snap = false) {
  EyeParams p = spotpearPreset(e);
  if (snap) {
    eyes.snapTo(p);
  } else {
    eyes.setTarget(p, 0.24f);
  }
  Serial.printf("[helko] emotion: %s\n", emotionName(e));
}

static void enterVisualSleep() {
  if (asleep) return;
  asleep = true;
  analogWrite(hw::LCD_BACKLIGHT, 255);
  // This is display/animation standby, NOT ESP32 deep sleep.
  // GPIO0 remains readable and can wake the interface reliably.
  canvas->fillScreen(0x0000);
  showLabel("Zzz", 110, 3, 0x4208);
  canvas->flush();
  delay(500);
  panel->displayOff();
  digitalWrite(hw::LCD_BACKLIGHT, HIGH);
  Serial.println("[helko] visual standby: press BOOT to wake");
}

static void wakeVisualSleep() {
  if (!asleep) return;
  analogWrite(hw::LCD_BACKLIGHT, 90);
  panel->displayOn();
  asleep = false;
  last_interaction_ms = millis();
  emotion_until_ms = 0;
  emotion_index = 0;
  applyEmotion(Emotion::NEUTRAL, true);
  eyes.blink();
  Serial.println("[helko] display awake");
}

static void shortPress() {
  if (asleep) {
    wakeVisualSleep();
    return;
  }
  emotion_index = (emotion_index + 1) %
      (sizeof(kEmotions) / sizeof(kEmotions[0]));
  applyEmotion(kEmotions[emotion_index]);
  emotion_until_ms = millis() + 2600;
  last_interaction_ms = millis();
}

static void longPress() {
  if (asleep) {
    wakeVisualSleep();
  } else {
    enterVisualSleep();
  }
  last_interaction_ms = millis();
}

static bool touchAvailable = false;
static bool touching = false;
static bool menu = false;
static uint32_t touchStart = 0;
static uint32_t touchPoll = 0;
static uint8_t brightness = 65;
static uint8_t palette = 0;
static Preferences prefs;
static const uint16_t colors[] = {0x7DFF, 0xFFFF, 0x07E0, 0xF81F};

static void setBrightness() {
  analogWrite(hw::LCD_BACKLIGHT, asleep ? 255 : 255 - brightness * 255 / 100);
}
static bool touchRead(uint8_t reg, uint8_t* data, uint8_t n) {
  Wire.beginTransmission(0x15);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((uint8_t)0x15, n) != n) return false;
  for (uint8_t i=0;i<n;i++) data[i]=Wire.read();
  return true;
}
static void initTouch() {
  pinMode(6, OUTPUT); digitalWrite(6, LOW); delay(5);
  digitalWrite(6, HIGH); delay(50);
  pinMode(12, INPUT_PULLUP);
  Wire.begin(11,7,100000);
  Wire.setTimeOut(20);
  uint8_t id=0;
  touchAvailable=touchRead(0xA3,&id,1) && id!=0 && id!=255;
  Serial.printf("[helko] CST816D: %s ID=%02X\n",touchAvailable?"detectado":"no detectado",id);
}
static void drawMenu() {
  canvas->fillScreen(0);
  showLabel("AJUSTES",43,2,0xFFFF);
  char buf[32];
  snprintf(buf,sizeof(buf),"Brillo %u%%",brightness);
  showLabel(buf,86,2,0x7DFF);
  showLabel("Color",126,2,colors[palette]);
  showLabel("Volver",166,2,0xFFFF);
  canvas->flush();
}
static void pollTouch(uint32_t now) {
  if (!touchAvailable || now-touchPoll<30) return;
  touchPoll=now;
  uint8_t b[5];
  if (!touchRead(2,b,5)) { touching=false; return; }
  bool down=(b[0]!=255 && (b[0]&1));
  static int y=0;
  if (down && !touching) {
    touching=true; touchStart=now;
    y=((b[3]&15)<<8)|b[4];
  } else if (!down && touching) {
    touching=false; last_interaction_ms=now;
    if (asleep) { wakeVisualSleep(); setBrightness(); return; }
    if (now-touchStart>=650) { menu=!menu; if(menu)drawMenu(); return; }
    if(menu) {
      if(y<110) { brightness=brightness>=100?25:brightness+15; if(brightness>100)brightness=100; prefs.putUChar("bright",brightness);setBrightness(); }
      else if(y<155) { palette=(palette+1)%4; prefs.putUChar("palette",palette); selectedColor=colors[palette]; applyEmotion(Emotion::NEUTRAL,true); }
      else menu=false;
      if(menu)drawMenu();
    } else shortPress();
  }
}

static void pollButton(uint32_t now) {
  bool raw = (digitalRead(hw::BOOT_BUTTON) == LOW);
  if (raw != button_raw) {
    button_raw = raw;
    button_raw_changed_ms = now;
  }
  if (static_cast<uint32_t>(now - button_raw_changed_ms) < DEBOUNCE_MS) return;
  if (raw == button_stable) return;
  button_stable = raw;
  if (raw) {
    button_down_ms = now;
  } else if (static_cast<uint32_t>(now - button_down_ms) >= LONG_PRESS_MS) {
    longPress();
  } else {
    shortPress();
  }
}

void setup() {
  Serial.begin(115200);
  delay(100);
  Serial.println("\n[helko] SpotPear ESP32-S3 1.28 BOX - visual alpha");
  // Power-hold first, before LCD init.
  pinMode(hw::POWER_HOLD, OUTPUT);
  digitalWrite(hw::POWER_HOLD, HIGH);
  pinMode(hw::BOOT_BUTTON, INPUT_PULLUP);
  pinMode(hw::LCD_BACKLIGHT, OUTPUT);
  digitalWrite(hw::LCD_BACKLIGHT, HIGH);

  if (!canvas->begin(40000000)) {
    Serial.println("[helko] FATAL: GC9A01 canvas initialization failed");
    while (true) delay(1000);
  }
  panel->invertDisplay(false);
  canvas->fillScreen(0x0000);
  showLabel("HELKO", 94, 4, 0x7DFF);
  showLabel("INICIANDO", 144, 2, 0x7BEF);
  canvas->flush();
  digitalWrite(hw::LCD_BACKLIGHT, LOW);
  delay(850);

  prefs.begin("helko",false);
  brightness=constrain(prefs.getUChar("bright",65),25,100);
  palette=prefs.getUChar("palette",0)%4;
  selectedColor=colors[palette];
  setBrightness();
  initTouch();
  eyes.begin();
  applyEmotion(Emotion::NEUTRAL, true);
  eyes.blink();
  last_interaction_ms = millis();
  next_look_ms = millis() + 1500;
  Serial.println("[helko] BOOT short: emotion; long: standby / wake");
  Serial.println("[helko] NOT included yet: AI voice, mic, touch, battery ADC, OTA");
}

void loop() {
  const uint32_t now = millis();
  pollButton(now);
  pollTouch(now);
  if(menu && !asleep) { delay(10); return; }

  if (!asleep && static_cast<uint32_t>(now - last_interaction_ms) >= SLEEP_TIMEOUT_MS) {
    enterVisualSleep();
  }
  if (asleep) {
    delay(25);
    return;
  }

  if (emotion_until_ms != 0 && static_cast<int32_t>(now - emotion_until_ms) >= 0) {
    emotion_until_ms = 0;
    emotion_index = 0;
    applyEmotion(Emotion::NEUTRAL);
  }
  if (static_cast<int32_t>(now - next_look_ms) >= 0 && emotion_index == 0) {
    eyes.setLookTarget((static_cast<int>(esp_random() % 5) - 2) / 4.0f,
                       (static_cast<int>(esp_random() % 5) - 2) / 5.0f);
    next_look_ms = now + 1700 + (esp_random() % 2200);
  }

  if (static_cast<uint32_t>(now - last_frame_ms) >= FRAME_INTERVAL_MS) {
    last_frame_ms = now;
    eyes.tick(now);
    eyes.render();
    showLabel("HELKO", 194, 2, 0x3A4A);
    canvas->flush();
  }
  delay(2);
}
