#include <unity.h>
#include <logic.h>

void setUp() {}
void tearDown() {}

// Крайние положения ручки дают первый и последний шаг
void test_pot_step_extremes() {
  TEST_ASSERT_EQUAL_UINT8(0,  potStep(0,    36, 255));
  TEST_ASSERT_EQUAL_UINT8(35, potStep(1023, 36, 255));
  TEST_ASSERT_EQUAL_UINT8(0,  potStep(0,    37, 255));
  TEST_ASSERT_EQUAL_UINT8(36, potStep(1023, 37, 255));
}

// Около границы шагов 0|1 (≈28 при count=36) значение держится, за запасом — меняется
void test_pot_step_hysteresis() {
  TEST_ASSERT_EQUAL_UINT8(0, potStep(30, 36, 0));
  TEST_ASSERT_EQUAL_UINT8(1, potStep(40, 36, 0));
  TEST_ASSERT_EQUAL_UINT8(1, potStep(24, 36, 1));
  TEST_ASSERT_EQUAL_UINT8(0, potStep(15, 36, 1));
}

// Сумма ограничена сверху (6 ч в мс)
void test_capped_add() {
  TEST_ASSERT_EQUAL_UINT32(5400000,  cappedAdd(3600000,  1800000,  21600000));
  TEST_ASSERT_EQUAL_UINT32(21600000, cappedAdd(18000000, 7200000,  21600000));
  TEST_ASSERT_EQUAL_UINT32(21600000, cappedAdd(21600000, 21600000, 21600000));
  TEST_ASSERT_EQUAL_UINT32(0,        cappedAdd(0, 0, 21600000));
}

// Итог прогона кнопки: последнее событие, его время и число событий
struct Fed {
  ButtonEvent last;
  uint32_t at;
  uint8_t count;
};

// Подаёт одно состояние кнопки каждую мс на [from, to), переживает переполнение
Fed feed(ButtonState &b, bool down, uint32_t from, uint32_t to) {
  Fed f = {BTN_NONE, 0, 0};
  for (uint32_t t = from; t != to; t++) {
    ButtonEvent e = buttonUpdate(b, down, t);
    if (e != BTN_NONE) f = {e, t, (uint8_t)(f.count + 1)};
  }
  return f;
}

// Короткое нажатие срабатывает при устоявшемся отпускании
void test_short_press() {
  ButtonState b = {};
  TEST_ASSERT_EQUAL_UINT8(0, feed(b, true, 100, 400).count);
  Fed f = feed(b, false, 400, 500);
  TEST_ASSERT_EQUAL_UINT8(1, f.count);
  TEST_ASSERT_EQUAL(BTN_SHORT, f.last);
  TEST_ASSERT_EQUAL_UINT32(430, f.at);
}

// Удержание срабатывает через 1 с после устоявшегося нажатия, отпускание после него молчит
void test_long_press() {
  ButtonState b = {};
  Fed f = feed(b, true, 100, 1500);
  TEST_ASSERT_EQUAL_UINT8(1, f.count);
  TEST_ASSERT_EQUAL(BTN_LONG, f.last);
  TEST_ASSERT_EQUAL_UINT32(1130, f.at);
  TEST_ASSERT_EQUAL_UINT8(0, feed(b, false, 1500, 1600).count);
}

// Дребезг короче 30 мс не даёт событий
void test_bounce_ignored() {
  ButtonState b = {};
  uint8_t count = 0;
  for (uint32_t t = 100; t < 200; t += 5) count += feed(b, (t / 5) % 2 == 0, t, t + 5).count;
  TEST_ASSERT_EQUAL_UINT8(0, count);
  TEST_ASSERT_EQUAL_UINT8(0, feed(b, false, 200, 300).count);
}

// Удержание срабатывает и при переполнении millis()
void test_long_across_millis_overflow() {
  ButtonState b = {};
  const uint32_t start = 0xFFFFFF00;
  Fed f = feed(b, true, start, start + 1200);
  TEST_ASSERT_EQUAL_UINT8(1, f.count);
  TEST_ASSERT_EQUAL(BTN_LONG, f.last);
}

// Таймаут добавления не срабатывает, пока кнопка нажата или ещё отпускается
void test_add_timeout_waits_for_button() {
  ButtonState b = {};
  TEST_ASSERT_FALSE(addTimedOut(b, 9999, 0, 10000));
  TEST_ASSERT_TRUE(addTimedOut(b, 10000, 0, 10000));
  feed(b, true, 9900, 10100);
  TEST_ASSERT_FALSE(addTimedOut(b, 10100, 0, 10000));
  feed(b, false, 10100, 10110);
  TEST_ASSERT_FALSE(addTimedOut(b, 10110, 0, 10000));
}

// Кнопка, нажатая при включении, молчит до отпускания, следующее нажатие работает
void test_button_held_at_boot_is_ignored() {
  ButtonState b = buttonInit(true, 0);
  TEST_ASSERT_EQUAL_UINT8(0, feed(b, true, 0, 3000).count);
  TEST_ASSERT_EQUAL_UINT8(0, feed(b, false, 3000, 3100).count);
  feed(b, true, 3100, 3300);
  Fed f = feed(b, false, 3300, 3400);
  TEST_ASSERT_EQUAL_UINT8(1, f.count);
  TEST_ASSERT_EQUAL(BTN_SHORT, f.last);
}

// Отпущенная при включении кнопка работает как обычно
void test_button_released_at_boot_works() {
  ButtonState b = buttonInit(false, 0);
  feed(b, true, 100, 300);
  TEST_ASSERT_EQUAL(BTN_SHORT, feed(b, false, 300, 400).last);
}

// Нажатие запускает и открывает меню добавления, удержание останавливает
void test_button_actions() {
  TEST_ASSERT_EQUAL(ACT_START,     buttonAction(IDLE, BTN_SHORT));
  TEST_ASSERT_EQUAL(ACT_START,     buttonAction(IDLE, BTN_LONG));
  TEST_ASSERT_EQUAL(ACT_ENTER_ADD, buttonAction(CHARGING, BTN_SHORT));
  TEST_ASSERT_EQUAL(ACT_STOP,      buttonAction(CHARGING, BTN_LONG));
  TEST_ASSERT_EQUAL(ACT_APPLY_ADD, buttonAction(ADDING, BTN_SHORT));
  TEST_ASSERT_EQUAL(ACT_STOP,      buttonAction(ADDING, BTN_LONG));
  TEST_ASSERT_EQUAL(ACT_TO_IDLE,   buttonAction(DONE, BTN_SHORT));
  TEST_ASSERT_EQUAL(ACT_TO_IDLE,   buttonAction(DONE, BTN_LONG));
}

// Без события ничего не происходит
void test_no_event_no_action() {
  TEST_ASSERT_EQUAL(ACT_NONE, buttonAction(IDLE, BTN_NONE));
  TEST_ASSERT_EQUAL(ACT_NONE, buttonAction(CHARGING, BTN_NONE));
  TEST_ASSERT_EQUAL(ACT_NONE, buttonAction(ADDING, BTN_NONE));
  TEST_ASSERT_EQUAL(ACT_NONE, buttonAction(DONE, BTN_NONE));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_button_actions);
  RUN_TEST(test_no_event_no_action);
  RUN_TEST(test_button_held_at_boot_is_ignored);
  RUN_TEST(test_button_released_at_boot_works);
  RUN_TEST(test_add_timeout_waits_for_button);
  RUN_TEST(test_pot_step_extremes);
  RUN_TEST(test_pot_step_hysteresis);
  RUN_TEST(test_capped_add);
  RUN_TEST(test_short_press);
  RUN_TEST(test_long_press);
  RUN_TEST(test_bounce_ignored);
  RUN_TEST(test_long_across_millis_overflow);
  return UNITY_END();
}
