#include <Arduino.h>

// Таймер зарядки электровелосипеда — версия с экраном, кнопками и пищалкой
// из набора «Матрёшка Z» + модуль реле 5 В
//
// Управление:
//   [-] / [+]        в ожидании: выбрать время зарядки (шаг 15 мин, от 15 мин до 6 ч)
//                    во время зарядки: убавить / добавить 15 мин к оставшемуся времени
//                    при удержании кнопки значение меняется само
//   [СТАРТ/СТОП]     запустить зарядку / остановить досрочно
//   После окончания любое нажатие возвращает в режим ожидания.
//
// Последнее выбранное время запоминается в EEPROM и не теряется при отключении питания.
// После пропадания питания зарядка сама НЕ возобновляется — реле остаётся выключенным.

#include <LiquidCrystal.h>
#include <EEPROM.h>

// ---------------- Подключение ----------------
// Экран 16x2 (параллельный, HD44780):
//   RS -> D12, E -> D11, D4 -> D5, D5 -> D4, D6 -> D3, D7 -> D2
//   VSS, RW, K -> GND;  VDD -> 5V;  A (подсветка) -> 5V через резистор 220 Ом
//   V0 (контраст) -> средний вывод потенциометра, крайние выводы -> 5V и GND
const uint8_t LCD_RS = 12, LCD_E = 11, LCD_D4 = 5, LCD_D5 = 4, LCD_D6 = 3, LCD_D7 = 2;

const uint8_t BUZZER_PIN = 6;   // пищалка: «+» -> D6, второй вывод -> GND
const uint8_t RELAY_PIN  = 7;   // модуль реле: IN -> D7, VCC -> 5V, GND -> GND
const uint8_t BTN_MINUS  = 8;   // кнопки: одна ножка к пину, другая к GND
const uint8_t BTN_PLUS   = 9;
const uint8_t BTN_START  = 10;
const uint8_t LED_PIN    = LED_BUILTIN;  // горит, пока идёт зарядка

// Большинство модулей реле включаются уровнем LOW.
// Если на модуле перемычка H/L стоит в положении H — поставьте false.
const bool RELAY_ACTIVE_LOW = true;

// ---------------- Настройки ----------------
const uint16_t DEFAULT_MINUTES = 120;
const uint16_t STEP_MINUTES    = 15;
const uint16_t MIN_MINUTES     = 15;
const uint16_t MAX_MINUTES     = 360;

const unsigned long DEBOUNCE_MS     = 30;
const unsigned long REPEAT_DELAY_MS = 600;  // через сколько удержания включается автоповтор
const unsigned long REPEAT_RATE_MS  = 200;  // скорость автоповтора
const unsigned long DISPLAY_MS      = 200;  // период обновления экрана

const int     EEPROM_ADDR  = 0;
const uint8_t EEPROM_MAGIC = 0xA5;

// ---------------- Состояние ----------------
LiquidCrystal lcd(LCD_RS, LCD_E, LCD_D4, LCD_D5, LCD_D6, LCD_D7);

enum State { IDLE, CHARGING, DONE };
State state = IDLE;

uint16_t presetMinutes = DEFAULT_MINUTES;
unsigned long startMs = 0;        // момент старта текущей зарядки
unsigned long durationMs = 0;     // общая длительность (меняется кнопками +/-)
unsigned long chargedMs = 0;      // сколько фактически заряжалось
bool finishedByTimer = false;
unsigned long lastDisplayMs = 0;

struct Button {
  uint8_t pin;
  bool repeat;                    // разрешён ли автоповтор при удержании
  bool lastReading;
  bool stable;
  unsigned long lastChangeMs;
  unsigned long nextRepeatMs;
};

Button buttons[] = {
  {BTN_MINUS, true,  HIGH, HIGH, 0, 0},
  {BTN_PLUS,  true,  HIGH, HIGH, 0, 0},
  {BTN_START, false, HIGH, HIGH, 0, 0},
};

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

// Возвращает true при нажатии (и при автоповторе, если он разрешён)
bool pollButton(Button &b) {
  unsigned long now = millis();
  bool reading = digitalRead(b.pin);

  if (reading != b.lastReading) {
    b.lastReading = reading;
    b.lastChangeMs = now;
  }
  if (now - b.lastChangeMs < DEBOUNCE_MS) return false;

  if (reading != b.stable) {
    b.stable = reading;
    if (b.stable == LOW) {
      b.nextRepeatMs = now + REPEAT_DELAY_MS;
      return true;
    }
    return false;
  }

  if (b.repeat && b.stable == LOW && (long)(now - b.nextRepeatMs) >= 0) {
    b.nextRepeatMs = now + REPEAT_RATE_MS;
    return true;
  }
  return false;
}

void loadPreset() {
  if (EEPROM.read(EEPROM_ADDR) != EEPROM_MAGIC) return;
  uint16_t m;
  EEPROM.get(EEPROM_ADDR + 1, m);
  if (m >= MIN_MINUTES && m <= MAX_MINUTES && m % STEP_MINUTES == 0) {
    presetMinutes = m;
  }
}

void savePreset() {
  // update/put перезаписывают только изменившиеся байты — EEPROM не изнашивается зря
  EEPROM.update(EEPROM_ADDR, EEPROM_MAGIC);
  EEPROM.put(EEPROM_ADDR + 1, presetMinutes);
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
    case IDLE:
      printLine(0, "Ready");
      snprintf(line, sizeof(line), "Time: %u:%02u", presetMinutes / 60, presetMinutes % 60);
      printLine(1, line);
      break;

    case CHARGING:
      printLine(0, "Charging...");
      formatHMS(t, sizeof(t), remainingMs());
      snprintf(line, sizeof(line), "Left: %s", t);
      printLine(1, line);
      break;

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
  durationMs = (unsigned long)presetMinutes * 60000UL;
  state = CHARGING;
  setRelay(true);
  savePreset();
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

void adjust(int direction) {
  const unsigned long stepMs = (unsigned long)STEP_MINUTES * 60000UL;
  const unsigned long maxMs  = (unsigned long)MAX_MINUTES * 60000UL;

  if (state == IDLE) {
    if (direction > 0 && presetMinutes + STEP_MINUTES <= MAX_MINUTES) presetMinutes += STEP_MINUTES;
    if (direction < 0 && presetMinutes >= MIN_MINUTES + STEP_MINUTES) presetMinutes -= STEP_MINUTES;
  } else if (state == CHARGING) {
    unsigned long rem = remainingMs();
    if (direction > 0 && rem + stepMs <= maxMs) durationMs += stepMs;
    if (direction < 0 && rem > stepMs)          durationMs -= stepMs;
  }
}

void setup() {
  // Сначала уровень «выключено», потом режим выхода — чтобы реле не щёлкнуло при старте
  digitalWrite(RELAY_PIN, RELAY_ACTIVE_LOW ? HIGH : LOW);
  pinMode(RELAY_PIN, OUTPUT);
  pinMode(LED_PIN, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  for (Button &b : buttons) pinMode(b.pin, INPUT_PULLUP);
  setRelay(false);

  loadPreset();
  lcd.begin(16, 2);
  updateDisplay();
}

void loop() {
  bool minus = pollButton(buttons[0]);
  bool plus  = pollButton(buttons[1]);
  bool start = pollButton(buttons[2]);

  if (minus || plus || start) {
    click();
    if (state == DONE) {
      state = IDLE;                       // после окончания любое нажатие — назад в ожидание
      updateDisplay();
    } else {
      if (minus) adjust(-1);
      if (plus)  adjust(+1);
      if (start) {
        if (state == IDLE) startCharging();
        else               stopCharging(false);
      }
      if (state != DONE) updateDisplay();
    }
  }

  if (state == CHARGING && remainingMs() == 0) {
    stopCharging(true);
  }

  if (millis() - lastDisplayMs >= DISPLAY_MS) {
    updateDisplay();
  }
}
