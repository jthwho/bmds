/**
 * @file      sys.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * The BMDS system call table: how a program calls the OS.
 *
 * The kernel passes a pointer to a `bmds_sys_t` to the program's entry
 * point; the SDK's startup code keeps it in `bmds_sys`. Each system call
 * is a slot in the table: a plain C function (RISC-V ilp32f calling
 * convention). Slot numbers never change; new calls take new slots.
 *
 * Results: a slot returning `int32_t` gives a value >= 0 on success and a
 * negated `BMDS_E...` error number on failure.
 *
 * Program startup state (the kernel's side of the contract):
 * - `_start(const bmds_sys_t *sys, int32_t argc, char **argv, char **envp)`:
 *   a0-a3 as named; `argv[argc]` and the end of `envp` are NULL.
 * - sp: the top of the program's stack, 16-byte aligned, at least the size
 *   its note asks for (`bmds_program_note_t`).
 * - gp belongs to the kernel: a program must never change it (build with
 *   relaxation off and no global pointer, as the SDK does). tp is the
 *   program's own (for its thread-local storage); the kernel uses none.
 * - The floating-point state is clear; the program's memory image is
 *   loaded, relocated and its bss is zero.
 * - Returning from `_start` ends the program with a0 as its status.
 *
 * Memory protection (the system's `programs/protect`, on by default): the program runs in RISC-V
 * U-mode and reaches only its own memory: its image (code and constants readable and runnable,
 * its data readable and writable), what `mem_alloc` gives it, its threads' stacks, the buffers the
 * kernel makes for it (surface buffers, an audio period), and the table (readable). Data, heap and
 * stacks aren't runnable. Anything else ends it as a fault would: another address SIGSEGV; a CSR
 * other than `cycle`, `instret` and their high halves, or `wfi`, SIGILL. A slot handed a pointer
 * the program couldn't use itself returns `-BMDS_EFAULT` and does nothing. The slots are entry
 * points into a page of stubs: call them; don't compare them with other functions or jump into
 * their middle. Nothing else about the calls changes.
 *
 * ABI: frozen. Append only.
 */

#ifndef BMDS_SYS_H
#define BMDS_SYS_H

#include <stdint.h>
#include <bmds/errno.h> /* bmds_say's codes (appended 2026-10-12) */

#ifdef __cplusplus
extern "C" {
#endif

/** @brief `bmds_sys_t::magic`: "BMDS" in memory order. */
#define BMDS_SYS_MAGIC 0x53444d42u

/**
 * @brief The ABI version this SDK describes. A kernel implements every
 *        version up to its `bmds_sys_t::abi_version`.
 */
#define BMDS_ABI_VERSION 1u

/** @brief A slot, before it is cast to its function's type. */
typedef void (*bmds_sys_fn_t)(void);

/** @brief The table the kernel passes to `_start`. */
typedef struct bmds_sys {
                uint32_t            magic;       /**< `BMDS_SYS_MAGIC`. */
                uint32_t            abi_version; /**< Highest ABI version the kernel implements. */
                uint32_t            count;       /**< Number of slots. */
                uint32_t            reserved;    /**< Zero. */
                const bmds_sys_fn_t slot[];      /**< The calls; an entry may be NULL (not provided). */
} bmds_sys_t;

/** @brief The table, set by the startup code before anything else runs. */
extern const bmds_sys_t *bmds_sys;

/** @brief Returns nonzero if this kernel provides slot @p n. */
static inline int bmds_sys_has(uint32_t n) {
        return n < bmds_sys->count && bmds_sys->slot[n] != 0;
}

/* --- Slot numbers ---------------------------------------------------- */

#define BMDS_SYS_EXIT 0u         /**< `void exit(int32_t status)`: does not return. */
#define BMDS_SYS_READ 1u         /**< `int32_t read(int32_t fd, void *buf, uint32_t size)`. */
#define BMDS_SYS_WRITE 2u        /**< `int32_t write(int32_t fd, const void *buf, uint32_t size)`. */
#define BMDS_SYS_CLOSE 3u        /**< `int32_t close(int32_t fd)`. */
#define BMDS_SYS_SEEK 4u         /**< `int32_t seek(int32_t fd, int64_t offset, uint32_t whence, int64_t *position)`. */
#define BMDS_SYS_ISATTY 5u       /**< `int32_t isatty(int32_t fd)`: 1 terminal, 0 not, or an error. */
#define BMDS_SYS_MEM_ALLOC 6u    /**< `void *mem_alloc(uint32_t size, uint32_t align, uint32_t flags)`. */
#define BMDS_SYS_MEM_FREE 7u     /**< `void mem_free(void *ptr)`. */
#define BMDS_SYS_MEM_REALLOC 8u  /**< `void *mem_realloc(void *ptr, uint32_t size, uint32_t flags)`. */
#define BMDS_SYS_OPEN 9u         /**< `int32_t open(const char *path, uint32_t flags)`: a new fd. */
#define BMDS_SYS_STAT 10u        /**< `int32_t stat(const char *path, bmds_stat_t *info)`. */
#define BMDS_SYS_FSTAT 11u       /**< `int32_t fstat(int32_t fd, bmds_stat_t *info)`. */
#define BMDS_SYS_MKDIR 12u       /**< `int32_t mkdir(const char *path)`. */
#define BMDS_SYS_RMDIR 13u       /**< `int32_t rmdir(const char *path)`. */
#define BMDS_SYS_UNLINK 14u      /**< `int32_t unlink(const char *path)`. */
#define BMDS_SYS_RENAME 15u      /**< `int32_t rename(const char *from, const char *to)`. */
#define BMDS_SYS_OPENDIR 16u     /**< `int32_t opendir(const char *path)`: a directory handle. */
#define BMDS_SYS_READDIR 17u     /**< `int32_t readdir(int32_t dir, bmds_stat_t *info, char *name, uint32_t size)`. */
#define BMDS_SYS_CLOSEDIR 18u    /**< `int32_t closedir(int32_t dir)`. */
#define BMDS_SYS_GETCWD 19u      /**< `int32_t getcwd(char *buf, uint32_t size)`: the length. */
#define BMDS_SYS_CHDIR 20u       /**< `int32_t chdir(const char *path)`. */
#define BMDS_SYS_DUP 21u         /**< `int32_t dup(int32_t fd, int32_t min_fd)`: a new fd. */
#define BMDS_SYS_DUP2 22u        /**< `int32_t dup2(int32_t fd, int32_t to)`. */
#define BMDS_SYS_CLOCK_GET 23u   /**< `int32_t clock_get(uint32_t clock, int64_t *ns)`. */
#define BMDS_SYS_SLEEP 24u       /**< `int32_t sleep(int64_t ns)`. */
#define BMDS_SYS_INTERRUPTED 25u /**< `int32_t interrupted(void)`: 1 while a `SIGINT` is pending. */
#define BMDS_SYS_TERM_GET 26u    /**< `int32_t term_get(int32_t fd, bmds_term_t *term)`. */
#define BMDS_SYS_TERM_SET 27u    /**< `int32_t term_set(int32_t fd, uint32_t flags)`. */
#define BMDS_SYS_MEM_INFO 28u    /**< `int32_t mem_info(uint32_t flags, bmds_mem_info_t *info)`. */
#define BMDS_SYS_RANDOM 29u      /**< `int32_t random(void *buf, uint32_t size)`. */
#define BMDS_SYS_SET_MTIME 30u   /**< `int32_t set_mtime(const char *path, int64_t ns)`. */
#define BMDS_SYS_FTRUNCATE 31u   /**< `int32_t ftruncate(int32_t fd, int64_t size)`. */
#define BMDS_SYS_SYMLINK 32u     /**< `int32_t symlink(const char *target, const char *path)`. */
#define BMDS_SYS_READLINK 33u    /**< `int32_t readlink(const char *path, char *buf, uint32_t size)`. */
#define BMDS_SYS_LSTAT 34u       /**< `int32_t lstat(const char *path, bmds_stat_t *info)`. */
#define BMDS_SYS_PROC_VFORK 35u  /**< `int32_t proc_vfork(void)`: 0, now the child. */
#define BMDS_SYS_PROC_EXEC 36u   /**< `int32_t proc_exec(const char *path, char *const *argv, char *const *envp)`. */
#define BMDS_SYS_PROC_VFORK_EXIT 37u /**< `int32_t proc_vfork_exit(int32_t status)`: the child's pid. */
#define BMDS_SYS_PROC_WAIT 38u       /**< `int32_t proc_wait(int32_t pid, int32_t *status, uint32_t flags)`. */
#define BMDS_SYS_PIPE 39u            /**< `int32_t pipe(int32_t fds[2], uint32_t flags)`. */
#define BMDS_SYS_PROC_ID 40u         /**< `int32_t proc_id(uint32_t which)`. */
#define BMDS_SYS_FD_FLAGS 41u        /**< `int32_t fd_flags(int32_t fd, int32_t flags)`. */
#define BMDS_SYS_SIG_SETUP 42u       /**< `int32_t sig_setup(volatile uint32_t *hint)`. */
#define BMDS_SYS_SIG_ACTION 43u      /**< `int32_t sig_action(int32_t sig, uint32_t action)`: the previous one. */
#define BMDS_SYS_SIG_MASK 44u        /**< `int32_t sig_mask(uint32_t how, uint32_t set)`: the previous mask. */
#define BMDS_SYS_SIG_PENDING 45u     /**< `int32_t sig_pending(void)`: the pending set. */
#define BMDS_SYS_SIG_TAKE 46u        /**< `int32_t sig_take(bmds_siginfo_t *info)`: a due signal, or 0. */
#define BMDS_SYS_SIG_SUSPEND 47u     /**< `int32_t sig_suspend(uint32_t mask)`: `BMDS_EINTR`. */
#define BMDS_SYS_PROC_KILL 48u       /**< `int32_t proc_kill(int32_t pid, int32_t sig)`. */
#define BMDS_SYS_PROC_EXIT_SIGNAL 49u /**< `int32_t proc_exit_signal(int32_t sig)`. */
#define BMDS_SYS_IO_POLL 50u          /**< `int32_t io_poll(fds, count, timeout_ms, mask)`: see `bmds_io_poll`. */
#define BMDS_SYS_PROC_GROUP 51u       /**< `int32_t proc_group(uint32_t op, int32_t pid, int32_t pgid)`. */
#define BMDS_SYS_TERM_FOREGROUND 52u  /**< `int32_t term_foreground(int32_t fd, int32_t pgid)`. */
#define BMDS_SYS_THREAD_START 53u     /**< `int32_t thread_start(const bmds_thread_t *thread)`: its id. */
#define BMDS_SYS_THREAD_EXIT 54u      /**< `void thread_exit(int32_t status, void *release)`. */
#define BMDS_SYS_FUTEX 55u            /**< `int32_t futex(word, op, value, timeout_ns, word2, count2)`. */
#define BMDS_SYS_THREAD_KILL 56u      /**< `int32_t thread_kill(int32_t tid, int32_t sig, uint32_t flags)`. */
#define BMDS_SYS_THREAD_CLEAR 57u     /**< `int32_t thread_clear(volatile int32_t *word)`: its id. */
#define BMDS_SYS_FILE_TYPE 58u        /**< `int32_t file_type(path, flags, out, size)`: see `bmds_file_type`. */
#define BMDS_SYS_SYSCONF_FIND 59u     /**< `int32_t sysconf_find(const char *key)`: an id. */
#define BMDS_SYS_SYSCONF_GET 60u      /**< `int32_t sysconf_get(id, field, out, size)`: see `bmds_sysconf_get`. */
#define BMDS_SYS_SYSCONF_INFO 61u     /**< `int32_t sysconf_info(int32_t id, bmds_sysconf_info_t *info)`. */
#define BMDS_SYS_SYSCONF_SET 62u      /**< `int32_t sysconf_set(int32_t id, uint32_t op, const char *value)`. */
#define BMDS_SYS_SYSCONF_NEXT 63u     /**< `int32_t sysconf_next(const char *prefix, int32_t after)`: an id. */
#define BMDS_SYS_SYSCONF_DECLARE 64u  /**< `int32_t sysconf_declare(const bmds_sysconf_param_t *param)`: an id. */
#define BMDS_SYS_SYSCONF_WATCH 65u    /**< `int32_t sysconf_watch(const char *prefix, uint32_t flags)`: a new fd. */
#define BMDS_SYS_SYNC 66u             /**< `int32_t sync(void)`: what the filesystems hold, written. */
#define BMDS_SYS_AUDIO_CONFIG 67u  /**< `int32_t audio_config(int32_t fd, const bmds_audio_config_t *set, ... *got)`. */
#define BMDS_SYS_AUDIO_STATUS 68u  /**< `int32_t audio_status(int32_t fd, bmds_audio_status_t *status)`. */
#define BMDS_SYS_AUDIO_CONTROL 69u /**< `int32_t audio_control(int32_t fd, uint32_t op, int32_t value)`. */
#define BMDS_SYS_SOUND_PLAY 70u    /**< `int32_t sound_play(uint32_t sound)`. */
#define BMDS_SYS_AUDIO_DECODE                                                                                          \
        71u /**< `int32_t audio_decode(int32_t fd, const bmds_decode_config_t *config)`: a new fd. */
#define BMDS_SYS_AUDIO_DECODE_INFO 72u /**< `int32_t audio_decode_info(int32_t fd, bmds_decode_info_t *info)`. */
#define BMDS_SYS_AUDIO_DECODE_TAG 73u  /**< `int32_t audio_decode_tag(fd, index, key, key_size, value, value_size)`. */
#define BMDS_SYS_AUDIO_CYCLE 74u       /**< `int32_t audio_cycle(int32_t fd, bmds_audio_cycle_t *cycle)`. */
#define BMDS_SYS_MIDI_CONFIG 75u  /**< `int32_t midi_config(int32_t fd, const bmds_midi_config_t *set, ... *got)`. */
#define BMDS_SYS_MIDI_STATUS 76u  /**< `int32_t midi_status(int32_t fd, bmds_midi_status_t *status)`. */
#define BMDS_SYS_MIDI_CONTROL 77u /**< `int32_t midi_control(int32_t fd, uint32_t op, int32_t value)`. */
#define BMDS_SYS_AUDIO_SYNTH 78u  /**< `int32_t audio_synth(const bmds_synth_config_t *config)`: a new fd. */
#define BMDS_SYS_AUDIO_SYNTH_INFO 79u /**< `int32_t audio_synth_info(int32_t fd, bmds_synth_info_t *info)`. */
#define BMDS_SYS_STATS_LIST 80u       /**< `int32_t stats_list(uint32_t index, bmds_counter_t *info)`. */
#define BMDS_SYS_STATS_READ 81u       /**< `int32_t stats_read(ids, count, values, health, time_ns)`. */
#define BMDS_SYS_STATS_HISTORY 82u    /**< `int32_t stats_history(id, values, max, newest_ns)`. */
#define BMDS_SYS_STATS_PROBLEMS 83u   /**< `int32_t stats_problems(uint64_t after, bmds_problem_t *out, max)`. */
#define BMDS_SYS_STATS_CONTROL 84u    /**< `int32_t stats_control(uint32_t op, uint64_t value)`. */
#define BMDS_SYS_STATS_STATUS 85u     /**< `int32_t stats_status(bmds_stats_status_t *status)`. */
#define BMDS_SYS_TASK_LIST 86u        /**< `int32_t task_list(bmds_task_info_t *out, uint32_t max)`. */
#define BMDS_SYS_PROC_INFO 87u        /**< `int32_t proc_info(int32_t pid, uint32_t flags, bmds_proc_info_t *info)`. */
#define BMDS_SYS_SYSTEM_INFO 88u      /**< `int32_t system_info(bmds_system_info_t *info)`. */
#define BMDS_SYS_NOTIFY_OPEN 89u      /**< `int32_t notify_open(uint32_t flags)`: an fd of events. */
#define BMDS_SYS_NOTIFY_SEND 90u      /**< `int32_t notify_send(int32_t fd, const bmds_notification_t *n)`: its id. */
#define BMDS_SYS_NOTIFY_CLOSE 91u     /**< `int32_t notify_close(uint32_t id)`. */
#define BMDS_SYS_EXPAND 92u           /**< `int32_t expand(const char *text, char *out, uint32_t size)`. */
#define BMDS_SYS_IMAGE_INFO 93u       /**< `int32_t image_info(fd, data, length, want, info)`. */
#define BMDS_SYS_IMAGE_DECODE 94u     /**< `int32_t image_decode(int32_t fd, const bmds_image_decode_t *d, info)`. */
#define BMDS_SYS_IMAGE_ENCODE 95u     /**< `int32_t image_encode(int32_t fd, const bmds_image_encode_t *e)`. */
#define BMDS_SYS_SOCKET 96u           /**< `int32_t socket(family, type, protocol, flags)`: a new fd. */
#define BMDS_SYS_BIND 97u             /**< `int32_t bind(int32_t fd, const void *addr, uint32_t length)`. */
#define BMDS_SYS_LISTEN 98u           /**< `int32_t listen(int32_t fd, int32_t backlog)`. */
#define BMDS_SYS_ACCEPT 99u           /**< `int32_t accept(fd, addr, length, flags)`: a new fd. */
#define BMDS_SYS_CONNECT 100u         /**< `int32_t connect(fd, addr, length, flags)`. */
#define BMDS_SYS_SOCK_NAME 101u       /**< `int32_t sock_name(fd, which, addr, length)`. */
#define BMDS_SYS_SENDMSG 102u         /**< `int32_t sendmsg(int32_t fd, const bmds_msghdr_t *msg, uint32_t flags)`. */
#define BMDS_SYS_RECVMSG 103u         /**< `int32_t recvmsg(int32_t fd, bmds_msghdr_t *msg, uint32_t flags)`. */
#define BMDS_SYS_SETSOCKOPT 104u      /**< `int32_t setsockopt(fd, level, name, value, length)`. */
#define BMDS_SYS_GETSOCKOPT 105u      /**< `int32_t getsockopt(fd, level, name, value, length)`. */
#define BMDS_SYS_SHUTDOWN 106u        /**< `int32_t shutdown(int32_t fd, uint32_t how)`. */
#define BMDS_SYS_NET_INFO 107u        /**< `int32_t net_info(uint32_t index, bmds_net_info_t *info)`. */
#define BMDS_SYS_PROC_TIMER                                                                                            \
        108u /**< `int32_t proc_timer(uint32_t which, const bmds_timer_t *set, bmds_timer_t *old)`. */
#define BMDS_SYS_NET_WATCH 109u        /**< `int32_t net_watch(uint32_t flags)`: a new fd. */
#define BMDS_SYS_TERM_CTL 110u         /**< `int32_t term_ctl(int32_t fd, uint32_t op, uint32_t arg)`. */
#define BMDS_SYS_FS_INFO 111u          /**< `int32_t fs_info(const char *path, bmds_fs_info_t *info)`. */
#define BMDS_SYS_CRYPTO 112u           /**< `int32_t crypto(const bmds_crypto_op_t *op)`. */
#define BMDS_SYS_SCHED 113u            /**< `int32_t sched(uint32_t op, int32_t tid, bmds_sched_t *param)`. */
#define BMDS_SYS_AUDIO_SPEAK 114u      /**< `int32_t audio_speak(const bmds_speak_config_t *config)`: a new fd. */
#define BMDS_SYS_AUDIO_SPEAK_INFO 115u /**< `int32_t audio_speak_info(int32_t fd, bmds_speak_info_t *info)`. */
#define BMDS_SYS_PTP_CTL 116u          /**< `int32_t ptp_ctl(int32_t fd, uint32_t op, void *arg)`. */
#define BMDS_SYS_SURFACE_OPEN 117u     /**< `int32_t surface_open(const bmds_surface_config_t *config)`: a new fd. */
#define BMDS_SYS_SURFACE_BUFFER 118u   /**< `int32_t surface_buffer(int32_t fd, bmds_surface_buffer_t *info)`. */
#define BMDS_SYS_SURFACE_ACQUIRE 119u  /**< `int32_t surface_acquire(int32_t fd, int32_t timeout_ms)`: an index. */
#define BMDS_SYS_SURFACE_PRESENT 120u  /**< `int32_t surface_present(int32_t fd, const bmds_surface_present_t *p)`. */
#define BMDS_SYS_SURFACE_CONTROL                                                                                       \
        121u /**< `int32_t surface_control(int32_t fd, uint32_t op, void *arg, uint32_t size)`. */
#define BMDS_SYS_CONTROLS 122u /**< `int32_t controls(uint32_t op, void *arg, uint32_t size)`. */
#define BMDS_SYS_FS_SERVE 123u /**< `int32_t fs_serve(const bmds_fs_serve_t *config)`: the server fd. */
#define BMDS_SYS_GUI_OPEN 124u /**< `int32_t gui_open(uint32_t display, uint32_t flags)`: a GUI connection fd. */
#define BMDS_SYS_GUI_CANVAS_SURFACE                                                                                    \
        125u /**< `int32_t gui_canvas_surface(int32_t conn, uint32_t canvas, const bmds_surface_config_t *c)`. */
#define BMDS_SYS_FS_WATCH 126u /**< `int32_t fs_watch(const char *path, uint32_t flags)`: a new fd. */
#define BMDS_SYS_FONT_OPEN 127u    /**< `int32_t font_open(const bmds_font_spec_t *spec)`: a font handle. */
#define BMDS_SYS_FONT_INFO 128u    /**< `int32_t font_info(int32_t font, bmds_font_info_t *info)`. */
#define BMDS_SYS_TEXT_MEASURE 129u /**< `int32_t text_measure(font, text, length, max_width, extent)`. */
#define BMDS_SYS_TEXT_DRAW 130u    /**< `int32_t text_draw(const bmds_text_draw_t *draw)`: the width. */
#define BMDS_SYS_FONT_LIST 131u    /**< `int32_t font_list(uint32_t index, bmds_font_face_t *face)`. */
#define BMDS_SYS_FONT_CLOSE 132u   /**< `int32_t font_close(int32_t font)`. */
#define BMDS_SYS_SYNTAX_FIND 133u  /**< `int32_t syntax_find(const char *name, uint32_t length)`: a language. */
#define BMDS_SYS_SYNTAX_SCAN 134u  /**< `int32_t syntax_scan(bmds_syntax_scan_t *scan)`. */
#define BMDS_SYS_TLS_CTL 135u      /**< `int32_t tls_ctl(int32_t fd, uint32_t op, void *arg)`: TLS on a TCP socket. */
#define BMDS_SYS_GUI_SCREEN_CAPTURE                                                                                    \
        136u /**< `int32_t gui_screen_capture(int32_t conn, bmds_screen_capture_t *capture)`. */
#define BMDS_SYS_FILE_MAP 137u   /**< `int32_t file_map(int32_t fd, int64_t offset, uint32_t length, void **addr)`. */
#define BMDS_SYS_FILE_UNMAP 138u /**< `int32_t file_unmap(void *addr)`. */
#define BMDS_SYS_GPIO_CTL 139u   /**< `int32_t gpio_ctl(int32_t fd, uint32_t op, void *arg)`: `/dev/gpiochipN`. */
#define BMDS_SYS_I2C_CTL 140u    /**< `int32_t i2c_ctl(int32_t fd, uint32_t op, void *arg)`: `/dev/i2c-N`. */
#define BMDS_SYS_SPI_CTL 141u    /**< `int32_t spi_ctl(int32_t fd, uint32_t op, void *arg)`: `/dev/spidevB.C`. */
#define BMDS_SYS_RMT_CTL 142u    /**< `int32_t rmt_ctl(int32_t fd, uint32_t op, void *arg)`: `/dev/rmtN`. */
#define BMDS_SYS_PWM_CTL 143u    /**< `int32_t pwm_ctl(int32_t fd, uint32_t op, void *arg)`: `/dev/pwmchipN`. */
#define BMDS_SYS_COUNTERDEV_CTL 144u /**< `int32_t counterdev_ctl(fd, op, arg)`: `/dev/counterN`. */
#define BMDS_SYS_PARLIO_CTL 145u     /**< `int32_t parlio_ctl(fd, op, arg)`: `/dev/parlioN`. */
#define BMDS_SYS_WRITE_NOW 146u      /**< `int32_t write_now(fd, buf, size)`: what fits now. */
#define BMDS_SYS_ADC_CTL 147u        /**< `int32_t adc_ctl(fd, op, arg)`: `/dev/adcN`. */
#define BMDS_SYS_NET_SCAN 148u       /**< `int32_t net_scan(index, bmds_net_ap_t *out, count)`. */
#define BMDS_SYS_POWER_INFO 149u     /**< `int32_t power_info(bmds_power_info_t *info)`. */
#define BMDS_SYS_POWER_WATCH 150u    /**< `int32_t power_watch(uint32_t flags)`: a new fd. */
#define BMDS_SYS_IMU_CONFIG 151u     /**< `int32_t imu_config(fd, const bmds_imu_config_t *set, *got)`: `/dev/imuN`. */
#define BMDS_SYS_IMU_STATUS 152u     /**< `int32_t imu_status(fd, bmds_imu_status_t *status)`: `/dev/imuN`. */

/* --- Constants ------------------------------------------------------- */

#define BMDS_STDIN 0  /**< Standard input. */
#define BMDS_STDOUT 1 /**< Standard output. */
#define BMDS_STDERR 2 /**< Standard error. */

#define BMDS_SEEK_SET 0u /**< From the start. */
#define BMDS_SEEK_CUR 1u /**< From the current position. */
#define BMDS_SEEK_END 2u /**< From the end. */

/** @brief `mem_alloc`/`mem_realloc` flags. */
#define BMDS_MEM_FAST 0x1u /**< Internal RAM (fast, scarce) rather than PSRAM. */
#define BMDS_MEM_DMA 0x2u  /**< Memory peripherals can transfer to and from. */

/** @brief Alignment of `mem_alloc` with align 0, and of `mem_realloc` (that of max_align_t). */
#define BMDS_MEM_ALIGN 16u

/** @brief The longest path in bytes (UTF-8), without its terminating NUL. */
#define BMDS_PATH_MAX 1024u

/** @brief The longest file name in bytes (UTF-8), without its terminating NUL. */
#define BMDS_NAME_MAX 765u

/** @brief `open` flags: at least one of `BMDS_O_READ` and `BMDS_O_WRITE`. */
#define BMDS_O_READ 0x01u    /**< Open for reading. */
#define BMDS_O_WRITE 0x02u   /**< Open for writing. */
#define BMDS_O_CREATE 0x04u  /**< Create the file if it doesn't exist (with `BMDS_O_WRITE`). */
#define BMDS_O_TRUNC 0x08u   /**< Empty an existing file (with `BMDS_O_WRITE`). */
#define BMDS_O_APPEND 0x10u  /**< Every write goes to the end. */
#define BMDS_O_EXCL 0x20u    /**< With `BMDS_O_CREATE`: fail with `BMDS_EEXIST` if it exists. */
#define BMDS_O_CLOEXEC 0x40u /**< The new fd is closed by `bmds_proc_exec` (also for `bmds_pipe`). */

/** @brief `file_type` flags (appended 2026-10-07). */
#define BMDS_FILE_TYPE_NAME 0x1u    /**< By the name only: nothing read (the file needn't exist). */
#define BMDS_FILE_TYPE_CONTENT 0x2u /**< By the contents only, whatever the name says. */

/** @brief The longest type `file_type` gives, in bytes, without its terminating NUL. */
#define BMDS_FILE_TYPE_MAX 127u

/** @brief What changed in a folder `fs_watch` watches (bits; appended 2026-10-25). */
#define BMDS_FS_WATCH_ENTRIES 0x1u  /**< An entry made, removed or renamed; the folder itself renamed or removed. */
#define BMDS_FS_WATCH_CONTENTS 0x2u /**< A file in it closed after writing (a file made too), or touched. */
#define BMDS_FS_WATCH_MOUNTS 0x4u   /**< A mount or an unmount: anything may have changed. */

/*
 * The system configuration (appended 2026-10-07, slots 59-65; devplan/sysconf.md §12): typed
 * parameters with defaults, named by keys (`wm/palette/desktop`), changed for the running system
 * and saved to /cfg only when asked. Values are text in each type's canonical form. A key is
 * found once (`sysconf_find`); its id names it for the rest of the boot: never keep an id across
 * boots or write it anywhere.
 */

/** @brief The longest key, and the longest value, in bytes (without the terminating NUL). */
#define BMDS_SYSCONF_KEY_MAX 63u
#define BMDS_SYSCONF_VALUE_MAX 1024u

/** @brief Parameter types (`bmds_sysconf_info_t::type`, `bmds_sysconf_param_t::type`). */
#define BMDS_SYSCONF_TYPE_BOOL 0u   /**< `true` or `false` (also yes/no, on/off, 1/0 when set). */
#define BMDS_SYSCONF_TYPE_INT 1u    /**< Decimal, within `min` and `max`. */
#define BMDS_SYSCONF_TYPE_STRING 2u /**< UTF-8, at most `max` bytes (0: `BMDS_SYSCONF_VALUE_MAX`). */
#define BMDS_SYSCONF_TYPE_COLOR 3u  /**< `rrggbb` in hex (also `#RRGGBB` when set). */
#define BMDS_SYSCONF_TYPE_ENUM 4u   /**< One of the choices (words separated by `|`). */
#define BMDS_SYSCONF_TYPE_PATH 5u   /**< An absolute path, normalized. */
#define BMDS_SYSCONF_TYPE_PATHS 6u  /**< Absolute paths separated by `;`. */
/** A string never shown (appended 2026-10-11; `system/password`): its value reads as `(set)` or "". */
#define BMDS_SYSCONF_TYPE_SECRET 7u

/** @brief `sysconf_get` fields. */
#define BMDS_SYSCONF_FIELD_VALUE 0u   /**< The current value. */
#define BMDS_SYSCONF_FIELD_DEFAULT 1u /**< The default. */
#define BMDS_SYSCONF_FIELD_SAVED 2u   /**< The saved value (`-BMDS_ENOENT` if none). */
#define BMDS_SYSCONF_FIELD_KEY 3u     /**< The key. */
#define BMDS_SYSCONF_FIELD_HELP 4u    /**< One line describing it. */
#define BMDS_SYSCONF_FIELD_CHOICES 5u /**< An enum's words, separated by `|` ("" for other types). */
/**
 * The current value, a secret's too (appended 2026-11-17): for a program that needs its own secret
 * back (vncserver's `vnc/password`: the VNC challenge needs the password itself, kept obfuscated).
 * A kernel before it answers `-BMDS_EINVAL`.
 */
#define BMDS_SYSCONF_FIELD_SECRET 6u
/**
 * Why this process's last `sysconf_set` of the parameter was refused, in the parameter's own words
 * (`GPIO26 is a system pin: eth0 uses it as PPS out. ... add force to change it anyway.`), or ""
 * (none refused, a set taken since, or a refusal with no words: the errno says it). Appended
 * 2026-11-20 (devplan/io.md §10.7); a kernel before it answers `-BMDS_EINVAL`.
 */
#define BMDS_SYSCONF_FIELD_REFUSAL 7u

/** @brief `sysconf_set` operations. */
#define BMDS_SYSCONF_OP_SET 0u    /**< The current value becomes `value` (checked; not saved). */
#define BMDS_SYSCONF_OP_SETDEF 1u /**< The current value becomes the default (not saved). */
#define BMDS_SYSCONF_OP_REVERT 2u /**< The current value becomes the saved one, else the default. */
#define BMDS_SYSCONF_OP_SAVE 3u   /**< The current value is saved (the default: taken out of the store). */

/** @brief `sysconf_set`'s id with `BMDS_SYSCONF_OP_SAVE`: every changed parameter. */
#define BMDS_SYSCONF_ALL (-1)

/** @brief `bmds_sysconf_info_t::flags`. */
#define BMDS_SYSCONF_IS_DEFAULT 0x1u /**< The current value is the default. */
#define BMDS_SYSCONF_IS_SAVED 0x2u   /**< A value is saved for it. */
#define BMDS_SYSCONF_CHANGED 0x4u    /**< The current value isn't what a reboot would give. */
#define BMDS_SYSCONF_RUNTIME 0x8u    /**< A program declared it (`sysconf_declare`). */

/** @brief A watch descriptor's record after more changed than it kept: read again what matters. */
#define BMDS_SYSCONF_OVERFLOW 0xffffffffu

/** @brief `fd_flags`: a descriptor's own flags. */
#define BMDS_FD_CLOEXEC 0x1u /**< Closed by `bmds_proc_exec`. */

/** @brief `proc_wait` flags. */
#define BMDS_WAIT_NOHANG 0x1u    /**< Return 0 at once if no child has ended. */
#define BMDS_WAIT_UNTRACED 0x2u  /**< Also a child that stopped: status `0x7f | sig << 8`, once per stop. */
#define BMDS_WAIT_CONTINUED 0x4u /**< Also a child that continued: status `0xffff`, once. */

/** @brief `proc_id`. */
#define BMDS_PROC_SELF 0u   /**< The calling process's id. */
#define BMDS_PROC_PARENT 1u /**< Its parent's (1 for an orphan, as Linux reports it). */
#define BMDS_PROC_JOB 2u    /**< Its job: its process group. */
#define BMDS_PROC_THREAD 3u /**< The calling thread's id (the first thread's is the pid). */

/** @brief `proc_group` operations. */
#define BMDS_GROUP_GET 0u         /**< @p pid's process group (0: the caller's). */
#define BMDS_GROUP_SET 1u         /**< `setpgid(pid, pgid)`: @p pid 0 is the caller, @p pgid 0 is @p pid. */
#define BMDS_GROUP_SESSION 2u     /**< @p pid's session (0: the caller's). */
#define BMDS_GROUP_NEW_SESSION 3u /**< `setsid()`: the caller leads a new session and group. */

/** @brief Signals: Linux's numbers. Signals 1-31 are delivered; a mask has bit `sig - 1`. */
#define BMDS_SIGHUP 1
#define BMDS_SIGINT 2 /**< Ctrl-C. */
#define BMDS_SIGQUIT 3
#define BMDS_SIGILL 4
#define BMDS_SIGTRAP 5
#define BMDS_SIGABRT 6
#define BMDS_SIGBUS 7
#define BMDS_SIGFPE 8
#define BMDS_SIGKILL 9 /**< Ends the process; can't be caught, ignored or blocked. */
#define BMDS_SIGUSR1 10
#define BMDS_SIGSEGV 11
#define BMDS_SIGUSR2 12
#define BMDS_SIGPIPE 13 /**< A write to a pipe nobody reads. */
#define BMDS_SIGALRM 14
#define BMDS_SIGTERM 15
#define BMDS_SIGSTKFLT 16
#define BMDS_SIGCHLD 17 /**< A child ended (dropped by default). */
#define BMDS_SIGCONT 18 /**< Continues a stopped process (whatever its action); then dropped by default. */
#define BMDS_SIGSTOP 19 /**< Stops the process; can't be caught, ignored or blocked. */
#define BMDS_SIGTSTP 20 /**< Ctrl-Z: stops the process by default. */
#define BMDS_SIGTTIN 21 /**< A background read of the terminal: stops the process by default. */
#define BMDS_SIGTTOU 22 /**< Stops the process by default (only `kill` sends it). */
#define BMDS_SIGURG 23  /**< Dropped by default. */
#define BMDS_SIGXCPU 24
#define BMDS_SIGXFSZ 25
#define BMDS_SIGVTALRM 26
#define BMDS_SIGPROF 27
#define BMDS_SIGWINCH 28 /**< The terminal's size changed (dropped by default). */
#define BMDS_SIGIO 29
#define BMDS_SIGPWR 30
#define BMDS_SIGSYS 31
#define BMDS_SIG_COUNT 32 /**< One more than the highest signal delivered. */

/** @brief `sig_action` actions. */
#define BMDS_SIG_DEFAULT 0u        /**< The default: dropped, or ends the process (see the signal). */
#define BMDS_SIG_IGNORE 1u         /**< Dropped (a pending one too). */
#define BMDS_SIG_CATCH 2u          /**< Kept pending until taken with `sig_take` (the SDK runs the handler). */
#define BMDS_SIG_QUERY 0xffffffffu /**< Changes nothing: `sig_action` only returns the action. */

/** @brief `sig_mask` hows (Linux's values). */
#define BMDS_SIG_BLOCK 0u   /**< Add `set` to the mask. */
#define BMDS_SIG_UNBLOCK 1u /**< Remove `set` from the mask. */
#define BMDS_SIG_SETMASK 2u /**< The mask becomes `set`. */

/** @brief `bmds_siginfo_t::code` (Linux's `si_code` values). */
#define BMDS_SI_USER 0      /**< Sent by `proc_kill`. */
#define BMDS_SI_KERNEL 0x80 /**< Sent by the kernel (Ctrl-C, a broken pipe, a child's end, a resize). */

/** @brief `bmds_siginfo_t::flags`. */
#define BMDS_SIG_TERMINATE 0x1u /**< Not a signal to handle: end with `proc_exit_signal(signo)`. */

/**
 * @brief A signal taken with `sig_take`. The caller sets `size`; the kernel
 *        fills the fields that fit in it.
 */
typedef struct bmds_siginfo_t {
                uint32_t size;  /**< Set by the caller: `sizeof(bmds_siginfo_t)`. */
                int32_t  signo; /**< The signal. */
                int32_t  code;  /**< `BMDS_SI_...`. */
                uint32_t flags; /**< `BMDS_SIG_...`. */
} bmds_siginfo_t;

/** @brief `bmds_pollfd_t` events (Linux's values). */
#define BMDS_POLL_IN 0x01u   /**< A read wouldn't wait (data, or the end of input). */
#define BMDS_POLL_PRI 0x02u  /**< Urgent data: a socket's error queue with `SO_SELECT_ERR_QUEUE`. */
#define BMDS_POLL_OUT 0x04u  /**< A write wouldn't wait. */
#define BMDS_POLL_ERR 0x08u  /**< Writes fail (a pipe without a reader), or an error queue waits (reported unasked). */
#define BMDS_POLL_HUP 0x10u  /**< The other end is gone: a pipe without a writer (reported unasked). */
#define BMDS_POLL_NVAL 0x20u /**< The fd isn't open (reported unasked). */

/**
 * @brief An entry of `io_poll`'s array. The caller sets `size` (the same in
 *        every entry), `fd` and `events`; the kernel sets `revents`.
 */
typedef struct bmds_pollfd_t {
                uint32_t size;    /**< Set by the caller: `sizeof(bmds_pollfd_t)`. */
                int32_t  fd;      /**< The descriptor; a negative one is skipped (`revents` 0). */
                uint32_t events;  /**< `BMDS_POLL_IN`, `BMDS_POLL_OUT`, `BMDS_POLL_PRI`. */
                uint32_t revents; /**< Set by the kernel: the events that are true, with ERR, HUP, NVAL. */
} bmds_pollfd_t;

/** @brief The most entries one `io_poll` takes. */
#define BMDS_POLL_MAX 64u

/** @brief What `sysconf_info` tells about a parameter (its texts: `sysconf_get`). */
typedef struct bmds_sysconf_info_t {
                uint32_t size;     /**< Set by the caller: `sizeof(bmds_sysconf_info_t)`. */
                uint32_t type;     /**< `BMDS_SYSCONF_TYPE_...`. */
                int32_t  min;      /**< An int's smallest value. */
                int32_t  max;      /**< An int's largest; a string's or path's longest (0: the most). */
                uint32_t flags;    /**< `BMDS_SYSCONF_IS_DEFAULT`, `_IS_SAVED`, `_CHANGED`, `_RUNTIME`. */
                uint32_t reserved; /**< 0. */
} bmds_sysconf_info_t;

/**
 * @brief A program's own parameter (`sysconf_declare`). The kernel copies
 *        the strings; the parameter stays until reboot.
 */
typedef struct bmds_sysconf_param_t {
                uint32_t    size;          /**< Set by the caller: `sizeof(bmds_sysconf_param_t)`. */
                uint32_t    type;          /**< `BMDS_SYSCONF_TYPE_...`. */
                const char *key;           /**< `owner/name/...`: lowercase letters, digits, `-`. */
                const char *default_value; /**< Its default (NULL: ""); must pass its type. */
                const char *help;          /**< One line describing it, or NULL. */
                const char *choices;       /**< An enum's words separated by `|`; else NULL. */
                int32_t     min;           /**< An int's smallest value. */
                int32_t     max;           /**< An int's largest; a string's or path's longest (0: the most). */
} bmds_sysconf_param_t;

/**
 * @brief `bmds_audio_config_t::format`: a sample's encoding. Little-endian unless named
 *        otherwise; signed integers are two's complement.
 */
#define BMDS_AUDIO_U8 0u      /**< Unsigned 8-bit, 128 the middle. */
#define BMDS_AUDIO_S8 1u      /**< Signed 8-bit. */
#define BMDS_AUDIO_S16LE 2u   /**< Signed 16-bit. */
#define BMDS_AUDIO_S16BE 3u   /**< Signed 16-bit, big-endian. */
#define BMDS_AUDIO_S24LE 4u   /**< Signed 24-bit in the low three bytes of four. */
#define BMDS_AUDIO_S24_3LE 5u /**< Signed 24-bit in three bytes. */
#define BMDS_AUDIO_S32LE 6u   /**< Signed 32-bit. */
#define BMDS_AUDIO_F32LE 7u   /**< IEEE single, full scale +-1.0. */
#define BMDS_AUDIO_MULAW 8u   /**< G.711 mu-law. */
#define BMDS_AUDIO_ALAW 9u    /**< G.711 A-law. */

/**
 * @brief How an audio fd plays (`audio_config`). Opening `/dev/dsp` sets 8 kHz, `BMDS_AUDIO_U8`,
 *        mono (OSS's defaults; `/dev/audio`: `BMDS_AUDIO_MULAW`), the sizes their defaults.
 *        Read back, the sizes are those chosen.
 */
typedef struct bmds_audio_config_t {
                uint32_t size;         /**< Set by the caller: `sizeof(bmds_audio_config_t)`. */
                uint32_t format;       /**< `BMDS_AUDIO_U8`... */
                uint32_t channels;     /**< 1 or 2 (interleaved, left first); a capture alone also 4
                                            (every input raw, at the device's rate: `inputs` says which). */
                uint32_t rate;         /**< Frames a second: any from the status's `min_rate` to `max_rate`. */
                uint32_t ring_frames;  /**< The buffer (0: 100 ms); rounded up to a power of two in bytes. */
                uint32_t start_frames; /**< Plays once this many are queued (0: half the ring). */
                uint32_t wake_frames;  /**< `io_poll` says writable when this many fit (0: a device period).
                                            With `BMDS_AUDIO_REALTIME`: the period asked for (0: the
                                            device's), read back as the device's. */
                uint32_t flags;        /**< `BMDS_AUDIO_REALTIME`, `BMDS_AUDIO_EXCLUSIVE`, or 0. */
} bmds_audio_config_t;

/**
 * @brief `bmds_audio_config_t::flags` (appended 2026-10-08, `devplan/audio.md` §20). A
 *        real-time client's thread makes each period as the device asks (`audio_cycle`); its
 *        configuration is `BMDS_AUDIO_F32LE`, 1 or 2 channels, `ring_frames` and `start_frames`
 *        0, `rate` 0 (the device's) unless exclusive, and the period in `wake_frames`
 *        (`BMDS_AUDIO_MIN_PERIOD` to `BMDS_AUDIO_MAX_PERIOD`, or 0). The device runs at the
 *        shortest period its clients ask for.
 *
 *        Exclusive mode: no mixing and no limiter, only the client's samples, clamped; any
 *        `rate` the device takes (0: its setting's). Refused (`BMDS_EBUSY`) while another
 *        program has the device open; while it lasts, opens of the device fail with `BMDS_EBUSY`
 *        and system sounds are dropped. The device's volume still applies.
 */
#define BMDS_AUDIO_REALTIME 0x1u  /**< A real-time client: played through `audio_cycle`, not `write`. */
#define BMDS_AUDIO_EXCLUSIVE 0x2u /**< With `BMDS_AUDIO_REALTIME`: it owns the device. */

/** @brief A real-time client's period bounds, in frames (`bmds_audio_config_t::wake_frames`). */
#define BMDS_AUDIO_MIN_PERIOD 16u  /**< The shortest. */
#define BMDS_AUDIO_MAX_PERIOD 480u /**< The longest. */

/** @brief `bmds_audio_status_t::state`. */
#define BMDS_AUDIO_IDLE 0u     /**< Nothing queued, not playing (just opened, drained or dropped). */
#define BMDS_AUDIO_WAITING 1u  /**< Queued below `start_frames`: not playing yet. */
#define BMDS_AUDIO_PLAYING 2u  /**< Playing (an empty ring plays silence and counts an underrun). */
#define BMDS_AUDIO_PAUSED 3u   /**< Paused (`BMDS_AUDIO_PAUSE`): its ring is kept. */
#define BMDS_AUDIO_DRAINING 4u /**< Playing what is queued, then idle. */
#define BMDS_AUDIO_MIXER 5u    /**< A mixer (`/dev/mixer`): only the device's fields mean anything. */
#define BMDS_AUDIO_CAPTURING 6u /**< An fd opened only to read, capturing (appended 2026-11-24). */

/**
 * @brief Capture (appended 2026-11-24, `devplan/audio.md` §28). Opening an audio device to read
 *        captures; read-write plays and captures on one fd, one configuration for both. Capture
 *        starts at the first `read`, `io_poll` or `BMDS_AUDIO_START`, and runs until the close or
 *        `BMDS_AUDIO_DROP`. A read blocks until all it asks for is there (whole frames).
 *        A full ring drops its OLDEST frames (`dropped_frames`): a late reader catches up to now.
 *        `audio/dspN/input` chooses what one or two channels take (the built-in mics as a pair,
 *        or the headset mic in both); four take every input raw. Opening to read fails with
 *        `BMDS_ENOTSUP` where the device can't capture (`max_capture_channels` 0).
 *
 *        `bmds_audio_status_t::inputs` says what each channel carries, four bits a channel from
 *        the lowest: `BMDS_AUDIO_INPUT(inputs, channel)`.
 */
#define BMDS_AUDIO_INPUT_NONE 0u     /**< Nothing. */
#define BMDS_AUDIO_INPUT_MIC1 1u     /**< The first built-in mic. */
#define BMDS_AUDIO_INPUT_MIC2 2u     /**< The second built-in mic. */
#define BMDS_AUDIO_INPUT_LOOPBACK 3u /**< What the device plays (its left output), taken back: an echo reference. */
#define BMDS_AUDIO_INPUT_HEADSET 4u  /**< The headset's mic. */
#define BMDS_AUDIO_INPUT_MICS 5u     /**< The two built-in mics mixed. */
#define BMDS_AUDIO_INPUT(inputs, channel) (((inputs) >> (4u * (channel))) & 0xfu)

/**
 * @brief An audio fd and its device now (`audio_status`). Frame counts are at the stream's rate.
 *        For A/V sync: a frame written now is heard `delay_frames` frames later. Rates are
 *        nominal: a device's clock may be steered to track another (AES67), so its real rate
 *        differs by parts per million; for time, pair `played_frames` with `timestamp_ns`.
 */
typedef struct bmds_audio_status_t {
                uint32_t size;           /**< Set by the caller: `sizeof(bmds_audio_status_t)`. */
                uint32_t state;          /**< `BMDS_AUDIO_IDLE`... */
                uint32_t device;         /**< The device's number (`/dev/dspN`). */
                uint32_t device_rate;    /**< The rate the device runs at (streams are resampled to it). */
                uint32_t period_frames;  /**< The device's period, at its rate. */
                uint32_t formats;        /**< The formats taken: bit N for format N. */
                uint32_t min_rate;       /**< The lowest `rate` taken. */
                uint32_t max_rate;       /**< The highest. */
                uint32_t max_channels;   /**< The most `channels` taken. */
                uint32_t ring_frames;    /**< The ring's size. */
                uint64_t written_frames; /**< Frames written since it was configured. */
                uint64_t played_frames;  /**< Of those, taken from the ring by the device. */
                int64_t  timestamp_ns;   /**< `BMDS_CLOCK_MONOTONIC` when `played_frames` last grew (0: never). */
                uint32_t queued_frames;  /**< In the ring now. */
                uint32_t delay_frames;   /**< Queued, plus what the device holds before it is heard. */
                uint32_t underruns;      /**< Times the ring ran dry while playing. */
                int32_t  gain_cdb;       /**< The stream's gain (`BMDS_AUDIO_GAIN`), centi-dB. */
                uint32_t late_periods;   /**< The device's periods mixed too late (silence) since it started. */
                uint32_t limited_frames; /**< The device's frames its limiter reduced since it started. */
                /* Appended 2026-11-24 (capture, `devplan/audio.md` §28): an fd that reads. On an
                   fd opened only to read, the stream's fields above are capture's too
                   (written: captured, played: read). */
                uint64_t captured_frames;      /**< Captured into the ring since it was configured. */
                uint64_t read_frames;          /**< Of those, read. */
                int64_t  capture_ns;           /**< `BMDS_CLOCK_MONOTONIC` when the newest was captured (0: none). */
                uint32_t capture_queued;       /**< Frames waiting to be read. */
                uint32_t dropped_frames;       /**< Frames dropped, the ring full (the oldest go). */
                uint32_t inputs;               /**< What each channel carries: `BMDS_AUDIO_INPUT()`. */
                uint32_t max_capture_channels; /**< The most channels a capture takes (0: the device can't). */
} bmds_audio_status_t;

/**
 * @brief A period for a real-time client to make (`audio_cycle`). Its output is the kernel's
 *        memory: valid until the thread's next `audio_cycle` on the fd, or the fd's close.
 *        `rate` is nominal (the device's clock may be steered); `position` with `play_ns` is
 *        the device's real timeline.
 */
typedef struct bmds_audio_cycle_t {
                uint32_t     size;        /**< Set by the caller: `sizeof(bmds_audio_cycle_t)`. */
                uint32_t     frames;      /**< The period's frames (the device's period). */
                uint32_t     channels;    /**< As configured: `out` holds `frames` × `channels` floats. */
                uint32_t     rate;        /**< The device's rate. */
                float       *out;         /**< Where to write the period, interleaved, full scale +-1.0. */
                const float *in;          /**< The input's period, `channels` wide, on an fd opened to read
                                               (capture, appended 2026-11-24: the period captured
                                               before this one); else NULL. */
                uint64_t     position;    /**< The device's frame count at `out[0]` since it started. */
                int64_t      deadline_ns; /**< `BMDS_CLOCK_MONOTONIC` by which to call `audio_cycle` again. */
                int64_t      play_ns;     /**< When `out[0]` leaves the device (the codec's filters follow). */
                uint32_t     skipped;     /**< Periods skipped since the last call (it was that late). */
                uint32_t     late;        /**< Periods not ended by their deadline, in all (silence instead). */
                uint32_t     throttled;   /**< Times its thread was put back to its priority, in all. */
                uint32_t     flags;       /**< 0. */
} bmds_audio_cycle_t;

/** @brief `audio_control` ops. */
#define BMDS_AUDIO_START 1u  /**< Plays now, without waiting for `start_frames`. */
#define BMDS_AUDIO_PAUSE 2u  /**< Pauses, keeping what is queued. */
#define BMDS_AUDIO_RESUME 3u /**< Resumes. */
#define BMDS_AUDIO_DRAIN 4u  /**< Waits until what is queued has played. */
#define BMDS_AUDIO_DROP 5u   /**< Throws away what is queued and stops. */
#define BMDS_AUDIO_GAIN 6u   /**< Sets the stream's gain: `value` centi-dB, -9600 (silent) to 0. */

/** @brief The silent end of `BMDS_AUDIO_GAIN`. */
#define BMDS_AUDIO_GAIN_MUTED (-9600)

/** @brief `sound_play`'s sounds. */
#define BMDS_SOUND_BELL 0u   /**< The terminal's bell (`audio/bell`). */
#define BMDS_SOUND_CLICK 1u  /**< A click (`audio/feedback`). */
#define BMDS_SOUND_ERROR 2u  /**< An error (`audio/feedback`). */
#define BMDS_SOUND_NOTIFY 3u /**< A notification (`audio/feedback`). */

/** @brief `bmds_decode_info_t::codec`: a sound file's coding (appended 2026-10-08). */
#define BMDS_CODEC_WAV 0u    /**< RIFF/WAVE. */
#define BMDS_CODEC_MP3 1u    /**< MPEG-1, 2 and 2.5 audio, layers I to III. */
#define BMDS_CODEC_VORBIS 2u /**< Ogg Vorbis. */
#define BMDS_CODEC_FLAC 3u   /**< FLAC. */
#define BMDS_CODEC_MIDI 4u   /**< A Standard MIDI File, played by the synth (`synth/font`; appended 2026-10-08). */

/** @brief `bmds_decode_config_t::format`: the decoder's own format (`bmds_decode_info_t::native_format`). */
#define BMDS_DECODE_NATIVE 0xffffffffu

/** @brief `bmds_decode_info_t::frames` when the length isn't known. */
#define BMDS_DECODE_UNKNOWN_FRAMES 0xffffffffffffffffull

/** @brief `bmds_decode_info_t::flags`. */
#define BMDS_DECODE_ESTIMATED 1u /**< `frames` from the size and bitrate (an MP3 without a Xing frame). */

/**
 * @brief What `audio_decode` decodes and how (appended 2026-10-08, `devplan/audio.md` §19).
 */
typedef struct bmds_decode_config_t {
                uint32_t size; /**< Set by the caller: `sizeof(bmds_decode_config_t)`. */
                uint32_t
                        format; /**< `BMDS_AUDIO_S16LE`, `BMDS_AUDIO_S32LE`, `BMDS_AUDIO_F32LE`, or `BMDS_DECODE_NATIVE`. */
                uint32_t    flags;  /**< `BMDS_O_CLOEXEC`, or 0. */
                uint32_t    length; /**< With fd -1: `data`'s bytes. */
                const void *data;   /**< With fd -1: the file in memory, copied by the call. */
} bmds_decode_config_t;

/**
 * @brief A decoded fd's file and what reads give (`audio_decode_info`).
 */
typedef struct bmds_decode_info_t {
                uint32_t size;          /**< Set by the caller: `sizeof(bmds_decode_info_t)`. */
                uint32_t codec;         /**< `BMDS_CODEC_WAV`... */
                char     name[8];       /**< The codec's name, NUL-terminated: `wav`, `mp3`, `vorbis`, `flac`. */
                uint32_t format;        /**< What reads give: a `BMDS_AUDIO_*` format, interleaved. */
                uint32_t channels;      /**< 1 or 2. */
                uint32_t rate;          /**< Frames a second. */
                uint32_t bitrate;       /**< The file's average, bits a second; 0 unknown. */
                uint64_t frames;        /**< The length, or `BMDS_DECODE_UNKNOWN_FRAMES`. */
                uint32_t flags;         /**< `BMDS_DECODE_ESTIMATED`. */
                uint32_t source_bits;   /**< A lossless file's sample size; 0 lossy. */
                uint32_t tags;          /**< The number of tags (`audio_decode_tag`). */
                uint32_t native_format; /**< The decoder's own format (`BMDS_DECODE_NATIVE` gives it). */
                uint32_t frame_bytes;   /**< The bytes of a frame read. */
} bmds_decode_info_t;

/** @brief `bmds_midi_config_t::flags` (appended 2026-10-08, `devplan/audio.md` §21). */
#define BMDS_MIDI_EVENTS 0x1u      /**< `read()` and `write()` move `bmds_midi_event_t` records, not bytes. */
#define BMDS_MIDI_CREATE 0x2u      /**< On `/dev/midinew`: make a virtual port named `name`. */
#define BMDS_MIDI_SOURCE 0x4u      /**< With `BMDS_MIDI_CREATE`: the port has a source (what the fd writes). */
#define BMDS_MIDI_DESTINATION 0x8u /**< With `BMDS_MIDI_CREATE`: it has a destination (what the fd reads). */

/** @brief The longest port name in bytes, with its NUL. */
#define BMDS_MIDI_NAME_MAX 32u

/**
 * @brief How a MIDI fd reads and writes (`midi_config`). An fd of `/dev/midiN` reads the port's
 *        source (what a keyboard plays) and writes to its destination; one of `/dev/midinew`
 *        configured `BMDS_MIDI_CREATE` owns a new port, whose source is what the fd writes and
 *        whose destination is what the fd reads.
 */
typedef struct bmds_midi_config_t {
                uint32_t size;       /**< Set by the caller: `sizeof(bmds_midi_config_t)`. */
                uint32_t flags;      /**< `BMDS_MIDI_*`. */
                uint32_t event_size; /**< With `BMDS_MIDI_EVENTS`: `sizeof(bmds_midi_event_t)` (16 to 256). */
                uint32_t port;       /**< Got: the port's number (`midiN`); 0xff before `BMDS_MIDI_CREATE`. */
                char     name[BMDS_MIDI_NAME_MAX]; /**< `BMDS_MIDI_CREATE`: the new port's name; got: the port's. */
} bmds_midi_config_t;

/**
 * @brief One MIDI message, or a piece of a SysEx (`BMDS_MIDI_EVENTS`). A message is whole, with
 *        no running status; a SysEx comes in pieces in order, `F0` first in the first and `F7`
 *        last in the last; a real-time byte (`F8`-`FF`) is an event of its own. Its time is when
 *        it arrived: to place it in an audio period, pair it with `audio_cycle`'s `position`
 *        and `play_ns`, never with a rate.
 */
typedef struct bmds_midi_event_t {
                int64_t time_ns; /**< Read: `BMDS_CLOCK_MONOTONIC` when it arrived. Written: 0 (now), or when to send it
                                    (scheduled output: up to `BMDS_MIDI_AHEAD_MAX_NS` ahead, not before the fd's last
                                    scheduled; a time passed sends it now). */
                uint8_t port;    /**< Read: the port whose source produced it (0xff: a write to this port's file). */
                uint8_t length;  /**< The bytes in `data`, 1 to 5. */
                uint8_t flags;   /**< 0. */
                uint8_t data[5]; /**< The message. */
} bmds_midi_event_t;

/** @brief `bmds_midi_status_t::kind`. */
#define BMDS_MIDI_USB 0u     /**< A USB MIDI device's cable. */
#define BMDS_MIDI_SERIAL 1u  /**< A serial MIDI port. */
#define BMDS_MIDI_VIRTUAL 2u /**< A program's (`BMDS_MIDI_CREATE`). */
#define BMDS_MIDI_NET 3u     /**< A network session (RTP-MIDI). */
#define BMDS_MIDI_USB_DEVICE 4u /**< A cable of the board as a USB MIDI device (to a computer). */
#define BMDS_MIDI_SYSTEM 5u     /**< The system's own: `system` (what programs play, `/dev/midi`), `wavetable`. */

/** @brief `bmds_midi_status_t::flags`. */
#define BMDS_MIDI_GONE 0x1u /**< The port went away (unplugged): reads end, writes fail with `EPIPE`. */

/**
 * @brief A MIDI fd's port and its counters (`midi_status`).
 */
typedef struct bmds_midi_status_t {
                uint32_t size;                     /**< Set by the caller: `sizeof(bmds_midi_status_t)`. */
                uint32_t port;                     /**< Its number (`midiN`); 0xff: `/dev/midinew` not created yet. */
                uint32_t kind;                     /**< `BMDS_MIDI_USB`... */
                uint32_t sides;                    /**< `BMDS_MIDI_SOURCE` and/or `BMDS_MIDI_DESTINATION`. */
                uint32_t flags;                    /**< `BMDS_MIDI_GONE`. */
                uint32_t dropped;                  /**< Events its destination had no room for. */
                uint64_t events_in;                /**< Events from its source. */
                uint64_t events_out;               /**< Events its destination took. */
                uint32_t parse_errors;             /**< Bytes its writers' streams threw away, SysExes cut. */
                uint32_t device_errors;            /**< Transfer, framing and overrun errors. */
                int64_t  last_ns;                  /**< `BMDS_CLOCK_MONOTONIC` of its last event (0: none yet). */
                uint64_t fd_events;                /**< Events this fd has read. */
                uint32_t fd_dropped;               /**< Events this fd's ring had no room for (it read too slowly). */
                uint32_t reserved;                 /**< 0. */
                char     name[BMDS_MIDI_NAME_MAX]; /**< The port's name, NUL-terminated. */
} bmds_midi_status_t;

/** @brief `midi_control` ops. */
#define BMDS_MIDI_CONNECT 1u    /**< Connects this fd's port's source to port `value`'s destination. */
#define BMDS_MIDI_DISCONNECT 2u /**< Ends that connection. */
#define BMDS_MIDI_FLUSH 3u      /**< Throws away what waits to be read. */
#define BMDS_MIDI_CANCEL 4u     /**< Throws away what this fd scheduled and isn't sent yet (appended 2026-10-20). */
/**
 * @brief Returns the microseconds from an event's time to its sound leaving the output, for where
 *        this fd's events go now (appended 2026-11-06, `devplan/sequencer.md` §7, K2): a built-in
 *        synth's as it measures it (its period and the device's queue), the most of the ports a
 *        source is connected to, 0 where it can't be known (a USB or network synth's own delay).
 *        `value` 0. Kernels before it: `-BMDS_EINVAL`.
 */
#define BMDS_MIDI_LATENCY 5u
/**
 * @brief Lets this fd's events be heard up to `value` microseconds after their time (appended
 *        2026-11-07, `devplan/audio.md` §27): a built-in synth they reach then renders ahead of
 *        the device, so a busy program can't make it miss a period, and `BMDS_MIDI_LATENCY` returns
 *        the latency it settled on (at most `value`, constant while the allowance holds). For music
 *        scheduled ahead (a game's), not live playing. Held until the fd closes or sets another;
 *        while one is on a synth, all its writers hear that latency (the smallest allowed). 0 (the
 *        default) takes it back; a port that can't run ahead ignores it. Kernels before it:
 *        `-BMDS_EINVAL`.
 */
#define BMDS_MIDI_ALLOW_LATENCY 6u

/**
 * @brief Scheduled output (appended 2026-10-20, `devplan/audio.md` §25): an event written with a
 *        `time_ns` is sent at that time, carrying it as its time, so a synth places it on its
 *        sample. An fd holds this many unsent (past them, `write()` takes what fits, else fails
 *        with `EAGAIN`; `poll()` says writable while one record fits), at most this far ahead.
 */
#define BMDS_MIDI_SCHEDULED_MAX 512u
#define BMDS_MIDI_AHEAD_MAX_NS 60000000000ll

/**
 * @brief `bmds_synth_config_t.engine` and `bmds_synth_info_t.engine` (appended 2026-10-27,
 *        `devplan/audio.md` §26): what makes a synth fd's sound.
 */
#define BMDS_SYNTH_ENGINE_DEFAULT 0u   /**< The system synth's; with a `font` named, that file's kind. */
#define BMDS_SYNTH_ENGINE_WAVETABLE 1u /**< A SoundFont's samples (`font`: an SF2 or SF3). */
#define BMDS_SYNTH_ENGINE_FM 2u        /**< An OPL's voices (`font`: an OP2 bank). */

/**
 * @brief A General MIDI synth (`audio_synth`, appended 2026-10-08, `devplan/audio.md` §22): MIDI
 *        events written with their frames, samples read.
 */
typedef struct bmds_synth_config_t {
                uint32_t    size;       /**< Set by the caller: `sizeof(bmds_synth_config_t)`. */
                uint32_t    flags;      /**< `BMDS_O_CLOEXEC`, or 0. */
                uint32_t    rate;       /**< Frames a second, 8000 to 96000 (0: 48000). */
                uint32_t    channels;   /**< 1 or 2, interleaved (0: 2). */
                uint32_t    format;     /**< `BMDS_AUDIO_F32LE` or `BMDS_AUDIO_S16LE`. */
                uint32_t    max_voices; /**< Voices at most, up to 256 (0: 32); past it, voices are stolen. */
                const char *font;       /**< The instruments: a SoundFont (SF2, SF3) or an OP2 bank; NULL: the
                                             engine's setting (`synth/font`, `synth/fm-bank`). */
                uint32_t    engine;     /**< `BMDS_SYNTH_ENGINE_...` (appended 2026-10-27; programs built before
                                             pass 0, the default). */
} bmds_synth_config_t;

/**
 * @brief A MIDI message for a synth fd's frame `frame` (its own count: the frames read so far).
 *        One for a frame already read plays at the next read's start; a later one waits, so a
 *        player writes ahead and each event lands on its sample. Whole messages, no running
 *        status; a SysEx whole in one event (GM System On).
 */
typedef struct bmds_synth_event_t {
                uint64_t frame;   /**< The frame it plays at. */
                uint8_t  length;  /**< The bytes in `data`, 1 to 6. */
                uint8_t  flags;   /**< 0. */
                uint8_t  data[6]; /**< The message. */
} bmds_synth_event_t;

/** @brief The most events a synth fd holds unplayed; past it, `write()` fails with `EAGAIN`. */
#define BMDS_SYNTH_QUEUE 1024u

/**
 * @brief A synth fd's state (`audio_synth_info`).
 */
typedef struct bmds_synth_info_t {
                uint32_t size;             /**< Set by the caller: `sizeof(bmds_synth_info_t)`. */
                uint32_t rate;             /**< As configured. */
                uint32_t channels;         /**< As configured. */
                uint32_t format;           /**< As configured. */
                uint64_t frames;           /**< Frames read so far: the frame the next read starts at. */
                uint32_t voices;           /**< Playing now. */
                uint32_t max_voices;       /**< The limit. */
                uint32_t peak_voices;      /**< The most at once. */
                uint32_t notes_at_limit;   /**< Note-ons with every voice busy (one stolen or the note dropped). */
                uint32_t queued;           /**< Events waiting for their frame. */
                uint32_t queue_full;       /**< Events refused because the queue was full. */
                uint32_t ignored;          /**< Messages it doesn't take. */
                uint32_t presets;          /**< The font's presets (a bank's instruments: 175). */
                uint32_t font_bytes;       /**< The memory the instruments hold (shared; a bank in `/rom`: 0). */
                uint32_t cpu_permille;     /**< The last read's render time over its frames' time, in 1/1000. */
                uint32_t cpu_permille_max; /**< The most since it opened. */
                uint32_t reserved;         /**< 0. */
                char     font[128];        /**< The instruments' path, NUL-terminated (cut at a character's end). */
                uint32_t engine;           /**< `BMDS_SYNTH_ENGINE_WAVETABLE` or `_FM` (appended 2026-10-27). */
} bmds_synth_info_t;

/* --- The system's counters, tasks and processes (devplan/sysmon.md §3.6) --- */

/** @brief A counter's value not measured now (CPU time off this boot, a device gone). */
#define BMDS_COUNTER_UNAVAILABLE INT64_MIN

/** @brief The longest counter name, without its NUL (`audio.dsp0.client_throttled`). */
#define BMDS_COUNTER_NAME_MAX 47u

/** @brief `bmds_counter_t::unit`. */
#define BMDS_UNIT_COUNT 0u
#define BMDS_UNIT_BYTES 1u
#define BMDS_UNIT_MICROS 2u   /**< µs. */
#define BMDS_UNIT_PERMILLE 3u /**< 1/1000. */
#define BMDS_UNIT_HZ 4u
#define BMDS_UNIT_MILLIHZ 5u
#define BMDS_UNIT_PPM 6u
#define BMDS_UNIT_FRAMES 7u
#define BMDS_UNIT_CYCLES 8u
#define BMDS_UNIT_DECIBELS 9u
#define BMDS_UNIT_NANOS 10u
#define BMDS_UNIT_PPB 11u

/** @brief `bmds_counter_t::kind`. */
#define BMDS_COUNTER_TOTAL 0u /**< Running, only grows (a restart may reset it): a total and a rate. */
#define BMDS_COUNTER_LEVEL 1u /**< A value now. */
#define BMDS_COUNTER_PEAK 2u  /**< A running largest (a restart may reset it). */
#define BMDS_COUNTER_STATE 3u /**< A number with labels (`bmds_counter_t::labels`). */
#define BMDS_COUNTER_INFO 4u  /**< A fact that seldom changes (a rate, a size). */

/** @brief `bmds_counter_t::flags`. */
#define BMDS_COUNTER_HISTORY 0x1u  /**< Its samples are kept while anyone watches (`stats_history`). */
#define BMDS_COUNTER_ADJUSTED 0x2u /**< Its levels are set from what its component knows (a period, a size). */

/** @brief `bmds_counter_t::rule`: what is abnormal. */
#define BMDS_RULE_NONE 0u  /**< Never judged. */
#define BMDS_RULE_ZERO 1u  /**< Any increase is a problem (`health`), for `hold` seconds after the last. */
#define BMDS_RULE_ABOVE 2u /**< Above `warn` or `crit` for `hold` s (a total's rate a second; a peak rising past). */
#define BMDS_RULE_BELOW 3u /**< Below `warn` or `crit` for `hold` s. */
#define BMDS_RULE_DRIFT 4u /**< Its magnitude above `warn` or `crit` for `hold` s. */
#define BMDS_RULE_STATE 5u /**< In a state whose bit is set in `warn` or `crit`. */

/** @brief A counter's or problem's health. */
#define BMDS_HEALTH_NORMAL 0u
#define BMDS_HEALTH_WARNING 1u    /**< Amber. */
#define BMDS_HEALTH_CRITICAL 2u   /**< Red. */
#define BMDS_HEALTH_UNJUDGED 255u /**< `stats_read`: nobody watches, so nothing is judged. */

/** @brief `bmds_counter_t::warn` and `crit`: a level not used. */
#define BMDS_COUNTER_NO_LEVEL INT64_MIN

/**
 * @brief A counter (`stats_list`): what it is and its rule as in force (adjusted, then
 *        overridden by `sysmon/limits`). Its name, unit, kind and labels are an interface.
 */
typedef struct bmds_counter_t {
                uint32_t size;       /**< Set by the caller: `sizeof(bmds_counter_t)`. */
                uint32_t id;         /**< For `stats_read` and `stats_history`; never another counter's. */
                uint32_t generation; /**< The registry's: it changes as counters come and go. */
                uint32_t unit;       /**< `BMDS_UNIT_...`. */
                uint32_t kind;       /**< `BMDS_COUNTER_TOTAL`, ... */
                uint32_t flags;      /**< `BMDS_COUNTER_HISTORY`, `BMDS_COUNTER_ADJUSTED`. */
                uint32_t rule;       /**< `BMDS_RULE_...`. */
                uint32_t health;     /**< `BMDS_RULE_ZERO`: the problem an increase is. */
                uint32_t hold;       /**< Seconds (see `rule`). */
                uint32_t reserved;   /**< 0. */
                int64_t warn; /**< The warning level (`BMDS_RULE_STATE`: a bit per state), or `BMDS_COUNTER_NO_LEVEL`. */
                int64_t crit;       /**< The critical level, likewise. */
                char    name[48];   /**< `audio.dsp0.late`, NUL-terminated. */
                char    labels[64]; /**< `BMDS_COUNTER_STATE`: the states' names, `|` between (`stopped|running`). */
                char    help[128];  /**< One line saying what it counts (cut at a character's end). */
} bmds_counter_t;

/** @brief `bmds_problem_t::flags`. */
#define BMDS_PROBLEM_OPEN 0x1u    /**< Not normal again yet. */
#define BMDS_PROBLEM_EARLIER 0x2u /**< Found at the first look: it happened before anyone watched. */

/**
 * @brief A problem (`stats_problems`): one episode of a counter out of normal, from when it
 *        began until it was normal again.
 */
typedef struct bmds_problem_t {
                uint32_t size;        /**< Set by the caller: `sizeof(bmds_problem_t)`. */
                uint32_t id;          /**< The counter's. */
                uint32_t health;      /**< The worst it reached: `BMDS_HEALTH_WARNING` or `_CRITICAL`. */
                uint32_t flags;       /**< `BMDS_PROBLEM_OPEN`, `BMDS_PROBLEM_EARLIER`. */
                uint64_t changed;     /**< The change that last touched it (pass the last one's as `after`). */
                int64_t  start_ns;    /**< When it began (monotonic). */
                int64_t  end_ns;      /**< When it ended (open: its last update). */
                int64_t  first_value; /**< The counter's value as it began. */
                int64_t  last_value;  /**< At the end (open: now). */
                uint64_t count;       /**< An increase rule's increases; a level rule's samples out of normal. */
                char     name[48];    /**< The counter's name. */
} bmds_problem_t;

/** @brief `stats_control` ops. */
#define BMDS_STATS_WATCH 1u /**< `value` 1: this process watches (the sampler runs); 0: stops. */
#define BMDS_STATS_SEEN 2u  /**< The problems up to change `value` were shown to the user. */
#define BMDS_STATS_CLEAR 3u /**< Forget the problems that have ended. */

/** @brief `bmds_stats_status_t::flags`. */
#define BMDS_STATS_CPU_COUNTED 0x1u /**< Tasks' CPU time is counted this boot (`sysmon/enable`). */
#define BMDS_STATS_WATCHING 0x2u    /**< The calling process watches. */

/** @brief The counters' registry as a whole (`stats_status`). */
typedef struct bmds_stats_status_t {
                uint32_t size;           /**< Set by the caller: `sizeof(bmds_stats_status_t)`. */
                uint32_t generation;     /**< As `bmds_counter_t::generation`. */
                uint32_t count;          /**< The counters. */
                uint32_t watchers;       /**< Watching (processes, the shell's `stats -w`). */
                uint32_t interval_ms;    /**< Between samples (`sysmon/interval`). */
                uint32_t flags;          /**< `BMDS_STATS_CPU_COUNTED`, `BMDS_STATS_WATCHING`. */
                uint32_t unseen;         /**< The worst health of the open problems and those not yet seen. */
                uint32_t cores;          /**< CPU cores. */
                uint64_t last_change;    /**< The newest problem change. */
                int64_t  last_sample_ns; /**< When the last sample was taken (monotonic; 0: none). */
} bmds_stats_status_t;

/** @brief `bmds_task_info_t::state` (FreeRTOS's). */
#define BMDS_TASK_RUNNING 0u
#define BMDS_TASK_READY 1u
#define BMDS_TASK_BLOCKED 2u
#define BMDS_TASK_SUSPENDED 3u
#define BMDS_TASK_DELETED 4u

/** @brief `bmds_task_info_t::flags`. */
#define BMDS_TASK_MAIN 0x1u /**< A process's first thread. */

/** @brief A task with less stack than these never used is in danger (warn, critical). */
#define BMDS_TASK_STACK_WARN 512u
#define BMDS_TASK_STACK_CRIT 256u

/** @brief A task (`task_list`): a process's thread, or the kernel's. */
typedef struct bmds_task_info_t {
                uint32_t size;          /**< Set by the caller: `sizeof(bmds_task_info_t)`. */
                int32_t  pid;           /**< Its process (0: the kernel's). */
                int32_t  tid;           /**< A program thread's id (0: a kernel task or thread). */
                uint32_t state;         /**< `BMDS_TASK_...`. */
                uint32_t priority;      /**< Now (raised while it holds a lock someone waits on). */
                uint32_t base_priority; /**< Its own. */
                int32_t  core;          /**< The core it is pinned to, or -1. */
                uint32_t stack_free;    /**< Bytes of its stack never used. */
                uint64_t cpu_us;        /**< Time it has run (0: not counted, see `stats_status`). */
                uint32_t number;        /**< A number no other task has had this boot. */
                uint32_t flags;         /**< `BMDS_TASK_MAIN`. */
                char     name[16];      /**< NUL-terminated. */
} bmds_task_info_t;

/** @brief `proc_info` flags. */
#define BMDS_PROC_INFO_NEXT 0x1u /**< The first process after `pid` (0: the first). */

/** @brief `bmds_proc_info_t::state`. */
#define BMDS_PROC_RUNNING 0u /**< Its threads run. */
#define BMDS_PROC_VFORK 1u   /**< A vfork child, on its parent's task (its time is the parent's). */
#define BMDS_PROC_ENDING 2u  /**< Its program returned; its threads are ending. */
#define BMDS_PROC_ZOMBIE 3u  /**< Ended; its parent hasn't waited for it. */
#define BMDS_PROC_STOPPED 4u /**< Stopped by a signal, until continued. */

/** @brief A process (`proc_info`). */
typedef struct bmds_proc_info_t {
                uint32_t size;        /**< Set by the caller: `sizeof(bmds_proc_info_t)`. */
                int32_t  pid;         /**< Its id. */
                int32_t  parent;      /**< Its parent's (0: none; -1: the kernel). */
                int32_t  group;       /**< Its process group. */
                int32_t  session;     /**< Its session. */
                uint32_t state;       /**< `BMDS_PROC_RUNNING`, ... */
                uint32_t threads;     /**< Its tasks. */
                int32_t  status;      /**< A zombie's wait status. */
                uint64_t memory;      /**< Bytes it has allocated. */
                uint64_t cpu_us;      /**< Its tasks' time, ended ones' and before an exec included. */
                int64_t  start_ns;    /**< When it started (monotonic). */
                char     command[48]; /**< Its command line, cut. */
                /** Its children's CPU time: those it waited for, with theirs (appended 2026-10-10:
                    0 from an older kernel). */
                uint64_t children_cpu_us;
} bmds_proc_info_t;

/**
 * @brief The system (`system_info`, devplan/notifications.md §2): its serial number, its host
 *        name, the board, BMDS's version, the cores. The caller sets `size`.
 */
typedef struct bmds_system_info_t {
                uint32_t size;          /**< Set by the caller: `sizeof(bmds_system_info_t)`. */
                uint32_t cores;         /**< CPU cores. */
                uint32_t cpu_mhz;       /**< Their clock. */
                uint32_t chip_revision; /**< The chip's revision: major × 100 + minor. */
                char     serial[32];    /**< The board's serial number (this board's: its chip's MAC, 12 hex digits). */
                char     hostname[64];  /**< The host name (`system/hostname`, else `bmds-` and the serial's end). */
                char     board[32];     /**< The board's name. */
                char     version[16];   /**< BMDS's version. */
} bmds_system_info_t;

/** @brief `bmds_image_info_t::codec`: a picture's file format (devplan/images.md §3f; appended 2026-10-10). */
#define BMDS_IMAGE_PNG 0u
#define BMDS_IMAGE_JPEG 1u
#define BMDS_IMAGE_BMP 2u

/** @brief Pixel formats, named by their bytes in memory. */
#define BMDS_PIXEL_BGR24 0u  /**< Bytes B, G, R (the screen's). */
#define BMDS_PIXEL_RGB24 1u  /**< Bytes R, G, B. */
#define BMDS_PIXEL_BGRA32 2u /**< Bytes B, G, R, A: 0xAARRGGBB as a little-endian word. */
#define BMDS_PIXEL_RGB565 3u /**< A little-endian 16-bit word, red in the top 5 bits. */
#define BMDS_PIXEL_GRAY8 4u  /**< One byte of luma. */

/** @brief `bmds_image_info_t::flags`. */
#define BMDS_IMAGE_ALPHA 0x1u       /**< Some pixels may be transparent. */
#define BMDS_IMAGE_PROGRESSIVE 0x2u /**< A progressive JPEG (not decoded yet), an interlaced PNG. */
#define BMDS_IMAGE_HARDWARE 0x4u    /**< The JPEG codec can decode it. */

/** @brief `bmds_image_info_t::decoder`: what `image_decode` would use. */
#define BMDS_IMAGE_DECODER_PNG 0u
#define BMDS_IMAGE_DECODER_BMP 1u
#define BMDS_IMAGE_DECODER_HARDWARE 2u /**< The JPEG codec. */
#define BMDS_IMAGE_DECODER_SOFTWARE 3u /**< TJpgDec (baseline JPEG, maybe reduced). */

/** @brief `bmds_image_decode_t::flags`. */
#define BMDS_IMAGE_ORIENT 0x1u      /**< Undo the EXIF orientation: the picture comes upright. */
#define BMDS_IMAGE_NO_HARDWARE 0x2u /**< Don't use the JPEG codec. */

/** @brief `bmds_image_encode_t::sampling`: a JPEG's chroma. */
#define BMDS_JPEG_YUV420 0u
#define BMDS_JPEG_YUV422 1u
#define BMDS_JPEG_YUV444 2u
#define BMDS_JPEG_GRAY 3u

/** @brief `bmds_image_encode_t::level`: 0 the default (2), 1-9 that level, this one stored. */
#define BMDS_PNG_STORED 10u

/**
 * @brief How to decode a picture (`image_decode`), or what for (`image_info`). Zeroed but for
 *        `size`, it asks for the whole picture as `BMDS_PIXEL_BGR24`.
 */
typedef struct bmds_image_decode_t {
                uint32_t    size;       /**< Set by the caller: `sizeof(bmds_image_decode_t)`. */
                uint32_t    format;     /**< `BMDS_PIXEL_*`. */
                uint32_t    flags;      /**< `BMDS_IMAGE_ORIENT`, `BMDS_IMAGE_NO_HARDWARE`. */
                uint32_t    background; /**< 0xRRGGBB: alpha is blended over it into formats without. */
                uint32_t    min_width;  /**< The smallest wanted (a JPEG may come reduced); 0: whole. */
                uint32_t    min_height;
                uint32_t    box_width; /**< Shown fitted in this box: no smaller than that fit is wanted. */
                uint32_t    box_height;
                void       *out;      /**< `image_decode`: the pixels' memory. */
                uint32_t    out_size; /**< Its bytes. */
                uint32_t    stride;   /**< Bytes a row; 0: packed. */
                const void *data;     /**< With fd -1: the file in memory. */
                uint32_t    length;   /**< Its bytes. */
} bmds_image_decode_t;

/** @brief What a picture is, and what decoding it as asked gives (`image_info`, `image_decode`). */
typedef struct bmds_image_info_t {
                uint32_t size;  /**< Set by the caller: `sizeof(bmds_image_info_t)`. */
                uint32_t codec; /**< `BMDS_IMAGE_*`. */
                uint32_t width; /**< The file's picture. */
                uint32_t height;
                uint32_t flags;        /**< `BMDS_IMAGE_ALPHA`, `BMDS_IMAGE_PROGRESSIVE`, `BMDS_IMAGE_HARDWARE`. */
                uint32_t orientation;  /**< EXIF's, 1-8 (1: upright). */
                uint32_t decode_width; /**< What decoding as asked gives (reduced, turned). */
                uint32_t decode_height;
                uint32_t decoder; /**< `BMDS_IMAGE_DECODER_*`. */
                uint32_t shift;   /**< A JPEG reduced by 1/2^shift. */
                uint32_t align;   /**< A no-copy buffer: its address and size aligned to this (0: none). */
                uint32_t stride;  /**< ... its bytes a row, */
                uint32_t bytes;   /**< ... and its size. */
} bmds_image_info_t;

/** @brief A picture to write (`image_encode`). */
typedef struct bmds_image_encode_t {
                uint32_t    size;   /**< Set by the caller: `sizeof(bmds_image_encode_t)`. */
                uint32_t    codec;  /**< `BMDS_IMAGE_PNG` or `BMDS_IMAGE_JPEG`. */
                uint32_t    format; /**< `BMDS_PIXEL_*` (alpha is dropped). */
                uint32_t    width;
                uint32_t    height;
                uint32_t    stride; /**< Bytes a row; 0: packed. */
                const void *pixels;
                uint32_t    quality;  /**< JPEG: 1-100; 0: 90. */
                uint32_t    sampling; /**< JPEG: `BMDS_JPEG_*`. */
                uint32_t    level;    /**< PNG: 0 the default, 1-9, `BMDS_PNG_STORED`. */
                /* Appended 2026-11-16 (devplan/vnc.md §5e): with fd -1, the stream goes here. */
                void    *out;          /**< Where the stream is written (fd -1). */
                uint32_t out_capacity; /**< Its bytes: a stream that doesn't fit is `-BMDS_EOVERFLOW`. */
} bmds_image_encode_t;

/** @brief `bmds_notification_t::urgency` (devplan/notifications.md §3.1). */
#define BMDS_NOTIFY_LOW 0u      /**< A balloon, no sound. */
#define BMDS_NOTIFY_NORMAL 1u   /**< A balloon and a sound. */
#define BMDS_NOTIFY_CRITICAL 2u /**< A sound, a red edge; it stays until dismissed. */

/** @brief `bmds_notification_t::flags`. */
#define BMDS_NOTIFY_SILENT 0x1u    /**< No sound. */
#define BMDS_NOTIFY_TRANSIENT 0x2u /**< Not kept in the centre once its balloon is gone. */
#define BMDS_NOTIFY_QUESTION 0x4u  /**< Gone once answered: a click on it, a button or its close box. */

/** @brief `bmds_notification_t::target`: what a click does (the system does it). */
#define BMDS_NOTIFY_TARGET_NONE 0u
#define BMDS_NOTIFY_TARGET_OPEN 1u    /**< `target_text`: a path, opened by its type's application. */
#define BMDS_NOTIFY_TARGET_SHOW 2u    /**< `target_text`: a path, shown selected in its folder. */
#define BMDS_NOTIFY_TARGET_LAUNCH 3u  /**< `target_text`: a Desktop Entry's id, started. */
#define BMDS_NOTIFY_TARGET_SERVICE 4u /**< `target_text`: a service's name, sent `message`. */

/** @brief `bmds_notification_t::timeout_ms`'s special values. */
#define BMDS_NOTIFY_DEFAULT_TIMEOUT 0 /**< The setting's (`notify/timeout`). */
#define BMDS_NOTIFY_NO_TIMEOUT (-1)   /**< Until dismissed. */

/** @brief The most action buttons a notification has. */
#define BMDS_NOTIFY_MAX_ACTIONS 3u

/** @brief `bmds_notify_event_t::event`. */
#define BMDS_NOTIFY_ACTIVATED 1u /**< Clicked: `action` 0 the body, 1 to 3 a button. */
#define BMDS_NOTIFY_DISMISSED 2u /**< Closed by the user. */
#define BMDS_NOTIFY_EXPIRED 3u   /**< Its balloon's time passed (it stays in the centre). */

/**
 * @brief A notification to post (`notify_send`, devplan/notifications.md §3). The caller sets
 *        `size`; texts are UTF-8, cut at a character's end where they don't fit.
 */
typedef struct bmds_notification_t {
                uint32_t size;             /**< Set by the caller: `sizeof(bmds_notification_t)`. */
                uint32_t replaces;         /**< One of the caller's to update in place (0: a new one). */
                uint32_t urgency;          /**< `BMDS_NOTIFY_LOW`, `_NORMAL`, `_CRITICAL`. */
                uint32_t flags;            /**< `BMDS_NOTIFY_SILENT`, `_TRANSIENT`. */
                int32_t  timeout_ms;       /**< Its balloon's, `BMDS_NOTIFY_DEFAULT_TIMEOUT` or `_NO_TIMEOUT`. */
                uint32_t target;           /**< `BMDS_NOTIFY_TARGET_...`. */
                uint32_t action_count;     /**< Action buttons, up to `BMDS_NOTIFY_MAX_ACTIONS`. */
                char     app[32];          /**< The application's name (empty: the program's). */
                char     icon[64];         /**< A theme icon's name (empty: the application's). */
                char     title[64];        /**< The title. */
                char     body[256];        /**< The text; may have `\n`. */
                char     target_text[192]; /**< The target's path, Desktop Entry or service. */
                char     message[64];      /**< `BMDS_NOTIFY_TARGET_SERVICE`'s message. */
                char     actions[3][24];   /**< The buttons' labels. */
                uint32_t action_targets;   /**< Bit i: button i + 1 runs the target, as a click on it. */
} bmds_notification_t;

/** @brief An event of a notification, read from its events fd (`notify_open`). */
typedef struct bmds_notify_event_t {
                uint32_t size;   /**< `sizeof(bmds_notify_event_t)`. */
                uint32_t id;     /**< The notification. */
                uint32_t event;  /**< `BMDS_NOTIFY_ACTIVATED`, `_DISMISSED`, `_EXPIRED`. */
                uint32_t action; /**< `BMDS_NOTIFY_ACTIVATED`'s: 0 the body, 1 to 3 a button. */
} bmds_notify_event_t;

/** @brief `bmds_stat_t::type`. */
#define BMDS_TYPE_FILE 1u      /**< A regular file. */
#define BMDS_TYPE_DIRECTORY 2u /**< A directory (also `/`, `/dev` and mount points). */
#define BMDS_TYPE_DEVICE 3u    /**< A device (`/dev/null`, the console), a pipe. */
#define BMDS_TYPE_LINK 4u      /**< A symbolic link (only from `lstat` and `readdir`). */

/** @brief `bmds_stat_t::attributes` (the FAT attributes). */
#define BMDS_ATTR_READONLY 0x01u /**< Read-only. */
#define BMDS_ATTR_HIDDEN 0x02u   /**< Hidden. */
#define BMDS_ATTR_SYSTEM 0x04u   /**< System. */
#define BMDS_ATTR_ARCHIVE 0x20u  /**< Changed since last backed up. */

/**
 * @brief What `stat`, `fstat` and `readdir` tell about a file.
 *
 * The caller sets `size` to `sizeof(bmds_stat_t)`; the kernel fills the
 * fields that fit in it and leaves `size` alone.
 */
typedef struct bmds_stat_t {
                uint32_t size;        /**< Set by the caller: `sizeof(bmds_stat_t)`. */
                uint32_t type;        /**< `BMDS_TYPE_...`. */
                uint32_t attributes;  /**< `BMDS_ATTR_...`. */
                uint32_t open_flags;  /**< `fstat`: the fd's `BMDS_O_READ`/`BMDS_O_WRITE`; else 0. */
                uint64_t file_size;   /**< Bytes (0 for directories and devices). */
                int64_t  modified_ns; /**< Last modified, ns since 1970-01-01 UTC; 0 if unknown. */
                uint64_t file_id; /**< The same for each name and fd of one file, different for others; 0 if unknown. */
                uint32_t device;  /**< The filesystem it is on (non-zero), or 0 (devices, pipes, `/`, `/dev`). */
                uint32_t reserved; /**< Zero. */
} bmds_stat_t;

/** @brief `clock_get` clocks. */
#define BMDS_CLOCK_REALTIME 0u  /**< Wall time, ns since 1970-01-01 UTC (may jump when set). */
#define BMDS_CLOCK_MONOTONIC 1u /**< ns since boot, never goes back. */
/**
 * TAI: `BMDS_CLOCK_REALTIME` plus TAI less UTC (a PTP master's, else the leap-second list's,
 * else 0). From 2026-10-13; an older kernel answers `BMDS_EINVAL`.
 */
#define BMDS_CLOCK_TAI 2u

/** @brief Terminal modes (`term_get`, `term_set`); a program starts with all set. */
#define BMDS_TERM_SIGNALS 0x01u /**< Ctrl-C sends `SIGINT` to the job instead of being read. */
#define BMDS_TERM_ONLCR 0x02u   /**< Output `\n` is sent as CR LF where the terminal needs it. */
#define BMDS_TERM_COLORS 0x04u  /**< Output colors are fitted to what the terminal shows. */
#define BMDS_TERM_LOGS 0x08u    /**< The kernel's log lines are shown. */
#define BMDS_TERM_LINE 0x10u    /**< Input is read in lines, editable (else raw bytes). */
#define BMDS_TERM_ECHO 0x20u    /**< Input is echoed (line mode: the editor shows it; raw: the bytes read). */
#define BMDS_TERM_ICRNL 0x40u   /**< Raw input: CR is read as LF. */

/**
 * @brief `term_ctl` operations (appended 2026-10-11, slot 110; devplan/network.md §24): the
 *        pseudo-terminals programs open (`/dev/ptmx` opens a pair: its descriptor is the
 *        emulator's end; `/dev/pts/N` is the program's), and the controlling terminal.
 */
#define BMDS_TERM_PTY_NUMBER 0u /**< @p fd a pair's emulator end: returns N (`/dev/pts/N`). */
#define BMDS_TERM_PTY_UNLOCK 1u /**< @p fd a pair's emulator end: unlocks it (pairs never are locked). */
#define BMDS_TERM_SET_SIZE 2u   /**< @p arg `columns | rows << 16`: either end's size (`SIGWINCH`). */
#define BMDS_TERM_CONTROL 3u    /**< A session leader without one: @p fd's terminal becomes its terminal. */
#define BMDS_TERM_RELEASE 4u    /**< The caller lets go of its terminal (a leader: the session too). */
#define BMDS_TERM_PTS_NUMBER 5u /**< @p fd a pair's program end: returns N (its name: `/dev/pts/N`). */

/**
 * @brief A terminal (`term_get`). The caller sets `size`, the kernel the rest
 *        (the fields that fit).
 */
typedef struct bmds_term {
                uint32_t size;    /**< Set by the caller: `sizeof(bmds_term_t)`. */
                uint32_t flags;   /**< `BMDS_TERM_...` now in effect. */
                uint16_t columns; /**< Width in character cells. */
                uint16_t rows;    /**< Height. */
                uint32_t colors;  /**< Colors it shows: 0 (none), 16, 256 or 16777216. */
} bmds_term_t;

/**
 * @brief Memory (`mem_info`): for the memory `mem_alloc` with the same flags
 *        uses, and what this program holds. The caller sets `size`.
 */
typedef struct bmds_mem_info_t {
                uint32_t size;           /**< Set by the caller: `sizeof(bmds_mem_info_t)`. */
                uint32_t total_bytes;    /**< The memory's capacity. */
                uint32_t free_bytes;     /**< Free now (for everyone). */
                uint32_t largest_free;   /**< The largest allocation that could succeed now. */
                uint32_t program_bytes;  /**< Allocated by this program and not freed (all memories). */
                uint32_t program_blocks; /**< How many allocations that is. */
} bmds_mem_info_t;

/**
 * @brief A thread to start with `thread_start` (devplan/processes.md §3.10).
 *        The caller sets `size`; the kernel reads the fields that fit in it.
 */
typedef struct bmds_thread_t {
                uint32_t size;               /**< Set by the caller: `sizeof(bmds_thread_t)`. */
                int32_t (*entry)(void *arg); /**< What the thread runs; it ends with what this returns. */
                void    *arg;                /**< `entry`'s argument. */
                void    *tls;                /**< Its thread pointer (`tp`). */
                uint32_t stack_size; /**< Its stack (0: `BMDS_DEFAULT_STACK_SIZE`; at least `BMDS_THREAD_STACK_MIN`). */
                volatile uint32_t *hint;  /**< Its signal hint word (`sig_setup`), or NULL. */
                volatile int32_t  *clear; /**< Its clear word (`thread_clear`), or NULL. */
                int32_t           *tid;   /**< Where its id goes before it runs, or NULL. */
} bmds_thread_t;

/** @brief The smallest stack `thread_start` gives a thread (a smaller request is raised; the kernel may give more): system calls run on it. */
#define BMDS_THREAD_STACK_MIN 8192u

/** @brief `futex` operations. */
#define BMDS_FUTEX_WAIT 0u    /**< Sleep while `*word == value`: woken, the timeout, or a signal. */
#define BMDS_FUTEX_WAKE 1u    /**< Wake up to `value` waiters on `word`. */
#define BMDS_FUTEX_REQUEUE 2u /**< Wake up to `value`, move up to `count2` more to wait on `word2`. */

/** @brief `thread_kill` flags. */
#define BMDS_THREAD_WAKE 0x1u /**< Also end the call the thread is blocked in, or its next one (`BMDS_EINTR`). */

/* --- Sockets (devplan/network.md §18) ------------------------------- */

/*
 * Addresses are Linux's `sockaddr` layouts with their length, so musl's
 * structures go to the kernel as they are; option levels and names, and the
 * `BMDS_MSG_*` flags, are Linux's numbers. IPv4 only for now.
 */

/** @brief Address families. */
#define BMDS_AF_UNSPEC 0u /**< `connect` with it forgets a datagram socket's peer. */
#define BMDS_AF_INET 2u   /**< IPv4: `bmds_sockaddr_in_t`. */

/** @brief Socket types. */
#define BMDS_SOCK_STREAM 1u /**< TCP. */
#define BMDS_SOCK_DGRAM 2u  /**< UDP. */
#define BMDS_SOCK_RAW 3u    /**< Raw IP of one protocol (ICMP, 1): received with the IP header. */

/** @brief `socket` and `accept` flags (the new fd's). */
#define BMDS_SOCK_CLOEXEC BMDS_O_CLOEXEC /**< Closed by `bmds_proc_exec`. */

/** @brief `accept` and `connect` flags. */
#define BMDS_SOCK_DONTWAIT 0x1u /**< Don't wait: `-BMDS_EAGAIN`, or `-BMDS_EINPROGRESS` for a connect. */

/** @brief `sendmsg` and `recvmsg` flags, and `bmds_msghdr_t::flags` (Linux's values). */
#define BMDS_MSG_PEEK 0x2u        /**< Receive without taking. */
#define BMDS_MSG_CTRUNC 0x8u      /**< Out: the control messages were cut. */
#define BMDS_MSG_TRUNC 0x20u      /**< In: return a datagram's whole length; out: it was cut. */
#define BMDS_MSG_DONTWAIT 0x40u   /**< Don't wait: `-BMDS_EAGAIN`. */
#define BMDS_MSG_WAITALL 0x100u   /**< TCP: wait until the buffers are full. */
#define BMDS_MSG_NOSIGNAL 0x4000u /**< No `SIGPIPE` when the connection is gone (`-BMDS_EPIPE` still). */
#define BMDS_MSG_MORE 0x8000u     /**< TCP: more follows; don't push yet. */
#define BMDS_MSG_ERRQUEUE 0x2000u /**< Receive from the error queue (send stamps); out: it was. */

/**
 * @brief BMDS's own socket option level (`setsockopt`, `getsockopt`): "BMDS", so no Linux
 *        level can be the same.
 */
#define BMDS_SOL_BMDS 0x424d4453

/**
 * @brief `BMDS_SOL_BMDS` option: a UDP socket's fast path (devplan/network.md §30f). Its
 *        datagrams bypass the IP stack both ways, ahead of bulk traffic; what the fast path
 *        can't send (larger than a frame, or to an address ARP hasn't answered yet) goes the usual
 *        way. The value is an `int` (0 off; otherwise on, with a 1 ms packet time and a depth of 4)
 *        or a `bmds_fastpath_t`. `-BMDS_ENOBUFS` when the real-time flows or their buffers are
 *        taken, `-BMDS_EADDRINUSE` when another fast path has the port, `-BMDS_ENODEV` without
 *        Ethernet, `-BMDS_ENOPROTOOPT` for a socket that isn't UDP.
 */
#define BMDS_SO_FASTPATH 1

/**
 * @brief `BMDS_SO_FASTPATH`'s value in full: set, the fast path on with these; read, its
 *        settings (`depth` 0: off).
 */
typedef struct bmds_fastpath_t {
                uint32_t size;      /**< Set by the caller: `sizeof(bmds_fastpath_t)`. */
                uint32_t packet_us; /**< The shortest time between its packets either way (µs). */
                uint32_t depth;     /**< Datagrams it holds unread, 1-8 (all fast paths' together at most 8). */
} bmds_fastpath_t;

/* --- TLS on a socket (devplan/network.md §35) ---------------------------------------------------
 *
 * `tls_ctl(fd, BMDS_TLS_START, &config)` makes a connected (or connecting) TCP socket a TLS
 * client: the kernel does the handshake, and afterwards read, write, send, recv, poll and shutdown
 * carry plaintext. The session belongs to the open file: a dup'd or inherited fd shares it. */

#define BMDS_TLS_START 1u     /**< `arg`: a `const bmds_tls_config_t *`. Starts the handshake; never waits. */
#define BMDS_TLS_HANDSHAKE 2u /**< `arg`: null (wait), or a `const uint32_t *` of `BMDS_TLS_DONTWAIT`. */
#define BMDS_TLS_INFO 3u      /**< `arg`: a `bmds_tls_info_t *` (its `size` set): the session and its peer. */

/** @brief `BMDS_TLS_HANDSHAKE`'s flag: `-BMDS_EAGAIN` while the handshake runs, rather than waiting. */
#define BMDS_TLS_DONTWAIT 1u

/** @brief `bmds_tls_config_t::flags`: the chain, dates and name aren't checked (`verify` still says). */
#define BMDS_TLS_NO_VERIFY 1u

/**
 * @brief `bmds_tls_config_t::flags` (devplan/network.md §37, appended 2026-11-17): the server's side,
 *        on an accepted socket. `cert` and `key` are the server's; both null, the board's own
 *        certificate (`tls cert` shows it; its key never leaves the kernel). `server_name` is
 *        ignored, `ca` checks client certificates, `alpn` lists the protocols taken. `BMDS_TLS_INFO`'s
 *        peer is the client's certificate, if it gave one.
 */
#define BMDS_TLS_SERVER 2u

/**
 * @brief `bmds_tls_config_t::flags`, with `BMDS_TLS_SERVER` only: a client certificate is asked for
 *        and required, checked against `ca` (needed); with `BMDS_TLS_NO_VERIFY` any is taken and the
 *        program checks `peer_sha256`. A client without one fails with `-BMDS_EKEYREJECTED`.
 */
#define BMDS_TLS_CLIENT_CERT 4u

/**
 * @brief `bmds_tls_config_t::flags`, with `BMDS_TLS_SERVER` only (appended 2026-11-17): a client
 *        certificate is asked for but not required (libtls's `verify_client_optional`); one given
 *        is checked against `ca` (needed; with `BMDS_TLS_NO_VERIFY` any is taken), a bad one failing
 *        with `-BMDS_EKEYREJECTED`. `BMDS_TLS_INFO`'s peer is empty if none came. Not with
 *        `BMDS_TLS_CLIENT_CERT`. A kernel before it answers `-BMDS_EINVAL`.
 */
#define BMDS_TLS_CLIENT_CERT_OPTIONAL 8u

/**
 * @brief How to start TLS (`BMDS_TLS_START`). Everything is copied: the buffers are the
 *        program's again when the call returns. Sizes: `ca` at most 256 KB, `cert` and `key` 16 KB
 *        each, `server_name` 253 bytes, `alpn` 127.
 */
typedef struct bmds_tls_config_t {
                uint32_t       size;        /**< `sizeof(bmds_tls_config_t)`. */
                uint32_t
                        flags; /**< `BMDS_TLS_NO_VERIFY`, `_SERVER`, `_CLIENT_CERT`(`_OPTIONAL`); others `-BMDS_EINVAL`. */
                const char    *server_name; /**< SNI and the name checked; null only with `BMDS_TLS_NO_VERIFY`. */
                const uint8_t *ca;          /**< More trusted roots (PEM, one or more, or a DER); null: none. */
                uint32_t       ca_size;     /**< Its bytes. */
                const uint8_t *cert;        /**< A client certificate (PEM or DER); null: none. */
                uint32_t       cert_size;   /**< Its bytes. */
                const uint8_t *key;         /**< Its private key (PEM or DER, unencrypted); with `cert`. */
                uint32_t       key_size;    /**< Its bytes. */
                const char    *alpn;        /**< Protocols offered, comma separated (`"h2,http/1.1"`); null: none. */
} bmds_tls_config_t;

/** @brief `bmds_tls_info_t::state`. */
#define BMDS_TLS_HANDSHAKING 0u /**< The handshake runs. */
#define BMDS_TLS_OPEN 1u        /**< Records both ways. */
#define BMDS_TLS_FAILED 2u      /**< The handshake or a record failed (`error`). */
#define BMDS_TLS_CLOSED 3u      /**< A read has given the end (`BMDS_TLS_CLEAN_CLOSE` if by close_notify). */

/** @brief `bmds_tls_info_t::verify`: why the certificate was refused, or what `BMDS_TLS_NO_VERIFY` let pass. */
#define BMDS_TLS_VERIFY_EXPIRED 1u       /**< Past its end. */
#define BMDS_TLS_VERIFY_NOT_YET_VALID 2u /**< Before its start. */
#define BMDS_TLS_VERIFY_NAME 4u          /**< For another name. */
#define BMDS_TLS_VERIFY_UNTRUSTED 8u     /**< Not from an authority this system (or `ca`) trusts. */
#define BMDS_TLS_VERIFY_CLOCK 16u        /**< The system clock isn't set: dates can't be checked. */
#define BMDS_TLS_VERIFY_OTHER 32u        /**< Another reason. */

/** @brief `bmds_tls_info_t::flags`: the server ended with close_notify (not just its connection's end). */
#define BMDS_TLS_CLEAN_CLOSE 1u

/** @brief A TLS socket's session and its server's certificate (`BMDS_TLS_INFO`). */
typedef struct bmds_tls_info_t {
                uint32_t size;            /**< `sizeof(bmds_tls_info_t)`. */
                uint32_t state;           /**< `BMDS_TLS_HANDSHAKING`, `_OPEN`, `_FAILED`, `_CLOSED`. */
                int32_t  error;           /**< The errno it failed with (positive, as `SO_ERROR`'s); 0. */
                uint32_t verify;          /**< `BMDS_TLS_VERIFY_*` bits. */
                uint16_t version;         /**< `0x0303` for TLS 1.2; 0 before the handshake's end. */
                uint16_t cipher;          /**< The cipher suite's IANA number; 0 before. */
                uint32_t flags;           /**< `BMDS_TLS_CLEAN_CLOSE`. */
                int64_t  not_before;      /**< The server's certificate: from (Unix seconds). */
                int64_t  not_after;       /**< Until (Unix seconds). */
                uint8_t  peer_sha256[32]; /**< SHA-256 of its DER (IRC's CertFP fingerprint); zeros before. */
                char     cipher_name[48]; /**< `"TLS-ECDHE-RSA-WITH-AES-128-GCM-SHA256"`; "" before. */
                char     alpn[16];        /**< The protocol the server chose; "" none. */
                char     subject[128];    /**< Its subject (`"CN=irc.libera.chat"`). */
                char     issuer[128];     /**< Its issuer. */
} bmds_tls_info_t;

/** @brief `shutdown` sides. */
#define BMDS_SHUT_RD 0u   /**< Receiving: reads end. */
#define BMDS_SHUT_WR 1u   /**< Sending: TCP sends its FIN. */
#define BMDS_SHUT_RDWR 2u /**< Both. */

/** @brief `sock_name`: which address. */
#define BMDS_SOCK_NAME_LOCAL 0u /**< The socket's own (`getsockname`). */
#define BMDS_SOCK_NAME_PEER 1u  /**< The peer's (`getpeername`). */

/** @brief An IPv4 address and port: Linux's `struct sockaddr_in`. */
typedef struct bmds_sockaddr_in_t {
                uint16_t family;  /**< `BMDS_AF_INET`. */
                uint16_t port;    /**< In network order. */
                uint32_t addr;    /**< In network order. */
                uint8_t  zero[8]; /**< Zero. */
} bmds_sockaddr_in_t;

/** @brief A piece of a message: Linux's `struct iovec` (32-bit). */
typedef struct bmds_iovec_t {
                void    *base;   /**< Where it is. */
                uint32_t length; /**< Its bytes. */
} bmds_iovec_t;

/**
 * @brief A message for `sendmsg` and `recvmsg`: Linux's `struct msghdr` with
 *        `size` first. The caller sets `size`; `recvmsg` writes back
 *        `name_length`, `control_length` and `flags`.
 */
typedef struct bmds_msghdr_t {
                uint32_t            size;           /**< Set by the caller: `sizeof(bmds_msghdr_t)`. */
                void               *name;           /**< The address to send to or received from, or NULL. */
                uint32_t            name_length;    /**< Its bytes (in and out). */
                const bmds_iovec_t *iov;            /**< The pieces. */
                uint32_t            iov_count;      /**< How many (at most `BMDS_IOV_MAX`). */
                void               *control;        /**< Control messages (Linux's `cmsghdr`s), or NULL. */
                uint32_t            control_length; /**< Their bytes (in and out). */
                uint32_t            flags;          /**< Out: `BMDS_MSG_TRUNC`, `BMDS_MSG_CTRUNC`. */
} bmds_msghdr_t;

/** @brief The most pieces one message has. */
#define BMDS_IOV_MAX 64u

/** @brief `bmds_net_info_t::flags`. */
#define BMDS_NET_UP 0x1u          /**< Enabled. */
#define BMDS_NET_LINK 0x2u        /**< The link is up (cable in). */
#define BMDS_NET_FULL_DUPLEX 0x4u /**< The link is full duplex. */
#define BMDS_NET_LOOPBACK 0x8u    /**< The loopback interface (`lo`). */
#define BMDS_NET_BROADCAST 0x10u  /**< Has a broadcast address. */
#define BMDS_NET_MULTICAST 0x20u  /**< Joins multicast groups. */

/** @brief `bmds_net_info_t::mode`: how the IPv4 address is found. */
#define BMDS_NET_MODE_DHCP 0u   /**< DHCP. */
#define BMDS_NET_MODE_STATIC 1u /**< Set (`net/ethN/ipv4/address`). */
#define BMDS_NET_MODE_OFF 2u    /**< None. */

/** @brief `bmds_net_info_t::kind` (appended 2026-11-24). */
#define BMDS_NET_KIND_OTHER 0u    /**< Not known. */
#define BMDS_NET_KIND_ETHERNET 1u /**< Wired. */
#define BMDS_NET_KIND_WIFI 2u     /**< Wi-Fi: `rssi` and `network`. */
#define BMDS_NET_KIND_LOOPBACK 3u /**< `lo`. */

/** @brief `bmds_net_info_t::dhcp`: DHCP's state. */
#define BMDS_NET_DHCP_NONE 0u   /**< Not used. */
#define BMDS_NET_DHCP_ASKING 1u /**< Asking (no lease yet, or renewing one lost). */
#define BMDS_NET_DHCP_BOUND 2u  /**< A lease is held. */

/**
 * @brief One network interface's state (`net_info`). The caller sets `size`;
 *        the kernel fills the fields that fit in it. Addresses are IPv4 in
 *        network order; 0 is none.
 */
typedef struct bmds_net_info_t {
                uint32_t size;         /**< Set by the caller: `sizeof(bmds_net_info_t)`. */
                char     name[16];     /**< "eth0", "lo". */
                uint32_t index;        /**< Its interface index (`if_nametoindex`). */
                uint32_t flags;        /**< `BMDS_NET_*`. */
                uint32_t mtu;          /**< Bytes. */
                uint32_t speed_mbps;   /**< The link's speed; 0 with no link. */
                uint8_t  mac[6];       /**< Its hardware address (zero for `lo`). */
                uint8_t  mode;         /**< `BMDS_NET_MODE_*`. */
                uint8_t  dhcp;         /**< `BMDS_NET_DHCP_*`. */
                uint32_t address;      /**< Its IPv4 address. */
                uint32_t netmask;      /**< Its netmask. */
                uint32_t gateway;      /**< Its gateway. */
                uint32_t dhcp_server;  /**< The DHCP server's address. */
                uint32_t lease_s;      /**< The lease's length in seconds. */
                uint32_t lease_left_s; /**< Seconds left of it. */
                uint32_t dns[2];       /**< The DNS servers DHCP gave. */
                uint32_t reserved;     /**< Zero. */
                uint64_t rx_bytes;     /**< Received since boot. */
                uint64_t tx_bytes;     /**< Sent since boot. */
                uint32_t rx_frames;    /**< Frames received. */
                uint32_t tx_frames;    /**< Frames sent. */
                uint32_t rx_errors;    /**< Frames received damaged. */
                uint32_t tx_errors;    /**< Frames that failed to go. */
                uint32_t rx_dropped;   /**< Frames dropped (no buffer). */
                uint32_t tx_dropped;   /**< Frames dropped (the device was busy). */
                /* Appended 2026-11-24 (devplan/network.md §38.4); 120 bytes before. */
                uint8_t kind;         /**< `BMDS_NET_KIND_*`. */
                int8_t  rssi;         /**< Wi-Fi: the signal in dBm while joined (0: not known). */
                uint8_t reserved2[2]; /**< Zero. */
                char    network[36];  /**< Wi-Fi: the network joined or being joined, NUL-terminated ("" none). */
} bmds_net_info_t;

/** @brief `bmds_net_ap_t::security` (appended 2026-11-24). */
#define BMDS_NET_SECURITY_OPEN 0u       /**< None: no passphrase. */
#define BMDS_NET_SECURITY_WEP 1u        /**< WEP. */
#define BMDS_NET_SECURITY_WPA 2u        /**< WPA (TKIP). */
#define BMDS_NET_SECURITY_WPA2 3u       /**< WPA2 personal (or WPA/WPA2): a passphrase. */
#define BMDS_NET_SECURITY_WPA2_WPA3 4u  /**< WPA2 or WPA3 personal: a passphrase. */
#define BMDS_NET_SECURITY_WPA3 5u       /**< WPA3 personal (SAE): a passphrase. */
#define BMDS_NET_SECURITY_ENTERPRISE 6u /**< 802.1X: not joined by a passphrase. */
#define BMDS_NET_SECURITY_OTHER 7u      /**< Something else (WAPI, OWE, DPP). */

/**
 * @brief An access point a scan found (`net_scan`, appended 2026-11-24, devplan/network.md §38.4).
 *        The caller sets the first one's `size`: every entry is that many bytes apart, and the
 *        kernel fills the fields that fit in each.
 */
typedef struct bmds_net_ap_t {
                uint32_t size;        /**< Set by the caller (the first's): `sizeof(bmds_net_ap_t)`. */
                char     network[36]; /**< Its network's name (SSID), NUL-terminated ("": hidden). */
                uint8_t  bssid[6];    /**< The access point's address. */
                uint8_t  channel;     /**< Its channel. */
                int8_t   rssi;        /**< Its signal in dBm. */
                uint8_t  security;    /**< `BMDS_NET_SECURITY_*`. */
                uint8_t  reserved[3]; /**< Zero. */
} bmds_net_ap_t;

/** @brief `bmds_power_info_t::flags` (appended 2026-11-24, devplan/power.md §2). */
#define BMDS_POWER_BATTERY 0x1u        /**< The board has a battery, and it reads. */
#define BMDS_POWER_CHARGING 0x2u       /**< The battery is charging. */
#define BMDS_POWER_CHARGE_ENABLED 0x4u /**< Its charger is allowed to charge (`power/charge`). */

/** @brief `bmds_power_info_t::source`: where the power comes from. */
#define BMDS_POWER_SOURCE_UNKNOWN 0u  /**< Not known (no battery reading). */
#define BMDS_POWER_SOURCE_BATTERY 1u  /**< The battery. */
#define BMDS_POWER_SOURCE_EXTERNAL 2u /**< External power (USB): the battery charges or rests. */

/**
 * @brief The board's power (`power_info`, appended 2026-11-24): its battery, where its power
 *        comes from, its charger. The caller sets `size`; the kernel fills the fields that fit.
 */
typedef struct bmds_power_info_t {
                uint32_t size;        /**< Set by the caller: `sizeof(bmds_power_info_t)`. */
                uint32_t flags;       /**< `BMDS_POWER_*`. */
                uint8_t  source;      /**< `BMDS_POWER_SOURCE_*`. */
                uint8_t  percent;     /**< The charge, estimated from its voltage (0-100). */
                uint8_t  reserved[2]; /**< Zero. */
                int32_t  millivolts;  /**< The battery's voltage. */
                int32_t  milliamps;   /**< Its current: out of it positive, into it (charging) negative. */
                uint32_t charge_ma;   /**< The charger's current as set (0: none). */
                uint32_t changes;     /**< Changes since boot (as `power_watch` counts them). */
} bmds_power_info_t;

/**
 * @brief A motion sensor's stream (appended 2026-11-24, `devplan/imu.md` §3): `/dev/imu0` (and
 *        `/dev/imu`, the first), opened to read, each open its own stream. A read gives whole
 *        `bmds_imu_sample_t` records (waiting for at least one; `O_NONBLOCK`: what is there, or
 *        `BMDS_EAGAIN`); `io_poll` is readable at `wake_records`. A full ring drops its oldest.
 *        Samples are in SI units, in the panel's fixed frame: x to the right and y up the panel as
 *        it is natively held, z out of the screen towards the viewer (right-handed). At rest the
 *        accelerometer reads the push of what holds it up: face up, z = +9.8 m/s². The screen's
 *        rotation now is in `bmds_imu_status_t::rotation`, for a program that turns the frame.
 *        Opening fails with `BMDS_ENODEV` where the board has no motion sensor.
 */
typedef struct bmds_imu_config_t {
                uint32_t size;         /**< Set by the caller: `sizeof(bmds_imu_config_t)`. */
                uint32_t rate;         /**< Samples a second: 25, 50, 100, 200 or 400 (others rounded up; 0: 100). */
                uint32_t accel_range;  /**< g: 2, 4, 8 or 16 (others rounded up; 0: 4). */
                uint32_t gyro_range;   /**< Degrees a second: 125, 250, 500, 1000 or 2000 (0: 1000). */
                uint32_t ring_records; /**< The ring (0: a second's). */
                uint32_t wake_records; /**< `io_poll`'s readable mark (0: a tenth of a second's). */
                uint32_t flags;        /**< `BMDS_IMU_ACCEL`, `BMDS_IMU_GYRO` (0: both). */
} bmds_imu_config_t;

#define BMDS_IMU_ACCEL 0x1u /**< The accelerometer's `accel` (else zeros). */
#define BMDS_IMU_GYRO 0x2u  /**< The gyroscope's `gyro` (else zeros). */

/** @brief A sample (`read()` on `/dev/imuN`). */
typedef struct bmds_imu_sample_t {
                int64_t  ns;       /**< `BMDS_CLOCK_MONOTONIC` when it was taken. */
                float    accel[3]; /**< m/s², the panel's frame (see `bmds_imu_config_t`). */
                float    gyro[3];  /**< rad/s, the same frame, counter-clockwise positive about each axis. */
                float    celsius;  /**< The sensor's temperature. */
                uint32_t flags;    /**< 0. */
} bmds_imu_sample_t;

/** @brief `bmds_imu_status_t::chip`. */
#define BMDS_IMU_CHIP_BMI270 1u /**< Bosch BMI270. */

/** @brief A motion stream now (`imu_status`). */
typedef struct bmds_imu_status_t {
                uint32_t size;        /**< Set by the caller: `sizeof(bmds_imu_status_t)`. */
                uint32_t chip;        /**< `BMDS_IMU_CHIP_...`. */
                uint32_t rate;        /**< The stream's samples a second. */
                uint32_t chip_rate;   /**< The sensor's (the fastest any stream asks; this one gets every Nth). */
                uint32_t accel_range; /**< The sensor's range now, g (the widest asked). */
                uint32_t gyro_range;  /**< Degrees a second. */
                uint32_t queued;      /**< Records waiting to be read. */
                uint32_t dropped;     /**< Records dropped, the ring full, since it was configured. */
                uint64_t delivered;   /**< Records read since it was configured. */
                uint32_t rotation;    /**< The screen's rotation now, degrees clockwise (0, 90, 180, 270). */
                uint32_t flags;       /**< As configured. */
} bmds_imu_status_t;

/**
 * @brief The filesystem a path is on (`fs_info`, appended 2026-10-11, slot 111): what `statfs`
 *        and `df` show. The caller sets `size`; the kernel fills the fields that fit in it.
 */
typedef struct bmds_fs_info_t {
                uint32_t size;        /**< Set by the caller: `sizeof(bmds_fs_info_t)`. */
                uint32_t block_bytes; /**< Its allocation unit (FAT's cluster, littlefs' block). */
                uint64_t total_bytes; /**< Its data area. */
                uint64_t free_bytes;  /**< Free now. */
                char     type[16];    /**< "FAT12", "FAT16", "FAT32", "exFAT", "littlefs". */
} bmds_fs_info_t;

/** @brief `crypto`'s algorithms (appended 2026-10-11, slot 112; devplan/network.md §26). */
#define BMDS_CRYPTO_AES_ECB_ENCRYPT 1u /**< AES, each block alone. */
#define BMDS_CRYPTO_AES_ECB_DECRYPT 2u /**< AES, each block alone, deciphered. */
#define BMDS_CRYPTO_AES_CBC_ENCRYPT 3u /**< AES-CBC; `state`: the IV, then the last block out. */
#define BMDS_CRYPTO_AES_CBC_DECRYPT 4u /**< AES-CBC deciphered; `state`: the IV, then the last block in. */
#define BMDS_CRYPTO_AES_CTR 5u         /**< AES-CTR; `state`: a 128-bit big-endian counter. */
#define BMDS_CRYPTO_SHA1 16u           /**< SHA-1's compression of whole 64-byte blocks. */
#define BMDS_CRYPTO_SHA256 17u         /**< SHA-256's (so SHA-224's) of whole 64-byte blocks. */
#define BMDS_CRYPTO_SHA512 18u         /**< SHA-512's (so SHA-384's) of whole 128-byte blocks. */

/**
 * @brief One `crypto` call (appended 2026-10-11, slot 112): the chip's AES or SHA engine over
 *        whole blocks. Every call carries its key and state; the kernel keeps neither. The
 *        caller sets `size`.
 */
typedef struct bmds_crypto_op_t {
                uint32_t    size;      /**< Set by the caller: `sizeof(bmds_crypto_op_t)`. */
                uint32_t    algorithm; /**< A `BMDS_CRYPTO_...` algorithm. */
                const void *key;       /**< AES: the key. SHA: unused. */
                uint32_t    key_bytes; /**< AES: 16 or 32 (the engine has no AES-192). */
                void       *state;     /**< AES-CBC: the IV; AES-CTR: the first block's counter;
                                            SHA: the chaining value as the digest is written (20, 32
                                            or 64 bytes, the words big-endian). Replaced by the
                                            value for the next call; AES-ECB: unused. */
                const void *in;        /**< The input: `length` bytes. */
                void       *out;       /**< AES: the output, `length` bytes (may be `in`). SHA: unused. */
                uint32_t    length;    /**< Bytes: a multiple of the block (16; SHA 64, SHA-512 128). */
} bmds_crypto_op_t;

/** @brief Scheduling policies (`sched`, appended 2026-10-12, slot 113; Linux's numbers). */
#define BMDS_SCHED_OTHER 0u /**< The normal priority, time-shared. */
#define BMDS_SCHED_FIFO 1u  /**< Real time at `priority` 1-99. */
#define BMDS_SCHED_RR 2u    /**< Real time at `priority` 1-99, round robin (as `FIFO`: see `sched`). */
#define BMDS_SCHED_BATCH 3u /**< As `OTHER`. */
#define BMDS_SCHED_IDLE 5u  /**< Below `OTHER`: runs on the time normal threads leave (2026-11-07; as `OTHER` before). */
/** @brief Or'ed into a policy: threads and processes it starts begin as `OTHER`. */
#define BMDS_SCHED_RESET_ON_FORK 0x40000000u

/** @brief Real-time priorities (`FIFO`, `RR`); 0 for the others. */
#define BMDS_SCHED_PRIORITY_MIN 1u
#define BMDS_SCHED_PRIORITY_MAX 99u

/** @brief `sched` operations. */
#define BMDS_SCHED_GET 0u   /**< Fills `param` in. */
#define BMDS_SCHED_SET 1u   /**< Sets `policy` (with `BMDS_SCHED_RESET_ON_FORK`) and `priority`. */
#define BMDS_SCHED_YIELD 2u /**< Lets threads of its priority run (`tid` 0, `param` NULL). */
/**
 * @brief Keeps the calling thread (`tid` 0 or its own) on the cores in `param->cores` (appended
 *        2026-10-15): one core, or all of them. A thread is pinned to one core for good the first
 *        time it uses floating point (or the vector unit); until then it may choose (and is moved
 *        there), after only its own core succeeds (`BMDS_EINVAL` otherwise). All the cores: a
 *        no-op, where it may still run anywhere. `sched_setaffinity` and `pthread_setaffinity_np`.
 */
#define BMDS_SCHED_PIN 3u

/**
 * @brief A thread's scheduling (`sched`, appended 2026-10-12, slot 113). The caller sets
 *        `size`; `BMDS_SCHED_SET` reads `policy` and `priority`, `BMDS_SCHED_GET` fills the
 *        fields that fit in it.
 */
typedef struct bmds_sched_t {
                uint32_t size;            /**< Set by the caller: `sizeof(bmds_sched_t)`. */
                uint32_t policy;          /**< `BMDS_SCHED_...`, with `BMDS_SCHED_RESET_ON_FORK`. */
                uint32_t priority;        /**< 1-99 for `FIFO` and `RR`, else 0. */
                uint32_t cores;           /**< The cores it may run on, a bit each. */
                int32_t  core;            /**< The core it runs on (or last ran on). */
                uint32_t kernel_priority; /**< The kernel priority it runs at now. */
                uint32_t throttled;       /**< Times its real-time priority was held back (95 %), in all. */
                uint32_t flags;           /**< 0. */
} bmds_sched_t;

/** @brief `bmds_speak_config_t::flags` (appended 2026-10-12, slot 114): the text's markup obeyed. */
#define BMDS_SPEAK_MARKUP 0x1000u

/** @brief The longest voice name, its NUL included (`bmds_speak_info_t::voice`). */
#define BMDS_SPEAK_VOICE_MAX 32u

/**
 * @brief Text to speech (`audio_speak`, appended 2026-10-12, slots 114-115, `devplan/speech.md`):
 *        UTF-8 text written to the fd, samples read from it. Speed and pitch are percent of the
 *        voice's, volume of the loudest level that doesn't clip (over about 115, peaks can); Pico's markup in the text (`<speed level='200'>`,
 *        `<break time='300ms'/>`, `<spell>`...) is read as text unless `BMDS_SPEAK_MARKUP`.
 */
typedef struct bmds_speak_config_t {
                uint32_t    size;   /**< Set by the caller: `sizeof(bmds_speak_config_t)`. */
                uint32_t    flags;  /**< `BMDS_O_CLOEXEC`, `BMDS_SPEAK_MARKUP`, or 0. */
                const char *voice;  /**< A voice's name (`"en-US"`; `say -v ?` lists them); NULL: `speech/voice`. */
                uint32_t    speed;  /**< 20 to 500 (0: 100). */
                uint32_t    pitch;  /**< 50 to 200 (0: 100). */
                uint32_t    volume; /**< 1 to 500 (0: 100: as loud as it gets without clipping). */
} bmds_speak_config_t;

/** @brief A speech fd's state (`audio_speak_info`). */
typedef struct bmds_speak_info_t {
                uint32_t size;                        /**< Set by the caller: `sizeof(bmds_speak_info_t)`. */
                uint32_t rate;                        /**< Its samples' rate: 16000. */
                uint32_t channels;                    /**< 1. */
                uint32_t format;                      /**< `BMDS_AUDIO_S16LE`. */
                uint64_t frames;                      /**< Samples read so far. */
                uint32_t speed;                       /**< As configured (100 for 0). */
                uint32_t pitch;                       /**< As configured. */
                uint32_t volume;                      /**< As configured. */
                uint32_t flags;                       /**< `BMDS_SPEAK_MARKUP` if configured. */
                char     voice[BMDS_SPEAK_VOICE_MAX]; /**< The voice's name. */
} bmds_speak_info_t;

/** @brief `ptp_ctl` operations on a PTP clock's fd (`/dev/ptp0`: an Ethernet device's 1588 clock). */
#define BMDS_PTP_TIME 0u     /**< `int64_t *`: reads it, ns since 1970 on PTP's timescale (TAI). */
#define BMDS_PTP_CAPS 1u     /**< `bmds_ptp_caps_t *`: what it can do. */
#define BMDS_PTP_OFFSET 2u   /**< `bmds_ptp_offset_t *`: readings of it between two of a system clock. */
#define BMDS_PTP_SET 3u      /**< `const int64_t *`: sets it. */
#define BMDS_PTP_STEP 4u     /**< `const int64_t *`: adds to it (negative: takes away) in one update. */
#define BMDS_PTP_GET_FREQ 5u /**< `int64_t *`: its frequency correction, parts per trillion. */
#define BMDS_PTP_SET_FREQ 6u /**< `const int64_t *`: sets it (the clock rounds to its own step). */

/** @brief `bmds_ptp_caps_t::flags`. */
#define BMDS_PTP_CAP_PPS 0x1u /**< A pulse on `pps_pin` rises on each of its seconds. */

/** @brief A PTP clock's capabilities (`BMDS_PTP_CAPS`). */
typedef struct bmds_ptp_caps_t {
                uint32_t size;        /**< Set by the caller: `sizeof(bmds_ptp_caps_t)`. */
                uint32_t max_adj_ppb; /**< The largest frequency correction taken, parts per billion. */
                uint32_t flags;       /**< `BMDS_PTP_CAP_...`. */
                int32_t  pps_pin;     /**< The PPS output's GPIO, or -1. */
                uint32_t index;       /**< N of `/dev/ptpN`. */
                uint32_t reserved;    /**< Zero. */
} bmds_ptp_caps_t;

/** @brief The most readings `BMDS_PTP_OFFSET` takes at once (Linux's `PTP_MAX_SAMPLES`). */
#define BMDS_PTP_MAX_SAMPLES 25u

/** @brief Readings of a PTP clock between two of a system clock (`BMDS_PTP_OFFSET`). */
typedef struct bmds_ptp_offset_t {
                uint32_t size;     /**< Set by the caller: `sizeof(bmds_ptp_offset_t)`. */
                uint32_t clock;    /**< The system clock read: `BMDS_CLOCK_REALTIME`, `_MONOTONIC` or `_TAI`. */
                uint32_t count;    /**< In: readings wanted, 1 to `BMDS_PTP_MAX_SAMPLES`. Out: taken. */
                uint32_t reserved; /**< Zero. */
                int64_t samples[BMDS_PTP_MAX_SAMPLES][3]; /**< ns: the system clock, the PTP clock, the system clock. */
} bmds_ptp_offset_t;

/*
 * GPIO (slot 139, appended 2026-11-20, devplan/io.md §3.9): `/dev/gpiochip0`, the chip's pads,
 * operated on by `gpio_ctl`. Linux's GPIO character device (`linux/gpio.h`) is carried out on it by
 * the SDK's `ioctl()`; the `BMDS_GPIO_PIN...` and `BMDS_GPIO_CONNECTOR...` operations add what
 * Linux has no words for: each pad's class and holder, what the IO_MUX and the GPIO matrix route
 * through it, its level without taking it, and the board's connectors.
 */

/** @brief `gpio_ctl` operations on a GPIO chip's fd (`/dev/gpiochip0`). */
#define BMDS_GPIO_CHIP_INFO 0u     /**< `bmds_gpio_chip_info_t *`: the chip. */
#define BMDS_GPIO_LINE_INFO 1u     /**< `bmds_gpio_line_info_t *` (`offset` set): a line, as Linux says it. */
#define BMDS_GPIO_PINS 2u          /**< `bmds_gpio_pins_t *`: pads' state; returns how many were read. */
#define BMDS_GPIO_PIN_DETAIL 3u    /**< `bmds_gpio_pin_detail_t *` (`offset` set): one pad, every detail. */
#define BMDS_GPIO_CONNECTOR 4u     /**< `bmds_gpio_connector_t *` (`index` set): a connector of the board's. */
#define BMDS_GPIO_CONNECTOR_PIN 5u /**< `bmds_gpio_connector_pin_t *` (`connector`, `pin` set): one of its pins. */
#define BMDS_GPIO_EDGES                                                                                                \
        6u /**< `bmds_gpio_edges_t *` (`offset`, `after` set): a watched pad's edges; returns how many (appended 2026-11-20). */
/* Line requests (appended 2026-11-20, devplan/io.md §12.1): Linux's GPIO v2 line fd. */
#define BMDS_GPIO_LINE_REQUEST                                                                                         \
        7u /**< On the chip fd: `bmds_gpio_line_request_t *`; returns the line fd (also in `fd`). */
#define BMDS_GPIO_LINE_CONFIG 8u      /**< On a line fd: `bmds_gpio_line_set_config_t *`: every line set up again. */
#define BMDS_GPIO_LINE_GET_VALUES 9u  /**< On a line fd: `bmds_gpio_line_values_t *` (`mask` set): the lines' values. */
#define BMDS_GPIO_LINE_SET_VALUES 10u /**< On a line fd: `bmds_gpio_line_values_t *`: outputs set. */
/* Line info watched (appended 2026-11-20, devplan/io.md §12.3): reading the chip fd gives `bmds_gpio_line_info_changed_t`s. */
#define BMDS_GPIO_LINE_WATCH                                                                                           \
        11u /**< On the chip fd: `bmds_gpio_line_info_t *` (`offset` set): as `LINE_INFO`, then its changes told. */
#define BMDS_GPIO_LINE_UNWATCH 12u /**< On the chip fd: `bmds_gpio_line_unwatch_t *`: its changes no longer told. */

/** @brief Room for a GPIO chip's or line's name (Linux's `GPIO_MAX_NAME_SIZE`), NUL included. */
#define BMDS_GPIO_NAME_MAX 32u

/** @brief A GPIO chip (`BMDS_GPIO_CHIP_INFO`). */
typedef struct bmds_gpio_chip_info_t {
                uint32_t size;                     /**< Set by the caller: `sizeof(bmds_gpio_chip_info_t)`. */
                uint32_t lines;                    /**< Its lines (pads): offsets 0 to `lines` - 1, the GPIO numbers. */
                uint32_t connectors;               /**< The board's connectors (`BMDS_GPIO_CONNECTOR`). */
                uint32_t index;                    /**< N of `/dev/gpiochipN`. */
                char     name[BMDS_GPIO_NAME_MAX]; /**< `gpiochip0`. */
                char     label[BMDS_GPIO_NAME_MAX]; /**< The chip: `ESP32-P4`. */
                char     board[64];                 /**< The board's name. */
} bmds_gpio_chip_info_t;

/** @brief `bmds_gpio_line_info_t::flags`: Linux's `GPIO_V2_LINE_FLAG_...`, bit for bit. */
#define BMDS_GPIO_LINE_USED 0x1ull             /**< Held (by a driver or a program), or wired to something fixed. */
#define BMDS_GPIO_LINE_ACTIVE_LOW 0x2ull       /**< Active low. */
#define BMDS_GPIO_LINE_INPUT 0x4ull            /**< An input. */
#define BMDS_GPIO_LINE_OUTPUT 0x8ull           /**< An output. */
#define BMDS_GPIO_LINE_EDGE_RISING 0x10ull     /**< Rising edges are watched. */
#define BMDS_GPIO_LINE_EDGE_FALLING 0x20ull    /**< Falling edges are watched. */
#define BMDS_GPIO_LINE_OPEN_DRAIN 0x40ull      /**< Open drain. */
#define BMDS_GPIO_LINE_OPEN_SOURCE 0x80ull     /**< Open source. */
#define BMDS_GPIO_LINE_BIAS_PULL_UP 0x100ull   /**< Pulled up. */
#define BMDS_GPIO_LINE_BIAS_PULL_DOWN 0x200ull /**< Pulled down. */
#define BMDS_GPIO_LINE_BIAS_DISABLED 0x400ull  /**< Neither pull. */
#define BMDS_GPIO_LINE_EVENT_CLOCK_REALTIME                                                                            \
        0x800ull /**< Edges stamped with CLOCK_REALTIME (a request's; appended 2026-11-20). */
#define BMDS_GPIO_LINE_EVENT_CLOCK_HTE 0x1000ull /**< A hardware timestamp engine's (none: `-BMDS_ENOTSUP`). */

/** @brief A line as Linux describes it (`BMDS_GPIO_LINE_INFO`; Linux's `gpio_v2_line_info`). */
typedef struct bmds_gpio_line_info_t {
                uint32_t size;                         /**< Set by the caller: `sizeof(bmds_gpio_line_info_t)`. */
                uint32_t offset;                       /**< Set by the caller: the line (its GPIO number). */
                uint64_t flags;                        /**< `BMDS_GPIO_LINE_...`. */
                uint32_t debounce_us;                  /**< Its debounce period, or 0. */
                uint32_t reserved;                     /**< Zero. */
                char     name[BMDS_GPIO_NAME_MAX];     /**< The board's name for it, else `GPIO14`. */
                char     consumer[BMDS_GPIO_NAME_MAX]; /**< Who holds it (`eth0`), or "". */
} bmds_gpio_line_info_t;

/** @brief `bmds_gpio_pin_t::pin_class`: who may change the pad (devplan/io.md §3.2). */
#define BMDS_GPIO_CLASS_FREE 0u   /**< Nobody holds it, and the board leaves it to the user. */
#define BMDS_GPIO_CLASS_FIXED 1u  /**< The board wires it to something a change would break. */
#define BMDS_GPIO_CLASS_SYSTEM 2u /**< A driver holds it, or the board wires it to an on-board device. */
#define BMDS_GPIO_CLASS_USER 3u   /**< The user holds it (a setup, a program's line). */

/** @brief `bmds_gpio_pin_t::flags`. */
#define BMDS_GPIO_PIN_INPUT 0x1u  /**< Its input buffer is on. */
#define BMDS_GPIO_PIN_OUTPUT 0x2u /**< Its output driver is on. */
#define BMDS_GPIO_PIN_PERIPHERAL                                                                                       \
        0x4u /**< A peripheral drives it (an IO_MUX function, or its matrix signal's enable). */
#define BMDS_GPIO_PIN_OPEN_DRAIN 0x8u /**< Open drain. */
#define BMDS_GPIO_PIN_PULL_UP 0x10u   /**< The weak pull-up is on. */
#define BMDS_GPIO_PIN_PULL_DOWN 0x20u /**< The weak pull-down is on. */
#define BMDS_GPIO_PIN_LP_IO 0x40u     /**< The LP IO domain has it (its level is the LP core's). */
#define BMDS_GPIO_PIN_STRAPPING 0x80u /**< A strapping pin: read at reset. */
#define BMDS_GPIO_PIN_FORCED 0x100u   /**< Taken with force from its holder (devplan/io.md §3.3). */
#define BMDS_GPIO_PIN_EDGES                                                                                            \
        0x200u /**< Its edges are watched (`io/gpio`): `BMDS_GPIO_EDGES` reads them (appended 2026-11-20). */

/**
 * @brief One pad's state, as a table of every pad shows it (`BMDS_GPIO_PINS`): its numbers and
 *        flags, and its words made by the system (the chip's signal names, the board's labels).
 */
typedef struct bmds_gpio_pin_t {
                uint32_t offset;    /**< Its line: the GPIO number. */
                uint32_t flags;     /**< `BMDS_GPIO_PIN_...`. */
                uint8_t  pin_class; /**< `BMDS_GPIO_CLASS_...`. */
                char     level;     /**< `1`, `0`; `-` (neither input nor output on), `?` (the LP IO domain's). */
                uint8_t  function;  /**< The IO_MUX function selected. */
                uint8_t  drive;     /**< Drive strength, 0 (weakest) to 3. */
                char     name[8];   /**< `GPIO14`. */
                char     owner[16]; /**< Who holds it (`eth0`), or "". */
                char     use[32];   /**< Its holder's use of it (`RMII TXD1`), else the board's label, or "". */
                char     route
                        [48]; /**< What drives and reads it: `GPIO`, `UART0_TXD (IO_MUX)`, `I2C0_SDA`, `LP IO`, `-`. */
                char direction[12]; /**< `in`, `out`, `in/out`, `periph`, `-`; `,od` after for open drain. */
                char pull[8];       /**< `up`, `down`, `up+down`, `-`. */
                char where[16];     /**< The connector pin it is brought out to (`UEXT.3`), or "". */
} bmds_gpio_pin_t;

/** @brief Pads' state (`BMDS_GPIO_PINS`): `count` from `first`, one read of the chip for all. */
typedef struct bmds_gpio_pins_t {
                uint32_t         size;     /**< Set by the caller: `sizeof(bmds_gpio_pins_t)`. */
                uint32_t         first;    /**< The first pad's offset. */
                uint32_t         count;    /**< Room in `pins`; fewer are read past the last pad. */
                uint32_t         pin_size; /**< `sizeof(bmds_gpio_pin_t)` as the caller has it. */
                bmds_gpio_pin_t *pins;     /**< Where they go. */
                uint32_t         reserved; /**< Zero. */
} bmds_gpio_pins_t;

/** @brief The most lines `BMDS_GPIO_PIN_DETAIL` gives. */
#define BMDS_GPIO_DETAIL_MAX 24u

/** @brief One line of a pad's details: `Functions`, `0 GPIO35_0 *1 GPIO 2 SPI2_IO5 ...`. */
typedef struct bmds_gpio_detail_line_t {
                char label[16]; /**< What it is: `Board`, `Owner`, `Route`, `Output`... */
                char text[112]; /**< Its words. */
} bmds_gpio_detail_line_t;

/** @brief Everything about one pad (`BMDS_GPIO_PIN_DETAIL`), as `io pin N` prints it. */
typedef struct bmds_gpio_pin_detail_t {
                uint32_t                size;     /**< Set by the caller: `sizeof(bmds_gpio_pin_detail_t)`. */
                uint32_t                offset;   /**< Set by the caller: the pad. */
                uint32_t                count;    /**< The lines given. */
                uint32_t                reserved; /**< Zero. */
                bmds_gpio_detail_line_t lines[BMDS_GPIO_DETAIL_MAX]; /**< In the order shown. */
} bmds_gpio_pin_detail_t;

/** @brief One edge of a watched pad (`BMDS_GPIO_EDGES`). */
typedef struct bmds_gpio_edge_t {
                int64_t  time_ns;  /**< When: ns since boot (`CLOCK_MONOTONIC`'s). */
                uint32_t seq;      /**< Its number on the pad: 1 the first since its watch began. */
                uint8_t  rising;   /**< 1 rising, 0 falling. */
                uint8_t  level;    /**< The level read just after it. */
                uint16_t reserved; /**< Zero. */
} bmds_gpio_edge_t;

/**
 * @brief A watched pad's edges (`BMDS_GPIO_EDGES`, appended 2026-11-20): those numbered after
 *        `after`, the oldest first, as many as `count` has room for; the ring keeps 64, so a
 *        reader falling further behind is told how many it lost.
 */
typedef struct bmds_gpio_edges_t {
                uint32_t          size;      /**< Set by the caller: `sizeof(bmds_gpio_edges_t)`. */
                uint32_t          offset;    /**< Set by the caller: the pad. */
                uint32_t          after;     /**< Set by the caller: the last number seen (0: all kept). */
                uint32_t          count;     /**< Room in `edges`. */
                uint32_t          next;      /**< Out: the number to give as `after` next time. */
                uint32_t          lost;      /**< Out: edges gone before they were read. */
                uint32_t          edge_size; /**< `sizeof(bmds_gpio_edge_t)` as the caller has it. */
                bmds_gpio_edge_t *edges;     /**< Where they go. */
} bmds_gpio_edges_t;

/** @brief `bmds_gpio_connector_t::flags`. */
#define BMDS_GPIO_CONNECTOR_FITTED 0x1u /**< The header is fitted (else a footprint only). */

/** @brief A connector the board brings pads out to (`BMDS_GPIO_CONNECTOR`). */
typedef struct bmds_gpio_connector_t {
                uint32_t size;            /**< Set by the caller: `sizeof(bmds_gpio_connector_t)`. */
                uint32_t index;           /**< Set by the caller: 0 to `connectors` - 1. */
                uint32_t pins;            /**< Its pins. */
                uint32_t columns;         /**< Pins across a row: pin 1 first, across. */
                uint32_t flags;           /**< `BMDS_GPIO_CONNECTOR_...`. */
                uint32_t reserved;        /**< Zero. */
                char     name[16];        /**< Its silkscreen name: `UEXT`. */
                char     description[64]; /**< What it is, for people. */
} bmds_gpio_connector_t;

/** @brief One pin of a connector (`BMDS_GPIO_CONNECTOR_PIN`). */
typedef struct bmds_gpio_connector_pin_t {
                uint32_t size;      /**< Set by the caller: `sizeof(bmds_gpio_connector_pin_t)`. */
                uint32_t connector; /**< Set by the caller: the connector's index. */
                uint32_t pin;       /**< Set by the caller: 0 for pin 1. */
                int32_t  gpio;      /**< The pad on it, or -1 (a supply or another signal). */
                char     label[16]; /**< For a pin without a pad: `3.3V`, `GND`, `EN`; else "". */
} bmds_gpio_connector_pin_t;

/** @brief The most lines a request takes, and attributes a config has (Linux's). */
#define BMDS_GPIO_LINES_MAX 64u
#define BMDS_GPIO_LINE_ATTRS_MAX 10u

/** @brief `bmds_gpio_line_attr_t::id` (Linux's `GPIO_V2_LINE_ATTR_ID_...`). */
#define BMDS_GPIO_LINE_ATTR_FLAGS 1u         /**< `value`: `BMDS_GPIO_LINE_...` flags. */
#define BMDS_GPIO_LINE_ATTR_OUTPUT_VALUES 2u /**< `value`: a bit per line of the request. */
#define BMDS_GPIO_LINE_ATTR_DEBOUNCE 3u      /**< `value`: µs, up to 1,000,000. */

/** @brief A line attribute: Linux's `gpio_v2_line_attribute`. */
typedef struct bmds_gpio_line_attr_t {
                uint32_t id;      /**< `BMDS_GPIO_LINE_ATTR_...`. */
                uint32_t padding; /**< Zero. */
                uint64_t value;   /**< Flags, output values or debounce µs. */
} bmds_gpio_line_attr_t;

/** @brief An attribute and the lines it is for: Linux's `gpio_v2_line_config_attribute`. */
typedef struct bmds_gpio_line_config_attr_t {
                bmds_gpio_line_attr_t attr;
                uint64_t              mask; /**< A bit per line of the request. */
} bmds_gpio_line_config_attr_t;

/**
 * @brief A request's config: Linux's `gpio_v2_line_config`, the same layout. A line's flags are
 *        the first flags attribute whose mask has it, else `flags`; checked as Linux checks them.
 */
typedef struct bmds_gpio_line_config_t {
                uint64_t                     flags;      /**< `BMDS_GPIO_LINE_...` but `USED`. */
                uint32_t                     num_attrs;  /**< Attributes in `attrs`. */
                uint32_t                     padding[5]; /**< Zero. */
                bmds_gpio_line_config_attr_t attrs[BMDS_GPIO_LINE_ATTRS_MAX];
} bmds_gpio_line_config_t;

/**
 * @brief A line request (`BMDS_GPIO_LINE_REQUEST` on the chip fd): its lines claimed for
 *        `consumer` and set up, a line fd back. A line anybody holds is `-BMDS_EBUSY`.
 */
typedef struct bmds_gpio_line_request_t {
                uint32_t                size;      /**< Set by the caller: `sizeof(bmds_gpio_line_request_t)`. */
                uint32_t                num_lines; /**< Lines in `offsets`, 1 to `BMDS_GPIO_LINES_MAX`. */
                uint32_t                offsets[BMDS_GPIO_LINES_MAX]; /**< The lines (GPIO numbers), each once. */
                char                    consumer[BMDS_GPIO_NAME_MAX]; /**< Who holds them (`gpioset`), or "". */
                bmds_gpio_line_config_t config;
                uint32_t                event_buffer_size; /**< Edges kept (0: 16 a line), up to 1024. */
                uint32_t                flags;             /**< Zero (the fd is close-on-exec, as Linux's). */
                int32_t                 fd;                /**< Out: the line fd. */
                uint32_t                reserved;          /**< Zero. */
} bmds_gpio_line_request_t;

/** @brief A line fd's config again (`BMDS_GPIO_LINE_CONFIG`). */
typedef struct bmds_gpio_line_set_config_t {
                uint32_t                size;     /**< Set by the caller: `sizeof(bmds_gpio_line_set_config_t)`. */
                uint32_t                reserved; /**< Zero. */
                bmds_gpio_line_config_t config;
} bmds_gpio_line_set_config_t;

/** @brief Lines' values by mask (`BMDS_GPIO_LINE_GET_VALUES`, `_SET_VALUES`), active low applied. */
typedef struct bmds_gpio_line_values_t {
                uint32_t size;     /**< Set by the caller: `sizeof(bmds_gpio_line_values_t)`. */
                uint32_t reserved; /**< Zero. */
                uint64_t bits;     /**< A bit per line of the request: its value. */
                uint64_t mask;     /**< The lines asked for, or set. */
} bmds_gpio_line_values_t;

/** @brief A line no longer watched (`BMDS_GPIO_LINE_UNWATCH`). */
typedef struct bmds_gpio_line_unwatch_t {
                uint32_t size;   /**< Set by the caller: `sizeof(bmds_gpio_line_unwatch_t)`. */
                uint32_t offset; /**< The line. */
} bmds_gpio_line_unwatch_t;

/** @brief A line as Linux lays it out (`gpio_v2_line_info`), inside a change record. */
typedef struct bmds_gpio_line_info_v2_t {
                char                  name[BMDS_GPIO_NAME_MAX];     /**< The board's name for it. */
                char                  consumer[BMDS_GPIO_NAME_MAX]; /**< Who holds it, or "". */
                uint32_t              offset;                       /**< The line. */
                uint32_t              num_attrs;                    /**< Attributes in `attrs` (a debounce). */
                uint64_t              flags;                        /**< `BMDS_GPIO_LINE_...`. */
                bmds_gpio_line_attr_t attrs[BMDS_GPIO_LINE_ATTRS_MAX];
                uint32_t              padding[4]; /**< Zero. */
} bmds_gpio_line_info_v2_t;

/** @brief `bmds_gpio_line_info_changed_t::event_type`. */
#define BMDS_GPIO_LINE_CHANGED_REQUESTED 1u /**< Free, now held. */
#define BMDS_GPIO_LINE_CHANGED_RELEASED 2u  /**< Held, now free. */
#define BMDS_GPIO_LINE_CHANGED_CONFIG 3u    /**< Anything else: its holder, direction, bias, edges... */

/**
 * @brief A watched line's change, as reading the chip fd gives them (whole records, waiting while
 *        there are none; 32 kept at most, more dropped): Linux's `gpio_v2_line_info_changed`.
 */
typedef struct bmds_gpio_line_info_changed_t {
                bmds_gpio_line_info_v2_t info;         /**< The line then. */
                uint64_t                 timestamp_ns; /**< CLOCK_MONOTONIC. */
                uint32_t                 event_type;   /**< `BMDS_GPIO_LINE_CHANGED_...`. */
                uint32_t                 padding[5];   /**< Zero. */
} bmds_gpio_line_info_changed_t;

/** @brief `bmds_gpio_line_event_t::id`. */
#define BMDS_GPIO_LINE_EVENT_RISING 1u
#define BMDS_GPIO_LINE_EVENT_FALLING 2u

/**
 * @brief An edge, as a line fd's read gives them (whole records, waiting while there are none):
 *        Linux's `gpio_v2_line_event`. A ring the program fell behind dropped its oldest: the
 *        sequence numbers show it.
 */
typedef struct bmds_gpio_line_event_t {
                uint64_t timestamp_ns; /**< CLOCK_MONOTONIC (or CLOCK_REALTIME, as the line's flags ask). */
                uint32_t id;           /**< `BMDS_GPIO_LINE_EVENT_...`, active low applied. */
                uint32_t offset;       /**< The line. */
                uint32_t seqno;        /**< The request's, from 1. */
                uint32_t line_seqno;   /**< The line's, from 1. */
                uint32_t padding[6];   /**< Zero. */
} bmds_gpio_line_event_t;

/*
 * I²C (slot 140, appended 2026-11-20, devplan/io.md §11.3): `/dev/i2c-N`, the system's I²C buses,
 * a file per open with its own target address, operated on by `i2c_ctl`. Linux's i2c-dev
 * (`linux/i2c-dev.h`) is carried out on it by the SDK's `ioctl()`; `read` and `write` are a plain
 * read or write at the target.
 */

/** @brief `i2c_ctl` operations on a `/dev/i2c-N` fd. */
#define BMDS_I2C_INFO 0u       /**< `bmds_i2c_info_t *`: the bus, and this file's target. */
#define BMDS_I2C_SET_TARGET 1u /**< `bmds_i2c_target_t *`: this file's target (Linux's `I2C_SLAVE`). */
#define BMDS_I2C_TRANSFER 2u   /**< `bmds_i2c_transfer_t *`: messages as one transaction; returns how many. */

/** @brief `bmds_i2c_info_t::flags`, `bmds_i2c_target_t::flags`. */
#define BMDS_I2C_FORCE 0x1u /**< Addresses a BMDS driver owns may be reached (Linux's `I2C_SLAVE_FORCE`). */

/** @brief `bmds_i2c_msg_t::flags`: Linux's `I2C_M_...` bits. */
#define BMDS_I2C_MSG_READ 0x1u /**< Read (else write): Linux's `I2C_M_RD`. */

/** @brief The most messages a transfer takes (Linux's `I2C_RDWR_IOCTL_MAX_MSGS`); the bus may take fewer. */
#define BMDS_I2C_MAX_MESSAGES 42u

/** @brief A bus, and a file's target on it (`BMDS_I2C_INFO`). */
typedef struct bmds_i2c_info_t {
                uint32_t size;     /**< Set by the caller: `sizeof(bmds_i2c_info_t)`. */
                uint32_t bus;      /**< N of `/dev/i2c-N`. */
                uint32_t clock_hz; /**< Its clock. */
                int32_t  target;   /**< This file's target address, or -1. */
                uint32_t flags;    /**< `BMDS_I2C_FORCE` if this file may reach a driver's address. */
                uint32_t
                        max_commands; /**< A transfer's commands at most: a message is 2, its bytes 1 more (a read's 2), and 1 to stop. */
} bmds_i2c_info_t;

/** @brief A file's target (`BMDS_I2C_SET_TARGET`). */
typedef struct bmds_i2c_target_t {
                uint32_t size;     /**< Set by the caller: `sizeof(bmds_i2c_target_t)`. */
                uint32_t address;  /**< The 7-bit address. */
                uint32_t flags;    /**< `BMDS_I2C_FORCE`: kept for the file from then on. */
                uint32_t reserved; /**< Zero. */
} bmds_i2c_target_t;

/** @brief One message of a transfer (Linux's `i2c_msg` in shape). */
typedef struct bmds_i2c_msg_t {
                uint16_t address;  /**< The 7-bit address. */
                uint16_t flags;    /**< `BMDS_I2C_MSG_...`. */
                uint16_t length;   /**< Bytes (0: the address alone). */
                uint16_t reserved; /**< Zero. */
                uint8_t *data;     /**< The bytes written, or where the bytes read go. */
} bmds_i2c_msg_t;

/**
 * @brief Messages as one transaction (`BMDS_I2C_TRANSFER`): a repeated start between each, one
 *        stop at the end. An address a BMDS driver owns is refused unless the file is forced.
 */
typedef struct bmds_i2c_transfer_t {
                uint32_t        size;     /**< Set by the caller: `sizeof(bmds_i2c_transfer_t)`. */
                uint32_t        count;    /**< Messages, 1 to `BMDS_I2C_MAX_MESSAGES`. */
                bmds_i2c_msg_t *messages; /**< The messages. */
                uint32_t        reserved; /**< Zero. */
} bmds_i2c_transfer_t;

/*
 * SPI (slot 141, appended 2026-11-20, devplan/io.md §11.5): `/dev/spidevB.C`, a device on an SPI
 * port (`io/spiB`, chip select C), operated on by `spi_ctl`. Linux's spidev
 * (`linux/spi/spidev.h`) is carried out on it by the SDK's `ioctl()`; `read` and `write` are
 * Linux's half-duplex ones.
 */

/** @brief `spi_ctl` operations on a `/dev/spidevB.C` fd. */
#define BMDS_SPI_INFO 0u     /**< `bmds_spi_info_t *`: the device and its settings. */
#define BMDS_SPI_SETUP 1u    /**< `bmds_spi_setup_t *`: its mode, word size and speed (Linux's `SPI_IOC_WR_*`). */
#define BMDS_SPI_TRANSFER 2u /**< `bmds_spi_transfer_t *`: transfers as one message; returns the bytes moved. */

/** @brief `bmds_spi_info_t::mode`, `bmds_spi_setup_t::mode`: Linux's `SPI_*` mode bits. */
#define BMDS_SPI_CPHA 0x1u      /**< Clock phase. */
#define BMDS_SPI_CPOL 0x2u      /**< Clock polarity (idles high). */
#define BMDS_SPI_CS_HIGH 0x4u   /**< Chip select active high. */
#define BMDS_SPI_LSB_FIRST 0x8u /**< Least significant bit first. */
#define BMDS_SPI_3WIRE 0x10u    /**< MOSI both ways (the port's: `io/spiB`'s `3wire`). */
#define BMDS_SPI_LOOP 0x20u     /**< MISO read from MOSI (the port's: `loopback`). */
#define BMDS_SPI_NO_CS 0x40u    /**< No chip select (the port's: no `cs=`). */

/** @brief The most transfers one message takes, and the most bytes. */
#define BMDS_SPI_MAX_TRANSFERS 64u
#define BMDS_SPI_MAX_BYTES 65536u

/** @brief A device and its settings (`BMDS_SPI_INFO`). */
typedef struct bmds_spi_info_t {
                uint32_t size;          /**< Set by the caller: `sizeof(bmds_spi_info_t)`. */
                uint32_t bus;           /**< B of `/dev/spidevB.C`. */
                uint32_t cs;            /**< C of `/dev/spidevB.C`. */
                uint32_t mode;          /**< `BMDS_SPI_...` bits. */
                uint32_t bits_per_word; /**< 8, 16 or 32. */
                uint32_t max_speed_hz;  /**< Its clock as set. */
                uint32_t actual_hz;     /**< Its clock as the controller divides it (0: not used yet). */
                uint32_t reserved;      /**< Zero. */
} bmds_spi_info_t;

/** @brief A device's settings (`BMDS_SPI_SETUP`): all three, as `BMDS_SPI_INFO` gave them, changed. */
typedef struct bmds_spi_setup_t {
                uint32_t size; /**< Set by the caller: `sizeof(bmds_spi_setup_t)`. */
                uint32_t
                        mode; /**< `BMDS_SPI_...`: `CPHA`, `CPOL`, `CS_HIGH`, `LSB_FIRST`; the port's own as they are. */
                uint32_t bits_per_word; /**< 8, 16 or 32 (0: 8). */
                uint32_t max_speed_hz;  /**< 1000 up (lowered to what the controller reaches). */
} bmds_spi_setup_t;

/** @brief One transfer of a message: Linux's `spi_ioc_transfer` exactly. */
typedef struct bmds_spi_xfer_t {
                uint64_t tx_buf;           /**< The bytes sent (a pointer), or 0: zeros. */
                uint64_t rx_buf;           /**< Where the bytes read go (a pointer), or 0. */
                uint32_t len;              /**< Bytes, a whole number of words. */
                uint32_t speed_hz;         /**< 0: the device's. */
                uint16_t delay_usecs;      /**< A wait after it. */
                uint8_t  bits_per_word;    /**< 0: the device's; else 8, 16, 32. */
                uint8_t  cs_change;        /**< Chip select released after it (before the next). */
                uint8_t  tx_nbits;         /**< 0 or 1. */
                uint8_t  rx_nbits;         /**< 0 or 1. */
                uint8_t  word_delay_usecs; /**< 0. */
                uint8_t  pad;              /**< Zero. */
} bmds_spi_xfer_t;

/** @brief Transfers as one message, the chip select held between them (`BMDS_SPI_TRANSFER`). */
typedef struct bmds_spi_transfer_t {
                uint32_t         size;      /**< Set by the caller: `sizeof(bmds_spi_transfer_t)`. */
                uint32_t         count;     /**< Transfers, 1 to `BMDS_SPI_MAX_TRANSFERS`. */
                bmds_spi_xfer_t *transfers; /**< The transfers. */
                uint32_t         reserved;  /**< Zero. */
} bmds_spi_transfer_t;

/*
 * RMT (slot 142, appended 2026-11-20, devplan/io.md §13.1, §13.3): `/dev/rmtN`, an RMT port
 * (`io/rmtN`). A sender's `write()` takes whole symbols, sent with no gap while they come, and
 * `BMDS_RMT_MARK` words that mark the stream; its `read()` gives a `bmds_rmt_mark_t` as the wire
 * reaches each mark (and pulses `pulse=`'s pin then). A receiver's `read()` gives words: symbols,
 * and before each run a header (`BMDS_RMT_HEADER` then the 64-bit monotonic time, low word first,
 * of the run's first edge). Both `poll()`.
 */

/** @brief A symbol's fields (the hardware's word): two durations in ticks, each with its level. */
#define BMDS_RMT_DURATION0(s) ((uint32_t)(s) & 0x7fffu)
#define BMDS_RMT_LEVEL0(s) (((uint32_t)(s) >> 15) & 1u)
#define BMDS_RMT_DURATION1(s) (((uint32_t)(s) >> 16) & 0x7fffu)
#define BMDS_RMT_LEVEL1(s) (((uint32_t)(s) >> 31) & 1u)
#define BMDS_RMT_SYMBOL(level0, ticks0, level1, ticks1)                                                                \
        (((uint32_t)(ticks0) & 0x7fffu) | ((uint32_t)(level0) & 1u) << 15 | ((uint32_t)(ticks1) & 0x7fffu) << 16 |     \
         ((uint32_t)(level1) & 1u) << 31)
#define BMDS_RMT_MAX_TICKS 32767u /**< A duration's most ticks; 0 ends a run. */
#define BMDS_RMT_HEADER 0u        /**< A received word that starts a header: two words of time follow. */
#define BMDS_RMT_MARK 0u /**< A word written to a sender that marks the stream there (not sent; appended 2026-11-20). */

/** @brief `rmt_ctl` operations. */
#define BMDS_RMT_INFO 0u /**< `bmds_rmt_info_t *`: the port and its counts. */

/** @brief `bmds_rmt_info_t::flags`. */
#define BMDS_RMT_RECEIVE 0x1u    /**< A receiver (else a sender). */
#define BMDS_RMT_RUNNING 0x2u    /**< Its port runs. */
#define BMDS_RMT_SENDING 0x4u    /**< A sender's stream is going out. */
#define BMDS_RMT_CONTINUOUS 0x8u /**< A sender fills a dry ring with idle, counted. */
#define BMDS_RMT_IDLE_HIGH 0x10u  /**< A sender rests high (else low). */

/** @brief An RMT port (`BMDS_RMT_INFO`). */
typedef struct bmds_rmt_info_t {
                uint32_t size;          /**< Set by the caller: `sizeof(bmds_rmt_info_t)`. */
                uint32_t port;          /**< N of `/dev/rmtN`. */
                int32_t  channel;       /**< The hardware channel it got, or -1. */
                uint32_t flags;         /**< `BMDS_RMT_...`. */
                uint32_t resolution_hz; /**< Ticks a second. */
                uint32_t source_hz;     /**< The RMT's source clock (the ticks are it divided). */
                uint32_t buffer;        /**< Its ring, in symbols. */
                uint32_t underruns;     /**< A continuous sender: times its ring ran dry. */
                uint32_t overruns;      /**< A receiver: blocks dropped (its ring was full). */
                uint32_t reserved;      /**< Zero. */
                int64_t start_ns; /**< A sender: when its stream started (monotonic); symbol N goes out after the ticks before it. */
                uint64_t symbols;      /**< Sent (handed to the hardware), or received. */
                uint64_t ticks;        /**< A sender: ticks handed over since the start, filler included. */
                uint64_t filler_ticks; /**< A continuous sender: idle filler sent, in ticks. */
                /* Appended 2026-11-20 (devplan/io.md §13.3): a sender's marks. */
                uint64_t marks;      /**< Marks the wire has reached. */
                uint32_t marks_lost; /**< Of them, dropped unread (more than 32 waited), or never timed. */
                int32_t  pulse_pin;  /**< `pulse=`'s pin, pulsed at each mark, or -1. */
                uint64_t
                        marks_written; /**< Marks written since the port started: the number the next takes (a program's first, if it reads this before writing; any below are an earlier program's). */
} bmds_rmt_info_t;

/**
 * @brief A mark the wire has reached, as reading a sender gives them (whole records, waiting
 *        while there are none; 32 kept): written as `BMDS_RMT_MARK` before the symbols it marks.
 */
typedef struct bmds_rmt_mark_t {
                uint32_t number;   /**< Marks written since the port started, from 0. */
                uint32_t reserved; /**< Zero. */
                int64_t time_ns; /**< When the edge after it went out (monotonic): the stream's start plus the ticks before it. */
                uint64_t ticks; /**< The ticks before it since the stream's start, filler included. */
} bmds_rmt_mark_t;

/*
 * PWM (slot 143, appended 2026-11-21, devplan/io.md §15.1): `/dev/pwmchip0`, the PWM channels
 * (`io/pwmN` gives a channel its pin), as Linux's PWM character device: a channel is held by one
 * open file at a time (an operation on one not held takes it, `-BMDS_EBUSY` if another file has
 * it), and a waveform is rounded as Linux's: each value down to the next the hardware has, up only
 * when there is none below. A channel keeps its waveform when its file closes. `linux/pwm.h`'s
 * requests are these.
 */
#define BMDS_PWM_REQUEST 0u     /**< `bmds_pwm_waveform_t *` (`hwpwm`): this file holds the channel. */
#define BMDS_PWM_FREE 1u        /**< `bmds_pwm_waveform_t *` (`hwpwm`): lets it go (`-BMDS_EINVAL` if not held here). */
#define BMDS_PWM_ROUND 2u       /**< `bmds_pwm_waveform_t *`: rounded as setting it would, nothing set. */
#define BMDS_PWM_GET 3u         /**< `bmds_pwm_waveform_t *`: the channel's waveform (`hwpwm` in). */
#define BMDS_PWM_SET_ROUNDED 4u /**< `bmds_pwm_waveform_t *`: rounded and set, from the next period. */
#define BMDS_PWM_SET_EXACT 5u   /**< `bmds_pwm_waveform_t *`: set as given (to the ns), else `-BMDS_EDOM`. */
#define BMDS_PWM_INFO 6u        /**< `bmds_pwm_info_t *` (`hwpwm` in): the channel and the chip. */

/** @brief `bmds_pwm_info_t::flags`. */
#define BMDS_PWM_HAS_PIN 0x1u   /**< `io/pwmN` gives it a pin (else its operations are `-BMDS_ENODEV`). */
#define BMDS_PWM_REQUESTED 0x2u /**< A file holds it. */
#define BMDS_PWM_MINE 0x4u      /**< This file holds it. */
#define BMDS_PWM_ON 0x8u        /**< Its period isn't 0. */

/**
 * @brief A channel's waveform (Linux's `pwmchip_waveform`): active for `duty_ns` of each
 *        `period_ns`, starting `offset_ns` after the period's start; a period of 0 is off.
 *        `duty_ns <= period_ns` and `offset_ns < period_ns` (or all 0), else `-BMDS_EINVAL`.
 */
typedef struct bmds_pwm_waveform_t {
                uint32_t size;      /**< Set by the caller: `sizeof(bmds_pwm_waveform_t)`. */
                uint32_t hwpwm;     /**< The channel: N of `io/pwmN`. */
                uint64_t period_ns; /**< The repeating period; 0: off. */
                uint64_t duty_ns;   /**< The active part. */
                uint64_t offset_ns; /**< Its start in the period. */
} bmds_pwm_waveform_t;

/** @brief A channel and its chip (`BMDS_PWM_INFO`). */
typedef struct bmds_pwm_info_t {
                uint32_t size;      /**< Set by the caller: `sizeof(bmds_pwm_info_t)`. */
                uint32_t hwpwm;     /**< The channel asked about (set by the caller). */
                uint32_t npwm;      /**< The chip's channels. */
                uint32_t flags;     /**< `BMDS_PWM_...`. */
                int32_t  pin;       /**< Its pin, or -1. */
                int32_t  timer;     /**< The hardware timer it runs on, or -1 (off). */
                uint32_t bits;      /**< Its resolution: 2^bits steps a period, or 0 (off). */
                uint32_t source_hz; /**< The clock its timer divides (its edges' grain). */
} bmds_pwm_info_t;

/*
 * Counters (slot 144, appended 2026-11-21, devplan/io.md §15.3): `/dev/counter0`, the pulse
 * counters (`io/pcntN` sets each up), as Linux's counter character device: open by one file at a
 * time (`-BMDS_EBUSY`), watches added then enabled, and `read()` giving `bmds_counterdev_event_t`
 * records (Linux's `struct counter_event`) as the watched events happen, `poll()` waiting for
 * them. What Linux keeps in sysfs is here as ops: a count's value and time, its preset, its
 * threshold. A count is 64-bit and signed (Linux's `u64` as two's complement). `linux/counter.h`'s
 * requests are the first three.
 */
#define BMDS_COUNTERDEV_ADD_WATCH 0u /**< `bmds_counterdev_watch_t *`: a watch, in effect from the next enable. */
#define BMDS_COUNTERDEV_ENABLE_EVENTS                                                                                  \
        1u /**< `bmds_counterdev_watch_t *` (`size` only): the watches added take effect. */
#define BMDS_COUNTERDEV_DISABLE_EVENTS                                                                                 \
        2u                        /**< `bmds_counterdev_watch_t *` (`size` only): no events, the watches gone. */
#define BMDS_COUNTERDEV_READ 3u   /**< `bmds_counterdev_count_t *` (`count` in): its value and when. */
#define BMDS_COUNTERDEV_PRESET 4u /**< `bmds_counterdev_count_t *`: the count set to `value`. */
#define BMDS_COUNTERDEV_THRESHOLD                                                                                      \
        5u /**< `bmds_counterdev_count_t *`: its threshold `value` (`BMDS_COUNTERDEV_ARMED`), or none. */
#define BMDS_COUNTERDEV_INFO 6u /**< `bmds_counterdev_info_t *` (`count` in): the count and the device. */

/** @brief Watch and event components and events: Linux's numbers (`linux/counter.h`). */
#define BMDS_COUNTERDEV_COMPONENT_NONE 0u /**< Nothing: the event alone (`value` 0). */
#define BMDS_COUNTERDEV_COMPONENT_COUNT                                                                                \
        2u /**< A count's value (`scope` COUNT, `parent` the count, which may be another than the event's). */
#define BMDS_COUNTERDEV_SCOPE_DEVICE 0u
#define BMDS_COUNTERDEV_SCOPE_COUNT 2u
#define BMDS_COUNTERDEV_EVENT_THRESHOLD 3u /**< Count `channel` reached its threshold. */

/** @brief `bmds_counterdev_count_t::flags`. */
#define BMDS_COUNTERDEV_ARMED 0x1u /**< `BMDS_COUNTERDEV_THRESHOLD`: set it (else none); `READ`, `INFO`: one is set. */

/** @brief `bmds_counterdev_info_t::flags`. */
#define BMDS_COUNTERDEV_CONFIGURED 0x1u /**< `io/pcntN` sets it up and it counts (else its ops are `-BMDS_ENODEV`). */
#define BMDS_COUNTERDEV_MONITOR 0x2u    /**< It reads pads another owner drives. */
#define BMDS_COUNTERDEV_HAS_THRESHOLD 0x4u /**< A threshold is set (`threshold`). */

/** @brief A watch (Linux's `struct counter_watch`, behind a `size`). */
typedef struct bmds_counterdev_watch_t {
                uint32_t size;        /**< Set by the caller: `sizeof(bmds_counterdev_watch_t)`. */
                uint8_t  type;        /**< `BMDS_COUNTER_COMPONENT_...`. */
                uint8_t  scope;       /**< `BMDS_COUNTER_SCOPE_...`. */
                uint8_t  parent;      /**< The count, for a count's component. */
                uint8_t  id;          /**< Zero. */
                uint8_t  event;       /**< `BMDS_COUNTER_EVENT_...`. */
                uint8_t  channel;     /**< Where the event happens: the count (Linux's, for a count's events). */
                uint8_t  reserved[2]; /**< Zero. */
} bmds_counterdev_watch_t;

/** @brief An event as `read()` gives it: Linux's `struct counter_event`, byte for byte. */
typedef struct bmds_counterdev_event_t {
                uint64_t timestamp; /**< When (monotonic ns, from the interrupt). */
                uint64_t value;     /**< The watched component's value then (a count: two's complement). */
                uint8_t  type;      /**< The watch: its component's type, */
                uint8_t  scope;     /**< scope, */
                uint8_t  parent;    /**< parent, */
                uint8_t  id;        /**< id, */
                uint8_t  event;     /**< event, */
                uint8_t  channel;   /**< and channel. */
                uint8_t  status;    /**< 0, or an errno reading the value failed with. */
                uint8_t  reserved;  /**< Zero. */
} bmds_counterdev_event_t;

/** @brief A count's value (`READ`, `PRESET`, `THRESHOLD`). */
typedef struct bmds_counterdev_count_t {
                uint32_t size;     /**< Set by the caller: `sizeof(bmds_counterdev_count_t)`. */
                uint32_t count;    /**< The count: N of `io/pcntN`. */
                int64_t  value;    /**< The value (read, preset, or the threshold). */
                int64_t  time_ns;  /**< `READ`: when it was taken (monotonic). */
                uint32_t flags;    /**< `BMDS_COUNTERDEV_ARMED`. */
                uint32_t reserved; /**< Zero. */
} bmds_counterdev_count_t;

/** @brief A count and the device (`BMDS_COUNTERDEV_INFO`). */
typedef struct bmds_counterdev_info_t {
                uint32_t size;        /**< Set by the caller: `sizeof(bmds_counterdev_info_t)`. */
                uint32_t count;       /**< The count asked about (set by the caller). */
                uint32_t ncounts;     /**< The device's counts. */
                uint32_t flags;       /**< `BMDS_COUNTER_...`. */
                uint32_t function;    /**< Linux's `enum counter_function`. */
                int32_t  pin_a;       /**< Signal A's pin, or -1. */
                int32_t  pin_b;       /**< Signal B's pin, or -1. */
                uint32_t filter_ns;   /**< Pulses shorter are ignored (0: no filter). */
                int64_t  threshold;   /**< Its threshold, when `BMDS_COUNTERDEV_HAS_THRESHOLD`. */
                uint64_t events_lost; /**< Events dropped: more waited than the queue holds. */
} bmds_counterdev_info_t;

/*
 * PARLIO (slot 145, appended 2026-11-21, devplan/io.md §15.5): `/dev/parlioN`, a parallel I/O
 * port (`io/parlioN`), a sender or a receiver of `width`-bit samples, clocked. A sender's `write()`
 * takes whole samples (bytes holding 8/width of them below 8 lines, two bytes each at 16,
 * little-endian) and sends them in order, its clock running on with the lines at `idle` between
 * its transfers (a receiver on that clock samples the idle value there); a receiver's
 * `read()` gives the samples taken without end since it started, the oldest dropped (counted) when
 * a reader falls a ring behind.
 */
#define BMDS_PARLIO_INFO 0u /**< `bmds_parlio_info_t *`: the port and its counts. */

/** @brief `bmds_parlio_info_t::flags`. */
#define BMDS_PARLIO_RECEIVE 0x1u        /**< A receiver (else a sender). */
#define BMDS_PARLIO_RUNNING 0x2u        /**< Its port runs. */
#define BMDS_PARLIO_EXTERNAL_CLOCK 0x4u /**< Clocked from `clk-in=` (`clock_hz` its expected rate). */
#define BMDS_PARLIO_MONITOR 0x8u        /**< A receiver reading pads it doesn't take. */

/** @brief A PARLIO port (`BMDS_PARLIO_INFO`). */
typedef struct bmds_parlio_info_t {
                uint32_t size;      /**< Set by the caller: `sizeof(bmds_parlio_info_t)`. */
                uint32_t port;      /**< N of `/dev/parlioN`. */
                uint32_t flags;     /**< `BMDS_PARLIO_...`. */
                uint32_t width;     /**< Bits a sample: 1, 2, 4, 8 or 16. */
                uint32_t clock_hz;  /**< Samples a second (asked; an external clock's expected). */
                uint32_t buffer;    /**< A receiver's ring, bytes. */
                int64_t  start_ns;  /**< A receiver: its first sample's time (monotonic); sample n is n periods on. */
                uint64_t bytes;     /**< Sent, or received, since the port started. */
                uint64_t lost;      /**< A receiver: bytes dropped unread (a reader a ring behind). */
                uint64_t transfers; /**< A sender: transfers done. */
                uint32_t idle;      /**< A sender: the lines' value between transfers (its clock runs on). */
                uint32_t reserved;  /**< Zero. */
} bmds_parlio_info_t;

/*
 * The ADC (slot 147, appended 2026-11-21, devplan/io.md §15.7): `/dev/adc0`, the pins `io/adc0`
 * gives it. Any open takes one-shot readings, calibrated to millivolts; the first to `read()`
 * starts streaming the pins in turn at `io/adc0`'s rate (until it closes), its `read()` giving
 * whole `bmds_adc_sample_t` records. Conversion n of a stream (those lost counted) was taken n
 * periods of the rate after `start_ns`.
 */
#define BMDS_ADC_INFO 0u    /**< `bmds_adc_info_t *`: the ADC and its stream. */
#define BMDS_ADC_CHANNEL 1u /**< `bmds_adc_channel_t *` (`index` in): a pin of `io/adc0`'s. */
#define BMDS_ADC_READ                                                                                                  \
        2u /**< `bmds_adc_reading_t *` (`pin` in): a one-shot reading (`-BMDS_EBUSY` while its unit streams). */

/** @brief `bmds_adc_info_t::flags`. */
#define BMDS_ADC_CONFIGURED 0x1u /**< `io/adc0` gives it pins. */
#define BMDS_ADC_STREAMING 0x2u  /**< A stream runs. */
#define BMDS_ADC_MINE 0x4u       /**< This open's: its `read()` gives the samples. */

/** @brief The ADC (`BMDS_ADC_INFO`). */
typedef struct bmds_adc_info_t {
                uint32_t size;     /**< Set by the caller: `sizeof(bmds_adc_info_t)`. */
                uint32_t flags;    /**< `BMDS_ADC_...`. */
                uint32_t channels; /**< Its pins. */
                uint32_t rate_hz;  /**< Conversions a second when streaming (over all its pins), or 0. */
                int64_t  start_ns; /**< The stream's start (monotonic), or 0. */
                uint64_t samples;  /**< The stream's conversions so far, those lost counted. */
                uint64_t lost;     /**< Of them, dropped (its pool was full). */
                uint32_t buffer;   /**< The stream's pool, bytes. */
                uint32_t reserved; /**< Zero. */
} bmds_adc_info_t;

/** @brief A pin of the ADC's (`BMDS_ADC_CHANNEL`). */
typedef struct bmds_adc_channel_t {
                uint32_t size;      /**< Set by the caller: `sizeof(bmds_adc_channel_t)`. */
                uint32_t index;     /**< Which (set by the caller): 0 to `channels` - 1. */
                int32_t  pin;       /**< Its GPIO. */
                uint32_t unit;      /**< Its ADC unit: 0 (ADC1) or 1 (ADC2). */
                uint32_t channel;   /**< Its channel on the unit. */
                uint32_t atten_cdb; /**< Its attenuation, hundredths of a dB (0, 250, 600, 1200). */
                uint32_t divider;   /**< The board divides what it senses by this before the pin (VBAT/2: 2), or 0. */
                uint32_t reserved;  /**< Zero. */
} bmds_adc_channel_t;

/** @brief A one-shot reading (`BMDS_ADC_READ`). */
typedef struct bmds_adc_reading_t {
                uint32_t size;    /**< Set by the caller: `sizeof(bmds_adc_reading_t)`. */
                int32_t  pin;     /**< The pin (set by the caller). */
                uint32_t raw;     /**< The conversion, 0 to 4095. */
                int32_t  mv;      /**< Calibrated, millivolts at the pin. */
                int64_t  time_ns; /**< When (monotonic). */
} bmds_adc_reading_t;

/** @brief A streamed conversion, as `read()` gives them. */
typedef struct bmds_adc_sample_t {
                uint8_t  pin;       /**< Its GPIO. */
                uint8_t  reserved;  /**< Zero. */
                uint16_t raw;       /**< The conversion, 0 to 4095. */
                uint16_t mv;        /**< Calibrated, millivolts at the pin. */
                uint16_t reserved2; /**< Zero. */
} bmds_adc_sample_t;

/*
 * Surfaces (slots 117-121, appended 2026-10-14, devplan/games.md §11): a picture a program draws
 * with the CPU into its own buffers and presents, in a window or full screen (the user's setting
 * per application, the program's suggestion its default, Alt+Enter between them); its events read
 * from its fd.
 */

/**
 * @brief A palette's 8-bit index (appended to the `BMDS_PIXEL_*` formats 2026-10-14): a surface's
 *        `bmds_surface_config_t::format` may be it, `BMDS_PIXEL_RGB565` or `BMDS_PIXEL_BGR24`.
 */
#define BMDS_PIXEL_L8 5u

/** @brief `bmds_surface_config_t::flags`. */
#define BMDS_SURFACE_FULL_SCREEN 0x1u /**< Suggest full screen (else a window); the user's setting wins. */
#define BMDS_SURFACE_WHOLE 0x2u       /**< Scale by whole multiples only, both ways (sharp pixels). */
#define BMDS_SURFACE_FAST 0x4u        /**< Buffers in internal RAM (small ones only; else `BMDS_ENOMEM`). */
/**
 * @brief Open in a maximized window (appended 2026-10-15, devplan/luckyduck.md §15). With `width`
 *        and `height` both 0 the surface is the maximized window's client area at scale 1 (at
 *        most `BMDS_SURFACE_MAX_SIDE` each way, its width down to a multiple of 4):
 *        `BMDS_SURFACE_INFO`'s `picture_width` and `picture_height` say what it got. A size given
 *        is kept (scaled as any window's).
 */
#define BMDS_SURFACE_MAXIMIZED 0x8u

/**
 * @brief Fingers on it as contacts (appended 2026-11-25, devplan/tablet.md §6): each finger of a
 *        gesture that starts on the surface is told by `BMDS_EVENT_TOUCH` (down, its moves, up)
 *        until every finger has lifted, and that gesture makes no `BMDS_EVENT_POINTER` events.
 *        Without it (or with no touch screen) fingers are the pointer, as before.
 */
#define BMDS_SURFACE_TOUCH 0x10u

/**
 * @brief A surface's longest side (appended 2026-11-25, devplan/tablet.md §2, phase 3): its width
 *        and its height each at most this, so a turned screen's portrait (720×1280) fits as its
 *        landscape (1280×720) does, with room for larger screens. Before, the width was at most
 *        1280 and the height 720. A surface this large may not fit in memory (`BMDS_ENOMEM`). A
 *        window shows a picture larger than the screen cut at its edges; full screen takes one no
 *        larger than the screen in landscape (else it stays a window). `BMDS_EVENT_SCREEN` tells
 *        of a turn.
 */
#define BMDS_SURFACE_MAX_SIDE 2048u

/** @brief A surface to open (`surface_open`). */
typedef struct bmds_surface_config_t {
                uint32_t    size;     /**< Set by the caller: `sizeof(bmds_surface_config_t)`. */
                uint32_t    width;    /**< Pixels: a multiple of 4, at most `BMDS_SURFACE_MAX_SIDE` (0: see `BMDS_SURFACE_MAXIMIZED`). */
                uint32_t    height;   /**< Pixels: at most `BMDS_SURFACE_MAX_SIDE` (0: see `BMDS_SURFACE_MAXIMIZED`). */
                uint32_t    format;   /**< `BMDS_PIXEL_L8`, `BMDS_PIXEL_RGB565` or `BMDS_PIXEL_BGR24`. */
                uint32_t    buffers;  /**< 2 or 3. */
                uint32_t    flags;    /**< `BMDS_SURFACE_...`, or 0. */
                uint32_t    aspect_x; /**< The picture's shape on the screen, e.g. 4 and 3 for 320x200 shown */
                uint32_t    aspect_y; /**< as 4:3; both 0: square pixels. */
                const char *title;    /**< The window's title (copied), or NULL: the program's name. */
} bmds_surface_config_t;

/** @brief Where a buffer is (`surface_buffer`). */
typedef struct bmds_surface_buffer_t {
                uint32_t size;   /**< Set by the caller: `sizeof(bmds_surface_buffer_t)`. */
                uint32_t index;  /**< Set by the caller: which buffer, 0 up. */
                void    *pixels; /**< Its first pixel, the program's to write while acquired. */
                uint32_t stride; /**< Bytes from a row to the next. */
} bmds_surface_buffer_t;

/** @brief A rectangle of a surface, in its pixels. */
typedef struct bmds_rect_t {
                int32_t  x;
                int32_t  y;
                uint32_t width;
                uint32_t height;
} bmds_rect_t;

/** @brief `bmds_screen_capture_t::flags`. */
#define BMDS_CAPTURE_ALL 0x1u /**< Every part of the picture, not only what changed. */
/**
 * What the pointer covers in its place (appended 2026-11-17, devplan/vnc.md §20): for a viewer
 * drawing the pointer itself (`ScreenShare.pointerShape`). A kernel before it answers `EINVAL`.
 */
#define BMDS_CAPTURE_NO_POINTER 0x2u

/**
 * @brief A capture's `buffer` and `capacity` both multiples of this (a cache line) let the 2D-DMA
 *        copy it (B, G, R only): several times faster than the CPU, which copies any other.
 *        (Appended 2026-11-16.)
 */
#define BMDS_CAPTURE_ALIGN 128u

/**
 * @brief The screen's changes to copy (`gui_screen_capture`, devplan/vnc.md §5c): the
 *        rectangles that changed since the last capture, their pixels packed one after the other
 *        in @ref buffer (each rectangle's rows `width` × bytes a pixel apart).
 */
/**
 * @brief A copy inside the screen (`bmds_screen_capture_t::copies`, devplan/vnc.md §24): @p from's
 *        pixels to (@p to_x, @p to_y), read as the copies before it left them.
 */
typedef struct bmds_screen_copy_t {
                bmds_rect_t from;
                int32_t     to_x;
                int32_t     to_y;
} bmds_screen_copy_t;

typedef struct bmds_screen_capture_t {
                uint32_t     size;       /**< Set by the caller: `sizeof(bmds_screen_capture_t)`. */
                uint32_t     format;     /**< `BMDS_PIXEL_BGR24` or `BMDS_PIXEL_RGB565`. */
                uint32_t     flags;      /**< `BMDS_CAPTURE_*`. */
                void        *buffer;     /**< The pixels. */
                uint32_t     capacity;   /**< Its bytes. */
                bmds_rect_t *rects;      /**< Out: the rectangles copied, in the buffer's order. */
                uint32_t     max_rects;  /**< Its room (at most 64 are taken a call). */
                uint32_t     rect_count; /**< Out. */
                uint32_t     bytes;      /**< Out: of the buffer used. */
                uint32_t     width;      /**< Out: the picture's (a program's full screen may change it). */
                uint32_t     height;     /**< Out. */
                uint32_t     more;       /**< Out: 1 if changes are left that didn't fit: capture again. */
                /**
                 * The ScreenShare object whose watch is captured (appended 2026-11-17: a connection
                 * may have several, a VNC viewer each); 0, or a struct without it: the first watching.
                 */
                uint32_t share;
                /**
                 * Out: where the pointer's tip is in the copied picture (appended 2026-11-17,
                 * devplan/vnc.md §21: a viewer's pointer follows the board's); -1 when none is drawn
                 * there (hidden, a program's full screen). A kernel before it leaves what was set.
                 */
                int32_t pointer_x;
                int32_t pointer_y; /**< Out. */
                /**
                 * Set by the caller (appended 2026-11-17, devplan/vnc.md §24): room for copies to
                 * make before the rectangles (a window moved), `max_copies` of them (at most 16
                 * are given); out, `copy_count`. 0 room, too little, or a struct without them: their
                 * destinations come as rectangles instead.
                 */
                bmds_screen_copy_t *copies;
                uint32_t            max_copies;
                uint32_t            copy_count; /**< Out. */
} bmds_screen_capture_t;

/** @brief A buffer to show (`surface_present`). */
typedef struct bmds_surface_present_t {
                uint32_t           size;         /**< Set by the caller: `sizeof(bmds_surface_present_t)`. */
                uint32_t           index;        /**< The buffer, acquired and drawn. */
                const bmds_rect_t *damage;       /**< What differs from the last present (any buffer's), */
                uint32_t           damage_count; /**< `damage_count` rectangles; 0: all of it. */
} bmds_surface_present_t;

/** @brief `surface_control`'s operations. */
#define BMDS_SURFACE_PALETTE 1u /**< `const bmds_surface_palette_t *`: L8's palette, from the next present. */
#define BMDS_SURFACE_TITLE 2u   /**< `const char *` (`size` its bytes, no NUL needed): the window's title. */
#define BMDS_SURFACE_POINTER 3u /**< `const uint32_t *`: `BMDS_POINTER_...` over the surface. */
#define BMDS_SURFACE_WAIT 4u    /**< `const bmds_surface_wait_t *`: waits until a frame has begun. */
#define BMDS_SURFACE_INFO 5u    /**< `bmds_surface_info_t *`: its state. */
#define BMDS_SURFACE_IMAGE 6u /**< `const bmds_surface_image_t *`: a picture BLIT copies from (appended 2026-10-16). */
#define BMDS_SURFACE_BLIT 7u /**< `const bmds_surface_blit_t *`: copies or fills by the 2D-DMA (appended 2026-10-16). */
#define BMDS_SURFACE_TIMING 8u /**< `bmds_surface_timing_t *`: when frames begin (appended 2026-11-06). */

/** @brief `BMDS_SURFACE_POINTER`'s modes. */
#define BMDS_POINTER_NORMAL 0u   /**< The system's arrow. */
#define BMDS_POINTER_HIDDEN 1u   /**< None over the surface. */
#define BMDS_POINTER_RELATIVE 2u /**< None, held still while focused: motion comes as deltas (mouse look). */

/** @brief `BMDS_SURFACE_PALETTE`'s argument. */
typedef struct bmds_surface_palette_t {
                uint32_t        size;  /**< `sizeof(bmds_surface_palette_t)`. */
                uint32_t        first; /**< The first entry set, 0-255. */
                uint32_t        count; /**< Entries set (`first + count` at most 256). */
                const uint32_t *rgb;   /**< 0xRRGGBB each. */
} bmds_surface_palette_t;

/** @brief `BMDS_SURFACE_WAIT`'s argument. */
typedef struct bmds_surface_wait_t {
                uint32_t size;       /**< `sizeof(bmds_surface_wait_t)`. */
                uint32_t frame;      /**< The frame waited for (`surface_present`'s result, `frames`). */
                int32_t  timeout_ms; /**< Negative: forever; 0: only checks (`BMDS_EAGAIN`). */
} bmds_surface_wait_t;

/** @brief `BMDS_SURFACE_INFO`'s argument: the surface's state. */
typedef struct bmds_surface_info_t {
                uint32_t size;        /**< Set by the caller: `sizeof(bmds_surface_info_t)`. */
                uint32_t full_screen; /**< 1 full screen, 0 a window. */
                uint32_t active;      /**< 1 while it has the keys. */
                uint32_t shown;       /**< 1 while it has a window or the screen (0: closed). */
                uint32_t scale_x16;   /**< Its scale across, in 16ths (32: twice). */
                uint32_t scale_y16;   /**< Down. */
                int32_t  x;           /**< The picture on the screen, in the screen's pixels. */
                int32_t  y;
                uint32_t width;
                uint32_t height;
                uint32_t frames;   /**< Frames the display has begun. */
                uint32_t presents; /**< Presents so far. */
                uint32_t dropped;  /**< Presents replaced before they were shown. */
                uint32_t picture_width; /**< The surface's own size, its buffers' (appended 2026-10-15). */
                uint32_t picture_height;
                uint32_t screen_width;  /**< The screen now, its pixels (appended 2026-11-25: a turn changes it). */
                uint32_t screen_height;
                uint32_t rotation; /**< The screen's turn on its panel, degrees clockwise (0, 90, 180, 270). */
} bmds_surface_info_t;

/**
 * @brief `BMDS_SURFACE_TIMING`'s argument (appended 2026-11-06, `devplan/sequencer.md` §7, K1):
 *        when the display began its last frame and how long frames are, so a program knows when a
 *        frame it presents will be seen (frame N, as `surface_present()` numbers it, begins near
 *        `frame_ns + (N - frames) × period_ns`) and can draw what should be on the screen then.
 */
typedef struct bmds_surface_timing_t {
                uint32_t size;      /**< Set by the caller: `sizeof(bmds_surface_timing_t)`. */
                uint32_t frames;    /**< Frames the display has begun (`bmds_surface_info_t::frames`). */
                int64_t  frame_ns;  /**< `BMDS_CLOCK_MONOTONIC` when the last of them began (0: none yet). */
                uint32_t period_ns; /**< A frame's length, measured (0: not known yet). */
                uint32_t reserved;  /**< 0. */
} bmds_surface_timing_t;

/** @brief Image slots a surface has (`BMDS_SURFACE_IMAGE`). */
#define BMDS_SURFACE_IMAGES 4u
/** @brief Pieces a `BMDS_SURFACE_BLIT` takes at most. */
#define BMDS_SURFACE_BLIT_MAX 64u

/**
 * @brief `BMDS_SURFACE_IMAGE`'s argument (appended 2026-10-16, `devplan/games.md` §25): a picture
 *        of the program's, in the surface's format, that `BMDS_SURFACE_BLIT` may copy from. It is
 *        checked and written back from the CPU's cache once, here: change it, and register it
 *        again. Free it only after forgetting it (`pixels` NULL).
 */
typedef struct bmds_surface_image_t {
                uint32_t    size;   /**< `sizeof(bmds_surface_image_t)`. */
                uint32_t    slot;   /**< 0 to `BMDS_SURFACE_IMAGES - 1`. */
                const void *pixels; /**< Inside one allocation of `bmds_mem_alloc()`; NULL: the slot forgotten. */
                uint32_t    width;  /**< Pixels. */
                uint32_t    height;
                uint32_t    stride; /**< Bytes a row (at least `width` pixels). */
} bmds_surface_image_t;

/** @brief One rectangle of a `BMDS_SURFACE_BLIT`. */
typedef struct bmds_surface_piece_t {
                int32_t  x; /**< Where in the buffer written. */
                int32_t  y;
                uint32_t width; /**< Its size. */
                uint32_t height;
                int32_t  from_x; /**< Where in the source (a fill: unused). */
                int32_t  from_y;
} bmds_surface_piece_t;

/** @brief `bmds_surface_blit_t::source`. */
#define BMDS_BLIT_BUFFER 0u /**< Another of the surface's buffers: `from` its index. */
#define BMDS_BLIT_IMAGE 1u  /**< A registered image: `from` its slot. */
#define BMDS_BLIT_FILL 2u   /**< A fill: `from` the pixel (the format's value). */

/**
 * @brief `BMDS_SURFACE_BLIT`'s argument (appended 2026-10-16, `devplan/games.md` §25): pieces of a
 *        buffer the program holds copied or filled by the 2D-DMA, in one job; the call returns
 *        when they are written. Pieces are cut to the buffer and the source. The CPU's cache is
 *        kept right (each piece's rows written back first), so what the program drew elsewhere in
 *        those rows stays. While it runs, no other thread draws in those rows. `-BMDS_EINVAL`: a
 *        buffer not held, a source that is the buffer, an empty slot, 0 or too many pieces.
 */
typedef struct bmds_surface_blit_t {
                uint32_t                    size;   /**< `sizeof(bmds_surface_blit_t)`. */
                uint32_t                    buffer; /**< Acquired and not yet presented. */
                uint32_t                    source; /**< `BMDS_BLIT_...`. */
                uint32_t                    from;   /**< The buffer's index, the image's slot or the fill's pixel. */
                uint32_t                    count;  /**< 1 to `BMDS_SURFACE_BLIT_MAX`. */
                const bmds_surface_piece_t *pieces;
} bmds_surface_blit_t;

/** @brief `bmds_surface_event_t::type`: a program skips types it doesn't know. */
#define BMDS_EVENT_KEY 1u     /**< data: the HID extended usage ((page << 16) | usage), modifiers, character. */
#define BMDS_EVENT_POINTER                                                                                             \
        2u /**< data: x, y (int32, the surface's pixels), buttons, dx | dy << 16 (int16 each: the mouse's motion
                    in the screen's pixels, also when held by `BMDS_POINTER_RELATIVE`). */
#define BMDS_EVENT_WHEEL 3u   /**< data: notches (int32, positive away from the user). */

/**
 * @brief A `BMDS_EVENT_POINTER`'s x and y when the pointer has left the surface's window (appended
 *        2026-10-15): one such event comes as it leaves (no motion, the buttons as they are), so
 *        a program can unlight what was under it. It is outside any surface.
 */
#define BMDS_POINTER_GONE (-32768)
#define BMDS_EVENT_ACTIVE 4u  /**< data: 1 active, 0 not (pause). */
#define BMDS_EVENT_PRESENTED                                                                                           \
        5u                   /**< data: full screen (1) or a window (0), the scale in 16ths (across | down << 16),
                                     the picture's size (width | height << 16). */
#define BMDS_EVENT_CLOSE 6u  /**< The user closed it (its window's close button, Alt+F4): the program decides. */
#define BMDS_EVENT_ACTION                                                                                              \
        7u /**< One of the program's actions (`bmds_controls`): flags `BMDS_ACTION_PRESS`...; data[0] its Id,
                    data[1] its value, data[2] its source (`BMDS_SOURCE_...`, a pad's number << 8). */
#define BMDS_EVENT_PAD                                                                                                 \
        8u /**< A gamepad's control changed, or a pad came or went: flags `BMDS_PAD_BUTTON`... data[0] the pad's
                    number (pad0 is 0), the rest by flags. The focused surface's only. */

/**
 * @brief The screen turned (appended 2026-11-25, devplan/tablet.md §2, phase 3): data[0] its size
 *        now (width | height << 16, its pixels), data[1] its turn on the panel (degrees clockwise),
 *        data[2] the work area's size (width | height << 16: a maximized window's room, frame
 *        included). Every open surface is told. A surface opened `BMDS_SURFACE_MAXIMIZED` at 0×0
 *        that wants to fill the new shape opens another; one that doesn't is cut or centred as
 *        before. While a surface is full screen, the screen stays landscape and nothing is told.
 */
#define BMDS_EVENT_SCREEN 9u

/**
 * @brief A touch screen's contact, for a surface opened with `BMDS_SURFACE_TOUCH` (appended
 *        2026-11-25, devplan/tablet.md §6). flags: `BMDS_TOUCH_DOWN`... (one of them, not bits).
 *        data[0], data[1]: x and y (int32, the surface's pixels; outside it, negative or past
 *        it, as a finger leaves it). data[2]: the contact's number (bits 0-7: unique among those
 *        down, reused after it lifts) | the contacts down after this event << 8 (0: every finger
 *        has lifted). data[3]: pressure (bits 0-7) | area << 8 (bits 8-15), each the panel's own
 *        scale, 1 to 255, 0 when it doesn't say.
 */
#define BMDS_EVENT_TOUCH 10u

/** @brief `BMDS_EVENT_TOUCH`'s flags. */
#define BMDS_TOUCH_DOWN 1u   /**< A finger went down. */
#define BMDS_TOUCH_MOVE 2u   /**< It moved, or its pressure changed. */
#define BMDS_TOUCH_UP 3u     /**< It lifted. */
#define BMDS_TOUCH_CANCEL 4u /**< It is no longer followed: as up, but not a tap's end. */

/** @brief `BMDS_EVENT_KEY`'s flags. */
#define BMDS_KEY_DOWN 0x1u
#define BMDS_KEY_UP 0x2u
#define BMDS_KEY_REPEAT 0x4u

/**
 * @brief `BMDS_EVENT_PAD`'s flags: what happened (one of them, not bits).
 *
 * Pads are presented as the standard pad (devplan/controls.md §4a), their face buttons by
 * position. On gaining the focus a surface is told of each pad attached and of what is down or
 * off centre on it; on losing it, what was down comes up and sticks go to centre.
 */
#define BMDS_PAD_BUTTON 1u /**< data[1] a `BMDS_PAD_SOUTH`...; data[2] 1 down, 0 up. */
#define BMDS_PAD_AXIS                                                                                                  \
        2u                   /**< data[1] a `BMDS_PAD_LEFT_X`...; data[2] int32: sticks -32767 to 32767
                                  (right and down positive), triggers 0 to 32767. */
#define BMDS_PAD_ATTACHED 3u /**< The pad is there; data[1] its vendor << 16 | product. */
#define BMDS_PAD_DETACHED 4u /**< The pad is gone (what was down came up first). */

/** @brief `BMDS_PAD_BUTTON`'s buttons, by position. */
#define BMDS_PAD_SOUTH 0u /**< Xbox A, PlayStation cross, Nintendo B. */
#define BMDS_PAD_EAST 1u  /**< Xbox B, PlayStation circle, Nintendo A. */
#define BMDS_PAD_WEST 2u  /**< Xbox X, PlayStation square, Nintendo Y. */
#define BMDS_PAD_NORTH 3u /**< Xbox Y, PlayStation triangle, Nintendo X. */
#define BMDS_PAD_L1 4u
#define BMDS_PAD_R1 5u
#define BMDS_PAD_L2 6u /**< The left trigger as a button: down past a quarter. */
#define BMDS_PAD_R2 7u
#define BMDS_PAD_L3 8u /**< The left stick pressed. */
#define BMDS_PAD_R3 9u
#define BMDS_PAD_UP 10u /**< The D-pad. */
#define BMDS_PAD_DOWN 11u
#define BMDS_PAD_LEFT 12u
#define BMDS_PAD_RIGHT 13u
#define BMDS_PAD_START 14u
#define BMDS_PAD_SELECT 15u /**< Back, Share, Minus. */
#define BMDS_PAD_GUIDE 16u  /**< The logo button: the system may keep it for itself. */

/**
 * @brief Actions (`bmds_controls`, slot 122, appended 2026-10-15, devplan/controls.md §7c): what a
 *        program can do, declared with a keyboard binding each (and pad bindings where they
 *        apply), matched by the system against the focused surface's keys and pads. A match comes
 *        as a `BMDS_EVENT_ACTION` and not as the key or pad event it was.
 *
 * The declaration is `controls.conf`'s text (INI): a `[Controls]` group (`Sets=play;menu`, the
 * first active at start; one set if left out) and an `[Action NAME]` group per action (`Id=`,
 * `Label=`, `Group=`, `Kind=button|axis`, `Sets=`, `Keys=` (required: `Z;Ctrl`, an axis's pairs
 * `Left Right;A D`), `Pad=` (`Pad.South;Pad.LeftX-`, an axis's `Pad.LeftX` or pairs), `Repeat=`).
 * An action has at most 4 key bindings and 4 pad bindings: more is `-BMDS_EINVAL`, the line logged.
 * The user's changed bindings (`$HOME/.config/bmds/controls/ID.conf`, the same format) are laid
 * over it.
 */
#define BMDS_CONTROLS_DECLARE 1u /**< arg: the declaration (size bytes); NULL: the folder's controls.conf. */
#define BMDS_CONTROLS_SET 2u     /**< arg: the set's name (size bytes); NULL: none (every event raw). */
#define BMDS_CONTROLS_BINDING 3u /**< arg: `bmds_controls_binding_t`: an action's bindings as text. */

/** @brief `BMDS_EVENT_ACTION`'s flags: what happened (one of them, not bits). */
#define BMDS_ACTION_PRESS 1u   /**< A button action went down: data[1] 1. */
#define BMDS_ACTION_RELEASE 2u /**< It came up: data[1] 0. */
#define BMDS_ACTION_REPEAT 3u  /**< A held key repeated (an action with `Repeat=true`). */
#define BMDS_ACTION_AXIS 4u    /**< An axis action's value changed: data[1] int32, -32767 to 32767. */

/** @brief `BMDS_EVENT_ACTION`'s source, data[2]'s low byte (a pad's number above it). */
#define BMDS_SOURCE_KEYBOARD 1u
#define BMDS_SOURCE_PAD 2u

/** @brief `bmds_controls_binding_t::which`. */
#define BMDS_BINDING_KEYS 1u /**< The keyboard's: `Z; Ctrl`. */
#define BMDS_BINDING_PAD 2u  /**< The pads': `Pad.South; Pad.LeftX-`. */

/** @brief An action's bindings as text (`BMDS_CONTROLS_BINDING`), for menus and hints. */
typedef struct bmds_controls_binding_t {
                uint32_t size;      /**< sizeof(bmds_controls_binding_t). */
                uint32_t id;        /**< The action's Id. */
                uint32_t which;     /**< `BMDS_BINDING_KEYS` or `BMDS_BINDING_PAD`. */
                char    *text;      /**< Filled, NUL-ended (empty: none bound). */
                uint32_t text_size; /**< Its bytes. */
} bmds_controls_binding_t;

/** @brief `BMDS_PAD_AXIS`'s axes. */
#define BMDS_PAD_LEFT_X 0u
#define BMDS_PAD_LEFT_Y 1u
#define BMDS_PAD_RIGHT_X 2u
#define BMDS_PAD_RIGHT_Y 3u
#define BMDS_PAD_LEFT_TRIGGER 4u
#define BMDS_PAD_RIGHT_TRIGGER 5u

/** @brief A surface's event: 32 bytes, forever (new kinds take new types). */
typedef struct bmds_surface_event_t {
                uint32_t type;    /**< `BMDS_EVENT_...`. */
                uint32_t flags;   /**< Per type. */
                int64_t  time_ns; /**< `BMDS_CLOCK_MONOTONIC` when it happened. */
                uint32_t data[4]; /**< Per type. */
} bmds_surface_event_t;

/** @brief `proc_timer`'s timers. */
#define BMDS_TIMER_REAL 0u /**< Real time, raising `SIGALRM` (Linux's `ITIMER_REAL`). */

/**
 * @brief A process timer for `proc_timer`. The caller sets `size`; the kernel
 *        fills the fields that fit in it.
 */
typedef struct bmds_timer_t {
                uint32_t size;        /**< Set by the caller: `sizeof(bmds_timer_t)`. */
                uint32_t reserved;    /**< Zero. */
                uint64_t value_us;    /**< Microseconds until it fires; 0: disarmed (disarms). */
                uint64_t interval_us; /**< Then again every so many; 0: once. */
} bmds_timer_t;

/* --- Filesystems served by programs (devplan/netfs.md step 2; slot 123, appended 2026-10-21) --- */

/**
 * @brief A filesystem served by the program (`fs_serve`): mounted at `path`, every operation on
 *        it a request the program reads from the server fd (`bmds_fs_request_t`), answered by a
 *        reply it writes there (`bmds_fs_reply_t`); closing the fd unmounts it.
 */
typedef struct bmds_fs_serve_t {
                uint32_t    size;     /**< Set by the caller: `sizeof(bmds_fs_serve_t)`. */
                uint32_t    flags;    /**< `BMDS_O_CLOEXEC`, or 0. */
                const char *path;     /**< Where to mount it (absolute; not over another mount, nor in `/dev`). */
                const char *type;     /**< Its type's name, for `df` and the file browser ("sshfs"; 1-15 bytes). */
                uint32_t    max_data; /**< The most bytes one READ or WRITE moves, 4096 to 65536 (0: 32768). */
} bmds_fs_serve_t;

/** @brief `max_data`'s range and default. */
#define BMDS_FS_DATA_MIN 4096u
#define BMDS_FS_DATA_MAX 65536u
#define BMDS_FS_DATA_DEFAULT 32768u

/** @brief The longest path in a request, in bytes (no NUL). */
#define BMDS_FS_PATH_MAX 1024u

/** @brief The buffer a server's `read()` needs: one whole request with the most data. */
#define BMDS_FS_REQUEST_MAX(max_data) (sizeof(bmds_fs_request_t) + 2u * BMDS_FS_PATH_MAX + (max_data))

/**
 * @brief A request (`read()` from the server fd gives one), then `path_len` bytes of path (from
 *        the mount's root: `/`, or `/dir/name`; no NUL), `path2_len` bytes of a second path
 *        (`BMDS_FS_RENAME`'s target, `BMDS_FS_SYMLINK`'s), then `BMDS_FS_WRITE`'s data.
 */
typedef struct bmds_fs_request_t {
                uint32_t size;   /**< The record's bytes, all of it. */
                uint32_t op;     /**< `BMDS_FS_STAT`... */
                uint32_t id;     /**< The reply's `id`. */
                uint32_t flags;  /**< `BMDS_FS_OPEN`'s, `BMDS_FS_RENAME`'s. */
                uint64_t handle; /**< A file `BMDS_FS_OPEN` gave (READ, WRITE, CLOSE, TRUNCATE). */
                uint64_t offset; /**< READ, WRITE: where; TRUNCATE: the size; READDIR: entries to skip. */
                /** READ: the bytes wanted; WRITE: the data's; READDIR, READLINK: the most the reply may carry. */
                uint32_t length;
                uint32_t path_len;  /**< The path's bytes. */
                uint32_t path2_len; /**< The second path's bytes. */
                uint32_t reserved;  /**< 0. */
                int64_t  time_ns;   /**< SETTIME: the modification time, ns since the epoch (UTC). */
} bmds_fs_request_t;

/** @brief A reply (`write()` to the server fd, one or more a write), then its payload. */
typedef struct bmds_fs_reply_t {
                uint32_t size;  /**< The record's bytes, all of it. */
                uint32_t id;    /**< The request's. */
                int32_t  error; /**< 0, or a negative `BMDS_E*`. */
                /** READ: the bytes after it (0: the end); WRITE: the bytes written; READDIR: the entries
                 *  after it (0: the end); READLINK: the target's bytes. */
                uint32_t count;
                uint64_t handle;   /**< `BMDS_FS_OPEN`'s. */
                uint64_t reserved; /**< 0. */
} bmds_fs_reply_t;

/** @brief A file's attributes (STAT's payload) or a directory entry (READDIR's), then its name. */
typedef struct bmds_fs_entry_t {
                uint32_t size;        /**< With the name, padded to a multiple of 8. */
                uint32_t type;        /**< `BMDS_TYPE_FILE`, `_DIRECTORY`, `_DEVICE`, `_LINK`. */
                uint64_t bytes;       /**< A file's size. */
                int64_t  modified_ns; /**< Its modification time, ns since the epoch (UTC; 0: unknown). */
                uint32_t mode;        /**< The server's permission bits (shown, not enforced). */
                uint32_t name_len;    /**< The name's bytes (no NUL). */
} bmds_fs_entry_t;

/** @brief `BMDS_FS_STATFS`'s payload. */
typedef struct bmds_fs_space_t {
                uint64_t total; /**< Bytes. */
                uint64_t free;  /**< Bytes. */
} bmds_fs_space_t;

/**
 * @brief `bmds_fs_request_t::op`: what is asked (an op the server doesn't know: `-BMDS_ENOSYS`).
 *
 * A path's last component is never followed if it is a link: `STAT` describes the link, `OPEN`
 * refuses it with `-BMDS_ELOOP`, and the kernel reads it (`READLINK`) and follows it itself.
 * Links on the way to it are the server's to follow, as its own system does.
 */
#define BMDS_FS_STAT 1u      /**< path: an entry (a link itself, not where it leads). */
#define BMDS_FS_OPEN 2u      /**< path, flags `BMDS_FS_O_*`: a `handle` (a link: `-BMDS_ELOOP`). */
#define BMDS_FS_READ 3u      /**< handle, offset, length: `count` bytes. */
#define BMDS_FS_WRITE 4u     /**< handle, offset, data: `count` written. */
#define BMDS_FS_CLOSE 5u     /**< handle. */
#define BMDS_FS_READDIR 6u   /**< path, offset (entries to skip), length: `count` entries. */
#define BMDS_FS_MKDIR 7u     /**< path. */
#define BMDS_FS_RMDIR 8u     /**< path (empty). */
#define BMDS_FS_REMOVE 9u    /**< path (not a directory). */
#define BMDS_FS_RENAME 10u   /**< path to path2, flags `BMDS_FS_REPLACE`. */
#define BMDS_FS_SETTIME 11u  /**< path, time_ns. */
#define BMDS_FS_STATFS 12u   /**< A `bmds_fs_space_t`. */
#define BMDS_FS_TRUNCATE 13u /**< handle, offset (the size). */
#define BMDS_FS_READLINK 14u /**< path, length: `count` bytes, the target. */
#define BMDS_FS_SYMLINK 15u  /**< path (the link), path2 (its target). */

/** @brief `BMDS_FS_OPEN`'s flags. */
#define BMDS_FS_O_READ 0x1u
#define BMDS_FS_O_WRITE 0x2u
#define BMDS_FS_O_CREATE 0x4u    /**< Made if it isn't there. */
#define BMDS_FS_O_EXCLUSIVE 0x8u /**< With CREATE: `-BMDS_EEXIST` if it is. */
#define BMDS_FS_O_TRUNCATE 0x10u /**< Emptied. */

/** @brief `BMDS_FS_RENAME`'s flags. */
#define BMDS_FS_REPLACE 0x1u /**< A file there is replaced (else `-BMDS_EEXIST`). */

/* --- Fonts (devplan/fonts.md §4e; slots 127-131, appended 2026-10-26) --- */

/*
 * The system's fonts: TrueType faces (IBM Plex, and the user's in ~/Fonts) and the built-in
 * bitmap font (unscii), one glyph cache shared by every program. A font is a face at a pixel size,
 * opened by a name ("IBM Plex Sans 13 bold") or a role (the fonts the user chose for everything:
 * the toolkit's, fixed-width text's, ...), and held as a font handle: not an fd (a program has 16
 * fds), one of its own 16 fonts, closed by `font_close` and when the program ends or execs. Text
 * is drawn by the OS into the program's own pixels: smoothed (antialiased) or sharp, over what is
 * there or on a box of a background color. Each call handles one line: a newline ends it.
 */

/** @brief The longest font name, its terminating NUL included ("IBM Plex Sans 13 bold italic"). */
#define BMDS_FONT_NAME_MAX 88u

/** @brief A font's style (bits). */
#define BMDS_FONT_BOLD 0x1u
#define BMDS_FONT_ITALIC 0x2u

/** @brief The roles: fonts the user chooses once (font/ui, ...). */
#define BMDS_FONT_ROLE_NONE 0u     /**< A family named outright. */
#define BMDS_FONT_ROLE_UI 1u       /**< The toolkit's text. */
#define BMDS_FONT_ROLE_MONO 2u     /**< Fixed-width text outside the terminal. */
#define BMDS_FONT_ROLE_TITLE 3u    /**< Window titles and headings. */
#define BMDS_FONT_ROLE_TERMINAL 4u /**< The terminal's cells. */

/** @brief What a font or face is (`bmds_font_info_t::flags`, `bmds_font_face_t::flags`; bits). */
#define BMDS_FONT_BITMAP 0x1u       /**< A bitmap font (unscii): whole multiples of its size, never smoothed. */
#define BMDS_FONT_FIXED 0x2u        /**< Every glyph as wide. */
#define BMDS_FONT_MADE_UP_BOLD 0x4u /**< A bold its family lacks, made up (a pixel wider). */

/** @brief How text is drawn (`bmds_text_draw_t::flags`; bits). */
#define BMDS_TEXT_OPAQUE 0x1u /**< The line's box filled with `background` first; nothing read. */
#define BMDS_TEXT_SMOOTH 0x2u /**< Smoothed, whatever the system's setting (font/smooth). */
#define BMDS_TEXT_SHARP 0x4u  /**< Sharp (one bit a pixel), whatever the setting; always for L8. */

/**
 * @brief A font to open (`font_open`): a name, or a family or role with a size and style.
 *        A family the system lacks gives the `ui` role's font; a size of 0 the role's (or 13).
 */
typedef struct bmds_font_spec_t {
                uint32_t    size;       /**< `sizeof(bmds_font_spec_t)`. */
                uint32_t    flags;      /**< 0 (none yet). */
                const char *name;       /**< "IBM Plex Sans 13 bold", "title 20", "ui"; or NULL: */
                const char *family;     /**< A family ("IBM Plex Mono"), or NULL with `role`. */
                uint32_t    role;       /**< `BMDS_FONT_ROLE_*` (without `family`). */
                uint32_t    pixel_size; /**< Pixels per em; 0: the role's, or 13. */
                uint32_t    style;      /**< `BMDS_FONT_BOLD`, `BMDS_FONT_ITALIC`. */
} bmds_font_spec_t;

/** @brief An open font (`font_info`): what it is and its metrics, in pixels. */
typedef struct bmds_font_info_t {
                uint32_t size;                     /**< `sizeof(bmds_font_info_t)`. */
                uint32_t pixel_size;               /**< A bitmap font's: its height times its multiple. */
                int32_t  ascent;                   /**< Above the baseline: a line's top to its baseline. */
                int32_t  descent;                  /**< Below it (positive). */
                int32_t  line_height;              /**< From one baseline to the next. */
                int32_t  max_advance;              /**< The widest advance. */
                uint32_t flags;                    /**< `BMDS_FONT_BITMAP`, `_FIXED`, `_MADE_UP_BOLD`. */
                uint32_t style;                    /**< The face's: `BMDS_FONT_BOLD`, `BMDS_FONT_ITALIC`. */
                uint32_t face;                     /**< Its face's index (`font_list`). */
                char     name[BMDS_FONT_NAME_MAX]; /**< What it is, as a name: "IBM Plex Sans 13 bold". */
} bmds_font_info_t;

/** @brief A line measured (`text_measure`). */
typedef struct bmds_text_extent_t {
                uint32_t size;   /**< `sizeof(bmds_text_extent_t)`. */
                uint32_t width;  /**< The advance of what fits, in pixels (rounded up). */
                uint32_t bytes;  /**< The bytes that fit: whole characters, up to a newline. */
                uint32_t height; /**< The line's height. */
} bmds_text_extent_t;

/** @brief A line to draw (`text_draw`) into the program's pixels. */
typedef struct bmds_text_draw_t {
                uint32_t    size;   /**< `sizeof(bmds_text_draw_t)`. */
                int32_t     font;   /**< A font handle. */
                void       *pixels; /**< The picture: rows `stride` bytes apart. */
                uint32_t    format; /**< `BMDS_PIXEL_BGR24`, `_RGB24`, `_BGRA32`, `_RGB565`, `_GRAY8`, `_L8`. */
                uint32_t    width;  /**< In pixels. */
                uint32_t    height;
                uint32_t    stride; /**< Bytes; 0: `width` pixels. */
                int32_t     clip_x; /**< Only this part changes (within the picture); */
                int32_t     clip_y;
                uint32_t    clip_width; /**< 0 with `clip_height` 0: the whole picture. */
                uint32_t    clip_height;
                int32_t     x; /**< The line's top left (its baseline `ascent` below). */
                int32_t     y;
                uint32_t    color;      /**< 0xRRGGBB (L8: the index). */
                uint32_t    background; /**< With `BMDS_TEXT_OPAQUE` (L8: the index). */
                uint32_t    flags;      /**< `BMDS_TEXT_OPAQUE`, `_SMOOTH`, `_SHARP`. */
                uint32_t    max_width;  /**< Whole characters within it are drawn; 0: no limit. */
                const char *text;       /**< UTF-8; a newline ends the line. */
                uint32_t    length;     /**< Its bytes. */
} bmds_text_draw_t;

/** @brief An installed face (`font_list`). */
typedef struct bmds_font_face_t {
                uint32_t size;           /**< `sizeof(bmds_font_face_t)`. */
                uint32_t style;          /**< `BMDS_FONT_BOLD` (weight 600 or more), `BMDS_FONT_ITALIC`. */
                uint32_t weight;         /**< 1-1000: 400 regular, 700 bold. */
                uint32_t flags;          /**< `BMDS_FONT_BITMAP`, `BMDS_FONT_FIXED`. */
                uint32_t glyphs;         /**< How many (0: its file not read since it was found). */
                uint32_t bitmap_size;    /**< A bitmap font's height; 0 for TrueType. */
                char     family[64];     /**< "IBM Plex Sans". */
                char     style_name[32]; /**< "Bold Italic". */
                char     path[128];      /**< Its file; "" for a built-in font. */
} bmds_font_face_t;

/* --- Colouring code (devplan/preso.md §9; slots 133-134, appended 2026-11-03) --- */

/*
 * The languages the system's editor colours (AngelScript, C, C++, the shell, INI, JSON, Makefiles,
 * Markdown, diffs), for any program that shows code. A language is found by a name and is a
 * number for this system only: find it again each run, never store it. A line is coloured as
 * spans of styles; a line's end state goes into the next line's scan, so a comment or string
 * that spans lines is coloured on each of them.
 */

/** @brief What a span of code is (`bmds_syntax_span_t::style`; appended only, as the editor's). */
#define BMDS_SYNTAX_NORMAL 0u
#define BMDS_SYNTAX_KEYWORD 1u  /**< `if`, `class`; a heading's marks; an INI section. */
#define BMDS_SYNTAX_TYPE 2u     /**< `int`, `string`; a JSON key; an INI key. */
#define BMDS_SYNTAX_CONSTANT 3u /**< `true`, `null`; a shell variable. */
#define BMDS_SYNTAX_NUMBER 4u
#define BMDS_SYNTAX_STRING 5u
#define BMDS_SYNTAX_CHARACTER 6u /**< `'a'`. */
#define BMDS_SYNTAX_COMMENT 7u
#define BMDS_SYNTAX_PREPROCESSOR 8u /**< `#include`; a diff's `@@` lines. */
#define BMDS_SYNTAX_OPERATOR 9u     /**< `+`, `==`, brackets. */
#define BMDS_SYNTAX_FUNCTION 10u    /**< A name followed by `(`. */
#define BMDS_SYNTAX_HEADING 11u     /**< Markdown's `#` lines. */
#define BMDS_SYNTAX_EMPHASIS 12u    /**< Markdown's `*text*`. */
#define BMDS_SYNTAX_ADDED 13u       /**< A diff's `+` lines. */
#define BMDS_SYNTAX_REMOVED 14u     /**< A diff's `-` lines. */
#define BMDS_SYNTAX_ERROR 15u       /**< A string or comment left open where that can't be. */

/** @brief A run of a line's bytes in one style: `start` to `end` (past it). */
typedef struct bmds_syntax_span_t {
                uint32_t start;
                uint32_t end;
                uint32_t style; /**< `BMDS_SYNTAX_...`. */
} bmds_syntax_span_t;

/** @brief A line to colour (`syntax_scan`). */
typedef struct bmds_syntax_scan_t {
                uint32_t            size;     /**< `sizeof(bmds_syntax_scan_t)`. */
                int32_t             language; /**< `syntax_find`'s. */
                const char         *line;     /**< UTF-8, without its line end. */
                uint32_t            length;   /**< Its bytes. */
                uint32_t            state; /**< In: the line before's end state (0 for the first); out: this line's. */
                bmds_syntax_span_t *spans; /**< Filled in order, not overlapping (bytes in none are NORMAL). */
                uint32_t            max_spans; /**< Room in `spans`. */
                uint32_t            count;     /**< Out: spans filled (at most `max_spans`: the rest are NORMAL). */
} bmds_syntax_scan_t;

/* --- Calls ----------------------------------------------------------- */

typedef void (*bmds_sys_exit_fn)(int32_t status);
typedef int32_t (*bmds_sys_read_fn)(int32_t fd, void *buf, uint32_t size);
typedef int32_t (*bmds_sys_write_fn)(int32_t fd, const void *buf, uint32_t size);
typedef int32_t (*bmds_sys_close_fn)(int32_t fd);
typedef int32_t (*bmds_sys_seek_fn)(int32_t fd, int64_t offset, uint32_t whence, int64_t *position);
typedef int32_t (*bmds_sys_isatty_fn)(int32_t fd);
typedef void *(*bmds_sys_mem_alloc_fn)(uint32_t size, uint32_t align, uint32_t flags);
typedef void (*bmds_sys_mem_free_fn)(void *ptr);
typedef void *(*bmds_sys_mem_realloc_fn)(void *ptr, uint32_t size, uint32_t flags);
typedef int32_t (*bmds_sys_path_fn)(const char *path);
typedef int32_t (*bmds_sys_open_fn)(const char *path, uint32_t flags);
typedef int32_t (*bmds_sys_stat_fn)(const char *path, bmds_stat_t *info);
typedef int32_t (*bmds_sys_fstat_fn)(int32_t fd, bmds_stat_t *info);
typedef int32_t (*bmds_sys_rename_fn)(const char *from, const char *to);
typedef int32_t (*bmds_sys_readdir_fn)(int32_t dir, bmds_stat_t *info, char *name, uint32_t size);
typedef int32_t (*bmds_sys_getcwd_fn)(char *buf, uint32_t size);
typedef int32_t (*bmds_sys_fd2_fn)(int32_t fd, int32_t other);
typedef int32_t (*bmds_sys_clock_get_fn)(uint32_t clock, int64_t *ns);
typedef int32_t (*bmds_sys_sleep_fn)(int64_t ns);
typedef int32_t (*bmds_sys_void_fn)(void);
typedef int32_t (*bmds_sys_term_get_fn)(int32_t fd, bmds_term_t *term);
typedef int32_t (*bmds_sys_term_set_fn)(int32_t fd, uint32_t flags);
typedef int32_t (*bmds_sys_mem_info_fn)(uint32_t flags, bmds_mem_info_t *info);
typedef int32_t (*bmds_sys_random_fn)(void *buf, uint32_t size);
typedef int32_t (*bmds_sys_set_mtime_fn)(const char *path, int64_t ns);
typedef int32_t (*bmds_sys_ftruncate_fn)(int32_t fd, int64_t size);
typedef int32_t (*bmds_sys_symlink_fn)(const char *target, const char *path);
typedef int32_t (*bmds_sys_readlink_fn)(const char *path, char *buf, uint32_t size);
typedef int32_t (*bmds_sys_proc_exec_fn)(const char *path, char *const *argv, char *const *envp);
typedef int32_t (*bmds_sys_proc_wait_fn)(int32_t pid, int32_t *status, uint32_t flags);
typedef int32_t (*bmds_sys_pipe_fn)(int32_t *fds, uint32_t flags);
typedef int32_t (*bmds_sys_int_fn)(int32_t value);
typedef int32_t (*bmds_sys_uint_fn)(uint32_t value);
typedef int32_t (*bmds_sys_sig_setup_fn)(volatile uint32_t *hint);
typedef int32_t (*bmds_sys_sig_action_fn)(int32_t sig, uint32_t action);
typedef int32_t (*bmds_sys_sig_mask_fn)(uint32_t how, uint32_t set);
typedef int32_t (*bmds_sys_sig_take_fn)(bmds_siginfo_t *info);
typedef int32_t (*bmds_sys_proc_kill_fn)(int32_t pid, int32_t sig);
typedef int32_t (*bmds_sys_io_poll_fn)(bmds_pollfd_t *fds, uint32_t count, int32_t timeout_ms, const uint32_t *mask);
typedef int32_t (*bmds_sys_proc_group_fn)(uint32_t op, int32_t pid, int32_t pgid);
typedef int32_t (*bmds_sys_term_foreground_fn)(int32_t fd, int32_t pgid);
typedef int32_t (*bmds_sys_thread_start_fn)(const bmds_thread_t *thread);
typedef void (*bmds_sys_thread_exit_fn)(int32_t status, void *release);
typedef int32_t (*bmds_sys_futex_fn)(volatile int32_t *word, uint32_t op, int32_t value, int64_t timeout_ns,
                                     volatile int32_t *word2, int32_t count2);
typedef int32_t (*bmds_sys_thread_kill_fn)(int32_t tid, int32_t sig, uint32_t flags);
typedef int32_t (*bmds_sys_thread_clear_fn)(volatile int32_t *word);
typedef int32_t (*bmds_sys_file_type_fn)(const char *path, uint32_t flags, char *out, uint32_t size);
typedef int32_t (*bmds_sys_sysconf_find_fn)(const char *key);
typedef int32_t (*bmds_sys_sysconf_get_fn)(int32_t id, uint32_t field, char *out, uint32_t size);
typedef int32_t (*bmds_sys_sysconf_info_fn)(int32_t id, bmds_sysconf_info_t *info);
typedef int32_t (*bmds_sys_sysconf_set_fn)(int32_t id, uint32_t op, const char *value);
typedef int32_t (*bmds_sys_sysconf_next_fn)(const char *prefix, int32_t after);
typedef int32_t (*bmds_sys_sysconf_declare_fn)(const bmds_sysconf_param_t *param);
typedef int32_t (*bmds_sys_sysconf_watch_fn)(const char *prefix, uint32_t flags);
typedef int32_t (*bmds_sys_sync_fn)(void);
typedef int32_t (*bmds_sys_audio_config_fn)(int32_t fd, const bmds_audio_config_t *set, bmds_audio_config_t *got);
typedef int32_t (*bmds_sys_audio_status_fn)(int32_t fd, bmds_audio_status_t *status);
typedef int32_t (*bmds_sys_audio_control_fn)(int32_t fd, uint32_t op, int32_t value);
typedef int32_t (*bmds_sys_sound_play_fn)(uint32_t sound);
typedef int32_t (*bmds_sys_audio_decode_fn)(int32_t fd, const bmds_decode_config_t *config);
typedef int32_t (*bmds_sys_audio_decode_info_fn)(int32_t fd, bmds_decode_info_t *info);
typedef int32_t (*bmds_sys_audio_decode_tag_fn)(int32_t fd, uint32_t index, char *key, uint32_t key_size, char *value,
                                                uint32_t value_size);
typedef int32_t (*bmds_sys_audio_cycle_fn)(int32_t fd, bmds_audio_cycle_t *cycle);
typedef int32_t (*bmds_sys_midi_config_fn)(int32_t fd, const bmds_midi_config_t *set, bmds_midi_config_t *got);
typedef int32_t (*bmds_sys_midi_status_fn)(int32_t fd, bmds_midi_status_t *status);
typedef int32_t (*bmds_sys_midi_control_fn)(int32_t fd, uint32_t op, int32_t value);
typedef int32_t (*bmds_sys_audio_synth_fn)(const bmds_synth_config_t *config);
typedef int32_t (*bmds_sys_audio_synth_info_fn)(int32_t fd, bmds_synth_info_t *info);
typedef int32_t (*bmds_sys_stats_list_fn)(uint32_t index, bmds_counter_t *info);
typedef int32_t (*bmds_sys_stats_read_fn)(const uint32_t *ids, uint32_t count, int64_t *values, uint8_t *health,
                                          int64_t *time_ns);
typedef int32_t (*bmds_sys_stats_history_fn)(uint32_t id, int64_t *values, uint32_t max, int64_t *newest_ns);
typedef int32_t (*bmds_sys_stats_problems_fn)(uint64_t after, bmds_problem_t *out, uint32_t max);
typedef int32_t (*bmds_sys_stats_control_fn)(uint32_t op, uint64_t value);
typedef int32_t (*bmds_sys_stats_status_fn)(bmds_stats_status_t *status);
typedef int32_t (*bmds_sys_task_list_fn)(bmds_task_info_t *out, uint32_t max);
typedef int32_t (*bmds_sys_proc_info_fn)(int32_t pid, uint32_t flags, bmds_proc_info_t *info);
typedef int32_t (*bmds_sys_system_info_fn)(bmds_system_info_t *info);
typedef int32_t (*bmds_sys_notify_open_fn)(uint32_t flags);
typedef int32_t (*bmds_sys_notify_send_fn)(int32_t fd, const bmds_notification_t *n);
typedef int32_t (*bmds_sys_notify_close_fn)(uint32_t id);
typedef int32_t (*bmds_sys_expand_fn)(const char *text, char *out, uint32_t size);
typedef int32_t (*bmds_sys_image_info_fn)(int32_t fd, const void *data, uint32_t length,
                                          const bmds_image_decode_t *want, bmds_image_info_t *info);
typedef int32_t (*bmds_sys_image_decode_fn)(int32_t fd, const bmds_image_decode_t *d, bmds_image_info_t *info);
typedef int32_t (*bmds_sys_image_encode_fn)(int32_t fd, const bmds_image_encode_t *e);
typedef int32_t (*bmds_sys_socket_fn)(uint32_t family, uint32_t type, uint32_t protocol, uint32_t flags);
typedef int32_t (*bmds_sys_bind_fn)(int32_t fd, const void *addr, uint32_t length);
typedef int32_t (*bmds_sys_listen_fn)(int32_t fd, int32_t backlog);
typedef int32_t (*bmds_sys_accept_fn)(int32_t fd, void *addr, uint32_t *length, uint32_t flags);
typedef int32_t (*bmds_sys_connect_fn)(int32_t fd, const void *addr, uint32_t length, uint32_t flags);
typedef int32_t (*bmds_sys_sock_name_fn)(int32_t fd, uint32_t which, void *addr, uint32_t *length);
typedef int32_t (*bmds_sys_sendmsg_fn)(int32_t fd, const bmds_msghdr_t *msg, uint32_t flags);
typedef int32_t (*bmds_sys_recvmsg_fn)(int32_t fd, bmds_msghdr_t *msg, uint32_t flags);
typedef int32_t (*bmds_sys_setsockopt_fn)(int32_t fd, int32_t level, int32_t name, const void *value, uint32_t length);
typedef int32_t (*bmds_sys_getsockopt_fn)(int32_t fd, int32_t level, int32_t name, void *value, uint32_t *length);
typedef int32_t (*bmds_sys_shutdown_fn)(int32_t fd, uint32_t how);
typedef int32_t (*bmds_sys_net_info_fn)(uint32_t index, bmds_net_info_t *info);
typedef int32_t (*bmds_sys_proc_timer_fn)(uint32_t which, const bmds_timer_t *set, bmds_timer_t *old);
typedef int32_t (*bmds_sys_net_watch_fn)(uint32_t flags);
typedef int32_t (*bmds_sys_term_ctl_fn)(int32_t fd, uint32_t op, uint32_t arg);
typedef int32_t (*bmds_sys_fs_info_fn)(const char *path, bmds_fs_info_t *info);
typedef int32_t (*bmds_sys_crypto_fn)(const bmds_crypto_op_t *op);
typedef int32_t (*bmds_sys_sched_fn)(uint32_t op, int32_t tid, bmds_sched_t *param);
typedef int32_t (*bmds_sys_audio_speak_fn)(const bmds_speak_config_t *config);
typedef int32_t (*bmds_sys_audio_speak_info_fn)(int32_t fd, bmds_speak_info_t *info);
typedef int32_t (*bmds_sys_ptp_ctl_fn)(int32_t fd, uint32_t op, void *arg);
typedef int32_t (*bmds_sys_surface_open_fn)(const bmds_surface_config_t *config);
typedef int32_t (*bmds_sys_surface_buffer_fn)(int32_t fd, bmds_surface_buffer_t *info);
typedef int32_t (*bmds_sys_surface_acquire_fn)(int32_t fd, int32_t timeout_ms);
typedef int32_t (*bmds_sys_surface_present_fn)(int32_t fd, const bmds_surface_present_t *present);
typedef int32_t (*bmds_sys_surface_control_fn)(int32_t fd, uint32_t op, void *arg, uint32_t size);
typedef int32_t (*bmds_sys_controls_fn)(uint32_t op, void *arg, uint32_t size);
typedef int32_t (*bmds_sys_fs_serve_fn)(const bmds_fs_serve_t *config);
typedef int32_t (*bmds_sys_gui_open_fn)(uint32_t display, uint32_t flags);
typedef int32_t (*bmds_sys_gui_canvas_surface_fn)(int32_t conn, uint32_t canvas, const bmds_surface_config_t *config);
typedef int32_t (*bmds_sys_fs_watch_fn)(const char *path, uint32_t flags);
typedef int32_t (*bmds_sys_font_open_fn)(const bmds_font_spec_t *spec);
typedef int32_t (*bmds_sys_font_info_fn)(int32_t font, bmds_font_info_t *info);
typedef int32_t (*bmds_sys_text_measure_fn)(int32_t font, const char *text, uint32_t length, uint32_t max_width,
                                            bmds_text_extent_t *extent);
typedef int32_t (*bmds_sys_text_draw_fn)(const bmds_text_draw_t *draw);
typedef int32_t (*bmds_sys_font_list_fn)(uint32_t index, bmds_font_face_t *face);
typedef int32_t (*bmds_sys_font_close_fn)(int32_t font);
typedef int32_t (*bmds_sys_syntax_find_fn)(const char *name, uint32_t length);
typedef int32_t (*bmds_sys_syntax_scan_fn)(bmds_syntax_scan_t *scan);
typedef int32_t (*bmds_sys_tls_ctl_fn)(int32_t fd, uint32_t op, void *arg);
typedef int32_t (*bmds_sys_gui_screen_capture_fn)(int32_t conn, bmds_screen_capture_t *capture);
typedef int32_t (*bmds_sys_file_map_fn)(int32_t fd, int64_t offset, uint32_t length, void **addr);
typedef int32_t (*bmds_sys_file_unmap_fn)(void *addr);
typedef int32_t (*bmds_sys_gpio_ctl_fn)(int32_t fd, uint32_t op, void *arg);
typedef int32_t (*bmds_sys_i2c_ctl_fn)(int32_t fd, uint32_t op, void *arg);
typedef int32_t (*bmds_sys_spi_ctl_fn)(int32_t fd, uint32_t op, void *arg);
typedef int32_t (*bmds_sys_rmt_ctl_fn)(int32_t fd, uint32_t op, void *arg);
typedef int32_t (*bmds_sys_pwm_ctl_fn)(int32_t fd, uint32_t op, void *arg);
typedef int32_t (*bmds_sys_counterdev_ctl_fn)(int32_t fd, uint32_t op, void *arg);
typedef int32_t (*bmds_sys_parlio_ctl_fn)(int32_t fd, uint32_t op, void *arg);
typedef int32_t (*bmds_sys_write_now_fn)(int32_t fd, const void *buf, uint32_t size);
typedef int32_t (*bmds_sys_adc_ctl_fn)(int32_t fd, uint32_t op, void *arg);
typedef int32_t (*bmds_sys_net_scan_fn)(uint32_t index, bmds_net_ap_t *out, uint32_t count);
typedef int32_t (*bmds_sys_power_info_fn)(bmds_power_info_t *info);
typedef int32_t (*bmds_sys_power_watch_fn)(uint32_t flags);
typedef int32_t (*bmds_sys_imu_config_fn)(int32_t fd, const bmds_imu_config_t *set, bmds_imu_config_t *got);
typedef int32_t (*bmds_sys_imu_status_fn)(int32_t fd, bmds_imu_status_t *status);

/** @brief Ends the program with @p status (0-255; its exit status in the shell). */
static inline void bmds_exit(int32_t status) {
        ((bmds_sys_exit_fn)bmds_sys->slot[BMDS_SYS_EXIT])(status);
        for (;;) {}
}

/** @brief Reads up to @p size bytes; 0 at end of file. Blocks until some data is there. */
static inline int32_t bmds_read(int32_t fd, void *buf, uint32_t size) {
        return ((bmds_sys_read_fn)bmds_sys->slot[BMDS_SYS_READ])(fd, buf, size);
}

/** @brief Writes all of @p size bytes (or fails); returns @p size. */
static inline int32_t bmds_write(int32_t fd, const void *buf, uint32_t size) {
        return ((bmds_sys_write_fn)bmds_sys->slot[BMDS_SYS_WRITE])(fd, buf, size);
}

/** @brief Closes @p fd. */
static inline int32_t bmds_close(int32_t fd) {
        return ((bmds_sys_close_fn)bmds_sys->slot[BMDS_SYS_CLOSE])(fd);
}

/** @brief Moves @p fd's position; the new one goes to @p position (may be NULL). */
static inline int32_t bmds_seek(int32_t fd, int64_t offset, uint32_t whence, int64_t *position) {
        return ((bmds_sys_seek_fn)bmds_sys->slot[BMDS_SYS_SEEK])(fd, offset, whence, position);
}

/** @brief Returns 1 if @p fd is a terminal, 0 if not. */
static inline int32_t bmds_isatty(int32_t fd) {
        return ((bmds_sys_isatty_fn)bmds_sys->slot[BMDS_SYS_ISATTY])(fd);
}

/**
 * @brief Allocates @p size bytes aligned to @p align (a power of two; 0 for
 *        `BMDS_MEM_ALIGN`), from PSRAM unless @p flags say otherwise.
 * @return The memory, or NULL (no memory, a bad alignment, unknown flags).
 *         The kernel frees what a program still holds when it ends.
 */
static inline void *bmds_mem_alloc(uint32_t size, uint32_t align, uint32_t flags) {
        return ((bmds_sys_mem_alloc_fn)bmds_sys->slot[BMDS_SYS_MEM_ALLOC])(size, align, flags);
}

/** @brief Frees memory from `bmds_mem_alloc` (NULL is ignored). */
static inline void bmds_mem_free(void *ptr) {
        ((bmds_sys_mem_free_fn)bmds_sys->slot[BMDS_SYS_MEM_FREE])(ptr);
        return;
}

/**
 * @brief Resizes memory from `bmds_mem_alloc` (NULL @p ptr allocates), keeping
 *        its contents up to the smaller size.
 * @return The memory (maybe moved), or NULL with @p ptr untouched.
 */
static inline void *bmds_mem_realloc(void *ptr, uint32_t size, uint32_t flags) {
        return ((bmds_sys_mem_realloc_fn)bmds_sys->slot[BMDS_SYS_MEM_REALLOC])(ptr, size, flags);
}

/*
 * Paths: absolute, or relative to the program's current directory (its
 * own: it starts as the shell's, and `chdir` changes only the program's).
 * A path longer than `BMDS_PATH_MAX` fails with `BMDS_ENAMETOOLONG`.
 */

/**
 * @brief Opens a file (or a device: `/dev/null`, `/dev/console`).
 * @return The new fd (the lowest free one), or an error (`BMDS_EINVAL` for
 *         unknown flags or neither `BMDS_O_READ` nor `BMDS_O_WRITE`).
 */
static inline int32_t bmds_open(const char *path, uint32_t flags) {
        return ((bmds_sys_open_fn)bmds_sys->slot[BMDS_SYS_OPEN])(path, flags);
}

/** @brief Describes the file at @p path (`info->size` set by the caller). */
static inline int32_t bmds_stat(const char *path, bmds_stat_t *info) {
        return ((bmds_sys_stat_fn)bmds_sys->slot[BMDS_SYS_STAT])(path, info);
}

/**
 * @brief Describes what @p fd refers to: a file (with its size now) or a
 *        device (a terminal, a pipe), and the fd's open mode; attributes
 *        and time are 0 (`bmds_stat` has them).
 */
static inline int32_t bmds_fstat(int32_t fd, bmds_stat_t *info) {
        return ((bmds_sys_fstat_fn)bmds_sys->slot[BMDS_SYS_FSTAT])(fd, info);
}

/** @brief Creates a directory (its parent must exist). */
static inline int32_t bmds_mkdir(const char *path) {
        return ((bmds_sys_path_fn)bmds_sys->slot[BMDS_SYS_MKDIR])(path);
}

/** @brief Removes an empty directory. */
static inline int32_t bmds_rmdir(const char *path) {
        return ((bmds_sys_path_fn)bmds_sys->slot[BMDS_SYS_RMDIR])(path);
}

/** @brief Removes a file (not a directory: `BMDS_EISDIR`; not while open: `BMDS_EBUSY`). */
static inline int32_t bmds_unlink(const char *path) {
        return ((bmds_sys_path_fn)bmds_sys->slot[BMDS_SYS_UNLINK])(path);
}

/**
 * @brief Renames or moves a file or directory within one filesystem
 *        (`BMDS_EXDEV` across them; `BMDS_EEXIST` if @p to exists).
 */
static inline int32_t bmds_rename(const char *from, const char *to) {
        return ((bmds_sys_rename_fn)bmds_sys->slot[BMDS_SYS_RENAME])(from, to);
}

/** @brief Opens a directory for `bmds_readdir`. @return A directory handle (>= 0). */
static inline int32_t bmds_opendir(const char *path) {
        return ((bmds_sys_path_fn)bmds_sys->slot[BMDS_SYS_OPENDIR])(path);
}

/**
 * @brief Reads the next entry of a directory (without `.` and `..`).
 * @param info Filled as by `bmds_stat` (may be NULL).
 * @param name Gets the entry's name, NUL-terminated, cut to @p size - 1
 *             bytes (at a character boundary) if longer.
 * @return The name's full length (more than @p size - 1 if it was cut),
 *         0 at the end, or an error.
 */
static inline int32_t bmds_readdir(int32_t dir, bmds_stat_t *info, char *name, uint32_t size) {
        return ((bmds_sys_readdir_fn)bmds_sys->slot[BMDS_SYS_READDIR])(dir, info, name, size);
}

/** @brief Closes a directory handle. */
static inline int32_t bmds_closedir(int32_t dir) {
        return ((bmds_sys_close_fn)bmds_sys->slot[BMDS_SYS_CLOSEDIR])(dir);
}

/**
 * @brief Copies the program's current directory (absolute) to @p buf.
 * @return Its length (without the NUL), or `BMDS_ERANGE` if @p size is too small.
 */
static inline int32_t bmds_getcwd(char *buf, uint32_t size) {
        return ((bmds_sys_getcwd_fn)bmds_sys->slot[BMDS_SYS_GETCWD])(buf, size);
}

/** @brief Changes the program's current directory. */
static inline int32_t bmds_chdir(const char *path) {
        return ((bmds_sys_path_fn)bmds_sys->slot[BMDS_SYS_CHDIR])(path);
}

/** @brief Returns a new fd, the lowest free one >= @p min_fd, for what @p fd refers to. */
static inline int32_t bmds_dup(int32_t fd, int32_t min_fd) {
        return ((bmds_sys_fd2_fn)bmds_sys->slot[BMDS_SYS_DUP])(fd, min_fd);
}

/** @brief Makes @p to refer to what @p fd does (closing @p to first); returns @p to. */
static inline int32_t bmds_dup2(int32_t fd, int32_t to) {
        return ((bmds_sys_fd2_fn)bmds_sys->slot[BMDS_SYS_DUP2])(fd, to);
}

/** @brief Reads clock @p clock (`BMDS_CLOCK_...`) into @p ns. */
static inline int32_t bmds_clock_get(uint32_t clock, int64_t *ns) {
        return ((bmds_sys_clock_get_fn)bmds_sys->slot[BMDS_SYS_CLOCK_GET])(clock, ns);
}

/**
 * @brief Sleeps at least @p ns nanoseconds: rounded up to the kernel's tick (1 ms), but a
 *        thread with a real-time policy (`sched`, from 2026-10-12) wakes from a hardware timer,
 *        tens of microseconds after the time.
 * @return 0, or `BMDS_EINTR` (a signal is due).
 */
static inline int32_t bmds_sleep(int64_t ns) {
        return ((bmds_sys_sleep_fn)bmds_sys->slot[BMDS_SYS_SLEEP])(ns);
}

/**
 * @brief Returns 1 while a `BMDS_SIGINT` is pending (Ctrl-C sends it, with
 *        `BMDS_TERM_SIGNALS`), else 0. By default `SIGINT` ends the program;
 *        one that catches it (`bmds_sig_action`) can poll this, and takes the
 *        signal with `bmds_sig_take` (until then, blocking calls return `BMDS_EINTR`).
 */
static inline int32_t bmds_interrupted(void) {
        return ((bmds_sys_void_fn)bmds_sys->slot[BMDS_SYS_INTERRUPTED])();
}

/**
 * @brief Describes the terminal @p fd refers to (`BMDS_ENOTTY` if it isn't one).
 */
static inline int32_t bmds_term_get(int32_t fd, bmds_term_t *term) {
        return ((bmds_sys_term_get_fn)bmds_sys->slot[BMDS_SYS_TERM_GET])(fd, term);
}

/**
 * @brief Sets the modes (`BMDS_TERM_...`) of the terminal @p fd refers to.
 *        The shell gets the modes it had back when the program ends.
 */
static inline int32_t bmds_term_set(int32_t fd, uint32_t flags) {
        return ((bmds_sys_term_set_fn)bmds_sys->slot[BMDS_SYS_TERM_SET])(fd, flags);
}

/** @brief Describes memory: that `bmds_mem_alloc` with @p flags uses, and the program's. */
static inline int32_t bmds_mem_info(uint32_t flags, bmds_mem_info_t *info) {
        return ((bmds_sys_mem_info_fn)bmds_sys->slot[BMDS_SYS_MEM_INFO])(flags, info);
}

/** @brief Fills @p buf with random bytes from the hardware generator. */
static inline int32_t bmds_random(void *buf, uint32_t size) {
        return ((bmds_sys_random_fn)bmds_sys->slot[BMDS_SYS_RANDOM])(buf, size);
}

/** @brief Sets a file's modification time (ns since 1970-01-01 UTC; FAT keeps 2 s). */
static inline int32_t bmds_set_mtime(const char *path, int64_t ns) {
        return ((bmds_sys_set_mtime_fn)bmds_sys->slot[BMDS_SYS_SET_MTIME])(path, ns);
}

/**
 * @brief Sets the size of the file @p fd (open for writing) refers to: cut,
 *        or grown with zeros. Its position stays.
 * @return 0, or `BMDS_EBADF`, `BMDS_EINVAL` (negative @p size, or not a file),
 *         `BMDS_ENOSPC`, ...
 */
static inline int32_t bmds_ftruncate(int32_t fd, int64_t size) {
        return ((bmds_sys_ftruncate_fn)bmds_sys->slot[BMDS_SYS_FTRUNCATE])(fd, size);
}

/*
 * Symbolic links. FAT has none: they are emulated as Cygwin does
 * (a System file holding "!<symlink>" and the target), so Cygwin on a PC
 * sees them too. open, stat, opendir, chdir, set_mtime and running a
 * program follow them (at most 8 in a row: BMDS_ELOOP); unlink, rename and
 * lstat act on the link itself.
 */

/**
 * @brief Makes @p path a symbolic link to @p target (absolute, or relative
 *        to the link's directory; it needn't exist).
 * @return 0, or `BMDS_EEXIST`, `BMDS_EINVAL` (empty or longer than
 *         `BMDS_PATH_MAX`), `BMDS_ENOENT`, ...
 */
static inline int32_t bmds_symlink(const char *target, const char *path) {
        return ((bmds_sys_symlink_fn)bmds_sys->slot[BMDS_SYS_SYMLINK])(target, path);
}

/**
 * @brief Reads the target of the symbolic link @p path into @p buf,
 *        NUL-terminated, cut to @p size - 1 bytes (at a character boundary).
 * @return The target's full length, or `BMDS_EINVAL` (not a link), `BMDS_ENOENT`, ...
 */
static inline int32_t bmds_readlink(const char *path, char *buf, uint32_t size) {
        return ((bmds_sys_readlink_fn)bmds_sys->slot[BMDS_SYS_READLINK])(path, buf, size);
}

/** @brief As `bmds_stat`, but a link is described itself (`BMDS_TYPE_LINK`, the target's length). */
static inline int32_t bmds_lstat(const char *path, bmds_stat_t *info) {
        return ((bmds_sys_stat_fn)bmds_sys->slot[BMDS_SYS_LSTAT])(path, info);
}

/*
 * Processes. Every program is a process with an id; it starts others with
 * vfork and exec, as on Unix systems without an MMU: the child runs in the
 * parent's memory, on its stack, until it execs or exits, and the parent
 * waits until then. The SDK's vfork(), posix_spawn() and execve() wrap
 * these calls (a C function can't use proc_vfork directly: it returns
 * twice, the second time through the SDK's saved registers).
 */

/**
 * @brief Starts a child process in the calling task: from now until
 *        `bmds_proc_exec` or `bmds_proc_vfork_exit`, system calls act on
 *        the child's descriptors and directory (copies of the caller's).
 *        Memory stays the caller's: what the child allocates is the parent's.
 * @return 0 (now the child), or `BMDS_EAGAIN` (too many processes, or a
 *         child already vforking again), `BMDS_ENOMEM`.
 */
static inline int32_t bmds_proc_vfork(void) {
        return ((bmds_sys_void_fn)bmds_sys->slot[BMDS_SYS_PROC_VFORK])();
}

/**
 * @brief Runs the program at @p path with @p argv and @p envp (both
 *        NULL-terminated; copied). Descriptors flagged `BMDS_FD_CLOEXEC` are
 *        closed, the others stay.
 *
 * @p path may be a BMDS program; a script starting `#!interpreter [arg]`
 * (run as `interpreter [arg] path argv[1]...`: an existing file, `/bin/sh`
 * or `/bin/bash` for the BMDS shell, `/usr/bin/env name` with `name` looked
 * up on `PATH` in @p envp as the shell does; at most 4 nested); a `.sh`
 * file (the shell runs it); or `/bin/sh` itself (the BMDS shell, so
 * `system()` and `popen()` work).
 *
 * In a vfork child: the child becomes that program, running on its own,
 * and the call returns in the parent with the child's id (> 0). Else the
 * calling program is replaced (same id, descriptors and directory) and
 * the call doesn't return.
 * @return The child's id, or `BMDS_ENOENT`, `BMDS_ENOEXEC` (neither a
 *         program nor a script), `BMDS_ELOOP` (interpreters nested too deep),
 *         `BMDS_EACCES` (a directory), `BMDS_ENOMEM`, `BMDS_E2BIG`, ...
 *         (the caller is still what it was).
 */
static inline int32_t bmds_proc_exec(const char *path, char *const *argv, char *const *envp) {
        return ((bmds_sys_proc_exec_fn)bmds_sys->slot[BMDS_SYS_PROC_EXEC])(path, argv, envp);
}

/**
 * @brief Ends a vfork child that didn't exec, with @p status (0-255).
 * @return In the parent again: the child's id; `BMDS_EINVAL` if not a vfork child.
 */
static inline int32_t bmds_proc_vfork_exit(int32_t status) {
        return ((bmds_sys_int_fn)bmds_sys->slot[BMDS_SYS_PROC_VFORK_EXIT])(status);
}

/**
 * @brief Waits for child @p pid (-1: any child) to end and frees it.
 * @param status Gets how it ended (may be NULL), in Linux's layout: the
 *               exit status in bits 8-15, or for a killed child the signal
 *               in bits 0-6 (2, SIGINT, for Ctrl-C).
 * @param flags  `BMDS_WAIT_NOHANG`, `BMDS_WAIT_UNTRACED`, `BMDS_WAIT_CONTINUED`
 *               (a stopped or continued child is reported, not freed).
 * @return The child's id, 0 with `BMDS_WAIT_NOHANG` if none has ended,
 *         `BMDS_ECHILD` (no such child), `BMDS_EINTR` (a signal is due).
 */
static inline int32_t bmds_proc_wait(int32_t pid, int32_t *status, uint32_t flags) {
        return ((bmds_sys_proc_wait_fn)bmds_sys->slot[BMDS_SYS_PROC_WAIT])(pid, status, flags);
}

/**
 * @brief Makes a pipe: @p fds[0] reads what @p fds[1] writes.
 * @param flags `BMDS_O_CLOEXEC` (both ends).
 * @return 0, or `BMDS_EMFILE`, `BMDS_ENOMEM`, `BMDS_EINVAL`.
 */
static inline int32_t bmds_pipe(int32_t *fds, uint32_t flags) {
        return ((bmds_sys_pipe_fn)bmds_sys->slot[BMDS_SYS_PIPE])(fds, flags);
}

/** @brief Returns the calling process's id, its parent's, its process group's or the calling thread's (`BMDS_PROC_...`). */
static inline int32_t bmds_proc_id(uint32_t which) {
        return ((bmds_sys_uint_fn)bmds_sys->slot[BMDS_SYS_PROC_ID])(which);
}

/**
 * @brief Sets @p fd's flags (`BMDS_FD_CLOEXEC`), or with @p flags -1 only reads them.
 * @return The flags (as they are now), or `BMDS_EBADF`, `BMDS_EINVAL`.
 */
static inline int32_t bmds_fd_flags(int32_t fd, int32_t flags) {
        return ((bmds_sys_fd2_fn)bmds_sys->slot[BMDS_SYS_FD_FLAGS])(fd, flags);
}

/*
 * Signals (devplan/programs.md §15). The kernel keeps each process's
 * actions, mask and pending signals; a signal is due when it is pending,
 * not blocked, and either caught or one that ends the process. Signals are
 * looked at between system calls: a due signal that ends the process ends
 * it (at once if it is computing, as its call returns if it is in one); a
 * due caught signal wakes a blocked call (BMDS_EINTR) and waits to be taken.
 */

/**
 * @brief Registers the word the kernel sets non-zero while a signal is due
 *        for the caller (NULL: none). The SDK checks it after each call and
 *        takes due signals with `bmds_sig_take`.
 * @return 0.
 */
static inline int32_t bmds_sig_setup(volatile uint32_t *hint) {
        return ((bmds_sys_sig_setup_fn)bmds_sys->slot[BMDS_SYS_SIG_SETUP])(hint);
}

/**
 * @brief Sets what @p sig does: `BMDS_SIG_DEFAULT`, `BMDS_SIG_IGNORE` or `BMDS_SIG_CATCH`;
 *        `BMDS_SIG_QUERY` only reads it (a new program inherits ignored signals).
 * @return The previous action, or `BMDS_EINVAL` (`BMDS_SIGKILL`, `BMDS_SIGSTOP`
 *         except to query, not 1-31, an unknown action).
 */
static inline int32_t bmds_sig_action(int32_t sig, uint32_t action) {
        return ((bmds_sys_sig_action_fn)bmds_sys->slot[BMDS_SYS_SIG_ACTION])(sig, action);
}

/**
 * @brief Changes the mask (`BMDS_SIG_BLOCK`, `BMDS_SIG_UNBLOCK`, `BMDS_SIG_SETMASK`;
 *        bit `sig - 1`). `BMDS_SIGKILL` and `BMDS_SIGSTOP` are never blocked.
 *        Unblocking a pending signal that ends the process ends it.
 * @return The previous mask, or `BMDS_EINVAL`.
 */
static inline int32_t bmds_sig_mask(uint32_t how, uint32_t set) {
        return ((bmds_sys_sig_mask_fn)bmds_sys->slot[BMDS_SYS_SIG_MASK])(how, set);
}

/** @brief Returns the pending signals (bit `sig - 1`). */
static inline int32_t bmds_sig_pending(void) {
        return ((bmds_sys_void_fn)bmds_sys->slot[BMDS_SYS_SIG_PENDING])();
}

/**
 * @brief Takes the lowest due caught signal off the pending set.
 *
 * With `BMDS_SIG_TERMINATE` in @p info->flags, the caller must end with
 * `bmds_proc_exit_signal(signo)` instead: a vfork child, which only its
 * program can return from.
 *
 * @param info Filled (may be NULL).
 * @return The signal, or 0 if none is due.
 */
static inline int32_t bmds_sig_take(bmds_siginfo_t *info) {
        return ((bmds_sys_sig_take_fn)bmds_sys->slot[BMDS_SYS_SIG_TAKE])(info);
}

/**
 * @brief Sets the mask to @p mask and waits until a signal is due (the mask
 *        stays: put the old one back after taking the signals).
 * @return `BMDS_EINTR`.
 */
static inline int32_t bmds_sig_suspend(uint32_t mask) {
        return ((bmds_sys_uint_fn)bmds_sys->slot[BMDS_SYS_SIG_SUSPEND])(mask);
}

/**
 * @brief Sends @p sig (0: only checks) to @p pid: > 0 that process (one that
 *        ended and hasn't been waited for too); 0 the caller's process group;
 *        -1 every process but the caller; < -1 the group -@p pid.
 *
 * Pid 1 (the serial shell) gets only the signals it has an action for.
 * @return 0, or `BMDS_ESRCH` (no such process), `BMDS_EINVAL` (not 0-31),
 *         `BMDS_EPERM` (`SIGKILL` or `SIGSTOP` to pid 1).
 */
static inline int32_t bmds_proc_kill(int32_t pid, int32_t sig) {
        return ((bmds_sys_proc_kill_fn)bmds_sys->slot[BMDS_SYS_PROC_KILL])(pid, sig);
}

/**
 * @brief Ends the caller as killed by @p sig (its parent sees the signal).
 * @return In a vfork child, in the parent again: the child's id; else doesn't
 *         return (`BMDS_EINVAL` if @p sig isn't 1-31).
 */
static inline int32_t bmds_proc_exit_signal(int32_t sig) {
        return ((bmds_sys_int_fn)bmds_sys->slot[BMDS_SYS_PROC_EXIT_SIGNAL])(sig);
}

/**
 * @brief Waits until one of @p count descriptors is ready for what its entry
 *        asks, @p timeout_ms passes (negative: never; 0: only checks), or a
 *        signal is due.
 *
 * A terminal in line mode is readable once a whole line is typed (polling
 * edits and echoes it as reading would). With @p mask, the signal mask is
 * `*mask` for the wait and stays so when the call returns: the caller runs
 * its handlers under it, then restores its own (`ppoll`, `pselect`).
 *
 * @return How many entries have `revents`; 0 at the timeout; `BMDS_EINTR`,
 *         `BMDS_EINVAL` (more than `BMDS_POLL_MAX`, or a bad `size`),
 *         `BMDS_EFAULT`.
 */
static inline int32_t bmds_io_poll(bmds_pollfd_t *fds, uint32_t count, int32_t timeout_ms, const uint32_t *mask) {
        return ((bmds_sys_io_poll_fn)bmds_sys->slot[BMDS_SYS_IO_POLL])(fds, count, timeout_ms, mask);
}

/**
 * @brief Process groups and sessions (`BMDS_GROUP_...`), as `getpgid`,
 *        `setpgid`, `getsid` and `setsid` (devplan/processes.md §3.6).
 *
 * `BMDS_GROUP_SET` moves the caller or a child of it, in its session and
 * not a session leader, to a group of that session or one of its own.
 * `BMDS_GROUP_NEW_SESSION` fails for a process that leads a group.
 * @return The group or session's id (`GET`, `SESSION`, `NEW_SESSION`), 0
 *         (`SET`); or `BMDS_ESRCH`, `BMDS_EPERM`, `BMDS_EINVAL`.
 */
static inline int32_t bmds_proc_group(uint32_t op, int32_t pid, int32_t pgid) {
        return ((bmds_sys_proc_group_fn)bmds_sys->slot[BMDS_SYS_PROC_GROUP])(op, pid, pgid);
}

/**
 * @brief The foreground process group of the terminal @p fd, the caller's
 *        controlling terminal: sets it to @p pgid (> 0; a group of the
 *        caller's session), or with @p pgid 0 only reads it (`tcsetpgrp`,
 *        `tcgetpgrp`).
 * @return The foreground group; or `BMDS_EBADF`, `BMDS_ENOTTY` (not a
 *         terminal, or not the caller's), `BMDS_EPERM` (no such group in the
 *         session), `BMDS_EINVAL`.
 */
static inline int32_t bmds_term_foreground(int32_t fd, int32_t pgid) {
        return ((bmds_sys_term_foreground_fn)bmds_sys->slot[BMDS_SYS_TERM_FOREGROUND])(fd, pgid);
}

/*
 * Threads (devplan/processes.md §3.10): a process's threads share its
 * memory, descriptors, directory and signal actions; each has its own
 * stack, thread pointer, signal mask and hint word. musl's pthreads are
 * built on these calls; programs use those.
 */

/**
 * @brief Starts a thread in the calling process: `thread->entry(thread->arg)`
 *        with `tp` = `thread->tls`, the caller's signal mask, and a stack of
 *        `thread->stack_size` bytes the kernel allocates. Its id is written to
 *        `*thread->tid` before it runs. When `entry` returns, the thread ends
 *        with that status (`thread_exit`).
 * @return Its id (> 0), or `BMDS_EAGAIN` (the process is ending), `BMDS_ENOMEM`,
 *         `BMDS_EINVAL`.
 */
static inline int32_t bmds_thread_start(const bmds_thread_t *thread) {
        return ((bmds_sys_thread_start_fn)bmds_sys->slot[BMDS_SYS_THREAD_START])(thread);
}

/**
 * @brief Ends the calling thread. @p release (a block from `mem_alloc`, or
 *        NULL) is freed as it ends. Once it is gone, its clear word (if any)
 *        becomes 0 and one `futex` waiter on it is woken. The last thread's
 *        end ends the process with @p status, as `exit`.
 */
static inline void bmds_thread_exit(int32_t status, void *release) {
        ((bmds_sys_thread_exit_fn)bmds_sys->slot[BMDS_SYS_THREAD_EXIT])(status, release);
}

/**
 * @brief Waits on, or wakes, threads waiting on @p word (`BMDS_FUTEX_...`).
 *
 * `BMDS_FUTEX_WAIT` sleeps while `*word == value`, checked atomically
 * against wakes, until woken, @p timeout_ns passes (negative: never), or a
 * signal is due for the thread.
 * @return `WAIT`: 0, or `BMDS_EAGAIN` (the word held another value),
 *         `BMDS_ETIMEDOUT`, `BMDS_EINTR`; `WAKE`, `REQUEUE`: how many were
 *         woken. `BMDS_EINVAL` for a misaligned word or an unknown operation.
 */
static inline int32_t bmds_futex(volatile int32_t *word, uint32_t op, int32_t value, int64_t timeout_ns,
                                 volatile int32_t *word2, int32_t count2) {
        return ((bmds_sys_futex_fn)bmds_sys->slot[BMDS_SYS_FUTEX])(word, op, value, timeout_ns, word2, count2);
}

/**
 * @brief Sends @p sig (0: only a check) to thread @p tid of the calling
 *        process. Caught, it is due for that thread only; otherwise it acts on
 *        the process as any signal. `BMDS_THREAD_WAKE` also ends the call the
 *        thread is blocked in, or its next one (`BMDS_EINTR`).
 * @return 0, or `BMDS_ESRCH`, `BMDS_EINVAL`.
 */
static inline int32_t bmds_thread_kill(int32_t tid, int32_t sig, uint32_t flags) {
        return ((bmds_sys_thread_kill_fn)bmds_sys->slot[BMDS_SYS_THREAD_KILL])(tid, sig, flags);
}

/**
 * @brief Sets the calling thread's clear word (`set_tid_address`): when the
 *        thread has ended it becomes 0 and one `futex` waiter on it is woken.
 * @return The thread's id.
 */
static inline int32_t bmds_thread_clear(volatile int32_t *word) {
        return ((bmds_sys_thread_clear_fn)bmds_sys->slot[BMDS_SYS_THREAD_CLEAR])(word);
}

/**
 * @brief Tells what the file @p path is, as a MIME type (freedesktop.org's
 *        names: "text/plain", "image/png", "application/x-executable"): by
 *        its name's extension, and when that says nothing, by its first 512
 *        bytes (magic numbers, else text or "application/octet-stream"). A
 *        directory is "inode/directory", a device "inode/chardevice", an empty
 *        file "application/x-zerosize". Symbolic links are followed. With
 *        `BMDS_FILE_TYPE_NAME` nothing is read, and a name not known is
 *        "application/octet-stream"; with `BMDS_FILE_TYPE_CONTENT` the name is
 *        not used. The same file always gets the same answer.
 *        (Slot 58, appended 2026-10-07: check `bmds_sys_has()`.)
 * @param out Gets the type, NUL-ended; `BMDS_FILE_TYPE_MAX` + 1 bytes always fit.
 * @return The type's length, or `-BMDS_ERANGE` (@p size too small),
 *         `-BMDS_ENOENT`, `-BMDS_EINVAL` (an unknown flag), `-BMDS_EIO`...
 */
static inline int32_t bmds_file_type(const char *path, uint32_t flags, char *out, uint32_t size) {
        return ((bmds_sys_file_type_fn)bmds_sys->slot[BMDS_SYS_FILE_TYPE])(path, flags, out, size);
}

/**
 * @brief Finds a system configuration parameter (slots 59-65, appended 2026-10-07: check
 *        `bmds_sys_has(BMDS_SYS_SYSCONF_FIND)`).
 * @return Its id for the rest of the boot (>= 0), or `-BMDS_ENOENT`.
 */
static inline int32_t bmds_sysconf_find(const char *key) {
        return ((bmds_sys_sysconf_find_fn)bmds_sys->slot[BMDS_SYS_SYSCONF_FIND])(key);
}

/**
 * @brief Copies a text of parameter @p id into @p out, NUL-ended: its value, default, saved
 *        value, key, help or choices (`BMDS_SYSCONF_FIELD_...`).
 *        `BMDS_SYSCONF_VALUE_MAX` + 1 bytes always fit.
 * @return The text's length, or `-BMDS_ERANGE` (@p size too small), `-BMDS_ENOENT` (no such
 *         id; no saved value), `-BMDS_EINVAL` (an unknown field).
 */
static inline int32_t bmds_sysconf_get(int32_t id, uint32_t field, char *out, uint32_t size) {
        return ((bmds_sys_sysconf_get_fn)bmds_sys->slot[BMDS_SYS_SYSCONF_GET])(id, field, out, size);
}

/**
 * @brief Fills @p info (its `size` set) about parameter @p id.
 * @return 0, or `-BMDS_ENOENT`, `-BMDS_EINVAL` (`size`).
 */
static inline int32_t bmds_sysconf_info(int32_t id, bmds_sysconf_info_t *info) {
        return ((bmds_sys_sysconf_info_fn)bmds_sys->slot[BMDS_SYS_SYSCONF_INFO])(id, info);
}

/**
 * @brief Changes parameter @p id: `BMDS_SYSCONF_OP_SET` (to @p value, checked against its type
 *        and limits), `_SETDEF`, `_REVERT` (none save), or `_SAVE` (`BMDS_SYSCONF_ALL`: every
 *        changed one). Watchers are told of a changed value.
 * @return 0, or `-BMDS_ENOENT` (no such id; a path that must exist), `-BMDS_EINVAL` (not of the
 *         type; an unknown op), `-BMDS_ERANGE` (outside its limits), `-BMDS_ENOTDIR`, `-BMDS_EIO`
 *         (saving).
 */
static inline int32_t bmds_sysconf_set(int32_t id, uint32_t op, const char *value) {
        return ((bmds_sys_sysconf_set_fn)bmds_sys->slot[BMDS_SYS_SYSCONF_SET])(id, op, value);
}

/**
 * @brief Lists: the first parameter after id @p after (-1: from the start), in key order, whose
 *        key is @p prefix or under it (`wm/palette` gives `wm/palette/...`; "" all).
 * @return Its id, or `-BMDS_ENOENT` at the end.
 */
static inline int32_t bmds_sysconf_next(const char *prefix, int32_t after) {
        return ((bmds_sys_sysconf_next_fn)bmds_sys->slot[BMDS_SYS_SYSCONF_NEXT])(prefix, after);
}

/**
 * @brief Declares the program's own parameter. A saved value for it applies now; declaring it
 *        again (a program started twice) with the same type gives the same id.
 * @return Its id, or `-BMDS_EEXIST` (declared with another type), `-BMDS_EINVAL` (the key, the
 *         type, the default), `-BMDS_ENOSPC` (64 declared already).
 */
static inline int32_t bmds_sysconf_declare(const bmds_sysconf_param_t *param) {
        return ((bmds_sys_sysconf_declare_fn)bmds_sys->slot[BMDS_SYS_SYSCONF_DECLARE])(param);
}

/**
 * @brief Watches the parameters under @p prefix ("" all): a new descriptor whose reads give
 *        whole `uint32_t` records, the id of each parameter changed (once until read), or
 *        `BMDS_SYSCONF_OVERFLOW` when more changed than it kept. A read waits while nothing
 *        changed; `io_poll` reports `BMDS_POLL_IN` when something did. A size that isn't a
 *        multiple of 4 is `-BMDS_EINVAL`. Closing it ends the watch.
 * @param flags `BMDS_O_CLOEXEC` or 0.
 * @return The descriptor, or `-BMDS_EINVAL` (the prefix, a flag), `-BMDS_EMFILE`.
 */
static inline int32_t bmds_sysconf_watch(const char *prefix, uint32_t flags) {
        return ((bmds_sys_sysconf_watch_fn)bmds_sys->slot[BMDS_SYS_SYSCONF_WATCH])(prefix, flags);
}

/**
 * @brief Writes what the filesystems hold to their devices: a card's directories and allocation,
 *        otherwise written within a second, and `/flash`'s queue. Before a card is taken out.
 *        (Slot 66, appended 2026-10-08: check `bmds_sys_has()`.)
 * @return 0, or `-BMDS_EIO` (a device failed: what it held is lost), `-BMDS_ENOMEDIUM`...
 */
static inline int32_t bmds_sync(void) {
        return ((bmds_sys_sync_fn)bmds_sys->slot[BMDS_SYS_SYNC])();
}

/**
 * @brief Configures audio fd @p fd (opened from `/dev/dsp*` for writing) from @p set, if not
 *        NULL, then fills @p got, if not NULL, with what it chose. Queued audio plays out first.
 *        (Slots 67-70, appended 2026-10-08: check `bmds_sys_has(BMDS_SYS_AUDIO_CONFIG)`.)
 * @return 0, or `-BMDS_ENOTTY` (not an audio fd), `-BMDS_ENOTSUP` (setting a mixer's),
 *         `-BMDS_EINVAL` (a format, channel count, rate, ring over 10 s or flag not taken;
 *         `size`), `-BMDS_ENOMEM`, `-BMDS_EINTR` (while playing out).
 */
static inline int32_t bmds_audio_config(int32_t fd, const bmds_audio_config_t *set, bmds_audio_config_t *got) {
        return ((bmds_sys_audio_config_fn)bmds_sys->slot[BMDS_SYS_AUDIO_CONFIG])(fd, set, got);
}

/**
 * @brief Fills @p status (its `size` set) about audio fd @p fd and its device.
 * @return 0, or `-BMDS_ENOTTY` (not an audio or mixer fd), `-BMDS_EINVAL` (`size`).
 */
static inline int32_t bmds_audio_status(int32_t fd, bmds_audio_status_t *status) {
        return ((bmds_sys_audio_status_fn)bmds_sys->slot[BMDS_SYS_AUDIO_STATUS])(fd, status);
}

/**
 * @brief Does @p op (`BMDS_AUDIO_START`...) on audio fd @p fd; @p value is `BMDS_AUDIO_GAIN`'s,
 *        else 0. `BMDS_AUDIO_DRAIN` blocks; a signal ends it (`-BMDS_EINTR`) and it plays on.
 * @return 0, or `-BMDS_ENOTTY`, `-BMDS_ENOTSUP` (a mixer), `-BMDS_EINVAL` (an unknown op; a
 *         value out of range), `-BMDS_EINTR`.
 */
static inline int32_t bmds_audio_control(int32_t fd, uint32_t op, int32_t value) {
        return ((bmds_sys_audio_control_fn)bmds_sys->slot[BMDS_SYS_AUDIO_CONTROL])(fd, op, value);
}

/**
 * @brief Plays system sound @p sound (`BMDS_SOUND_BELL`...) on the default device, if the
 *        settings allow it (`audio/bell`, `audio/feedback`); one already sounding isn't repeated.
 * @return 0 (also when the settings say no, or there is no audio device), or `-BMDS_EINVAL`.
 */
static inline int32_t bmds_sound_play(uint32_t sound) {
        return ((bmds_sys_sound_play_fn)bmds_sys->slot[BMDS_SYS_SOUND_PLAY])(sound);
}

/**
 * @brief Opens a decoder on the sound file @p fd (readable and seekable; or, with @p fd -1,
 *        @p config's `data`): a new fd whose reads give PCM in @p config's `format`, at the
 *        file's rate and channels. `lseek` on it is in bytes of that PCM and exact; `fstat`'s
 *        size is its length when known; it is read-only. Decoding runs in the reading thread.
 *        The file's fd may be closed meanwhile, but not read or sought from another thread.
 *        (Slots 71-73, appended 2026-10-08: check `bmds_sys_has(BMDS_SYS_AUDIO_DECODE)`.)
 * @return The fd, or `-BMDS_EINVAL` (not a sound file known; a bad format, flag or size),
 *         `-BMDS_ENOTSUP` (a known format in a form not played: Ogg Opus, more than two
 *         channels; or @p fd doesn't seek), `-BMDS_EBADF`, `-BMDS_EFAULT`, `-BMDS_ENOMEM`,
 *         `-BMDS_EMFILE`, `-BMDS_EIO` (a read failed). Reads of a damaged file fail with `EIO`.
 */
static inline int32_t bmds_audio_decode(int32_t fd, const bmds_decode_config_t *config) {
        return ((bmds_sys_audio_decode_fn)bmds_sys->slot[BMDS_SYS_AUDIO_DECODE])(fd, config);
}

/**
 * @brief Fills @p info (its `size` set) about decoded fd @p fd.
 * @return 0, or `-BMDS_ENOTTY` (not a decoded fd), `-BMDS_EBADF`, `-BMDS_EFAULT`, `-BMDS_EINVAL`.
 */
static inline int32_t bmds_audio_decode_info(int32_t fd, bmds_decode_info_t *info) {
        return ((bmds_sys_audio_decode_info_fn)bmds_sys->slot[BMDS_SYS_AUDIO_DECODE_INFO])(fd, info);
}

/**
 * @brief Copies tag @p index (0 the first) of decoded fd @p fd: its key, in capitals (Vorbis
 *        comment names: `TITLE`, `ARTIST`, `ALBUM`, `TRACKNUMBER`, `DATE`...), into @p key and
 *        its value, UTF-8, into @p value, each NUL-terminated and cut at a character's end to
 *        fit (either may be NULL with a size of 0).
 * @return The value's whole length in bytes (more than @p value_size - 1: it was cut), or
 *         `-BMDS_ENOENT` (past the last), `-BMDS_ENOTTY`, `-BMDS_EBADF`.
 */
static inline int32_t bmds_audio_decode_tag(int32_t fd, uint32_t index, char *key, uint32_t key_size, char *value,
                                            uint32_t value_size) {
        return ((bmds_sys_audio_decode_tag_fn)bmds_sys->slot[BMDS_SYS_AUDIO_DECODE_TAG])(fd, index, key, key_size,
                                                                                         value, value_size);
}

/**
 * @brief A real-time client's thread (audio fd @p fd configured `BMDS_AUDIO_REALTIME`): ends
 *        the period it was given, then waits for the next and fills @p cycle (its `size` set)
 *        in; with @p cycle NULL it only ends the period. From its first period the thread runs
 *        at the real-time priority, under the device's own task; one that stays out of
 *        `audio_cycle` for 4 periods is put back to its priority until it calls again. A period
 *        not ended by its `deadline_ns` (a period after it was given) plays silence; a sample
 *        written is heard about two periods after the call returned.
 *        (Slot 74, appended 2026-10-08: check `bmds_sys_has(BMDS_SYS_AUDIO_CYCLE)`.)
 * @return 0, or `-BMDS_EINTR` (a signal: the period is late), `-BMDS_EPIPE` (the device stopped
 *         it, `audio stop`: the next call joins again), `-BMDS_EINVAL` (not real-time; `size`),
 *         `-BMDS_ENOTTY`, `-BMDS_EBADF`, `-BMDS_EBUSY` (exclusive mode taken, rejoining).
 */
static inline int32_t bmds_audio_cycle(int32_t fd, bmds_audio_cycle_t *cycle) {
        return ((bmds_sys_audio_cycle_fn)bmds_sys->slot[BMDS_SYS_AUDIO_CYCLE])(fd, cycle);
}

/**
 * @brief Configures MIDI fd @p fd (`/dev/midiN`, `/dev/midi`, `/dev/midinew`; its `size` set in
 *        each struct) from @p set, unless NULL, and fills @p got, unless NULL, with the result.
 *        Fds read bytes until configured `BMDS_MIDI_EVENTS`. `BMDS_MIDI_CREATE` makes a
 *        virtual port, once, on `/dev/midinew` only; it ends with the fd.
 *        (Slots 75-77, appended 2026-10-08: check `bmds_sys_has(BMDS_SYS_MIDI_CONFIG)`.)
 * @return 0, or `-BMDS_EINVAL` (a flag, size or name not taken), `-BMDS_ENOSPC` (no port left),
 *         `-BMDS_ENOTTY` (not a MIDI fd), `-BMDS_EBADF`.
 */
static inline int32_t bmds_midi_config(int32_t fd, const bmds_midi_config_t *set, bmds_midi_config_t *got) {
        return ((bmds_sys_midi_config_fn)bmds_sys->slot[BMDS_SYS_MIDI_CONFIG])(fd, set, got);
}

/**
 * @brief Fills @p status (its `size` set) with MIDI fd @p fd's port and counters.
 * @return 0, or `-BMDS_ENOTTY`, `-BMDS_EBADF`, `-BMDS_EINVAL` (`size`).
 */
static inline int32_t bmds_midi_status(int32_t fd, bmds_midi_status_t *status) {
        return ((bmds_sys_midi_status_fn)bmds_sys->slot[BMDS_SYS_MIDI_STATUS])(fd, status);
}

/**
 * @brief Does @p op (`BMDS_MIDI_CONNECT`...) on MIDI fd @p fd, with @p value a port's number.
 * @return 0, or `-BMDS_ENOENT` (no such port or connection), `-BMDS_EEXIST` (connected),
 *         `-BMDS_EINVAL` (a side missing; an op not known; no port yet), `-BMDS_ENOSPC` (no
 *         connection left), `-BMDS_ENOTTY`, `-BMDS_EBADF`.
 */
static inline int32_t bmds_midi_control(int32_t fd, uint32_t op, int32_t value) {
        return ((bmds_sys_midi_control_fn)bmds_sys->slot[BMDS_SYS_MIDI_CONTROL])(fd, op, value);
}

/**
 * @brief Opens a General MIDI synth on a SoundFont (@p config, its `size` set): a new fd. Write
 *        `bmds_synth_event_t` records (whole ones) and read whole frames; neither waits. Fonts are
 *        loaded once and shared while any synth plays them; the first open of a font waits for it
 *        to load (TimGM6mb: 0.72 s from the card), and stays loaded after its last synth until memory
 *        runs short (`synth/keep-fonts`). Its output is at `synth/gain` (dB, -10 by default: headroom
 *        for many notes at once).
 *        (Slots 78-79, appended 2026-10-08: check `bmds_sys_has(BMDS_SYS_AUDIO_SYNTH)`.)
 * @return The fd, or `-BMDS_EINVAL` (a rate, channel count, format, voice count or flag),
 *         `-BMDS_ENOENT` (no font there), `-BMDS_ENOMEM`, `-BMDS_EBUSY` (four fonts loaded already),
 *         `-BMDS_EIO` (a damaged font), `-BMDS_EMFILE`.
 */
static inline int32_t bmds_audio_synth(const bmds_synth_config_t *config) {
        return ((bmds_sys_audio_synth_fn)bmds_sys->slot[BMDS_SYS_AUDIO_SYNTH])(config);
}

/**
 * @brief Fills @p info (its `size` set) with synth fd @p fd's state.
 * @return 0, or `-BMDS_ENOTTY`, `-BMDS_EBADF`, `-BMDS_EINVAL` (`size`).
 */
static inline int32_t bmds_audio_synth_info(int32_t fd, bmds_synth_info_t *info) {
        return ((bmds_sys_audio_synth_info_fn)bmds_sys->slot[BMDS_SYS_AUDIO_SYNTH_INFO])(fd, info);
}

/**
 * @brief Fills @p info (its `size` set) with the counter at @p index (0 up, in registration
 *        order; no value: see `bmds_stats_read`). List again from 0 when `generation` changes.
 *        (Slots 80-87, appended 2026-10-09: check `bmds_sys_has(BMDS_SYS_STATS_LIST)`.)
 * @return 0, or `-BMDS_ENOENT` (past the last), `-BMDS_EINVAL` (`size`), `-BMDS_EFAULT`.
 */
static inline int32_t bmds_stats_list(uint32_t index, bmds_counter_t *info) {
        return ((bmds_sys_stats_list_fn)bmds_sys->slot[BMDS_SYS_STATS_LIST])(index, info);
}

/**
 * @brief Reads @p count counters (@p ids) at one moment into @p values (`BMDS_COUNTER_UNAVAILABLE`
 *        for one gone or not measured now); @p health (may be NULL) gets each one's health at the
 *        last sample, or `BMDS_HEALTH_UNJUDGED` while nobody watches; @p time_ns (may be NULL) the
 *        moment (monotonic), for rates.
 * @return @p count, or `-BMDS_EFAULT`, `-BMDS_EINVAL` (more than 1024).
 */
static inline int32_t bmds_stats_read(const uint32_t *ids, uint32_t count, int64_t *values, uint8_t *health,
                                      int64_t *time_ns) {
        return ((bmds_sys_stats_read_fn)bmds_sys->slot[BMDS_SYS_STATS_READ])(ids, count, values, health, time_ns);
}

/**
 * @brief Copies counter @p id's samples (one each interval while anyone watches, the last 120;
 *        only counters flagged `BMDS_COUNTER_HISTORY`) into @p values, the oldest first: a total's
 *        increase each interval, else its value. @p newest_ns (may be NULL) gets the newest one's
 *        time (monotonic).
 * @return How many (0: none kept), or `-BMDS_EFAULT`.
 */
static inline int32_t bmds_stats_history(uint32_t id, int64_t *values, uint32_t max, int64_t *newest_ns) {
        return ((bmds_sys_stats_history_fn)bmds_sys->slot[BMDS_SYS_STATS_HISTORY])(id, values, max, newest_ns);
}

/**
 * @brief Copies the problems changed after change @p after (0: all kept) into @p out, in the
 *        order of their changes, as many as @p max. Set the first entry's `size` (the others are
 *        set to it). Pass the last one's `changed` next time to see new problems and the open
 *        ones' updates.
 * @return How many, or `-BMDS_EFAULT`, `-BMDS_EINVAL` (`size`).
 */
static inline int32_t bmds_stats_problems(uint64_t after, bmds_problem_t *out, uint32_t max) {
        return ((bmds_sys_stats_problems_fn)bmds_sys->slot[BMDS_SYS_STATS_PROBLEMS])(after, out, max);
}

/**
 * @brief `BMDS_STATS_WATCH`: this process watches (@p value 1; once, however often asked) or
 *        stops (0); a watch lasts across `exec` and ends with the process. `BMDS_STATS_SEEN`:
 *        the problems up to change @p value were shown. `BMDS_STATS_CLEAR`: forget the ended ones.
 * @return 0, or `-BMDS_EINVAL`, `-BMDS_ENOMEM` (the sampler couldn't start).
 */
static inline int32_t bmds_stats_control(uint32_t op, uint64_t value) {
        return ((bmds_sys_stats_control_fn)bmds_sys->slot[BMDS_SYS_STATS_CONTROL])(op, value);
}

/**
 * @brief Fills @p status (its `size` set) with the registry's state.
 * @return 0, or `-BMDS_EINVAL` (`size`), `-BMDS_EFAULT`.
 */
static inline int32_t bmds_stats_status(bmds_stats_status_t *status) {
        return ((bmds_sys_stats_status_fn)bmds_sys->slot[BMDS_SYS_STATS_STATUS])(status);
}

/**
 * @brief Fills @p out with the tasks, as many as @p max: those BMDS started, then the system's
 *        (idle, timers, ipc). Set the first entry's `size` (the others are set to it). Listing
 *        scans each stack (interrupts on): a few ms; once a second is fine.
 * @return How many there are (more than @p max: the rest left out), or `-BMDS_EFAULT`,
 *         `-BMDS_EINVAL` (`size`), `-BMDS_ENOMEM`.
 */
static inline int32_t bmds_task_list(bmds_task_info_t *out, uint32_t max) {
        return ((bmds_sys_task_list_fn)bmds_sys->slot[BMDS_SYS_TASK_LIST])(out, max);
}

/**
 * @brief Fills @p info (its `size` set) with process @p pid, or with `BMDS_PROC_INFO_NEXT` the
 *        first after it in pid order (0: the first), zombies included.
 * @return Its pid, or `-BMDS_ESRCH` (none), `-BMDS_EINVAL` (`size`, @p flags), `-BMDS_EFAULT`.
 */
static inline int32_t bmds_proc_info(int32_t pid, uint32_t flags, bmds_proc_info_t *info) {
        return ((bmds_sys_proc_info_fn)bmds_sys->slot[BMDS_SYS_PROC_INFO])(pid, flags, info);
}

/**
 * @brief Fills @p info (its `size` set) with the system's serial number, host name, board,
 *        version and cores. (Slot 88, appended 2026-10-10: check `bmds_sys_has()`.)
 * @return 0, or `-BMDS_EINVAL` (`size`), `-BMDS_EFAULT`.
 */
static inline int32_t bmds_system_info(bmds_system_info_t *info) {
        return ((bmds_sys_system_info_fn)bmds_sys->slot[BMDS_SYS_SYSTEM_INFO])(info);
}

/**
 * @brief Opens an fd of the events of the notifications posted with it: `bmds_notify_event_t`
 *        records, readable and pollable. Closing it stops the events; the notifications stay.
 *        @p flags: `BMDS_O_CLOEXEC`. (Slots 89-91, appended 2026-10-10: check `bmds_sys_has()`.)
 * @return The fd, or `-BMDS_EINVAL`, `-BMDS_ENOMEM`, `-BMDS_EMFILE`, `-BMDS_EBUSY` (too many).
 */
static inline int32_t bmds_notify_open(uint32_t flags) {
        return ((bmds_sys_notify_open_fn)bmds_sys->slot[BMDS_SYS_NOTIFY_OPEN])(flags);
}

/**
 * @brief Posts @p n (its `size` set), its events to @p fd (from `bmds_notify_open`; -1: none);
 *        with `replaces`, updates that one of the caller's.
 * @return Its id, or `-BMDS_EBADF`, `-BMDS_ENOTTY` (@p fd isn't an events fd), `-BMDS_EINVAL`,
 *         `-BMDS_EPERM` (`replaces` someone else's), `-BMDS_ENOMEM`, `-BMDS_EFAULT`.
 */
static inline int32_t bmds_notify_send(int32_t fd, const bmds_notification_t *n) {
        return ((bmds_sys_notify_send_fn)bmds_sys->slot[BMDS_SYS_NOTIFY_SEND])(fd, n);
}

/**
 * @brief Closes notification @p id, one of the caller's (its balloon goes, and it leaves the centre).
 * @return 0, or `-BMDS_ENOENT`, `-BMDS_EPERM`.
 */
static inline int32_t bmds_notify_close(uint32_t id) {
        return ((bmds_sys_notify_close_fn)bmds_sys->slot[BMDS_SYS_NOTIFY_CLOSE])(id);
}

/**
 * @brief Expands the text template @p text (devplan/templates.md) into @p out, @p size bytes
 *        (NUL-terminated if @p size isn't 0): `${HOME}`, `${HOSTNAME}`, `${SERIAL}`,
 *        `${DATE}` and `${TIME}` (local; `${DATE:FORMAT}` as `strftime`), `$$` a `$`; any other
 *        `$` is an error. The system's settings that are templates are expanded the same way.
 *        (Slot 92, appended 2026-10-10: check `bmds_sys_has()`.)
 * @return The expansion's length (as `snprintf`: @p size or more means it was cut), or
 *         `-BMDS_EINVAL` (not a template), `-BMDS_EFAULT`, `-BMDS_ENOMEM`.
 */
static inline int32_t bmds_expand(const char *text, char *out, uint32_t size) {
        return ((bmds_sys_expand_fn)bmds_sys->slot[BMDS_SYS_EXPAND])(text, out, size);
}

/**
 * @brief Fills @p info (its `size` set) about the picture in @p fd (read from where it is to
 *        its end) or, with @p fd -1, @p data's @p length bytes: what it is, and what decoding it
 *        as @p want asks (NULL: whole, `BMDS_PIXEL_BGR24`) gives, with the layout of a buffer the
 *        JPEG codec decodes into without a copy. PNG, JPEG (baseline) and BMP.
 *        (Slots 93-95, appended 2026-10-10: check `bmds_sys_has(BMDS_SYS_IMAGE_INFO)`.)
 * @return 0, or `-BMDS_ENOTSUP` (not a picture known; a progressive JPEG: `info` still filled),
 *         `-BMDS_ERANGE` (more pixels than `image/decode-max` allows, even reduced),
 *         `-BMDS_EBADF`, `-BMDS_EFAULT`, `-BMDS_EINVAL`, `-BMDS_ENOMEM`, `-BMDS_EIO`.
 */
static inline int32_t bmds_image_info(int32_t fd, const void *data, uint32_t length, const bmds_image_decode_t *want,
                                      bmds_image_info_t *info) {
        return ((bmds_sys_image_info_fn)bmds_sys->slot[BMDS_SYS_IMAGE_INFO])(fd, data, length, want, info);
}

/**
 * @brief Decodes the picture in @p fd (read to its end) or, with @p fd -1, @p d's `data` into
 *        @p d's `out` as @p d asks; @p info (if not NULL, its `size` set) says what was done. A
 *        buffer laid out as `image_info` says is decoded into by the JPEG codec without a copy.
 * @return 0, or as `image_info`, `-BMDS_EOVERFLOW` (`out` too small for `decode_width` ×
 *         `decode_height`), `-BMDS_EIO` (the file is damaged).
 */
static inline int32_t bmds_image_decode(int32_t fd, const bmds_image_decode_t *d, bmds_image_info_t *info) {
        return ((bmds_sys_image_decode_fn)bmds_sys->slot[BMDS_SYS_IMAGE_DECODE])(fd, d, info);
}

/**
 * @brief Writes @p e's picture to @p fd as a PNG or (by the codec) a baseline JPEG; or, with @p fd
 *        -1, into @p e's `out` (a system from 2026-11-16 on: an older one answers `-BMDS_EBADF`).
 * @return The bytes written, or `-BMDS_EINVAL`, `-BMDS_ENOTSUP` (no JPEG codec), `-BMDS_EBADF`,
 *         `-BMDS_EFAULT`, `-BMDS_ENOMEM`, `-BMDS_EIO`, `-BMDS_EOVERFLOW` (`out` too small), or the
 *         write's error.
 */
static inline int32_t bmds_image_encode(int32_t fd, const bmds_image_encode_t *e) {
        return ((bmds_sys_image_encode_fn)bmds_sys->slot[BMDS_SYS_IMAGE_ENCODE])(fd, e);
}

/**
 * @brief Makes a socket (devplan/network.md §18): @p family `BMDS_AF_INET`, @p type
 *        `BMDS_SOCK_STREAM`, `BMDS_SOCK_DGRAM` or `BMDS_SOCK_RAW`, @p protocol 0 for the
 *        type's own (raw: 1, ICMP); @p flags `BMDS_SOCK_CLOEXEC`. A socket is a file
 *        descriptor: `read`, `write`, `io_poll`, `dup` and `close` work on it. A call that
 *        waits honours the socket's timeouts (`SO_RCVTIMEO`, `SO_SNDTIMEO`) and ends with
 *        `-BMDS_EINTR` when a signal is due.
 *        (Slots 96-107, appended 2026-10-11: check `bmds_sys_has(BMDS_SYS_SOCKET)`.)
 * @return The new fd, or `-BMDS_EAFNOSUPPORT`, `-BMDS_EPROTONOSUPPORT`, `-BMDS_EINVAL`,
 *         `-BMDS_EMFILE`, `-BMDS_ENOMEM`.
 */
static inline int32_t bmds_socket(uint32_t family, uint32_t type, uint32_t protocol, uint32_t flags) {
        return ((bmds_sys_socket_fn)bmds_sys->slot[BMDS_SYS_SOCKET])(family, type, protocol, flags);
}

/**
 * @brief Gives socket @p fd its address (@p addr, @p length bytes; port 0: one is chosen).
 * @return 0, or `-BMDS_EADDRINUSE`, `-BMDS_EADDRNOTAVAIL`, `-BMDS_EINVAL` (bound already, or
 *         @p length short), `-BMDS_EAFNOSUPPORT`, `-BMDS_ENOTSOCK`, `-BMDS_EBADF`.
 */
static inline int32_t bmds_bind(int32_t fd, const void *addr, uint32_t length) {
        return ((bmds_sys_bind_fn)bmds_sys->slot[BMDS_SYS_BIND])(fd, addr, length);
}

/**
 * @brief Listens on TCP socket @p fd, at most @p backlog connections waiting (at most 8).
 * @return 0, or `-BMDS_ENOTSUP` (not TCP), `-BMDS_EINVAL` (connected).
 */
static inline int32_t bmds_listen(int32_t fd, int32_t backlog) {
        return ((bmds_sys_listen_fn)bmds_sys->slot[BMDS_SYS_LISTEN])(fd, backlog);
}

/**
 * @brief Takes a connection from listening socket @p fd: a new fd (@p flags
 *        `BMDS_SOCK_CLOEXEC`), its peer's address in @p addr (if not NULL: as `sock_name`).
 *        `BMDS_SOCK_DONTWAIT` in @p flags: `-BMDS_EAGAIN` rather than wait.
 * @return The new fd, or `-BMDS_EAGAIN`, `-BMDS_EINVAL` (not listening), `-BMDS_EINTR`,
 *         `-BMDS_EMFILE`, `-BMDS_ENOMEM`.
 */
static inline int32_t bmds_accept(int32_t fd, void *addr, uint32_t *length, uint32_t flags) {
        return ((bmds_sys_accept_fn)bmds_sys->slot[BMDS_SYS_ACCEPT])(fd, addr, length, flags);
}

/**
 * @brief Connects socket @p fd to @p addr (TCP), or sets where its datagrams go and come from
 *        (`BMDS_AF_UNSPEC` forgets it). `BMDS_SOCK_DONTWAIT` in @p flags: TCP answers
 *        `-BMDS_EINPROGRESS` and goes on; `io_poll` for writing and `SO_ERROR` tell the outcome.
 * @return 0, or `-BMDS_EINPROGRESS`, `-BMDS_EALREADY`, `-BMDS_EISCONN`, `-BMDS_ECONNREFUSED`,
 *         `-BMDS_ETIMEDOUT`, `-BMDS_ENETUNREACH`, `-BMDS_EINTR` (it goes on).
 */
static inline int32_t bmds_connect(int32_t fd, const void *addr, uint32_t length, uint32_t flags) {
        return ((bmds_sys_connect_fn)bmds_sys->slot[BMDS_SYS_CONNECT])(fd, addr, length, flags);
}

/**
 * @brief Puts socket @p fd's own address (`BMDS_SOCK_NAME_LOCAL`) or its peer's
 *        (`BMDS_SOCK_NAME_PEER`) in @p addr: as much as `*length` bytes hold; `*length` is set to
 *        the address's whole length.
 * @return 0, or `-BMDS_ENOTCONN` (no peer), `-BMDS_EINVAL`, `-BMDS_EFAULT`.
 */
static inline int32_t bmds_sock_name(int32_t fd, uint32_t which, void *addr, uint32_t *length) {
        return ((bmds_sys_sock_name_fn)bmds_sys->slot[BMDS_SYS_SOCK_NAME])(fd, which, addr, length);
}

/**
 * @brief Sends @p msg's pieces on socket @p fd: TCP bytes, or one datagram (to @p msg's
 *        `name`, or the connected peer). @p flags `BMDS_MSG_DONTWAIT`, `BMDS_MSG_NOSIGNAL`,
 *        `BMDS_MSG_MORE`. A connection that is gone gives `SIGPIPE` unless `BMDS_MSG_NOSIGNAL`.
 * @return The bytes sent (TCP: fewer only when not waiting, or after a signal or the timeout),
 *         or `-BMDS_EAGAIN`, `-BMDS_EPIPE`, `-BMDS_ECONNRESET`, `-BMDS_ENOTCONN`,
 *         `-BMDS_EDESTADDRREQ`, `-BMDS_EMSGSIZE`, `-BMDS_ENETUNREACH`, `-BMDS_EINTR`.
 */
static inline int32_t bmds_sendmsg(int32_t fd, const bmds_msghdr_t *msg, uint32_t flags) {
        return ((bmds_sys_sendmsg_fn)bmds_sys->slot[BMDS_SYS_SENDMSG])(fd, msg, flags);
}

/**
 * @brief Receives on socket @p fd into @p msg's pieces: what TCP has (at least a byte), or
 *        one datagram (cut to fit: `BMDS_MSG_TRUNC` in `flags`), its source in `name`.
 *        @p flags `BMDS_MSG_DONTWAIT`, `BMDS_MSG_PEEK`, `BMDS_MSG_WAITALL`, `BMDS_MSG_TRUNC`,
 *        `BMDS_MSG_ERRQUEUE`. A datagram's control messages are Linux's: `SCM_TIMESTAMPING`,
 *        `SCM_TIMESTAMP`, `SCM_TIMESTAMPNS` as the socket asked (`BMDS_MSG_CTRUNC` when they
 *        don't fit). `BMDS_MSG_ERRQUEUE` takes a send stamp, as Linux gives it: the frame as
 *        sent (none with `SOF_TIMESTAMPING_OPT_TSONLY`), `SCM_TIMESTAMPING`, and `IP_RECVERR`
 *        (`ENOMSG`, origin `SO_EE_ORIGIN_TIMESTAMPING`); it never waits.
 * @return The bytes received (with `BMDS_MSG_TRUNC`, a datagram's whole length), 0 at the end
 *         (the peer finished), or `-BMDS_EAGAIN`, `-BMDS_ECONNRESET`, `-BMDS_ENOTCONN`,
 *         `-BMDS_EINTR`.
 */
static inline int32_t bmds_recvmsg(int32_t fd, bmds_msghdr_t *msg, uint32_t flags) {
        return ((bmds_sys_recvmsg_fn)bmds_sys->slot[BMDS_SYS_RECVMSG])(fd, msg, flags);
}

/**
 * @brief Sets socket @p fd's option @p name at @p level (Linux's numbers): `SO_REUSEADDR`,
 *        `SO_KEEPALIVE`, `SO_RCVBUF`, `SO_SNDBUF`, `SO_RCVTIMEO`, `SO_SNDTIMEO` (both layouts),
 *        `SO_BROADCAST`, `SO_LINGER`, `SO_BINDTODEVICE`, `TCP_NODELAY`, `TCP_KEEPIDLE`,
 *        `TCP_KEEPINTVL`, `TCP_KEEPCNT`, `IP_TTL`, `IP_TOS`, `IP_ADD_MEMBERSHIP`,
 *        `IP_DROP_MEMBERSHIP`, `IP_MULTICAST_IF`, `IP_MULTICAST_TTL`, `IP_MULTICAST_LOOP`,
 *        `SO_PRIORITY`, `SO_TIMESTAMPING`, `SO_TIMESTAMP`, `SO_TIMESTAMPNS` (old and new numbers),
 *        `SO_SELECT_ERR_QUEUE`; and `BMDS_SOL_BMDS`'s `BMDS_SO_FASTPATH`. Priority 6 or more,
 *        or DSCP EF or CS6, sends a UDP socket's datagrams ahead of bulk (devplan/network.md §30f).
 * @return 0, or `-BMDS_ENOPROTOOPT` (another), `-BMDS_EINVAL`, `-BMDS_EADDRINUSE` (joined),
 *         `-BMDS_EADDRNOTAVAIL`, `-BMDS_ENOBUFS` (groups), `-BMDS_ENODEV`, `-BMDS_ENOMEM`.
 */
static inline int32_t bmds_setsockopt(int32_t fd, int32_t level, int32_t name, const void *value, uint32_t length) {
        return ((bmds_sys_setsockopt_fn)bmds_sys->slot[BMDS_SYS_SETSOCKOPT])(fd, level, name, value, length);
}

/**
 * @brief Reads socket @p fd's option @p name at @p level into @p value (`*length` bytes;
 *        set to the bytes written): those `setsockopt` takes, and `SO_ERROR` (the pending
 *        error, cleared), `SO_TYPE`, `SO_DOMAIN`, `SO_PROTOCOL`, `SO_ACCEPTCONN`, `TCP_MAXSEG`.
 * @return 0, or `-BMDS_ENOPROTOOPT`, `-BMDS_EINVAL`, `-BMDS_EFAULT`.
 */
static inline int32_t bmds_getsockopt(int32_t fd, int32_t level, int32_t name, void *value, uint32_t *length) {
        return ((bmds_sys_getsockopt_fn)bmds_sys->slot[BMDS_SYS_GETSOCKOPT])(fd, level, name, value, length);
}

/**
 * @brief Shuts socket @p fd's receiving side (`BMDS_SHUT_RD`: reads end), sending side
 *        (`BMDS_SHUT_WR`: TCP sends its FIN), or both.
 * @return 0, or `-BMDS_ENOTCONN`, `-BMDS_EINVAL`.
 */
static inline int32_t bmds_shutdown(int32_t fd, uint32_t how) {
        return ((bmds_sys_shutdown_fn)bmds_sys->slot[BMDS_SYS_SHUTDOWN])(fd, how);
}

/**
 * @brief Fills @p info (its `size` set) with network interface @p index's state: 0 up to the
 *        number of interfaces, in the order of their interface indexes (`lo` first).
 * @return 0, or `-BMDS_ENODEV` (past the last), `-BMDS_EFAULT`, `-BMDS_EINVAL`.
 */
static inline int32_t bmds_net_info(uint32_t index, bmds_net_info_t *info) {
        return ((bmds_sys_net_info_fn)bmds_sys->slot[BMDS_SYS_NET_INFO])(index, info);
}

/**
 * @brief Sets the calling process's timer @p which (`BMDS_TIMER_REAL`) to @p set, or with
 *        @p set null only reads it; @p old, if not null, gets what was left of it and its
 *        interval. One timer per process: kept across `proc_exec`, not given to children,
 *        gone when the process ends. On expiry the kernel sends `SIGALRM`, never early;
 *        a repeating timer goes on by whole intervals, so a late one doesn't fire in bursts.
 * @return 0, or `-BMDS_EINVAL` (another timer, a `size` too small), `-BMDS_EFAULT`.
 */
static inline int32_t bmds_proc_timer(uint32_t which, const bmds_timer_t *set, bmds_timer_t *old) {
        return ((bmds_sys_proc_timer_fn)bmds_sys->slot[BMDS_SYS_PROC_TIMER])(which, set, old);
}

/**
 * @brief Opens a watch on the network interfaces' state: a descriptor that is readable
 *        (`io_poll`) after a change to anything `net_info` gives but the counters and the
 *        lease's time left (an interface enabled or not, its link, settings, addresses,
 *        DHCP's state). A read (a multiple of 4 bytes) gives one `uint32_t`, the number of
 *        changes since boot, and waits while nothing changed since the descriptor's last
 *        read or its opening; then read what matters with `net_info`. Closing it ends the
 *        watch. @p flags: 0 or `BMDS_O_CLOEXEC`.
 * @return The descriptor, or `-BMDS_EINVAL`, `-BMDS_ENODEV` (no network stack),
 *         `-BMDS_ENOMEM`, `-BMDS_EMFILE`.
 */
static inline int32_t bmds_net_watch(uint32_t flags) {
        return ((bmds_sys_net_watch_fn)bmds_sys->slot[BMDS_SYS_NET_WATCH])(flags);
}

/**
 * @brief Pseudo-terminals and the controlling terminal: `op` is a `BMDS_TERM_PTY_NUMBER`, ...
 *        (what musl's `posix_openpt`, `ptsname`, `TIOCSWINSZ`, `TIOCSCTTY` and `TIOCNOTTY` use).
 *        `BMDS_TERM_CONTROL` makes @p fd's terminal the caller's (its console: what termios,
 *        `/dev/tty`, Ctrl-C and job control use) if the caller leads its session and has no
 *        terminal of that session, and the terminal belongs to no other session; its children
 *        inherit it.
 * @return 0, N for `BMDS_TERM_PTY_NUMBER`; or `-BMDS_EBADF`, `-BMDS_ENOTTY` (not a terminal,
 *         or not a pair's emulator end where one is needed), `-BMDS_EPERM` (`BMDS_TERM_CONTROL`
 *         refused), `-BMDS_EINVAL`.
 */
static inline int32_t bmds_term_ctl(int32_t fd, uint32_t op, uint32_t arg) {
        return ((bmds_sys_term_ctl_fn)bmds_sys->slot[BMDS_SYS_TERM_CTL])(fd, op, arg);
}

/**
 * @brief Describes the mounted filesystem @p path is on: its size, free space, allocation unit
 *        and type (`statfs`, `statvfs`, `df`).
 * @return 0, or `-BMDS_ENOENT`, `-BMDS_ENOSYS` (not on a mounted filesystem: `/dev`, `/bin`),
 *         `-BMDS_EFAULT`, `-BMDS_EINVAL`.
 */
static inline int32_t bmds_fs_info(const char *path, bmds_fs_info_t *info) {
        return ((bmds_sys_fs_info_fn)bmds_sys->slot[BMDS_SYS_FS_INFO])(path, info);
}

/**
 * @brief Runs AES or a SHA's compression over whole blocks on the chip's engines: about five
 *        times software's speed for AES-CTR and nine for SHA-256 on 16 KB; a call costs about
 *        13 µs, so give it whole packets, not single blocks (devplan/network.md §26-27).
 *        Padding, HMAC and the modes' partial blocks stay the caller's. Check
 *        `bmds_sys_has(BMDS_SYS_CRYPTO)` first; a kernel without the slot has no engines to offer.
 * @return 0, or `-BMDS_EINVAL` (a wrong length, key size or missing pointer), `-BMDS_ENOTSUP`
 *         (an algorithm this kernel doesn't have), `-BMDS_EFAULT`.
 */
static inline int32_t bmds_crypto(const bmds_crypto_op_t *op) {
        return ((bmds_sys_crypto_fn)bmds_sys->slot[BMDS_SYS_CRYPTO])(op);
}

/**
 * @brief Gets or sets thread @p tid's scheduling (0: the caller's; a pid: its process's first
 *        thread), or yields (devplan/processes.md §3.12). `BMDS_SCHED_FIFO` and `BMDS_SCHED_RR`
 *        1-99 map evenly onto a band of kernel priorities above the shells, the desktop and the
 *        IP stack and below the drivers; threads of one priority share it a tick at a time
 *        (`FIFO` acts as `RR`). Real-time threads may take 95 % of each second, then run at
 *        their normal priority for the rest of it (`throttled` counts it). A new thread and a
 *        started process inherit the policy, unless `BMDS_SCHED_RESET_ON_FORK`. Check
 *        `bmds_sys_has(BMDS_SYS_SCHED)` first.
 * @return 0, or `-BMDS_EINVAL` (an op, policy, priority, `size` or flags), `-BMDS_ESRCH` (no
 *         such thread), `-BMDS_EFAULT`.
 */
static inline int32_t bmds_sched(uint32_t op, int32_t tid, bmds_sched_t *param) {
        return ((bmds_sys_sched_fn)bmds_sys->slot[BMDS_SYS_SCHED])(op, tid, param);
}

/**
 * @brief Opens a speech fd (devplan/speech.md §4): write UTF-8 text to it, read 16 kHz mono
 *        signed 16-bit samples (`audio_speak_info` says so) to play (`/dev/dsp`), keep or save.
 *        A write takes what fits (a short count; `-BMDS_EAGAIN` when nothing did: read first).
 *        A read makes whole samples up to its size, and returns 0 once everything written has
 *        been said up to the last NUL byte: end the text with one. Without it the last sentence
 *        waits for more text, even after its full stop. Neither waits: the speech is made in
 *        the reader's thread (about a sixth of a core speaking in real time). A voice opens in
 *        about 0.2 s; each fd takes about 1 MB of memory while open. Check
 *        `bmds_sys_has(BMDS_SYS_AUDIO_SPEAK)` first.
 * @return The fd, or `-BMDS_EINVAL` (a flag, range, name or `size`), `-BMDS_ENOENT` (no such
 *         voice), `-BMDS_ENOMEM`, `-BMDS_EBUSY` (four voices in use), `-BMDS_EIO` (a damaged
 *         voice), `-BMDS_EMFILE`, `-BMDS_EFAULT`.
 */
static inline int32_t bmds_audio_speak(const bmds_speak_config_t *config) {
        return ((bmds_sys_audio_speak_fn)bmds_sys->slot[BMDS_SYS_AUDIO_SPEAK])(config);
}

/**
 * @brief Fills @p info (its `size` set) with speech fd @p fd's state.
 * @return 0, or `-BMDS_ENOTTY` (not a speech fd), `-BMDS_EBADF`, `-BMDS_EINVAL` (`size`),
 *         `-BMDS_EFAULT`.
 */
static inline int32_t bmds_audio_speak_info(int32_t fd, bmds_speak_info_t *info) {
        return ((bmds_sys_audio_speak_info_fn)bmds_sys->slot[BMDS_SYS_AUDIO_SPEAK_INFO])(fd, info);
}

/**
 * @brief Operates on PTP clock fd @p fd (`/dev/ptp0`): `BMDS_PTP_...` with @p arg as each says.
 *        Setting, stepping and the frequency are refused while the PTP service (`net/ptp`)
 *        runs on the clock's device. From 2026-10-13.
 * @return 0, or `-BMDS_ENOTTY` (not a PTP clock), `-BMDS_EBADF`, `-BMDS_EINVAL` (an op, a
 *         `size`, a `count` or `clock`), `-BMDS_EBUSY` (the PTP service has the clock),
 *         `-BMDS_ERANGE` (a frequency past `max_adj_ppb`), `-BMDS_EFAULT`.
 */
static inline int32_t bmds_ptp_ctl(int32_t fd, uint32_t op, void *arg) {
        return ((bmds_sys_ptp_ctl_fn)bmds_sys->slot[BMDS_SYS_PTP_CTL])(fd, op, arg);
}

/**
 * @brief Opens a surface (`bmds_surface_config_t`): its buffers (black) and its window, or the
 *        screen. `read` gives its events (`bmds_surface_event_t`, whole records), `io_poll`
 *        says when there are some, `close` ends it. (Slots 117-121, appended 2026-10-14: check
 *        `bmds_sys_has(BMDS_SYS_SURFACE_OPEN)`.)
 * @return A new fd, or `-BMDS_EINVAL` (the config), `-BMDS_ENOMEM`, `-BMDS_ENODEV` (no desktop
 *         running), `-BMDS_EMFILE`, `-BMDS_EFAULT`.
 */
static inline int32_t bmds_surface_open(const bmds_surface_config_t *config) {
        return ((bmds_sys_surface_open_fn)bmds_sys->slot[BMDS_SYS_SURFACE_OPEN])(config);
}

/**
 * @brief Fills @p info (its `size` and `index` set) with where buffer `index` of surface @p fd is.
 *        The address stays the same while the surface is open.
 * @return 0, or `-BMDS_EINVAL` (the index, `size`), `-BMDS_ENOTTY` (not a surface), `-BMDS_EBADF`.
 */
static inline int32_t bmds_surface_buffer(int32_t fd, bmds_surface_buffer_t *info) {
        return ((bmds_sys_surface_buffer_fn)bmds_sys->slot[BMDS_SYS_SURFACE_BUFFER])(fd, info);
}

/**
 * @brief Takes a free buffer of surface @p fd to draw, waiting up to @p timeout_ms (negative:
 *        forever; 0: only checks). The buffer is the program's until presented.
 * @return Its index, or `-BMDS_EAGAIN` (none free in time), `-BMDS_EINTR`, `-BMDS_ENOTTY`,
 *         `-BMDS_EBADF`.
 */
static inline int32_t bmds_surface_acquire(int32_t fd, int32_t timeout_ms) {
        return ((bmds_sys_surface_acquire_fn)bmds_sys->slot[BMDS_SYS_SURFACE_ACQUIRE])(fd, timeout_ms);
}

/**
 * @brief Shows a drawn buffer of surface @p fd (`bmds_surface_present_t`); the kernel writes it
 *        back from the cache. The newest present is shown at the next frame; one replaced first is
 *        never shown (`bmds_surface_info_t::dropped`). Only the damage is converted or redrawn,
 *        but the buffer must hold the whole picture: an uncovered window is redrawn from it.
 * @return The frame it will be shown in (for `BMDS_SURFACE_WAIT`), or `-BMDS_EINVAL` (not an
 *         acquired buffer, `size`, a damage rectangle), `-BMDS_ENOTTY`, `-BMDS_EBADF`, `-BMDS_EFAULT`.
 */
static inline int32_t bmds_surface_present(int32_t fd, const bmds_surface_present_t *present) {
        return ((bmds_sys_surface_present_fn)bmds_sys->slot[BMDS_SYS_SURFACE_PRESENT])(fd, present);
}

/**
 * @brief Operates on surface @p fd: `BMDS_SURFACE_...` with @p arg (@p size its bytes) as each says.
 * @return 0, or `-BMDS_EINVAL` (the op, the argument), `-BMDS_EAGAIN` (`BMDS_SURFACE_WAIT` timed
 *         out), `-BMDS_EINTR`, `-BMDS_ENOTSUP` (a palette for a surface that isn't L8),
 *         `-BMDS_ENOTTY`, `-BMDS_EBADF`, `-BMDS_EFAULT`.
 */
static inline int32_t bmds_surface_control(int32_t fd, uint32_t op, void *arg, uint32_t size) {
        return ((bmds_sys_surface_control_fn)bmds_sys->slot[BMDS_SYS_SURFACE_CONTROL])(fd, op, arg, size);
}

/**
 * @brief The program's actions: `BMDS_CONTROLS_...` with @p arg (@p size its bytes) as each says.
 * @return 0 (`BMDS_CONTROLS_BINDING`: the text's length), or `-BMDS_EINVAL` (a declaration refused:
 *         the line is logged; an op, an argument), `-BMDS_ENOENT` (no controls.conf, no such set
 *         or action, nothing declared), `-BMDS_E2BIG`, `-BMDS_ENOMEM`, `-BMDS_EFAULT`,
 *         `-BMDS_ENOSYS` (a system without actions).
 */
static inline int32_t bmds_controls(uint32_t op, void *arg, uint32_t size) {
        if (!bmds_sys_has(BMDS_SYS_CONTROLS)) return -BMDS_ENOSYS;
        return ((bmds_sys_controls_fn)bmds_sys->slot[BMDS_SYS_CONTROLS])(op, arg, size);
}

/**
 * @brief Mounts a filesystem the program serves at `config->path` (devplan/netfs.md): read
 *        requests from the fd returned (`bmds_fs_request_t`; a buffer of
 *        `BMDS_FS_REQUEST_MAX(max_data)` bytes), write replies to it (`bmds_fs_reply_t`); `poll()`
 *        says when a request waits. Closing the fd unmounts it; a request unanswered within
 *        `netfs/timeout` fails its caller with `-BMDS_EIO`.
 * @return The server fd, or `-BMDS_EINVAL` (a field), `-BMDS_EEXIST` (something mounted there),
 *         `-BMDS_EBUSY`, `-BMDS_ENOSPC` (no mount free), `-BMDS_ENOMEM`, `-BMDS_EFAULT`,
 *         `-BMDS_ENOSYS` (a system without it).
 */
static inline int32_t bmds_fs_serve(const bmds_fs_serve_t *config) {
        if (!bmds_sys_has(BMDS_SYS_FS_SERVE)) return -BMDS_ENOSYS;
        return ((bmds_sys_fs_serve_fn)bmds_sys->slot[BMDS_SYS_FS_SERVE])(config);
}

/**
 * @brief Opens a connection to display @p display's GUI service (devplan/guiprograms.md §4a):
 *        an fd that reads and writes the GUI protocol, pollable. Programs use it through
 *        `bmds/gui.h` (`bmds_gui_connect`), which speaks the protocol. @p flags:
 *        `BMDS_O_CLOEXEC`. (Slot 124, appended 2026-10-22: check `bmds_sys_has()`.)
 * @return The fd, or `-BMDS_EINVAL` (flags), `-BMDS_ENODEV` (no such display, or no window
 *         system running), `-BMDS_EBUSY` (too many connections), `-BMDS_ENOMEM`, `-BMDS_EMFILE`,
 *         `-BMDS_ENOSYS` (a system without it).
 */
static inline int32_t bmds_gui_open(uint32_t display, uint32_t flags) {
        if (!bmds_sys_has(BMDS_SYS_GUI_OPEN)) return -BMDS_ENOSYS;
        return ((bmds_sys_gui_open_fn)bmds_sys->slot[BMDS_SYS_GUI_OPEN])(display, flags);
}

/**
 * @brief Gives canvas @p canvas of GUI connection @p conn a surface (the `CANVAS-SURFACE`
 *        extension, devplan/guiprograms.md §11 3c): an fd for the surface calls a game uses
 *        (`surface_buffer`, `surface_acquire`, `surface_present`, `surface_control`'s
 *        `BMDS_SURFACE_IMAGE`, `BMDS_SURFACE_BLIT`, `BMDS_SURFACE_WAIT` and `BMDS_SURFACE_INFO`).
 *        The canvas shows the newest presented buffer at its top left. Programs use it through
 *        `bmds/gui.h` (`bmds_gui_canvas_surface_open`), which first makes sure the service has run
 *        the requests sent before.
 *
 * @p config (null: the defaults) takes `width` and `height` (both 0: the canvas's size now),
 * `format` (`BMDS_PIXEL_RGB565` or `BMDS_PIXEL_BGR24`), `buffers` (2 or 3) and `flags`
 * (`BMDS_SURFACE_FAST` alone); its title and aspect are ignored. The fd has no events (the
 * canvas's come by the protocol), palette, title or pointer mode. A canvas given another surface
 * shows that one; the fd closed, the canvas keeps the last picture presented. Close-on-exec.
 * (Slot 125, appended 2026-10-22: check `bmds_sys_has()`.)
 * @return The fd, or `-BMDS_EBADF` (@p conn), `-BMDS_ENOTTY` (not a local GUI connection),
 *         `-BMDS_ENOENT` (no such object), `-BMDS_EINVAL` (not a canvas, a field),
 *         `-BMDS_EAGAIN` (the canvas has no size yet: its window not shown), `-BMDS_ENOMEM`,
 *         `-BMDS_EMFILE`, `-BMDS_EFAULT`, `-BMDS_ENOSYS` (a system without it).
 */
static inline int32_t bmds_gui_canvas_surface(int32_t conn, uint32_t canvas, const bmds_surface_config_t *config) {
        if (!bmds_sys_has(BMDS_SYS_GUI_CANVAS_SURFACE)) return -BMDS_ENOSYS;
        return ((bmds_sys_gui_canvas_surface_fn)bmds_sys->slot[BMDS_SYS_GUI_CANVAS_SURFACE])(conn, canvas, config);
}

/**
 * @brief Watches folder @p path (links and `/home` followed): a new descriptor whose read (4
 *        bytes or more, a multiple of 4) gives one `uint32_t`, what changed in the folder since
 *        the last read (`BMDS_FS_WATCH_ENTRIES`, `_CONTENTS`, `_MOUNTS`), however many changes
 *        came. A read waits while nothing changed; `io_poll` reports `BMDS_POLL_IN` when
 *        something did. Not told: the folders below one renamed or removed, `/dev` gaining a
 *        device. Closing it ends the watch. (Slot 126, appended 2026-10-25: check
 *        `bmds_sys_has()`.)
 * @param flags `BMDS_O_CLOEXEC` or 0.
 * @return The descriptor, or `-BMDS_ENOENT`, `-BMDS_ENOTDIR`, `-BMDS_EINVAL` (a flag),
 *         `-BMDS_ENOMEM`, `-BMDS_EMFILE`, `-BMDS_EFAULT`, `-BMDS_ENOSYS` (a system without it).
 */
static inline int32_t bmds_fs_watch(const char *path, uint32_t flags) {
        if (!bmds_sys_has(BMDS_SYS_FS_WATCH)) return -BMDS_ENOSYS;
        return ((bmds_sys_fs_watch_fn)bmds_sys->slot[BMDS_SYS_FS_WATCH])(path, flags);
}

/**
 * @brief Opens a font (`bmds_font_spec_t`): a font handle (0 up; not an fd) for `font_info`,
 *        `text_measure` and `text_draw`, closed with `font_close` (and when the program ends
 *        or execs). (Slots 127-132, appended 2026-10-26: check `bmds_sys_has(BMDS_SYS_FONT_OPEN)`.)
 * @return The handle, or `-BMDS_EINVAL` (a name that doesn't read, a role, style, flag or
 *         `size`), `-BMDS_ERANGE` (a size outside 4-255), `-BMDS_ENOENT` (no font at all),
 *         `-BMDS_ENOMEM`, `-BMDS_EIO` (a font file changed or damaged), `-BMDS_EMFILE` (16 fonts
 *         open), `-BMDS_EFAULT`, `-BMDS_ENOSYS` (a system without fonts).
 */
static inline int32_t bmds_font_open(const bmds_font_spec_t *spec) {
        if (!bmds_sys_has(BMDS_SYS_FONT_OPEN)) return -BMDS_ENOSYS;
        return ((bmds_sys_font_open_fn)bmds_sys->slot[BMDS_SYS_FONT_OPEN])(spec);
}

/**
 * @brief Opens the font named @p name ("IBM Plex Sans 13 bold", "ui").
 * @return As `bmds_font_open()`.
 */
static inline int32_t bmds_font_open_name(const char *name) {
        bmds_font_spec_t spec = {sizeof(bmds_font_spec_t), 0, name, 0, 0, 0, 0};
        return bmds_font_open(&spec);
}

/**
 * @brief Closes font handle @p font.
 * @return 0, or `-BMDS_EBADF` (not an open font).
 */
static inline int32_t bmds_font_close(int32_t font) {
        return ((bmds_sys_font_close_fn)bmds_sys->slot[BMDS_SYS_FONT_CLOSE])(font);
}

/**
 * @brief Finds the language @p name (@p length bytes) names, for `syntax_scan`: a language's id
 *        (`angelscript`, `cpp`, `shell`), its name in any case (`AngelScript`), a file name
 *        extension (`as`, `py`, `h`), a file name (`Makefile`, `talk.md`), or one of the names
 *        code blocks use (`angel`, `bash`, `sh`, `c++`). (Slots 133-134, appended 2026-11-03:
 *        check `bmds_sys_has(BMDS_SYS_SYNTAX_FIND)`.)
 * @return The language (0 up; this system's numbering: never stored), or `-BMDS_ENOENT` (none:
 *         plain text), `-BMDS_EFAULT`, `-BMDS_ENOSYS` (a system without it).
 */
static inline int32_t bmds_syntax_find(const char *name, uint32_t length) {
        if (!bmds_sys_has(BMDS_SYS_SYNTAX_FIND)) return -BMDS_ENOSYS;
        return ((bmds_sys_syntax_find_fn)bmds_sys->slot[BMDS_SYS_SYNTAX_FIND])(name, length);
}

/**
 * @brief Colours a line (`bmds_syntax_scan_t`): its spans, and its end state into `state`.
 * @return 0, or `-BMDS_EINVAL` (the language, `size`), `-BMDS_EFAULT`, `-BMDS_ENOSYS`.
 * @hotpath A line of code in microseconds: the editor colours each line it draws so.
 */
static inline int32_t bmds_syntax_scan(bmds_syntax_scan_t *scan) {
        if (!bmds_sys_has(BMDS_SYS_SYNTAX_SCAN)) return -BMDS_ENOSYS;
        return ((bmds_sys_syntax_scan_fn)bmds_sys->slot[BMDS_SYS_SYNTAX_SCAN])(scan);
}

/**
 * @brief TLS on TCP socket @p fd (devplan/network.md §35): `BMDS_TLS_START`, `BMDS_TLS_HANDSHAKE`,
 *        `BMDS_TLS_INFO` with their @p arg.
 * @return 0, or: `-BMDS_ENOTSOCK`, `-BMDS_EBADF`; START: `-BMDS_ENOTSUP` (not TCP), `-BMDS_ENOTCONN`,
 *         `-BMDS_EALREADY` (TLS already), `-BMDS_EINVAL` (flags, sizes, a certificate, key or root
 *         that doesn't parse), `-BMDS_ENOBUFS` (the `net/tls/sessions` setting reached),
 *         `-BMDS_ENOMEM`; HANDSHAKE (and a TLS socket's first read or write, and `SO_ERROR`):
 *         `-BMDS_EKEYREJECTED` (the certificate: INFO's `verify` says why), `-BMDS_EPROTO`,
 *         `-BMDS_ETIMEDOUT` (`net/tls/handshake-timeout`), the connection's errors, `-BMDS_EAGAIN`
 *         (`BMDS_TLS_DONTWAIT`, or `SO_RCVTIMEO` passed), `-BMDS_EINTR` (it goes on); INFO:
 *         `-BMDS_EINVAL` (not TLS). `-BMDS_EFAULT`, `-BMDS_ENOSYS`.
 *
 * A TLS socket's `poll` is TLS's: nothing while handshaking; then `POLLOUT` (or `POLLERR` if it
 * failed); `POLLIN` only when plaintext, or the whole of a record, is there. A record that fails
 * its check is `-BMDS_EBADMSG` and ends the session.
 * @blocking `BMDS_TLS_HANDSHAKE` without `BMDS_TLS_DONTWAIT`.
 */
static inline int32_t bmds_tls_ctl(int32_t fd, uint32_t op, void *arg) {
        if (!bmds_sys_has(BMDS_SYS_TLS_CTL)) return -BMDS_ENOSYS;
        return ((bmds_sys_tls_ctl_fn)bmds_sys->slot[BMDS_SYS_TLS_CTL])(fd, op, arg);
}

/**
 * @brief Copies what changed on the screen since the last capture (devplan/vnc.md §5c): the
 *        rectangles of display 0's picture that changed (all of it with `BMDS_CAPTURE_ALL`, and
 *        all of it the first time) into @p capture's buffer, from the picture shown (the desktop,
 *        or a program's full screen in its place, its rows repeated as the monitor shows them),
 *        whole frames only. What doesn't fit stays for the next call (`more`). A buffer and
 *        capacity on `BMDS_CAPTURE_ALIGN` are copied by the 2D-DMA.
 *
 * @p conn is a local GUI connection whose `ScreenShare` object has called `watch(true)`: its `changed`
 * event says when to call again. The request is taken in the service's own time: wait for the
 * first `changed` (sent as the watch begins) before the first capture, or it may answer
 * `-BMDS_EACCES`. While a program watches, the system marks it in the panel's tray (a red dot on
 * its own icon, or an icon of the system's). (Slot 136, appended 2026-11-16: check
 * `bmds_sys_has()`.)
 * @return 0, or `-BMDS_EBADF` (@p conn), `-BMDS_ENOTTY` (not a local GUI connection),
 *         `-BMDS_EACCES` (not watching the screen), `-BMDS_EINVAL` (a field), `-BMDS_EAGAIN`
 *         (no display running), `-BMDS_ETIMEDOUT`, `-BMDS_EFAULT`, `-BMDS_ENOSYS`.
 * @blocking While the desktop finishes drawing a frame, and for the copy.
 */
static inline int32_t bmds_gui_screen_capture(int32_t conn, bmds_screen_capture_t *capture) {
        if (!bmds_sys_has(BMDS_SYS_GUI_SCREEN_CAPTURE)) return -BMDS_ENOSYS;
        return ((bmds_sys_gui_screen_capture_fn)bmds_sys->slot[BMDS_SYS_GUI_SCREEN_CAPTURE])(conn, capture);
}

/**
 * @brief Maps @p length bytes of open file @p fd from @p offset where they are, read-only, no copy
 *        (slot 137, appended 2026-11-18, devplan/rom.md §6): a file in `/rom` stored as it is and
 *        aligned to a page (`rom install --align 4k`), so its bytes are already at an address. The
 *        address in @p addr is a page's; the bytes past the file's end in its last page read as 0.
 *        Writing to it faults. `mmap()` with `PROT_READ` uses this first and copies the file
 *        when it fails.
 * @param offset A multiple of 4096 inside the file.
 * @param length Within the file's last page.
 * @return 0, or `-BMDS_EBADF`, `-BMDS_EACCES` (not open to read), `-BMDS_ENOTSUP` (a file that
 *         isn't mapped like this: copy it instead; also when the program has no protection
 *         entry to spare), `-BMDS_EINVAL`, `-BMDS_EFAULT`, `-BMDS_ENOSYS`.
 */
static inline int32_t bmds_file_map(int32_t fd, int64_t offset, uint32_t length, void **addr) {
        if (!bmds_sys_has(BMDS_SYS_FILE_MAP)) return -BMDS_ENOSYS;
        return ((bmds_sys_file_map_fn)bmds_sys->slot[BMDS_SYS_FILE_MAP])(fd, offset, length, addr);
}

/**
 * @brief Ends a mapping `bmds_file_map()` made at @p addr (slot 138, appended 2026-11-18); the
 *        program's end ends them all.
 * @return 0, or `-BMDS_EINVAL` (not one), `-BMDS_ENOSYS`.
 */
static inline int32_t bmds_file_unmap(void *addr) {
        if (!bmds_sys_has(BMDS_SYS_FILE_UNMAP)) return -BMDS_ENOSYS;
        return ((bmds_sys_file_unmap_fn)bmds_sys->slot[BMDS_SYS_FILE_UNMAP])(addr);
}

/**
 * @brief Operates on GPIO chip fd @p fd (`/dev/gpiochip0`), or on a line fd it gave
 *        (`BMDS_GPIO_LINE_CONFIG`, `_GET_VALUES`, `_SET_VALUES`): `BMDS_GPIO_...` with @p arg as
 *        each says (slot 139, appended 2026-11-20, devplan/io.md §3.9, §12.1). Reading changes
 *        nothing: lines are taken only by `BMDS_GPIO_LINE_REQUEST`.
 * @return 0 (`BMDS_GPIO_PINS`, `BMDS_GPIO_EDGES`: how many; `BMDS_GPIO_LINE_REQUEST`: the line
 *         fd), or `-BMDS_ENOTTY` (not a GPIO chip or line fd),
 *         `-BMDS_ENOENT` (`BMDS_GPIO_EDGES`: the pad isn't watched), `-BMDS_EBUSY` (a line
 *         somebody holds), `-BMDS_EPERM` (setting a line that isn't an output), `-BMDS_ENOTSUP`
 *         (the HTE clock), `-BMDS_EBADF`, `-BMDS_EINVAL` (an op, a `size`, an offset or index
 *         past the end, a config Linux would refuse), `-BMDS_EMFILE`, `-BMDS_ENOMEM`,
 *         `-BMDS_EFAULT`, `-BMDS_ENOSYS`.
 */
static inline int32_t bmds_gpio_ctl(int32_t fd, uint32_t op, void *arg) {
        if (!bmds_sys_has(BMDS_SYS_GPIO_CTL)) return -BMDS_ENOSYS;
        return ((bmds_sys_gpio_ctl_fn)bmds_sys->slot[BMDS_SYS_GPIO_CTL])(fd, op, arg);
}

/**
 * @brief Operates on I²C bus file @p fd (`/dev/i2c-N`): `BMDS_I2C_...` with @p arg as each says
 *        (slot 140, appended 2026-11-20, devplan/io.md §11.3).
 * @return 0 (`BMDS_I2C_TRANSFER`: the messages sent), or `-BMDS_ENOTTY` (not an I²C bus file),
 *         `-BMDS_EBADF`, `-BMDS_EINVAL` (an op, a `size`, an address past 0x7f, a count),
 *         `-BMDS_EBUSY` (a BMDS driver's address, the file not forced), `-BMDS_ENXIO` (nothing
 *         acknowledged), `-BMDS_ETIMEDOUT`, `-BMDS_ENOTSUP` (more commands than the bus takes),
 *         `-BMDS_EFAULT`, `-BMDS_ENOSYS`.
 */
static inline int32_t bmds_i2c_ctl(int32_t fd, uint32_t op, void *arg) {
        if (!bmds_sys_has(BMDS_SYS_I2C_CTL)) return -BMDS_ENOSYS;
        return ((bmds_sys_i2c_ctl_fn)bmds_sys->slot[BMDS_SYS_I2C_CTL])(fd, op, arg);
}

/**
 * @brief Operates on SPI device file @p fd (`/dev/spidevB.C`): `BMDS_SPI_...` with @p arg as each
 *        says (slot 141, appended 2026-11-20, devplan/io.md §11.5).
 * @return 0 (`BMDS_SPI_TRANSFER`: the bytes moved), or `-BMDS_ENOTTY` (not an SPI device file),
 *         `-BMDS_EBADF`, `-BMDS_EINVAL` (an op, a `size`, a mode, word size, speed, length or
 *         count), `-BMDS_EMSGSIZE` (past `BMDS_SPI_MAX_BYTES`), `-BMDS_ENODEV` (the port stopped),
 *         `-BMDS_EFAULT`, `-BMDS_EIO`, `-BMDS_ENOSYS`.
 */
static inline int32_t bmds_spi_ctl(int32_t fd, uint32_t op, void *arg) {
        if (!bmds_sys_has(BMDS_SYS_SPI_CTL)) return -BMDS_ENOSYS;
        return ((bmds_sys_spi_ctl_fn)bmds_sys->slot[BMDS_SYS_SPI_CTL])(fd, op, arg);
}

/**
 * @brief Operates on RMT port file @p fd (`/dev/rmtN`): `BMDS_RMT_...` with @p arg as each says
 *        (slot 142, appended 2026-11-20, devplan/io.md §13.1).
 * @return 0, or `-BMDS_ENOTTY` (not an RMT port), `-BMDS_EBADF`, `-BMDS_EINVAL` (an op, a
 *         `size`), `-BMDS_EFAULT`, `-BMDS_ENOSYS`.
 */
static inline int32_t bmds_rmt_ctl(int32_t fd, uint32_t op, void *arg) {
        if (!bmds_sys_has(BMDS_SYS_RMT_CTL)) return -BMDS_ENOSYS;
        return ((bmds_sys_rmt_ctl_fn)bmds_sys->slot[BMDS_SYS_RMT_CTL])(fd, op, arg);
}

/**
 * @brief Operates on PWM chip file @p fd (`/dev/pwmchip0`): `BMDS_PWM_...` with @p arg as each
 *        says (slot 143, appended 2026-11-21, devplan/io.md §15.1).
 * @return 0, or `-BMDS_ENOTTY` (not a PWM chip), `-BMDS_EBADF`, `-BMDS_EINVAL` (an op, a `size`,
 *         a channel, a waveform), `-BMDS_ENODEV` (a channel without a pin), `-BMDS_EBUSY`
 *         (another file holds it, or no timer is free for its period), `-BMDS_EDOM`
 *         (`BMDS_PWM_SET_EXACT`), `-BMDS_EFAULT`, `-BMDS_ENOSYS`.
 */
static inline int32_t bmds_pwm_ctl(int32_t fd, uint32_t op, void *arg) {
        if (!bmds_sys_has(BMDS_SYS_PWM_CTL)) return -BMDS_ENOSYS;
        return ((bmds_sys_pwm_ctl_fn)bmds_sys->slot[BMDS_SYS_PWM_CTL])(fd, op, arg);
}

/**
 * @brief Operates on counter file @p fd (`/dev/counter0`): `BMDS_COUNTER_...` with @p arg as each
 *        says (slot 144, appended 2026-11-21, devplan/io.md §15.3).
 * @return 0, or `-BMDS_ENOTTY` (not a counter device), `-BMDS_EBADF`, `-BMDS_EINVAL` (an op, a
 *         `size`, a count, a watch the device can't give), `-BMDS_ENODEV` (a count not set up),
 *         `-BMDS_ENOMEM` (too many watches), `-BMDS_EFAULT`, `-BMDS_ENOSYS`.
 */
static inline int32_t bmds_counterdev_ctl(int32_t fd, uint32_t op, void *arg) {
        if (!bmds_sys_has(BMDS_SYS_COUNTERDEV_CTL)) return -BMDS_ENOSYS;
        return ((bmds_sys_counterdev_ctl_fn)bmds_sys->slot[BMDS_SYS_COUNTERDEV_CTL])(fd, op, arg);
}

/**
 * @brief Operates on PARLIO port file @p fd (`/dev/parlioN`): `BMDS_PARLIO_...` with @p arg as each
 *        says (slot 145, appended 2026-11-21, devplan/io.md §15.5).
 * @return 0, or `-BMDS_ENOTTY` (not a PARLIO port), `-BMDS_EBADF`, `-BMDS_EINVAL` (an op, a
 *         `size`), `-BMDS_ENODEV` (its port never started), `-BMDS_EFAULT`, `-BMDS_ENOSYS`.
 */
static inline int32_t bmds_parlio_ctl(int32_t fd, uint32_t op, void *arg) {
        if (!bmds_sys_has(BMDS_SYS_PARLIO_CTL)) return -BMDS_ENOSYS;
        return ((bmds_sys_parlio_ctl_fn)bmds_sys->slot[BMDS_SYS_PARLIO_CTL])(fd, op, arg);
}

/**
 * @brief Writes what @p fd takes now of @p size bytes, without waiting: a non-blocking write
 *        (slot 146, appended 2026-11-21, devplan/programs.md §22). To a pipe, @p size of
 *        `PIPE_BUF` (4096) or less goes whole or not at all; a stream that can't tell its room
 *        (a file: it never waits) takes it all, as `bmds_write()`.
 * @return The bytes written, `-BMDS_EAGAIN` if none could be now, or as `bmds_write()`'s errors
 *         (`-BMDS_EPIPE` for a pipe nobody reads), `-BMDS_ENOSYS` (a kernel without it).
 */
static inline int32_t bmds_write_now(int32_t fd, const void *buf, uint32_t size) {
        if (!bmds_sys_has(BMDS_SYS_WRITE_NOW)) return -BMDS_ENOSYS;
        return ((bmds_sys_write_now_fn)bmds_sys->slot[BMDS_SYS_WRITE_NOW])(fd, buf, size);
}

/**
 * @brief Operates on ADC file @p fd (`/dev/adc0`): `BMDS_ADC_...` with @p arg as each says (slot
 *        147, appended 2026-11-21, devplan/io.md §15.7).
 * @return 0, or `-BMDS_ENOTTY` (not the ADC), `-BMDS_EBADF`, `-BMDS_EINVAL` (an op, a `size`, an
 *         index), `-BMDS_ENODEV` (a pin it doesn't have, or no `io/adc0`), `-BMDS_EBUSY` (its unit
 *         streams), `-BMDS_EIO`, `-BMDS_EFAULT`, `-BMDS_ENOSYS`.
 */
static inline int32_t bmds_adc_ctl(int32_t fd, uint32_t op, void *arg) {
        if (!bmds_sys_has(BMDS_SYS_ADC_CTL)) return -BMDS_ENOSYS;
        return ((bmds_sys_adc_ctl_fn)bmds_sys->slot[BMDS_SYS_ADC_CTL])(fd, op, arg);
}

/**
 * @brief Scans for the Wi-Fi networks around network interface @p index (as `net_info`'s) and
 *        writes up to @p count access points found into @p out, strongest first (slot 148,
 *        appended 2026-11-24, devplan/network.md §38.4). Its radio is powered for it if it was
 *        off. Waits for the scan: a few seconds. A network is joined through its settings
 *        (`net/<name>/ssid`, `net/<name>/passphrase`).
 * @return The access points written, or `-BMDS_ENODEV` (no such interface), `-BMDS_ENOTSUP`
 *         (not a radio), `-BMDS_ENETDOWN` (it is disabled, or didn't come up), `-BMDS_ETIMEDOUT`,
 *         `-BMDS_EFAULT`, `-BMDS_EINVAL` (`size`), `-BMDS_ENOMEM`, `-BMDS_ENOSYS`.
 */
static inline int32_t bmds_net_scan(uint32_t index, bmds_net_ap_t *out, uint32_t count) {
        if (!bmds_sys_has(BMDS_SYS_NET_SCAN)) return -BMDS_ENOSYS;
        return ((bmds_sys_net_scan_fn)bmds_sys->slot[BMDS_SYS_NET_SCAN])(index, out, count);
}

/**
 * @brief Fills @p info (its `size` set) with the board's power: its battery's charge, voltage and
 *        current, where the power comes from, its charger (slot 149, appended 2026-11-24,
 *        devplan/power.md §2). A board without a battery reading gives no `BMDS_POWER_BATTERY`.
 * @return 0, or `-BMDS_EFAULT`, `-BMDS_EINVAL` (`size`), `-BMDS_ENOSYS`.
 */
static inline int32_t bmds_power_info(bmds_power_info_t *info) {
        if (!bmds_sys_has(BMDS_SYS_POWER_INFO)) return -BMDS_ENOSYS;
        return ((bmds_sys_power_info_fn)bmds_sys->slot[BMDS_SYS_POWER_INFO])(info);
}

/**
 * @brief Opens a watch on the board's power (slot 150, appended 2026-11-24): a descriptor readable
 *        (`io_poll`) after a change to where the power comes from, charging, the charge by a whole
 *        point or the charger's settings (not every reading). A read (a multiple of 4 bytes) gives
 *        one `uint32_t`, the changes since boot, waiting while nothing changed since the
 *        descriptor's last read or its opening; then `power_info` says what. Closing it ends the
 *        watch. @p flags: 0 or `BMDS_O_CLOEXEC`.
 * @return The descriptor, or `-BMDS_EINVAL`, `-BMDS_ENODEV` (no battery reading), `-BMDS_ENOMEM`,
 *         `-BMDS_EMFILE`, `-BMDS_ENOSYS`.
 */
static inline int32_t bmds_power_watch(uint32_t flags) {
        if (!bmds_sys_has(BMDS_SYS_POWER_WATCH)) return -BMDS_ENOSYS;
        return ((bmds_sys_power_watch_fn)bmds_sys->slot[BMDS_SYS_POWER_WATCH])(flags);
}

/**
 * @brief Configures motion stream @p fd (if @p set isn't NULL; slot 151, appended 2026-11-24),
 *        then reads back what was chosen (if @p got isn't NULL). A new configuration empties
 *        the ring and starts its counts again.
 * @return 0, or `-BMDS_EINVAL`, `-BMDS_ENOTTY` (not a motion stream), `-BMDS_EBADF`,
 *         `-BMDS_EFAULT`, `-BMDS_ENOMEM`, `-BMDS_ENOSYS`.
 */
static inline int32_t bmds_imu_config(int32_t fd, const bmds_imu_config_t *set, bmds_imu_config_t *got) {
        if (!bmds_sys_has(BMDS_SYS_IMU_CONFIG)) return -BMDS_ENOSYS;
        return ((bmds_sys_imu_config_fn)bmds_sys->slot[BMDS_SYS_IMU_CONFIG])(fd, set, got);
}

/**
 * @brief Fills @p status (its `size` set) with motion stream @p fd's state (slot 152).
 * @return 0, or `-BMDS_ENOTTY`, `-BMDS_EBADF`, `-BMDS_EFAULT`, `-BMDS_ENOSYS`.
 */
static inline int32_t bmds_imu_status(int32_t fd, bmds_imu_status_t *status) {
        if (!bmds_sys_has(BMDS_SYS_IMU_STATUS)) return -BMDS_ENOSYS;
        return ((bmds_sys_imu_status_fn)bmds_sys->slot[BMDS_SYS_IMU_STATUS])(fd, status);
}

/**
 * @brief Fills @p info (its `size` set) with font @p font's metrics and name.
 * @return 0, or `-BMDS_EBADF` (not an open font), `-BMDS_EINVAL` (`size`), `-BMDS_EFAULT`.
 */
static inline int32_t bmds_font_info(int32_t font, bmds_font_info_t *info) {
        return ((bmds_sys_font_info_fn)bmds_sys->slot[BMDS_SYS_FONT_INFO])(font, info);
}

/**
 * @brief Measures @p length bytes of UTF-8 @p text in font @p font, to a newline and as far as
 *        @p max_width pixels allow (0: no limit), into @p extent (its `size` set).
 * @return 0, or `-BMDS_EBADF` (not an open font), `-BMDS_EINVAL` (`size`), `-BMDS_EFAULT`.
 */
static inline int32_t bmds_text_measure(int32_t font, const char *text, uint32_t length, uint32_t max_width,
                                        bmds_text_extent_t *extent) {
        return ((bmds_sys_text_measure_fn)bmds_sys->slot[BMDS_SYS_TEXT_MEASURE])(font, text, length, max_width, extent);
}

/**
 * @brief Draws a line of text into the program's pixels (`bmds_text_draw_t`), clipped, through
 *        the system's glyph cache. Takes about 5 KB of the caller's stack.
 * @return The width drawn in pixels, or `-BMDS_EBADF` (not an open font),
 *         `-BMDS_EINVAL` (a format, flag, size or `size`), `-BMDS_ENOMEM`, `-BMDS_EIO` (a damaged
 *         glyph), `-BMDS_EFAULT`.
 * @hotpath The glyphs come from the cache: a line of 57 characters takes about 0.3 ms.
 */
static inline int32_t bmds_text_draw(const bmds_text_draw_t *draw) {
        return ((bmds_sys_text_draw_fn)bmds_sys->slot[BMDS_SYS_TEXT_DRAW])(draw);
}

/**
 * @brief Fills @p face (its `size` set) with installed face @p index (0 up: unscii first, then
 *        the TrueType files found in font/paths).
 * @return 0, or `-BMDS_ENOENT` (past the last), `-BMDS_EINVAL` (`size`), `-BMDS_EFAULT`.
 */
static inline int32_t bmds_font_list(uint32_t index, bmds_font_face_t *face) {
        return ((bmds_sys_font_list_fn)bmds_sys->slot[BMDS_SYS_FONT_LIST])(index, face);
}

/**
 * @brief Says @p text aloud in the default voice (`speech/voice`) on `/dev/dsp`, and returns
 *        once it has been heard: `audio_speak` and an audio fd, as `say` does.
 * @return 0, or a call's `-errno` (`-BMDS_ENOSYS` without speech in the kernel; `-BMDS_EINTR`
 *         on a signal, the rest dropped).
 * @blocking While it speaks.
 */
static inline int32_t bmds_say(const char *text) {
        bmds_speak_config_t config = {sizeof(bmds_speak_config_t), BMDS_O_CLOEXEC, 0, 0, 0, 0};
        /* 2 s queued (a sentence at the slowest rate takes over 0.5 s to start), playing from 0.25 s. */
        bmds_audio_config_t audio = {sizeof(bmds_audio_config_t), BMDS_AUDIO_S16LE, 1, 16000, 32768, 4000, 0, 0};
        int16_t             samples[256];
        const char         *at = text;
        uint32_t            left = 0;
        int32_t             speech, dsp, r = 0;
        if (!bmds_sys_has(BMDS_SYS_AUDIO_SPEAK)) return -BMDS_ENOSYS;
        while (text[left] != 0) left++;
        left++; /* its NUL too: everything is said */
        speech = bmds_audio_speak(&config);
        if (speech < 0) return speech;
        dsp = bmds_open("/dev/dsp", BMDS_O_WRITE | BMDS_O_CLOEXEC);
        if (dsp < 0) {
                bmds_close(speech);
                return dsp;
        }
        r = bmds_audio_config(dsp, &audio, 0);
        while (r >= 0) {
                if (left != 0) {
                        r = bmds_write(speech, at, left);
                        if (r == -BMDS_EAGAIN) r = 0;
                        if (r < 0) break;
                        at += r;
                        left -= (uint32_t)r;
                }
                r = bmds_read(speech, samples, sizeof(samples));
                if (r < 0) break;
                if (r == 0) {
                        if (left == 0) break; /* the NUL written and all before it said */
                        continue;
                }
                {
                        const char *p = (const char *)samples;
                        int32_t     n = r;
                        while (n > 0) {
                                r = bmds_write(dsp, p, (uint32_t)n);
                                if (r < 0) break;
                                p += r;
                                n -= r;
                        }
                }
        }
        bmds_close(speech);
        /* The close waits until what is queued has played (a signal drops it). */
        if (r >= 0)
                r = bmds_close(dsp);
        else
                bmds_close(dsp);
        return r < 0 ? r : 0;
}

#ifdef __cplusplus
}
#endif

#endif /* BMDS_SYS_H */
