/**
 * @file      voicenote.c
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * voicenote [SECONDS]: records from the microphone, then plays it back. The
 * sound is what speech codecs take (Codec2, for one): 8 kHz, 16-bit, mono, a
 * 20 ms frame at a time; the device resamples and mixes to it. Needs a board
 * whose audio records (devplan/audio.md §28).
 */

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <bmds/sys.h>

#define RATE 8000
#define FRAME (RATE / 50) /* samples in 20 ms */
#define FRAME_BYTES ((ssize_t)(FRAME * sizeof(int16_t)))
#define MAX_SECONDS 60

/* Opens /dev/dsp with @p flags, set up for the note: the fd, or -1 (said why). */
static int open_dsp(int flags) {
        const int fd = open("/dev/dsp", flags);
        if (fd < 0) {
                fprintf(stderr, "voicenote: /dev/dsp: %s\n",
                        flags == O_RDONLY && errno == ENOTSUP ? "this device doesn't record" : strerror(errno));
                return -1;
        }
        const bmds_audio_config_t c = {.size = sizeof(c), .format = BMDS_AUDIO_S16LE, .channels = 1, .rate = RATE};
        const int32_t             r = bmds_audio_config(fd, &c, NULL);
        if (r < 0) {
                fprintf(stderr, "voicenote: setting up: %s\n", strerror((int)-r));
                close(fd);
                return -1;
        }
        return fd;
}

/* Records @p frames frames into @p note: 0, or -1 (said why). */
static int record(int16_t *note, long frames) {
        const int fd = open_dsp(O_RDONLY);
        if (fd < 0) return -1;
        int peak = 0;
        for (long f = 0; f < frames; ++f) {
                int16_t *frame = note + f * FRAME;
                /* The first read starts the capture; each waits for its whole frame. */
                const ssize_t n = read(fd, frame, FRAME_BYTES);
                if (n != FRAME_BYTES) {
                        fprintf(stderr, "voicenote: read: %s\n", n < 0 ? strerror(errno) : "cut short");
                        close(fd);
                        return -1;
                }
                /* An encoder would take the frame here. */
                for (int i = 0; i < FRAME; ++i) {
                        const int level = abs(frame[i]);
                        if (level > peak) peak = level;
                }
        }
        bmds_audio_status_t st = {.size = sizeof(st)};
        if (bmds_audio_status(fd, &st) == 0 && st.dropped_frames != 0)
                printf("voicenote: %u samples dropped (read too late)\n", (unsigned)st.dropped_frames);
        close(fd);
        printf("voicenote: peak %d%% of full scale%s\n", peak * 100 / 32768,
               peak == 0 ? ": silence (see audio/dsp0/input)" : "");
        return 0;
}

/* Plays @p frames frames of @p note: 0, or -1 (said why). */
static int play(const int16_t *note, long frames) {
        const int fd = open_dsp(O_WRONLY);
        if (fd < 0) return -1;
        for (long f = 0; f < frames; ++f) {
                /* A decoder would make the frame here. */
                const ssize_t n = write(fd, note + f * FRAME, FRAME_BYTES);
                if (n != FRAME_BYTES) {
                        fprintf(stderr, "voicenote: write: %s\n", n < 0 ? strerror(errno) : "cut short");
                        close(fd);
                        return -1;
                }
        }
        close(fd); /* waits until what is queued has played */
        return 0;
}

int main(int argc, char **argv) {
        char      *end = NULL;
        const long seconds = argc > 1 ? strtol(argv[1], &end, 10) : 3;
        if (argc > 2 || (end != NULL && (end == argv[1] || *end != '\0')) || seconds < 1 || seconds > MAX_SECONDS) {
                fprintf(stderr, "usage: voicenote [SECONDS] (1 to %d; 3 if not given)\n", MAX_SECONDS);
                return 2;
        }
        const long frames = seconds * RATE / FRAME;
        int16_t   *note = malloc((size_t)(frames * FRAME_BYTES));
        if (note == NULL) {
                fprintf(stderr, "voicenote: not enough memory\n");
                return 1;
        }
        printf("voicenote: recording %ld s\n", seconds);
        fflush(stdout);
        int r = record(note, frames);
        if (r == 0) {
                printf("voicenote: playing it back\n");
                fflush(stdout);
                r = play(note, frames);
        }
        free(note);
        return r == 0 ? 0 : 1;
}
