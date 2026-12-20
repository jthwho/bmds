/**
 * @file      audiodevice.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * An audio output: I2S TX on the APLL, its codec, and the engine that mixes
 * its streams into the DMA buffers (devplan/audio.md §5, §16, §17).
 */

#include <cstdio>
#include <cmath>
#include <cstring>
#include <utility>
#include <driver/i2s_std.h>
#include <esp_cache.h>
#include <esp_log.h>
#include <esp_clk_tree.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <sdkconfig.h>
#include <bmds/audiodevice.h>
#include <bmds/audiofile.h>
#include <bmds/board.h>
#include <bmds/deadline.h>
#include <bmds/boardlines.h>
#include <bmds/capturestream.h>
#include <bmds/es8311.h>
#include <bmds/es8311regs.h>
#include <bmds/es7210.h>
#include <bmds/es8388.h>
#include <driver/i2s_tdm.h>
#include <bmds/flashwrites.h>
#include <bmds/i2cbus.h>
#include <bmds/interrupt.h>
#include <bmds/io.h>
#include <bmds/log.h>
#include <bmds/memory.h>
#include <bmds/placement.h>
#include <bmds/staticobject.h>
#include <bmds/stats.h>

BMDS_NAMESPACE_BEGIN

namespace {

        constexpr size_t   RingSize = AudioDevice::DmaBuffers * 2;
        constexpr size_t   FrameBytes = 2 * sizeof(int32_t); // two 32-bit slots
        constexpr uint32_t MclkMultiple = 256;
        constexpr uint32_t FadeMs = 5;          // a tone's fade
        constexpr uint32_t StopMarginMs = 20;   // scheduling, on top of the fades and the DMA
        constexpr uint32_t DetachWaitMs = 1000; // the engine lets go within a period

        constexpr uint32_t JackMs = 250; // headphones looked for this often while playing

        // Capture's settings, declared where there is a capture chip (devplan/audio.md §28).
        constexpr const char *KeyInput = "audio/dsp0/input";
        constexpr const char *KeyMicGain = "audio/dsp0/mic-gain";
        constexpr const char *KeyHeadsetGain = "audio/dsp0/headset-gain";

        // The headset gain always; the input and the mics' gain where the board has built-in mics.
        Error declareCaptureSettings(bool mics) {
                Config::Param p[3];
                p[0] = Config::Param{KeyInput,
                                     Config::Type::Enum,
                                     "auto",
                                     "What a one- or two-channel capture takes: auto (the headset mic while "
                                     "headphones are in, else the built-in mics), mics, headset",
                                     0,
                                     0,
                                     "auto|mics|headset",
                                     nullptr};
                p[1] = Config::Param{
                        KeyMicGain, Config::Type::Int, "30",   "The built-in mics' gain in dB (0 to 37)", 0,
                        37,         nullptr,           nullptr};
                p[2] = Config::Param{KeyHeadsetGain,
                                     Config::Type::Int,
                                     "30",
                                     "The headset mic's gain in dB (0 to 37)",
                                     0,
                                     37,
                                     nullptr,
                                     nullptr};
                for (size_t i = mics ? 0 : 2; i < 3; ++i)
                        if (auto [id, err] = SysConf::declareKernel(p[i]); err.isError()) return err;
                return Error::Ok;
        }

        // The board's codec takes @p rate from MCLK at MclkMultiple times it.
        Error rateSupported(uint32_t rate) {
                switch (board().audio.codec) {
                        case BoardAudioCodec::Es8311: return Es8311Regs::clockPlan(rate * MclkMultiple, rate).error();
                        case BoardAudioCodec::Es8388:
                                return Es8388Regs::clockRegister(rate * MclkMultiple, rate).error();
                        case BoardAudioCodec::None: break;
                }
                return Error::NotSupported;
        }

        Error checkRate(StringView value) {
                return rateSupported(static_cast<uint32_t>(Config::toInt(value)));
        }

        // devplan/audio.md §6.4, §17: the keys are an interface once shipped.
        BMDS_SYSCONF(audioDefault, "audio/default", Config::Type::String, "dsp0",
                     "The device /dev/dsp and the system sounds use", 0, 16, nullptr, nullptr)
        BMDS_SYSCONF(audioBell, "audio/bell", Config::Type::Enum, "sound", "The terminal's bell", 0, 0, "sound|off",
                     nullptr)
        BMDS_SYSCONF(audioFeedback, "audio/feedback", Config::Type::Bool, "false",
                     "UI feedback sounds (click, error, notify)", 0, 0, nullptr, nullptr)
        BMDS_SYSCONF(audioDsp0Volume, "audio/dsp0/volume", Config::Type::Int, "-9",
                     "dsp0's volume in dB below full scale (-60 to 0; audio/dsp0/mute silences it)", -60, 0, nullptr,
                     nullptr)
        BMDS_SYSCONF(audioDsp0Mute, "audio/dsp0/mute", Config::Type::Bool, "false", "dsp0 muted", 0, 0, nullptr,
                     nullptr)
        BMDS_SYSCONF(audioDsp0Rate, "audio/dsp0/rate", Config::Type::Int, "48000",
                     "dsp0's rate in Hz; streams at other rates are resampled", 8000, 96000, nullptr, checkRate)
        BMDS_SYSCONF(audioDsp0Period, "audio/dsp0/period", Config::Type::Int, "240",
                     "dsp0's period in frames (240: 5 ms at 48 kHz)",
                     static_cast<int32_t>(AudioDevice::MinPeriodFrames),
                     static_cast<int32_t>(AudioDevice::MaxPeriodFrames), nullptr, nullptr)

        // The device's counters (devplan/sysmon.md §6): names, units and labels are an interface once
        // shipped. The indices are StatIndex's.
        using Stat::Health;
        using Stat::Kind;
        using Stat::Rule;
        using Stat::Unit;

        enum StatIndex : size_t {
                StatState,
                StatRate,
                StatPeriod,
                StatMclkAsked,
                StatMclk,
                StatApll,
                StatMeasured,
                StatClockPpb,
                StatPeriods,
                StatLate,
                StatFill,
                StatFillMax,
                StatMixUs,
                StatMixedPeriods,
                StatLimited,
                StatStreams,
                StatRealtime,
                StatWaited,
                StatSoundsDropped,
                StatVolume,
                StatMuted,
                StatUnderruns,
                StatClientLate,
                StatClientSkipped,
                StatClientThrottled,
                StatHeld,
                StatExclusive,
                StatCount
        };

        constexpr Stat::Desc AudioStats[] = {
                {"state",
                 Unit::Count,
                 Kind::State,
                 0,
                 {Rule::State, Health::Warning, 0, Stat::NoLevel, 1 << 2},
                 "stopped|running|faulted",
                 "What the device is doing (faulted: see 'audio status')"},
                {"rate_hz", Unit::Hz, Kind::Info, 0, {}, "", "The rate running, or last run"},
                {"period_frames", Unit::Frames, Kind::Info, 0, {}, "", "The period running, or last run"},
                {"mclk_asked_hz", Unit::Hz, Kind::Info, 0, {}, "", "MCLK asked for (256 times the rate)"},
                {"mclk_hz", Unit::Hz, Kind::Info, 0, {}, "", "MCLK as the I2S driver set it"},
                {"apll_hz", Unit::Hz, Kind::Info, 0, {}, "", "The audio PLL's frequency"},
                {"measured_mhz",
                 Unit::MilliHz,
                 Kind::Level,
                 0,
                 {},
                 "",
                 "Frames a second as counted against the system timer"},
                {"clock_ppb",
                 Unit::Ppb,
                 Kind::Level,
                 0,
                 {Rule::Drift, Health::Warning, 10, 100000, 500000},
                 "",
                 "The measured rate's error from the nominal"},
                {"periods", Unit::Count, Kind::Total, 0, {}, "", "Periods filled since the device started"},
                {"late",
                 Unit::Count,
                 Kind::Total,
                 0,
                 {Rule::Zero, Health::Critical},
                 "",
                 "Periods filled after the DMA reached them: each played silence"},
                {"fill_us", Unit::Micros, Kind::Level, 0, {}, "", "The last period's fill time"},
                {"fill_us_max",
                 Unit::Micros,
                 Kind::Peak,
                 Stat::Adjusted,
                 {Rule::Above, Health::Warning},
                 "",
                 "The longest fill since the start (judged against half and 0.8 of a period)"},
                {"mix_us",
                 Unit::Micros,
                 Kind::Total,
                 Stat::KeepHistory,
                 {Rule::Above, Health::Warning, 5, 500000, 800000},
                 "",
                 "Time filling periods that had streams to mix (a rate of 1,000,000 a second is a whole core)"},
                {"mixed_periods", Unit::Count, Kind::Total, 0, {}, "", "Periods that had streams to mix"},
                {"limited",
                 Unit::Frames,
                 Kind::Total,
                 0,
                 {Rule::Zero, Health::Warning},
                 "",
                 "Frames the limiter reduced (the mix was too loud)"},
                {"streams", Unit::Count, Kind::Level, Stat::KeepHistory, {}, "", "Streams attached"},
                {"realtime", Unit::Count, Kind::Level, 0, {}, "", "Real-time clients attached"},
                {"waited_us", Unit::Micros, Kind::Total, 0, {}, "", "Time the engine waited for real-time clients"},
                {"sounds_dropped",
                 Unit::Count,
                 Kind::Total,
                 0,
                 {Rule::Zero, Health::Warning},
                 "",
                 "System sounds not played (a client had the device to itself)"},
                {"volume_db", Unit::Decibels, Kind::Level, 0, {}, "", "The volume setting"},
                {"muted", Unit::Count, Kind::State, 0, {}, "no|yes", "The mute setting"},
                {"underruns",
                 Unit::Count,
                 Kind::Total,
                 0,
                 {Rule::Zero, Health::Warning},
                 "",
                 "Written streams that ran dry while playing, since boot"},
                {"client_late",
                 Unit::Count,
                 Kind::Total,
                 0,
                 {Rule::Zero, Health::Warning},
                 "",
                 "Real-time clients' periods not done in time, since boot"},
                {"client_skipped",
                 Unit::Count,
                 Kind::Total,
                 0,
                 {Rule::Zero, Health::Warning},
                 "",
                 "Real-time clients' periods missed altogether, since boot"},
                {"client_throttled",
                 Unit::Count,
                 Kind::Total,
                 0,
                 {Rule::Zero, Health::Warning},
                 "",
                 "Real-time clients' threads put back to their own priority, since boot"},
                {"held", Unit::Count, Kind::State, 0, {}, "no|yes", "Held running"},
                {"exclusive", Unit::Count, Kind::State, 0, {}, "no|yes", "A real-time client has the device to itself"},
        };
        static_assert(sizeof(AudioStats) / sizeof(AudioStats[0]) == StatCount);

        constinit StaticObject<Es8311>    es8311s[AudioDevice::MaxDevices];
        constinit StaticObject<Es8388>    es8388s[AudioDevice::MaxDevices];
        constinit StaticObject<Es7210>    es7210s[AudioDevice::MaxDevices];
        constinit StaticObject<Es8311Adc> es8311Adcs[AudioDevice::MaxDevices];

        // Capture's frame (devplan/audio.md §28, §29) fills playback's 64 BCLKs: the ES7210's four
        // 16-bit slots, the ES8311's two 32-bit ones.
        constexpr uint32_t CaptureFrameBits = 64;
        constexpr auto     CaptureController = I2S_NUM_1; // claimPins()' second controller
        // `audio loopback`'s click: 4 frames at a quarter of full scale (slots are 32-bit), found
        // where the loopback passes 3 % (its floor is −68 dBFS; the click arrives near −22).
        constexpr uint32_t ProbeFrames = 4;
        constexpr int32_t  ProbeLevel = 0x20000000;
        constexpr float    ProbeThreshold = 0.03f;
        // The loopback's gain: at 0 dB it reads 7 dB under the output (devplan/audio.md §28); 3 dB
        // leaves 4 dB of headroom at full scale.
        constexpr int32_t LoopbackGainCentiDb = 300;

        // Capture, a slave: its clock only samples the bits, at 8 × BCLK for the rate asked.
        // The APLL (playback's, 24.6 MHz at 48 kHz) divides by no less than 2, so it is asked for
        // half the rate: 12.3 MHz, 4 × BCLK (ESP-IDF's least for a receiving slave). The 160 MHz
        // PLL isn't the I2S's on this chip revision (an assert); the crystal is too slow.
        i2s_tdm_clk_config_t captureClockFor(uint32_t rateHz) {
                i2s_tdm_clk_config_t c = {};
                c.sample_rate_hz = rateHz / 2;
                c.clk_src = I2S_CLK_SRC_APLL;
                c.mclk_multiple = I2S_MCLK_MULTIPLE_256;
                c.bclk_div = 8;
                return c;
        }

        constinit StaticObject<AudioDevice> devices[AudioDevice::MaxDevices];

        // dsp0's pads, its I2S controller and the codec's power switch, held for good
        // (devplan/io.md §3.2). makeChannel() uses I2S0.
        constinit StaticObject<IoClaim> pins;

        Error claimPins(const BoardAudio &a) {
                const IoUse uses[] = {
                        {Io::pad(a.mclk), "I2S MCLK"},
                        {Io::pad(a.bclk), "I2S BCLK"},
                        {Io::pad(a.ws), "I2S WS"},
                        {Io::pad(a.dout), "I2S DOUT"},
                        {Io::pad(a.din), "I2S DIN"},
                        {Io::pad(a.powerOn.gpio), "codec power"},
                        {Io::pad(a.speakerOn.gpio), "speaker amplifier"},
                        {Io::pad(a.headphoneDetect.gpio), "headphone detect"},
                        {Io::instance(IoKind::I2s, 0), "the codec's I2S"},
                        {a.adc != BoardAudioAdc::None ? Io::instance(IoKind::I2s, 1) : NoIoResource, "capture's I2S"},
                };
                IoResource blocked = NoIoResource;
                auto [claim, err] = Io::claim("dsp0", uses, 0, &blocked);
                if (err.isError()) {
                        char why[96];
                        (void)Io::busyText(blocked, why, sizeof(why));
                        bmdsErr("audio: dsp0 can't claim its pins: %s %s", err.desc(), why);
                        return err;
                }
                pins.create(std::move(claim));
                return Error::Ok;
        }

        i2s_chan_handle_t handleOf(void *channel) {
                return static_cast<i2s_chan_handle_t>(channel);
        }

        i2s_std_clk_config_t clockFor(uint32_t rateHz) {
                i2s_std_clk_config_t c = {};
                c.sample_rate_hz = rateHz;
                c.clk_src = I2S_CLK_SRC_APLL;
                c.mclk_multiple = I2S_MCLK_MULTIPLE_256;
                return c;
        }

        uint32_t periodMs(uint32_t frames, uint32_t rateHz) {
                return rateHz == 0 ? 0 : (frames * 1000 + rateHz - 1) / rateHz;
        }

} // namespace

// The interrupt: the DMA finished sending a buffer (IDF has already queued
// it to be cleared after this returns). It runs with the cache off while the
// flash is written (I2S_ISR_IRAM_SAFE), so it touches only internal RAM and
// IRAM code: the device lives in BSS.
struct AudioDeviceIsr {
                BMDS_ISR_ATTR static bool sent(i2s_chan_handle_t, i2s_event_data_t *event, void *arg) {
                        auto          &d = *static_cast<AudioDevice *>(arg);
                        const uint32_t sequence = d._sequence.fetch_add(1, std::memory_order_relaxed) + 1;
                        const uint32_t head = d._head.load(std::memory_order_relaxed);
                        d._ring[head % RingSize] = {static_cast<int32_t *>(event->dma_buf), sequence,
                                                    esp_timer_get_time()};
                        d._head.store(head + 1, std::memory_order_release);
                        d._wake.releaseFromIsr();
                        return false; // releaseFromIsr() yields itself
                }

                // Capture's DMA filled a buffer (a period of the four inputs).
                BMDS_ISR_ATTR static bool received(i2s_chan_handle_t, i2s_event_data_t *event, void *arg) {
                        auto          &d = *static_cast<AudioDevice *>(arg);
                        const uint32_t head = d._rxHead.load(std::memory_order_relaxed);
                        d._rxRing[head % (AudioDevice::DmaBuffers * 2)] = {event->dma_buf, esp_timer_get_time()};
                        d._rxHead.store(head + 1, std::memory_order_release);
                        d._wake.releaseFromIsr();
                        return false;
                }
};

Error AudioDevice::init() {
        const BoardAudio &a = board().audio;
        if (a.codec == BoardAudioCodec::None) return Error::Ok;
        I2cBus *bus = I2cBus::bus(static_cast<size_t>(a.i2c));
        if (bus == nullptr) return Error::NotExist;
        if (Error err = claimPins(a); err.isError()) return err;
        AudioCodec *codec = nullptr;
        if (a.codec == BoardAudioCodec::Es8388) {
                es8388s[0].create(*bus, a.i2cAddr, a.powerOn);
                codec = &*es8388s[0];
        } else {
                es8311s[0].create(*bus, a.i2cAddr, a.powerOn);
                codec = &*es8311s[0];
        }
        devices[0].create(*codec, static_cast<uint8_t>(0));
        if (a.adc == BoardAudioAdc::Es7210) {
                es7210s[0].create(*bus, a.adcAddr);
                devices[0]->_adc = &*es7210s[0];
        } else if (a.adc == BoardAudioAdc::Es8311 && a.codec == BoardAudioCodec::Es8311) {
                es8311Adcs[0].create(*es8311s[0]);
                devices[0]->_adc = &*es8311Adcs[0];
        }
        if (devices[0]->_adc != nullptr && SysConf::isReady()) {
                const Error err = declareCaptureSettings(devices[0]->_adc->layout().has(CaptureLayout::Mic1));
                if (err.isError()) bmdsWarn("audio: dsp0: capture's settings: %s", err.desc());
        }
        AudioDevice &d = *devices[0];
        d._settings = d.readSettings();
        if (SysConf::isReady()) {
                const Error err = d._watcher.start("audio/dsp0", settingsChanged, &d);
                if (err.isError()) bmdsWarn("audio: dsp0 won't follow its settings: %s", err.desc());
        }
        const Error err = AudioFile::addFiles(d);
        if (err.isError()) bmdsWarn("audio: no /dev/dsp0: %s", err.desc());
        d._stats.setName("audio.dsp", 0);
        const Error statsErr = Stats::add(d._stats);
        if (statsErr.isError()) bmdsWarn("audio: dsp0's counters aren't shown: %s", statsErr.desc());
        return Error::Ok;
}

Result<AudioDevice *> AudioDevice::device(size_t number) {
        if (number >= MaxDevices || !devices[number].isCreated()) return makeError<AudioDevice *>(Error::NotSupported);
        return makeResult(&*devices[number]);
}

Result<AudioDevice *> AudioDevice::defaultDevice() {
        if (!SysConf::isReady()) return device(0);
        String name;
        if (SysConf::get(bmdsConf_audioDefault.key, name).isError())
                return makeError<AudioDevice *>(Error::NotSupported);
        const StringView n(name);
        if (n.size() != 4 || !n.startsWith("dsp") || n[3] < '0' || n[3] > '9')
                return makeError<AudioDevice *>(Error::NotSupported);
        return device(static_cast<size_t>(n[3] - '0'));
}

AudioDevice::AudioDevice(AudioCodec &codec, uint8_t number)
    : _codec(codec), _wake(1, 0), _number(number), _stats(AudioStats, StatCount, readStats, this, adjustStats) {}

void AudioDevice::readStats(void *arg, Span<int64_t> v) {
        const Status s = static_cast<AudioDevice *>(arg)->status();
        v[StatState] = int64_t(s.state);
        v[StatRate] = s.rateHz;
        v[StatPeriod] = s.periodFrames;
        v[StatMclkAsked] = s.mclkAskedHz;
        v[StatMclk] = s.mclkHz;
        v[StatApll] = s.apllHz;
        const bool measured = s.measuredMilliHz != 0 && s.rateHz != 0;
        v[StatMeasured] = measured ? int64_t(s.measuredMilliHz) : Stat::Unavailable;
        // (measured − nominal) ÷ nominal, in parts per billion; the measurement is in mHz.
        v[StatClockPpb] =
                measured ? (int64_t(s.measuredMilliHz) - int64_t(s.rateHz) * 1000) * 1000000 / int64_t(s.rateHz)
                         : Stat::Unavailable;
        v[StatPeriods] = s.periods;
        v[StatLate] = s.late;
        v[StatFill] = s.fillUsLast;
        v[StatFillMax] = s.fillUsMax;
        v[StatMixUs] = int64_t(s.mixedUs);
        v[StatMixedPeriods] = s.mixedPeriods;
        v[StatLimited] = s.limited;
        v[StatStreams] = int64_t(s.streams);
        v[StatRealtime] = int64_t(s.realtime);
        v[StatWaited] = int64_t(s.waitedUs);
        v[StatSoundsDropped] = s.soundsDropped;
        v[StatVolume] = s.volumeDb;
        v[StatMuted] = s.muted ? 1 : 0;
        v[StatUnderruns] = s.underruns;
        v[StatClientLate] = s.clientLate;
        v[StatClientSkipped] = s.clientSkipped;
        v[StatClientThrottled] = s.clientThrottled;
        v[StatHeld] = s.held ? 1 : 0;
        v[StatExclusive] = s.exclusive ? 1 : 0;
        return;
}

void AudioDevice::adjustStats(void *arg, size_t index, Stat::Limits &limits) {
        if (index != StatFillMax) return;
        const Timing  t = static_cast<AudioDevice *>(arg)->timing();
        const int64_t periodUs = t.rateHz == 0 ? 0 : int64_t(t.periodFrames) * 1000000 / t.rateHz;
        limits.warn = periodUs == 0 ? Stat::NoLevel : periodUs / 2;
        limits.crit = periodUs == 0 ? Stat::NoLevel : periodUs * 4 / 5;
        return;
}

const char *AudioDevice::stateName(State state) {
        switch (state) {
                case State::Stopped: return "stopped";
                case State::Running: return "running";
                case State::Faulted: return "faulted";
        }
        return "?";
}

// ---- Settings

AudioDevice::Settings AudioDevice::readSettings() const {
        Settings s;
        if (!SysConf::isReady()) return s;
        if (auto [v, e] = SysConf::getInt(bmdsConf_audioDsp0Volume.key); e.isOk()) s.volumeDb = v;
        if (auto [v, e] = SysConf::getBool(bmdsConf_audioDsp0Mute.key); e.isOk()) s.muted = v;
        if (auto [v, e] = SysConf::getInt(bmdsConf_audioDsp0Rate.key); e.isOk()) s.rateHz = static_cast<uint32_t>(v);
        if (auto [v, e] = SysConf::getInt(bmdsConf_audioDsp0Period.key); e.isOk())
                s.periodFrames = static_cast<uint32_t>(v);
        if (_adc != nullptr) {
                String input;
                if (SysConf::get(StringView(KeyInput), input).isOk())
                        s.input = input.view() == "mics" ? 1 : input.view() == "headset" ? 2 : 0;
                if (auto [v, e] = SysConf::getInt(StringView(KeyMicGain)); e.isOk()) s.micGainDb = v;
                if (auto [v, e] = SysConf::getInt(StringView(KeyHeadsetGain)); e.isOk()) s.headsetGainDb = v;
        }
        return s;
}

// A setting changed (on the task that changed it): the engine's task applies it.
void AudioDevice::settingsChanged(void *arg) {
        auto &d = *static_cast<AudioDevice *>(arg);
        d._settingsChanges.fetch_add(1, std::memory_order_release);
        d._wake.release();
        return;
}

Error AudioDevice::applyVolumeLocked() {
        const int32_t cdb = _settings.muted ? AudioMix::MutedCentiDb : _settings.volumeDb * 100;
        if (cdb == _appliedVolume) return Error::Ok;
        const Error err = _codec.setVolume(cdb);
        if (err.isOk() && _codec.isRunning()) _appliedVolume = cdb;
        return err;
}

void AudioDevice::applySettingsLocked() {
        _settingsSeen = _settingsChanges.load(std::memory_order_acquire);
        _settings = readSettings();
        const Error err = applyVolumeLocked();
        if (err.isError()) bmdsWarn("audio: dsp%u: the volume wasn't set: %s", _number, err.desc());
        if (_adc != nullptr) {
                // The gains at once while it captures (else at its start).
                (void)_adc->setGain(CaptureLayout::Mic1, _settings.micGainDb * 100);
                (void)_adc->setGain(CaptureLayout::Mic2, _settings.micGainDb * 100);
                (void)_adc->setGain(CaptureLayout::Headset, _settings.headsetGainDb * 100);
        }
        if (_state != State::Running) return;
        if (wantedRate() != _rateHz || wantedPeriod() != _periodFrames) {
                const Error rerr = restartLocked(wantedRate(), wantedPeriod());
                if (rerr.isError()) bmdsWarn("audio: dsp%u: the restart failed: %s", _number, rerr.desc());
        }
        return;
}

// ---- Starting and stopping

void AudioDevice::deleteChannels() {
        stopCaptureLocked();
        if (_channel != nullptr) (void)i2s_del_channel(handleOf(_channel));
        _channel = nullptr;
        _channelPeriod = 0;
        return;
}

// devplan/audio.md §28: the inputs read straight from the DMA for @p ms, while it plays.
Error AudioDevice::measureInputs(uint32_t ms, InputLevels &out, uint32_t toneHz) {
        out = {};
        out.toneHz = toneHz;
        if (_adc == nullptr) return Error::NotSupported;
        // Through a capture stream, as a program's: every input raw, at the device's rate.
        const uint32_t rate = timing().rateHz;
        CaptureStream  stream("levels");
        Error err = stream.open({SampleFormat::F32Le, CaptureStream::RawChannels, rate}, rate / 2, MemSpace::Psram);
        if (err.isOk()) err = attachCapture(stream);
        if (err.isError()) {
                stream.close();
                return err;
        }
        constexpr size_t Channels = CaptureStream::RawChannels;
        constexpr size_t ChunkFrames = 240;
        auto *buf = static_cast<float *>(Memory::alloc(MemSpace::Internal, ChunkFrames * Channels * sizeof(float)));
        if (buf == nullptr) err = Error::NoMem;
        // The first 50 ms dropped: the chip's filters and the DMA settling.
        const uint32_t settle = rate / 20;
        const uint32_t wanted = settle + static_cast<uint32_t>(uint64_t(rate) * ms / 1000);
        uint32_t       seen = 0;
        out.slots = Channels;
        // Goertzel at the tone and its 2nd and 3rd harmonics: each input's amplitude there.
        float coeff[InputLevels::Harmonics] = {}, s1[InputLevels::Harmonics][Channels] = {},
              s2[InputLevels::Harmonics][Channels] = {};
        for (size_t h = 0; h < InputLevels::Harmonics; ++h)
                coeff[h] = 2.0f * std::cos(2.0f * 3.14159265f * float(toneHz * (h + 1)) / float(rate));
        while (err.isOk() && seen < wanted) {
                auto [got, rerr] =
                        stream.read(WritableByteSpan(reinterpret_cast<uint8_t *>(buf), ChunkFrames * Channels * 4),
                                    false, Interrupt::current());
                err = rerr;
                const size_t frames = got / (Channels * sizeof(float));
                for (size_t f = 0; f < frames; ++f, ++seen) {
                        if (seen < settle) continue;
                        for (size_t c = 0; c < Channels; ++c) {
                                const float   x = buf[f * Channels + c];
                                const int32_t v = static_cast<int32_t>(x * 32768.0f);
                                const int32_t a = v < 0 ? -v : v;
                                if (a > out.peak[c]) out.peak[c] = a;
                                out.sum[c] += v;
                                out.sumSquares[c] += static_cast<uint64_t>(int64_t(v) * v);
                                if (toneHz == 0) continue;
                                for (size_t h = 0; h < InputLevels::Harmonics; ++h) {
                                        const float s0 = x + coeff[h] * s1[h][c] - s2[h][c];
                                        s2[h][c] = s1[h][c];
                                        s1[h][c] = s0;
                                }
                        }
                        ++out.frames;
                }
        }
        Memory::free(buf);
        out.dropped = stream.droppedFrames();
        detachCapture(stream);
        stream.close();
        if (toneHz != 0 && out.frames != 0)
                for (size_t h = 0; h < InputLevels::Harmonics; ++h)
                        for (size_t c = 0; c < Channels; ++c) {
                                const float power =
                                        s1[h][c] * s1[h][c] + s2[h][c] * s2[h][c] - coeff[h] * s1[h][c] * s2[h][c];
                                out.tone[h][c] = 2.0f * std::sqrt(power > 0 ? power : 0) / float(out.frames);
                        }
        return err;
}

// devplan/audio.md §28: the round trip through the loopback, by the engine's own clocks.
Result<int64_t> AudioDevice::measureLoopback() {
        if (_adc == nullptr) return makeError<int64_t>(Error::NotSupported);
        const uint32_t rate = timing().rateHz;
        CaptureStream  stream("loopback"); // keeps capture running; nobody reads it
        Error err = stream.open({SampleFormat::F32Le, CaptureStream::RawChannels, rate}, rate / 10, MemSpace::Psram);
        if (err.isOk()) err = attachCapture(stream);
        if (err.isError()) {
                stream.close();
                return makeError<int64_t>(err);
        }
        Task::sleep(100); // the ADC's filters settle
        _probe.store(ProbeArmed, std::memory_order_release);
        const Deadline deadline(1000);
        while (_probe.load(std::memory_order_acquire) != ProbeFound && !deadline.isExpired()) Task::sleep(5);
        const bool found = _probe.exchange(ProbeIdle, std::memory_order_acq_rel) == ProbeFound;
        detachCapture(stream);
        stream.close();
        if (!found) return makeError<int64_t>(Error::Timeout);
        return makeResult(_probeInNs - _probeOutNs);
}

void AudioDevice::setSpeaker(bool on) {
        const BoardLine &amp = board().audio.speakerOn;
        if (!amp.isValid() || (on == _speakerOn && _speakerKnown)) return;
        if (const Error err = BoardLines::set(amp, on, 100); err.isError()) {
                bmdsWarn("audio: dsp%u: the speaker's amplifier didn't answer: %s", _number, err.desc());
                return;
        }
        _speakerOn = on;
        _speakerKnown = true;
        return;
}

// Headphones in: the speaker off and the output stereo; out: the speaker on, and mixed down
// where the amplifier takes one side. @p starting: as it starts (logged only on a change after).
void AudioDevice::routeLocked(bool starting) {
        const BoardAudio &a = board().audio;
        bool              headphones = false;
        if (a.headphoneDetect.isValid()) {
                const Result<bool> in = BoardLines::isAsserted(a.headphoneDetect, 100);
                if (in.isError()) return; // tried again in a moment
                headphones = in.value();
        }
        const bool changed = headphones != _headphones;
        _headphones = headphones;
        const bool speaker = a.speakerOn.isValid() && !headphones;
        // The engine reads _mono on its task (where this runs while playing), between fills.
        _mono = _codec.outputChannels() == 1 || (speaker && a.speakerLeftOnly);
        setSpeaker(speaker);
        if (changed && !starting && a.speakerOn.isValid())
                bmdsInfo("audio: dsp%u: %s", _number,
                         headphones ? "headphones in: the speaker off" : "headphones out: the speaker");
        return;
}

const char *AudioDevice::outputName() const {
        const BoardAudio &a = board().audio;
        if (!a.speakerOn.isValid()) return nullptr; // one output: nothing to tell
        return _headphones ? "headphones" : "speaker";
}

Error AudioDevice::makeChannel(uint32_t periodFrames) {
        const BoardAudio &a = board().audio;
        i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
        cc.dma_desc_num = DmaBuffers;
        cc.dma_frame_num = periodFrames;
        cc.auto_clear_after_cb = true; // a buffer not refilled in time plays silence
        i2s_chan_handle_t tx = nullptr;
        esp_err_t         err = i2s_new_channel(&cc, &tx, nullptr);
        if (err != ESP_OK) return Error::fromEspErr(err);
        i2s_std_config_t sc = {};
        sc.clk_cfg = clockFor(DefaultRateHz);
        sc.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO);
        sc.gpio_cfg.mclk = static_cast<gpio_num_t>(a.mclk);
        sc.gpio_cfg.bclk = static_cast<gpio_num_t>(a.bclk);
        sc.gpio_cfg.ws = static_cast<gpio_num_t>(a.ws);
        sc.gpio_cfg.dout = static_cast<gpio_num_t>(a.dout);
        sc.gpio_cfg.din = I2S_GPIO_UNUSED; // capture is another controller's (makeCaptureChannel())
        err = i2s_channel_init_std_mode(tx, &sc);
        if (err == ESP_OK) {
                i2s_event_callbacks_t cbs = {};
                cbs.on_sent = AudioDeviceIsr::sent;
                err = i2s_channel_register_event_callback(tx, &cbs, this);
        }
        if (err != ESP_OK) {
                (void)i2s_del_channel(tx);
                return Error::fromEspErr(err);
        }
        _channel = tx;
        _channelPeriod = periodFrames;
        return Error::Ok;
}

// Capture's channel, while something captures (devplan/audio.md §28): I2S1 as a slave on the
// BCLK and LRCK playback's I2S0 drives, read back from their pins, TDM, four 16-bit slots. (I2S0
// in ESP-IDF's full duplex, capture the internal slave, filled only 16 bytes of each 128 of its
// buffers with what came in: 2 frames in 16, whatever the slot mode or burst size.)
Error AudioDevice::makeCaptureChannel() {
        const BoardAudio    &a = board().audio;
        const CaptureLayout &layout = _adc->layout();
        if (uint32_t(layout.slots) * layout.slotBits != CaptureFrameBits) return Error::NotSupported;
        i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(CaptureController, I2S_ROLE_SLAVE);
        cc.dma_desc_num = DmaBuffers;
        cc.dma_frame_num = _periodFrames;
        i2s_chan_handle_t rx = nullptr;
        esp_err_t         err = i2s_new_channel(&cc, nullptr, &rx);
        if (err != ESP_OK) return Error::fromEspErr(err);
        i2s_tdm_config_t rc = {};
        rc.clk_cfg = captureClockFor(_rateHz);
        rc.slot_cfg = I2S_TDM_PHILIPS_SLOT_DEFAULT_CONFIG(
                layout.slotBits == 32 ? I2S_DATA_BIT_WIDTH_32BIT : I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO,
                static_cast<i2s_tdm_slot_mask_t>((1u << layout.slots) - 1)); // I2S_TDM_SLOT0 up
        rc.gpio_cfg.mclk = I2S_GPIO_UNUSED;
        rc.gpio_cfg.bclk = static_cast<gpio_num_t>(a.bclk);
        rc.gpio_cfg.ws = static_cast<gpio_num_t>(a.ws);
        rc.gpio_cfg.dout = I2S_GPIO_UNUSED;
        rc.gpio_cfg.din = static_cast<gpio_num_t>(a.din);
        // ESP-IDF warns that BCLK and LRCK are reserved (I2S0 drives them, as meant): quiet for this.
        const esp_log_level_t level = esp_log_level_get("i2s_common");
        esp_log_level_set("i2s_common", ESP_LOG_ERROR);
        err = i2s_channel_init_tdm_mode(rx, &rc);
        esp_log_level_set("i2s_common", level);
        if (err == ESP_OK) {
                i2s_event_callbacks_t cbs = {};
                cbs.on_recv = AudioDeviceIsr::received;
                err = i2s_channel_register_event_callback(rx, &cbs, this);
        }
        if (err != ESP_OK) {
                (void)i2s_del_channel(rx);
                return Error::fromEspErr(err);
        }
        _rxChannel = rx;
        return Error::Ok;
}

Error AudioDevice::startLocked(uint32_t rateHz, uint32_t periodFrames) {
        // Check the rate and period before touching anything.
        if (rateSupported(rateHz).isError()) return Error::NotSupported;
        if (periodFrames < MinClientPeriodFrames || periodFrames > MaxPeriodFrames) return Error::NotSupported;
        if (_state == State::Running) {
                if (rateHz == _rateHz && periodFrames == _periodFrames) return Error::Ok;
                return restartLocked(rateHz, periodFrames);
        }
        if (!_task.isRunning()) {
                Task::Config tc;
                tc.name = "audio";
                tc.stackBytes = 4096;
                tc.priority = CONFIG_BMDS_AUDIO_PRIORITY;
                // Off the display's core, where the synths' real-time threads and the presenters
                // are: left to chance (its first float pins it), it joined them there and the
                // presenter missed frames (devplan/demo.md §10, 2026-11-06).
                tc.core = 0;
                const Error err = _task.start(tc, taskEntry, this);
                if (err.isError()) return err;
        }
        if (_mix == nullptr) {
                const size_t bytes = MaxPeriodFrames * 2 * sizeof(float);
                _mix = static_cast<float *>(Memory::alloc(MemSpace::Internal, bytes));
                _scratch = static_cast<float *>(Memory::alloc(MemSpace::Internal, bytes));
                if (_mix == nullptr || _scratch == nullptr) {
                        Memory::free(_mix);
                        Memory::free(_scratch);
                        _mix = _scratch = nullptr;
                        return Error::NoMem;
                }
        }
        Error err = _codec.attach();
        // The DMA buffers are a period each: another period, another channel.
        if (err.isOk() && _channel != nullptr && _channelPeriod != periodFrames) deleteChannels();
        if (err.isOk() && _channel == nullptr) err = makeChannel(periodFrames);
        if (err.isOk()) {
                const i2s_std_clk_config_t clk = clockFor(rateHz);
                err = Error::fromEspErr(i2s_channel_reconfig_std_clock(handleOf(_channel), &clk));
        }
        // The streams attached follow the rate (the engine isn't running them).
        for (auto &slot : _slots) {
                AudioStream *s = slot.load(std::memory_order_acquire);
                if (err.isOk() && s != nullptr) err = s->prepare(rateHz, periodFrames);
        }
        for (auto &slot : _captures) {
                CaptureStream *s = slot.load(std::memory_order_acquire);
                if (err.isOk() && s != nullptr) err = s->prepare(rateHz, periodFrames);
        }
        if (err.isError()) {
                _state = State::Faulted;
                _lastError = err;
                dropAll();
                return err;
        }
        _rateHz = rateHz;
        _periodFrames = periodFrames;
        _mclkHz = 0;
        _apllHz = 0;
        _haveFirst = false;
        _idlePeriods = 0;
        _limiter.setRate(rateHz);
        _measuredMilliHz.store(0, std::memory_order_relaxed);
        _measuredMs.store(0, std::memory_order_relaxed);
        _periods.store(0, std::memory_order_relaxed);
        _late.store(0, std::memory_order_relaxed);
        _fillUsLast.store(0, std::memory_order_relaxed);
        _fillUsMax.store(0, std::memory_order_relaxed);
        _limited.store(0, std::memory_order_relaxed);
        _mixedPeriods.store(0, std::memory_order_relaxed);
        _mixedUs.store(0, std::memory_order_relaxed);
        _waitedUs.store(0, std::memory_order_relaxed);
        _framesFilled = 0;
        _tail = _head.load(std::memory_order_acquire);
        // The volume goes in with the codec's start (which resets the chip).
        _appliedVolume = INT32_MIN;
        (void)applyVolumeLocked();
        _settled.store(false, std::memory_order_relaxed);
        _active.store(true, std::memory_order_release);
        err = Error::fromEspErr(i2s_channel_enable(handleOf(_channel)));
        // MCLK runs from here: the codec needs it to start.
        if (err.isOk()) err = _codec.start(rateHz * MclkMultiple, rateHz);
        if (err.isError()) {
                _active.store(false, std::memory_order_release);
                (void)i2s_channel_disable(handleOf(_channel));
                _state = State::Faulted;
                _lastError = err;
                {
                        Mutex::Locker filling(_fillLock, WaitForever);
                        dropAll();
                }
                return err;
        }
        _appliedVolume = _settings.muted ? AudioMix::MutedCentiDb : _settings.volumeDb * 100;
        i2s_tuning_info_t info = {};
        if (i2s_channel_tune_rate(handleOf(_channel), nullptr, &info) == ESP_OK)
                _mclkHz = static_cast<uint32_t>(info.curr_mclk_hz);
        uint32_t apll = 0;
        if (esp_clk_tree_src_get_freq_hz(SOC_MOD_CLK_APLL, ESP_CLK_TREE_SRC_FREQ_PRECISION_EXACT, &apll) == ESP_OK)
                _apllHz = apll;
        _state = State::Running;
        _lastError = Error::Ok;
        // The speaker or the headphones, the codec playing (the amplifier on after it: no pop).
        _jackPeriods = 0;
        routeLocked(true);
        // Capture again after a restart (a new rate or period).
        if (_captureCount + _rtInputs != 0) {
                const Error cerr = startCaptureLocked();
                if (cerr.isError()) bmdsWarn("audio: dsp%u: capture didn't restart: %s", _number, cerr.desc());
        }
        // /flash's writes wait while it plays: a flash write stops the engine (devplan/cfg.md §3).
        if (!_holdingFlash) FlashWrites::hold();
        _holdingFlash = true;
        // Periods the DMA played while the codec started (a restart on the engine's own task
        // can't fill them) were silence anyway: lateness counts from here.
        _settled.store(true, std::memory_order_release);
        return Error::Ok;
}

Error AudioDevice::restartLocked(uint32_t rateHz, uint32_t periodFrames) {
        (void)stopLocked(true);
        return startLocked(rateHz, periodFrames);
}

Error AudioDevice::stopLocked(bool keepStreams) {
        if (_state == State::Stopped) return Error::Ok;
        if (_state == State::Running && !keepStreams && attachedCount() > 0 &&
            _task.handle() != xTaskGetCurrentTaskHandle()) {
                // Tones fade out; the engine drops each once the DMA has sent its last period.
                for (auto &slot : _slots) {
                        AudioStream *s = slot.load(std::memory_order_acquire);
                        if (s != nullptr) s->cancel();
                }
                Semaphore       wake(1, 0);
                WaitList::Entry entry(_dropped, wake);
                const Deadline  deadline(FadeMs + (DmaBuffers + 1) * periodMs(_periodFrames, _rateHz) + StopMarginMs);
                while (entry.isAdded() && attachedCount() > 0)
                        if (wake.acquire(deadline).isError()) break;
        }
        // The amplifier off before the codec stops (no pop); capture stopped (and, for good,
        // its streams let go: their readers return what they have).
        setSpeaker(false);
        stopCaptureLocked();
        if (!keepStreams && _captureCount != 0) {
                {
                        Mutex::Locker filling(_fillLock, WaitForever);
                        for (auto &slot : _captures) {
                                CaptureStream *s = slot.exchange(nullptr, std::memory_order_acq_rel);
                                if (s != nullptr) s->setAttached(false);
                        }
                }
                _captureCount = 0;
        }
        if (!keepStreams && _rtInputs != 0) {
                // The real-time clients are dropped too: each counts again as it joins again.
                Mutex::Locker rt(_rtLock, WaitForever);
                for (RtStream *r : _realtime)
                        if (r != nullptr) r->_inputCounted = false;
                _rtInputs = 0;
        }
        const Error err = _state == State::Running ? _codec.stop() : Error::Ok;
        _active.store(false, std::memory_order_release);
        _wake.release(); // an engine waiting for its real-time clients gives up
        if (_channel != nullptr) (void)i2s_channel_disable(handleOf(_channel));
        {
                // The task isn't filling once it is out of here (and won't again: not active).
                Mutex::Locker filling(_fillLock, WaitForever);
                if (!keepStreams) dropAll();
        }
        if (!keepStreams) {
                // Stopped for good (not a restart): the channel's DMA buffers and the mix's go back
                // to internal RAM (about 20 KB), made again by the next start.
                deleteChannels();
                Memory::free(_mix);
                Memory::free(_scratch);
                _mix = _scratch = nullptr;
        }
        _state = State::Stopped;
        if (_holdingFlash) FlashWrites::release();
        _holdingFlash = false;
        return err;
}

Error AudioDevice::stop() {
        Mutex::Locker locker(_lock, WaitForever);
        _held = false;
        _rateOverride = 0;
        return stopLocked(false);
}

Error AudioDevice::hold(uint32_t rateHz) {
        Mutex::Locker locker(_lock, WaitForever);
        if (rateHz != 0 && rateSupported(rateHz).isError()) return Error::NotSupported;
        _rateOverride = rateHz;
        const Error err = startLocked(wantedRate(), wantedPeriod());
        if (err.isOk()) _held = true;
        return err;
}

// ---- Streams

size_t AudioDevice::attachedCount() const {
        size_t n = 0;
        for (const auto &slot : _slots) n += slot.load(std::memory_order_acquire) != nullptr;
        return n;
}

Error AudioDevice::attach(AudioStream &stream) {
        Mutex::Locker locker(_lock, WaitForever);
        return attachLocked(stream);
}

Error AudioDevice::attachLocked(AudioStream &stream) {
        if (stream._state.load(std::memory_order_acquire) != AudioStream::Idle) return Error::InvalidState;
        if (_exclusive != nullptr && &stream != _exclusive) return Error::Busy;
        std::atomic<AudioStream *> *free = nullptr;
        for (auto &slot : _slots)
                if (free == nullptr && slot.load(std::memory_order_acquire) == nullptr) free = &slot;
        if (free == nullptr) return Error::Full;
        // Stopped, or running at a rate or period no longer wanted (real-time clients came or went).
        if (_state != State::Running || wantedRate() != _rateHz || wantedPeriod() != _periodFrames) {
                const Error err = startLocked(wantedRate(), wantedPeriod());
                if (err.isError()) return err;
        }
        const Error err = stream.prepare(_rateHz, _periodFrames);
        if (err.isError()) return err;
        stream._tallies = _tallies;
        (void)stream._gone.tryAcquire(); // released once per attach, when the engine lets go
        stream._detach.store(false, std::memory_order_relaxed);
        stream._state.store(AudioStream::Attached, std::memory_order_release);
        _idlePeriods = 0;
        free->store(&stream, std::memory_order_release);
        return Error::Ok;
}

void AudioDevice::detach(AudioStream &stream) {
        if (stream._state.load(std::memory_order_acquire) == AudioStream::Idle) return;
        stream._detach.store(true, std::memory_order_release);
        if (stream._gone.acquire(DetachWaitMs).isError()) {
                // The engine isn't running it: take it out here.
                Mutex::Locker locker(_lock, WaitForever);
                Mutex::Locker filling(_fillLock, WaitForever);
                for (auto &slot : _slots)
                        if (slot.load(std::memory_order_acquire) == &stream)
                                slot.store(nullptr, std::memory_order_release);
        }
        stream._state.store(AudioStream::Idle, std::memory_order_release);
        stream._detach.store(false, std::memory_order_relaxed);
        Mutex::Locker locker(_lock, WaitForever); // nobody is describing it now
        return;
}

void AudioDevice::reclaim(AudioStream &stream) {
        if (stream._state.load(std::memory_order_acquire) != AudioStream::Over) return;
        (void)stream._gone.acquire(DetachWaitMs); // released already: the engine let go of it
        stream._state.store(AudioStream::Idle, std::memory_order_release);
        return;
}

// The engine lets go of @p stream (with the fill lock held, or the device stopped).
void AudioDevice::drop(size_t slot, AudioStream &stream) {
        _slots[slot].store(nullptr, std::memory_order_release);
        stream._state.store(AudioStream::Over, std::memory_order_release);
        stream._waiters.notify();
        _dropped.notify();
        stream._gone.release(); // the last touch: its owner may free it now
        return;
}

void AudioDevice::dropAll() {
        for (size_t i = 0; i < MaxStreams; ++i) {
                AudioStream *s = _slots[i].load(std::memory_order_acquire);
                if (s != nullptr) drop(i, *s);
        }
        return;
}

Result<uint32_t> AudioDevice::playTone(uint32_t frequencyHz, uint32_t durationMs, int32_t levelCentiDb,
                                       SineTone::Slots slots) {
        Mutex::Locker  locker(_lock, WaitForever);
        const uint32_t rate = _state == State::Running ? _rateHz : wantedRate();
        if (frequencyHz == 0 || frequencyHz >= rate / 2 || durationMs == 0) return makeError<uint32_t>(Error::Invalid);
        size_t i = 0;
        for (; i < MaxTones; ++i) {
                reclaim(_tones[i]);
                if (_tones[i]._state.load(std::memory_order_acquire) == AudioStream::Idle) break;
        }
        if (i == MaxTones) return makeError<uint32_t>(Error::Busy);
        ToneStream &t = _tones[i];
        t.setTone(frequencyHz, durationMs, levelCentiDb, slots);
        const uint32_t generation = _toneGeneration[i].fetch_add(1, std::memory_order_acq_rel) + 1;
        const Error    err = attachLocked(t);
        if (err.isError()) return makeError<uint32_t>(err);
        return makeResult(generation * MaxTones + static_cast<uint32_t>(i));
}

Error AudioDevice::waitTone(uint32_t id, Interrupt *interrupt) {
        const size_t    i = id % MaxTones;
        const uint32_t  generation = id / MaxTones;
        ToneStream     &t = _tones[i];
        Semaphore       wake(1, 0);
        WaitList::Entry entry(t.waiters(), wake);
        if (!entry.isAdded()) return Error::Busy;
        const Deadline forever(WaitForever);
        while (_toneGeneration[i].load(std::memory_order_acquire) == generation && !t.isOver()) {
                const Error err = Interrupt::wait(interrupt, wake, forever);
                if (err.isError()) return err;
        }
        return Error::Ok;
}

void AudioDevice::cancelTone(uint32_t id) {
        const size_t i = id % MaxTones;
        if (_toneGeneration[i].load(std::memory_order_acquire) == id / MaxTones) _tones[i].cancel();
        return;
}

Error AudioDevice::playSound(SystemSound sound) {
        const auto n = static_cast<size_t>(sound);
        if (n >= SystemSoundCount) return Error::Invalid;
        if (isExclusive()) {
                _soundsDropped.fetch_add(1, std::memory_order_relaxed);
                return Error::Ok;
        }
        Mutex::Locker locker(_lock, WaitForever);
        ToneStream   &s = _sounds[n];
        reclaim(s);
        if (s._state.load(std::memory_order_acquire) != AudioStream::Idle) return Error::Ok; // sounding already
        s.setSound(sound);
        return attachLocked(s);
}

// ---- Status

AudioDevice::Status AudioDevice::status() {
        Mutex::Locker locker(_lock, WaitForever);
        Status        s;
        s.state = _state;
        s.rateHz = _rateHz;
        s.periodFrames = _periodFrames;
        s.mclkAskedHz = _rateHz * MclkMultiple;
        s.mclkHz = _mclkHz;
        s.apllHz = _apllHz;
        s.measuredMilliHz = _measuredMilliHz.load(std::memory_order_relaxed);
        s.measuredMs = _measuredMs.load(std::memory_order_relaxed);
        s.periods = _periods.load(std::memory_order_relaxed);
        s.late = _late.load(std::memory_order_relaxed);
        s.fillUsLast = _fillUsLast.load(std::memory_order_relaxed);
        s.fillUsMax = _fillUsMax.load(std::memory_order_relaxed);
        s.limited = _limited.load(std::memory_order_relaxed);
        s.mixedPeriods = _mixedPeriods.load(std::memory_order_relaxed);
        s.mixedUs = _mixedUs.load(std::memory_order_relaxed);
        s.volumeDb = _settings.volumeDb;
        s.muted = _settings.muted;
        s.held = _held;
        s.streams = attachedCount();
        for (const ToneStream &t : _tones) s.toneActive |= t.isPlaying();
        for (const auto &slot : _slots) {
                const AudioStream *a = slot.load(std::memory_order_acquire);
                s.realtime += a != nullptr && a->kind() == AudioStream::Kind::Realtime;
        }
        s.exclusive = _exclusive != nullptr;
        s.soundsDropped = _soundsDropped.load(std::memory_order_relaxed);
        s.waitedUs = _waitedUs.load(std::memory_order_relaxed);
        s.underruns = _tallies[size_t(AudioStream::Tally::Underrun)].load(std::memory_order_relaxed);
        s.clientLate = _tallies[size_t(AudioStream::Tally::ClientLate)].load(std::memory_order_relaxed);
        s.clientSkipped = _tallies[size_t(AudioStream::Tally::ClientSkipped)].load(std::memory_order_relaxed);
        s.clientThrottled = _tallies[size_t(AudioStream::Tally::ClientThrottled)].load(std::memory_order_relaxed);
        return s;
}

AudioDevice::Timing AudioDevice::timing() {
        Mutex::Locker locker(_lock, WaitForever);
        if (_state == State::Running) return Timing{_rateHz, _periodFrames};
        return Timing{wantedRate(), wantedPeriod()};
}

Error AudioDevice::addClient() {
        if (isExclusive()) return Error::Busy;
        uint8_t n = _clients.load(std::memory_order_relaxed);
        do {
                if (n >= MaxClients) return Error::Busy;
        } while (!_clients.compare_exchange_weak(n, static_cast<uint8_t>(n + 1), std::memory_order_acq_rel));
        return Error::Ok;
}

void AudioDevice::removeClient() {
        _clients.fetch_sub(1, std::memory_order_acq_rel);
        return;
}

size_t AudioDevice::streamLines(StreamLine *out, size_t max) {
        Mutex::Locker locker(_lock, WaitForever);
        size_t        n = 0;
        for (auto &slot : _slots) {
                AudioStream *s = slot.load(std::memory_order_acquire);
                if (s == nullptr || n >= max) continue;
                char about[96];
                s->describe(about, sizeof(about));
                const char *state = s->_state.load(std::memory_order_acquire) == AudioStream::Ending ? " (ending)" : "";
                std::snprintf(out[n].text, sizeof(out[n].text), "%s: %s%s", s->label(), about, state);
                ++n;
        }
        return n;
}

// ---- The engine

void AudioDevice::taskEntry(void *arg) {
        static_cast<AudioDevice *>(arg)->run();
        return;
}

void AudioDevice::run() {
        for (;;) {
                (void)_wake.acquire(WaitForever);
                // Control work after each period: with a real-time client stalled, each fill waits
                // until the next end-of-frame, so there is always another buffer to fill.
                for (bool more = true; more;) {
                        {
                                Mutex::Locker  filling(_fillLock, WaitForever);
                                const uint32_t head = _head.load(std::memory_order_acquire);
                                more = _tail != head;
                                if (more) {
                                        // Behind by more than the ring holds: those buffers have played.
                                        if (head - _tail > RingSize) _tail = head - RingSize;
                                        const Finished f = _ring[_tail % RingSize];
                                        ++_tail;
                                        if (_active.load(std::memory_order_acquire)) fill(f);
                                }
                        }
                        // Captured periods: to every capture stream.
                        while (_rxTail != _rxHead.load(std::memory_order_acquire)) {
                                const uint32_t head = _rxHead.load(std::memory_order_acquire);
                                if (head - _rxTail > DmaBuffers * 2)
                                        _rxTail = head - DmaBuffers * 2; // behind: played over
                                const Captured c = _rxRing[_rxTail % (DmaBuffers * 2)];
                                ++_rxTail;
                                Mutex::Locker filling(_fillLock, WaitForever);
                                if (_captureOn) capture(c);
                        }
                        control();
                }
        }
}

// The headset mic, not the built-in mics, for a one- or two-channel capture (always, where the
// board has no built-in mics).
bool AudioDevice::headsetInput() const {
        return !_adc->layout().has(CaptureLayout::Mic1) || _settings.input == 2 ||
               (_settings.input == 0 && _headphones);
}

// A captured period (the engine's, under _fillLock): the chip's frames (its layout says which
// slot is which: devplan/audio.md §28, §29) to floats, every input and the chosen pair.
void AudioDevice::capture(const Captured &c) {
        const uint32_t       frames = _periodFrames;
        const CaptureLayout &layout = _adc->layout();
        (void)esp_cache_msync(const_cast<void *>(c.buffer), frames * layout.frameBytes(), ESP_CACHE_MSYNC_FLAG_DIR_M2C);
        layout.toRaw(c.buffer, frames, _inRaw);
        const bool headset = headsetInput();
        for (uint32_t f = 0; f < frames; ++f) {
                const float *raw = _inRaw + f * CaptureStream::RawChannels;
                _inStereo[f * 2] = headset ? raw[CaptureLayout::Headset] : raw[CaptureLayout::Mic1];
                _inStereo[f * 2 + 1] = headset ? raw[CaptureLayout::Headset] : raw[CaptureLayout::Mic2];
        }
        const int64_t ns = c.timeUs * 1000;
        for (auto &slot : _captures) {
                CaptureStream *s = slot.load(std::memory_order_acquire);
                if (s != nullptr) s->push(_inStereo, _inRaw, frames, ns);
        }
        // `audio loopback`: the click found in the loopback; its frame's time from the period's.
        if (_probe.load(std::memory_order_acquire) == ProbeSent)
                for (uint32_t f = 0; f < frames; ++f) {
                        const float v = _inRaw[f * CaptureStream::RawChannels + CaptureLayout::Loopback];
                        if (v > ProbeThreshold || v < -ProbeThreshold) {
                                _probeInNs = ns - int64_t(frames - 1 - f) * 1'000'000'000 / _rateHz;
                                _probe.store(ProbeFound, std::memory_order_release);
                                break;
                        }
                }
        // Real-time clients that take input: the period, for their next cycle.
        if (_rtInputs != 0)
                for (auto &slot : _slots) {
                        AudioStream *s = slot.load(std::memory_order_acquire);
                        if (s != nullptr && s->kind() == AudioStream::Kind::Realtime)
                                static_cast<RtStream *>(s)->putInput(_inStereo, frames);
                }
        return;
}

uint32_t AudioDevice::inputCodes(uint8_t channels) const {
        using C = InputCode;
        if (_adc == nullptr) return 0;
        if (channels == CaptureStream::RawChannels) {
                // Each raw input the board has; NONE for the rest.
                constexpr C Codes[CaptureLayout::Inputs] = {C::Mic1, C::Mic2, C::Loopback, C::Headset};
                const auto &layout = _adc->layout();
                uint32_t    codes = 0;
                for (size_t i = 0; i < CaptureLayout::Inputs; ++i)
                        if (layout.has(i)) codes |= uint32_t(Codes[i]) << (4 * i);
                return codes;
        }
        if (headsetInput())
                return channels == 1 ? uint32_t(C::Headset) : uint32_t(C::Headset) | uint32_t(C::Headset) << 4;
        return channels == 1 ? uint32_t(C::Mics) : uint32_t(C::Mic1) | uint32_t(C::Mic2) << 4;
}

// ---- Capture

Error AudioDevice::attachCapture(CaptureStream &stream) {
        Mutex::Locker locker(_lock, WaitForever);
        if (_adc == nullptr) return Error::NotSupported;
        if (stream.isAttached()) return Error::Ok;
        std::atomic<CaptureStream *> *free = nullptr;
        for (auto &slot : _captures)
                if (free == nullptr && slot.load(std::memory_order_acquire) == nullptr) free = &slot;
        if (free == nullptr) return Error::Full;
        if (_state != State::Running) {
                const Error err = startLocked(wantedRate(), wantedPeriod());
                if (err.isError()) return err;
        }
        Error err = stream.prepare(_rateHz, _periodFrames);
        if (err.isError()) return err;
        stream.reset();
        if (_captureCount + _rtInputs == 0) {
                err = startCaptureLocked();
                if (err.isError()) return err;
        }
        stream.setAttached(true);
        {
                Mutex::Locker filling(_fillLock, WaitForever);
                free->store(&stream, std::memory_order_release);
        }
        ++_captureCount;
        _idlePeriods = 0;
        return Error::Ok;
}

void AudioDevice::detachCapture(CaptureStream &stream) {
        Mutex::Locker locker(_lock, WaitForever);
        bool          found = false;
        {
                // The engine pushes under _fillLock: out of it, it is done with the stream.
                Mutex::Locker filling(_fillLock, WaitForever);
                for (auto &slot : _captures)
                        if (slot.load(std::memory_order_acquire) == &stream) {
                                slot.store(nullptr, std::memory_order_release);
                                found = true;
                        }
        }
        stream.setAttached(false);
        if (!found) return;
        if (--_captureCount == 0 && _rtInputs == 0) stopCaptureLocked();
        return;
}

// The chip started for the running rate, its DMA after (under _lock; the device running).
Error AudioDevice::startCaptureLocked() {
        if (_captureOn) return Error::Ok;
        if (_state != State::Running) return Error::InvalidState;
        const size_t floats = size_t(_periodFrames) * (2 + CaptureStream::RawChannels);
        Memory::free(_inStereo);
        _inStereo = static_cast<float *>(Memory::alloc(MemSpace::Internal, floats * sizeof(float)));
        if (_inStereo == nullptr) return Error::NoMem;
        _inRaw = _inStereo + size_t(_periodFrames) * 2;
        (void)_adc->setGain(CaptureLayout::Mic1, _settings.micGainDb * 100);
        (void)_adc->setGain(CaptureLayout::Mic2, _settings.micGainDb * 100);
        (void)_adc->setGain(CaptureLayout::Loopback, LoopbackGainCentiDb);
        (void)_adc->setGain(CaptureLayout::Headset, _settings.headsetGainDb * 100);
        Error err = _adc->attach();
        if (err.isOk()) err = _adc->start(_rateHz * MclkMultiple, _rateHz);
        if (err.isOk()) err = makeCaptureChannel();
        if (err.isOk()) {
                _rxTail = _rxHead.load(std::memory_order_acquire);
                err = Error::fromEspErr(i2s_channel_enable(handleOf(_rxChannel)));
        }
        if (err.isError()) {
                bmdsWarn("audio: dsp%u: capture: %s (%s register 0x%02x)", _number, err.desc(), _adc->name(),
                         unsigned(_adc->faultRegister() & 0xff));
                if (_rxChannel != nullptr) (void)i2s_del_channel(handleOf(_rxChannel));
                _rxChannel = nullptr;
                (void)_adc->stop();
                Memory::free(_inStereo);
                _inStereo = _inRaw = nullptr;
                return err;
        }
        _captureOn = true;
        return Error::Ok;
}

void AudioDevice::stopCaptureLocked() {
        if (!_captureOn) return;
        {
                Mutex::Locker filling(_fillLock, WaitForever);
                _captureOn = false;
        }
        if (_rxChannel != nullptr) {
                (void)i2s_channel_disable(handleOf(_rxChannel));
                (void)i2s_del_channel(handleOf(_rxChannel));
                _rxChannel = nullptr;
        }
        (void)_adc->stop();
        Memory::free(_inStereo);
        _inStereo = _inRaw = nullptr;
        return;
}

// Between periods: settings to apply, and the idle stop. Never waits for the lock (a caller
// holding it may be waiting for this task): tried again next period.
void AudioDevice::control() {
        if (_realtimeCount.load(std::memory_order_relaxed) != 0) throttleStalled();
        const bool settings = _settingsChanges.load(std::memory_order_acquire) != _settingsSeen;
        const bool idle = _active.load(std::memory_order_acquire) && !_held &&
                          _idlePeriods * periodMs(_periodFrames, _rateHz) >= IdleMs;
        // Headphones (no interrupt from the board's detect line: looked at while playing).
        const bool jack = board().audio.headphoneDetect.isValid() && _active.load(std::memory_order_acquire) &&
                          ++_jackPeriods * periodMs(_periodFrames, _rateHz) >= JackMs;
        if (!settings && !idle && !jack) return;
        if (_lock.tryLock().isError()) return;
        if (jack && _state == State::Running) {
                _jackPeriods = 0;
                routeLocked(false);
        }
        if (settings) applySettingsLocked();
        if (idle && !_held && _state == State::Running && attachedCount() == 0 && _captureCount == 0 && _rtInputs == 0)
                (void)stopLocked(false);
        _lock.unlock();
        return;
}

void AudioDevice::fill(const Finished &f) {
        const int64_t  started = esp_timer_get_time();
        const uint32_t frames = _periodFrames;
        const uint32_t now = _sequence.load(std::memory_order_relaxed);
        bool           any = false;
        bool           realtime = false;
        // Real-time clients first: they make their periods while the rest is mixed. Each has
        // until the next end-of-frame, a period on; the buffer plays a period after that.
        const int64_t periodUs = static_cast<int64_t>(frames) * 1'000'000 / _rateHz;
        for (auto &slot : _slots) {
                AudioStream *s = slot.load(std::memory_order_acquire);
                if (s == nullptr || s->kind() != AudioStream::Kind::Realtime ||
                    s->_state.load(std::memory_order_relaxed) != AudioStream::Attached ||
                    s->_detach.load(std::memory_order_acquire))
                        continue;
                static_cast<RtStream *>(s)->offer(_framesFilled, frames, (f.timeUs + periodUs) * 1000,
                                                  (f.timeUs + (DmaBuffers - 1) * periodUs) * 1000);
                realtime = true;
        }
        for (size_t i = 0; i < MaxStreams; ++i) {
                AudioStream *s = _slots[i].load(std::memory_order_acquire);
                if (s == nullptr) continue;
                if (!any) std::memset(_mix, 0, frames * 2 * sizeof(float));
                any = true;
                if (s->_detach.load(std::memory_order_acquire)) {
                        drop(i, *s);
                        continue;
                }
                const uint8_t state = s->_state.load(std::memory_order_relaxed);
                if (state == AudioStream::Attached) {
                        if (s->kind() == AudioStream::Kind::Realtime) continue; // after the wait
                        if (!s->render(_mix, frames, _scratch)) {
                                // Its last period is in this buffer: over once the DMA has sent it.
                                s->_endAt = f.sequence + DmaBuffers;
                                s->_state.store(AudioStream::Ending, std::memory_order_release);
                        }
                } else if (state == AudioStream::Ending && static_cast<int32_t>(now - s->_endAt) >= 0) {
                        drop(i, *s);
                }
        }
        int64_t waited = 0;
        if (realtime) {
                const int64_t before = esp_timer_get_time();
                waitRealtime(f);
                waited = esp_timer_get_time() - before;
                _waitedUs.fetch_add(static_cast<uint64_t>(waited), std::memory_order_relaxed);
                for (auto &slot : _slots) {
                        AudioStream *s = slot.load(std::memory_order_acquire);
                        if (s == nullptr || s->kind() != AudioStream::Kind::Realtime ||
                            s->_state.load(std::memory_order_relaxed) != AudioStream::Attached)
                                continue;
                        if (!s->render(_mix, frames, _scratch)) {
                                s->_endAt = f.sequence + DmaBuffers;
                                s->_state.store(AudioStream::Ending, std::memory_order_release);
                        }
                }
        }
        _framesFilled += frames;
        // Nothing playing: the buffer was cleared after the DMA sent it (auto_clear).
        if (any) {
                // Exclusive: the client's samples as they are, only clamped.
                if (!_exclusiveOn.load(std::memory_order_acquire)) _limiter.process(_mix, frames);
                AudioMix::toSlots(_mix, f.buffer, frames, _mono);
                (void)esp_cache_msync(f.buffer, frames * FrameBytes, ESP_CACHE_MSYNC_FLAG_DIR_C2M);
                _limited.store(_limiter.limitedFrames(), std::memory_order_relaxed);
                _idlePeriods = 0;
        } else {
                ++_idlePeriods;
        }
        // `audio loopback`'s click: at this buffer's first frames, which leave the DMA when the
        // buffers ahead of it have (as a real-time client's play_ns).
        if (_probe.load(std::memory_order_acquire) == ProbeArmed) {
                for (uint32_t i = 0; i < ProbeFrames && i < frames; ++i)
                        f.buffer[2 * i] = f.buffer[2 * i + 1] = ProbeLevel;
                (void)esp_cache_msync(f.buffer, frames * FrameBytes, ESP_CACHE_MSYNC_FLAG_DIR_C2M);
                _probeOutNs = (f.timeUs + int64_t(DmaBuffers - 1) * int64_t(frames) * 1'000'000 / _rateHz) * 1000;
                _probe.store(ProbeSent, std::memory_order_release);
        }
        // Late: the DMA has come round to this buffer (DmaBuffers - 1 EOFs on).
        if (_sequence.load(std::memory_order_relaxed) - f.sequence >= DmaBuffers - 1 &&
            _settled.load(std::memory_order_acquire))
                _late.fetch_add(1, std::memory_order_relaxed);
        _periods.fetch_add(1, std::memory_order_relaxed);
        // The frame rate, by the EOFs' times since the first (esp_timer runs from the crystal).
        if (!_haveFirst) {
                _firstSequence = f.sequence;
                _firstUs = f.timeUs;
                _haveFirst = true;
        } else if (f.timeUs - _firstUs >= 1'000'000) {
                const uint64_t played = static_cast<uint64_t>(f.sequence - _firstSequence) * frames;
                const uint64_t us = static_cast<uint64_t>(f.timeUs - _firstUs);
                _measuredMilliHz.store(static_cast<uint32_t>(played * 1'000'000'000ull / us),
                                       std::memory_order_relaxed);
                _measuredMs.store(static_cast<uint32_t>(us / 1000), std::memory_order_relaxed);
        }
        // The engine's own time: without the wait for real-time clients.
        const auto took = static_cast<uint32_t>(esp_timer_get_time() - started - waited);
        if (any) {
                _mixedPeriods.fetch_add(1, std::memory_order_relaxed);
                _mixedUs.fetch_add(took, std::memory_order_relaxed);
        }
        _fillUsLast.store(took, std::memory_order_relaxed);
        if (took > _fillUsMax.load(std::memory_order_relaxed)) _fillUsMax.store(took, std::memory_order_relaxed);
        return;
}

// Waits until each real-time client offered a period has ended it, or the next end-of-frame
// (the deadline), or a stop. The clients' cycle() and the interrupt both release _wake; a
// release that comes after a look is never lost (the semaphore keeps it).
void AudioDevice::waitRealtime(const Finished &f) {
        for (;;) {
                if (!_active.load(std::memory_order_acquire) || _sequence.load(std::memory_order_acquire) != f.sequence)
                        return;
                bool done = true;
                for (auto &slot : _slots) {
                        AudioStream *s = slot.load(std::memory_order_acquire);
                        if (s == nullptr || s->kind() != AudioStream::Kind::Realtime ||
                            s->_detach.load(std::memory_order_acquire))
                                continue;
                        done = done && static_cast<RtStream *>(s)->isDone();
                }
                if (done) return;
                (void)_wake.acquire(WaitForever);
        }
}

// ---- Real-time clients

Error AudioDevice::addRealtime(RtStream &stream) {
        Mutex::Locker locker(_rtLock, WaitForever);
        for (RtStream *&r : _realtime) {
                if (r != nullptr) continue;
                r = &stream;
                stream._task.store(nullptr, std::memory_order_relaxed);
                stream._throttledNow.store(false, std::memory_order_relaxed);
                _realtimeCount.fetch_add(1, std::memory_order_relaxed);
                return Error::Ok;
        }
        return Error::Busy;
}

void AudioDevice::removeRealtime(RtStream &stream) {
        Mutex::Locker locker(_rtLock, WaitForever);
        for (RtStream *&r : _realtime) {
                if (r != &stream) continue;
                // Still listed, so its thread hasn't been deleted (forgetTask() comes first).
                void *task = stream._task.exchange(nullptr, std::memory_order_acq_rel);
                if (task != nullptr && !stream._throttledNow.load(std::memory_order_relaxed))
                        vTaskPrioritySet(static_cast<TaskHandle_t>(task),
                                         static_cast<UBaseType_t>(stream._basePriority));
                r = nullptr;
                _realtimeCount.fetch_sub(1, std::memory_order_relaxed);
        }
        return;
}

void AudioDevice::forgetCaller() {
        forgetTask(xTaskGetCurrentTaskHandle());
        return;
}

void AudioDevice::raiseCaller(RtStream &stream) {
        void *self = xTaskGetCurrentTaskHandle();
        if (stream._task.load(std::memory_order_acquire) == self &&
            !stream._throttledNow.load(std::memory_order_acquire))
                return;
        Mutex::Locker locker(_rtLock, WaitForever);
        void         *had = stream._task.load(std::memory_order_relaxed);
        if (had != self) {
                // Another thread cycled it before: that one goes back to its priority.
                if (had != nullptr && !stream._throttledNow.load(std::memory_order_relaxed))
                        vTaskPrioritySet(static_cast<TaskHandle_t>(had),
                                         static_cast<UBaseType_t>(stream._basePriority));
                // The caller's own priority, or its first one if another stream raised it.
                int base = static_cast<int>(uxTaskPriorityGet(nullptr));
                for (const RtStream *r : _realtime)
                        if (r != nullptr && r != &stream && r->_task.load(std::memory_order_relaxed) == self)
                                base = r->_basePriority;
                stream._basePriority = base;
                stream._task.store(self, std::memory_order_release);
        }
        stream._throttledNow.store(false, std::memory_order_release);
        if (stream._basePriority < CONFIG_BMDS_AUDIO_CLIENT_PRIORITY)
                vTaskPrioritySet(nullptr, CONFIG_BMDS_AUDIO_CLIENT_PRIORITY);
        return;
}

void AudioDevice::forgetTask(void *task) {
        for (auto &d : devices) {
                if (!d.isCreated()) continue;
                Mutex::Locker locker(d->_rtLock, WaitForever);
                for (RtStream *r : d->_realtime) {
                        void *expected = task;
                        if (r != nullptr) r->_task.compare_exchange_strong(expected, nullptr);
                }
        }
        return;
}

// Between periods: a client out of its cycle too long goes back to its own priority (it may
// be stuck in a loop). Never waits for the lock: tried again next period.
void AudioDevice::throttleStalled() {
        if (_rtLock.tryLock().isError()) return;
        for (RtStream *r : _realtime) {
                if (r == nullptr || r->_throttledNow.load(std::memory_order_relaxed)) continue;
                void *task = r->_task.load(std::memory_order_relaxed);
                if (task == nullptr || !r->isStalled(StallPeriods)) continue;
                vTaskPrioritySet(static_cast<TaskHandle_t>(task), static_cast<UBaseType_t>(r->_basePriority));
                r->_throttledNow.store(true, std::memory_order_release);
                r->noteThrottled();
        }
        _rtLock.unlock();
        return;
}

// The shortest period asked for by the real-time clients attached, with @p with and without
// @p without (0: none asks).
uint32_t AudioDevice::realtimePeriodLocked(const AudioStream *with, const AudioStream *without) const {
        uint32_t shortest = 0;
        auto     consider = [&shortest](const AudioStream *a) {
                const uint32_t p = static_cast<const RtStream *>(a)->periodFrames();
                if (p != 0 && (shortest == 0 || p < shortest)) shortest = p;
        };
        for (const auto &slot : _slots) {
                const AudioStream *a = slot.load(std::memory_order_acquire);
                if (a != nullptr && a != without && a != with && a->kind() == AudioStream::Kind::Realtime &&
                    a->_state.load(std::memory_order_acquire) == AudioStream::Attached)
                        consider(a);
        }
        if (with != nullptr) consider(with);
        return shortest;
}

// A running device with streams follows the wanted rate and period now; one without waits
// for its next attach (attachLocked() restarts it then).
Error AudioDevice::followClientsLocked() {
        if (_state != State::Running || attachedCount() == 0) return Error::Ok;
        if (wantedRate() == _rateHz && wantedPeriod() == _periodFrames) return Error::Ok;
        return restartLocked(wantedRate(), wantedPeriod());
}

Error AudioDevice::attachRealtime(RtStream &stream, bool exclusive, uint32_t rateHz) {
        Mutex::Locker locker(_lock, WaitForever);
        if (_exclusive != nullptr) return Error::Busy;
        if (exclusive) {
                // Only this program's fd open, and no stream of the kernel's own PCM (a sweep).
                if (_clients.load(std::memory_order_acquire) > 1) return Error::Busy;
                for (const auto &slot : _slots) {
                        const AudioStream *a = slot.load(std::memory_order_acquire);
                        if (a != nullptr && a->kind() != AudioStream::Kind::Tone) return Error::Busy;
                }
                if (rateHz != 0 && rateSupported(rateHz).isError()) return Error::NotSupported;
        }
        const uint32_t oldOverride = _periodOverride;
        _periodOverride = realtimePeriodLocked(&stream, nullptr);
        if (exclusive) {
                _exclusive = &stream;
                _exclusiveRate = rateHz;
                _exclusiveOn.store(true, std::memory_order_release);
                // Tones and sounds playing fade out; nothing else mixes from here.
                for (auto &slot : _slots) {
                        AudioStream *a = slot.load(std::memory_order_acquire);
                        if (a != nullptr) a->cancel();
                }
        }
        stream.setEngineWake(&_wake);
        Error err = attachLocked(stream);
        // Its input: capture runs while any capture stream or real-time input wants it.
        if (err.isOk() && stream.takesInput() && !stream._inputCounted) {
                if (_adc == nullptr) {
                        err = Error::NotSupported;
                } else {
                        if (_captureCount + _rtInputs == 0) err = startCaptureLocked();
                        if (err.isOk()) {
                                stream._inputCounted = true;
                                ++_rtInputs;
                        }
                }
                if (err.isError()) detach(stream);
        }
        if (err.isError()) {
                _periodOverride = oldOverride;
                if (exclusive) {
                        _exclusive = nullptr;
                        _exclusiveRate = 0;
                        _exclusiveOn.store(false, std::memory_order_release);
                }
        }
        return err;
}

void AudioDevice::detachRealtime(RtStream &stream) {
        detach(stream);
        Mutex::Locker locker(_lock, WaitForever);
        if (stream._inputCounted) {
                stream._inputCounted = false;
                if (--_rtInputs == 0 && _captureCount == 0) stopCaptureLocked();
        }
        if (_exclusive == &stream) {
                _exclusive = nullptr;
                _exclusiveRate = 0;
                _exclusiveOn.store(false, std::memory_order_release);
        }
        _periodOverride = realtimePeriodLocked(nullptr, &stream);
        const Error err = followClientsLocked();
        if (err.isError()) bmdsWarn("audio: dsp%u: the restart failed: %s", _number, err.desc());
        return;
}

// ---- System sounds

namespace SystemSounds {

        Error play(SystemSound sound) {
                if (!SysConf::isReady()) return Error::Ok;
                if (sound == SystemSound::Bell) {
                        String bell;
                        if (SysConf::get(bmdsConf_audioBell.key, bell).isOk() && StringView(bell) == "off")
                                return Error::Ok;
                } else {
                        auto [on, err] = SysConf::getBool(bmdsConf_audioFeedback.key);
                        if (err.isError() || !on) return Error::Ok;
                }
                auto [d, derr] = AudioDevice::defaultDevice();
                if (derr.isError()) return Error::Ok;
                return d->playSound(sound);
        }

} // namespace SystemSounds

BMDS_NAMESPACE_END
