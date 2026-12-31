# Campervan 12 V battery monitor

The ESP32 sends the house battery readings to Goodmiles Cabin over Bluetooth. The INA226 measures battery voltage and the small voltage drop across an external shunt. Only the shunt and heavy cables carry the van's load current.

**Before ordering or flashing** — the proposed shunt is **300 A / 75 mV**. The [firmware](camp-sensors.ino) currently assumes **100 A / 75 mV**. Confirm both numbers on the actual shunt before changing the setting.

## Van battery details

| Circuit | Details | Monitoring |
| --- | --- | --- |
| House | TS Battery LFP CATL LiFePO₄, 12 V, 120 Ah, manufactured October 2021, no Bluetooth | This monitor covers the fridge, lighting, water pump and any other loads on this bank |
| Air conditioner | Separate 24 V, 312 Ah battery for the DC air conditioner | Requires its own monitor |
| Starter | Head unit currently switched by ignition | OBD voltage when connected gives a voltage reading only |

The house battery charges from the engine. There is no solar input. Its label lists **40 A discharge, 40 A charge and 300 A peak discharge**. The peak duration is unknown. Keep continuous loads within 40 A combined. The shunt rating does not increase battery capacity or allowable current.

## Parts to check before buying

| Qty | Part | Selection criteria |
| --- | --- | --- |
| 1 | ESP32-WROOM-32 DevKit | USB power, BOOT button, GPIO21 and GPIO22 accessible |
| 1 | INA226 breakout | 3.3 V operation, I²C address `0x40`, independent `VBUS` or `VBS` input and external shunt support |
| 1 | Four-terminal DC shunt | 300 A / 75 mV (0.25 mΩ), two heavy studs and two separate sense screws |
| 1 | Automotive DC converter | Regulated 12 V to 5 V USB, 2 A, with suitable input protection |
| 1 set | Installation hardware | Fused sense lead, separate protected converter feed, negative busbar, heavy cable and crimped lugs, twisted sense pair, insulated covers and enclosure |

Check the breakout schematic before connecting battery positive. Some boards tie `VBUS` to a shunt input. **Never apply battery positive to such a connection in this layout.** Use a board with independent voltage sensing. If an onboard shunt such as `R100` bridges the inputs, have it disconnected according to the board design before using the external shunt.

## Wiring

Have an automotive electrician isolate the battery and all charging sources, verify cable and fuse ratings, and install the high-current connections. Keep this monitor separate from the 24 V bank and 220 V mains. Cover exposed terminals.

```text
12 V house (+)
    +--- 1 A fuse near battery --------------------> INA226 VBUS
    +--- separate fuse ---> 12 V to 5 V converter --> ESP32 USB
    +--- existing protected positive distribution

12 V house (-)                                      System negative bus
    |                                                        |
    +=== [ BATTERY stud ==== 300 A shunt ==== SYSTEM stud ] ===+
                 |                              |            |
           sense screw                    sense screw        +-- loads and inverter if fitted
                 |                              |            +-- charger returns
             INA226 IN+                     INA226 IN-       +-- chassis return if fitted
                                                             +-- converter negative
```

The battery negative terminal gets just one heavy cable to the shunt. Move every other return to the system side. A return connected directly to battery negative bypasses the measurement. See [Victron's negative-side shunt layout](https://www.victronenergy.com/media/pg/SmartShunt/en/installation.html).

| INA226 pin | Connect to |
| --- | --- |
| `VCC` | ESP32 `3V3` |
| `GND` | ESP32 `GND`, common with system negative |
| `SDA` | ESP32 GPIO21 |
| `SCL` | ESP32 GPIO22 |
| `IN+` | Battery-side sense screw |
| `IN-` | System-side sense screw |
| `VBUS` or `VBS` | House battery positive through the 1 A sense fuse |

Keep the sense wires together as a twisted pair. Use 3.3 V I²C pull-ups. Never feed 12 V into the ESP32 or INA226 `VCC`. The [TI INA226 datasheet](https://www.ti.com/lit/ds/symlink/ina226.pdf) specifies a shunt measurement range of about ±81.92 mV. At 40 A the proposed shunt produces 10 mV.

## Firmware and first power-up

1. For a confirmed **300 A / 75 mV** shunt, set `const float SHUNT_AMPS = 300;` in [camp-sensors.ino](camp-sensors.ino). Keep `BATTERY` at 120 Ah. With the 100 A default, a real 30 A load would read as 10 A. A 50 mV shunt requires a change to the [conversion formula](logic.h).
2. Follow the [upload instructions](README.md). Open Serial Monitor at 115200 baud. On first use, hold BOOT for 3 seconds to leave pretend mode. Confirm `Mode: van`. The mode persists across restarts.
3. Compare voltage with a multimeter at the battery. Investigate a difference greater than about 0.05 V. Check current against a DC clamp meter around one battery cable.
4. With charging off, run the fridge. Current should be **negative**. With net charging it should be **positive**. If reversed, isolate power and check the two sense wires. If a load produces no change, check for a return bypassing the shunt.
5. In Cabin, open **Camp → Edit → Add device**, press BOOT briefly and select **12V batt**. Set capacity to **120 Ah**. Van mode broadcasts every 30 seconds.
6. The first percentage estimate needs a full-charge reference. The firmware looks for at least 14.0 V and 0–5 A net charging current for 3 continuous minutes. If it never synchronizes, compare the charger profile with the battery manufacturer's limits before adjusting the monitor thresholds.

These are installation checks for the proposed hardware. Live readings in this van have yet to be verified.
