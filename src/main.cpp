#include <Arduino.h>
#include <LiquidCrystal.h>
#include <logic.h>

// Таймер зарядки электровелосипеда — управление и подключение описаны в README.md

// ---------------- Подключение ----------------
const uint8_t LCD_RS = 12, LCD_E = 11, LCD_D4 = 5, LCD_D5 = 4, LCD_D6 = 3, LCD_D7 = 2;  // экран 16×2 (HD44780)
const uint8_t BUZZER_PIN = 6;            // пищалка: «+» -> D6, второй вывод -> GND
const uint8_t RELAY_PIN  = 7;            // модуль реле: IN -> D7, VCC -> 5V, GND -> GND
const uint8_t BTN_START  = 10;           // кнопка: D10 <-> GND
const uint8_t POT_PIN    = A0;           // потенциометр: средний вывод -> A0, крайние -> 5V и GND
const uint8_t LED_PIN    = LED_BUILTIN;  // горит, пока идёт зарядка

// true — время растёт при повороте ручки к ножке на GND, false — к ножке на 5V
const bool POT_REVERSED = true;

// Большинство модулей реле включаются уровнем LOW; перемычка H/L в положении H — поставьте false
const bool RELAY_ACTIVE_LOW = true;

// ---------------- Настройки ----------------
const uint16_t MIN_MINUTES  = 10;
const uint16_t MAX_MINUTES  = 360;
const uint16_t STEP_MINUTES = 10;
const uint8_t  PRESET_STEPS = (MAX_MINUTES - MIN_MINUTES) / STEP_MINUTES + 1;  // положений ручки в ожидании
const uint8_t  ADD_STEPS    = MAX_MINUTES / STEP_MINUTES + 1;                  // положений ручки при добавлении, от +0

const unsigned long MAX_MS         = (unsigned long)MAX_MINUTES * 60000UL;  // предел остатка после добавления
const unsigned long ADD_TIMEOUT_MS = 10000;  // режим добавления закрывается, если ничего не делать
const unsigned long DISPLAY_MS     = 200;    // период обновления экрана

// ---------------- Состояние ----------------
LiquidCrystal lcd(LCD_RS, LCD_E, LCD_D4, LCD_D5, LCD_D6, LCD_D7);

enum State { IDLE, CHARGING, ADDING, DONE };
State state = IDLE;

ButtonState button = {};
unsigned long startMs = 0;        // момент старта текущей зарядки
unsigned long durationMs = 0;     // общая длительность (растёт при добавлении)
unsigned long chargedMs = 0;      // сколько фактически заряжалось
bool finishedByTimer = false;
unsigned long lastDisplayMs = 0;

uint8_t potIdx = 0xFF;            // текущий шаг ручки
uint8_t potCount = 0;             // число шагов, для которого считан potIdx
unsigned long potMovedMs = 0;     // последний поворот ручки или вход в режим добавления

// ---------------- Вспомогательное ----------------
void setRelay(bool on) {
  bool level = RELAY_ACTIVE_LOW ? !on : on;
  digitalWrite(RELAY_PIN, level ? HIGH : LOW);
  digitalWrite(LED_PIN, on ? HIGH : LOW);
}

void click() {
  tone(BUZZER_PIN, 2500, 15);
}

void beepPattern(uint8_t times, unsigned int freq, unsigned int ms) {
  for (uint8_t i = 0; i < times; i++) {
    tone(BUZZER_PIN, freq, ms);
    delay(ms + 120);
  }
}

unsigned long elapsedMs() {
  return millis() - startMs;      // корректно и при переполнении millis()
}

unsigned long remainingMs() {
  unsigned long e = elapsedMs();
  return (e >= durationMs) ? 0 : durationMs - e;
}

// Шаг ручки 0…count-1; при смене числа шагов гистерезис сбрасывается
uint8_t readPot(uint8_t count) {
  if (count != potCount) {
    potCount = count;
    potIdx = 0xFF;
  }
  uint16_t adc = analogRead(POT_PIN);
  uint8_t idx = potStep(POT_REVERSED ? 1023 - adc : adc, count, potIdx);
  if (potIdx < count && idx != potIdx) potMovedMs = millis();
  potIdx = idx;
  return idx;
}

uint16_t presetMinutes() {
  return MIN_MINUTES + readPot(PRESET_STEPS) * STEP_MINUTES;
}

unsigned long addMs() {
  return (unsigned long)readPot(ADD_STEPS) * STEP_MINUTES * 60000UL;
}

// ---------------- Экран ----------------
// Строка дополняется пробелами до 16 символов, чтобы обойтись без lcd.clear() и мерцания
void printLine(uint8_t row, const char *text) {
  char buf[17];
  snprintf(buf, sizeof(buf), "%-16s", text);
  lcd.setCursor(0, row);
  lcd.print(buf);
}

void formatHMS(char *out, size_t len, unsigned long ms) {
  unsigned long s = (ms + 999UL) / 1000UL;   // округление вверх: на старте видно 2:00:00
  snprintf(out, len, "%lu:%02lu:%02lu", s / 3600UL, (s / 60UL) % 60UL, s % 60UL);
}

void updateDisplay() {
  char line[17];
  char t[12];

  switch (state) {
    case IDLE: {
      uint16_t m = presetMinutes();
      printLine(0, "Ready");
      snprintf(line, sizeof(line), "Time: %u:%02u", m / 60, m % 60);
      printLine(1, line);
      break;
    }

    case CHARGING:
      printLine(0, "Charging...");
      formatHMS(t, sizeof(t), remainingMs());
      snprintf(line, sizeof(line), "Left: %s", t);
      printLine(1, line);
      break;

    case ADDING: {
      unsigned long add = addMs();
      uint16_t m = add / 60000UL;
      snprintf(line, sizeof(line), "Add +%u:%02u", m / 60, m % 60);
      printLine(0, line);
      formatHMS(t, sizeof(t), cappedAdd(remainingMs(), add, MAX_MS));
      snprintf(line, sizeof(line), "New %s", t);
      printLine(1, line);
      break;
    }

    case DONE:
      printLine(0, finishedByTimer ? "Done!" : "Stopped");
      formatHMS(t, sizeof(t), chargedMs);
      snprintf(line, sizeof(line), "Charged %s", t);
      printLine(1, line);
      break;
  }
  lastDisplayMs = millis();
}

// ---------------- Логика ----------------
void startCharging() {
  startMs = millis();
  durationMs = (unsigned long)presetMinutes() * 60000UL;
  state = CHARGING;
  setRelay(true);
  updateDisplay();
  beepPattern(1, 1500, 120);
}

void stopCharging(bool byTimer) {
  setRelay(false);
  chargedMs = elapsedMs();
  if (chargedMs > durationMs) chargedMs = durationMs;
  finishedByTimer = byTimer;
  state = DONE;
  updateDisplay();
  if (byTimer) beepPattern(3, 2000, 200);
  else         beepPattern(1, 800, 200);
}

void enterAdding() {
  state = ADDING;
  readPot(ADD_STEPS);
  potMovedMs = millis();
  updateDisplay();
  tone(BUZZER_PIN, 1800, 80);
}

// Реакция на кнопку: короткое нажатие и удержание
void onButton(ButtonEvent ev) {
  switch (state) {
    case IDLE:
      click();
      startCharging();
      break;

    case CHARGING:
      if (ev == BTN_LONG) {
        enterAdding();
      } else {
        click();
        stopCharging(false);
      }
      break;

    case ADDING:
      click();
      durationMs = elapsedMs() + cappedAdd(remainingMs(), addMs(), MAX_MS);
      state = CHARGING;
      updateDisplay();
      break;

    case DONE:
      click();
      state = IDLE;                       // после окончания любое нажатие — назад в ожидание
      updateDisplay();
      break;
  }
}

void setup() {
  // Сначала уровень «выключено», потом режим выхода — чтобы реле не щёлкнуло при старте
  digitalWrite(RELAY_PIN, RELAY_ACTIVE_LOW ? HIGH : LOW);
  pinMode(RELAY_PIN, OUTPUT);
  pinMode(LED_PIN, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(BTN_START, INPUT_PULLUP);
  button = buttonInit(digitalRead(BTN_START) == LOW, millis());  // залипшая кнопка не запустит зарядку
  setRelay(false);

  lcd.begin(16, 2);
  updateDisplay();
}

void loop() {
  ButtonEvent ev = buttonUpdate(button, digitalRead(BTN_START) == LOW, millis());
  if (ev != BTN_NONE) onButton(ev);

  if (state == ADDING) readPot(ADD_STEPS);   // засечь поворот ручки для таймаута

  if ((state == CHARGING || state == ADDING) && remainingMs() == 0) {
    stopCharging(true);
  }

  if (state == ADDING && addTimedOut(button, millis(), potMovedMs, ADD_TIMEOUT_MS)) {
    state = CHARGING;
    updateDisplay();
  }

  if (millis() - lastDisplayMs >= DISPLAY_MS) {
    updateDisplay();
  }
}
