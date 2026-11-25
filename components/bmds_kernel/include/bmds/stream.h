/**
 * @file      stream.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <bmds/config.h>
#include <bmds/error.h>
#include <bmds/result.h>
#include <bmds/span.h>
#include <bmds/stringview.h>

BMDS_NAMESPACE_BEGIN

class AudioFile;
class DecodedFile;
class FileHandle;
class GpioChip;
class GpioLines;
class ImuFile;
class I2cClient;
class SpiDevice;
class RmtChannel;
class PwmChip;
class CounterChip;
class ParlioPort;
class AdcDevice;
class MidiFile;
class PtpClock;
class Pty;
class Socket;
class SpeechFile;
class SynthFile;
class ProgramSurface;
class SwapChain;
class WaitList;
namespace Notifications {
        class Listener;
} // namespace Notifications

/**
 * @brief A byte stream: what a file descriptor ultimately refers to.
 *
 * Consoles, pipes, memory buffers, `/dev/null` and (Phase 2) files are
 * streams. Commands reach them through a `FdTable` of `FileHandle`s, never
 * directly.
 *
 * Semantics shared by every stream:
 * - `read()` waits until at least one byte is available, then returns what
 *   is there (up to the buffer size). At the end of the stream it returns
 *   0 bytes with `Error::EndOfFile`.
 * - `write()` waits until all of @p data is taken, or fails part-way with
 *   the count written so far and the error: `Timeout`, `Interrupted`, or
 *   `BrokenPipe` when nobody will ever read it.
 * - Blocking streams return `Error::Interrupted` when the calling task's
 *   interrupt (`Interrupt::current()`) is raised.
 * - `readiness()` says whether a read or a write would wait now, and
 *   `readinessWaiters()` lets a poller wake when that changes (`poll`).
 *
 * Kernel-internal; programs see file descriptors (Phase 3 ABI).
 *
 * @par Thread Safety
 * Defined by each stream; consoles and pipes are thread-safe.
 */
class Stream {
        public:
                Stream(const Stream &) = delete;
                Stream &operator=(const Stream &) = delete;

                /**
                 * @brief Reads at least one byte, waiting up to @p timeoutMs.
                 * @return Bytes read; 0 with `EndOfFile` at the end; or an error.
                 * @blocking
                 */
                virtual Result<size_t> read(WritableByteSpan buf, unsigned int timeoutMs) = 0;

                /**
                 * @brief Writes all of @p data, waiting up to @p timeoutMs.
                 * @return Bytes written; less than `data.size()` only with an error.
                 * @blocking
                 */
                virtual Result<size_t> write(ByteSpan data, unsigned int timeoutMs) = 0;

                /**
                 * @brief Waits until buffered output has gone out.
                 * @blocking
                 */
                virtual Error flush(unsigned int timeoutMs) {
                        (void)timeoutMs;
                        return Error::Ok;
                }

                /** @brief Where `seek()` counts from. */
                enum class SeekFrom : uint8_t {
                        Start,   ///< From the beginning.
                        Current, ///< From the current position.
                        End,     ///< From the end.
                };

                /**
                 * @brief Moves the read/write position (files only).
                 *
                 * `seek(0, SeekFrom::Current)` tells the position;
                 * `seek(0, SeekFrom::End)` the size. A file opened for
                 * writing may be positioned past its end; it grows when
                 * written there.
                 * @return The new position from the start, or `NotSupported`
                 *         (pipes, consoles), `Invalid` (before the start), or the
                 *         stream's error.
                 */
                virtual Result<uint64_t> seek(int64_t offset, SeekFrom from) {
                        (void)offset;
                        (void)from;
                        return makeError<uint64_t>(Error::NotSupported);
                }

                /**
                 * @brief Sets the size of a file: cut, or grown with zeros. The
                 *        position doesn't change (it may be past the new end).
                 * @return `Ok`, or `NotSupported` (pipes, consoles, and streams
                 *         that aren't files), `NoSpace`, or the stream's error.
                 */
                virtual Error truncate(uint64_t size) {
                        (void)size;
                        return Error::NotSupported;
                }

                /** @brief What a stream is ready for (`readiness()`). */
                enum Ready : uint8_t {
                        Readable = 1u << 0,   ///< A read wouldn't wait (it may return data or the end).
                        Writable = 1u << 1,   ///< A write wouldn't wait (for at least one byte).
                        HungUp = 1u << 2,     ///< The other end is gone: reads end (a pipe's writer closed).
                        Broken = 1u << 3,     ///< Nobody will read: writes fail (a pipe's reader closed).
                        ErrorQueue = 1u << 4, ///< Something waits in an error queue (a socket's send stamps).
                        Urgent = 1u << 5,     ///< Urgent data (a socket's error queue, if asked: `POLLPRI`).
                };

                /**
                 * @brief Returns the `Ready` flags now. The default, for streams
                 *        that never wait (files, memory): readable and writable.
                 * @nonblocking
                 */
                virtual uint8_t readiness() { return Readable | Writable; }

                /** @brief `writeRoom()` of a stream that doesn't say: its writes may wait. */
                static constexpr size_t RoomUnknown = SIZE_MAX;

                /**
                 * @brief Returns the bytes a `write()` takes now without waiting (a non-blocking
                 *        write takes that much: devplan/programs.md §22), or `RoomUnknown`: the
                 *        default, for streams that never wait (files, memory) or that are gone (a
                 *        write then says why).
                 * @nonblocking
                 */
                virtual size_t writeRoom() { return RoomUnknown; }

                /**
                 * @brief Returns the size up to which a write goes whole or not at all when it can't
                 *        all go now (a pipe's `PIPE_BUF`), or 0 (the default: any part).
                 */
                virtual size_t atomicWriteBytes() const { return 0; }

                /**
                 * @brief Returns the list notified whenever `readiness()` may have
                 *        changed, or null if it never changes (the default).
                 */
                virtual WaitList *readinessWaiters() { return nullptr; }

                /** @brief Returns true if this is an interactive terminal (a console). */
                virtual bool isTerminal() const { return false; }

                /**
                 * @brief Returns the audio fd behind this stream (`/dev/dsp`:
                 *        `devplan/audio.md` §18), or null (the default).
                 */
                virtual AudioFile *audioFile() { return nullptr; }

                /**
                 * @brief Returns the decoded fd behind this stream (`audio_decode`:
                 *        `devplan/audio.md` §19), or null (the default).
                 */
                virtual DecodedFile *decodedFile() { return nullptr; }

                /**
                 * @brief Returns the MIDI fd behind this stream (`/dev/midi*`:
                 *        `devplan/audio.md` §21), or null (the default).
                 */
                virtual MidiFile *midiFile() { return nullptr; }

                /**
                 * @brief Returns the synth fd behind this stream (`audio_synth`:
                 *        `devplan/audio.md` §22), or null (the default).
                 */
                virtual SynthFile *synthFile() { return nullptr; }

                /**
                 * @brief Returns the speech fd behind this stream (`audio_speak`:
                 *        `devplan/speech.md` §4), or null (the default).
                 */
                virtual SpeechFile *speechFile() { return nullptr; }

                /**
                 * @brief Returns the motion stream behind this stream (`/dev/imuN`:
                 *        `devplan/imu.md` §3), or null (the default).
                 */
                virtual ImuFile *imuFile() { return nullptr; }

                /**
                 * @brief Returns the notification listener behind this stream (an events
                 *        fd, `notify_open`: `devplan/notifications.md` §3.3), or null.
                 */
                virtual Notifications::Listener *notificationListener() { return nullptr; }

                /**
                 * @brief Returns the socket behind this stream (`devplan/network.md` §18),
                 *        or null (the default).
                 */
                virtual Socket *socket() { return nullptr; }

                /** @brief Returns the pseudo-terminal this is the emulator end of, or null. */
                virtual Pty *pty() { return nullptr; }

                /**
                 * @brief Returns the program surface behind this stream (`surface_open`:
                 *        `devplan/games.md` §11), or null (the default).
                 */
                virtual ProgramSurface *programSurface() { return nullptr; }

                /**
                 * @brief Returns the swap chain behind this stream, which the surface calls take
                 *        (a program surface's, a GUI canvas's: `devplan/guiprograms.md` §11), or
                 *        null (the default).
                 */
                virtual SwapChain *swapChain() { return nullptr; }

                /** @brief Returns this as a PTP clock (`/dev/ptp0`), or null. */
                virtual PtpClock *ptpClock() { return nullptr; }

                /** @brief Returns this as a GPIO chip (`/dev/gpiochip0`: `devplan/io.md` §3.9), or null. */
                virtual GpioChip *gpioChip() { return nullptr; }

                /** @brief Returns this as a program's GPIO line request (a line fd: `devplan/io.md` §12.1), or null. */
                virtual GpioLines *gpioLines() { return nullptr; }

                /** @brief Returns this as an I²C bus's file (`/dev/i2c-N`: `devplan/io.md` §11.3), or null. */
                virtual I2cClient *i2cClient() { return nullptr; }

                /** @brief Returns this as an SPI device's file (`/dev/spidevB.C`: `devplan/io.md` §11.5), or null. */
                virtual SpiDevice *spiDevice() { return nullptr; }

                /** @brief Returns this as an RMT port's stream (`/dev/rmtN`: `devplan/io.md` §13.1), or null. */
                virtual RmtChannel *rmtChannel() { return nullptr; }

                /** @brief Returns this as a PWM chip's stream (`/dev/pwmchip0`: `devplan/io.md` §15.1), or null. */
                virtual PwmChip *pwmChip() { return nullptr; }

                /** @brief Returns this as the counter device's stream (`/dev/counter0`: `devplan/io.md` §15.3), or null. */
                virtual CounterChip *counterChip() { return nullptr; }

                /** @brief Returns this as a PARLIO port's stream (`/dev/parlioN`: `devplan/io.md` §15.5), or null. */
                virtual ParlioPort *parlioPort() { return nullptr; }

                /** @brief Returns this as the ADC's stream (`/dev/adc0`: `devplan/io.md` §15.7), or null. */
                virtual AdcDevice *adcDevice() { return nullptr; }

                /**
                 * @brief Returns the stream's whole contents where they lie, if it has them at an
                 *        address that stays (a `/rom` file's, in flash: `devplan/rom.md` §6), else
                 *        empty (the default). What a program may map without a copy.
                 */
                virtual ByteSpan mapped() const { return ByteSpan(); }

                /** @brief Writes @p text (see `write(ByteSpan, unsigned int)`). */
                Result<size_t> write(StringView text, unsigned int timeoutMs) {
                        return write(ByteSpan(reinterpret_cast<const uint8_t *>(text.data()), text.size()), timeoutMs);
                }

                /**
                 * @brief Called by FileHandle when a handle is opened on this stream
                 *        with @p mode (each `FileHandle::open()`; a `dup` shares the
                 *        handle and calls nothing). A pseudo-terminal counts its
                 *        ends' users here; most streams ignore it. Only FileHandle
                 *        calls this.
                 * @param mode The handle's `FileHandle::Mode` bits.
                 */
                virtual void handleOpened(uint8_t mode) {
                        (void)mode;
                        return;
                }

                /**
                 * @brief Called by FileHandle when the last handle opened on this stream with @p mode goes away.
                 *
                 * A pipe learns here that its reader or writer is gone, and
                 * may free itself; most streams ignore it. Only FileHandle
                 * calls this.
                 * @param mode The handle's `FileHandle::Mode` bits.
                 */
                virtual void handleClosed(uint8_t mode) {
                        (void)mode;
                        return;
                }

        protected:
                constexpr Stream() = default;
                ~Stream() = default;
};

BMDS_NAMESPACE_END
