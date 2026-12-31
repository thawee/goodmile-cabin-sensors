// Run from this folder: c++ -std=c++17 -Wall -Wextra -o /tmp/logic_test logic_test.cpp && /tmp/logic_test
#include "../logic.h"

#include <cstdio>
#include <string>

static int failures = 0;

static void check(bool ok, const char *what) {
  printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
  if (!ok) failures++;
}

static std::string hex(const Advert &advert) {
  std::string out;
  char part[3];
  for (int i = 0; i < advert.size; i++) {
    snprintf(part, sizeof(part), "%02X", advert.bytes[i]);
    out += part;
  }
  return out;
}

int main() {
  check(hex(Bthome().packet(9).battery(100).humidity(45).temperature(250).advert("Test")) ==
            "0201060D16D2FC40000901642E2D45FA00050954657374",
        "a temperature broadcast, byte for byte");
  check(hex(Bthome().temperature(-55).advert("")) == "0201060716D2FC4045C9FF0109", "below zero");
  check(hex(Bthome().packet(1).problem(false).litres(24000).advert("T")) ==
            "0201060D16D2FC4000012600" "55C05D0000" "020954",
        "litres and no problem");
  check(hex(Bthome().packet(1).wet(true).advert("T")) == "0201060816D2FC4000012001020954", "a wet mark");
  const Advert full = Bthome().packet(1).battery(100).humidity(75).temperature(150).advert("Test outside");
  check(full.size == 31 && full.bytes[18] == 0x09, "the longest name used fits whole");
  const Advert cut = Bthome().packet(1).battery(100).humidity(75).temperature(150).advert("A name that is too long");
  check(cut.size == 31 && cut.bytes[18] == 0x08, "a longer name is cut and marked so");

  const uint8_t marks[] = {10, 35, 60, 85};
  auto level = [&](bool a, bool b, bool c, bool d) {
    const bool wet[] = {a, b, c, d};
    return levelOf(marks, wet, 4);
  };
  check(level(0, 0, 0, 0).percent == 0 && !level(0, 0, 0, 0).problem, "empty");
  check(level(1, 1, 0, 0).percent == 35 && !level(1, 1, 0, 0).problem, "partly full");
  check(level(1, 1, 1, 1).percent == 85, "full");
  check(level(1, 0, 1, 0).percent == 10 && level(1, 0, 1, 0).problem, "water above a dry mark is a problem");

  SteadyInput input(10000);
  check(input.update(true, 0) && input.value(), "the first reading counts at once");
  bool changed = false;
  for (uint32_t ms = 20; ms < 60000; ms += 20) changed |= input.update((ms / 4000) % 2 == 0, ms);
  check(!changed && input.value(), "splashing changes nothing");
  input.update(true, 60000);
  input.update(false, 61000);
  check(!input.update(false, 70999), "a change waits");
  check(input.update(false, 71000) && !input.value(), "a change that lasts counts");
  SteadyInput late(10000);
  late.update(false, 0xFFFFF000u);
  late.update(true, 0xFFFFFF00u);
  check(late.update(true, 0xFFFFFF00u + 10000u), "the clock may start again from zero");

  check(pretendTenths(250, 5, 0) == 250 && pretendTenths(250, 5, 5) == 300 && pretendTenths(250, 5, 7) == 280 &&
            pretendTenths(250, 5, 10) == 250,
        "made-up temperatures go up and come back");
  auto probe = [](int16_t sixteenths, int16_t &tenths) {
    uint8_t data[9] = {(uint8_t)sixteenths, (uint8_t)(sixteenths >> 8), 0x4B, 0x46, 0x7F, 0xFF, 0x0C, 0x10, 0};
    data[8] = probeCheck(data, 8);
    return probeTenths(data, tenths);
  };
  const uint8_t known[] = {0x02, 0x1C, 0xB8, 0x01, 0x00, 0x00, 0x00, 0xA2};
  check(probeCheck(known, 8) == 0, "the check byte matches the maker's published example");
  int16_t tenths = 0;
  check(probe(0x0191, tenths) && tenths == 251, "a probe at 25.06 degrees");
  check(probe((int16_t)0xFF5E, tenths) && tenths == -101, "a probe at -10.13 degrees");
  check(probe(0, tenths) && tenths == 0, "a probe at zero");
  check(!probe(85 * 16, tenths), "a probe that has not measured yet is left out");
  const uint8_t low[9] = {0};
  uint8_t missing[9];
  memset(missing, 0xFF, sizeof(missing));
  check(!probeTenths(low, tenths) && !probeTenths(missing, tenths), "a loose or shorted wire is left out");

  const Advert battery = Bthome().packet(1).battery(80).voltage(13250).power(-6050).advert("12V batt");
  check(hex(battery) == "0201061016D2FC40000101500CC2335C5EE8FFFF0909313256" "2062617474",
        "a battery broadcast, byte for byte, with power out below zero");

  const BatteryLimits limits = {120, 14.0f, 5.0f, 180000};
  uint32_t ms = 0;
  auto run = [&ms](ChargeCounter &counter, float volts, float amps, uint32_t seconds) {
    for (uint32_t i = 0; i < seconds * 5; i++) counter.add(volts, amps, ms += 200);
  };
  auto near = [](float a, float b) { return a > b - 0.1f && a < b + 0.1f; };
  ChargeCounter counter(limits);
  run(counter, 13.2f, -5, 3600);
  check(!counter.known(), "no percentage before the first full charge");
  run(counter, 14.3f, 20, 600);
  check(!counter.known(), "a high voltage with a strong current is not full yet");
  run(counter, 14.3f, 3, 170);
  run(counter, 13.9f, 3, 5);
  run(counter, 14.3f, 3, 170);
  check(!counter.known(), "full must last without a break");
  run(counter, 14.3f, 3, 20);
  check(counter.known() && near(counter.percent(), 100), "full after three minutes");
  run(counter, 13.2f, -6, 3600);
  check(near(counter.percent(), 95), "6 A for an hour takes 5% of 120 Ah");
  run(counter, 13.4f, 12, 1800);
  check(near(counter.percent(), 100), "and 12 A for half an hour brings it back");
  run(counter, 13.2f, -0.05f, 24 * 3600);
  check(near(counter.percent(), 99), "50 mA for a day counts too");
  run(counter, 12.0f, -100, 2 * 3600);
  check(near(counter.percent(), 0), "never below empty");
  counter.add(13.2f, 50, ms += 3600000);
  check(near(counter.percent(), 0), "an hour without readings is not made up");

  ChargeCounter again(limits), nothing(limits);
  again.restore(62.5f);
  nothing.restore(-1);
  check(again.known() && near(again.percent(), 62.5f) && !nothing.known(), "goes on from what was saved");
  check(near(shuntAmps(30000, 100), 100) && near(shuntAmps(-1500, 100), -5) && shuntAmps(3, 100) == 0,
        "the shunt's volts become amps, and noise around zero does not");

  printf("%d failed\n", failures);
  return failures != 0;
}
