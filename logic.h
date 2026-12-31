// The parts that need no ESP32, so test/logic_test.cpp can check them on a computer.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

// A Bluetooth broadcast holds at most 31 bytes.
struct Advert {
  uint8_t bytes[31];
  uint8_t size = 0;

  bool add(const uint8_t *data, size_t count) {
    if (size + count > sizeof(bytes)) return false;
    memcpy(bytes + size, data, count);
    size += count;
    return true;
  }
};

// Builds the measurements of a BTHome v2 broadcast (bthome.io/format). Add them in the order of their ids.
struct Bthome {
  uint8_t data[20];
  uint8_t size = 0;

  Bthome &value(uint8_t id, uint32_t number, uint8_t bytes) {
    if (size + 1u + bytes > sizeof(data)) return *this;
    data[size++] = id;
    for (uint8_t i = 0; i < bytes; i++) data[size++] = (number >> (8 * i)) & 0xFF;
    return *this;
  }
  Bthome &packet(uint8_t number) { return value(0x00, number, 1); }
  Bthome &battery(uint8_t percent) { return value(0x01, percent, 1); }
  Bthome &voltage(uint16_t millivolts) { return value(0x0C, millivolts, 2); }
  Bthome &wet(bool isWet) { return value(0x20, isWet, 1); }
  Bthome &problem(bool isProblem) { return value(0x26, isProblem, 1); }
  Bthome &humidity(uint8_t percent) { return value(0x2E, percent, 1); }
  Bthome &temperature(int16_t tenths) { return value(0x45, (uint16_t)tenths, 2); }
  Bthome &litres(uint32_t millilitres) { return value(0x55, millilitres, 4); }
  // Above zero while the battery charges.
  Bthome &power(int32_t hundredths) { return value(0x5C, (uint32_t)hundredths, 4); }

  // The whole broadcast. A name that does not fit is cut short.
  Advert advert(const char *name) const {
    Advert out;
    const uint8_t flags[] = {0x02, 0x01, 0x06};
    out.add(flags, sizeof(flags));
    const uint8_t head[] = {(uint8_t)(size + 4), 0x16, 0xD2, 0xFC, 0x40};
    out.add(head, sizeof(head));
    out.add(data, size);
    const size_t room = sizeof(out.bytes) - out.size;
    if (room > 2) {
      size_t length = strlen(name);
      const bool whole = length <= room - 2;
      if (!whole) length = room - 2;
      const uint8_t nameHead[] = {(uint8_t)(length + 1), (uint8_t)(whole ? 0x09 : 0x08)};
      out.add(nameHead, sizeof(nameHead));
      out.add((const uint8_t *)name, length);
    }
    return out;
  }
};

// Follows one water sensor. A change counts only after it has lasted, so water that splashes about changes nothing.
class SteadyInput {
 public:
  explicit SteadyInput(uint32_t holdMs) : holdMs_(holdMs) {}

  // Returns true when the settled value has just changed. The first reading counts at once.
  bool update(bool now, uint32_t ms) {
    if (!started_) {
      started_ = true;
      value_ = now;
      return true;
    }
    if (now == value_) {
      waiting_ = false;
      return false;
    }
    if (!waiting_) {
      waiting_ = true;
      sinceMs_ = ms;
    }
    if (ms - sinceMs_ < holdMs_) return false;
    value_ = now;
    waiting_ = false;
    return true;
  }

  bool value() const { return value_; }

 private:
  uint32_t holdMs_;
  uint32_t sinceMs_ = 0;
  bool started_ = false;
  bool waiting_ = false;
  bool value_ = false;
};

struct Level {
  uint8_t percent;
  bool problem;
};

// The water that is there for certain: the highest mark under water with every mark below it under water too.
// Water above a dry mark cannot be, so a sensor has come loose or failed. Marks go from the lowest to the highest.
inline Level levelOf(const uint8_t *marks, const bool *wet, size_t count) {
  Level level = {0, false};
  bool dry = false;
  for (size_t i = 0; i < count; i++) {
    if (!wet[i]) {
      dry = true;
    } else if (dry) {
      level.problem = true;
    } else {
      level.percent = marks[i];
    }
  }
  return level;
}

// The check byte of a DS18B20 probe's answer: zero over a whole answer that arrived unharmed.
inline uint8_t probeCheck(const uint8_t *data, size_t count) {
  uint8_t check = 0;
  for (size_t i = 0; i < count; i++) {
    uint8_t byte = data[i];
    for (uint8_t bit = 0; bit < 8; bit++) {
      const bool mix = (check ^ byte) & 1;
      check >>= 1;
      if (mix) check ^= 0x8C;
      byte >>= 1;
    }
  }
  return check;
}

// Reads the temperature, in tenths of a degree, from a probe's nine bytes. False for an answer that cannot be right:
// a damaged one, all zeros from a wire held low, or the 85 degrees a probe gives before it has measured.
inline bool probeTenths(const uint8_t *data, int16_t &tenths) {
  if (probeCheck(data, 9) != 0 || data[4] == 0) return false;
  const int16_t sixteenths = (int16_t)(data[0] | (data[1] << 8));
  if (sixteenths == 85 * 16) return false;
  const int32_t scaled = (int32_t)sixteenths * 10;
  tenths = (int16_t)((scaled + (scaled >= 0 ? 8 : -8)) / 16);
  return true;
}

struct BatteryLimits {
  float capacityAh;
  float fullVolts;     // charging has reached its end at this voltage ...
  float fullTailAmps;  // ... once the battery takes no more than this
  uint32_t fullHoldMs;
};

// Counts what goes into and out of a battery. It knows the charge only after a full one, since the voltage of a
// lithium battery says too little about it.
class ChargeCounter {
 public:
  explicit ChargeCounter(const BatteryLimits &limits) : limits_(limits) {}

  // Goes on from the percentage that was saved.
  void restore(float percent) {
    if (!(percent >= 0 && percent <= 100)) return;
    known_ = true;
    ampHours_ = limits_.capacityAh * percent / 100;
  }

  // Amps are above zero while charging.
  void add(float volts, float amps, uint32_t ms) {
    const uint32_t passed = ms - lastMs_;
    lastMs_ = ms;
    if (!started_) {
      started_ = true;
      return;
    }
    if (known_ && passed <= LONGEST_GAP_MS) {
      ampHours_ += amps * passed / 3600000.0;
      if (ampHours_ < 0) ampHours_ = 0;
      if (ampHours_ > limits_.capacityAh) ampHours_ = limits_.capacityAh;
    }
    const bool full = volts >= limits_.fullVolts && amps >= 0 && amps <= limits_.fullTailAmps;
    if (!full) {
      fullMs_ = 0;
      return;
    }
    fullMs_ += passed <= LONGEST_GAP_MS ? passed : 0;
    if (fullMs_ >= limits_.fullHoldMs) {
      known_ = true;
      ampHours_ = limits_.capacityAh;
    }
  }

  bool known() const { return known_; }
  float percent() const { return known_ ? (float)(ampHours_ / limits_.capacityAh * 100) : 0; }

 private:
  static const uint32_t LONGEST_GAP_MS = 5000;
  BatteryLimits limits_;
  // Double, because a float loses the small steps of an idle battery.
  double ampHours_ = 0;
  uint32_t lastMs_ = 0;
  uint32_t fullMs_ = 0;
  bool started_ = false;
  bool known_ = false;
};

// Turns the current sensor's shunt reading, in steps of 2.5 millionths of a volt, into amps. A few steps around zero
// are the sensor's own error and would add up over the days.
inline float shuntAmps(int16_t steps, float shuntAmpsAt75mV) {
  if (steps >= -4 && steps <= 4) return 0;
  return steps * 0.0025f / 75.0f * shuntAmpsAt75mV;
}

// A made-up temperature that moves one degree a step, up and back down, so a reading that is stuck is easy to spot.
inline int16_t pretendTenths(int16_t lowest, uint8_t span, uint32_t step) {
  const uint32_t place = step % (2u * span);
  const uint32_t up = place <= span ? place : 2u * span - place;
  return lowest + (int16_t)(up * 10);
}
