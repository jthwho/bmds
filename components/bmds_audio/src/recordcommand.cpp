/**
 * @file      recordcommand.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * `record`: a device's capture into a WAV file (devplan/audio.md §28), through /dev/dspN as a
 * program would.
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <bmds/audiofile.h>
#include <bmds/command.h>
#include <bmds/memory.h>
#include <bmds/shell.h>
#include <bmds/vfs.h>
#include <bmds/wavfile.h>

BMDS_NAMESPACE_BEGIN

namespace {

        constexpr uint32_t ChunkMs = 100; // read and written at a time

        using Args = Span<char *const>;

        bool parseUnsigned(const char *text, uint32_t &out) {
                char         *end = nullptr;
                unsigned long v = std::strtoul(text, &end, 10);
                if (end == text || *end != '\0' || v > 1'000'000) return false;
                out = static_cast<uint32_t>(v);
                return true;
        }

        int runRecord(CommandContext &ctx) {
                const Args   args = ctx.args();
                char         device[16] = "/dev/dsp";
                uint32_t     rate = 48000, channels = 2, seconds = 0;
                SampleFormat format = SampleFormat::S16Le;
                size_t       at = 1;
                for (; at + 1 < args.size() && args[at][0] == '-'; at += 2) {
                        const char *option = args[at], *value = args[at + 1];
                        if (std::strcmp(option, "-d") == 0) {
                                if (std::strncmp(value, "/dev/", 5) == 0) value += 5;
                                if (std::strncmp(value, "dsp", 3) != 0 || value[3] < '0' || value[3] > '9' ||
                                    std::strlen(value) > 5)
                                        return ctx.usage();
                                std::snprintf(device, sizeof(device), "/dev/%s", value);
                        } else if (std::strcmp(option, "-r") == 0) {
                                if (!parseUnsigned(value, rate) || rate == 0) return ctx.usage();
                        } else if (std::strcmp(option, "-c") == 0) {
                                if (!parseUnsigned(value, channels) || channels < 1 || channels > 2) return ctx.usage();
                        } else if (std::strcmp(option, "-f") == 0) {
                                auto [f, ferr] = SampleFormats::parse(StringView(value));
                                if (ferr.isError() || (f != SampleFormat::U8 && f != SampleFormat::S16Le &&
                                                       f != SampleFormat::S32Le && f != SampleFormat::F32Le))
                                        return ctx.usage();
                                format = f;
                        } else {
                                return ctx.usage();
                        }
                }
                if (at == args.size() || at + 2 < args.size()) return ctx.usage();
                const char *path = args[at++];
                if (at < args.size() && !parseUnsigned(args[at], seconds)) return ctx.usage();

                auto [dsp, derr] = Vfs::open(StringView(device), Vfs::Read, ctx.vfs());
                AudioFile *audio = derr.isOk() ? dsp->stream().audioFile() : nullptr;
                if (audio == nullptr) {
                        ctx.eprintf("record: %s: %s\n", device,
                                    derr == Error::NotSupported ? "this device doesn't capture"
                                    : derr.isError()            ? derr.desc()
                                                                : "not an audio device");
                        return Shell::ExitFailure;
                }
                AudioFile::Config c;
                c.format = format;
                c.channels = static_cast<uint8_t>(channels);
                c.rateHz = rate;
                if (Error err = audio->configure(c); err.isError()) {
                        ctx.eprintf("record: %s\n",
                                    err == Error::Invalid ? "a rate or format this doesn't take" : err.desc());
                        return Shell::ExitFailure;
                }
                uint8_t header[WavFile::HeaderBytes];
                if (Error err = WavFile::header(header, format, c.channels, rate, WavFile::UnknownLength);
                    err.isError()) {
                        ctx.eprintf("record: %s\n", err.desc());
                        return Shell::ExitFailure;
                }
                auto [file, ferr] = Vfs::open(StringView(path), Vfs::Write | Vfs::Create | Vfs::Truncate, ctx.vfs());
                if (ferr.isError()) {
                        ctx.eprintf("record: %s: %s\n", path, ferr.desc());
                        return Shell::ExitFailure;
                }
                Error        err = file->write(ByteSpan(header, sizeof(header)), WaitForever).error();
                const size_t frameBytes = SampleFormats::bytesPerSample(format) * channels;
                const size_t chunk = size_t(rate) * ChunkMs / 1000 * frameBytes;
                auto        *buf = static_cast<uint8_t *>(Memory::alloc(MemSpace::Psram, chunk));
                if (buf == nullptr) err = Error::NoMem;
                const uint64_t wanted = uint64_t(seconds) * rate * frameBytes; // 0: until Ctrl+C
                uint64_t       bytes = 0;
                if (err.isOk())
                        ctx.printf("record: %s, %lu Hz, %s, %s%s\n", path, static_cast<unsigned long>(rate),
                                   SampleFormats::name(format), channels == 1 ? "mono" : "stereo",
                                   seconds == 0 ? "; Ctrl+C stops" : "");
                bool interrupted = false;
                while (err.isOk() && (wanted == 0 || bytes < wanted)) {
                        size_t take = chunk;
                        if (wanted != 0 && wanted - bytes < take) take = static_cast<size_t>(wanted - bytes);
                        auto [n, rerr] = dsp->read(WritableByteSpan(buf, take), WaitForever);
                        if (n > 0) {
                                const Error werr = file->write(ByteSpan(buf, n), WaitForever).error();
                                if (werr.isError()) err = werr;
                                bytes += n;
                        }
                        if (rerr == Error::Interrupted) {
                                interrupted = true;
                                break;
                        }
                        if (rerr.isError() && err.isOk()) err = rerr;
                }
                Memory::free(buf);
                const AudioFile::Status s = audio->status();
                // The sizes, now known.
                if (WavFile::header(header, format, c.channels, rate, bytes).isOk() &&
                    file->stream().seek(0, Stream::SeekFrom::Start).error().isOk())
                        (void)file->write(ByteSpan(header, sizeof(header)), WaitForever);
                if (err.isError()) {
                        ctx.eprintf("record: %s: %s\n", path, err.desc());
                        return Shell::ExitFailure;
                }
                const uint64_t frames = bytes / frameBytes;
                ctx.printf("record: %llu frames (%llu.%01llu s)", static_cast<unsigned long long>(frames),
                           static_cast<unsigned long long>(frames / rate),
                           static_cast<unsigned long long>(frames % rate * 10 / rate));
                if (s.droppedFrames != 0)
                        ctx.printf(", %lu dropped (a slow write)", static_cast<unsigned long>(s.droppedFrames));
                ctx.printf("\n");
                return interrupted && seconds != 0 ? Shell::ExitInterrupted : Shell::ExitSuccess;
        }

} // namespace

BMDS_SHELL_COMMAND(record, runRecord, "[-d dspN] [-r RATE] [-c 1|2] [-f u8|s16le|s32le|f32le] FILE.wav [SECONDS]",
                   "Record from /dev/dsp (or dspN) into a WAV file, for SECONDS or until Ctrl+C")

BMDS_NAMESPACE_END
