# Power: the battery, charging, power-off, idle (2026-11-24, devplan/tab5.md step 11)

The Tab5 runs from a 2S Li-ion pack (NP-F550 style, 7.4 V nominal; M5Stack: full about 8.2 V,
cut-off 6.0 V) or from USB-C. The Olimex board has neither battery nor a power-off line: everything
here is the board's to describe and absent where it isn't (`BoardPower`), and nothing assumes the
Tab5. The custom board (`custom-board-wifi`) is expected to bring its own gauge; the service is
written for "a gauge", the INA226 its first.

## 1. The board, as measured and from the schematic

- **The power path** (schematic p. 5): the battery (J12, through Q6) reaches the system's battery
  node `SYS_BAT_2S` through the INA226's 5 mΩ shunt (R39); the IP2326 charger's output feeds that
  node too. USB-C's 5 V reaches the system through ideal diodes (MAX40200) beside the battery's
  buck (SY8113), so **with USB in, the system runs from USB** and the shunt carries only the
  battery's own current: negative while charging, near zero when the battery is idle (full, or
  charging off), positive (a few hundred mA) on the battery. Measured 2026-11-24 on USB from a
  laptop: 7.73 V, +0.5 to +1.5 mA (idle).
- **INA226** at 0x41 on i2c0: bus voltage 1.25 mV a count, shunt 2.5 µV a count (0.5 mA through
  5 mΩ), manufacturer 0x5449. BMDS computes the current itself (no calibration register needed).
- **Lines** (expander 0x44): P7 CHG_EN (charging on), P5 nCHG_QC_EN (low: 1 A, high: 0.5 A; BMDS
  keeps 0.5 A: 1 A from a laptop's port drops the USB link, tab5.md §2.6), P6 CHG_STAT (the
  IP2326's BAT_STAT; M5Stack's code reads it as "USB-C power present", but it stays high on
  battery too (§4 step 1): likely low while charging only), P4 PWROFF_PULSE (M5Stack: high 100 ms, low
  100 ms, three times; the power MCU then cuts the supply), P3 USB-A 5 V, and 0x43 P2 EXT5V.
- **The power button** belongs to the power MCU (PMS150G): the P4 can't read it, so pressing it
  can't ask BMDS to shut down cleanly; holding it cuts power (§3).

## 2. What BMDS offers

- **A power service** (`Power`, its own component `bmds_power`): reads the gauge every 5 s (1 s
  while something watches closely), and keeps the state: voltage, current, the source (battery or
  external), charging or not, the charge estimated (percent), and the time left or to full when it
  can say. Watchers are told when the source, charging, or the percent (by whole points) change,
  not every reading.
- **The charge estimate:** from the voltage at rest, corrected for the current
  (V_rest ≈ V + I × R, R the pack's resistance, about 0.15 Ω for a 2S pack), through a 2S Li-ion
  curve (per cell: 4.20 V 100 %, 4.10 90, 4.00 80, 3.92 70, 3.87 60, 3.82 50, 3.79 40, 3.77 30,
  3.73 20, 3.68 10, 3.50 5, 3.00 0), smoothed (a minute's average) so it doesn't jump with the
  load. A coulomb count is later (it needs the capacity, which the pack doesn't say).
- **Charging** as settings: `power/charge` (on), `power/charge-current` (`0.5a | 1a`, `0.5a`: what a
  laptop's port gives); applied as they change.
- **`power`**: the state in a few lines; `power -w` follows it.
- **Programs** (ABI, append-only): `power_info(bmds_power_info_t *)` (a boundary struct, its size
  first: present, source, charging, percent, millivolts, milliamps, the estimate's minutes) and
  `power_watch(flags)` (a descriptor readable on a change, as `net_watch`). The panel uses only
  these.
- **The panel:** a battery in the tray (its level drawn, a plug while on external power, a bolt
  while charging; red below 15 %), its tooltip the percent and source and the time left; its menu
  the lines and Power Settings. Removable as the other tray icons.
- **Low battery:** a notification at 15 % and at 5 % (once each, until it charges again); at the
  shutdown level (`power/shutdown-at`, 3 %, or 6.2 V whichever first) a last notification, then
  a clean power-off 30 s later unless external power comes.
- **Power-off:** `poweroff` (the shell) and the panel's Shut Down (the Apps menu, and the power
  icon's menu): programs told to end (as a restart does), the card and `/flash` synced and
  unmounted, the display dark, then the board's power-off pulse. A board without a power-off line
  says so. Restart stays `reboot`.
- **Idle:** the backlight dims after `display/dim-after` (60 s on battery, 5 min on external power)
  and goes off after `display/off-after` (3 min on battery, 15 min on external power; 0 never);
  any input (key, pointer, touch) brings it back at once, the waking touch not passed on. Then, with
  the screen off, lighter CPU clocks and peripherals' sleep (a later step, measured).
- **Supplies:** `power/usb-a` (on: the USB-A port's 5 V; the USB host turns it off with its ports
  unused later) and `power/ext5v` (on: Grove, M-Bus and the side header's 5 V).
- **Wi-Fi's `auto` power saving** (network.md §38.3 step 9): off on external power, light on the
  battery.

## 3. Not possible or not yet

- The power button can't be read: a long press cuts power uncleanly (as pulling the battery);
  BMDS's writes are journaled (littlefs) or synced, so the cost is unsaved work.
- Waking at a time from off needs the RTC's alarm (tab5.md step 13); waking on motion the IMU
  (step 14).
- No coulomb counting, so no "health" and the estimate is the curve's.

## 4. Steps

1. [x] The board's power (`BoardPower`: the gauge, the cells, the lines), the INA226, the service, the
   charge settings, `power`. The source and charging told by the current; CHG_STAT logged beside
   it, its meaning confirmed by unplugging.
   (2026-11-24: `bmds_power`, a `power` boot stage after `touch`; the INA226 set to 64 samples of
   1.1 ms each, read every 5 s by its task; on battery above +40 mA, charging below -20 mA,
   external power otherwise; the charge from the resting voltage (the reading plus the current
   through 0.15 Ω), averaged over a minute, through the curve (host-tested). `power/charge` and
   `power/charge-current` declared where the board has the lines and applied as they change. The
   source, charging and the status line logged when they change. On the Tab5 from a laptop's USB
   port: 58 %, 7.726 V, 0 mA, the status line high, **no charging at 0.5 A**: the board itself
   takes about 0.4 A from the port through the ideal diodes, and the IP2326 holds back as its input
   sags (its input under-voltage regulation, likely; to confirm with a charger that gives 1-2 A).
   Unplugged for 30 s (the user): "on battery, 7.67 V, +265 mA" (the board's own draw, about
   2.0 W) 5 s after, back to external power at the next reading, no reset; the estimate held at
   58 % (the 50 mV drop is the 0.15 Ω correction's). **CHG_STAT stayed high both ways**: it isn't
   USB power (M5Stack's reading); likely low only while charging, to confirm with a charger.)
2. [x] The ABI (`power_info`, `power_watch`), the tray's battery, Settings' Power page.
   (2026-11-24: slots 149 and 150, `bmds_power_info_t` 28 bytes (flags, source, percent, mV, mA,
   the charger's mA, changes), the watch a file as `net_watch`'s (`Power::Watcher`, told on the
   power task when the source, charging, the percent or the charger's settings change);
   `progtest power` on the Tab5 (58 %, external power) and bmds0 (no battery: `-BMDS_ENODEV` for
   the watch). The panel's `BatteryStatus` (`panel/tray/battery`, "Show Battery" only where there
   is one): the level drawn green, amber below 30 %, red below 15 %, a bolt on external power;
   its tooltip and menu the lines (`BatteryView`, host-tested), Power Settings... and Remove from
   Panel. Settings' Power page (between Sound and Notifications): the status, Charging. Not
   yet: the time left (no coulomb count) and a plug apart from charging (the current says
   charging only above 20 mA).)
   **On a wall charger** (the user, 2026-11-24): "charging, -299 mA" at the 0.5 A setting. The
   setting is the charger's input current: 0.5 A at 5 V, boosted to the pack's 7.7 V at about 90 %,
   is 0.29 A into the battery; 1 A gives about 0.6 A. From the laptop's port it doesn't charge at
   all (the board takes the port's current first), so a wall charger is how it charges while on.
   **`auto`** (the user's, 2026-11-24; the default where the charger's input is the console's
   port, `BoardPower::chargesFromConsolePort`): 0.5 A on battery and with a computer on the port,
   1 A after two readings (about 10 s) on external power with no computer, so a computer plugged
   in never meets 1 A first. A computer: the USB device configured (`usb/device/mode`), else the
   USB-Serial/JTAG's frame number moving across 3 ms (a host's frames every millisecond; IDF's
   `usb_serial_jtag_is_connected()` would hook every tick). The current is said as a direction
   and an amount ("Charging @ 299 mA", "Discharging @ 265 mA (2.0 W)", "Resting"), never a sign.
   On the laptop it keeps 0.5 A ("chosen by itself"); the charger half not tried yet. The wall
   charger's log (before `auto`): charging began 54 s after it was plugged in (7.77 V, -302 mA),
   58 % to 61 % in 3.5 min, and **CHG_STAT stayed high while charging too**: high on battery,
   resting and charging alike, so its meaning is still unknown (perhaps low only at fault or full).
3. [~] Power-off: `poweroff`, the panel's Shut Down, the low-battery warnings and the shutdown.
   (2026-11-24: `System::shutDown()` does what `restart()` does before restarting (the kept
   records, the restart hooks, ESP-IDF's shutdown event: the flash disk's writes, the clock, the
   seed) without restarting; `Power::powerOff()` syncs the filesystems, shuts down, pulses the
   board's line (the Tab5: three 100 ms pulses), and restarts if it is still running 3 s later.
   `poweroff`; the panel's Shut Down... at the end of the Apps menu and in the battery's menu,
   only where the board can (`Power::canPowerOff()`), asking first, then running `sh -c poweroff`
   as a program would. Low battery on battery: notifications at 15 % and 5 % (once until it is
   plugged in), and at `power/shutdown-at` (3 %; Settings' Power page) or a cell under 3.1 V a
   last one, then off 30 s later unless external power comes. bmds0 refuses `poweroff` and shows
   no Shut Down. Checked on the Tab5: the menu item and its question (cancelled). **On USB** the
   power is really cut (the memory kept across resets lost): once it came straight back (the
   user's Shut Down), once it stayed off until the power button (`poweroff` from the console);
   what decides is unknown. **The Tab5 reports such a start as a watchdog reset**, even from the
   power button, so it counted as a crash ("crash 1 of 3"): `poweroff` now leaves
   `/flash/update/poweroff` before the cut, and `Update::watch()` takes it as "started after a
   power-off", not a crash (checked: off from the console, on by the button). Not yet: off on
   battery alone. A start after the battery ran flat with no note still counts as one crash (the
   count clears after a minute up).)
4. [x] Idle: dimming and the backlight off, wake on input.
   (2026-11-24: `display/dim-after` (300 s) and `display/off-after` (900 s) for a panel, 0 (never)
   for a monitor (HDMI: the user's, it doesn't blank by default), and on battery
   `display/dim-after-battery` (60) and `display/off-after-battery` (180), where there is a
   battery; 0 never; Settings' Power page, "Screen when idle". The power component's idle part: one
   FreeRTOS timer armed for the next thing due, armed again when it fires, when the picture comes
   back (`Display::setWoken()`), a setting changes, or the source does; nothing ticks while idle.
   `Display` notes each local input's time in `wake()` (keys, pointer, touch, and gamepads now),
   dims through the link (`DisplayLink::setDimmed()`: the panel's backlight at a fifth, never under
   the board's least; a monitor can't), and turns the output off for idle only where
   `display/output` is `on`; idle's off always wakes on input, and the input that woke it (a key; a
   touch or click until its buttons are up) isn't passed on. Anything else turning the output on
   starts idle again. `display` says "dimmed (idle)" or "off (idle)". Checked on the Tab5 with 10 s
   and 20 s: dimmed, then off; the user's tap woke it without clicking what was under it. Later:
   programs keeping
   it awake (a video playing), which needs a call for them.)
5. [x] The supplies as settings; Wi-Fi's `auto` power saving from the source.
   (2026-11-24: `power/usb-a` and `power/ext5v` (on), declared where the board switches them and
   applied by the power task as they change; the USB host turns VBUS on at its start only if
   `power/usb-a` allows (not declared yet at boot: on). Settings' Power page, "Outputs". Checked on
   the Tab5: ext5v's line followed, and USB-A off dropped the mouse, back on found it again. The
   power task tells `WifiDevice::setOnBattery()` at each reading (wlan0 comes after its first);
   `auto` is light on battery, off on external power, logged as it changes ("wlan0: power saving
   light (auto)"). Checked: the user unplugged it for 30 s; light at the reading that saw the
   battery, off at the one that saw the supply again. The log tells a state (source, charging, the
   status line) only once it has held a minute: on a laptop's port the charger's status line flipped
   every 35-40 s, a line each time; now none.)
6. Later: sleep with the screen off, measured. Waking from off is done: by the RTC's alarm
   (`poweroff -w`/`-a`, devplan/time.md §10) and by motion (`poweroff -m`, devplan/imu.md), 2026-11-24.
