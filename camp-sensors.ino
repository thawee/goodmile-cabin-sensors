// Camp sensors for an ESP32-WROOM-32 board. It broadcasts in the open BTHome format and never connects to anything.
//
// Two modes. Hold the BOOT button for 3 seconds to change; the board remembers the mode.
//   Pretend  the blue light blinks twice. Broadcasts made-up inside and outside temperatures, to test the launcher.
//   Van      the blue light blinks once. Reads the water sensors on the tanks, the two temperature probes and the
//            12 V battery.
// A short press on BOOT broadcasts at once.
//
// Wiring and use: see README.md in this folder.

#include <Arduino.h>
#include <Preferences.h>
#include <Wire.h>
#include <driver/gpio.h>
#include <esp_bt.h>
#include <esp_bt_main.h>
#include <esp_gap_ble_api.h>
#include <esp_mac.h>

#include "logic.h"

// ---------------------------------------------------------------- Your van

// The fresh tank's sensors from the lowest to the highest: the pin, and how full the tank is at that height.
// Leave out the lines of sensors you have not fitted yet.
struct Mark {
  uint8_t pin;
  uint8_t percent;
};
const Mark FRESH[] = {
    {32, 10},
    {33, 35},
    {25, 60},
    {26, 85},
};
const uint32_t FRESH_LITRES = 40;

// The grey tank's one sensor, near the top.
const uint8_t GREY_PIN = 27;

// The DS18B20 temperature probes, each on a pin of its own. One that is not fitted is left out.
const uint8_t INSIDE_PIN = 18;
const uint8_t OUTSIDE_PIN = 19;

// The 12 V battery, measured by an INA226 on a shunt in the negative cable. Without the INA226 it is left out.
const BatteryLimits BATTERY = {
    120,    // amp-hours
    14.0,   // volts: full once charging holds this ...
    5.0,    // ... and the battery takes no more than these amps ...
    180000  // ... for 3 minutes
};
// What is printed on the shunt: the amps that give 75 mV.
const float SHUNT_AMPS = 100;
const uint8_t SDA_PIN = 21;
const uint8_t SCL_PIN = 22;

// What a water sensor's wire gives when it sees water.
const int WATER = HIGH;

// How long water must stay above or below a sensor before it counts.
const uint32_t STEADY_MS = 10000;

// ---------------------------------------------------------------- The rest needs no change

const uint8_t BUTTON_PIN = 0;
const uint8_t LIGHT_PIN = 2;
const uint32_t HOLD_MS = 3000;
const uint32_t SHORT_MS = 50;

// The temperature sensor this stands in for broadcasts once a minute.
const uint32_t PRETEND_EVERY_MS = 60000;
const uint32_t VAN_EVERY_MS = 30000;
const uint32_t BROADCAST_MS = 3000;
const uint32_t MEASURE_MS = 800;

const size_t FRESH_COUNT = sizeof(FRESH) / sizeof(FRESH[0]);

// The end of the Bluetooth address of each thing, so each shows as a device of its own. Add new ones at the end.
enum Sender : uint8_t { TEST_INSIDE, TEST_OUTSIDE, FRESH_WATER, GREY_WATER, INSIDE, OUTSIDE, BATTERY_12V };

Preferences settings;
bool pretend = true;
uint8_t packet = 0;
uint32_t pretendStep = 0;
uint32_t lastRoundMs = 0;
bool sendNow = true;

SteadyInput *fresh[FRESH_COUNT];
SteadyInput grey(STEADY_MS);

ChargeCounter charge(BATTERY);
bool batteryFound = false;
float batteryVolts = 0;
float batteryAmps = 0;
uint32_t batteryMs = 0;
int savedPercent = -1;

uint32_t pressedMs = 0;
bool pressed = false;
bool holdDone = false;

// ---------------------------------------------------------------- Bluetooth

SemaphoreHandle_t answered;
volatile bool answerOk = false;

void onBluetooth(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *param) {
  switch (event) {
    case ESP_GAP_BLE_SET_STATIC_RAND_ADDR_EVT:
      answerOk = param->set_rand_addr_cmpl.status == ESP_BT_STATUS_SUCCESS;
      break;
    case ESP_GAP_BLE_ADV_DATA_RAW_SET_COMPLETE_EVT:
      answerOk = param->adv_data_raw_cmpl.status == ESP_BT_STATUS_SUCCESS;
      break;
    case ESP_GAP_BLE_ADV_START_COMPLETE_EVT:
      answerOk = param->adv_start_cmpl.status == ESP_BT_STATUS_SUCCESS;
      break;
    case ESP_GAP_BLE_ADV_STOP_COMPLETE_EVT:
      answerOk = param->adv_stop_cmpl.status == ESP_BT_STATUS_SUCCESS;
      break;
    default:
      return;
  }
  xSemaphoreGive(answered);
}

// Bluetooth answers each request a moment later.
bool done(esp_err_t asked) {
  return asked == ESP_OK && xSemaphoreTake(answered, pdMS_TO_TICKS(1000)) == pdTRUE && answerOk;
}

bool startBluetooth() {
  answered = xSemaphoreCreateBinary();
  return btStart() && esp_bluedroid_init() == ESP_OK && esp_bluedroid_enable() == ESP_OK &&
         esp_ble_gap_register_callback(onBluetooth) == ESP_OK;
}

// A fixed address of this board's own for each sender; the first two bits mark it as one that is not registered.
void addressOf(Sender sender, esp_bd_addr_t address) {
  esp_read_mac(address, ESP_MAC_BT);
  address[0] |= 0xC0;
  address[5] += sender;
}

void broadcast(Sender sender, const char *name, const Bthome &values) {
  Advert advert = values.advert(name);
  esp_bd_addr_t address;
  addressOf(sender, address);

  esp_ble_adv_params_t how = {};
  how.adv_int_min = 0xA0;  // 100 ms, in steps of 0.625 ms
  how.adv_int_max = 0xA0;
  how.adv_type = ADV_TYPE_NONCONN_IND;
  how.own_addr_type = BLE_ADDR_TYPE_RANDOM;
  how.channel_map = ADV_CHNL_ALL;
  how.adv_filter_policy = ADV_FILTER_ALLOW_SCAN_ANY_CON_ANY;

  const bool started = done(esp_ble_gap_set_rand_addr(address)) &&
                       done(esp_ble_gap_config_adv_data_raw(advert.bytes, advert.size)) &&
                       done(esp_ble_gap_start_advertising(&how));
  Serial.printf("%s  %02X:%02X:%02X:%02X:%02X:%02X  %s\n", started ? "sent" : "NOT SENT", address[0], address[1],
                address[2], address[3], address[4], address[5], name);
  if (!started) return;
  const uint32_t from = millis();
  while (millis() - from < BROADCAST_MS) watch();
  done(esp_ble_gap_stop_advertising());
}

// ---------------------------------------------------------------- Button, light and water sensors

void blink(uint8_t times) {
  for (uint8_t i = 0; i < times; i++) {
    digitalWrite(LIGHT_PIN, HIGH);
    delay(120);
    digitalWrite(LIGHT_PIN, LOW);
    delay(180);
  }
}

void changeMode() {
  pretend = !pretend;
  settings.putBool("pretend", pretend);
  sendNow = true;
  Serial.printf("Mode: %s\n", pretend ? "pretend temperatures" : "van");
  blink(pretend ? 6 : 3);
}

void watchButton() {
  const bool down = digitalRead(BUTTON_PIN) == LOW;
  const uint32_t now = millis();
  if (down && !pressed) {
    pressed = true;
    holdDone = false;
    pressedMs = now;
  } else if (down && !holdDone && now - pressedMs >= HOLD_MS) {
    holdDone = true;
    changeMode();
  } else if (!down && pressed) {
    pressed = false;
    if (!holdDone && now - pressedMs >= SHORT_MS) sendNow = true;
  }
}

void watchWater() {
  const uint32_t now = millis();
  bool changed = grey.update(digitalRead(GREY_PIN) == WATER, now);
  for (size_t i = 0; i < FRESH_COUNT; i++) {
    changed |= fresh[i]->update(digitalRead(FRESH[i].pin) == WATER, now);
  }
  if (changed && !pretend) sendNow = true;
}

const uint8_t INA226 = 0x40;
const uint32_t BATTERY_EVERY_MS = 200;

bool askBattery(uint8_t what, uint16_t &answer) {
  Wire.beginTransmission(INA226);
  Wire.write(what);
  if (Wire.endTransmission(false) != 0 || Wire.requestFrom(INA226, (uint8_t)2) != 2) return false;
  answer = Wire.read() << 8;
  answer |= Wire.read();
  return true;
}

// The maker's number tells it from other chips. It then measures by itself, each answer the average of 64 readings.
bool findBattery() {
  uint16_t maker;
  if (!askBattery(0xFE, maker) || maker != 0x5449) return false;
  Wire.beginTransmission(INA226);
  Wire.write(0x00);
  Wire.write(0x47);
  Wire.write(0x27);
  return Wire.endTransmission() == 0;
}

void watchBattery() {
  const uint32_t now = millis();
  if (now - batteryMs < (batteryFound ? BATTERY_EVERY_MS : 10000)) return;
  batteryMs = now;
  if (!batteryFound) {
    batteryFound = findBattery();
    return;
  }
  uint16_t shunt, bus, setting;
  // A sensor that lost its power for a moment comes back with its own setting.
  if (!askBattery(0x01, shunt) || !askBattery(0x02, bus) || !askBattery(0x00, setting) || setting != 0x4727) {
    batteryFound = false;
    return;
  }
  // Nothing on the supply wire: the sensor runs, but the battery is not connected to it.
  if (bus < 800) {
    batteryFound = false;
    return;
  }
  batteryAmps = shuntAmps((int16_t)shunt, SHUNT_AMPS);
  // The shunt sits between the battery and this board's ground, so its own small voltage comes off.
  batteryVolts = bus * 0.00125f - (int16_t)shunt * 0.0000025f;
  charge.add(batteryVolts, batteryAmps, now);
  const int percent = (int)(charge.percent() + 0.5f);
  if (charge.known() && percent != savedPercent) {
    savedPercent = percent;
    settings.putFloat("charge", charge.percent());
  }
}

// Called all the time, also while a broadcast is going out.
void watch() {
  watchButton();
  watchWater();
  watchBattery();
  // While trying the sensors: the light follows them without waiting for the water to settle.
  if (!pretend) {
    bool any = digitalRead(GREY_PIN) == WATER;
    for (size_t i = 0; i < FRESH_COUNT; i++) any |= digitalRead(FRESH[i].pin) == WATER;
    digitalWrite(LIGHT_PIN, any);
  }
  delay(20);
}

// ---------------------------------------------------------------- Temperature probes

// A probe talks over one wire that both sides only ever pull low. Bluetooth must not interrupt a single bit, whose
// timing is a few millionths of a second.
portMUX_TYPE wire = portMUX_INITIALIZER_UNLOCKED;

void setUpProbe(uint8_t pin) {
  pinMode(pin, INPUT_PULLUP | OUTPUT_OPEN_DRAIN);
  gpio_set_level((gpio_num_t)pin, 1);
}

// True when a probe answers.
bool wakeProbe(uint8_t pin) {
  const gpio_num_t line = (gpio_num_t)pin;
  gpio_set_level(line, 0);
  delayMicroseconds(480);
  portENTER_CRITICAL(&wire);
  gpio_set_level(line, 1);
  delayMicroseconds(70);
  const bool answers = gpio_get_level(line) == 0;
  portEXIT_CRITICAL(&wire);
  delayMicroseconds(410);
  return answers && gpio_get_level(line) == 1;
}

// Sends one bit. Sending a 1 also reads what the probe has to say.
bool probeBit(uint8_t pin, bool bit) {
  const gpio_num_t line = (gpio_num_t)pin;
  portENTER_CRITICAL(&wire);
  gpio_set_level(line, 0);
  delayMicroseconds(bit ? 3 : 60);
  gpio_set_level(line, 1);
  delayMicroseconds(8);
  const bool answer = gpio_get_level(line) == 1;
  portEXIT_CRITICAL(&wire);
  delayMicroseconds(bit ? 55 : 5);
  return answer;
}

uint8_t probeByte(uint8_t pin, uint8_t out) {
  uint8_t in = 0;
  for (uint8_t i = 0; i < 8; i++) in |= probeBit(pin, (out >> i) & 1) << i;
  return in;
}

void askProbe(uint8_t pin) {
  if (!wakeProbe(pin)) return;
  probeByte(pin, 0xCC);  // whichever probe is on this wire
  probeByte(pin, 0x44);  // measure
}

bool readProbe(uint8_t pin, int16_t &tenths) {
  if (!wakeProbe(pin)) return false;
  probeByte(pin, 0xCC);
  probeByte(pin, 0xBE);  // tell
  uint8_t data[9];
  for (uint8_t &byte : data) byte = probeByte(pin, 0xFF);
  return probeTenths(data, tenths);
}

// ---------------------------------------------------------------- The two modes

void sendPretend() {
  const int16_t inside = pretendTenths(250, 5, pretendStep);
  const int16_t outside = pretendTenths(150, 5, pretendStep);
  Serial.printf("Pretend: inside %d, outside %d\n", inside / 10, outside / 10);
  broadcast(TEST_INSIDE, "Test inside", Bthome().packet(packet).battery(100).humidity(60).temperature(inside));
  broadcast(TEST_OUTSIDE, "Test outside", Bthome().packet(packet).battery(100).humidity(75).temperature(outside));
}

void sendProbe(Sender sender, const char *name, uint8_t pin) {
  int16_t tenths;
  // Once more after a damaged answer.
  if (!readProbe(pin, tenths) && !readProbe(pin, tenths)) {
    Serial.printf("%s (pin %u): no temperature probe\n", name, pin);
    return;
  }
  Serial.printf("%s: %.1f C\n", name, tenths / 10.0);
  broadcast(sender, name, Bthome().packet(packet).temperature(tenths));
}

void sendTemperatures() {
  askProbe(INSIDE_PIN);
  askProbe(OUTSIDE_PIN);
  const uint32_t from = millis();
  while (millis() - from < MEASURE_MS) watch();
  sendProbe(INSIDE, "Inside", INSIDE_PIN);
  sendProbe(OUTSIDE, "Outside", OUTSIDE_PIN);
}

void sendBattery() {
  if (!batteryFound) {
    Serial.println("12 V battery: no current sensor");
    return;
  }
  Bthome values;
  values.packet(packet);
  const float watts = batteryVolts * batteryAmps;
  Serial.printf("12 V battery: %.2f V, %.2f A, %.0f W, ", batteryVolts, batteryAmps, watts);
  if (charge.known()) {
    Serial.printf("%.0f%%\n", charge.percent());
    values.battery((uint8_t)(charge.percent() + 0.5f));
  } else {
    Serial.println("percentage not known before the first full charge");
  }
  values.voltage((uint16_t)(batteryVolts * 1000 + 0.5f)).power(lroundf(watts * 100));
  broadcast(BATTERY_12V, "12V batt", values);
}

void sendTanks() {
  uint8_t marks[FRESH_COUNT];
  bool wet[FRESH_COUNT];
  for (size_t i = 0; i < FRESH_COUNT; i++) {
    marks[i] = FRESH[i].percent;
    wet[i] = fresh[i]->value();
    Serial.printf("Fresh %u%% (pin %u): %s\n", marks[i], FRESH[i].pin, wet[i] ? "water" : "dry");
  }
  const Level level = levelOf(marks, wet, FRESH_COUNT);
  const uint32_t millilitres = FRESH_LITRES * 10 * level.percent;
  Serial.printf("Fresh water: at least %u%%, %lu litres%s\n", level.percent, (unsigned long)(millilitres / 1000),
                level.problem ? ", CHECK THE SENSORS" : "");
  Serial.printf("Grey tank: %s\n", grey.value() ? "NEARLY FULL" : "not full");
  broadcast(FRESH_WATER, "Fresh water", Bthome().packet(packet).problem(level.problem).litres(millilitres));
  broadcast(GREY_WATER, "Grey tank", Bthome().packet(packet).wet(grey.value()));
}

void setup() {
  Serial.begin(115200);
  setCpuFrequencyMhz(80);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  pinMode(LIGHT_PIN, OUTPUT);
  setUpProbe(INSIDE_PIN);
  setUpProbe(OUTSIDE_PIN);
  // A water sensor that is not fitted reads as dry.
  pinMode(GREY_PIN, INPUT_PULLDOWN);
  for (size_t i = 0; i < FRESH_COUNT; i++) {
    pinMode(FRESH[i].pin, INPUT_PULLDOWN);
    fresh[i] = new SteadyInput(STEADY_MS);
  }
  settings.begin("camp-sensors");
  pretend = settings.getBool("pretend", true);
  charge.restore(settings.getFloat("charge", -1));
  savedPercent = charge.known() ? (int)(charge.percent() + 0.5f) : -1;
  Wire.begin(SDA_PIN, SCL_PIN, 100000);
  Wire.setTimeOut(20);
  batteryFound = findBattery();
  Serial.printf("\nCamp sensors. Mode: %s\n", pretend ? "pretend temperatures" : "van");
  if (!startBluetooth()) {
    Serial.println("Bluetooth did not start. Starting again.");
    delay(5000);
    ESP.restart();
  }
}

void loop() {
  watch();
  const uint32_t every = pretend ? PRETEND_EVERY_MS : VAN_EVERY_MS;
  if (!sendNow && millis() - lastRoundMs < every) return;
  sendNow = false;
  const uint32_t started = millis();
  // The temperatures move on once a minute, not with every press.
  if (pretend) {
    pretendStep = started / PRETEND_EVERY_MS;
    blink(2);
    sendPretend();
  } else {
    blink(1);
    sendTanks();
    sendTemperatures();
    sendBattery();
  }
  lastRoundMs = started;
  packet++;
}
