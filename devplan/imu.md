# Motion: the Inertial Sensor

The Tab5's Bosch BMI270 (accelerometer and gyroscope): which way up the screen is, a sensor
stream for programs, and switching the board on when it is moved (devplan/tab5.md step 14).

## 1. The hardware

- **BMI270** at 0x68 on the system I²C bus (through level shifters), on the standby rail: it stays
  powered while the board is off (and so keeps its loaded configuration and its registers).
  **INT1 goes only to the wake line** (E_TRG, through the power MCU); INT2 and its aux bus are
  unused. So the P4 is never interrupted by it: it is read when someone asks.
- It runs its features (any-motion, and the rest) from an 8 KB **configuration file** loaded at
  power-up: Bosch's, vendored alone in `thirdparty/bosch-bmi270` (BSD-3-Clause, v2.86.1, its
  commit in the README). BMDS's driver is its own: the registers, the upload, the few feature
  words it needs.
- **Axes:** measured with the board face up (chip z −0.98 g) and standing as used (chip x
  +0.99 g, the desktop turned 270°): the display's frame (x right, y up, z out of the screen, in
  the panel's native portrait) is chip (−x, +y, −z). `BoardImu::axes`.

## 2. Built (2026-11-24): the driver, `imu`, waking on motion

- `ImuMath` (portable, host-tested): the board's axes, and which edge is up (`orientation()`:
  the quarter turn the picture needs, as `display/rotation` counts it, or flat; a quadrant kept
  15° past its edge, flat within 35° of the normal and standing again past 45°).
- `Imu` (`bmds_drivers`): at boot (stage `imu`) the chip found, its latched any-motion read (the
  board's wake-up) and cleared, INT1 unmapped and its pin off (the wake line let go), the sensors
  off. `acquire()`/`release()` count users; the first loads the configuration if the chip lost it
  (about 0.3 s; it usually hasn't: it stays powered) and turns the accelerometer (100 Hz, ±4 g)
  and gyroscope (200 Hz, ±1000 °/s) on; the last turns them off (advanced power save).
  `read()`: a sample in g and °/s, in the display's frame, and the temperature.
- `imu [watch | motion [SECONDS]]`: a reading (or five a second) with the edge that is up; the
  wake-on-motion detector armed with the board on, each detection told (a test aid: it takes a
  threshold and ACC_CONF too).
- `poweroff -m` (with or without `-w`/`-a`): any-motion armed on INT1 (latched, push-pull, active
  high), the accelerometer alone at 50 Hz, averaged, advanced power save. Bosch's defaults: 100
  ms over about 82 mg. Checked: shaken while off, the board came on, and said so at boot.
- **Found:** the any-motion threshold word's bits 11-14 route the detector's output (7 as the
  configuration starts them; Bosch's current API keeps them by writing back what it read, and
  says nothing of them). Writing the word as threshold and enable alone cleared them: the
  detector ran and fired into nothing, with no status bit. Arming now resets the chip and loads
  the configuration afresh (only before a power-off, or the test), so its settings start from the
  configuration's whatever earlier runs left in a chip that never loses power, and the routing
  bits are kept. Found by arming at threshold zero (the chip's own noise fires it) and reading
  the feature page after a fresh load.

## 3. Programs (built 2026-11-25: step 14b)

Decisions (the user, 2026-11-24): SI units; a timestamped stream; the panel's fixed frame;
orientation reaches programs with auto-rotate (step 15), not in this stream.

- **`/dev/imu0`** (and `/dev/imu`, the first), opened to read; each open its own stream.
- **`imu_config(fd, set, got)`** (the next free slot): `bmds_imu_config_t` {`size`, `rate` (25,
  50, 100, 200 or 400 Hz: the chip's, rounded up), `accel_range` (2, 4, 8, 16 g), `gyro_range`
  (125 to 2000 °/s), `ring_records` (0: a second's), `flags` (`BMDS_IMU_ACCEL`, `BMDS_IMU_GYRO`)}.
  The chip runs at the fastest rate and widest ranges its readers ask; each stream gets its own
  rate (every Nth sample).
- **`read()`** returns whole `bmds_imu_sample_t` records: `int64_t ns` (`BMDS_CLOCK_MONOTONIC`
  of the sample), `float accel[3]` (m/s²), `float gyro[3]` (rad/s), `float celsius`, `uint32_t
  flags`; in the panel's frame (x right, y up, z out of the screen, as the panel is natively
  held). A full ring drops its oldest. `poll()` readable at `wake_records`.
- **`imu_status(fd, ...)`**: the rate running, records dropped, the chip, the screen's rotation
  now (so a program can turn the frame itself), and its range limits.
- **In the kernel:** the BMI270's FIFO (6 KB: over a second at 400 Hz with both sensors), drained
  by a timer a few times a second while anything reads (no interrupt line); each frame dated
  from the chip's sensor time (39 µs ticks) against the monotonic clock at the drain. Nothing
  runs while nobody reads.
- **Not here:** fusion (an orientation quaternion) and gestures; programs or a library on top.

**As built (2026-11-25):**

- Slots 151 `imu_config` and 152 `imu_status`; `bmds_imu_config_t` (28 bytes), `bmds_imu_sample_t`
  (40), `bmds_imu_status_t` (48), locked. `ImuFile` (`/dev/imu0`, `/dev/imu`), its ring in PSRAM;
  `Imu::addStream()`/`removeStream()`; one function (`applyLocked()`) sets the chip for everyone
  reading it (`imu`'s `acquire()` and the streams: the fastest rate, the widest ranges, the
  gyroscope if one wants it, the FIFO while streams exist); a task (3 KB) made at the first stream
  drains the FIFO every 100 ms while one runs and waits otherwise.
- **Dating:** the sensor time is read on both sides of the FIFO's length; on the same sample grid
  point (25.6 kHz ticks, a power of two a period), the newest frame is that sample: its time is
  the monotonic clock then, less the ticks since the grid point; older frames a period apart.
- **Headerless frames with both sensors:** the gyroscope's three words, then the accelerometer's
  (checked: gravity 9.71 m/s² on z, face up).
- **The gyroscope's first frame after it starts reads full scale:** the FIFO is emptied after
  its 50 ms start-up, not before.
- **Measured** (`progtest imu`, the board lying still): 200 Hz, records 5.03 ms apart (the chip's
  oscillator is 0.7 % slow: Bosch allows 1 %; each drain re-anchors to the system clock, so it
  doesn't drift), the gyroscope's noise at most 0.009 rad/s; a second stream at 25 Hz beside it
  got its every eighth.
- **Found the hard way:** the `imu` stage first ran right after `lines`, before `vfs`, and made
  `/dev/imu0` there: an assert at 13 ms, every boot, before the `recovery` stage that counts
  crashes could see it, so the board looped instead of falling back to recovery (reflashed over
  USB). The stage now runs after `vfs`. (A crash before `recovery` isn't caught by it: worth
  remembering for early stages.)

## 4. Later

- Auto-rotate (devplan/tablet.md, step 15) reads `orientation()` a few times a second while it
  is on.
- Wake on motion as a setting (with sleep: devplan/power.md step 6), its threshold too.
