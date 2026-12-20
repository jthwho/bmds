# Audio: Devices, the Engine, Program Interfaces, MIDI

Status: **designing** (2026-10-08). The user's request: "I'd really like the audio subsystem to be
very capable, since there's many things I'd like to do with it". Agreed with the user the same
day: the engine (§5), OSS compatibility (§6.2), a native API (§6.1), decoding as a library task
(§7), MIDI as first-class (§8), capture last (§10).

## 1. Goal

The user's requirements:
- **Very low latency processing:** a future guitar effects pedal or similar. The user plans a
  version of the board with a better ADC and DAC; for now the I²S side is what matters.
- **Playing WAV, Ogg and MP3,** and capturing later.
- **A synth core** that takes MIDI and makes audio. MIDI is first-class: over USB and the serial
  port (later in the plan), and between programs.
- **AES67** once the network stack exists. The user has AES67 work on the ESP32-P4 to bring in
  then.
- **A full API for audio development,** matched to how the hardware works.
- **OS basics:** the terminal's bell, audio feedback, volume control with a control in the panel's
  system tray.
- **Every format a sound card takes:** from 8-bit mono at 8 kHz to 16-bit stereo at 48 kHz, and
  everything between.
- **Every path checks errors and reads whatever status the hardware reports,** to make debugging
  easier.

The user has speakers on the jack and says how things sound. Nothing records yet: capture, and
anything that needs it, waits until the user has a loopback cable (§10).

## 2. Facts that shape the design (checked 2026-10-08)

### The codec: Everest ES8311

From the *ES8311 User Guide*, rev 1.00 (Sep 2018; the user has the PDF). **It is marked
confidential, so it isn't committed.** This document cites its sections instead.
- **Mono codec:**
  - one DAC with a differential headphone and line output for 16 or 32 Ω (§11);
  - one ADC behind a 0 to 30 dB PGA, for a microphone; not recommended for line input (§10.1).
- **Sample rates and ports:**
  - DAC rates 8 to 96 kHz (§1).
  - One serial port: I²S, left-justified, DSP-A or DSP-B; 16, 18, 20, 24 or 32-bit words (§7,
    registers 0x09 and 0x0A).
  - The DAC takes the left or the right slot (`SDP_IN_SEL`).
- **Clock: no PLL.** A pre-divider (÷1 to ÷8) and a multiplier (×1, 2, 4, 8) make the internal
  master clock from MCLK or BCLK (§8.3, §8.4). Separate ADC and DAC dividers follow (§8.5).
  The rules, which the driver must check, because the chip reports nothing when they're broken:
  - **pre-divider output:** below 10 MHz at DVDD 3.3 V, below 4.5 MHz at 1.8 V;
  - **internal DAC clock:** at most 35 MHz (3.3 V) or 13 MHz (1.8 V);
  - **DAC clock : LRCK ratio:** at least 256 and a multiple of 16.
  - **Slave mode:** the chip detects the MCLK : LRCK ratio by itself (§8.7). §8.5 tabulates
    register values for common MCLK and LRCK pairs.
- **No status registers** are documented: no lock, no fault, no clock-detect bits. What the driver
  can know about the codec is:
  - that it acknowledges at 0x18;
  - what every register reads back;
  - the chip ID (0xFD/0xFE, used by Espressif's driver). The guide doesn't document it; the board
    reads 0x8311, version 0x01 (2026-10-08).
- **Undocumented registers:** the guide leaves out 0x0B, 0x0C, 0x10 to 0x13 and 0x45. Espressif's
  ES8311 driver writes them, and only bit 1 of 0x12 (`PDN_DAC`) is named. We use Espressif's
  values (`esp_codec_dev`, Apache-2.0, read as reference, not vendored) and record each one with
  its source.
- **Useful built-ins:**
  - DAC volume −95.5 to +32 dB in 0.5 dB steps (0x32), with a soft ramp (0x37, `DAC_RAMPRATE`);
  - mute controls (0x31);
  - dynamic range control (0x34, 0x35);
  - a first-order DAC equalizer (0x37 to 0x43);
  - ADC-to-DAC routing (0x44 bit 7);
  - DAC data back out on ASDOUT (0x44 bits 6:4, "digital feedback", for echo cancellation).
- **Power:**
  - **Start:** set the reset bits and clear `CSM_ON`, wait a few milliseconds, then clear the resets
    and set `CSM_ON` (§9.1).
  - **Standby:** 0x0D, 0x0E and 0x12 power the blocks down (§9.2, §10.2).
  - **Low power:** 0x0F trades performance for current (§9.3).

### The board

- **Pins and power:**
  - **Codec:** ES8311 at I²C 0x18 on the main bus. That bus runs at 100 kHz and also carries
    HDMI DDC and the LT8912B.
  - **I²S:** MCLK GPIO13, BCLK GPIO12, WS GPIO10, DOUT GPIO9, DIN GPIO11.
  - **Codec power:** GPIO6, on by default.
  - The board definition already has all of it (`BoardAudio`).
- **Output and input:**
  - Output only to the 3.5 mm jack; there is no speaker amplifier and no jack detect.
  - The jack's mic contact goes to the ADC.
  - The HDMI bridge has no audio wired.
- **DVDD is 3.3 V** (schematic, Rev C): the codec's own LDO (AP1231-3.3, CE on GPIO6) makes
  +3.3VA for PVDD, DVDD and AVDD. So the 3.3 V clock limits apply. Two FETs disconnect the codec
  from I²C while its supply is off, so a powered-down codec doesn't answer at 0x18 (not a fault).
- **The jack's left and right are OUTP and OUTN,** each AC-coupled (22 µF). Both channels carry
  the one mono signal **in opposite polarity**:
  - with headphones it sounds phasey;
  - a stereo speaker pair loses bass;
  - anything that sums left and right cancels to near silence.

  Software can't undo it with one DAC. `audio status` says so, and the user's listening tests
  should use one channel or reverse one speaker. The planned board should wire a stereo codec's
  outputs single-ended.

### The SoC and ESP-IDF

- **CPU:** the HP cores are `rv32imafc` with PIE SIMD (`xespv`), so they have single-precision
  floating point. They run at 360 MHz; the FreeRTOS tick is 1 kHz.
- **I²S:**
  - **Clock source:** the APLL (`SOC_I2S_SUPPORTS_APLL`), which makes 48 kHz and 44.1 kHz
    multiples exactly (output 5.3 to 125 MHz, `clk_tree_ll.h`).
  - **Frame counter:** a TX sync counter (`SOC_I2S_SUPPORTS_TX_SYNC_CNT`): frames sent, for
    timestamps.
  - **Also present:** TDM and ETM.
- **IDF I²S driver** (`esp_driver_i2s`):
  - **`on_sent`:** the callback hands over the DMA buffer just sent (`i2s_event_data_t::dma_buf`),
    so the engine can write the next audio straight into DMA memory with no copy and without
    `i2s_channel_write()`.
  - **Overflow callbacks:** `on_send_q_ovf` / `on_recv_q_ovf` report dropped buffers.
  - **`auto_clear`:** sends silence when nothing was written.
  - **`i2s_channel_tune_rate()`:** nudges MCLK and reports the frequency it actually reached. This
    is the hook for clock steering (AES67, matching another device).
- **APLL status:** the APLL can't be read as "locked". At start the IDF waits for its calibration
  to finish (`clk_ll_apll_calibration_is_done`, with no time limit). `periph_rtc_apll_freq_set()`
  returns the frequency the coefficients actually give. The RTC calibration counter can measure
  the APLL against the crystal (`CLK_CAL_APLL`).
- **USB:** we run TinyUSB's host stack with only HID vendored. MIDI over USB needs its MIDI host
  class driver; check what upstream offers when we get there.
- **Program interfaces:**
  - **ioctl:** there is no generic ioctl system call. `sdk/crt/linux.c` translates each Linux ioctl
    to a BMDS call, which is how the OSS ioctls will work (§6.2).
  - **Device files:** `Vfs::addDeviceFile()` adds files to `/dev` (the limit, `MaxDeviceFiles` = 4,
    is internal and will grow).
  - **Polling:** `io_poll` exists, so audio fds can be polled.

## 3. Checking errors and status

The codec says almost nothing, so the driver and the engine check everything they can:
- **Codec:**
  - probe 0x18, read and check the chip ID;
  - **read back every register written** and compare it. The bus is shared with whatever a monitor
    puts on DDC, so a write that didn't take is a real possibility;
  - check the clock settings against the §2 rules before writing them;
  - a failed I²C transfer or readback marks the device `Faulted` with the register and the error.
    Output stops (silence), and streams get `IoError` on their next call.
- **Clock:**
  - check the frequency `periph_rtc_apll_freq_set()` reports against the one asked for;
  - measure the APLL against the crystal at start;
  - **measure the real frame rate:** the I²S frame counter against `esp_timer`, over each second
    of play, to show the actual rate and its error in ppm.
- **DMA and the engine:**
  - count overflows reported by the I²S driver;
  - count periods the engine filled late (§5: it compares its position with the DMA's);
  - count underruns per stream;
  - record the engine's time per period: the last, the worst, and the average as CPU load.
- **No polling:** all of this is read at state changes (start, stop, a rate change) and when asked.
  Nothing re-reads registers on a timer.
- **`audio` command:** shows it all, as `usb` does for USB:
  - `audio`: the devices and their state;
  - `audio status [DEV]`: clocks, counters, load, streams;
  - `audio regs [DEV]`: every codec register, with the ones that differ from what we wrote marked;
  - `audio tone [DEV] FREQ [SECONDS]`: a test tone.

## 4. Architecture

```
 programs:  OSS /dev/dsp   native fd API   real-time clients   system sounds   (MIDI §8)
                 \              |                 |                  /
  engine:     streams: convert, resample, gain ──► mixer ──► device gain ──► DMA buffers
  drivers:    AudioDevice: ES8311 + I2S0 (dsp0) │ later: USB audio, AES67, external I²S codec
```

- **`AudioDevice`** (kernel). Numbered: `dsp0` is the ES8311 on I²S0. A device states:
  - its directions;
  - its rates;
  - its sample formats and channels;
  - whether it has hardware volume;
  - its clock domain;
  - a frame counter.

  Later devices are a USB audio class device, AES67 streams, and the user's planned better codec
  on the second board. None of them is special: the board definition says which exist.
- **The engine** (kernel, one per device):
  - mixes the device's streams into its DMA buffers;
  - converts and resamples each stream to the device's format;
  - applies stream and device gain.
- **Clients:** OSS-compatible streams, native streams, real-time clients and system sounds, all of
  them streams of the engine. Exclusive mode (§6.3) is a real-time client with the mixer out of
  the way.
- **Decoders and the synth are not in the engine.** Decoders are a library (§7); the synth is a
  program (§8).

## 5. The engine

- **Its own task:**
  - each device has a real-time task at the highest priority for application work (to be set
    against the display and USB tasks);
  - it is woken by a task notification from the I²S `on_sent` interrupt, so there is no polling;
  - it fills the DMA buffer that plays two periods from now. If the buffer it is about to fill has
    already started playing, that period is counted late and `auto_clear` covers it with silence.
- **Device format:**
  - **rate:** the device's rate is a setting, 48 kHz by default; everything else is resampled;
  - **slots:** I²S Philips, 32-bit stereo slots, with the mix in the left slot, which the ES8311
    DAC takes (`SDP_IN_SEL`). The codec runs 24-bit;
  - **clock:** MCLK = 256 × rate from the APLL, the ES8311 in slave mode;
  - **44.1 kHz:** used when an exclusive client asks for it (§6.3).
- **Mixing:**
  - float32 internally: the cores have an FPU, and effects and synths want float;
  - streams are mixed at full range, and the device gain is applied after;
  - one soft limiter before the conversion to integer, so loud mixes don't wrap;
  - conversions at the edges use PIE where it pays.
  - **To measure first:** float against Q31 for the mix itself, before committing.
- **Period:**
  - a setting, in frames, not limited to powers of two: AES67 sends packets of 1 ms (48 frames)
    or 125 µs (6 frames);
  - **default 5 ms** (240 frames) for desktop use;
  - a real-time client asks for less, down to 1 ms or below, and the device's period follows the
    smallest request.
  - Changing the period reconfigures the I²S channel (a short gap). Whether DMA buffers of the
    smallest size, with the engine woken every k of them, are cheaper is to be measured.
- **Device volume:**
  - uses the codec's DAC volume (0.5 dB steps) with its soft ramp, so changes don't click and cost
    no CPU;
  - a device without hardware volume gets it in the engine;
  - mute ramps down, then mutes the DAC (0x31).
- **Resampling:**
  - a polyphase windowed-sinc resampler, float, one per stream that needs it;
  - integer ratios (8 → 48 kHz is ×6) and fractional ones (44.1 → 48 kHz is 160/147);
  - quality and cost set by the filter length; the value is to be chosen by measuring cost and
    aliasing on the board.
- **Idle:**
  - with no stream open for a while (a setting), the engine ramps to silence, stops I²S and puts
    the codec into standby (§2 power);
  - the first stream wakes it;
  - the user listens for pops at both ends; the codec's soft ramp and VMID charge mode (0x0D) are
    the tools.
- **Memory:**
  - DMA buffers in internal RAM (DMA-capable; the cache is written back after the engine fills
    them);
  - stream rings in PSRAM, sized by the client;
  - no allocation in the engine's loop: a stream's buffers are allocated when it is opened.

## 6. Program interfaces

### 6.1 Native: audio fds (the ABI step)

- **Opening:** a program opens a device file and configures the stream with one call. The
  configuration is a boundary struct beginning with `uint32_t size`:
  - direction;
  - rate (any integer from 8,000 to the device's maximum);
  - format: `u8`, `s8`, `s16le`, `s16be`, `s24le` (in 32 bits), `s24_3le`, `s32le`, `f32le`,
    `mu-law`, `a-law`;
  - channels (1 or 2 now; more later, downmixed);
  - ring size in frames;
  - the start threshold.
- **Writing:** `write()` blocks, or returns `WouldBlock` with `O_NONBLOCK`. `poll()` reports
  writable when a period's worth fits.
- **Calls on an audio fd** (new system calls, appended):
  - configure;
  - info, with what the device supports;
  - position: frames played, and the device frame counter with its time, for A/V sync;
  - latency;
  - pause and resume;
  - drain, and drop;
  - stream volume;
  - status, with the counters of §3.
- **Default device:** `/dev/dsp` is the default device (setting `audio/default`, `dsp0` at
  first). `/dev/dsp0`, `/dev/dsp1`… name each one.

### 6.2 OSS compatibility

- **Device files** with the OSS names: `/dev/dsp`, `/dev/dspN`, `/dev/mixer`, `/dev/mixerN`.
  - **Also `/dev/audio`:** OSS's 8 kHz µ-law device, which is cheap, since µ-law is a format we
    convert anyway.
- **ioctls:** `sdk/crt/linux.c` translates the OSS `SNDCTL_DSP_*` ioctls (`SPEED`, `SETFMT`,
  `CHANNELS`, `GETOSPACE`, `GETODELAY`, `SETFRAGMENT`, `SYNC`, `RESET`, `GETFMTS`, `GETCAPS`, …)
  and `SOUND_MIXER_*` to the §6.1 calls, as it does for terminal ioctls today.
  - **Only translation:** the kernel learns nothing OSS-specific.
- **What it buys:** porting SDL's OSS backend, mpg123, and older games and players with few
  changes.

### 6.3 Real-time clients and exclusive mode (after playback works)

- **Real-time client:** for the pedal and the synth. A program registers a real-time stream and
  runs its own high-priority thread, which loops:
  1. `wait`: blocks until the next period and returns pointers to that period's input and output
     buffers (float);
  2. the thread processes them;
  3. `done`.
- **No callbacks cross the ABI:** the program's code runs on its own thread.
- **Deadline:** missing it counts a late period for that client, and the engine mixes silence for
  it.
- **Exclusive mode:** one real-time client owns the device. The mixer is bypassed, and the client
  sets the rate (44.1 kHz bit-perfect playback) and the period. System sounds wait until it ends.

### 6.4 System sounds, volume and the tray

- **Sounds:** the bell and feedback sounds (click, error, notification) are synthesized from a
  small table: a tone, an envelope, a length. There are no files to load. Later, a sound theme on
  `/boot` can replace them.
- **Playing one:** one system call plays a system sound by number, through the default device's
  mixer. The terminal (a built-in app using only the public API) calls it on BEL.
- **Settings** (sysconf; keys are frozen once shipped):

| Key | Type | Default | Meaning |
|---|---|---|---|
| `audio/default` | string | `dsp0` | The device `/dev/dsp` and system sounds use |
| `audio/dsp0/volume` | int dB, −60 to 0 | −9 | Device volume (§17) |
| `audio/dsp0/mute` | bool | false | |
| `audio/dsp0/rate` | int | 48000 | Device rate for shared use |
| `audio/dsp0/period` | int frames | 240 | Shared-use period |
| `audio/bell` | enum `sound`, `off` | `sound` | The terminal's bell |
| `audio/feedback` | bool | false | UI feedback sounds |

- **Applying changes:** the engine watches its keys (`sysconf_watch`) and applies changes live.
- **Tray control:** the panel's volume control is a tray item. A click toggles mute; a click and
  drag, or the menu, gives a slider. It sets the default device's keys like any other program
  would.

## 7. Decoding: a library in the firmware, for programs

- **Decoders in the firmware:** they are built into the firmware and offered through the SDK, so
  programs don't each carry their own copy.
  - **Kept out of the engine:** they never run inside the engine or a driver.
  - **Who pays:** they run on the calling program's thread, with its memory, so a decoder's cost
    falls on the program using it.
- **One format-blind API:**
  - **Calls:** open (an fd, or a buffer); info (rate, channels, length, tags); decode into a PCM
    buffer; seek; close.
  - **Detection:** the format is found by `file_type()` and the stream's header.
  - **New formats need no new calls:** FLAC, Opus or anything later appends no system calls.
- **Candidates:** each is one file, with a licence compatible with MIT. Flash and memory costs
  are to be measured before choosing (measured and chosen in §19).
  - WAV (ours);
  - MP3: minimp3 (CC0);
  - Ogg Vorbis: stb_vorbis (public domain or MIT);
  - FLAC: dr_flac (public domain or MIT-0).
- **Safety:** decoders parse files from anywhere, so each one is fuzzed on the host with
  ASan/UBSan before shipping, and tested with crafted files, as the PNG decoder is.
- **`play FILE…`:** a built-in program. The file browser's Open uses it for audio types.

## 8. MIDI and the synth (first-class; after the decoders)

- **MIDI ports:**
  - **Device files:** numbered fds, `/dev/midiN`. A raw byte stream, as OSS's raw MIDI is, so
    ported tools work.
  - **Native events:** an event API with timestamps on the audio device's clock, so a synth can
    place a note on the right sample.
  - **Sources:**
    - USB MIDI (a TinyUSB host class driver);
    - serial MIDI on UEXT (31,250 baud; needs an opto-isolated input, as MIDI requires);
    - virtual ports that programs create.
- **Routing:** a small kernel router connects sources to destinations (`midi connect A B`), so a
  keyboard can drive any synth, and one program can play through another. `midi` lists ports and
  connections, and can monitor one.
- **The synth:**
  - a built-in program (`synth`) that is a real-time client (§6.3) and a MIDI destination;
  - first a General MIDI player from a SoundFont on the card, using TinySoundFont (MIT), so any
    program can play MIDI files and get sound;
  - a synth library (oscillators, envelopes, filters, voices) for building instruments, offered
    through the SDK like the decoders.
  - **Polyphony:** limited by CPU and to be measured; the real-time client's load figures show
    the margin.

## 9. Later: other devices and clock domains

- **AES67** (after the network stack; the user's earlier work comes in then):
  - an `AudioDevice` whose clock is steered to PTP with `i2s_channel_tune_rate()` or the APLL's
    fine steps;
  - RTP packets made from the engine's periods (1 ms or 125 µs packet time, hence §5's period
    rule);
  - SAP/SDP announcements.
- **What the engine needs from now on:**
  - a frame counter with timestamps per device;
  - a way to steer a device's clock.
- **Clock discipline is a requirement of every audio API** (the user, 2026-10-08): a device's
  clock will be made to track another (PTP for AES67 first), by steering the hardware (the
  APLL), by resampling in software with a ratio that moves, or both. So:
  - **Rates in the ABI are nominal.** A device's real rate differs from it by parts per million
    and changes while it runs; nothing may assume `frames / rate` is time.
  - **Time is a device frame count paired with a timestamp** (`BMDS_CLOCK_MONOTONIC`), as
    `played_frames`/`timestamp_ns` and `position`/`play_ns` already are. A program finds the
    real rate, and its drift, from two such pairs. New calls follow the same rule.
  - **The steering itself is the kernel's:** a device has one discipline at a time (none, a
    reference clock steering the APLL, a resampler ratio), chosen per device. Programs see its
    state (locked, its offset in ppm) through appended status fields, not through a new kind of
    stream.
  - **Internal code** (the engine, the resampler, decoders' A/V timing) uses the measured rate,
    not the nominal one, wherever time matters.
- **What steering the APLL would take** (checked in IDF's sources, 2026-10-08; not tried):
  - one step of its fractional part (`sdm0`) is 40 MHz / 65536 before its divider, against a
    numerator of 350 to 500 MHz: 1.2 to 1.7 ppm, about 1.55 ppm at 48 kHz (numerator 393 MHz).
    Finer tracking alternates between neighbouring steps;
  - IDF's `i2s_channel_tune_rate()` releases and re-acquires the APLL to retune it. With I²S its
    only user, that powers it down and up, stopping MCLK under the codec: it isn't usable while
    playing. Steering means writing the coefficients ourselves; whether the APLL's calibration
    on each write disturbs its output is to be measured on the board (a tone, steps of ±N, the
    measured rate, the user listening) when AES67 work starts.
  - Already there: each DMA end-of-frame is timestamped in the interrupt against `esp_timer` (the
    crystal), which `audio status` turns into a measured rate.
- **USB audio class devices:** stereo, better converters, inputs. Also numbered `dspN`.
- **Two clocks at once:** when two devices run on different clocks, a stream crossing between them
  needs drift-tracking resampling. Not needed until a second device exists.

## 10. Phasing

Each step ends with what the user hears and what the board reports.

1. **Bring-up:**
   - the ES8311 driver: reset sequence, clocks checked against the §2 rules, every write read
     back;
   - I²S0 TX on the APLL;
   - `audio`, `audio status`, `audio regs`, `audio tone`;
   - checks: measured APLL and frame rate; the user listens to tones at 8 to 96 kHz, a sweep and
     levels.
2. **Engine:**
   - mixer, conversions, resampler, device volume and mute;
   - the kernel's own streams, and system sounds and the bell;
   - the `audio/*` settings and the tray control;
   - check: host tests for every conversion and the resampler (§11).
3. **ABI:**
   - native audio fds (§6.1) and `/dev/dsp*` in the VFS;
   - the OSS translation in `linux.c` (§6.2);
   - `play` for WAV;
   - an SDK example.
4. **Decoders:** MP3, Ogg Vorbis, FLAC behind the §7 API; fuzzed; `play` and the file browser's
   Open.
5. **Real-time clients and exclusive mode** (§6.3), with an output-only demo (a tone generator
   driven by the keyboard).
6. **MIDI:** ports, routing, virtual ports, `midi`; USB MIDI; serial MIDI.
7. **Synth:** the GM player and the synth library.
8. **Media player** (the user, 2026-10-08; planned in `mediaplayer.md`): a fully
   featured GUI application on the toolkit that plays audio files (the §7 decoders) and MIDI
   files (the step 7 synth), perhaps video later. Opened from the file browser in place of
   `play`.
9. **Capture** (when the user has the loopback cable):
   - the ADC path and `record` (WAV);
   - a loopback self-test (tone out, FFT in) and the measured round-trip latency;
   - then the pedal work (input to output real-time clients), on the new board's codec when it
     exists.
10. **AES67, USB audio** (after the network stack).

## 11. Testing

- **Host:**
  - conversions (every format to float and back, exact where it should be);
  - the mixer and limiter;
  - the resampler, measured: frequency response, aliasing and THD+N of a sine through each common
    ratio, by FFT;
  - the WAV parser;
  - the OSS ioctl translation;
  - decoders fuzzed under ASan/UBSan.
- **Board:**
  - register readback;
  - measured clock and frame rate;
  - counters at zero under load (an SD copy, window dragging and the file browser while a stream
    plays);
  - CPU load per period.
- **By ear (the user):**
  - a short checklist per step: tones at each rate, a sweep, volume steps, mute;
  - start and stop pops;
  - a WAV and an MP3 known well.

## 12. Resource budget (estimates; replaced by measurements as steps land)

- **DMA buffers:**
  - internal RAM, one frame = 8 bytes (two 32-bit slots);
  - at the 5 ms default with three periods in flight: 240 × 8 × 3 = 5,760 bytes;
  - at 1 ms: 1,152 bytes.
- **Engine:**
  - mix buffer: frames × 2 channels × 4 bytes per device (1,920 bytes at 240 frames);
  - task stack: internal RAM; size to be measured.
- **Streams:** rings in PSRAM, client-sized. 100 ms of 48 kHz 16-bit stereo is 19,200 bytes.
- **Flash:**
  - engine and driver: to be measured;
  - decoders: to be measured before choosing (§7).
- **CPU:** the engine's measured load is shown by `audio status` and recorded here per step.

## 13. ABI impact

- **New system calls** (appended): the audio fd calls (§6.1), the real-time client calls (§6.3),
  the system sound call (§6.4), the decoder calls (§7), the MIDI calls (§8). Each step lists its
  own.
- **New device files:** `/dev/dsp*`, `/dev/mixer*`, `/dev/audio`, `/dev/midi*`.
- **New sysconf keys:** `audio/*`.
- **New shell commands:** `audio`, `play`, `midi`, `synth`, `record`. Command formats are fixed
  as they ship.
- **OSS:** ioctls through `linux.c`. Linux's numbers are fixed already, so nothing new is frozen
  there beyond what Linux froze.

## 14. Decisions (agreed 2026-10-08)

- **Clock discipline** (the user, 2026-10-08): every audio API allows a device's clock to be
  steered to track another, in hardware, in software or both (§9). The APLL test waits for the
  AES67 work.

- **Hardware focus:** focus on the I²S side; the user plans a board with a better codec, and a
  pedal-grade input waits for it.
- **The engine** as §5: per-device real-time task, float mix, 48 kHz default with resampling,
  periods in frames.
- **Program interfaces:**
  - OSS-compatible `/dev/dsp` alongside a native API matched to the hardware;
  - real-time clients and exclusive mode for low latency.
- **Decoders** are a library task: built into the firmware, offered through the SDK, run on the
  caller's thread.
- **MIDI** is first-class: USB, serial, between programs, later in the plan.
- **Capture comes last**, after the user has a loopback cable. The pedal comes after capture, and
  AES67 after the network stack.

## 15. Open questions

- **Engine priority and core:** the engine task's priority and core, against the display, USB and
  the window manager.
- **Small DMA buffers:** fixed small DMA buffers with a variable wake count, against
  reconfiguring per period change (§5).
- **Mix format:** float or Q31 for the mix (§5); measure.
- **Volume:** decided (2026-10-08): in dB, −60 to 0, default −9 (§17).
- **Idle timeout:** before the codec is put into standby, chosen against the pops. (Step 2: 3 s to
  stop, which is silent; standby itself is not used yet.)
- **Flash writes:** decided: flash auto-suspend (§17, as built).
- **Resampler cost:** decided: precomputed rows (§17, as built).

## 16. Step 1: bring-up (design, 2026-10-08)

The user's addition: a command to control the codec, "so we can do things like set left or right
channel to the DAC". It is generic: each device publishes **controls**, and `audio` reads and sets
them, so the planned board's codec needs only its own list.

### Component `bmds_audio`

- **Portable** (host-tested):
  - `AudioControl`: a control's name, type (`bool`, `enum`, `dB`, `int`), range, step and help,
    with its value's text form.
  - The ES8311 clock plan: registers 0x02 to 0x05 for an MCLK and a rate, checked against §2's
    rules.
  - The DAC volume mapping.
  - A sine generator for `audio tone`.
- **Target:**
  - **`Es8311`** (an `AudioCodec`):
    - start: checks the chip ID, then the reset sequence (§2, §9.1 of the guide), every write read
      back;
    - clocks, volume, mute, slot select;
    - standby;
    - a register snapshot, compared with a shadow of what was written.
  - **`AudioDevice` `dsp0`:**
    - created on first use, as `Display` is;
    - owns I²S0 TX on the APLL, the codec and a kernel task.
    - **No engine yet:** in step 1 the task fills buffers from a tone or with silence. Step 2
      replaces the tone with the mixer.
  - **`audio`:** the command.

### Clocks

- **MCLK = 256 × rate** at every rate from 8 to 96 kHz, so the ES8311 runs ÷1 ×1, ratio 256.
- **Registers:**
  - 0x03 = 0x10;
  - 0x04 = 0x20 at 16 kHz and below, 0x10 above (Espressif's table: 0x04, the DAC's oversampling,
    isn't in the guide);
  - 0x05 = 0x00.
- **The guide's 10 MHz limit** on the pre-divider's output is broken by its own table (12.288 MHz
  at ÷1 ×1). Every row that multiplies keeps the divider's output under 10 MHz, so the check
  applies only when multiplying, which MCLK = 256 × rate never needs.

### DMA and the task

- **Buffers:** IDF `i2s_std`, Philips, 32-bit stereo slots, three DMA buffers of one period each
  (240 frames at 48 kHz: 5 ms).
- **The ISR:**
  - `on_sent` (in IRAM) records the finished buffer and a sequence number, and wakes the task;
  - `auto_clear_after_cb` zeroes the buffer first, so a period filled late plays silence, not
    stale audio.
- **The task:**
  - fills that buffer (it plays two periods later), then writes the cache back;
  - if the sequence count has moved two on by the time it finishes, the period was late: counted.
- **Interrupt safety:** `I2S_ISR_IRAM_SAFE`, so the interrupt keeps running while the flash is
  written. The task isn't in IRAM, so a `/boot` write can still cost a gap of silence; to be
  measured.
- **The IDF's send queue overflows** on every buffer when nothing calls `i2s_channel_write()`. So
  `on_send_q_ovf` isn't used; lateness is detected as above.

### Status: what `audio status` reports

- **Codec:** chip ID and version; state (`stopped`, `running` or `faulted`, with the failing
  register and error).
- **Clocks:**
  - the rate;
  - MCLK asked for, and MCLK as the I²S driver set it (`i2s_channel_tune_rate()` with no change);
  - the APLL's frequency (`esp_clk_tree_src_get_freq_hz`);
  - **the measured frame rate:** frames counted against `esp_timer`, with the error in ppm. This
    is the end-to-end check of the APLL against the crystal.
- **Engine:** periods, late periods, and fill time (last and worst).

### Controls (`dsp0`, ES8311)

Names and values are frozen once shipped.

| Control | Type | Register | Meaning |
|---|---|---|---|
| `dac-slot` | enum `left`, `right` | 0x09 bit 7 | The I²S slot the DAC plays |
| `dac-volume` | dB, −95.5 to +32, step 0.5 | 0x32 | DAC digital volume |
| `dac-mute` | bool | 0x31 bits 6:5 | Mute (Espressif's bits) |
| `dac-ramp` | int 0–15 | 0x37 bits 7:4 | Volume soft ramp (0: off; n: 0.25 dB per 2^(n+1) frames) |
| `dac-eq` | bool | 0x37 bit 3 (inverted) | The DAC's equalizer (bypassed by default) |
| `drc` | bool | 0x34 bit 7 | Dynamic range control |

- **Persistence:** values are kept by the driver and applied at each start (a start resets the
  codec). They aren't saved; step 2 decides which become settings.

### Commands (formats frozen once shipped)

- `audio`: one line per device: name, codec, state, rate.
- `audio status [DEV]`: the report above.
- `audio start [DEV] [RATE]`, `audio stop [DEV]`.
- `audio tone [DEV] FREQ [SECONDS] [left|right|both] [LEVEL-dBFS]`:
  - starts the device if it is stopped, and stops it afterwards if the tone started it;
  - waits until the tone has played (to the end of its fade), so `audio tone A; audio tone B`
    plays both in turn. Ctrl-C fades it out at once (the user's report, 2026-10-08: it returned
    at once, so the second tone replaced the first);
  - defaults: 2 s, both slots, −12 dBFS.
- `audio ctl [DEV]`: lists the controls and their values.
- `audio ctl [DEV] NAME VALUE`: sets one.
- `audio regs [DEV]`: every codec register, marked where it differs from what was written.
- `audio reg [DEV] REG [VALUE]`: reads or writes one register raw. Writes go into the shadow, so
  `regs` doesn't flag them.

### As built (2026-10-08)

Checked on the board:
- **Chip:** chip ID 0x8311, version 0x01. Every register read back as written, through starts,
  stops and control changes.
- **Reset values:** match the guide's defaults (0x00 = 0x1F, 0x0D = 0xFC, 0x0E = 0x6A, …).
- **Clocks:** the APLL runs at 2 × MCLK.

| Rate | MCLK set | Measured over 2 to 27 s |
|---|---|---|
| 48 kHz | 12,287,998 Hz (APLL 24,575,996) | 47,999.994 Hz (−0.1 ppm) |
| 96 kHz | 24,575,996 Hz (APLL 49,151,992) | (not timed) |
| 8 kHz | 2,047,999 Hz (APLL 6,143,998) | 7,999.996 Hz (−0.5 ppm, 2 s) |

  The APLL's coefficients put MCLK 0.16 ppm low, and the frame count agrees.
- **Engine:** no late periods in 5,441, a tone included.
  - A period of silence costs 1 to 2 µs.
  - A period of tone (240 frames, `sinf` per frame) costs 144 µs, at most 346 µs: about 3% of
    a core. The step-2 mixer replaces it.
- **Tones:** a tone started on a stopped device stops it afterwards. A tone at or above half the
  rate is refused.
- **By ear** (the user): tones, slots, `dac-slot`, volume and the other rates all work.
- **Clicks:**
  - **Stopping:** stopping the codec clicked loudly. The user stepped through the stop sequence
    by hand and found the click on powering the analog side down (0x0D = 0xFC). VMID collapses,
    and the jack's coupling capacitors pass the step on.
    - A stop now leaves the analog side up (the chip's supply is on all the time anyway). Its
      other steps (mute, DAC off, digital reset, clocks gated) are silent.
  - **Tone endings:** these still clicked faintly. The tone fades over 5 ms, but the stop came as
    soon as the fade was written, two buffers before it played.
    - A faded tone now ends, and the device stops, only once the DMA has sent the buffer that
      holds its fade.
    - A stop during a tone waits for the fade and the queued buffers (25 ms at 48 kHz, 145 ms at
      8 kHz).

## 17. Step 2: the engine (design, 2026-10-08)

Step 1's task filled buffers from one tone. Step 2 puts the engine of §5 in its place: streams
mixed in float, converted and resampled, a limiter, device volume, system sounds and the bell,
settings and the tray. No system calls yet: the kernel's own streams (tones, sounds, a test
sweep) are the clients, and step 3 puts `/dev/dsp` on the same stream class.

### Portable parts (host-tested)

- **`SampleFormat`** (its order becomes ABI in step 3): `u8`, `s8`, `s16le`, `s16be`, `s24le` (24
  bits in 32), `s24-3le`, `s32le`, `f32le`, `mu-law`, `a-law`.
  - **To float:** any format, mono or stereo, into interleaved stereo float (mono to both
    channels). µ-law and A-law through 256-entry tables made at compile time.
  - **From float:** the reverse, for the tests' round trips (and capture later). Integer formats
    round-trip exactly.
- **`Resampler`:** bandlimited interpolation (J. O. Smith's): one Kaiser-windowed sinc table,
  made at compile time into flash (`constexpr`), sampled finely enough that interpolating
  linearly between its points costs less than the stopband allows.
  - Any pair of rates. The position is kept exactly, as a whole input frame and a fraction in
    units of 1/out, so nothing drifts over hours. (AES67 later steers a ratio this way too.)
  - Downsampling stretches the kernel so its cutoff follows the output's Nyquist frequency.
  - A stream at the device's rate skips it.
  - Its input history is the stream's (allocated at open). The engine asks how many input frames
    the next period needs, converts that many in, and the resampler adds its output to the mix
    with the stream's gain.
  - Taps and table density are chosen by measurement: host tests measure passband, imaging and
    aliasing of sines through 8, 11.025, 22.05, 44.1 and 96 kHz to 48 kHz and back, by a
    least-squares fit of the sine and the residual's power (THD+N).
- **`AudioLimiter`:** transparent below full scale. A frame whose peak passes full scale sets the
  gain to bring it to full scale at once (no overshoot); the gain then recovers over ~50 ms.
  Counts the frames it touched, for `audio status`.
- **Output:** float stereo to the DMA's 32-bit slots, clamped. **A mono codec gets (L + R) / 2 in
  both slots**, so a stereo source isn't half lost on the ES8311 (`dac-slot` still picks the slot,
  but both now carry the same mix).
- **`SineTone`:** float output by a rotating phasor (renormalized each period) instead of `sinf`
  per frame.
- **`SystemSound`:** the sounds as a table of notes (frequency, length, level) with 2 ms attack
  and a fade at the end. Numbered, and the numbers become ABI in step 3: 0 bell, 1 click, 2
  error, 3 notify.
- **Volume:** in dB (the user's, 2026-10-08: a first cut in percent, amplitude = (p/100)³, gave
  way to dB as the tray shows it).

### Streams (kernel)

- **`AudioStream`:** what the engine mixes. Two kinds:
  - **PCM:** a lock-free ring (`ByteRing`, PSRAM) in the stream's format, rate and channels; the
    engine converts and resamples from it. A writer blocks while the ring is full and is woken
    by the engine. The ring must reach its start threshold before it plays; an empty ring once
    playing is an underrun: counted, silence mixed.
  - **Generators:** tones and system sounds, which make float at the device's rate in the engine.
- **Attaching:** a device has `MaxStreams` (8) slots. Attaching takes the device's lock, and
  starts the device if it is stopped. The engine reads the slots without a lock.
  - **Detaching:** marks the stream; the engine takes it out at its next period and releases its
    semaphore. A stopped device takes it out at once.
  - **Generators that end:** they fade themselves out. The engine takes them out once the DMA has
    sent the buffer holding their fade, as step 1's tone did, and their waiters are told.
- **Gain:** per stream, applied in the mix.

### The engine

Each period, on the device's task:
1. clear the float mix (internal RAM, `MaxPeriodFrames` × 2);
2. each attached stream adds its frames (converted, resampled, with its gain);
3. the limiter;
4. to the DMA buffer's slots (mono-mixed for a mono codec); write the cache back.

- **Idle:** with no streams for **3 s**, the device stops (silent since step 1). The first stream
  starts it again. `audio start` holds it running until `audio stop`.
- **Control work on the task:** settings changes and the idle stop happen on the device's task
  between periods. It never waits for the device's lock: it tries it, and tries again a period
  later. A volume change is one I²C write (~0.3 ms) inside the period's slack of about two
  periods. Whether that stays true at 1 ms periods is for step 5.

### Device volume and mute

- **The codec's DAC volume** with its soft ramp (`AudioCodec::setVolume()`), so a change costs no
  CPU and doesn't click.
- **`dac-ramp`** now defaults to **3**: 0.25 dB per 16 frames, or 60 dB in 80 ms at 48 kHz.
- **Mute** sets the DAC volume to its floor (−95.5 dB), which the ramp fades to. `dac-mute` (the
  instant mute bit) stays a control of its own.
- `audio ctl dac-volume` and the setting write the same register: the last one wins, until the
  next start applies the setting again.

### Settings (sysconf, frozen once shipped)

The table in §6.4. Decided here:
- `audio/dsp0/volume`: int dB, −60 to 0, default **−9** (the user: "fine; it gets saved anyway").
  Mute is `audio/dsp0/mute`, which the slider's bottom notch sets.
- `audio/dsp0/rate`: 8000–96000, checked against the clock plan.
- `audio/dsp0/period`: 48–480 frames. 480 is the most the I²S driver takes in one DMA buffer of
  4,092 bytes; 48 is 1 ms at 48 kHz. Below that waits for step 5.
- `audio/default`: `dsp0`.
- `audio/bell`: `sound` or `off`.
- `audio/feedback`: whether the click, error and notify sounds play.

Applied: the device watches `audio/` (`SysConf::Watcher`). Volume and mute apply at once. A new
rate or period restarts a running device, a short gap; a stopped one uses it at its next start.

### System sounds and the bell

- **`AudioDevice::playSound(n)`:** one generator per sound, so a sound already playing isn't
  started again: a `cat` of a binary rings once, not hundreds of times.
- **`SystemSounds::play(n)`:** on the `audio/default` device, if `audio/bell` (the bell) or
  `audio/feedback` (the others) allows it. The call becomes a system call in step 3.
- **The bell:** `TerminalScreen` counts BELs (as it counts title changes). The terminal app rings
  when the count moves. The serial console passes BEL on to the host's terminal, as before.

### The tray control

- A panel item **`volume`**, added to `panel/items`' default, using only what any program can:
  the settings.
- Revised with the user (2026-10-08), built as toolkit features (`gui.md` §4s):
  - **Icon:** a speaker; muted, a red circle and slash over it.
  - **Tooltip:** the volume in dBFS.
  - **Click:** a slider from 0 dBFS down to −60 dBFS, its bottom notch "Mute", and a Mute
    button; unmuting returns to the level.
  - **Wheel:** 1 dB a notch.
- It follows `audio/dsp0/...` (watched), so `sysconf set` from a shell moves it too, and it saves
  them 2 s after the last change.
- **Planned (the user, 2026-10-09): a context menu** on a right click (and the Menu key, as the
  panel's other items):
  - **Mute:** checked while muted; toggles `audio/dsp0/mute`, as the slider's Mute button does.
  - **Mixer…:** opens the mixer window (below). Which application that is comes from a setting
    (`panel/volume/mixer`, a Desktop Entry ID, `mixer.desktop` by default), so the panel names no
    application (`builtin-apps-not-special`).
- **Planned (the user, 2026-10-09): the control becomes a `TrayIcon`** on the toolkit's new
  system tray API (`mediaplayer.md` §6e), still in the panel's process, so the tray treats it as
  any program's icon; the context menu above is its `TrayIcon` menu.
- **Planned (2026-10-09): the mixer window,** a built-in application, `mixer`, with a launcher
  entry: per-application levels, which the tray's one slider can't give (a MIDI file quieter than
  an MP3 beside it, a program too loud).
  - **A row for the device:** its volume and mute (the tray's settings).
  - **A row per stream playing:** the program's name (and the stream's label), a level slider
    (the stream's gain, `BMDS_AUDIO_GAIN`, −96 dB to 0), mute, and a meter of its level.
  - **System sounds:** a row for the bell and feedback sounds (a gain they don't have yet).
  - **What it needs:** a way for one program to list every stream on a device (whose, its label,
    its gain) and set another's gain; `audio status` lists streams, but only in the kernel. A
    small interface (perhaps on the mixer files, `/dev/mixer`), designed when the window is.
  - **The MIDI synth** (the user, 2026-10-09): a row for `synth/gain` (−40 to +12 dB), every
    synth's level, also offered with the synth's other settings (`synth/font`,
    `synth/keep-fonts`, e.g. in the media player's MIDI view). Today the gain is read when a synth
    opens; for a slider to be heard as it moves, running synths will follow the setting (watched,
    applied between periods, ramped against a click).
  - **To decide then:** whether a program's level is remembered by its name between runs (as
    PulseAudio's stream restore does), and where the window's settings live.
  - **When:** after the media player (`mediaplayer.md`), whose own volume is its stream's gain.

### Commands (appended)

- **`audio sound [DEV] NAME`:** plays a system sound (`bell`, `click`, `error`, `notify`),
  whatever the settings say.
- **`audio sweep [DEV] [RATE] [FORMAT] [SECONDS]`:** a logarithmic sweep, 20 Hz to 0.45 × RATE,
  at −12 dBFS, written by the command into a PCM stream of that rate and format. It checks
  conversion and resampling by ear: a resampler that aliases plays tones falling as the sweep
  rises. It also tests the blocking writer that step 3's `/dev/dsp` uses.
- **`audio tone`** is a generator stream now:
  - tones started together mix;
  - an idle device stops 3 s after the last tone, not at once.
- **`audio status`** adds:
  - the load: the mix's average time a period, as a share of a core;
  - volume and mute;
  - limiter frames;
  - one line per stream (kind, format, rate, channels, fill, underruns).

### As built (2026-10-08)

Measured on the board, and by the host tests (`tests/host/audio.cpp`):
- **Resampler** (16 zero crossings a side, Kaiser β = 8, cutoff 0.90 of the lower Nyquist
  frequency, 256 table entries a crossing; host, a sine at −6 dBFS):
  - **Passband:** flat to 0.75 of the lower Nyquist frequency (−0.006 dB), −1.8 dB at 0.85.
  - **THD+N:** −83 to −99 dB from 8, 11.025, 16, 22.05, 32 and 44.1 kHz to 48 kHz.
  - **Aliasing:** going down, −83 dB or better from 1.08 × Nyquist up. Just above Nyquist it is
    only −40 dB (24.5 kHz from 96 kHz aliases to 23.5 kHz); at an 8 kHz device rate that is
    audible (4.1 kHz → 3.9 kHz).
- **Engine load** (average mixing time a 5 ms period, one sweep stream, `audio status`'s `Load`):

| Stream | Interpolated taps (first cut) | Precomputed rows |
|---|---|---|
| A tone, or 48 kHz PCM (no resampling) | 72 to 80 µs (1.5 %) | the same |
| 44.1 kHz PCM | 389 µs (7.7 %) | 280 µs (5.6 %) |
| 22.05 kHz PCM | 376 µs (7.5 %) | 270 µs (5.4 %) |
| 8 kHz PCM | 374 µs (7.4 %) | 258 µs (5.1 %) |
| 11.025 kHz PCM (640 phases: still interpolated) | 376 µs | 373 µs (7.4 %) |
| 96 kHz PCM (going down: twice the taps) | 1,310 µs (26 %) | 452 µs (9.0 %) |

  - **Precomputed rows** (the user's go-ahead, 2026-10-08): a rational ratio has out / gcd(in,
    out) phases. Each one's coefficients are worked out at `configure()` when they fit in 64 KB
    (`Resampler::MaxRowFloats`, the stream's memory space): 160 rows for 44.1 kHz, 3 for 8, 16
    and 32 kHz, 1 for 96 kHz. An output then reads one row, with no interpolation per tap.
  - The inner loop is ~10 instructions a tap, with fused multiply-adds. Moving the table or the
    history to internal RAM changed nothing (measured). PIE has no float lanes; a fixed-point
    PIE path is what is left, and isn't planned.
- **Lateness:** no late periods with tones, sounds, sweeps at every rate and format, and settings
  changing while playing.
  - A restart by the engine's own task (a new rate or period) leaves a few periods unfilled
    while the codec starts. They play silence, and aren't counted.
- **Flash writes stalled the engine,** until flash auto-suspend (the user's choice,
  2026-10-08):
  - **Before:** 256 KB written to `/boot` during a sweep gave 268 late periods (1.3 s of
    silence); one fill stalled 48 ms. With the cache off while the flash is written, the
    interrupt (IRAM) ran, but the task (flash code, PSRAM rings) didn't.
  - **Now:** `CONFIG_SPI_FLASH_AUTO_SUSPEND`, so the caches stay on and an erase or a write
    suspends when the cache needs the flash. The same write: 0 late periods, 0 underruns.
  - **Integrity:** 512 KB of random data, copied to `/boot` twice during a sweep, read back
    identical after a reboot.
  - **The chip:** IDF allows suspend for Winbond's 0xEF4017 only. The board's W25Q128JV
    (0xEF4018, read with esptool) has the same suspend and resume commands and SUS bit, so
    the board supplies IDF's Winbond driver with that check widened
    (`components/bmds_board/boards/olimex_esp32p4_pc/flashchips.c`, through
    `CONFIG_SPI_FLASH_OVERRIDE_CHIP_DRIVER_LIST`). The boot log says "detected chip: winbond",
    "Flash suspend feature is enabled".
  - **Caveat:** IDF's documentation lists neither the P4 nor this chip for the feature (its code
    supports the P4). Recheck `flashchips.c` against IDF's Winbond driver when IDF is updated.
  - **Reversed (2026-10-14, the user's choice):** under load, a cache read during a suspended
    erase or write faulted the reading core (devplan/update.md §16), in four runs of four; with
    auto-suspend off, none. It is off again, and `flashchips.c` is gone: flash writes pause the
    engine again (the glitch is accepted). A playout reserve in internal RAM would cover them.
- **Settings:** volume, mute, rate and period apply while playing.
  - 70 % → 0xAC (−9.5 dB), 50 % → 0x9A, mute → 0x00, each read back (before the setting was dB).
  - A new rate or period restarts the device, and streams follow at the new rate.
  - 12,345 Hz is a valid rate: the ES8311 takes any rate at MCLK = 256 × rate.
- **Idle:** the device stops 3 s after its last stream.
- **Sounds:** a bell asked for three times at once plays once.
- **Size:**
  - `bmds_audio`: 2,740 bytes of BSS (the device, its tone and sound streams, the watcher),
    102 bytes of IRAM (the interrupt), 43 KB of flash (20 KB of rodata, 16.4 KB of it the sinc
    table).
  - At the first start: the mix and scratch buffers, 7,680 bytes of internal RAM, and the
    task's 4 KB stack.
- **Icons:** Flat Color has one speaker and no muted one. `icons` aliases the four
  `audio-volume-*` names to it; `icons-glyphs` has `volume-1/2/3` and `volume-mute`. The tray
  item asks for `audio-volume-high`, else `speaker`, and draws its own red circle and slash when
  muted.
- **The tray, on the board** (driven with `win pointer`, seen in screenshots):
  - **Tooltip:** "Volume: -9 dBFS" after a rest.
  - **Click:** the slider opened under the item, the item sunk.
  - **Wheel** over the popup: three notches took −9 to −6.
  - **Drag** to the bottom: muted, the red circle and slash drawn, the level kept.
  - **Closing:** a press outside closed the popup; the middle button unmuted.
  - **Mute button:** muted with the level kept (−13), pressed in; again, back to −13.
  - **Saving:** written to `/boot` 2 s after the last change.

## 18. Step 3: the ABI (design, 2026-10-08)

Programs get the engine: an audio fd per open of `/dev/dsp*`, native calls on it, OSS's ioctls
translated in the SDK, a system sound call, `play` for WAV files and an SDK example. Playback
only; capture is step 9.

### Device files

- **`/dev/dsp0`** for the first device (`/dev/dsp1`… as more appear: no singletons), and
  **`/dev/dsp`**, which opens the device `audio/default` names at the moment of the open.
- **`/dev/audio`:** the same, but opening at OSS's 8 kHz µ-law mono.
- **`/dev/mixer0`, `/dev/mixer`:** for OSS's mixer ioctls only. Reading or writing one fails.
- **Opening for writing** plays. Opening for reading (capture) fails with `ENOTSUP` until step 9.
- Through `Vfs::addDeviceFile()`, each device adding its own at init. Its limit (4, two taken by
  the clipboard) rises to 12. Like `/dev/clip0`, they list as files (`-rw-`).

### The stream behind an fd

- **Each open is a `PcmStream`,** mixed with every other open and the system's sounds. A device
  takes up to 6; one more fails with `EBUSY`. Its slots grow from 8 to 16, for its 4 tones, 4
  sounds, 6 programs and the `audio` command's sweep.
- **Opening** sets OSS's defaults: 8 kHz, `u8`, mono (OSS programs rely on them). Native programs
  configure before writing.
- **The ring** is allocated in PSRAM at the open (OSS's default is 1 KB) and again at each
  configure; the stream is attached to the device at the first write.
- **Writing blocks** until all of it is in the ring, and is interrupted by a signal.
  - **O_NONBLOCK:** the SDK's gate already polls first. For an audio fd it also cuts the write
    to the room in the ring, so a non-blocking write takes what fits, as OSS's does.
  - **Configuring after writing** plays what is queued first, so no audio is lost.
- **`poll()`:** writable when `wake_frames` fit (default: one device period at the stream's
  rate).
- **Closing** (the user's choice, 2026-10-08, as Linux's OSS): the last close waits until what
  is queued has played (at most the ring's length and a second), then frees the stream. A
  program that exits with the fd open plays it out the same way (its exit closes it, on its own
  thread). A signal ends the wait and drops the rest, so a killed program stops at once; so does
  a paused stream.

### Native calls (appended slots 67–70; three calls and the sound, the user's choice)

| Slot | Call |
|---|---|
| 67 | `int32_t audio_config(int32_t fd, const bmds_audio_config_t *set, bmds_audio_config_t *got)` |
| 68 | `int32_t audio_status(int32_t fd, bmds_audio_status_t *status)` |
| 69 | `int32_t audio_control(int32_t fd, uint32_t op, int32_t value)` |
| 70 | `int32_t sound_play(uint32_t sound)` |

- **`audio_config`:** sets (if `set` isn't NULL), then reads back what was chosen (if `got`
  isn't NULL). `bmds_audio_config_t`:
  - `size`;
  - `format`: `BMDS_AUDIO_U8` = 0, `S8`, `S16LE`, `S16BE`, `S24LE`, `S24_3LE`, `S32LE`, `F32LE`,
    `MULAW`, `ALAW` = 9 (`SampleFormat`'s order, now frozen, checked in both places);
  - `channels`: 1 or 2 (more later, downmixed);
  - `rate`: 4,000 to 192,000 Hz, any integer;
  - `ring_frames`: 0 for the default (100 ms); rounded up (the ring is a power of two in bytes);
  - `start_frames`: plays once this many are queued (0: half the ring);
  - `wake_frames`: `poll()`'s writable mark (0: one device period);
  - `flags`: none yet (unknown bits fail).
- **`audio_status`:** everything a player or an OSS ioctl asks, in one copy.
  `bmds_audio_status_t`:
  - `size`, `state` (`IDLE`, `WAITING` for the threshold, `PLAYING`, `PAUSED`, `DRAINING`,
    `MIXER` for a mixer fd);
  - the device: `device` (its number), `device_rate`, `period_frames`, `formats` (a bit per
    format), `min_rate`, `max_rate`, `max_channels`;
  - the stream: `written_frames`, `played_frames` (64-bit), `timestamp_ns` (monotonic, when
    `played_frames` was counted), `queued_frames`, `delay_frames` (queued, plus the DMA buffers
    and the resampler's delay, at the stream's rate: for A/V sync), `ring_frames`, `underruns`,
    `gain_cdb`;
  - the device's counters: `late_periods`, `limited_frames`.
- **`audio_control`** ops: `START` (play before the threshold), `PAUSE`, `RESUME`, `DRAIN`
  (blocks until played; `EINTR` leaves it playing), `DROP`, `GAIN` (`value` in centi-dB, −9600
  to 0; −9600 is silent).
- **`sound_play`:** `BMDS_SOUND_BELL` 0, `CLICK` 1, `ERROR` 2, `NOTIFY` 3 (§17's numbers), on the
  default device, subject to `audio/bell` and `audio/feedback` as the kernel's own calls are.
- **On another fd** the audio calls fail with `ENOTTY`, as ioctls do.
- **Device volume** isn't a call: it is the `audio/dspN/volume` and `mute` settings, which
  programs already have (`bmds_sysconf_*`).

### OSS in the SDK

- **`sdk/crt/oss.c`:** `linux.c`'s `ioctl()` passes the `SNDCTL_DSP_*` and `SOUND_MIXER_*`
  requests to it. It uses only the calls above and sysconf; the kernel knows nothing of OSS.
- **`<sys/soundcard.h>`:** the SDK supplies it (musl has none), written for BMDS with Linux's
  numbers, which Linux froze.
- **Formats:** Linux's set: `AFMT_MU_LAW`, `A_LAW`, `U8`, `S16_LE`, `S16_BE`, `S8`. OSS 4's
  24-bit, 32-bit and float numbers aren't in Linux's header; they wait until checked against
  OSS 4's.

| Request | Does |
|---|---|
| `SPEED`, `SETFMT`, `CHANNELS`, `STEREO` | `audio_config`, returning what was chosen (`AFMT_QUERY` reads) |
| `SETFRAGMENT` (`0xMMMMSSSS`) | ring = M × 2^S bytes, wake = 2^S bytes |
| `GETBLKSIZE` | the wake mark in bytes |
| `GETOSPACE` | fragments free, fragments in all, fragment size, bytes free |
| `GETODELAY`, `GETOPTR` | `delay_frames`; `played_frames` in bytes |
| `SYNC`, `RESET`, `POST` | `DRAIN`, `DROP`, `START` |
| `GETTRIGGER`, `SETTRIGGER` | `PCM_ENABLE_OUTPUT` is `RESUME` or `PAUSE` |
| `NONBLOCK` | the fd's O_NONBLOCK |
| `GETFMTS`, `GETCAPS` | the formats above; `DSP_CAP_TRIGGER` |
| `SOUND_MIXER_READ/WRITE_VOLUME` (and `PCM`) | `audio/dspN/volume` and `mute` |
| `SOUND_MIXER_READ_DEVMASK`, `STEREODEVS`, `RECMASK`, `CAPS`, `SOUND_MIXER_INFO` | `VOLUME` and `PCM`, no recording |

- **Mixer percent:** OSS's 0–100 per side, linear in dB: 100 is 0 dB, 1 is −59.4 dB, 0 is mute.
  A write sets both sides to the louder one (the device has one volume). It changes the setting
  for this boot, not the saved one, as `sysconf set` would.
- **Anything else** fails with `EINVAL`.

### WAV and `play`

- **`WavReader`** (portable, host-tested):
  - RIFF/WAVE; chunks walked with their odd-length padding, unknown ones skipped;
  - `fmt `: PCM (1) at 8, 16, 24 and 32 bits, IEEE float (3) at 32, A-law (6), µ-law (7), and
    `WAVE_FORMAT_EXTENSIBLE` naming one of those;
  - 1 or 2 channels (more later, downmixed);
  - `data`: a size of 0 or 0xFFFFFFFF (streamed files) means to the end;
  - malformed input is an error, never a crash: fuzzed under ASan/UBSan.
- **`play [-d DEVICE] FILE...`:** a built-in command (the user's choice), so it works without a card:
  - prints `FILE: 44100 Hz, s16le, stereo, 3:21.4` per file, then plays it;
  - goes through `/dev/dsp` and the same calls the system calls make;
  - Ctrl+C drops what is queued and stops; exit status 0, or 1 if a file couldn't be played.
  - Step 4 adds MP3, Ogg and FLAC to the same command.

### The SDK example

- **`tone [-n] [FREQ] [SECONDS] [RATE]`:** a sine, through OSS (`open("/dev/dsp")`, `SETFMT`,
  `CHANNELS`, `SPEED`, `write`), or with `-n` through the native calls.
- **`progtest`** gains the board tests: configure and read back, status, every control, `ENOTTY`
  on a file, `EBUSY` past 6 streams, non-blocking writes.

### In the kernel

- **`AudioFile`** (`bmds_audio`): the `Stream` behind an fd, holding one of its device's pooled
  `PcmStream`s.
- **`Stream::audioFile()`**, null by default, finds it from a handle (as `isTerminal()` finds
  consoles: no RTTI).
- **`Process::audioConfig()`, `audioStatus()`, `audioControl()`, `soundPlay()`**; `bmds_loader`
  requires `bmds_audio`, and `bmds_audio` requires `bmds_fs`.
- **`PcmStream` gains:** pause and resume, start now, a written count, the wake mark, and a
  hand-back to the pool when it is over after its fd closed.

### Tests

- **Host:**
  - the WAV reader (every format, odd chunks, streamed sizes, truncation, fuzzing);
  - `oss.c` against a fake system call table;
  - the ABI lock: slots 67–70, both structs' sizes and offsets, every constant.
- **Board:** `progtest`; `tone` both ways; `play` with WAVs at each rate and format; six streams
  at once; a close playing out; a program killed mid-play; counters at zero throughout.
- **By ear:** WAVs the user knows; no pops at start, pause, drop or close.

### ABI

- Slots 67–70; `bmds_audio_config_t`, `bmds_audio_status_t` and their constants in `sys.h`.
- `<sys/soundcard.h>` (Linux's numbers).
- Device files: `/dev/dsp`, `/dev/dspN`, `/dev/audio`, `/dev/mixer`, `/dev/mixerN`.
- The `play` command's format and its output line.

### As built (2026-10-08)

- **Where it lives:**
  - `AudioFile` (`bmds_audio`, allocated in PSRAM per open) is the `Stream` behind each fd.
  - The four slots are in `bmds_loader/src/audiocalls.cpp`, which turns the ABI's structs into
    `AudioFile`'s calls and static-asserts that the ABI's formats, states and sounds are the
    kernel's numbers.
  - `Process::handle()` gives an fd's handle to such calls.
- **Waiting without the lock:** a write takes the file's lock only to push what fits, and waits
  for room outside it, so `audio_status` and `DROP` go on meanwhile (`DROP` wakes the writer).
  A drain doesn't hold it either.
- **The OSS fix found on the board:** `oss.c` set the format, channels and rate by reading the
  configuration back and changing one field, so the 1 KB ring of the open's 8 kHz `u8` stuck
  (six tones each had 1,024 frames). Now it asks for the kernel's sizes afresh each time, or
  for `SETFRAGMENT`'s, which it keeps per fd in bytes and sizes again in the new format's
  frames.
- **Ctrl+C in `play`, found by the user:** a write interrupted after taking part of its data
  returned the count without the error, so `play` went on to the end (the first test had hit a
  drain). The stream's writes now return the count with `Interrupted`, as `Stream` says; a
  program's `write()` still gets the count.
- **Non-blocking:** the SDK's write gate asks an `O_NONBLOCK` fd for its room
  (`audio_status`), which fails at once on any fd that isn't audio.
- **Board checks:**
  - **`progtest audio`** passes. It covers:
    - the open's defaults;
    - configure and read back (ring 4,800 → 8,192 frames, start 4,096);
    - every bad argument (`EINVAL`), `ENOTTY` and `EBADF`;
    - the waiting, playing, paused, draining and idle states, with counts and timestamps;
    - non-blocking writes (8,192 frames taken, then `EAGAIN`), with `poll` agreeing;
    - `EBUSY` on the seventh open;
    - OSS's format, channels, rate, fragments, space, delay and sync, and the mixer's reads;
    - a close waiting 109 ms for a 93 ms ring.
  - **`progtest audioexit`:** 500 ms queued, then exit: it took 0.60 s.
  - **`tone`:** `-n 440 1 44100` played 44,100 frames, 0 underruns, 0 late; OSS at 22,050 Hz
    the same.
  - **`play`:**
    - WAVs of `s16le` 44.1 kHz, `u8` 8 kHz mono, `s24-3le` 48 kHz, `f32le` extensible
      96 kHz and µ-law 8 kHz played one after another, 0 late.
    - A text file is "not a WAV file"; a missing file, a missing device and no arguments each
      give their message; exit status 1.
    - Ctrl+C stops at once (130), no stream left.
  - **A killed program:** `tone -n 440 5`, stopped after 1 s, stopped sounding then; no stream
    left.
  - **Six programs at once:** tones at 44.1, 22.05, 48, 32, 11.025 and 48 kHz:
    - 25.5 % of a core on average while mixing; the longest fill 3.5 ms of a 5 ms period;
    - 0 underruns, 0 late; the limiter took 510 frames of their sum.
- **Host:**
  - the WAV reader: every format plain and extensible, streamed sizes, what it refuses, 20,000
    mangled headers;
  - plus 2,000,000 more under ASan and UBSan, built on their own for the reader, with nothing
    reported;
  - `oss.c` against a fake system call table (6 cases, 97 checks);
  - the ABI lock: slots 67–70, both structs' sizes and offsets, every constant.
- **Size:**
  - `bmds_audio` 50 KB of flash (7 KB more: the file, `play`, the WAV reader) and 2,772 bytes of
    BSS (32 more: the 8 more slots);
  - `/dev`'s table 128 bytes more;
  - per open: the `AudioFile` and its ring in PSRAM.

## 19. Step 4: decoders (design, 2026-10-08)

MP3, Ogg Vorbis and FLAC in the firmware behind one format-blind interface (§7). A program
gets them through the SDK, `play` plays them, and the file browser's Open starts `play`.

### Measured (2026-10-08)

- **How:** each candidate compiled for the P4 (`riscv32-esp-elf-gcc` 15.2, the firmware's
  `-march`) and linked into an SDK program that decodes a whole file from memory on the board.
  - The input: the first 30 s of a 44.1 kHz stereo WAV, encoded by ffmpeg as MP3 at 192 kb/s
    (LAME), Ogg Vorbis at `-q 5`, and FLAC at its default level.
  - Code is what linking added over the same program without a decoder: `-Os`, with the libm
    functions each one pulls in.

  | Library (licence) | Version | Code | Memory per decoder | Stack | 30 s decoded in (`-O2` / `-Os`) | Core (`-O2`) |
  | --- | --- | --- | --- | --- | --- | --- |
  | minimp3 (CC0) | master, fetched 2026-10-08 | 18.4 KB | 6,668 B + 16.2 KB scratch | 17,328 B | 1.585 / 1.919 s | 5.3 % |
  | stb_vorbis (PD or MIT) | 1.22 | 50.6 KB | 195,552 B (this file) | 2,560 B + temp | 1.958 / 2.260 s | 6.5 % |
  | dr_flac (PD or MIT-0) | master (0.13.4), fetched 2026-10-08 | 40.9 KB | 41,264 B (peak) | 4,592 B | 1.140 / 1.339 s | 3.8 % |

- **Notes:**
  - dr_mp3 is minimp3 reworked, at 26.7 KB of object code against minimp3's 18.0 KB; nothing
    gained.
  - dr_flac without Ogg-wrapped FLAC is 14 KB smaller (object code); Ogg FLAC is rare.
  - Vorbis's memory is mostly its codebooks, so it varies with the file; `stb_vorbis_get_info()`
    tells it after the headers.
  - stb_vorbis has 1 KB of BSS (a CRC table built at the first open).
  - **The stack decides one thing:** minimp3 keeps a 16.2 KB scratch area on the stack of
    `mp3dec_decode_frame()`; a program's default stack is 32 KB. Moving it into PSRAM (static, in
    a test build) took 1.578 s against 1.584 s, so nothing is lost by keeping it in the decoder's
    allocation instead.
- **Flash:** the firmware image is 1.08 MB of a 4 MB partition. The three are 110 KB at `-Os`
  linked into a program; built at `-O2` in the firmware, they are measured again there.

### The choice

- **minimp3, stb_vorbis and dr_flac,** each vendored in `thirdparty/` with a `README.md` as
  FatFs's (where from, version, sha256, the BMDS patches in order):
  - **minimp3:** one patch: the scratch area comes from the decoder's own allocation, not the
    stack.
  - **stb_vorbis:** `STB_VORBIS_NO_STDIO`, `STB_VORBIS_NO_PUSHDATA_API`. A patch for reading
    through a callback in place of `FILE *`, which is all its pull API knows besides memory. Its
    memory comes from one PSRAM buffer per decoder (its own `stb_vorbis_alloc`), so it calls
    neither `malloc()` nor `alloca()`: no patch for those (as built: the buffer starts at
    128 KB and doubles until the file's setup fits, to 4 MB).
  - **dr_flac:** `DR_FLAC_NO_STDIO`, `DR_FLAC_NO_OGG`, `DR_FLAC_NO_SIMD`; its read, seek and
    allocation callbacks already fit. CRCs are checked: a damaged frame is passed over, not
    played as noise.
  - Patches for what the tests and the fuzzer found are listed in the libraries' `README.md`
    (as built, below).
- **Built at `-O2`** (as the PNG decoder is), in PSRAM-backed memory, with `-Wshadow` and the
  warnings the libraries trip off for their files only, as littlefs's.
- **Not now:**
  - Opus (libopus is far larger; measured when wanted);
  - AAC and M4A (not looked at yet);
  - Ogg FLAC.

### The kernel: `Decoder`

- **One interface** (`bmds_audio`, portable and host-tested):
  - `open(source)`: reads the headers and fills `Info`; fails with `Invalid` (not this
    format) or `NotSupported` (this format, in a form not played);
  - `info()`: the codec, rate, channels, the length in frames (or unknown), the bitrate, the
    source's sample size;
  - `tag(index)`: a key and a value, UTF-8;
  - `decode(frames)`: interleaved samples in the format asked;
  - `seek(frame)`: to an exact frame.
- **A source** is a read-at callback with a size, as `WavFile::parse` takes, so the decoders
  never see a `Stream` and the host tests feed them memory.
- **Four implementations:**
  - `WavDecoder` on `WavFile` (it converts nothing: its format is the file's);
  - `Mp3Decoder` on minimp3;
  - `VorbisDecoder` on stb_vorbis;
  - `FlacDecoder` on dr_flac.
- **Found by content:** the first bytes, as `file_type()` reads them (`RIFF`/`WAVE`, `OggS`
  with a Vorbis header, `fLaC`, `ID3`), or two MPEG audio headers in a row. Ogg holding Opus or
  FLAC is `NotSupported`.
- **MP3 specifics:**
  - ID3v2 skipped and read for tags (text frames in all four encodings to UTF-8); ID3v1 at the
    end;
  - the length from the Xing or Info frame, or VBRI; failing both, from the size and a constant
    bitrate, marked estimated;
  - gapless: LAME's encoder delay and padding from the Info frame trimmed;
  - an exact seek from an index of frame offsets, built as frames are passed (4 bytes a frame,
    about 150 bytes a second);
  - free-format and MPEG 2.5 as minimp3 plays them.
- **Tags:** ID3 frames as `TITLE`, `ARTIST`, `ALBUM`, `TRACKNUMBER`, `DATE` (the Vorbis
  comment names); Vorbis and FLAC comments as they are. Pictures are skipped.

### Programs: a decoder is an fd (slots 71–73, appended)

- **`audio_decode(int32_t fd, const bmds_decode_config_t *config)`** returns a new fd that reads
  as PCM:
  - **The source:** `fd`, a readable, seekable file (it is duplicated, so the caller may close
    its own); or, with `fd` −1, `config`'s `data` and `length`, a buffer the caller keeps until
    the close.
  - **The format** read: `BMDS_AUDIO_S16LE`, `BMDS_AUDIO_S32LE` or `BMDS_AUDIO_F32LE`, or
    `BMDS_DECODE_NATIVE` for the decoder's own (float for MP3 and Vorbis, the file's for WAV, 16-
    or 32-bit for FLAC by its sample size). Channels and rate are the file's: the engine
    converts.
  - **Errors:** `-BMDS_EINVAL` (not a format known), `-BMDS_ENOTSUP` (a form not played),
    `-BMDS_ENOMEM`, `-BMDS_EBADF`.
- **The new fd:**
  - `read()` decodes on the caller's thread: whole frames, as many as fit;
  - `lseek()` in bytes of that PCM (frame-aligned) seeks exactly;
  - `fstat()`'s size is the PCM's length when it is known;
  - `close()` frees everything; an exit closes it as any fd.
  So copying a decoded fd to `/dev/dsp` is the whole of a player.
- **`audio_decode_info(int32_t fd, bmds_decode_info_t *info)`:** the codec (`BMDS_CODEC_WAV`,
  `MP3`, `VORBIS`, `FLAC`), its name, the rate, channels, the format read, the length in frames
  (`UINT64_MAX` unknown) and whether it is estimated, the bitrate, the source's bits, and the
  number of tags.
- **`audio_decode_tag(int32_t fd, uint32_t index, char *key, uint32_t key_size, char *value,
  uint32_t value_size)`:** a tag, UTF-8, cut at a character's end; `-BMDS_ENOENT` past the
  last.
- **Who pays (§7):** the decoder's memory is PSRAM from the kernel, freed at the close; its time
  is the reading thread's. Nothing runs between reads.
- **A crash in a decoder** is a crash of the firmware, as a program's crash is today; fuzzing is
  what stands against it (below).

### `play`

- **Every format** through `Decoder` (WAV moves onto it): the same line for each file, the
  format field naming the codec (`mp3`, `vorbis`, `flac`, or the WAV's sample format as now).
  New after it, appended: a line of the title and artist when the file has them.
- **The format read** is the native one, so nothing is quantized twice.
- **Errors:** "not a sound file this plays" and "a damaged file" (with the frame's time) beside
  today's messages; exit statuses unchanged.

### The file browser's Open

- `boot/applications/play.desktop` (`Exec=play %f`, `Terminal=true`, `NoDisplay=true`) and
  `audio/*=play.desktop` in `boot/config/mimeapps.list`: a double click plays the file in a
  terminal, where Ctrl+C stops it.
- `file_type()` gains MP3 without ID3 (two MPEG audio headers in a row), appended to its content
  rules.

### The SDK

- `sys.h`: the three calls, the structs (`size` first), `BMDS_CODEC_*`, `BMDS_DECODE_NATIVE`.
- **`player` example:** `player FILE`, the decoded fd copied to `/dev/dsp` after
  `audio_config` from `audio_decode_info`, with the title shown, in about 60 lines.
- **`progtest decode`:** every call's errors; formats; an exact seek; a buffer source; reads
  after the source's fd is closed.

### Tests

- **Host, known answers:** short fixture files in `tests/host/audio/` (a second of tones,
  made once by ffmpeg and checked in, a few KB each): each decoded, its length, its tags, and a
  seek's first samples equal to a straight read's. Peak error against the tone within what
  each codec's quality allows.
- **Host, damage:** truncated files at every header byte, wrong lengths, bad CRCs, an Ogg with
  Opus; each refused or played without a fault.
- **Fuzzing:** a libFuzzer target for the decoders (clang, ASan and UBSan; the host has them) on
  seeds of each format in its forms, run for hours before shipping (as built: about 85 inputs a
  second on three cores, so millions, not tens of millions); the findings kept as regression
  files and fixed as patches in `thirdparty/`.
- **Board:** each format played by `play` while files are copied and windows dragged, 0 late;
  `audio status` load and the decoding thread's time recorded here; the user by ear (an MP3
  known well).

### ABI

- Slots 71–73, their structs and constants: `ABI:` lines, lock tests.
- `play`'s added line and codec names; `play.desktop` and the `audio/*` line in `/boot`'s
  defaults; `file_type()`'s new rule.

### Decisions (the user, 2026-10-08)

- **The libraries:** minimp3, stb_vorbis and dr_flac, as measured above.
- **A decoder is an fd:** `audio_decode` gives a new fd that reads as PCM; two more calls give its
  information and its tags (slots 71–73).
- **The file browser's Open** plays in a terminal (`play.desktop`); a GUI player can replace it
  later.

### As built (2026-10-08)

- **Where it lives:**
  - `Decoder` (`bmds_audio`, portable): `open()` finds the format from the first 64 bytes;
    shared code for the read cache (4 KB, so stb_vorbis's one-byte reads are cheap), the tags
    (4 KB, 64 at most, keys folded to capitals), and the conversion to 16-bit, 32-bit or float
    (256 frames at a time, through `SampleFormats`).
  - `WavDecoder`, `Mp3Decoder`, `VorbisDecoder` and `FlacDecoder` behind it, each allocated in
    PSRAM; the libraries' settings in `components/bmds_audio/codecs.cmake`, shared with the
    fuzzer.
  - `DecodedFile : Stream`, found through the new `Stream::decodedFile()`, as `audioFile()`. Its
    source is a reference to the file's handle, or a copy of the caller's buffer (a buffer the
    kernel kept a pointer to could outlive the program through an inherited fd).
  - The calls in `bmds_loader/src/audiocalls.cpp`; `Process::addHandle()` gives a new fd.
- **MP3:**
  - the first frame searched for in the first 64 KB;
  - a Xing or Info frame's count, with LAME's delay and padding (as minimp3's own example
    reads them, 529 samples of the decoder's own delay added);
  - otherwise the length estimated from the first frame's bitrate (`BMDS_DECODE_ESTIMATED`);
  - ID3v2.2 to 2.4 (text frames in all four encodings) and ID3v1/1.1 (Latin-1), and APEv2 tags
    skipped;
  - exact seeks: back two frames, then far enough for 511 bytes of bit reservoir, those frames'
    output dropped. The index keeps one offset every 16 frames (4 bytes each; frames between are
    found header to header), so it costs about 10 bytes a second of audio.
  - A frame in the other channel mode is mixed down or doubled; one at another rate is dropped.
- **Vorbis:** seeking to the very end isn't asked of stb_vorbis (no frame holds it); files over
  2 GB are `NotSupported` (its offsets are 32-bit).
- **FLAC:**
  - 16-bit and narrower files decode as `s16le`, wider ones as `s32le` (the top 24 bits);
  - an ID3v2 tag before `fLaC` is passed over;
  - the comments read by `flacdecoder.cpp` itself;
  - an allocation that failed inside dr_flac is told as `NoMem`, not `Invalid`.
- **What the tests found:**
  - stb_vorbis's callback reads had to keep memory mode's exact semantics, or seeks failed
    after a stream had been read to the end;
  - stb_vorbis asserted when seeking to the stream's end (now an error, patched);
  - `setFormat()` could keep one of its two buffers after an allocation failed, and use the
    other unallocated next time;
  - `play` read the file's info after closing its decoder.
- **What the fuzzer found** (each patched, its input kept in `tests/host/audio/fuzz/`):
  - stb_vorbis freed a comment list through a null pointer after a damaged count, and could
    write before its vendor string's buffer;
  - dr_flac's seek estimate divided by 0 and made the NaN an integer.
  - stb_vorbis cast a large codebook's powers to `int`, past its range.
- **Measured on the board:**
  - **`progtest decode`** passes. It covers:
    - each call's errors;
    - the information and tags of `tone.flac`;
    - reads in pieces, `fstat`, seeks into a frame's middle and to the end, and read-only;
    - a buffer copied by the call;
    - close-on-exec.
  - **`play`:**
    - the 30 s MP3, Ogg Vorbis and FLAC clips each took 30.1 to 30.2 s, with 0 late periods
      over 18,078 periods;
    - the tag line shows ID3v2.4, ID3v1 (Latin-1 as UTF-8) and Vorbis comments;
    - Ogg Opus is refused ("a sound file in a form this doesn't play"), and so is a program
      ("not a sound file this plays");
    - Ctrl+C on a WAV gives 130.
  - **`player`** (the SDK example) plays each format.
  - **minimp3's float output** takes 1.441 s for the 30 s clip (4.8 % of a core), less than
    16-bit's 1.585 s.
- **Host:**
  - `tests/host/decoder.cpp` covers:
    - each format found, with its length (MP3 gapless to the sample);
    - the tones' frequencies in their channels;
    - FLAC equal to the WAV's samples, and 24-bit;
    - the tags;
    - exact seeks: every format, nine places, against a straight decode;
    - conversions;
    - cut and damaged files;
    - every allocation failing (`NoMem`, nothing leaked);
    - the fuzzer's finds;
    - `DecodedFile` through a handle, in pieces and sought.
  - The fixtures are 138 KB, made by ffmpeg, and the fuzzer's finds 52 KB.
  - `file_type()` knows bare MPEG audio.
- **Fuzzing** (`tests/fuzz`, clang with ASan and UBSan):
  - about 85 inputs a second on three cores;
  - the seeds from `make-seeds.sh`: MP3 CBR, VBR, without a tag, MPEG-2 and 2.5, MP2; Vorbis
    stereo and 8 kHz mono; FLAC 16-, 24- and 8-bit, with small frames; WAV; Ogg Opus.
  - A 3-hour run in fork mode (three processes), after the fix: 965,973 inputs, no fault.
- **Size:**
  - `bmds_audio` 164 KB of flash (114 KB more: the decoders, at `-O2`), 3,796 bytes of BSS
    (1,024 more: stb_vorbis's CRC table);
  - the firmware image from 1,108,448 to 1,239,920 bytes.
  - Per decoder (PSRAM):
    - MP3 about 48 KB (the input buffer 16 KB, the scratch 16 KB, the decoder 6.7 KB, a frame's
      samples 9 KB) and its index;
    - Vorbis 128 KB or more (195,552 bytes for the 30 s clip, so 256 KB);
    - FLAC 41 KB for the 30 s clip;
    - each with 4 KB of cache, and 4 KB of tags when it has any.

## 20. Step 5: real-time clients and exclusive mode (design, 2026-10-08)

The low-latency path of §6.3, output only (input comes with capture, step 9; the call carries an
input buffer from the start so a pedal's code needs no change then). A program's own thread makes
each period's audio as the engine asks for it, with no ring between them.

### How a period goes (JACK's model)

At each DMA end-of-frame, the engine's task:
1. **wakes each real-time client** with the period it is to make: its output buffer, the frame
   position and the deadline;
2. **mixes the shared streams** meanwhile (rings, tones, sounds): on the other core when the
   client's thread is running, so the two overlap;
3. **waits for each client's `done`,** up to the deadline: the next end-of-frame, a period after
   the one that woke it. The interrupt already wakes the engine then, so no timer is needed (the
   tick is 1 ms, too coarse), and the buffer still has a period to spare before it plays;
4. **adds the clients' buffers,** then the limiter and the slots, as now.

- **Latency:** the buffer filled at an end-of-frame plays `DmaBuffers - 1` periods later, so a
  sample made in the wake is heard 2 periods later (plus the codec's filters). Against a ring,
  this saves the ring's depth and the period of slack a writer needs. At 48 frames that is
  2 ms; at 16 frames, 0.67 ms.
- **A missed deadline:** the client's period is counted late (its counter and the device's), and
  it adds nothing that period. A client that is more than a period behind skips to the newest
  period when it next asks, told how many it skipped.
- **Why not a period ahead** (the client makes period N+1 while the engine mixes N, so the engine
  never waits): one more period of latency, which a pedal can't spare. The engine waits at most
  its deadline, so a stuck program costs other streams nothing but its own silence.

### The client's thread

- **Its priority:** a thread that cycles a real-time fd runs at `CONFIG_BMDS_AUDIO_CLIENT_PRIORITY`
  (19: under the engine's 20, above BMDS's other tasks but the display's scanout), from its first
  cycle until the fd closes. No general priority call is added for it.
- **Throttling:** a client that hasn't come back for a period in 4 periods is put back to its
  own priority (counted as `throttled`), so a real-time thread stuck in a loop can't starve the
  tasks pinned to its core. Its next cycle raises it again.
- **Changing another task's priority safely:** the engine (throttling) and a close on another
  thread change the client thread's priority, which is only safe while its task exists. Each
  device lists its raised threads under a lock (the engine only tries it); the loader's `reap()`
  calls `AudioDevice::forgetTask()` before it deletes a task that ever cycled, so a listed task
  always exists. (IDF's FreeRTOS can't move a task to another core after it is made, so pinning
  the client wasn't an option.)
- **Code from PSRAM:** programs run through the caches (`docs/ABI.md`); a client whose loop
  misses the cache each period is slower than its cycles suggest. The demo measures it.

### Exclusive mode

- **One client owns the device:** no mixer and no limiter, only the conversion to the slots
  (clamped). The client sets the device's rate (44.1 kHz bit-perfect: 16 and 24-bit samples are
  exact in float) and its period. Its gain is 1 unless set.
- **A mono codec** (the ES8311) still gets (L + R) / 2; a 1-channel client is bit-perfect.
- **Device volume** stays the codec's (the settings), applied in the DAC.
- **What else is playing:** refused while other programs have the device open (the decisions
  below); tones and sounds already playing fade out.

### Periods

- **The device's period follows the smallest client's,** as `hold()` sets the rate: an override,
  not a setting. When the client closes, the setting's period comes back. Both restart the
  device (a short gap for the shared streams, as a setting's change does now).
- **Below 48 frames:** clients may ask down to `MinClientPeriodFrames`, chosen on the board by
  the measurements below (the interrupt, the wakes and the conversion each period). 16 is the
  aim. The setting's own range (48–480) is unchanged.
- **The DMA buffers** stay 3. Two, for exclusive mode, would take a period off the latency and
  leave the fill one period; measured before it is offered.

### The ABI (appended)

- **`bmds_audio_config_t`** keeps its size: the period asked for is `wake_frames` (for a ring,
  the free space that wakes a writer; for a real-time client, the frames that wake it), 0 for
  the device's, read back as the device's. Two flags:
  - `BMDS_AUDIO_REALTIME` 0x1: the fd is a real-time client (format `F32LE`, the device's rate
    unless exclusive: rate 0 asks for it; 1 or 2 channels, interleaved);
  - `BMDS_AUDIO_EXCLUSIVE` 0x2: with `REALTIME`, it owns the device.
- **Slot 74: `int32_t audio_cycle(int32_t fd, bmds_audio_cycle_t *cycle)`.** Ends the period the
  thread was given (if any) and waits for the next. With `cycle` NULL, it only ends the period.
  `bmds_audio_cycle_t`:
  - `size`;
  - `out`: `float *`, `frames` × `channels` (kernel memory, internal RAM, valid until the
    thread's next call or the fd's close);
  - `in`: `const float *`, NULL until capture;
  - `frames`, `channels`, `rate`;
  - `position`: the device's frame count at `out[0]` (64-bit);
  - `deadline_ns`: `BMDS_CLOCK_MONOTONIC` by which to end it;
  - `play_ns`: when `out[0]` leaves the DMA (for a latency figure);
  - `skipped`: periods skipped since the last call; `late`, `throttled`: totals;
  - `flags`: 0.
  - Errors: `EINTR` (a signal; the period is late), `EPIPE` (the device dropped the stream, as
    `audio stop` does: the next call joins again), `EINVAL` (not a real-time fd), `ENOTTY`,
    `EBADF`, `EBUSY` (rejoining while another client owns the device).
- **On a real-time fd** `write()` fails with `EINVAL`; `audio_status` works (its `state`
  `PLAYING`, `late_periods` the client's own).
- **`EBUSY`:** asking for exclusive mode while it isn't free (below); a second exclusive client.

### The demo: `keytone` (SDK example)

- **In a terminal,** through the public ABI only, as a third party's program would be. Programs
  have no GUI API yet, and a terminal gives key presses but no releases: each note is struck and
  decays (a plucked or bell-like envelope), 8 voices.
- **Keys:** two rows as a piano octave (`a s d f g h j k` white, `w e t y u` black), `z`/`x` an
  octave down and up, `1`–`4` the waveform (sine, triangle, saw, square; the saw and square
  band-limited by PolyBLEP), `q` quits.
- **Options:** `-p FRAMES` (the period), `-x` (exclusive), `-r RATE` (with `-x`).
- **On screen, each second:** the period and the latency it implies (2 periods, from `play_ns`
  against the wake), the cycle's time (average and longest), late and skipped periods,
  throttles.
- **The key-to-sound time** can't be measured until capture (step 9's loopback). What it shows
  is the program's part: from reading a key to its note's first sample leaving the DMA.

### Measurements (recorded in as-built)

- each period from 240 down to the smallest without late periods: the engine's time per period
  (wake, mix, wait, convert), the client's cycle time, interrupts a second;
- the same with the desktop busy (window dragging, an SD copy, a `play` in shared mode);
- the throttle: a client that spins, Ctrl+C still ending it;
- exclusive mode at 44.1 kHz: the device's measured rate, and a 1-channel 24-bit stream checked
  bit for bit at the slots (a host test of the conversion; the board's by reading the DMA
  buffer back in a test mode).

### Tests

- **Host:** the cycle's bookkeeping (portable: the period handed out, done, late, skipped, the
  throttle's clock) with a fake engine; the conversion's exactness for exclusive mode.
- **Board:** `progtest rt` (flags and errors, `EBUSY`, the cycle's fields, a missed deadline
  counted, a skipped period, close mid-period, a killed client); `keytone` by ear; the
  measurements above.
- **ABI lock:** slot 74, the struct's size and offsets, the new field's offset, the flags.

### Decisions (the user, 2026-10-08)

- **Exclusive mode and other streams:** refused (`EBUSY`) while other programs' streams are
  open; new opens are refused while it lasts.
- **System sounds during exclusive mode:** dropped, and counted.
- **The demo:** `keytone`, a terminal program from the SDK.

### As built (2026-10-08)

- **Where it lives:**
  - `RtStream` (`bmds_audio`, portable, beside `PcmStream`): the periods offered, given and
    ended, the client's wait, and its output (480 frames of its channels, in internal RAM).
  - `AudioDevice`: the offers, the wait, exclusive mode, the period override, and the list of
    raised threads (`addRealtime()`, `raiseCaller()`, `forgetTask()`, the throttle);
    `AudioFile` holds an `RtStream` when configured real-time, attached at once.
  - Slot 74 in `bmds_loader/src/audiocalls.cpp`; `ProgramThread::realtime` marks a thread that
    cycled, for `reap()`.
- **Found on the board:** the engine ran its control work (settings, the idle stop, now the
  throttle) only once no buffer was waiting. With a client stalled, every fill waits until the
  next end-of-frame, so a buffer always was, and the throttle never came. The engine now runs it
  after each period.
- **`progtest rt`** passes. It covers:
  - every flag, format, size and rate refused, `ENOTTY`, `EBADF`, and `EINVAL` before real-time;
  - the configuration read back, the status, `write()` and `DRAIN` refused, the gain;
  - 500 periods of 64 frames, each consecutive, with its deadline and play time ahead (at most
    two periods), none late;
  - a 20 ms stall: 15 late, 14 skipped, 1 throttle;
  - `EBUSY` for exclusive mode with another fd open; exclusive at 44.1 kHz with opens refused
    and a bell dropped, 100 periods none late;
  - the device back at its settings' rate and period for a plain stream after.
- **`keytone`** (48 kHz unless said; "made" is from the cycle's return to `play_ns`):

| Period | Made to the DMA | Key to the DMA | Cycle, 2 to 8 voices (average / longest) | Late |
|---|---|---|---|---|
| 64 frames (1.33 ms) | 2.61 ms | 2.75 to 3.50 ms | 65 to 86 / 107 µs | 0 |
| 32 frames (0.67 ms) | 1.29 ms | 1.76 ms | 52 to 67 / 74 µs | 0 |
| 16 frames (0.33 ms) | 0.61 ms | 0.69 to 0.73 ms | 37 to 48 / 70 µs | 0 |
| 32 frames, exclusive at 44.1 kHz | 1.41 ms | 1.52 ms | 53 to 68 / 80 µs | 0 |

  - **Under load,** at 16 frames with an MP3 playing (resampled from 44.1 kHz) and a 15 MB copy
    on the card: 1 late period, in the first second, as the device restarted at the client's
    period with the MP3 playing; none after, and none for the device.
  - **The engine's own time** at 64 frames: 45 µs a period (3.3 % of a core); at 32 frames,
    25 µs (3.8 %).
  - **Ctrl+C** ends it through its handler (status 0); `kill -9` of one in the background leaves
    no stream.
  - Not yet heard: the notes were struck from the serial console; the user listens by ear.
- **Host:** `RtStream`'s periods (offered, given, ended, mixed with the gain; late, skipped,
  stalled), a client waking for an offer, an interrupt and a cancel, mono into both channels.
- **Size:** the image from 1,239,920 to 1,246,192 bytes; `bmds_audio`'s BSS 152 bytes more (the
  list of raised threads, the counters). Per real-time fd: 1,920 or 3,840 bytes of internal RAM
  (mono or stereo).

## 21. Step 6: MIDI (design, 2026-10-08)

Ports, a router between them, `/dev/midiN`, timestamped events for programs, USB MIDI; serial
MIDI designed here and built when the user has the circuit. §8 is the outline; this is the plan.

### Decisions (the user, 2026-10-08)

- **No USB MIDI device yet:** virtual ports, the router and `/dev/midi` first, tested on the
  board with programs; the USB glue is built and waits for a device to test it.
- **Connections persist by name** through `midi/connect` (below).
- **Serial MIDI waits for the circuit,** as capture waits for the cable.

### Facts

- **TinyUSB 0.21.0** (vendored, `thirdparty/tinyusb`) has a MIDI 1.0 host class,
  `class/midi/midi_host.{c,h}` (checked against the release tarball, same sha256 as the vendored
  copy). Several devices at once (`CFG_TUH_MIDI` instances; its README's "one device" is out of
  date), one bulk IN and one bulk OUT endpoint each, up to 16 cables per endpoint. Callbacks on
  TinyUSB's task: mount (with the cable counts), unmount, data received, send done. It reads the
  4-byte USB-MIDI packets into MIDI bytes per cable (`tuh_midi_stream_read`), ignoring the CIN
  field because many devices get it wrong. It needs `class/audio/audio.h` too.
- **TinyUSB's API isn't thread-safe:** writes to a device go through its task. `usbh_defer_func()`
  runs a function there.
- **The USB task runs at priority 4** (`usb0`, `input.md`). A note from a keyboard waits behind
  every ready task above 4 (the window manager, the compositor, programs). Its priority is part of
  this step, measured (below).
- **Serial MIDI:** 31,250 baud, 8N1. The input must be opto-isolated (the MIDI 1.0 electrical
  spec: an H11L1 or 6N138 and a diode at 3.3 V); the output is two resistors. UEXT has UART0's
  pins (GPIO37 TX, GPIO38 RX with a 4.7k pull-up); any UART can be routed there by the GPIO
  matrix. The ROM prints its boot messages on UART0's default pins at reset, which a MIDI device
  would see as garbage on TX before BMDS takes the pins.
- **What the bytes are:** status bytes (top bit set) with 0 to 2 data bytes; running status
  (data bytes reusing the last channel status); real-time bytes (`F8`-`FF`) allowed anywhere, even
  inside another message; SysEx (`F0` ... `F7`) of any length, ended by `F7` or by any other
  status byte. USB MIDI has no running status on the wire; serial MIDI usually does.

### The model

- **A port** is one numbered MIDI endpoint, `midiN` (N from 0, the lowest free when it appears;
  `MaxPorts` 16). Each has two sides, as ALSA's sequencer ports do:
  - **its source:** the events it produces (what a keyboard plays);
  - **its destination:** the events delivered to it (what a sound module is sent).
  A port has one or both. Kinds:
  - **USB:** one port per cable of a mounted device, named from its product string (cable 2 and
    up get " 2", " 3"...); the source is the device's IN cable, the destination its OUT cable.
  - **Serial:** `uart` ports, built with the circuit.
  - **Virtual:** created by a program. Its source is what the program writes; its destination is
    what the router delivers, which the program reads. It ends with the fd. The synth (step 7) is
    one.
- **The router** (kernel, one per system, `MaxConnections` 32): a connection takes a source to a
  destination. An event from a source goes to every destination connected to it and to every fd
  reading that source. `midi connect A B` and `midi disconnect A B`; a port that goes away takes
  its connections with it.
- **Events** inside the kernel: a parsed message (1 to 3 bytes, or a piece of SysEx of up to 3
  bytes) with the port it came from and its time. Parsing happens once, at the source (the parser
  keeps the running status and the SysEx state per source), so destinations and readers get whole
  messages and running status never crosses ports. A real-time byte inside a message is an event
  of its own, in order.
- **Time** follows §9's clock rule: an event's time is `BMDS_CLOCK_MONOTONIC` nanoseconds when it
  arrived (USB: when TinyUSB's receive callback ran; serial: the UART's interrupt). Nothing in
  MIDI counts audio frames. A synth turns an event's time into a frame in its period with the
  audio device's own pair (`position`/`play_ns` from `audio_cycle`), so steering the audio clock
  never breaks MIDI timing.
- **Queues:** each destination that isn't a program (USB OUT, serial TX) and each reading fd has a
  ring of events (`MidiQueue`, 256 events of 16 bytes, 4 KB from PSRAM, made when the port or fd
  opens). A full ring drops the new event and counts it; nothing waits in the router. Readers wait
  on a `WaitList`, so `read()` blocks and `poll()` works, with no polling.
- **Delivery context:** the source's context (TinyUSB's task, the UART's task, a program's
  `write()`) runs the router under its lock: a few copies into rings. USB OUT rings are drained on
  TinyUSB's task (`usbh_defer_func()`), then `tuh_midi_write_flush()`.

### Programs

- **`/dev/midiN`: raw bytes,** as OSS's raw MIDI (`/dev/midi`, `/dev/midi00` in OSS, which ported
  programs open by path; `/dev/midi` here is `midi/default`'s port). Reading gives the port's
  source as bytes (whole messages, with no running status); writing parses bytes into events for
  its destination (running status accepted). `poll()` readiness both ways. Nothing new in
  `linux.c`: OSS's raw MIDI has no ioctls that matter.
- **Native calls (appended slots 75-77,** the audio calls' shape):
  - `midi_config(fd, set, got)`: `bmds_midi_config_t {size, flags, event_size, port, name[32]}`.
    - `BMDS_MIDI_EVENTS`: `read()` and `write()` move `bmds_midi_event_t` records instead of
      bytes. `event_size` is the record size the program was built with (`sizeof`), so records
      can grow by appending.
    - `BMDS_MIDI_CREATE` on an fd opened on `/dev/midinew`: a virtual port named `name`, its
      number in `got`. With `BMDS_MIDI_SOURCE` and/or `BMDS_MIDI_DESTINATION` for its sides.
  - `midi_status(fd, bmds_midi_status_t *)`: the port's number, kind, name, sides, and its
    counters (events in and out, dropped by a full ring, parse errors, SysEx bytes, device
    errors), and the fd's own (events read, dropped from its ring).
  - `midi_control(fd, op, value)`: `BMDS_MIDI_CONNECT` and `BMDS_MIDI_DISCONNECT` (this port's
    source to port `value`'s destination), `BMDS_MIDI_FLUSH` (drop the fd's ring).
- **`bmds_midi_event_t`** (16 bytes): `int64_t time_ns; uint8_t port; uint8_t length;
  uint8_t flags; uint8_t data[5];` (`length` bytes of `data`; SysEx comes in pieces in order, `F0`
  in the first and `F7` in the last). On `write()`, `time_ns` must be 0 (now) and `port` is
  ignored: later values are reserved for scheduled output (a sequencer sending to hardware at a
  time), so v1 refuses them with `EINVAL` rather than guessing.
- **The SDK example:** `midimon`, a monitor on the event API (a port's events with their times
  and the gap between them), and keytone (§20) taking notes from a port with `-m PORT`: real-time
  audio driven by MIDI, the synth's path in miniature.

### Status and errors (§3)

- Per port: events in and out, dropped (a full ring, per destination and per fd), parse errors
  (data bytes with no status; a SysEx cut off), device errors (TinyUSB transfer failures, UART
  framing and overrun errors), the time of the last event.
- `midi` lists them; a dropped or bad event is a counter, never a log line per event.

### Commands (formats frozen once shipped)

- `midi`: the ports (number, kind, sides, name) and the connections.
- `midi status [PORT]`: the counters.
- `midi connect SRC DST`, `midi disconnect SRC DST`: by number (`midi1` or `1`) or name.
- `midi monitor PORT`: its events, one a line, with times, until Ctrl+C.
- `midi send PORT HEX...`: bytes to a port's destination (`midi send 0 90 3c 64`).

### Settings

- `midi/default`: the port `/dev/midi` opens (`midi0`).
- **Connections by name** (agreed 2026-10-08): `midi/connect`, a list of `SOURCE>DEST` names
  made whenever both ports exist, so a keyboard plugged in again reaches the synth again.

### The USB task's priority

Measured with a keyboard on the board: the time from TinyUSB's callback to a reader waking, with
the desktop busy. If the window manager or compositor delays it, the task goes up (above the
window manager, under the audio clients); its work per event is small (parsing and a few copies).

### Where the code goes

- **Portable (in `bmds_midi`, also built for the host tests, as `bmds_audio`'s are):**
  `MidiParser` (bytes to events: running status, real-time inside messages, SysEx pieces, stray
  bytes counted), `MidiQueue`, `MidiRouter` (ports, connections, fan-out, removal while
  connected), `MidiUsbPacker` (events into USB-MIDI packets).
- **Kernel, a new component `bmds_midi`:** `MidiPort`'s registry, the USB class glue (TinyUSB's
  `tuh_midi_*` callbacks, `CFG_TUH_MIDI` 4, `midi_host.c` and `class/audio/audio.h` added to the
  vendored files), `MidiFile` (the fds), the `midi` command, the settings.
- **Loader:** slots 75-77, `abilock.c`, `sys.h`.

### Tests

- **Host:** the parser against running status, real-time bytes inside a message and inside SysEx,
  SysEx cut by a status, stray data bytes, every message length; the router's fan-out, a full
  ring, connections dropped with a port, many readers.
- **Board without hardware:** `progtest midi`: a virtual port, a second fd connected to it,
  events and bytes both ways, the times in order and close to `write()`'s, a full ring counted,
  the port gone when its fd closes, every bad flag and size refused. `midi send` to a virtual
  port with `midi monitor` on it.
- **Board with a USB MIDI keyboard** (if the user has one): `midi` shows it; `midi monitor`
  shows notes; keytone `-m` plays them; unplugging and plugging again; the callback-to-reader time
  under load.
- **Serial:** with the circuit, a loop from TX to RX and a keyboard's DIN output.

### ABI (frozen once shipped)

- Slots 75-77, `bmds_midi_config_t`, `bmds_midi_status_t`, `bmds_midi_event_t`, their flags and
  ops; `/dev/midiN`, `/dev/midi`, `/dev/midinew`; the `midi` command's output; `midi/default`
  and `midi/connect`.

### As built (2026-10-08)

- **Component `bmds_midi`:** the portable parts above; `Midi` (the boot stage `midi`, after
  `sysconf` and before `usb`; the router; the settings), `MidiFile` (the fds), the `midi`
  command. Slots 75-77 in `bmds_loader/src/midicalls.cpp`; the loader's struct copies moved to
  `structcopy.h`, shared with the audio calls.
- **USB MIDI** (`bmds_input/src/usbmidi.cpp`, beside the HID code, since TinyUSB's callbacks
  are there): TinyUSB's `midi_host.c` with `CFG_TUH_MIDI` 2 (devices), a port per cable (8 at
  most a device), named "USB MIDI" until the product string arrives and then by it ("NAME 2"
  for cable 2). Received bytes go through each cable's parser with TinyUSB's stream read;
  sending packs events with `MidiUsbPacker` and TinyUSB's packet calls, not its stream write,
  whose state is one per device and would mix cables mid-message. A device's send ring (64
  events) is in PSRAM while it is mounted. Built, **not yet tried with a device** (the user has
  none now).
- **Two VFS changes:**
  - `Vfs::DeviceFile::present`: `/dev/midiN` is listed, found and opened only while port N
    exists. `MaxDeviceFiles` 12 to 32 (18 of them MIDI's).
  - `Vfs::DeviceFile::isDevice`: `stat()` says a MIDI file is a character device. **Found on
    the board:** the SDK's `stat()` reads the first bytes of a regular file to give it an execute
    bit, and added `/dev` files said they were regular files, so `stat("/dev/midi0")` blocked
    in a read waiting for a note. `/dev/dsp0` had escaped only because it can't be opened for
    reading; it and `/dev/clip0` still say "file", as before.
- **A deadlock, found on the board:** the router first read `midi/connect` whenever it had
  changed, and `present` (under the VFS's lock) asked the router, while reading a setting takes
  that lock: a program's `stat()` hung. Now `Midi::applySettings()` is called only where no
  such lock is held (opening a MIDI file, creating a port, a USB device mounted or named, the
  `midi` command, boot).
- **The boot's stage limit** (`MaxStages`, sizing a table of timings) was 16, and `midi` made 17:
  the assert rebooted the board in a loop. Now 24.
- **`progtest midi`** passes on the board: every bad flag, size and name refused; a virtual
  port's file there only while it is, a character device; running status written and whole
  messages read, an event split over two reads; `poll()`; event records with their port, length
  and time (between the `write()`'s start and end), a bigger record zero-filled; written
  records checked (time 0, 1 to 5 bytes, whole records); a SysEx in pieces; a second port
  connected, `EEXIST`, `ENOENT`, `EINVAL`; 300 events unread, 256 kept and 44 counted per reader
  and on the destination's port; `FLUSH`; the port gone with its fd (reads end, writes `EPIPE`,
  the file `ENOENT`). `progtest audio`, `rt`, `filetype` and `files` still pass.
- **By hand:** `midimon -c thru` in the background, `midi send thru 90 3c 64 3e 00` (shown as
  two note-ons) and a 9-byte SysEx (two pieces); `keytone -m thru -p 64` struck the notes
  `midi send` gave the thru port (voices 1, then 3; 0 late). Its "key to out" was 3.0 to 4.2 ms:
  from the thru program's write, through keytone's wake-up and the next period, to the period
  leaving the device (made to out 2.63 ms at 64 frames).
- **Host:** the parser (running status, real-time inside messages and SysEx, SysEx ended, cut
  by a status, `F6` and another `F0`, stray bytes, every length), the ring, the router (ports and
  names, numbers reused, names cut at a character, full; connections, fan-out, drops, kicks,
  taps, removal; connections by name with a rename and a replug), the USB packer (every Code
  Index Number, SysEx across events with a clock inside, cut), and `/dev` files that come and go.
- **Size:** the image from 1,246,192 to 1,267,248 bytes. Internal RAM: the router 2,144 bytes,
  the USB devices' state 656, TinyUSB's MIDI buffers 3,744 (1 KB of endpoint buffers a device
  whatever its packet size, and a 512-byte receive FIFO for high-speed devices). Per fd:
  4,096 bytes of PSRAM for a reader's ring.
- **Left for a device:** USB MIDI in and out, unplugging and plugging again, `midi/connect`
  bringing a keyboard back to its port, and the USB task's priority (§21's measurement).
- **Next:** step 7, the synth.


## 22. Step 7: the synth (design, 2026-10-08)

A General MIDI player from a SoundFont, playable from a MIDI port and by programs, and a library
of building blocks for instruments. §8 is the outline.

### Measured (2026-10-08, the board, a scratch benchmark not in the repository)

TinySoundFont v0.9 (`tsf.h`, MIT; `tml.h`, its MIDI file reader, zlib), unchanged, with
TimGM6mb (a 5.7 MB GM SoundFont, GPL-2), mono at 48 kHz, notes on piano, strings, guitar and
violin, 64-frame blocks (1,333 µs):

| Voices | As released (avg / worst) | `double` made `float` (avg / worst) |
|---|---|---|
| 1 | 542 / 602 µs | 85 / 179 µs |
| 18 | 9,018 / 9,554 µs | 967 / 1,057 µs |
| 35 | 17,617 / 26,759 µs | 1,890 / 3,056 µs |
| 67 | 33,792 / 51,591 µs | 3,637 / 5,870 µs |
| 99 | 50,080 / 84,042 µs | 5,373 / 9,679 µs |

- **It keeps a voice's position in `double`.** The P4's FPU is single precision, so every
  sample of every voice goes through software floating point: a voice took 40 % of a core.
  With `float` (a crude test: `float` loses the position's fraction in long samples), about
  54 µs a voice a block: 18 voices still take 72 % of a core at 64 frames. About 300 cycles a
  sample a voice.
- **It keeps samples as `float`:** twice the font's size in memory. TimGM6mb's load took 4.2 s
  from the RAM disk (parsing, converting every sample).
- **Free PSRAM** with the desktop running: 26.9 MB. A font's samples have to fit beside
  everything else (decoders, programs, the media player).
- It reads SF3 (Vorbis-compressed SoundFonts) through stb_vorbis, which the firmware has.

- **A prototype** (the same benchmark, `tsf.h` patched in scratch):

| Voices | 16-bit samples, 32.32 position, `float` filter, gain ramped | ... and `float` `powf`, `expf`, `tan` |
|---|---|---|
| 1 | 68 / 99 µs | 21 / 120 µs |
| 18 | 846 / 985 µs | 259 / 304 µs |
| 35 | 1,644 / 2,709 µs | 501 / 808 µs |
| 67 | 3,134 / 5,107 µs | 953 / 1,547 µs |
| 99 | 4,614 / 8,494 µs | 1,416 / 2,576 µs |

  - **The rest of the cost was musl's `powf`, `expf` and `tanf`:** they compute in `double`
    internally, so each voice's per-block math (its gain in dB, an exponential envelope's step,
    the filter's cutoff) went through software floating point. Polynomial `exp2` and `log2`
    (relative error about 1e-6) and a polynomial `tan` replace them through TinySoundFont's
    `TSF_POWF`/`TSF_EXPF` hooks.
  - Now about 14 µs a voice a 64-frame block: 67 voices in 72 % of a core, 35 in 38 %. Loading
    TimGM6mb: 4.2 s to 0.41 s (no conversion, half the memory: 5.7 MB).
  - Left: the worst blocks (an envelope's next segment still calls `log` in `double`), the
    output mode switched per sample, and PIE.
  - **The voice loop** (2026-10-10, `thirdparty/tinysoundfont/patches/bmds-voiceloop.diff`):
    one function for each case (the filter on or off, looping or not) into interleaved stereo,
    out of line (inside `tsf_voice_render` GCC ran out of float registers and kept the filter's
    coefficients in integer ones, moved across every sample), the sample interpolated in
    integers with a 16-bit fraction (one conversion to float instead of three). Measured with
    `mcycle` around `tsf_render_float` while `HotelCalifornia.mid` played (10-11 voices): 80
    cycles a voice a sample, 68 with the loop split, 58 with the integer interpolation, 53 out
    of line. Unrolling (`#pragma GCC unroll 4`) changed nothing. The output against the old
    loop's (the host, `rich.sf2`, 8 s of chords and bends): the same but for the position's
    rounding, about 1/65536 of a sample (like 0.3 ns of jitter at 48 kHz): 82 dB below the
    signal, 125 dB for the sine font.
  - **Not PIE:** the voice loop is `float` (PIE has no float vectors) and reads its samples at
    the voice's pitch (no gathers). The engine's own work (mixing, resampling, the limiter) took
    2.2 % of a core (`top`'s `audio dsp0`) while the synth took 9-17 %.

### The plan

- **TinySoundFont for what a SoundFont means** (parsing, presets, regions, generators, the GM
  drum channel, its MIDI channel model), **a voice renderer of our own** for the inner loop:
  - samples kept as 16-bit (the font's own; SF3 decoded to 16-bit once): fonts up to twice the
    size;
  - the position in fixed point (32.32), the interpolation and the gain in `float`;
  - envelopes, LFOs, pitch and the filter's coefficients computed every 16 frames, ramped
    linearly between, so the per-sample work is a fetch, an interpolation, a filter when it is
    on, and a multiply-add into the mix;
  - stereo out; the voice count capped by a CPU budget, the quietest voice stolen first;
  - goal, to be measured: under 10 µs a voice a 64-frame block (32 voices in about a quarter of
    a core). Then PIE SIMD if the measurement says it pays (`efficiency-every-trick`).
  - kept as a patch to `tsf.h` in `thirdparty/tinysoundfont/patches/`, as stb_vorbis's are, and
    fuzzed with the decoders (a SoundFont is untrusted input).
- **Events placed in time** (§9's rule): an event's `time_ns` against the cycle's `position`
  and `play_ns` gives its frame; a fixed latency of one period keeps every event at its offset
  instead of jittering to period starts.
- **`synth`, a built-in program:** a virtual MIDI port (`synth`, a destination) and a
  real-time audio client; `midi/connect` brings a keyboard to it. Its font from a setting
  (`synth/font`). Its status: voices, CPU per period, notes stolen, late periods.
- **MIDI files:** `play FILE.mid` (and the media player, step 8) through the same engine.
- **The building blocks** (oscillators with band-limited saw and square, envelopes, filters,
  delay lines): an SDK C library, since a call per sample can't be a system call.

### Decisions (the user, 2026-10-08)

- **The GM engine is in the firmware, reached through a synth fd** (as a decoder fd): any
  program gets GM sound from one copy of the code.
- **TimGM6mb is the default font,** in its own package (a GPL-2 data file, not linked); any SF2
  or SF3 can be chosen.

### The synth fd (appended slots 78-79)

- `audio_synth(const bmds_synth_config_t *config)`: a new fd. `{size, flags (BMDS_O_CLOEXEC),
  rate, channels (1 or 2), format (BMDS_AUDIO_F32LE or S16LE), max_voices (0: the default),
  font (a path; NULL: synth/font)}`. Fonts are loaded once and shared between fds by path.
- `write()`: `bmds_synth_event_t` records, `{uint64_t frame; uint8_t length; uint8_t flags;
  uint8_t data[6]}` (16 bytes): a MIDI message for frame `frame` of the fd's own count (frames
  read so far). Earlier frames play at the next read's start; later ones wait, so a MIDI file
  player writes ahead and every event lands on its sample, with no thread keeping time.
- `read()`: renders frames in the fd's format, the queued events at their frames.
- `audio_synth_info(fd, bmds_synth_info_t *)`: frames rendered, voices playing and their
  limit, notes stolen, events queued and dropped, the font's path and presets, the render's
  time (last and longest per frame).
- A `synth` program over it: its MIDI port and a real-time client; `play FILE.mid` too, through
  `tml.h`.

### Steps

1. **Vendored and patched TinySoundFont,** the engine (`Synth`: events at frames, rendering,
   voice limit) host-tested and fuzzed (fonts).
2. **The synth fd** (slots 78-79), the SDK, `progtest synth`.
3. **`synth`** (a MIDI port, a real-time client, `synth/font`) and **`play FILE.mid`**.
4. **The font package** (TimGM6mb), and measurements with the user listening.

### As built (2026-10-09)

- **Component `bmds_synth`:**
  - portable, host-tested and fuzzed: `SoundFont` and `Synth` on TinySoundFont (four patches,
    `thirdparty/tinysoundfont/README.md`), `synthmath.h`'s single-precision `pow`, `exp`, `log`
    and `tan` behind its hooks, and `MidiDecoder` (Standard MIDI Files through `tml.h`, as a
    `Decoder`);
  - kernel: `SynthFile` (slots 78-79), `SoundFonts` (fonts loaded once, shared by path, freed
    with their last synth; a boot stage), the `synth` command, `synth/font`.
- **MIDI files play wherever sound files do:** `Decoder::addFormat()` (in `bmds_audio`) lets a
  component above it add a format by its first four bytes; `bmds_synth` adds `MThd` at boot, so
  `play`, the file browser's Open (`audio/midi`, by name `.mid`/`.midi` and by `MThd`) and
  `audio_decode` (`BMDS_CODEC_MIDI`) take them. Float stereo at 48 kHz; the file's length and two
  seconds of release. A seek replays controllers and programs up to the frame, not notes.
- **The `synth` command:** a MIDI port (`synth`, its destination) and a real-time client
  (128 frames by default: room for a chord's note-ons), its events placed one period late at
  their offsets in the period they arrived in; Ctrl+C prints its counts.
- **The font package:** `dist/soundfont-timgm6mb` (Debian's source, GPL-2 with its copyright),
  installed as `/sd0/p0/share/soundfonts/TimGM6mb.sf2`, `synth/font`'s default.
- **Found by fuzzing** (`soundfont_fuzz`; `decoder_fuzz` now plays MIDI files too, on
  `tests/host/synth/sine.sf2`):
  - SoundFonts: 977 crashing inputs in the first 10 minutes, in 6 places: the hydra's indices
    trusted (presets, bags, generators, instruments, samples, the terminal records), sample
    positions past the samples, SF3 offsets past the chunk, envelope times overflowing an `int`,
    a list read twice leaking the first, a NaN pitch. All in `bmds-bounds.diff`.
  - MIDI files: a zero division (`&&` for `||` in `tml.h`'s header check), an empty track
    (arithmetic on a null pointer), a time overflowing an `int`, unchecked allocations
    (`bmds-tml.diff`); `tml_load_memory()`'s reader called through a pointer of another type (the
    decoder reads with `tml_load()` instead); `tml.h` asking its reader to skip with a null
    buffer.
  - Then: SoundFonts for an hour (32,396,999 inputs, no fault); every decoder
    with MIDI for an hour (293,870 inputs, no fault).
- **Found on the board:**
  - **`play` of a MIDI file hung the shell:** the decoder returned no frames and no error at the
    end, where the contract is `EndOfFile`; `play` loops until it sees an error, so it spun and
    starved the console. Programs weren't affected (`DecodedFile` turns nothing into the end).
    The fuzzer checks this ("nothing without an error"), and checks MIDI files now.
  - **A damaged font was "out of memory":** TinySoundFont returns null for both. The synth's
    allocator counts its failures: a load that fails with none was a damaged font.
  - **`open()` failed with fonts lacking program 0:** `tsf_channel_set_presetnumber()` returns 0
    for a missing preset as for no memory.
- **Measured** (TimGM6mb, the synth fd from a program at its normal priority, 64-frame reads):

| Notes (voices) | Their first period | Then (average / longest) |
|---|---|---|
| 1 (1) | 447 to 538 µs | 46 / 75 to 111 µs |
| 8 (18) | 650 to 697 µs | 317 / 352 µs |
| 16 (45) | 1,611 to 1,638 µs | 783 / 865 µs |
| 32 (96) | 3,123 to 3,138 µs | 1,630 / 1,790 µs |

  - About 16 µs a voice a 64-frame block (1,333 µs): 32 voices in 40 % of a core, the default
    limit. A note-on costs 30 to 60 µs, and the first after a while about 200 µs more (its code
    runs from flash, cold); a chord's first period is the expensive one, hence 128 frames for
    `synth`.
  - **`synth`** with notes sent by `midi send`: 8,124 periods of 128 frames, none late; 8 voices;
    the render at most 24 % of a period.
  - **Loading TimGM6mb:** 0.74 s from the RAM disk, 3.0 s from the card at first (0.72 s now:
    below); 5,971 KB of PSRAM (16-bit samples, the file's own; as floats it was twice that and
    took 4.2 s).
  - **`play scale.mid`** (5 s and the release): 10.06 s with the font loaded from the card at
    first; 7.78 s now, 7.03 s with the font kept.
- **Not yet heard:** the user listens to `play` and `synth` by ear.
- **Left:**
  - the note-on path in single precision and hot code in IRAM, if the cold first note matters;
  - MIDI file times are whole milliseconds (`tml.h`);
  - scheduled output for MIDI ports (the reserved `time_ns`), if a sequencer needs it.
- **Loading fonts faster, and keeping them (the user's request, 2026-10-09):**
  - **Where the 3 s went** (measured on the board): 92,340 reads of a few bytes for the preset
    tables, 0.9 s; and the 5.7 MB of samples, 2.1 s, read as one, where `dd` with 1 MB reads takes
    the whole file in 0.58 s (`cat`, 4 KB at a time, 2.17 s). The samples chunk starts at an odd
    place in the file: FatFs reads its first partial sector through its window, then whole
    sectors straight into the destination past it, an address the card's DMA can't take, so every
    sector went through the driver's 4 KB bounce buffer (`storage.md` §3).
  - **Now:** small reads come from a 4 KB buffer; large ones go straight from the file's position
    into a `PsramDma` buffer whose address matches the file's position within a cache line
    (`SoundFont::setLargeAllocationPhase()`), so the sectors past the first are read by DMA.
    TimGM6mb loads in 0.72 s from the card (was 3.17).
  - **Kept:** a font no synth plays stays loaded (`synth/keep-fonts`, default on) until memory
    runs short. The font list is a `Memory::Reclaimer`; `Memory` now takes several (the
    program-image cache's first, then the fonts', in boot order), asked in turn until enough is
    freed, and `mem` shows a line each. A font whose file changed (its size or time) loads again.
    Loading a font that fails for memory frees the idle fonts itself and tries once more (the
    reclaimer only tries the list's lock, which the loading thread holds).
  - **On the board:** `play scale.mid` twice: the second didn't load (7.03 s against 7.78);
    `mem` showed `cached 6115320 fonts 1`. A program asking for 22 MB made both caches give back
    (PSRAM free from 21.3 to 27.0 MB); the next `play` loaded the font again.
- **Headroom (2026-10-09):** the user heard clicks in a busy MIDI file ("He's a Pirate"): no
  late periods, but the limiter reduced 2,845 frames. The synth had no headroom (a 3-note chord
  already reached 31,857 of 32,767). `synth/gain` (whole dB, -40 to 12, default -10; FluidSynth's
  default is about -14) is every synth's gain, read when it opens: `play`, `synth` and programs'
  synth fds. The same file played again: the limiter reduced 0 frames, none late.
- **Deferred (the user, 2026-10-09):** the SDK's building blocks for instruments (band-limited
  oscillators, envelopes, filters, delay lines) wait until an instrument or the pedal work needs
  them; the media player (step 8) comes next.
- **Size:** the image from 1,267,248 to 1,301,904 bytes (`bmds_synth` 32 KB of flash); 236 bytes
  of internal RAM. Per synth: its voices and channels and a 16 KB event queue, in PSRAM.


### The wavetable beside a busy core (2026-11-07, the user's go-ahead): measured, nothing kept

In demo1 the wavetable is 32-39% of core 1. `bench run synth.wavetable.voices busy=1`: 32 voices
321 µs a block alone, ~935 under load. Profiled under load and resolved to instructions: 59% in the
voice loop (`tsf_voice_run`), and in it most samples land just after the two sample loads
(`input[pos]`, `input[nextPos]`) and the output's: the font's samples come from PSRAM (2-3 new
lines a voice a block), and the other core's traffic leaves nothing of them cached. Tried, each
flashed and run (the comparison that counts: four rounds each, one flash before and one after):

| | 16 voices, busy | 32 voices, busy | alone |
|---|---|---|---|
| before | 478-487 µs | 932-939 | 169 / 321 |
| the render path in IRAM, the math always inline, float copies of the pitch's doubles | 469-475 | 920-937 | 167 / 320 |
| the voices' records in internal RAM (a single run) | 451 | 893 | |
| the L1 data cache's own preload of the next voice's samples while one renders (a single run) | 515 | 1,017 | 185 / 356 |

- **None kept:** 1-2%, within a launch's spread; not worth IRAM's 4.5 KB. A single launch of the
  busy bench varies by up to 25% (866 to 1,151 µs for the same build), so only repeated runs over
  flashes say anything here.
- **The ROM's L1 preload (`Cache_Start_L1_DCache_Preload`) made it worse**, alone too: starting,
  waiting for and ending a preload each voice costs more than the miss it hides.
- **What is left:** the samples' latency from PSRAM. A smaller font in internal RAM isn't possible
  (5.7 MB); the levers are where the synth runs (`demo.md` §10: on core 0 the drawing pays) and
  how many voices sound.

## 23. MIDI over the network and as a USB device (design, 2026-10-20)

The user's request (2026-10-20): MIDI over the network (RTP-MIDI), and the board as a USB MIDI
device, so a computer can play the synth. Both add port kinds to §21's router; nothing in the
router, the fds or the ABI changes.

### What is left of MIDI before this

- **USB MIDI host:** built, never tried (no device). Needed with one: in and out, replugging,
  `midi/connect` bringing a keyboard back, and the USB task's priority (§21).
- **Serial MIDI** waits for its circuit (§21).
- **Scheduled output** (`time_ns` on `write()`, reserved): if a sequencer needs it.
- **The synth:** the cold first note-on (about 200 µs more, from flash); MIDI files' whole
  milliseconds (`tml.h`); the instrument building blocks (deferred by the user, §22).

### Facts: RTP-MIDI

- **RFC 6295** carries MIDI in RTP. **AppleMIDI** is the session protocol everyone speaks with
  it: macOS and iOS built in (Audio MIDI Setup's "Network"), Windows through Tobias Erichsen's
  free rtpMIDI driver, Linux through `rtpmidid`. Two UDP ports, control and data (control + 1);
  5004 by convention. Discovery is mDNS: `_apple-midi._udp` with the control port.
- **Session packets** start `FF FF` and a two-letter command: `IN` (invite: version 2, the
  initiator's token, its SSRC, its name), `OK` and `NO` (accept, refuse), `BY` (end), `CK` (clock
  sync: three 64-bit times in 100 µs units, counts 0, 1, 2, started by the initiator every few
  seconds), `RS` (receiver feedback: the last sequence number received, so the sender can trim
  its journal). An invitation goes to the control port, then the data port.
- **Data packets:** RTP (payload type 97, timestamps in 100 µs), then the MIDI command section:
  a header (`B` long length, `J` journal present, `Z` first delta present, `P` phantom status,
  the length), commands with delta times between them, running status allowed, SysEx in
  segments (`F0`...`F0`, `F7`...`F0`, `F7`...`F7`, cancelled with `F4`).
- **The recovery journal** (`J`) lets a receiver repair lost packets. A receiver may skip it by
  its length; Apple's sends one. Sending without (`J` = 0) is what small implementations do
  (the Arduino AppleMIDI library) and macOS takes it. On a switched LAN a lost packet is rare,
  and a stuck note is the cost.
- **Newer:** MIDI 2.0's "Network MIDI 2.0 (UDP)" (MMA, 2024; `_midi2._udp`), in Windows MIDI
  Services. Not now: RTP-MIDI is what the user's machines already speak.

### Facts: the board as a USB device

- **The USB-C is USB-Serial/JTAG's** (`docs/boards/olimex-esp32p4-pc.md`): fixed function, on full-speed PHY 0
  (GPIO24/25). The high-speed controller is wired to the hub's upstream port, so it can't be a
  device.
- **The P4 has a second, full-speed OTG controller** (`USB_WRAP`, TinyUSB's root port 0) and
  two full-speed PHYs. `LP_SYS.usb_ctrl` swaps them (`sw_hw_usb_phy_sel` = 1, then
  `sw_usb_phy_sel` = 1: OTG FS on PHY 0, the USB-C; USB-Serial/JTAG on PHY 1, GPIO26/27).
  ESP-IDF never calls its `usb_wrap_ll_phy_select()`, and its `case 0` falls through into
  `case 1` (no `break`), so selecting PHY 0 through it does nothing: BMDS writes the register.
- **The cost while the swap is on:** the USB-C isn't USB-Serial/JTAG. No serial console there,
  no JTAG, and no automatic reset into download mode for `idf.py flash`. ESP-IDF's console and
  panic output go to USB-Serial/JTAG (`CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG`), now on PHY 1, whose
  pins have no connector (GPIO26 is the PPS output, GPIO27 is free; EXT1 pins 4 and 6), so a
  panic's message is lost. USB-Serial/JTAG's own pad output has to stay off there, so the PPS
  pin keeps working.
- **The way back is always the buttons:** holding BOOT (GPIO35) while pressing RESET (CHIP_PU)
  is a power-on reset, which clears the LP domain, swap included, and the ROM's download mode
  comes up on USB-Serial/JTAG. What a software or panic reset does to the swap (an LP register)
  is to check: if it survives, the bootloader's and the panic's output go nowhere until BMDS
  clears the swap, first thing at boot. BMDS also clears it before every restart
  (`esp_register_shutdown_handler`). `idf.py flash` can't reset the board into download mode
  while the device is on: turn it off first, or use the buttons. UART0 on UEXT is a third way.
- **Another way, with hardware:** a USB connector on EXT1 (GPIO26/27, the second PHY, no swap),
  with PPS moved to another pin, gives a device port and keeps the console on the USB-C. The
  user's call.
- **TinyUSB** does both roles at once on different root ports: the host on root port 1 as now,
  the device on root port 0. `class/midi/midi_device.c` is MIDI 1.0 device class (several
  cables); `class/cdc` gives a serial port. Both are added to the vendored files.
- **USB IDs:** a device needs a vendor and product ID. Espressif gives PIDs under its VID
  (0x303A) free for ESP-based products; pid.codes (VID 0x1209) gives them to open-source
  projects. TinyUSB's examples' 0xCAFE is for testing only. The user's call.
- **Power:** the USB-C is a sink (5.1k pull-downs), right for a device. There is no VBUS sense
  pin; the session-end override (as ESP-IDF does) says VBUS is there, and a computer that isn't
  plugged in is a device not enumerated.

### Network MIDI: the plan

- **A session is a port** (kind `net`), named from the peer's session name; its source is what
  the peer plays, its destination what goes to it. `midi` lists them with the peer's address.
- **The board listens** while `midi/net/enabled` is on, on `midi/net/port` (5004) and the next,
  advertised as `_apple-midi._udp` named `midi/net/name` (default `${HOSTNAME}`), and accepts
  invitations as `midi/net/accept` says (`all`, or `none`). **It invites** too:
  `midi net connect HOST[:PORT]`, and `midi/net/sessions`, a list of hosts invited whenever the
  network is up (as `midi/connect` remembers connections), retried with backoff.
- **On lwIP's thread,** with its raw UDP API (callbacks, `udp_sendto`), not a `NetFlow`
  (network.md §30d): a flow holds receive buffers and caps bulk traffic's transmit descriptors
  while it is open, a heavy price for a listener that is always open and a few bytes a note.
  No task and no stack: a received packet is parsed and routed in the callback (the router's
  lock, a few copies), the clock sync and the timeouts are lwIP's timers, and a session's
  destination ring is drained by a `tcpip_callback` when the router fills it.
- **Sending:** one packet per drain, with every event waiting (delta times of 0 or their
  distance), no journal (`J` = 0) at first. The journal is a later step if stuck notes show up.
  Receiving skips the journal by its length; it is counted, not used.
- **Time:** an event's time is its packet's arrival (`BMDS_CLOCK_MONOTONIC`), as USB's are, plus
  its delta within the packet. The peer's timestamps and the `CK` offset are kept per session
  (shown in `midi status`) for a later dejitter.
- **Ending:** `BY` either way, no `CK` for 60 s, the network down, or `midi net disconnect`. The
  port goes and its connections with it; `midi/connect` brings them back by name.
- **mDNS:** `MDNS_MAX_SERVICES` 1 to 2 (`_ssh._tcp` and `_apple-midi._udp`).
- **Memory:** sessions (`MaxNetSessions` 4) and their rings in PSRAM while they exist; two lwIP
  UDP PCBs; pbufs from lwIP's heap, a packet at a time.
- **Code:** portable, host-tested and fuzzed in `bmds_midi`: `AppleMidiSession` (the session
  state machine, packets in and out, no sockets) and `RtpMidiCodec` (the command section both
  ways, the journal skipped, SysEx segments); kernel glue in `bmds_midi` against `bmds_net`.

### USB MIDI device: the plan

- **On and off at run time** (the user, 2026-10-20: off while developing, on when wanted):
  - `usb device on` swaps the PHY and starts TinyUSB's device on root port 0 (`tud_rhport_init`);
    `usb device off` stops it (`tud_deinit`, both in 0.21's `usbd.c`, to confirm when vendored)
    and swaps back. The computer sees one device leave and the other arrive: USB-Serial/JTAG
    comes back (`/dev/ttyACM*`, maybe renumbered). `usb device` shows the state.
  - **Not kept by default:** it is one setting, `usb/device/mode` (`off` default, or `midi`),
    which the kernel follows live. `usb device on` sets it without saving (sysconf's "not saved"), so
    a reboot (or BOOT with RESET) always brings the console back; `usb device on --save` saves
    it, for a board that should come up as a device.
  - **From the desktop:** a toggle in the control panel's USB page, setting the same value
    unsaved, so it needs no terminal.
  - Turning it off while a DAW is playing ends the cables' ports like an unplug: their
    connections go, and `midi/connect` brings them back next time.
- **The device:** a composite of MIDI (`usb/device/midi-cables`, 1 to 4, default 2: "BMDS 1",
  "BMDS 2" on the computer) and **a CDC serial port with the shell's console on it**, so turning
  it on keeps a console on the same cable. The panic output is still lost (above).
- **Each cable is a port** (kind `usbdev`, "USB device 1"...), there while the computer has
  configured the device: its source is what the computer sends, its destination what goes back.
  `midi connect "USB device 1" synth`, kept by `midi/connect`, and a DAW plays the synth.
- **TinyUSB's task:** the device runs on the same `usb0` task as the host, since TinyUSB's
  device and host stacks each need one context; `tud_task_ext()` and `tuh_task_ext()` from one
  loop, both woken by their interrupts. Sending is deferred to it as the host's is.
- **Memory:** the FS controller's FIFOs are its own; TinyUSB's device buffers (MIDI 4 KB, CDC
  1 KB) in internal RAM only while on.

### Steps

1. **The swap, checked:** swapping and swapping back, then across `reboot` and a forced
   panic (does the swap survive; does the console come back), and BOOT with RESET into the
   ROM's download mode. Recorded in `docs/platforms/esp32p4.md`.
   **Done (2026-10-20):** the swap works live both ways; it **survives `reboot` and a panic**
   (cleared at boot, then); RESET clears it; BOOT with RESET reaches download mode with it set;
   leaving download mode needs RESET (a USB reset keeps the latched boot mode). `esp32p4.md` §4d.
2. **USB MIDI device:** TinyUSB's device classes, `usb/device/mode`, the cables as ports, the
   CDC console. Tried with the user's computer: the device seen, a DAW or `aplaymidi` playing
   `synth`, `amidi` both ways. **Done (2026-10-20):** below.
3. **Network MIDI:** the codec and session portable and fuzzed, the lwIP glue, mDNS, the
   commands and settings. Tried with the user's machines (macOS's Network session, or
   `rtpmidid` on Linux) both ways. **Done (2026-10-20):** below; tried with a peer of our own
   (`tools/bmds-applemidi`), the user's Mac and Windows still to try.
4. **The latency, measured** for both: a note from the computer to the synth's output, against
   `keytone`'s 3 to 4 ms from a local port (§21).

### Decisions (the user, 2026-10-20)

- **The USB-C swap,** not a connector on EXT1; BOOT with RESET is the way back.
- **A test ID** for now (TinyUSB's 0xCAFE vendor; a product ID of our own under it); a real
  one before anything ships.
- **Network MIDI accepts invitations** from the LAN while it is on (off by default), sending
  without a journal at first.
- **Either first;** the USB device (step 1 decides its shape quickly).
- **A patchbay:** a GUI for MIDI and real-time audio connections, as JACK's (§24).
- **Port kinds appended** (ABI): `BMDS_MIDI_NET` 3, `BMDS_MIDI_USB_DEVICE` 4.

### As built: step 2, the USB MIDI device (2026-10-20)

- **Where:** `bmds_input` (beside the host, whose TinyUSB it shares): `usbdevice.cpp` (the
  service, the PHY swap, the descriptors, the console), `usbdevicemidi.cpp` (the cables),
  `bmds/usbdevice.h` (`UsbDevice::init()`, the boot stage `usbdev` after `usb`;
  `UsbDevice::status()`). TinyUSB's device side vendored from the same 0.21.0 release,
  unchanged (`thirdparty/tinyusb/README.md`); root port 0 as a full-speed device in
  `tusb_config.h`. The board says it can (`Board::usbDeviceOnConsole`).
- **Settings:** `usb/device/mode` (`off|midi`, `off`) and `usb/device/midi-cables` (1 to 4,
  2). Not `usb/device` itself: a key can't also lead other keys (`/etc` shows the keys as
  files). `usb device on|off [--save]` sets the mode unsaved unless asked; `usb device` shows the
  state. The control panel's Sound page has a "USB device" section; its row applies without
  saving (a new row flag, `NotSaved`; the row's mark offers Save).
- **A thread of its own, not the host's `usb0`:** TinyUSB's device and host stacks each wait
  on their own queue, and one task can't wait on both without polling. `usbd` (4 KB stack in
  PSRAM, priority 4 as the host's) exists only while the device is on. `tud_task_ext()` returns
  only on a timeout unless `CFG_TUD_TASK_EVENTS_PER_RUN` is set (1 here), so a stop asked for
  by a deferred call is seen. It looks again after 2 ms only while MIDI packets or typed input
  wait for room.
- **The device:** `cafe:b0d5` (TinyUSB's test vendor, the user's choice for now), product the
  board's hostname, serial its serial number, composite (IAD): a CDC serial port ("BMDS
  console") and MIDI 1.0, one interface with its cables ("MIDI 1"... as jack names). On the
  user's Linux PC: `BMDS bmds0`, ALSA's `bmds0 MIDI 1` and `2`, `/dev/ttyACM0`.
- **The cables** are ports `USB device N` (kind `usbdev`, `BMDS_MIDI_USB_DEVICE` 4, appended
  with `BMDS_MIDI_NET` 3) while the computer has the device configured; as the host's: a ring of
  64 events in PSRAM, packed on the device's task; what the computer sends parsed per cable.
- **The serial port's shell:** the computer opening the port (DTR) starts `sh -i` on a counted
  pseudo-terminal (as `/dev/ptmx`'s), a thread (`usbcon`, 4 KB in PSRAM) copying its output to
  the port; closing the port hangs it up; a shell that ends is followed by another while the
  port stays open. Not a login shell: every `sh -l` sources `/cfg/autoexec.sh`, which starts
  the desktop (it did, the first time: "display: in use by the desktop").
- **Found on the board:**
  - **The computer kept the device across a restart:** the shutdown handler swapped back while
    the device was attached, and with D+ pulled up throughout (by the device, then by
    USB-Serial/JTAG) the computer saw no disconnect: `lsusb` still listed `cafe:b0d5` with
    the board on USB-Serial/JTAG. A panic did the same with no handler at all: the controller's
    pad settings outlast the reset. Now D+'s pull-up is forced off (the pull override), held
    20 ms, the pads turned off, then swapped back: before a restart (a shutdown handler,
    registered at boot, with a warning if ESP-IDF's five slots are full) and first thing at
    startup (`ESP_SYSTEM_INIT_FN`, for a panic). The ordinary off does the same through
    `tud_deinit()` and `usb_del_phy()`, then 20 ms.
  - **ESP-IDF's PHY call takes the UTMI PHY** (the host's) for a device unless the speed is
    `USB_PHY_SPEED_FULL`.
- **Tried with the user's PC (2026-10-20):** enumerated at once; `amidi` both ways on both
  cables (note on and off, a controller, a SysEx; the cables kept apart); `midi monitor` on the
  board; `aplaymidi` of `scale.mid` through cable 1 to `synth` (70 events, none dropped; heard
  by the user: to confirm); the serial port's shell (`echo`, `usb device`), closed and gone;
  4 cables live; on and off three times; `reboot` and `reboot panic` while on: the PC got
  USB-Serial/JTAG back each time and the board came up off.
- **Memory:** internal RAM free at idle 214 to 210.8 KB (TinyUSB's device state and buffers,
  static); about 650 bytes more while on (ESP-IDF's PHY context). PSRAM while on: the two
  stacks, the ring.
- **Not checked:** the PPS output on GPIO26 while the device is on (USB-Serial/JTAG's pads are
  off on that PHY then; a scope on EXT1 pin 4 would say); macOS and Windows; the latency
  (step 4).
- **Left:** a crash's message is still lost while the device is on (the crash log keeps it).

### As built: step 3, network MIDI (2026-10-20)

- **Portable, in `bmds_midi`** (host-tested; `rtpmidi_fuzz`):
  - `RtpMidi` (`rtpmidi.h`): an RTP-MIDI packet read (RTP version 2, payload type 97, the
    marker bit ignored, contributing sources and a header extension skipped, the short and
    long command headers) and its commands turned into MIDI bytes for a `MidiParser`: delta
    times dropped, running status carried across packets (the phantom status), SysEx segments
    joined, a cancelled one dropped, the journal skipped. `RtpMidiWriter`: packets of at most
    512 bytes, the long header, no journal, deltas of 0, SysEx pieces in one segment while
    they fit (`F0`...`F0` and `F7`... in the next when not), real-time bytes inside an open
    SysEx, a SysEx cut by a message cancelled (`F4`).
  - `AppleMidi` (`applemidi.h`): the session protocol on a pair of ports, no sockets and no
    clock: accepting (`IN` answered `OK`, or `NO` when refusing or full, on each port),
    inviting (12 tries a second apart, to the control port then its next), `BY` both ways,
    clock sync (the inviter's, 6 at 1.5 s then every 10 s; the round trip and offset kept),
    `RS` at most once a second after MIDI arrives, the end after 60 s of silence, sequence
    gaps counted. 4 sessions.
- **The network's side, in `bmds_net`** (it keeps lwIP private): `NetUdp` (`netudp.h`), a
  kernel service's UDP port on lwIP's raw API, its datagrams given to a callback on the network
  task; `NetStack::callLater()`/`cancelCall()` (lwIP's timers); `NetServices::advertise()`
  (`netservices.h`): two mDNS services (`MDNS_MAX_SERVICES` 2), the SSH server's moved onto it.
- **The service, `NetMidi`** (`netmidi.h`, the boot stage `netmidi`): the protocol on the
  network task with no thread of its own; a thread (`netmidi`, 6 KB of PSRAM, only while on)
  follows the settings, starts and stops the ports, looks up and invites `midi/net/sessions`
  (again 5 s after a failure, doubling to 5 minutes), and applies `midi/connect` when a
  session comes up (settings aren't read on the network task). A session up is a port (kind
  `net`, `BMDS_MIDI_NET`) named as the peer; what the router delivers waits in a ring of 64
  (PSRAM) and is sent by whoever kicks it, holding the core lock. Each event's time is its
  packet's arrival (not its delta or the peer's timestamp: a dejitter is for later).
- **Settings:** `midi/net/enabled` (false), `midi/net/port` (5004), `midi/net/name` (empty:
  the host's name, followed), `midi/net/accept` (`all|none`), `midi/net/sessions`
  (`HOST[:PORT]`, comma separated, 4 kept). The control panel's Sound page has them.
- **Commands:** `midi net` (the service, each session: state, port, peer, name, packets,
  losses, journals, drops, the round trip), `midi net connect HOST[:PORT]`, `midi net
  disconnect N`.
- **Found:**
  - **By the fuzzer in its first 5 minutes:** a peer's clock sync times overflowed the
    offset's signed arithmetic (UBSan); now unsigned, wrapping. Then 10 minutes (8 million
    inputs) and 30 minutes (39 million, two workers) with no fault.
  - **lwIP's mDNS sends no goodbye** when a service is taken back: the PC's avahi showed
    `_apple-midi._udp` after the service stopped, from its cache; the board itself no longer
    answered for it.
  - **The router's connections by name** come from `midi/connect` only when it is applied;
    the first try connected nothing until `midi` ran. Hence the thread's applying it.
- **Tried (2026-10-20), with `tools/bmds-applemidi`** (a peer of our own in Python, both
  roles) on the user's Linux PC over its Wi-Fi: the board advertised (`avahi-browse`); the PC
  inviting: notes, a controller, a program change and a SysEx in (10 events, the SysEx in two
  pieces), the board's notes out; the board inviting (`midi net connect`): MIDI out, the SysEx
  as two segments, `BY` at the end; `midi/net/sessions` inviting by itself, the session ended
  60 s after the peer went silent and up again 2 s after it came back; `accept none` refused;
  `midi/connect "clarke test>synth"`: 24 events into `synth` from the PC; off: `BY`, the ports
  closed, the service withdrawn. Clock sync round trips 1.5 to 20 ms (Wi-Fi). `progtest
  midi`, `files` and `bmds-compat` still pass.
- **Memory:** 1,120 bytes of internal RAM static (the sessions' MIDI sides, kept for the
  router's late kicks; the settings' watchers); about 580 more while on (lwIP's two ports and
  a timer). PSRAM while on: the sessions and their rings (about 6.5 KB), the thread's stack.
  The image grew 15 KB.
- **Not yet:** the user's Mac (Audio MIDI Setup's Network) and Windows (rtpMIDI); the
  journal (stuck notes after a lost packet, if they show); the latency (step 4).

## 24. The patchbay: MIDI and audio connections in a window (outline, 2026-10-20)

The user's request (2026-10-20): a GUI for routing MIDI and real-time audio, as JACK's graph
views (qjackctl's, Carla's). MIDI has its router (§21); audio has no graph yet: every stream and
real-time client sums into its device. So this is three pieces: a public way to see and change
the connections, an audio graph, and the program.

### What a program can't do yet

- **List the ports and connections:** the `midi` command reads the router in the kernel; the
  ABI has `midi_status` for one fd's own port, nothing for the whole. A built-in program uses
  the public ABI only (built-in apps aren't special), so the patchbay needs it.
- **Connect two ports it doesn't own:** `BMDS_MIDI_CONNECT` works from a port's own fd, and
  opening a port to get one makes a reader (a 4 KB ring).
- **Hear about changes** (a keyboard plugged in, a program's port made) without polling.

### The ABI it needs (appended; designed in detail before it is built)

- **A graph fd,** `/dev/patch`: `read()` gives the current graph as records (ports: number,
  kind, media MIDI or audio, direction, channels, name, owner's process; connections: source,
  destination); `poll()` says readable when the graph has changed since the last read (a
  generation count, no polling). Opening it costs nothing until it is read.
- **Connecting by number** on that fd (an op through the existing `*_control` shape, or one new
  call): connect and disconnect any source to any destination, MIDI or audio, kept by name in
  the settings (`midi/connect`, and `audio/connect` for audio).

### The audio graph (the engine's change)

- **Audio ports:** a real-time client names its outputs and inputs (`audio_config` with a flag
  and names, appended); a device's playback is a destination ("dsp0 playback"), and its capture a
  source when capture lands (step 9). Each shared stream (OSS, native rings, `play`) is a source
  too, so a player can go through an effects client.
- **The default doesn't change:** a source with no connections plays to its device, as JACK's
  auto-connect does, so every program today works unchanged.
- **Running a period in graph order:** a client whose input is another client's output runs
  after it in the same period (its `in` is the sum of what is connected, the buffer
  `audio_cycle` already carries, NULL now). Clients that don't depend on each other still run
  side by side on both cores. A cycle (A to B to A) is refused at connect time.
- **The deadline is the period's,** shared by the chain: a long chain of slow clients runs out
  of it; the late counters say which.
- **Memory:** a buffer per connected output a period long, in internal RAM, as `out` is now.

### The program: `patchbay`

- A window of boxes (ports grouped by owner: a device, a program, a network session, a USB
  cable), sources on the right edge, destinations on the left, wires between them: MIDI and
  audio in two colours. Drag from a source to a destination to connect; select a wire and
  Delete (or right click) to disconnect. Laid out automatically; positions kept per name.
- Live: it waits on `/dev/patch` and redraws when the graph changes.
- The toolkit only (`builtin-apps`), a `.desktop` entry, and the keyboard for everything.

### Steps (after §23)

1. The graph fd and connecting by number, MIDI only; `progtest patch`.
2. `patchbay` for MIDI.
3. The audio graph: ports, connections, graph order, `audio/connect`; `progtest rt` extended;
   `keytone` through an effect client as the demo.
4. `patchbay` with audio.

### Decisions for the user (before step 1)

- Shared streams as sources in the graph (routable through effects), or real-time clients only.
- Audio needs capture (step 9) for its inputs to matter beyond client-to-client chains: the
  audio graph before or after capture.

### MIDI first: the design (2026-10-20)

- **The graph fd waits for the audio graph,** so its records are designed once for both media
  (a frozen ABI shaped for MIDI alone would need a second). The patchbay reads the graph as the
  System Monitor reads its counters: through an interface of its own (`PatchSource`) whose
  built-in implementation answers from the kernel's public classes (the router, `Midi`'s
  watchers, sysconf), as the graph fd will; built apart, it would use the fd.
- **The kernel's side:** the router tells of every change of its graph (a port added, removed
  or renamed; a connection made or ended, by hand or by name) and counts them
  (`MidiRouter::generation()`); `Midi::addWatch()` takes up to 4 watchers.
- **The window, `patchbay`** (a built-in program, `bmds_patchbay`; one at a time, a second start
  raises it), as qjackctl's Connections window: the ports with a source listed on the left
  ("From"), those with a destination on the right ("To"), a port with both in each; the
  connections drawn as wires in the band between (horizontal and vertical runs: the painter
  fills, it has no lines), each in the colour of its source. Each row: the port's name, its
  number and kind (`midi3 usb`).
- **Connecting:** drag from a row on one side to a row on the other; or select one on each side
  and press Enter (or Space): it connects them, or disconnects them if connected. Delete
  disconnects the selected pair. Right click on a row: a menu of its connections (each to
  remove) and Disconnect All. Arrows move the selection, Tab moves between the sides.
- **Kept by name:** a connection made adds `SOURCE>DEST` to `midi/connect` (saved), one ended
  takes it out, so the routing survives a reboot and a replug, as the user set it; the default
  `system>wavetable` is a row like any other.
- **Live:** a change of the graph anywhere (a keyboard plugged in, a session up, `midi connect`)
  redraws it.
- **Later, with the audio graph:** audio ports as rows of their own (a second colour), and the
  graph fd.

### As built: the MIDI patchbay (2026-10-20)

- **The kernel:** `MidiRouter::setChanged()` (was `setPortsChanged()`) is told of every change,
  connections and renames included, and only of real ones (an `Exists`, a `NotExist`, an
  auto-connect list that connects nothing new tell nobody); `generation()` counts them
  (host-tested). `Midi::addWatch()`/`removeWatch()`: 4 watchers, called on the changing task.
- **`bmds_patchbay`:** `PatchSource` and `KernelPatchSource` (the router, the watch,
  `midi/connect` kept by name: a connection made adds `SOURCE>DEST` and saves, one ended takes
  it out first, so the setting can't bring it back), `PatchView` (the two columns, wires in
  lanes, one per source, its colour; the selected pair thick; a drag's wire to the pointer; the
  keys; a right click's menu of a row's connections and Disconnect All; a status line), and the
  program (`BMDS_PROGRAM_ICONS`, the service `patchbay`: a second start raises it). In the Apps
  menu (`patchbay.desktop`), its icon `audio-patchbay` (flat-color's flow chart, appended to
  `rom/icons.list`).
- **Found:** a widget made with no parent is never drawn: the window is the root widget, the
  central one its child (the first window was empty, the desktop through it).
- **Tried on the board (screenshots):** `system` to `wavetable` drawn at start; the USB
  device's two cables appearing on both sides as it was turned on; Down, Tab, Enter connected
  `USB device 1` to `wavetable` (the router and `midi/connect` both had it); Delete ended it;
  a second `patchbay` raised the first. The mouse (dragging, the right click's menu) is for the
  user to try. `midi/connect` was put back to its default after.

## 25. The system port and the wavetable synth (design, 2026-10-20)

The user's model (2026-10-20): the built-in synth is like a sound card's FM chip, there as the
default and a reasonable fallback, one synth among those to come, any of which may be "the
system synth". Programs and games write to a **system MIDI out**; a **default route** takes it to
the chosen synth. Names (the user's): `system`, `wavetable`; the `synth` command stays, for more.

- **`system`:** a port the kernel makes at boot, kind `system` (`BMDS_MIDI_SYSTEM` 5, appended),
  a source only. Writing to its file sends from its source (a port of kind `system` with no
  destination does that; nothing else does), so any number of programs write to it and the
  router takes it where the connections say. Reading it shows what they play (`midimon`).
- **`/dev/midi` is `system`'s file,** for ported OSS programs and our own. `midi/default` goes
  (not released: no shim).
- **`wavetable`:** a kernel service (`bmds_synth`), while `synth/wavetable` (bool, true) is on,
  owns a port of kind `system`, a destination only, from boot. Idle, it is the port, a ring of
  256 events (4 KB of PSRAM) and a control thread (PSRAM stack) waiting. The first event opens
  a synth on `synth/font` and a real-time stream on `/dev/dsp`, and starts the audio thread (as
  the `synth` command's: 128 frames, internal stack); 5 s with no events and no voices
  sounding, it closes both, so the audio device's idle stop still comes.
- **The font kept warm:** while `synth/keep-fonts` is on, the control thread loads the font when
  it starts (in the background, at boot) and lets go of it, so the first note doesn't wait for
  the card (0.7 s); the font cache gives it back if memory runs short, like any idle font.
- **The default route is a connection:** `midi/connect`'s default is `system>wavetable`. Another
  synth is chosen by changing it (a setting, later the patchbay); a list without the pair has
  no default route, by the user's choice.
- **Programs that render MIDI files** (`play`, the media player, Open) keep their own synth fd:
  files need seeking, exact timing and the samples. Games are the case for `system`: Doom gets a
  setting for its music (the built-in synth fd, or `/dev/midi`).
- **Timing through the router:** events carry their arrival time and the synth plays them a
  period late, fine live; a program placing notes ahead needs scheduled output (the reserved
  `time_ns`), next when Doom's music goes through `system`.

### Steps

1. `BMDS_MIDI_SYSTEM`, the `system` port, `/dev/midi` on it, `midi/default` gone,
   `midi/connect`'s default; host tests; `progtest midi` (a write to `system` reaching a port
   connected to it).
2. The wavetable service, its setting, the warm font; the control panel's rows.
3. Doom's music setting.

### As built: steps 1 and 2 (2026-10-20)

- **`system`** is midi0, made by `Midi::init()` (kind `system`, `BMDS_MIDI_SYSTEM` 5, a source);
  `/dev/midi` and its `/dev/midiN` take writes as its source's (`MidiFile`'s `_asSource`, for a
  system port with no destination); `Midi::systemPort()`. `midi/default` is gone;
  `midi/connect`'s default is `system>wavetable`. `progtest midi`: a write to `/dev/midi`
  reaching a port connected to `system`, and `system`'s readers.
- **`wavetable`** (`bmds/wavetable.h`, the boot stage after `synth`) is midi1 while
  `synth/wavetable` is on: a ring of 256 events in PSRAM, a control thread (4 KB of PSRAM) for
  good; playing, the synth fd, `/dev/dsp` real-time at 128 frames, and an audio thread (4 KB
  internal) as the `synth` command's. It closes after 5 s with no events and no voices; any
  `synth/*` change closes it too (the next event opens with the new font or gain). The font is
  loaded at the start while `synth/keep-fonts` is on (tried again every 5 s, 6 times, while
  the card isn't there): `mem` shows it cached at boot. `synth status` shows it; the control
  panel's Synthesizer section has `synth/wavetable`.
- **Found on the board:** `Thread::detach()` is the thread's own call (an assert): called from
  the boot stage, every boot panicked and the third went to recovery. The control thread is
  never joined, not detached.
- **Tried:** `midi send system 90 3c 64` played at once (the font warm), idle 5 s after the
  last note-off (the stream closed); `printf '\x90\x40\x50' > /dev/midi` played. Internal RAM:
  about 1 KB less free at idle (the state, the control thread's task).
- **Step 3 waited for a decision:** Doom gives its music to libbmdsgame as a whole MIDI file,
  rendered in the program. Through `system`, a sequencer must send the file's events in time:
  a thread waking for each (about 1 ms of jitter), or scheduled output. The user chose the
  latter (2026-10-20).

### As built: scheduled output and Doom's music through `system` (2026-10-20)

- **Scheduled output (ABI, appended):** an event record written with a `time_ns` is sent at
  that time and carries it as its time, so a synth places it on its sample whatever the
  dispatch costs. A time passed sends it now (the reserved values had been refused); at most
  `BMDS_MIDI_AHEAD_MAX_NS` (60 s) ahead, else `EINVAL`; not before the fd's last scheduled,
  else `EINVAL`; `BMDS_MIDI_SCHEDULED_MAX` (512) held per fd, then a write takes what fits or
  fails with `EAGAIN`, and `poll()` says writable while a record fits; `BMDS_MIDI_CANCEL` (op 4)
  drops what is scheduled. The status struct is unchanged (its size is locked; no count).
- **In the kernel (`MidiFile`):** records are parsed when written (the fd's parser) and queued
  with their time in the fd's queue (512 events, PSRAM, made at the first; 16 fds at once);
  one thread for all, `midiclock` (PSRAM stack, priority 18, made at the first), sleeps on the
  wake timer (`WakeTimer::sleepUntil()`: the hardware timer, not the 1 ms tick) until the
  earliest event is due, sends what is, and is woken early by a new one.
- **Held notes let go:** each fd keeps a bit for every note it has turned on (as sent, now or
  by the clock) and not off; closing it sends their note-offs. **Found on the board:** Doom
  killed mid-song left the wavetable's 32 voices sounding for good (its idle never came); now
  silent, idle 5 s later. Any program that crashes on `system` is covered.
- **The wavetable at the device's period** (240 frames, 5 ms), no longer 128: beside Doom full
  screen it counted 136 late periods in about 30 s at 128 (no slack, the memory bus busy);
  2 in 24 s at the device's. One client no longer forces every stream to 128 frames either.
- **libbmdsgame:** `BMDS_GAME_MUSIC_MIDI_OUT` for `bmds_game_music_play()`: a MIDI file's events
  to `/dev/midi`. `smf.c` walks a Standard MIDI File (format 0 and 1, the tracks merged in
  order, the tempo map, an SMPTE division, SysEx), host-tested and fuzzed (`smf_fuzz`, 10
  minutes, 19 million inputs, no fault); `midiout.c` is a thread writing each event 40 ms ahead
  with its time, waking every 10 ms; the volume scales each channel's volume (controller 7) as
  the file sets it; it resets the controllers and notes at the start, and at the stop cancels
  what is queued and sends all notes off and all sound off. Other files are decoded as before.
- **Doom:** `doom/music` (a program setting, `midi|built-in`, default `midi`: the user's model,
  games playing through `system`); `built-in` is the synth fd in Doom as before. **Tried:**
  Doom's music through `system` to the wavetable (5,439 events, none dropped, 32 voices at
  most), killed and silent; `built-in` with the wavetable idle.
- **progtest:** scheduled events read at their times, carrying them (the worst 31 to 266 µs
  late on the board), a passed time sent now, too far and out of order refused, cancel, a full
  queue (503 held, `EAGAIN`, not writable, writable after cancel); the held note let go at the
  close. **Found:** the board's `progtest` was the card's copy (`/sd0/p0/bin`), a day old:
  earlier "passes" of this session's MIDI checks ran the old test. It is installed from
  `build-host/sdk-examples/progtest.elf` now; the `system` check it hadn't run then needed its
  sink's count fixed.

## 26. The FM synth, the default system synth (design, 2026-10-22)

The user's request (2026-10-22): an FM synth, like a sound card's OPL chip, with a low CPU cost;
**a setting chooses the default system synth, and FM is the default**, since it is wholly built
in: it needs no SoundFont on the card. This is §25's model ("the built-in synth is like a sound
card's FM chip ... one synth among those to come") made literal. The question that led here:
whether a smaller wavetable font could live in `/rom` (`rom.md` §6). None with clean rights
does: the small GM fonts (Scc1t2, GM.sf2, gm.sf2) are Windows' `gm.dls` (Roland's samples),
gzdoom.sf2 has no stated source (CC BY-ND by other accounts), and the free ones are 30 MB and
up. TimGM6mb (GPL-2) could be cut to about 2.7 MB (44.1 kHz samples to 22.05 kHz, 8-bit μ-law,
which the voice loop would decode), kept here as the alternative.

### Not an emulation

An OPL emulator (Nuked OPL3, cycle-exact) computes all 36 operators every sample, playing or
not, gate by gate: right for authenticity on a PC, a large part of a 400 MHz core here. Ours is
**a voice engine with the OPL's semantics**, so OPL instrument banks sound as their authors
meant, at a fraction of the cost:
- **Operators:** a 32-bit phase accumulator; the OPL2's four waveforms (sine, half sine, absolute
  sine, quarter "pulse") and the OPL3's eight, all from one quarter-sine table (256 entries,
  512 bytes) with the chip's own bit tricks for sign, halves and quarters; frequency multiplier
  (MULT: ½, 1-10, 12, 15), total level, key scale level, key scale rate, vibrato and tremolo
  enables, sustain/percussive envelope type.
- **Voices:** 2-operator, FM (modulator into carrier's phase, the chip's scaling) or additive
  (the connection bit); feedback on the first operator (the average of its last two outputs, as
  the chip). 4-operator OPL3 voices (four algorithms) later, with banks that use them.
- **Envelopes** with the OPL's attack, decay, sustain level and release rates (the chip's rate
  tables, scaled from its 49,716 Hz to the output rate), computed every 16 frames and ramped
  between (as the wavetable voice loop does, §22). The vibrato (6.1 Hz) and tremolo (3.7 Hz)
  LFOs are global, as on the chip, also per 16 frames.
- **MIDI on top** (what an OPL MIDI driver adds, here in the engine): 16 channels, program
  change, channel 10's drums (a bank's percussion entries, each with its fixed note), velocity
  (scaling the carrier's level, DMX's curve), pitch bend (RPN 0 for its range, ±2 semitones by
  default), volume (7), expression (11), pan (10: per-voice left/right gains, stereo out as the
  wavetable's), sustain (64), modulation (1: vibrato depth), all notes off, all sound off, reset
  controllers, GM System On. A bank's two-voice instruments (GENMIDI's double-voice flag, with
  its fine tune) take two voices.
- **Not the chip's limits:** 32 voices by default (the synth fd's `max_voices`), not 9 or 18;
  the quietest released voice stolen first; the phase increment from the MIDI note and the bend
  in `float` at note-on and per 16 frames, not F-numbers and blocks.

### Cheap

- **Only sounding voices cost anything;** a voice is freed when its envelope reaches silence.
- **The per-sample work** for a 2-operator voice: two phase adds, two table lookups with the
  waveform's bit operations, the modulation add, two multiplies by the envelopes' levels, and
  a multiply-add into each output channel. About 20-30 cycles; all integer, single-cycle on
  this core.
- **Everything in internal RAM:** the quarter-sine table, the exponent table if the log-sin
  form is used (the chip's: no multiplies; chosen by measurement), the voice states (about
  100 bytes each). The inner loop in IRAM. No PSRAM traffic, unlike the wavetable's samples.
- **Blocks:** rendered 64 frames (or the period) at a time, voice by voice, into an `int32`
  mix converted once to the fd's format.
- **SIMD:** PIE has no gather, so the table lookups stay scalar, and feedback is serial; a
  modulator's block could be computed ahead of its carrier's. Scalar first; PIE only if the
  measurement says it pays (`efficiency-every-trick`).
- **Goal, to be measured:** at most 5 µs a 2-operator voice a 64-frame block (the wavetable:
  about 16), so 16 voices are about 6 % of a core and 32 about 12 %. 4-operator voices about
  twice that.

### The bank

- **Freedoom's GENMIDI** (BSD-3): a complete GM bank in DMX's OP2 format, 128 instruments and
  47 percussion entries, 2-operator (OPL2), 11,908 bytes. Freedoom builds it from SBI files whose
  registers come from OpenBSD's OPL driver. `dist/freedoom` already packages Freedoom 0.13.0; the
  ROM build takes the `GENMIDI` lump out of `freedoom2.wad` (a WAD directory is a few lines of
  Python) and installs `/rom/share/synth/genmidi.op2` with Freedoom's licence in
  `/rom/share/licenses/freedoom`.
- **Read in place** from `/rom` (`Vfs::map()`, as the icons and voices are), so it costs no RAM;
  a bank elsewhere (the card) is read into PSRAM (12 KB).
- **Others, chosen by `synth/fm-bank`:** any OP2 file (DMXOPL, a better-sounding bank of the
  same format, if its licence allows shipping it); libADLMIDI's WOPL format (its many banks,
  4-operator ones among them) later, with 4-operator voices.
- **A bank is untrusted input:** parsed with bounds checks, fuzzed with the other decoders
  (`synth_fuzz`'s fonts, a bank and a MIDI stream played through it).

### The system synth

- **`synth/system`** (new, a string: a MIDI port's name; default `fm`; `""`: no default route):
  the synth `system`'s events go to. It replaces `system>wavetable` as `midi/connect`'s default,
  which becomes empty (not released: no shim). The router keeps the route from `system` to that
  port, and follows the setting live, as `midi/connect`. Being a port's name, it can be any
  destination: `wavetable`, `fm`, a USB synth or a network session (§23), a future synth
  program's port. `midi/connect` can still add other routes from `system` (to a monitor or a
  second synth); the default one is set only here (`sysconf.md` §13: one way to set a thing).
- **`fm`:** a kernel service like `wavetable` (§25): while `synth/fm` (bool, default true) is
  on, a port of kind `system`, a destination only, from boot; idle, the port, its ring of
  events (4 KB of PSRAM) and a control thread waiting; the first event opens an FM synth and a
  real-time stream on `/dev/dsp`, at the device's period; 5 s with no events and no voices
  sounding, it closes both. Its own settings: `synth/fm-bank` (default
  `/rom/share/synth/genmidi.op2`) and `synth/gain` shared with `wavetable` (one gain for the
  system's MIDI sound; the mixer window shows it, §17).
- **`wavetable` stays** (`synth/wavetable`, the user's choice of a real font). Its warm font
  (§25: TimGM6mb loaded at boot while `synth/keep-fonts` is on, 5.7 MB of PSRAM) is loaded only
  while `wavetable` is the system synth; otherwise its first note loads the font (0.7 s).
- **Programs' own synth fds** (`play FILE.mid`, Open, libbmdsgame's built-in music): an appended
  field of `bmds_synth_config_t`, `engine`: `BMDS_SYNTH_ENGINE_DEFAULT` (0; the system synth's
  engine when it is `fm` or `wavetable`, else FM), `BMDS_SYNTH_ENGINE_WAVETABLE` (1),
  `BMDS_SYNTH_ENGINE_FM` (2). With FM, `font` is a bank's path (NULL: `synth/fm-bank`).
  Programs built before see `engine` 0 (their `size` is shorter), so they follow the system
  synth: MIDI files play from the ROM on a board with no card. `bmds_synth_info_t` gains the
  engine (appended).
- **`synth`** (the command) gets `-e fm|wavetable`; `synth status` shows both services and
  which is the system synth. The control panel's Synthesizer section: the system synth (a list
  of the destination ports), `synth/fm`, `synth/fm-bank`, beside the wavetable's rows.
- **angel** needs nothing: `play()` and the live notes write to `/dev/midi`, which is `system`.

### In the code

- **`SynthEngine`**, an interface over what `Synth` does now (events at frames, render, the
  voice limit, the counters); `Synth`'s SoundFont engine and the new `FmSynth` behind it, in
  `bmds_synth`; `SynthFile` and the services take either. `FmSynth` and `Op2Bank` are portable,
  host-tested like the rest of the synth.
- **The sample rate:** the output's (48 kHz on the board); the chip's tables are scaled once at
  open for it.

### ABI (appended when built)

`bmds_synth_config_t.engine` and its constants, `bmds_synth_info_t`'s engine; the settings
`synth/system`, `synth/fm`, `synth/fm-bank`; the `fm` port's name; `synth -e`; the bank's path
in `/rom`. `midi/connect`'s default changes before release.

### Budget

- **Flash:** the engine about 10-20 KB (the inner loop 1-2 KB of it in IRAM); the bank 12 KB in
  the ROM.
- **Internal RAM:** about 4 KB while playing (the table, 32 voice states); idle, the control
  thread's task only (its stack in PSRAM, as `wavetable`'s).
- **PSRAM:** the event ring (4 KB); none for the bank in `/rom`. Against the warm wavetable
  font's 5.7 MB, which the default no longer loads.
- **CPU:** the goal above; measured per voice per block on the board, beside the wavetable's.

### Testing

- **Host:** an operator's pitch (zero crossings of a sine at MULT 1 and 2, with a bend); the
  envelope's times against the OPL's rate tables; each waveform's shape; feedback's stability;
  velocity, volume, expression and pan; the drum channel's fixed notes; sustain; stealing at
  the voice limit; the double-voice instruments; the OP2 parser on the real bank and on damaged
  copies (fuzzed). A host tool renders a MIDI file to WAV, so the bank can be heard on a PC
  before the board; an OPL emulator (ymfm, BSD-3) may be a test-only reference for the spectra
  of a few instruments, never shipped.
- **Board:** CPU per voice per block (2-operator; later 4); 32 voices with Doom's music through
  `system` and no late periods; `play scale.mid` and the piano and snake examples through `fm`;
  no card at all, MIDI still sounding; switching `synth/system` live; the user listening.

### Steps

1. **The engine on the host:** `FmSynth`, `Op2Bank`, the tests, the fuzzing, the WAV tool; the
   two banks in `thirdparty/opl-banks/` (below); the voice loop's bench on the board.
2. **`SynthEngine`** and the synth fd's `engine` (appended), `synth -e`, `play` following the
   system synth; `progtest synth` for FM.
3. **The `fm` service** and `synth/system` (the router's route, `midi/connect`'s default
   emptied), `synth/fm`, `synth/fm-bank`, the wavetable's warm font only as the system synth;
   the control panel's rows.
4. **The ROM** (the banks and their licences) and the board's measurements; the user listening.
5. **Later:** 4-operator voices and WOPL banks; PIE if measured worthwhile.

### Decided (the user, 2026-10-27)

- **The chip's arithmetic (option A):** the operator works as the OPL does, in the log domain: a
  quarter log-sin table (256 entries) gives the wave's attenuation, every other attenuation is
  added to it (total level, key scale level, the envelope, tremolo, and the MIDI side's velocity,
  volume and expression folded into one per-voice figure each 16 frames), and an exponent table
  (256 entries) turns the sum into a sample, with a shift for the octaves. No multiply in the
  operator: two lookups and an add, the stepped attenuation that is part of the OPL's sound.
  Only the pan's two gains multiply, once per voice sample into the mix. Not the chip's output
  converter (its coarse floating-point DAC): the goal is a light synth, not grit. Chosen for
  the lowest system cost; measured (below) against the plan's 5 µs.
- **Two banks, both in the repository and the ROM** (12 KB each, the same OP2 format), in
  `thirdparty/opl-banks/`, staged as `/rom/share/synth/*.op2` with their licences in
  `/rom/share/licenses/`:
  - **DMXOPL3** (`dmxopl3.op2`; MIT, "DMXOPL3 by Sneakernets", the author asking for credit,
    <https://github.com/sneakernets/DMXOPL>, the repository's `GENMIDI.op2` at e83c144,
    2018-07-13, the newest; its `GENMIDI - Vanilla.op2` is tweaked for DOS's DMX driver, which
    we aren't). Made to sound like a Sound Canvas, it uses the OPL3's eight waveforms (square,
    "camel" sine...), so all eight are in the first engine, not later.
  - **Freedoom's GENMIDI** (`freedoom.op2`; BSD-3), taken from Freedoom 0.13.0's
    `freedoom2.wad` by `tools/import-opl-banks`, which reads the release zip `bmds-dist`
    already caches. **Found:** it is a relative of DMXOPL3, not the OpenBSD-derived OPL2 bank
    §26 assumed: 110 of its 175 instruments are DMXOPL3's byte for byte, and it uses the OPL3
    waveforms too. Both are in the repository for the listening; if they sound alike, only
    DMXOPL3 (the newer) goes in the ROM.
  - **The default is chosen by ear:** the host WAV tool renders the same files through both,
    for the user; the expectation is DMXOPL3. `synth/fm-bank` takes any OP2 file (the card's
    too), so either, or another, is a setting away.
- **One service, two instances:** `wavetable.cpp`'s service (the port, the ring, the control
  thread, the idle close, the stream) becomes a `SynthService` over a `SynthEngine`, run as
  `wavetable` and as `fm`; `synth status` and the control panel read either the same way.
- **Measured early and often** (`devplan/bench.md`): `bmds_synth` gets a `benchsynth.cpp` in the
  `bench` table, tagged `audio` where it sounds:
  - `synth.fm.voice`: one 2-operator voice's 64-frame block (cycles and µs), by waveform, with
    and without feedback, FM and additive: the inner loop alone, step 1, before the rest is
    built on it;
  - `synth.fm.voices` and `synth.wavetable.voices`: 1, 8, 16 and 32 voices sustaining one note
    each through each engine (µs a block, the share of a core), so the two compare on the board;
  - `synth.fm.song`: a MIDI file rendered as fast as it goes (the real mix of attacks, releases,
    drums), its cost a second of sound, for both engines;
  - the host's `tests/host/` bench of the same voice loop, to see a change's effect before the
    board.
- **The wavetable's font is loaded at its first note** (no warm font at boot when it isn't the
  system synth, as planned), and **a notification tells the user** when that load came from the
  card (not the font cache): "Wavetable synth: loaded TimGM6mb.sf2 (0.7 s)", posted by the
  kernel (`Notifications::post`, owner 0) as the load ends, so the hiccup has an explanation.
  Not for the `fm` engine (its bank is mapped) nor a load the cache answered.

### Measured first (2026-10-27): the voice loop on the board

`bench run synth.fm.voice synth.fm.voices synth.wavetable.voices`, and a temporary
`synth.fm.exp` of the loop's forms in isolation (one 2-operator voice, sine and sine with
feedback 3, a 64-frame block, the core at 360 MHz):

| What | µs a block |
|---|---|
| The engine as first written (separate passes, log-sin and exponent per sample, stereo mix) | 17.2 a voice (32: 562) |
| The wavetable, TimGM6mb's organ | 9.9 a voice (32: 318) |
| The first engine's loops alone (no ticks) | 13.9 |
| One fused loop (modulator, carrier, mix) | 11.3 |
| The same, two voices interleaved / unrolled 2 or 4 / tables in TCM or L2 RAM | 11.2-12.1 (no gain) |
| Full-period log table (sign in it, doubled domains), a mono add | 8.3 |
| Full-period linear table (the chip's own levels) times a gain, a mono add | 5.7 |

- **Found:** the core issues one instruction a cycle at best and managed about 0.8 here; the
  log form is about 50 instructions a voice-sample (two dependent table loads an operator, the
  mirroring, the sign, the shift by the attenuation's octave), so §26's "20-30 cycles" was wrong
  by about 2x. Where the tables live doesn't matter (flash rodata, L2 RAM and TCM within 5 %;
  TCM the slowest), nor does interleaving voices: it is instruction-bound, not latency-bound.
- **The levers:** full-period tables (no mirroring or sign per sample), one fused loop, and
  voices added into a mono buffer per MIDI channel (3 instructions, not a stereo multiply-add's
  8), the pan applied per channel per block. With the log form that is about 8.3 µs; with a
  linear table and one multiply an operator, 5.7 µs: the plan's goal, about 60 % of the
  wavetable's cost, with no PSRAM traffic.

### Decided: the linear form (the user, 2026-10-27)

The user listened to three of Freedoom's songs rendered both ways (`bmds-synthwav`, the log form
and the linear one) and chose **the linear form**: the cheaper one, a reasonable trade. Measured
between them: the same loudness (within 0.1 dB), the spectra 0.07-0.30 dB apart at the median in
1/3-octave bands (0.8-1.5 dB at the 95th percentile); the samples drift apart, as FM's feedback
makes any difference grow, but not the sound. This replaces "the chip's arithmetic (option A)"
above:

- **Waveforms:** `FmTables::Waves`, the eight waveforms' periods (1024 entries each, 16 KB of
  rodata, made at compile time from the log-sin and exponent tables as the chip makes them: its
  shapes exactly, its ones' complement negative halves included), doubled, so a level adds to a
  phase's byte offset with no shift.
- **Gains:** the attenuations are still added in the chip's units (envelope, total level, key
  scaling, tremolo, the MIDI volume) and turned into a gain each tick by the chip's exponent
  table; the gain ramps over the tick. Lost: the chip's coarser rounding of quiet samples.
- **The loop:** one per voice and block, by feedback and connection (4 instances, 2 KB): a load and
  a multiply an operator, the voice added into its MIDI channel's sum; each channel panned into
  the mix once a block. The ticks are worked out first and the block rendered in one call.
- **The LFOs** from a chip-sample counter moved on each tick (no 64-bit division).

**Measured on the board** (`synth.fm.voices`, 360 MHz, a 64-frame block of 1,333 µs):

| Voices | FM, log form | FM, linear | Wavetable (TimGM6mb) |
|---|---|---|---|
| 1 | 24.8 µs | 19.0 µs | 12.3 µs |
| 8 | 145.9 | 76.0 | 81.3 |
| 16 | 290.6 | 140.5 | 160.5 |
| 32 | 562.3 | 269.2 (20 % of a core) | 318.0 (24 %) |

About 8.0 µs a voice (the wavetable's 9.9, and no PSRAM traffic) and 8 µs a block whatever the
voices. Where the rest goes: the loop is about 5.7 µs of the 8; the envelope's tick (about 150
instructions, four a block) is 2.4. **Ticking every 32 frames** measured 6.85 µs a voice (15 %
less), at the cost of fast attacks and decays ramped over 0.67 ms rather than 0.33: not taken,
for now; a knob if the CPU is needed.

**SIMD (PIE):** not now. The voice loop's work is two table lookups a sample, and PIE has no
gather; vectorizing across voices would mean computing the waveforms rather than reading the
chip's, a different sound again. The block-level loops (the channels' pan, the float conversion)
vectorize, but are a few µs a block. Looked at again if the fixed cost matters.

### Levels (the user, 2026-10-27)

Balanced against TimGM6mb at `synth/gain`'s default (-10 dB): the FM synth's calibration is
+13 dB over the chip's level (a full voice at -18 dBFS), measured on the three songs (they were
4.8 to 11.1 dB quieter at the same gain). At -10 dB: FM -19.6, -21.9, -26.6 dBFS RMS, peaks -5.5
to -8.6; TimGM6mb -21.8, -22.2, -22.5, peaks -3.3 to -5.7. Neither clips: TimGM6mb's clipping
seen first was `bmds-synthwav` rendering at 0 dB; it now defaults to synth/gain's -10.

### As built: step 1 (2026-10-27)

`FmSynth` and `Op2Bank` (portable, `bmds_synth`), `FmTables`; the banks in
`thirdparty/opl-banks/` with `tools/import-opl-banks`; `bmds-synthwav` (`tools/synthwav`,
built in `build-host`); the benches `synth.fm.voice`, `synth.fm.voices`,
`synth.wavetable.voices` (`benchsynth.cpp`); host tests (`tests/host/fmsynth.cpp`, 11 cases);
`fmsynth_fuzz` (a bank and a MIDI stream on a configuration the input picks): 10 minutes, 24,353
inputs (each seconds of sound under ASan and UBSan), no fault, no leak, every sample finite.
Next: step 2, `SynthEngine` and the synth fd's `engine`.

### As built: step 2 (2026-10-27)

- **`SynthEngine`** (`bmds/synthengine.h`, portable): the interface both synths are (`Synth`,
  `FmSynth` derive from it), with the configuration, events, counters and limits that were
  `Synth`'s (`Synth::Config` and the rest still name them), `kind()`, `presets()` and
  `instrumentBytes()`.
- **`SynthEngines`** (`synthfile.h`, the kernel's): `resolve()` (`Default` with a file named is
  that file's kind by its first 8 bytes, `#OPL_II#` FM, else the wavetable; with none, the system
  synth's: FM until step 3 reads `synth/system`), `defaultInstruments()` (`synth/font`, and the new
  **`synth/fm-bank`**, default `/rom/share/synth/dmxopl3.op2`), `open()` (a font shared as before;
  a bank mapped in place with `Vfs::map()`, else read into PSRAM, 64 KB at most), `close()`.
- **The synth fd** plays an engine (`SynthFile::Config::engine`, resolved at open); **ABI,
  appended:** `bmds_synth_config_t.engine` (offset 28; 28 bytes to 32), `bmds_synth_info_t.engine`
  (offset 200; 200 bytes to 208), `BMDS_SYNTH_ENGINE_DEFAULT`, `_WAVETABLE`, `_FM`; the size locks
  carry the old sizes beside them (`docs/ABI.md` §4). A program built before passes the shorter
  struct: engine 0, and its font named keeps it on the wavetable.
- **MIDI files** (`play`, Open, `audio_decode`): `MidiDecoder::setSynths()` hooks take an engine;
  the kernel's open the system synth's (FM). **`synth -e fm|wavetable`** (`-f FILE` a font or a
  bank). The wavetable service asks for the wavetable. The Settings app's Synthesizer section has
  `synth/fm-bank`.
- **The ROM** has `share/synth/dmxopl3.op2` and `share/licenses/dmxopl3/LICENSE` (Freedoom's bank
  only in the repository: the same sound on the songs tried).
- **Found (a bug, fixed):** a fast decay overshot the sustain level by up to a tick's steps (at the
  fastest rate 66 units, 12 dB): DMXOPL3's square lead played 12 dB low. The chip stops within a
  step of it; now the level is set to it. Host test added; Freedoom's songs barely moved (the
  calibration stands: FM -22.5 dBFS on average, TimGM6mb -22.2).
- **Tried on the board:** `progtest synth` (the old struct and a font: wavetable; FM on the ROM's
  bank, 175 presets, 0 bytes of RAM for it; default: FM; engine 3 refused; a SoundFont as a bank:
  EIO), `progtest mididecode` and `play scale.mid` through FM.

### As built: step 3 (2026-10-27)

- **One service, run twice** (`synthservice.cpp`, `bmds/synthservice.h`, in place of
  `wavetable.cpp`): `SynthServices::init()` (the boot stage `synths`) starts `fm` (midi1, while the
  new **`synth/fm`** is on, default true) and `wavetable` (midi2, `synth/wavetable`), each a port, a
  ring of 256 events and a control thread; `status(kind)`. The audio thread, idle close and late
  counting are as §25's.
- **`synth/system`** (new, default `fm`; `""` none), read by `Midi::applySettings()`: the route
  `system>`target is added to `midi/connect`'s pairs, and a change takes the old route away
  (unless `midi/connect` names it too: the router keeps connections it made). A second watcher
  follows it; the services call `applySettings()` after any `synth/*` change. **`midi/connect`'s
  default is now empty.** `SynthEngines::systemKind()` follows it (`wavetable` the wavetable,
  anything else FM), so `play FILE.mid` and programs' default synth fds go with it.
- **The warm font** is loaded only while the wavetable is the system synth (and `synth/keep-fonts`
  is on); idle at boot, no SoundFont is loaded now (`mem`: fonts 0, where TimGM6mb's 5.97 MB was).
  Chosen live, the font loads at once (in the background); it stays cached after (a cache:
  given back when memory runs short).
- **The notification:** when the wavetable's synth took 200 ms or more to open (its font loaded
  from the card), a low-urgency, transient notification from the kernel says "Wavetable synth:
  Loaded TimGM6mb.sf2 (0.5 s) for its first note."
- **`synth status`:** the wavetable's line (as before), then `fm`'s, then `system: fm
  (synth/system)`. The Settings app's Synthesizer section: the system synth (FM, wavetable or
  none), `synth/fm`, `synth/fm-bank`, `synth/wavetable`, then the font, gain and keep rows.
- **Found on the board:** the wavetable's control thread overflowed its 4 KB stack (a panic, the
  board reset) loading the font on its first note through `SynthFile`, `SynthEngines` and
  `SoundFonts`: measured 4,244 bytes; 6 KB now (PSRAM), 1.9 KB to spare.
- **Tried:** at boot `system>fm`, both ports, no font; notes to `system` and `/dev/midi` played by
  `fm` (4 voices: the piano's two each), idle 5 s after; `synth/system` set live to `wavetable`
  (the route moved, the first note loaded the font, the notification shown), to `""` (no route),
  back to `fm`; `progtest midi` and `synth` pass. The settings were put back to their defaults.

### Games' music too quiet through FM (the user, 2026-10-27)

The user heard Bricks' and Doom's music through `system` to `fm` at a very low volume. Found:

- **The level curves differed between the engines.** TinySoundFont takes a note's velocity as an
  amplitude (`20 log10`) and the volume and expression's product cubed; the FM synth had GM's
  square law on all three, so a velocity of 64 was -12 dB, not -6. The FM synth now uses
  TinySoundFont's curves (`FmTables::LevelAtt` is `20 log10`; volume and expression three times
  it), so a song's balance and a game's volume sound alike through either engine. Calibration
  checked again over all 35 of Freedoom's songs and Bricks': FM minus TimGM6mb is +0.4 dB at
  the median (from -7.4 to +5.4 by song: the banks' instruments differ), so +13 dB stands.
  TimGM6mb's peaks reach +2.6 dBFS on some at -10 dB (it clips there); FM's -2.2 at most.
- **The games' music volume was cubed.** libbmdsgame's MIDI out (`midiout.c`) scaled controller 7
  by the game's music volume, which the synths cube: Bricks' 0.6 was -13 dB, Doom's default
  (about half) about -16 dB, where the game's sounds and its decoded music take the same volume
  as an amplitude. Now controller 7 is scaled by the gain's cube root: 0.6 is -4.4 dB, a half
  -6 dB. Bricks and Doom rebuilt (`bmds-dist build blocks doom`) and their programs copied to
  the card (the old ones in `/sd0/p0/claude/backup`).
- **Still quiet overall:** MIDI music at `synth/gain`'s -10 dB sits around -22 dBFS RMS (Bricks'
  -28), 8-14 dB below a mastered MP3. The -10 dB is TimGM6mb's headroom; louder needs a limiter
  on the synths' output (next, if the user wants it).

### The limiter and a louder default (the user, 2026-10-27)

- **`SynthLimiter`** (`bmds/synthlimiter.h`, portable), at the end of both engines' `render()`, so
  every path has it (the services, synth fds, MIDI files): a frame whose larger channel would pass
  -1 dBFS is turned down to it at once; the gain comes back with a 50 ms time constant. While the
  gain is 1, a block's peak is scanned first (`fabs.s`, `fmax.s` a sample) and nothing more is done
  under the ceiling. `SynthEngine::Stats::limited` counts the frames it turned down; `bmds-synthwav`
  prints the share.
- **Found:** a gain stepped toward 1 in a float stalls short of it (at 0.99994, steps under an ulp):
  it would have multiplied every sample for good. The gap to 1 is kept instead, shrinking by a
  factor, set to 0 under 1e-5.
- **`synth/gain`'s default is -4 dB** (was -10). Over the 36 songs: FM's median -16.0 dBFS RMS
  (was -22), TimGM6mb's -17.4; peaks at -1 dBFS at most. What the limiter takes (the song's level
  against +6 dB without it): FM 0.0 dB at the median, 0.4 at worst; TimGM6mb 0.0 at the median,
  0.5 at the 90th percentile, 3.2 at worst (`d_dead`, which clipped at -10 already). Bricks' music
  through FM: -25.5 dBFS RMS.
- **Its cost on the board:** an idle synth's block 8.0 to 10.8 µs (the first version, a frame at a
  time, was 15.8: the block scan was the fix); 32 FM voices 264 µs, as before.

### As built: step 4, the board's measurements (2026-10-27)

- **Doom's music through `system` to `fm`** (its attract mode, 45 s a run, `synth status` and
  `stats synth*`): first, 5 late periods in 40 s, the synth's render 612 ‰ of real time on average
  and 1,225-1,715 ‰ at worst (slower than real time); in a second run, with PSRAM nearly full (the
  wavetable's 6 MB font cached), 319 late in 45 s. The wavetable beside the same Doom: 0 late,
  332 ‰ on average, 509 ‰ at worst. Alone (the bench) FM was the cheaper (20 % of a core for 32
  voices, the wavetable's 24 %): Doom made FM three times slower, the wavetable a third slower.
- **A load to measure with:** `bench run synth.fm.voices busy=1` (and `synth.wavetable.voices`):
  a task on the other core copying 4 MB of PSRAM round and round, a game's memory traffic made
  repeatable. 32 voices: FM 273 µs → 1,508 under it, the wavetable 332 → 1,190.
- **Tried, not the cause:** the waveform tables in PSRAM rather than flash (no change, either way:
  dropped, no copy); in internal RAM (16 KB of it could not be had beside Doom: FM's audio thread
  then failed to start, 808 times).
- **The fix: the FM synth's state (its voices, channels and mix: 1,920 bytes and 112 a voice,
  5.5 KB for 32) in the TCM** (`MemSpace::Fast`, 7.7 KB free), else internal RAM. No cache stands
  between: the cores share one L1 data cache, which the other core's traffic empties, and the
  state is what every sample touches. `busy=1`: 1,508 → 1,200 µs (the wavetable's 1,190); alone
  273 → 292 µs (the TCM a little slower than a hit in the L1). **Beside Doom: 1 late period in
  45 s, 316 ‰ on average, 886 ‰ at worst** (the wavetable: 0, 332, 509). It also keeps FM's 5.5 KB
  out of the internal RAM, which Doom leaves at 17 KB free.
- **Found:** a saved `midi/connect` of `system>fm` (made in the patchbay, the user's) kept `fm`
  connected whatever `synth/system` said: switching to the wavetable played both. Told the user.
- **The services' rings 256 → 1,024 events** (16 KB of PSRAM each): a file's start comes at once
  (each channel's program and controllers, a player's resets) while the synth and its stream open;
  the media player's first Freedoom song dropped 61 there.

### FM beside a busy core, again (2026-11-07, the user's go-ahead)

`demo.md` §10 left FM at 35-42% of core 1 in demo1's busiest section, "several times what its
instructions should take", and the waveforms in internal RAM hadn't helped. Measured with
`bench run synth.fm.voices busy=1` (each change flashed and run alone):

| | 1 voice | 8 | 16 | 32 (29 sounding) |
|---|---|---|---|---|
| before, busy | 43 µs | 170 | 365 | 663 |
| the voice loop, tick and block in IRAM (`BMDS_HOT_ATTR`) | 43 | 173 | 370 | 675 |
| a sine in the TCM for every waveform (an experiment: the wrong sound) | 38 | 127 | 228 | |
| the three most used waveforms in the TCM, the state in internal RAM | 60 | 180 | 318 | 510 |
| and a list of the sounding voices | 48 | 166 | 298 | 481 |
| the same without IRAM | | 198 | 353 | 569 |
| alone (no load), before → after | 21.4 → 17.8 | 72 → 71 | 130 → 132 | 201 → 204 |

- **What it waited on: the waveforms**, read every sample through the L1 data cache the other
  core's traffic empties (~38 lines an operator a block). The TCM has no cache in front of it, so
  it can't be emptied; it holds 8 KB, not 16. So the TCM now holds the waveforms the bank uses most
  (counted at `open()`; DMX's and Freedoom's: sine, absolute sine, half sine, about three quarters of
  the lookups), whole, the same loop reading them; the rest stay in internal RAM. The state (the
  voices, read once a block) moved out of the TCM to make room.
- **The state's cost in internal RAM was its scans:** each block looked at every voice's `active`
  flag, a cache line a voice, a miss each beside a game (1 voice 43 → 60 µs). A list of the
  sounding voices (`live`, a byte each) is visited instead; output identical (integer sums).
- **The mix and sum in the TCM too: slower** (16 voices 318 → 352 µs, alone 132 → 140): a TCM read
  is slower than an L1 hit, and these are written every sample, so they stay in the state. The TCM
  is for what is read every sample and can't stay cached.
- **IRAM for the code: kept, measured twice.** First alone it gained 5-10%; with the waveforms in
  the TCM, taking it away cost 16% (16 voices 298 → 353 µs). 4.9 KB of internal RAM, always.
- **In demo1 with FM** (`-F`, 60-90 s in): core 1 75% busy, FM 29% of it, the presenter 45%.
  (`demo.md` §10 had FM at 35-42% in drop B, not this window: the bench is the comparison.)

Step 5 (later): 4-operator voices and WOPL banks; PIE only if a measurement asks.

### The patchbay sets the system synth (the user, 2026-10-27)

A connection from `system` in the patchbay is the system synth: connecting `system` to a port
sets and saves `synth/system` to its name (the router's route follows, the old one goes) and takes
any `system>...` pair out of `midi/connect`; disconnecting it from the system synth empties
`synth/system` (no default route), and a pair `midi/connect` kept for it goes too.
`KernelPatchSource` does it; other connections are kept in `midi/connect` as before. The user's
`midi/connect` of `system>fm` (which kept `fm` connected whatever `synth/system` said) came from
the patchbay before this. **Tried on the board** (the patchbay by its keys): Tab, Down, Enter
connected `system` to `wavetable` (`synth/system` saved `wavetable`, `midi/connect` emptied,
`midi0 > midi2`); Enter again disconnected it (`synth/system` empty, no route); Up, Enter
connected `fm` (`synth/system` `fm`). The user's settings were put back after.

### More efficient (the user, 2026-10-27)

- **`synth.song`** (new bench): a MIDI file rendered as fast as it goes through both engines (FM on
  the ROM's bank, the wavetable on `synth/font`): µs a second of it, and the voices sounding on
  average. `file=` names it. The sustained-voice benches miss what songs do (attacks, releases).
- **Measured first** (Freedoom's MAP01, `d_runnin`, and Doom II's title, `d_doom2`): FM 199.5 and
  202.1 ms a second of music (20 % of a core) with 27 voices on average, near the 32; the
  wavetable 148.6 (19.5 voices) and 219.3 (31.5). A song's profile (host, callgrind): the voices'
  loops 56 %, the block's mix, pan and conversion 21 %, the ticks 18 %. FM kept more voices alive
  than the wavetable: DMXOPL3's releases are long, and a voice ran to the chip's 94.5 dB.
- **Silent operators:** from 78 dB on (`SilentAtt`, 416) an operator's gain is 0 (its output
  rounded to nothing already); a gain under 16 with no step to take counts as silent. A block
  where a voice's modulator is silent renders its carrier alone (`renderCarrier`); a voice silent
  the whole block is skipped (its phases moved on). A voice whose audible operators are silent for
  good (a falling stage, past 78 dB on the envelope and total level) is freed.
- **The fade at 48 dB** (`FadeAtt`, 256): a releasing or percussive voice 48 dB down on its
  envelope, total level and velocity (what can't change) gets all sound off's quick release (a few
  milliseconds, no click: host-tested) and is freed. Freedoom's songs: voices 25.3 → 20.7 and
  26.7 → 24.8 on average, notes stolen at the limit 1,164 → 424 and 2,163 → 1,591, every
  1/3-octave band within 0.04 dB (thresholds of 78, 60 and 48 dB tried; velocity alone changed
  little). Held, sustaining notes are never faded.
- **Smaller:** vibrato's step without a division a tick (1 / the F-number kept); the limiter's peak
  scan folded into the float conversion.
- **On the board now:** `d_runnin` 168.5 ms a second (-16 %, 20.5 voices), `d_doom2` 193.5 (-4 %,
  24.5 voices): a voice costs about what a wavetable voice does on a song, and fewer are kept.
- **Left, each a choice:** ticking every 32 frames (the ticks are 18 %: about -9 %, fast attacks
  ramped over 0.67 ms); a stereo mix pass per pan rather than per channel (channels sharing a pan,
  as most do, share one: about -5 %). PIE still can't help the loop (two lookups a sample).
- **Then (the user's yes, 2026-10-27): ticks every 32 frames, and a pan pass per pan.**
  - `TickFrames` 32 (0.67 ms). **Found, by it:** gains in Q15 stepped by a sixteenth (now a
    thirty-second) of the gap, so a step under one was nothing and a slow change at a low level
    lagged (a decay 11 % slow at 32). Gains are Q31 now: steps keep their fractions, and a level
    times a gain is one `mulh` (the product's high word; the waveform tables at four times the
    chip's levels) where it was a multiply and a shift.
  - **Found, a bug since step 1:** `advance()`'s check for an operator off at 504 ran in the attack
    too, and an attack starts at 511: a slow one (rates under about 22) was still above 504 after
    its first 16-frame tick and taken for gone, so **strings and pads never sounded**. The 32-frame
    tick happened to land below it, which showed it (Doom II's title: 24.8 voices became 30.8, its
    spectrum 3.3 dB apart at the 95th percentile). The attack no longer goes off; host test added.
  - **The mix by pan:** the voices sorted by their channel's pan gains, not the channel: channels
    sharing a pan (most are at the centre) are summed together and panned once; mono, one pass.
  - **On the board:** `d_runnin` 134.2 ms a second of music (168.5 before: -20 %, 20.6 voices; the
    wavetable 148.5), `d_doom2` 183.5 with its pads now playing (30.5 voices; the wavetable 219.3):
    about 6.0 ms a voice a second, from 7.9. A sustained voice 7.3 µs a block (from 8.0). Beside
    Doom: no late period in 45 s, 185 ‰ on average (from 316), 829 at worst.
  - **Voices:** Doom II's title is dense (long double-voiced pads): 32 voices, 2,961 notes stolen;
    48 gives 43 sounding on average and 1,910 stolen; 64, 50 and 798. Kept at 32 (an OPL3 had 18
    channels; the cost grows with the voices that sound); `max_voices` asks for more.
  - Fuzzed again (5 minutes, the new paths): no fault.

## 27. Rendering ahead: a synth port that keeps time beside a busy program (design, 2026-11-07)

**Why.** The system synths are real-time clients: each 5 ms period is rendered when the device
asks for it, at priority 19, and a period not ended by the next end-of-frame is lost as silence.
Beside demo1's full-screen present (the presenter at priority 4 on core 1, `docs/platforms/
esp32p4.md` §4c), FM's ~40 % of the core preempts the presenter, and frame rates fall to 40-58;
the presenter above the synth made 60 but broke the music. A game's music is scheduled ahead
anyway (`bmds/seq.h` writes its events 80 ms early), so it doesn't need a 15 ms path from event
to sound: it needs the latency to be known. **The user's decision (2026-11-07): keep the
real-time synth as it is; let games and the like trade latency for it.**

**The ABI (appended): `midi_control(fd, BMDS_MIDI_ALLOW_LATENCY, us)` (op 6).** This fd's events
may be heard up to `us` µs after their time. A built-in synth they reach then renders ahead,
and `BMDS_MIDI_LATENCY` returns the latency it settled on (at most `us`: a constant, not a
measurement). 0 (the default) takes it back. The allowance holds until the fd closes or sets
another; while any fd's is on a synth, every writer to it hears that latency (the smallest of
the allowances). A port that can't run ahead (USB, network) ignores it. Older kernels:
`-BMDS_EINVAL`, so a program keeps the real-time latency it asks for.

**In the router.** `MidiSink::allowLatency(owner, ns)` (a no-op by default); `MidiRouter::
allowLatency(port, asSource, owner, ns)` tells the sinks where the fd's events go now (as
`latencyNs()` finds them) its allowance, and every other sink 0, so a route that changed is
forgotten. `MidiFile` calls it when set, on connect and disconnect, and with 0 as it closes.

**In the service.** Each synth keeps its allowances (8 owners; under the router's lock) and the
latency L = the smallest, at most 250 ms; under 40 ms it stays real-time. Its audio thread runs
in one of two modes and changes between periods when L changes, keeping the synth open (only
the stream is reconfigured):

- **Real time** (L = 0): as before (`RtStream`, the measured latency).
- **Ahead** (L > 0): an ordinary PCM stream on `/dev/dsp` (float at the device's rate, a ring
  of R frames in PSRAM, started at a period queued), written a period at a time; `write()` blocks
  while the ring is full, which paces the thread. The thread's own priority is 3: above programs
  (2), below the presenter (4) and the window manager (5), so drawing preempts it and the ring
  covers the gap. Each period's events are placed by their time: an event at T sounds at T + L.
  The frame being written is heard at `max(taken + P, now) + queued/rate + 2P` (`taken`: when
  the mixer last took frames, P the device's period, two DMA buffers after it); an event goes on
  the frame `(T + L - heard)·rate` frames on, waiting in the port's ring until its period
  (`peek()`), so the engine's queue holds a period's events. One for a frame already written is
  late: placed at once and counted.
- **R:** the largest power of two (the ring's rounding) with `R/rate + 4P + 15 ms ≤ L`. The
  frames written but not heard are at most R + a period in flight + the three buffers; the 15 ms
  is an event's wait between arriving and its period being placed (a render, and the presenter
  holding the thread off). 250 ms at 48 kHz, 5 ms periods: R = 8,192 (171 ms, 64 KB of PSRAM).
- **Counted:** `synth status` says `ahead N ms` or `real time`; late periods count the ring's
  underruns and the late events too.

**Not done (each a later choice):** `BMDS_MIDI_CANCEL` doesn't take back what is rendered (up to
R plays on after a stop; the sequencer's all-notes-off follows it); a route changed by settings
(`synth/system`) keeps the allowance where it was until the fd sets it again.

**`bmds/seq.h`:** `bmds_seq_config_t.allow_latency_us` (appended; the library is static, no ABI
promise), set before the latency is asked. demo1 allows 250 ms (its frames are drawn for when
they are seen, so it doesn't show).

### As built (2026-11-07)

As designed, with three things the board found:

- **The heard time is a timeline, not a measurement.** Each period's "when is the next frame
  heard" came from the stream's position, whose time is when the mixer took frames: it jitters
  by a millisecond or more, so an event was put off a period, then found late by 0.2-1.2 ms on
  the next (four at a time: a step's notes; ~60 in a demo1 run with no underrun). It is now kept
  a period on each period, eased a 32nd of the way to the measurement, and taken as measured only
  after an underrun (or 20 ms off). Late events: 0.
- **The margin:** 2 ms at first; 15 ms covers the presenter holding the thread off.
- **Behind, raised.** Ahead at priority 3, the synth still lost core 1 to the presenter once a
  part reached 60 fps: the tunnel's presenter takes 57 % of core 1 at 60 (`Pixels::repeat8`, the
  CPU's pixel doubling, 61 % of that: memory-bound reading PSRAM), FM 31 %; 24-110 underruns in
  its 14 s, with a 120 ms or a 250 ms latency alike (a shortfall a ring only delays). Now the
  thread raises itself to 6 (above the presenter and the window manager) while its ring holds
  under a quarter, and goes back to 3 at half (`Thread::setCurrentPriority()`, new): drawing
  yields only when the music would break. Over demo1's 151 s: raised 5 times (one is the start,
  the ring empty), no underrun, no late event, no late period.
- **demo1 beside FM (fps), ahead vs real time:** plasma 59 (57), stars 60 (55), tunnel 59 (44),
  fire 51 (40), balls 56 (45), solids 41 (40). Fire and solids are their own drawing's now (core
  0: 18.4 and 23.2 ms a frame).
- `synth status` says `ahead 250 ms` or `real time`, and how often it was raised; with demo1
  gone, the allowance goes with its fd and `fm` is real-time again (checked: a note from `midi
  send` played as a real-time client).
- **A cancel drops what was made ahead (2026-11-07).** `BMDS_MIDI_CANCEL` cleared only the fd's
  queue in the MIDI clock: a synth rendering ahead for it played on for up to its latency (demo1's
  M and W keys, a game stopping its music). Now `MidiFile::cancelScheduled()` tells the router
  (`MidiRouter::cancel()` → `MidiSink::cancel(owner)`, every sink); a synth holding that owner's
  allowance drops its ring (`AudioFile::drop()`), the events waiting to be placed (every sender's:
  they share one sound) and silences its voices (all sound off on each channel), then finds the
  heard time again from the empty ring. `synth status` counts them (`cancels`). The real-time path
  ignores it, as nothing is ahead there. Found on the board: a program stopping its music cancels
  and closes its fd at once, the close takes the allowance back, and the audio thread left its
  ahead loop before its next period saw the cancel (`cancels 0`, the ring played out); a cancel
  still pending as the loop ends is now acted on there.

## 28. The Tab5's codecs: ES8388 playback, the speaker, headphones; ES7210 capture (design, 2026-11-24)

devplan/tab5.md step 12. The Tab5 has one I²S bus (MCLK 30, BCLK 27, LRCK 29, DOUT 26, DIN 28)
shared by two Everest chips on the system I²C bus:

- **ES8388** (0x10): a stereo codec, played only. LOUT1/ROUT1 go to the jack (`HPOUT_L/R`); the
  left (`HPOUT_L`) also feeds the NS4150B 3 W mono amplifier (SPK_EN, expander 0x43 P1) and, as
  `AEC_P`, the ES7210's MIC3. Its own inputs and OUT2 are unconnected. No id register.
- **ES7210** (0x40): a 4-channel ADC. MIC1/MIC2 the two MEMS mics, MIC3 the left output's loopback
  (the echo reference, and a self-test with no cable), MIC4 the headset mic. Only SDOUT1 is wired:
  four channels need its TDM mode.
- **HP_DET** (0x43 P7, high with a plug in): the expander's interrupt isn't wired.

### 12a: playback (built 2026-11-24)

- `Es8388` behind `AudioCodec`, beside `Es8311`; its register arithmetic in `Es8388Regs`
  (portable, host-tested). An I²S slave taking 32-bit words, as the ES8311 does: the device's
  frames don't change. MCLK 256 × rate, single speed, 8-48 kHz (96 kHz would need double speed
  and an MCLK of 24.6 MHz: not now). Each start resets it and sets it up in M5Unified's order;
  stopping mutes it and powers it down while MCLK still runs (below, 2026-11-29). The ADC side
  is off.
- **Found on the board (2026-11-24):** set up in Espressif's order (esp_codec_dev: CONTROL1 = 0x12,
  EnRef off, written after the power registers) the chip answered, read back every register and
  stayed silent; writing M5Unified's values while it ran changed nothing (the chip takes CONTROL1's
  EnRef and SeqEn only as it powers up). From a reset in M5Unified's order it plays, 32-bit words
  and all. So `start()` follows that order. The user: the tone plays from the speaker, no pop as
  it starts or stops. Not yet tried (no headphones to hand): switching to headphones and back, and
  whether the reset at each start clicks in them.
- **Silent after a stop (found 2026-11-29, games' audio "stopped working"):** stopped by muting
  alone, the outputs left biased, MCLK then stopping, the chip played silence from the next start
  on: every register read back as written, the loopback (MIC3) and the mics heard nothing, and
  neither the reset at each start nor a reboot (the chip keeps its power) brought it back. Two
  causes, each fixed and measured on the loopback with `audio levels`:
  - Powered down in M5Unified's order with MCLK still running (DACCONTROL3 muted, DACPOWER 0xc0,
    CHIPPOWER 0xff: its Tab5 speaker callback's disable) and started again, it played. So
    `stop()` does that, and `start()` does it first too, for a chip left playing by a restart.
  - With that alone, starts alternated: one played, the next was silent, the registers the same
    in both. Re-running the whole setup by hand while I²S ran (the reset included) silenced a
    playing chip. Pulsing the state machines' resets (CHIPPOWER bits 4-7, then clear, as
    esp_codec_dev's `es8388_start` does with 0xf0 then 0x00) after the setup fixed it: 14 starts
    of 14 played (`levels` back to back, a tone beside them, short sounds), and Doom's music.
  Not yet tried with headphones: whether powering the outputs down at each stop clicks in them
  (why the first version only muted; DACCONTROL6's click-free power-down is on).
- Controls (`audio ctl`, an interface once shipped): `dac-volume` (−96 to 0 dB, 0.5 dB; the
  device volume drives it), `dac-mute`, `dac-ramp` (`off|4|32|64|128` frames a 0.5 dB step; 32 by
  default: 60 dB in 80 ms, the ES8311's), `out-volume` (LOUT1/ROUT1, −45 to +4.5 dB, 1.5 dB).
- The board: `BoardAudioCodec::Es8388`; `BoardAudio::speakerOn`, `headphoneDetect`,
  `speakerLeftOnly`. The device picks the codec from the board; the rate checks go through it.
- **Speaker or headphones:** read as it starts and every 250 ms while it plays, between periods
  on the engine's task (as the settings' codec writes are; nothing while stopped). Headphones in:
  the amplifier off, stereo. Out: the amplifier on after the codec has started, off before it
  stops (no pop), and stereo mixed down (the amplifier takes the left only). Logged as it changes;
  `audio status` gains `Output:` on boards with both (appended).

### 12b: capture

**Measured (2026-11-24, `audio levels MS FREQ`: each input's peak, RMS, DC and, by Goertzel
filters, its level at a tone played on the left output and at the tone's 2nd and 3rd harmonics):**

- **The frame:** four 16-bit slots in the 64 BCLKs playback already runs. Four 32-bit slots aren't
  possible at MCLK 256 × rate: ESP-IDF's TDM receiver wants MCLK at 3 × BCLK or more.
- **The controller:** capture is I2S1, a slave on the BCLK and LRCK I2S0 drives, read back from
  their pins, made only while something captures (no RAM, no warning while only playing). As
  ESP-IDF's full duplex on I2S0 (capture the internal slave) it worked too once the chip was right
  (below), but would be made with playback's channel and restart it. The slave's sampling clock is
  the APLL (playback's, 24.6 MHz at 48 kHz) asked for half the rate: 12.3 MHz, 4 × BCLK; the 160
  MHz PLL isn't the I2S's on this chip revision (an assert, not an error), the crystal too slow.
- **The ES7210's mode register (0x08) wants bit 4** (M5Unified writes 0x10; Espressif's driver 0x00):
  without it SDOUT carried samples in only 2 frames of every 16, zeros between, in TDM and plain I²S
  alike. Found by reading playback's own data back through capture (continuous: the receive path
  was right), then the chip's registers against M5Unified's. The sparse frames had looked like
  harmonics (a tone sampled through a 3 kHz comb: images at 3 kHz ± f) and a 25 dB loss.
- **The slots** (the ES7210's 1×FS I²S TDM puts MIC1/MIC3 in LRCK's first half, MIC2/MIC4 in the
  second), each found by moving one input's gain and seeing only its slot follow:

  | Slot | Input |
  |---|---|
  | 0 | MIC1, a mic |
  | 1 | MIC3, the left output's loopback |
  | 2 | MIC2, the other mic |
  | 3 | MIC4, the headset mic |

- **Levels:** a 1 kHz tone at −35 dBFS on the left output (−20 dBFS, the −9 dB volume, mixed down
  for the speaker) reads −25 and −28 dBFS on the mics at 30 dB of gain (from the speaker, its 2nd
  harmonic 56 dB down), and −42.4 dBFS on the loopback at 0 dB (harmonics at −135 dBFS: clean):
  the loopback is 7 dB under the output, so it runs at 3 dB (4 dB of headroom at full scale). The
  loopback's floor is −68 dBFS RMS with nothing playing; the mics' −39 in an ordinary room.
- **Rates:** the ES7210's table at MCLK 256 × rate has 16, 32, 44.1 and 48 kHz; capture runs at
  the device's rate, so it is offered at those, and a stream at another rate is resampled.

**The design (ABI: appended only). Decisions (the user, 2026-11-24): one fd read-write is full
duplex; a full ring drops its oldest frames; a capture fd may ask for all four inputs raw;
`audio/dspN/input` is `auto` by default.**

- **Opening `/dev/dspN` for reading** captures (it has failed with `ENOTSUP` since §18 for
  this); for writing plays, as now; **read-write** is both on one fd (OSS's full duplex), one
  configuration for both directions.
- **`audio_config`** as for playback: `format`, `rate` (resampled from the device's), `ring_frames`,
  `wake_frames` (`io_poll`'s readable mark), and `channels`:
  - 1 or 2: the input chosen by `audio/dspN/input` (below), the mics as a stereo pair, or the
    headset mic in both;
  - 4 (new, capture only): every input as the chip has them, in a fixed order the status
    reports: the two mics, the loopback, the headset mic (for echo cancelling, measuring).
- **`read()`** blocks until all it asked for is there (a signal interrupts it); `O_NONBLOCK`
  takes what is there. Capture starts at the first read (or `BMDS_AUDIO_START`) and runs until
  the close or `BMDS_AUDIO_DROP`. **A full ring drops its oldest frames** (the newest kept, so a
  late reader catches up to now) and counts an overrun.
- **`audio_status`** on a capture fd: `written_frames` the frames captured into the ring,
  `played_frames` those read, `timestamp_ns` when the last captured frame entered the ADC,
  `queued_frames` in the ring, `delay_frames` how old the oldest is; a new state
  `BMDS_AUDIO_CAPTURING`; appended fields `overruns` and `inputs` (what each channel carries).
- **Real-time clients** get `in` in `audio_cycle`: the period captured during the period before,
  as floats, `channels` wide (the device's frames, no resampling). A client opened read-write
  makes `out` from `in`: the pedal of §10's step 9.
- **Settings:** `audio/dspN/input` (`auto`: the headset mic while one is plugged in, else the
  mics; `mics`; `headset`), `audio/dspN/mic-gain` and `headset-gain` (dB, 0 to 37.5; 30 by
  default), the loopback's fixed (3 dB).
- **OSS:** `GETISPACE`, `GETIPTR`, `GETCAPS`'s `DSP_CAP_DUPLEX`, `SETDUPLEX`; the mixer's
  `RECMASK`/`RECSRC` (`MIC`) and `IGAIN`/`MIC` as the gain settings.
- **`record FILE.wav [SECONDS]`** (`-r RATE`, `-c CHANNELS`, `-f FORMAT`), and **`audio
  loopback`**: the round trip through MIC3 measured (a click out, found in, the frames between).
- **In the kernel:** the capture DMA (I2S1) interrupts once a period of its own; each period's
  frames go to every capture stream's ring (each converts and resamples its
  own), and to the real-time clients' `in`. Capture keeps the device running as playback does.
- **The Olimex:** its ES8311's ADC (the jack's mic), the same calls: §29.
- **Settled (was open):** capture's channel is made only while something captures (I2S1, above).

**As built (2026-11-24):**

- `CaptureStream` (portable, host-tested): the engine pushes each period (the chosen input as
  stereo floats, and every input raw); the reader takes its format, channels (1, 2, 4 raw) and rate
  (1-2 channels resampled by the playback's resampler run the other way). A mutex over the ring;
  a full ring drops its oldest whole frames. A detached stream with nothing queued answers a
  reader `InvalidState` (its device stopped).
- The device: `attachCapture()`/`detachCapture()`; capture runs (the ES7210 started, I2S1 made
  and enabled) while any capture stream or real-time input wants it, and stops with the last;
  each I2S1 period is converted (slots MIC1, MIC3, MIC2, MIC4 to mic 1, mic 2, loopback, headset)
  and handed to every stream and real-time client. `audio/dsp0/input` (auto|mics|headset),
  `mic-gain`, `headset-gain` (30 dB), declared where there is a capture chip. Idle stop waits for
  capture to end.
- The fd: read-only captures, read-write plays and captures (one configuration; a duplex fd's
  capture also wakes its writers' list, so `io_poll` sees both). `bmds_audio_status_t` grew 88 to
  128 bytes (its lock notes the old size), `BMDS_AUDIO_CAPTURING`, `BMDS_AUDIO_INPUT_...`; a
  real-time client opened to read gets `in` (double-buffered in the kernel, copied into the
  program's memory as `out`'s mirror is). The SDK: a non-blocking read is cut to what is there
  (`__bmds_oss_ready`); OSS's `GETISPACE`, `GETIPTR`, `SETDUPLEX`, `DSP_CAP_DUPLEX`,
  `PCM_ENABLE_INPUT`, the mixer's `MIC`, `RECMASK`/`RECSRC` (appended to `<sys/soundcard.h>`).
- `record [-d dspN] [-r RATE] [-c 1|2] [-f FORMAT] FILE.wav [SECONDS]`; `audio levels [MS] [FREQ]`
  reads through a raw capture stream (each input's peak, RMS, DC, and its level at a tone and the
  tone's 2nd and 3rd harmonics).
- Checked on the Tab5: `progtest audio` (capture, raw, drop, non-blocking, duplex, OSS, the mixer,
  a real-time client's input in 200 of 200 periods) and `progtest rt`; `record` 3.0 s exactly; on
  bmds0 (no capture) `progtest audio` with opening to read `ENOTSUP`. Not yet: the headset mic
  (no headset to hand).
- **`audio loopback [COUNT]`** (2026-11-24): the engine puts a click (4 frames, a quarter of full
  scale) at the first frames of a buffer it fills and notes when that buffer leaves the DMA (a
  real-time client's `play_ns`); the capture path finds it in the loopback and dates its frame from
  the period's interrupt. Measured on the Tab5: **0.57 ms, 27 frames at 48 kHz, through the
  converters** (the ES8388's DAC and the ES7210's ADC filters and the analog path; 0.01 ms apart
  over 10 clicks, the same at 240- and 64-frame periods). A duplex real-time client adds its
  buffering (the DMA's 3 periods queued, up to one more where the two directions' periods meet):
  4.5 to 5.9 ms in to out at 64 frames, 15.5 to 20.5 ms at 240. bmds0: `NotSupported`.

## 29. The Olimex's capture: the ES8311's own ADC (design, 2026-12-21)

§28's "Not yet". The Olimex board's ES8311 has one ADC: the jack's microphone contact, biased into
MIC1P with MIC1N AC-coupled to the same bias (`docs/boards/olimex-esp32p4-pc.md`), out on ASDOUT to
GPIO11, the board's `din`. Asked for in issue #4 (a voice-messaging terminal on the Olimex); the
LilyGO T-Display P4 has the same codec.

**Not yet run on a board** (written without one): every register value below is Espressif's
(esp_codec_dev's es8311.c), the conversion and the gain arithmetic host-tested, the rest to be
checked on the Olimex with `audio levels`, `audio loopback`, `record` and `progtest audio`.

- **No new ABI.** Capture is §28's: `/dev/dspN` opened to read, one or two channels, or four raw.
  The raw channels keep their order (mic 1, mic 2, the loopback, the headset mic); `inputs` says
  `BMDS_AUDIO_INPUT_NONE` for the two built-in mics the board hasn't, so four raw report
  `NONE | NONE << 4 | LOOPBACK << 8 | HEADSET << 12`. One or two channels always take the jack's
  mic (`HEADSET`): there are no built-in mics and no jack detect.
- **The chip, on the running codec.** The ES8311 is already the device's codec, started with
  playback, so capture never resets it (`start()` would): `Es8311::startCapture()` writes, with
  the codec running, 0x0E = 0x02 (the PGA and the ADC modulator on), 0x14 = MIC1, analog, the PGA's
  gain, 0x17 the ADC volume, 0x15 = 0x40 (the ADC's ramp), 0x44 = 0x58 (ASDOUT: the ADC in the left
  slot, the DAC's data in the right) and 0x0A unmuted, 32-bit words as playback's. `stopCapture()`
  mutes 0x0A, the volume to 0, 0x44 back to 0x08 and 0x0E back to what it read before (playback
  alone runs on the chip as it ran before this).
- **The loopback is digital:** the right slot is the DAC's input data (Espressif's echo reference),
  not the analog output as the Tab5's MIC3 is. An echo canceller gets the same reference; `audio
  loopback` measures the I2S round trip and the ADC's filters but not the DAC's analog path.
- **Gain:** `audio/dsp0/headset-gain` (dB, 0 to 37, 30 by default) is the PGA in 3 dB steps up to
  30, then the ADC's digital volume (0.5 dB) for the rest (`Es8311Regs::micGain()`). The ADC's scale
  (0x16 = 0x24, 24 dB, written at every start as now) adds to it: to be tuned on the board.
  `audio/dsp0/input` and `mic-gain` aren't declared (no built-in mics).
- **The controller:** §28's: I2S1 a slave on playback's BCLK and LRCK, TDM. Both frames are
  playback's 64 BCLKs (four 16-bit slots there, two 32-bit here), so the slave's clock is the same;
  the DMA's buffers are the same size (8 bytes a frame).
- **In the code:** `AudioAdc` (the capture chip: start, stop, gains, its frame) with
  `CaptureLayout` (the slots, their width, the inputs the board has, and the chip's own loop from
  its frames to the raw inputs; portable, host-tested) replaces the device's `Es7210 *`. A loop a
  chip, its slots constants in it, not one loop over a table of slots: on the P4's RISC-V (`-Os`,
  the instructions a frame counted in the compiler's output, not timed on a board) the table cost
  the Tab5's capture about 65 against the 24 it took before; a loop of its own takes 21, and the
  pass that picks the stereo pair 8 more. The ES8311's takes 14. `Es7210` implements it unchanged; `Es8311Adc`
  wraps the codec. `BoardAudioAdc::Es8311` says the codec's own ADC is the board's capture.
- **Budget:** what capture costs on the Tab5 (its buffers while something captures); I2S1 claimed
  at boot on the Olimex too. No RAM while only playing.
