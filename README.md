# Camp sensors for an ESP32

A small program for an `ESP32-WROOM-32` board. It reads the water sensors on the van's two tanks, two temperature probes and the 12 V battery, and broadcasts the results over Bluetooth in the open [BTHome](https://bthome.io/format/) format. It never connects to anything, so Femto only listens.

See the [12 V battery monitor hardware guide](HARDWARE.md) for the campervan parts list, wiring and shunt calibration.

It has two modes:

| Mode | Blue light | What it broadcasts |
|---|---|---|
| **Pretend** (first start) | Blinks twice | Made-up temperatures: `Test inside` 25 to 30 °C and `Test outside` 15 to 20 °C, one degree up or down each minute |
| **Van** | Blinks once, and is on while any sensor sees water | `Fresh water` in litres, `Grey tank` nearly full or not, the `Inside` and `Outside` temperatures, and the 12 V battery |

**BOOT button:** a short press broadcasts at once. Hold it for 3 seconds to change the mode. The board remembers the mode without power.

## What to buy

For the tests:

| Part | How many | What to look for |
|---|---|---|
| ESP32 DevKit board | 1 | `ESP32-WROOM-32`, with a USB socket and pins already soldered |
| USB data cable | 1 | Fits the board; not a cable that only charges |
| Water sensor `XKC-Y25` | 1 | The version with a plain high/low output, 5 V. Not RS485 |
| Temperature probe `DS18B20` | 2 | Waterproof, three wires, 1 m or longer |
| Resistor kit | 1 | With 4.7 kΩ, 10 kΩ and 20 kΩ |
| Breadboard and jumper wires | 1 set | |
| Multimeter | 1 | If you have none |

For the van, after the tests pass:

| Part | How many | What to look for |
|---|---|---|
| Water sensor `XKC-Y25` | 4 | The same version as the first |
| 12 V to 5 V converter | 1 | Input up to at least 24 V, output 5 V, 2 A or more |
| Fuse holder and 1 A fuse | 1 | For a cable, close to the battery |
| Cable, 0.5 mm² | About 10 m | Measure your van first |
| Solder board or screw terminals | 1 | So nothing shakes loose |
| Plastic box, heat-shrink tube, cable ties | 1 set | |

For the 12 V battery monitor:

| Part | How many | What to look for |
|---|---|---|
| `INA226` module | 1 | I2C, works on 3.3 V |
| Shunt, 100 A 75 mV | 1 | Two large bolts for the battery cable and two small screws for the thin wires |
| Battery cable with ring ends | 1 short piece | As thick as the negative cable you have now, with ends that fit the bolts |
| Fuse holder and 1 A fuse | 1 | For the thin wire to battery plus |

You also need a soldering iron once, to take one part off the `INA226` module. Before you buy the shunt, find the largest current the battery gives or takes. Above 100 A, buy a larger shunt and change `SHUNT_AMPS`.

All together the resistors are five of 10 kΩ, five of 20 kΩ and two of 4.7 kΩ.

## Put the program on the board

1. Install the [Arduino IDE](https://www.arduino.cc/en/software).
2. In **Tools → Board → Boards Manager**, install `esp32` by Espressif Systems.
3. Open `camp-sensors.ino`. Keep `logic.h` beside it.
4. Connect the board with a USB data cable.
5. In **Tools → Board**, choose `ESP32 Dev Module`. In **Tools → Port**, choose the port that appeared when you connected the board.
6. Press **Upload**. If it waits at `Connecting...`, hold the BOOT button until it goes on.
7. Open **Tools → Serial Monitor** at `115200` to see what the board does.

## Test 1: pretend temperatures

You need only the board and a USB socket or power bank.

1. Turn on location and Bluetooth on the head unit.
2. In Femto, open Camp, tap the pencil, then **Add device**.
3. Press BOOT once and pick `Test inside`. Do the same for `Test outside`.
4. Open each one in Camp and turn on **Show in the status bar**. For the outside one, turn off **Sensor is inside**.
5. In **Settings → Location**, turn on **Background ranging**.
6. Open Google Maps and watch the status bar for 15 minutes. The numbers must keep changing.

A number can stay the same for a few minutes, because Femto does not hear every broadcast. A number that never changes, or an icon that goes away, means Android holds the broadcasts back.

Delete both test sensors in Camp afterwards.

## Test 2: one water sensor

Do this at a table, with the board on USB power.

**Check the label on your sensor first.** Wire colours differ between sellers. The usual ones for the version with a high/low output are below.

| Sensor wire | Goes to |
|---|---|
| Brown, supply | `VIN` or `5V` on the board |
| Blue, ground | `GND` on the board |
| Yellow, signal | Through the two resistors below to pin `32` |
| Black, mode | Leave it unconnected and cover its end |

**The signal can be 5 V, and the board's pins accept only 3.3 V.** Two resistors bring it down:

```
Sensor signal ---[ 10 kΩ ]---+--- pin 32
                             |
                          [ 20 kΩ ]
                             |
                            GND
```

Two 10 kΩ resistors in a row work as the 20 kΩ one.

1. If you have a multimeter, check that the point between the resistors stays under 3.4 V.
2. Hold BOOT for 3 seconds to change to van mode.
3. Hold the sensor against the outside of the tank, above and below the water line. The blue light must follow it.
4. Do the same on the grey tank with soapy water, then again after you empty it.

If the light is on when the sensor is dry, change `WATER = HIGH` to `WATER = LOW` near the top of `camp-sensors.ino` and upload again.

## Test 3: the temperature probes

Check the label on your probes, since wire colours differ here too. The usual ones are below.

| Probe wire | Goes to |
|---|---|
| Red, supply | `3V3` on the board, not `5V` |
| Black, ground | `GND` on the board |
| Yellow, signal | Pin `18` for the inside probe, pin `19` for the outside one |

Each probe also needs a **4.7 kΩ resistor between its yellow wire and `3V3`**.

1. In van mode, press BOOT once and look at the Serial Monitor. It shows both temperatures.
2. Hold one probe in your hand. Its number must go up within a minute.
3. If it says `no temperature probe`, check the resistor and the three wires.

## Test 4: the 12 V battery monitor

**This battery can melt a tool and start a fire if something bridges its two ends.** Take off rings and watches, use insulated tools, and ask an auto electrician if you are not sure.

The shunt goes into the negative cable, so that all the current passes through it:

```
Battery minus ---[ shunt ]--- all negative cables: loads, chargers, van body, this board's GND
```

Nothing else may stay on the battery's minus end. Whatever stays there is not counted.

**Prepare the module at a table.** Most `INA226` modules carry a small part marked `R100`. Remove it with a soldering iron, or the readings are wrong.

1. Turn off all loads and chargers.
2. Take the cable off battery **minus**, before anything else.
3. Bolt the shunt between battery minus and the cables you took off.
4. Connect the module:

| Module | Goes to |
|---|---|
| `VCC` | `3V3` on the board |
| `GND` | `GND` on the board |
| `SDA` | Pin `21` |
| `SCL` | Pin `22` |
| `IN+` | The small screw of the shunt on the **battery** side |
| `IN-` | The small screw of the shunt on the **load** side |
| `VBUS` (or `VBS`) | Battery plus, through a 1 A fuse close to the battery |

5. Connect the minus of the 12 V to 5 V converter on the **load** side of the shunt.
6. Check every connection, then put the cable back.

Now look at the Serial Monitor in van mode:

- The voltage must match your multimeter within about 0.05 V.
- With the fridge running and nothing charging, the amps must be **below zero**. If they are above zero, swap `IN+` and `IN-`.
- `no current sensor` means the module gets no power or no voltage on `VBUS`, or `SDA` and `SCL` are swapped.

**Then charge the battery fully once.** There is no percentage before that, because the voltage of a lithium battery says too little. The board takes the battery as full when it holds 14.0 V for 3 minutes while taking 5 A or less. If your charger stops at a lower voltage, change `BATTERY` at the top of `camp-sensors.ino`.

## In the van

Each sensor gets its own pair of resistors.

| Sensor | Height on the tank | Pin |
|---|---|---|
| Fresh 1 | 10% full | `32` |
| Fresh 2 | 35% | `33` |
| Fresh 3 | 60% | `25` |
| Fresh 4 | 85% | `26` |
| Grey | About 75% | `27` |

Put the inside probe at bed height, in the shade and away from the fridge. Put the outside one under the van or behind a bumper, away from the engine, the exhaust and the sun.

- Power the board from the 12 V battery through a fuse close to the battery and a 12 V to 5 V converter. Do not connect 12 V to the board.
- Set the converter to 5 V and measure it before you connect the board.
- Never feed the `5V` pin and the USB socket at the same time.
- Stick the sensors on a clean, flat, dry part of the wall, away from metal.
- Change the heights, pins and litres at the top of `camp-sensors.ino` if yours differ.

## What the numbers mean

- **Fresh water is the amount that is there for certain.** With water between the 35% and 60% sensors it says 35%, or 14 litres. A full tank says 85%, or 34 litres.
- **A change counts after 10 seconds,** so water that splashes about while you drive changes nothing.
- **A probe that is missing or gives a damaged answer is left out,** so Femto never shows a wrong temperature from a loose wire.
- **The battery percentage is counted, not guessed.** It drifts a little over the weeks and is set right by every full charge. If the board was without power while the battery was in use, charge fully once.
- **A sensor problem is broadcast** when a sensor sees water above one that is dry, since that cannot be.

| Broadcast | BTHome ids |
|---|---|
| `Test inside`, `Test outside` | `00` packet, `01` battery, `2E` humidity, `45` temperature |
| `Inside`, `Outside` | `00` packet, `45` temperature |
| `12V batt` | `00` packet, `01` charge in percent (after the first full charge), `0C` voltage, `5C` power, above zero while charging |
| `Fresh water` | `00` packet, `26` problem, `55` volume in millilitres |
| `Grey tank` | `00` packet, `20` wet at the mark |

Femto shows the temperatures from version 1.13.0 and the tanks from version 1.14.0. To add the tanks, open Camp in Femto, tap the pencil, then **Add device**, press BOOT once and pick `Fresh water`. Do the same for `Grey tank`, `Inside` and `Outside`. From version 1.15.0 Femto also shows the 12 V battery: add `12V batt` the same way, then set its size to 120 Ah. In van mode the board broadcasts every 30 seconds.

## Check the logic on a computer

```
cd test
c++ -std=c++17 -Wall -Wextra -o /tmp/logic_test logic_test.cpp && /tmp/logic_test
```
