/**
 * @file      wificommand.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * `wifi`: Wi-Fi's station, wlan0 (devplan/network.md §38): where it is, a scan, the network to
 * join (net/wlan0/ssid, its passphrase the saved network's), the saved networks (§38.5).
 */

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <bmds/shell.h>
#include <bmds/sysconf.h>
#include <bmds/system.h>
#include <bmds/vfs.h>
#include <bmds/wifidevice.h>
#include <bmds/wifinetworks.h>

BMDS_NAMESPACE_BEGIN

namespace {

        constexpr size_t       MaxShown = 24;
        constexpr unsigned int ScanTimeoutMs = 15'000;

        void mac(char (&out)[18], const MacAddress &m) {
                std::snprintf(out, sizeof(out), "%02x:%02x:%02x:%02x:%02x:%02x", m.bytes[0], m.bytes[1], m.bytes[2],
                              m.bytes[3], m.bytes[4], m.bytes[5]);
                return;
        }

        int runStatus(CommandContext &ctx, WifiDevice &w) {
                const WifiDevice::Status s = w.status();
                char                     a[18], b[18];
                mac(a, w.address());
                mac(b, s.bssid);
                ctx.printf("wlan0: %s%s, coprocessor %s%s%s\n", s.enabled ? "enabled" : "disabled",
                           s.powered ? "" : " (off)", s.powered ? "up" : "off",
                           s.firmware[0] != '\0' ? ", firmware " : "", s.firmware);
                if (s.powered) ctx.printf("  address %s\n", a);
                const char *expected = WifiDevice::expectedFirmware();
                if (s.firmware[0] != '\0' && expected[0] != '\0' && std::strcmp(s.firmware, expected) != 0)
                        ctx.printf("  BMDS comes with firmware %s (update coprocessor installs it)\n", expected);
                if (s.powered) {
                        static constexpr const char *Ps[] = {"off", "light", "deep"};
                        ctx.printf("  power saving %s (net/wlan0/powersave)\n", Ps[s.powerSave < 3 ? s.powerSave : 0]);
                }
                if (s.antennaSwitch)
                        ctx.printf("  antenna %s (net/wlan0/antenna)\n", s.externalAntenna ? "external" : "internal");
                if (s.associated) {
                        ctx.printf("  joined %s (%s), channel %u, %s, signal %d dBm\n", s.ssid, b, unsigned(s.channel),
                                   NetDevice::securityName(s.security), int(s.rssi));
                } else if (s.ssid[0] != '\0') {
                        ctx.printf("  joining %s", s.ssid);
                        if (s.lastReason != 0) ctx.printf(" (last left: reason %u)", unsigned(s.lastReason));
                        ctx.printf("\n");
                } else if (s.looking) {
                        const uint32_t now = uint32_t(System::uptimeUs() / 1000);
                        const int32_t  in = s.lookAtMs == 0 ? 0 : int32_t(s.lookAtMs - now) / 1000;
                        ctx.printf("  looking for a saved network that may join by itself (next look %s%d s)\n",
                                   in > 0 ? "in " : "", in > 0 ? int(in) : 0);
                } else {
                        ctx.printf("  no network chosen%s (wifi connect SSID [PASSPHRASE])\n",
                                   s.autoJoin ? "" : ", none joined by itself");
                }
                ctx.printf("  %u joins since boot\n", unsigned(s.connects));
                return Shell::ExitSuccess;
        }

        int runScan(CommandContext &ctx, WifiDevice &w) {
                NetDevice::AccessPoint aps[MaxShown];
                auto [n, err] = w.scan(Span<NetDevice::AccessPoint>(aps, MaxShown), ScanTimeoutMs);
                if (err.isError()) {
                        ctx.eprintf("wifi: scan: %s\n", err.desc());
                        return Shell::ExitFailure;
                }
                ctx.printf("%-32s  %-17s  ch  dBm  security\n", "network", "access point");
                for (size_t i = 0; i < n; ++i) {
                        char b[18];
                        mac(b, aps[i].bssid);
                        ctx.printf("%-32s  %s  %2u  %4d  %s\n", aps[i].network[0] != '\0' ? aps[i].network : "(hidden)",
                                   b, unsigned(aps[i].channel), int(aps[i].rssi),
                                   NetDevice::securityName(aps[i].security));
                }
                return Shell::ExitSuccess;
        }

        // `wifi connect [-n] SSID [PASS]`: saved as entered (§38.5; -n: not joined by itself), then
        // chosen. Without PASS, a saved network's passphrase.
        int runConnect(CommandContext &ctx, const char *ssid, const char *pass, int autoJoin) {
                String saved;
                if (ssid[0] != '\0' && pass[0] == '\0' && WifiNetworks::passphrase(StringView(ssid), saved).isOk())
                        pass = saved.cStr();
                if (ssid[0] != '\0') {
                        const Error s = WifiNetworks::save(StringView(ssid), StringView(pass), autoJoin);
                        if (s == Error::Full)
                                ctx.eprintf("wifi: not saved: 16 networks are saved, each allowed to join by itself "
                                            "(wifi forget one)\n");
                        else if (s.isError())
                                ctx.eprintf("wifi: not saved: %s\n", s.desc());
                }
                // Chosen: joining by itself on again (Disconnect turned it off: §38.5).
                Error err = SysConf::set(StringView("net/wlan0/ssid"), StringView(ssid));
                if (err.isOk())
                        err = SysConf::set(StringView("net/wlan0/auto-join"), ssid[0] != '\0' ? "true" : "false");
                if (err.isError()) {
                        ctx.eprintf("wifi: %s\n", err.desc());
                        return Shell::ExitFailure;
                }
                if (ssid[0] != '\0')
                        ctx.printf("wlan0 joins %s (sysconf save keeps the choice)\n", ssid);
                else
                        ctx.printf("wlan0 left its network; it joins none by itself until one is chosen or the next "
                                   "boot\n");
                return Shell::ExitSuccess;
        }

        int runSaved(CommandContext &ctx) {
                WifiNetworks::Saved saved[WifiNetworks::MaxSaved];
                const size_t        n = WifiNetworks::list(Span<WifiNetworks::Saved>(saved, WifiNetworks::MaxSaved));
                if (n == 0) {
                        ctx.printf("no saved networks\n");
                        return Shell::ExitSuccess;
                }
                ctx.printf("%-32s  priority  by itself  passphrase  joined\n", "network");
                for (size_t i = 0; i < n; ++i) {
                        char joined[12];
                        if (saved[i].recency < 0)
                                std::snprintf(joined, sizeof(joined), "never");
                        else if (saved[i].recency == 0)
                                std::snprintf(joined, sizeof(joined), "last");
                        else
                                std::snprintf(joined, sizeof(joined), "%d before", int(saved[i].recency));
                        ctx.printf("%-32s  %8ld  %-9s  %-10s  %s\n", saved[i].ssid, long(saved[i].priority),
                                   saved[i].autoJoin ? "yes" : "no", saved[i].hasPassphrase ? "set" : "none", joined);
                }
                return Shell::ExitSuccess;
        }

        int report(CommandContext &ctx, const char *ssid, Error err) {
                if (err.isOk()) return Shell::ExitSuccess;
                ctx.eprintf("wifi: %s: %s\n", ssid, err == Error::NotExist ? "not a saved network" : err.desc());
                return Shell::ExitFailure;
        }

        // An update's image, read from its file; its progress every 64 KB.
        struct Update {
                        CommandContext  &ctx;
                        FileHandle::Ptr &file;
                        uint64_t         size = 0;
                        size_t           told = 0;
        };

        Result<size_t> readImage(void *arg, Span<uint8_t> out) {
                auto &u = *static_cast<Update *>(arg);
                if (u.ctx.isInterrupted()) return makeError<size_t>(Error::Interrupted);
                auto [n, err] = u.file->read(WritableByteSpan(out.data(), out.size()), WaitForever);
                if (err == Error::EndOfFile) return makeResult<size_t>(0);
                return err.isError() ? makeError<size_t>(err) : makeResult(n);
        }

        void updated(void *arg, size_t written) {
                auto &u = *static_cast<Update *>(arg);
                if (written - u.told < 64 * 1024 && written != u.size) return;
                u.told = written;
                u.ctx.printf("\r  %u of %u KB", unsigned(written / 1024), unsigned(u.size / 1024));
                return;
        }

        int runUpdate(CommandContext &ctx, WifiDevice &w, const char *path) {
                const Vfs::Context vfs = ctx.vfs();
                auto [info, serr] = Vfs::stat(StringView(path), vfs);
                auto [file, err] = Vfs::open(StringView(path), Vfs::Read, vfs);
                if (serr.isError() || err.isError()) {
                        ctx.eprintf("wifi: %s: %s\n", path, (err.isError() ? err : serr).desc());
                        return Shell::ExitFailure;
                }
                Update u{ctx, file, info.size};
                ctx.printf("wlan0: coprocessor firmware %s, writing %s (%u KB)\n", w.status().firmware, path,
                           unsigned(u.size / 1024));
                err = w.updateFirmware(readImage, &u, updated, &u);
                ctx.printf("\n");
                if (err.isError()) {
                        ctx.eprintf("wifi: update: %s%s\n",
                                    err == Error::Invalid ? "not an ESP-IDF app image" : err.desc(),
                                    err == Error::IoError ? " (the coprocessor refused it: its log says why)" : "");
                        return Shell::ExitFailure;
                }
                ctx.printf("wlan0: coprocessor firmware %s\n", w.status().firmware);
                return Shell::ExitSuccess;
        }

        int runWifi(CommandContext &ctx) {
                WifiDevice *w = WifiDevice::instance();
                if (w == nullptr) {
                        ctx.eprintf("wifi: this board has no Wi-Fi\n");
                        return Shell::ExitFailure;
                }
                const auto args = ctx.args();
                if (args.size() == 1) return runStatus(ctx, *w);
                if (args.size() == 2 && std::strcmp(args[1], "scan") == 0) return runScan(ctx, *w);
                if (args.size() >= 3 && std::strcmp(args[1], "connect") == 0) {
                        const bool   no = std::strcmp(args[2], "-n") == 0;
                        const size_t at = no ? 3 : 2;
                        if (args.size() != at + 1 && args.size() != at + 2) return ctx.usage();
                        return runConnect(ctx, args[at], args.size() == at + 2 ? args[at + 1] : "", no ? 0 : 1);
                }
                if (args.size() == 2 && std::strcmp(args[1], "disconnect") == 0) return runConnect(ctx, "", "", -1);
                if (args.size() == 2 && std::strcmp(args[1], "saved") == 0) return runSaved(ctx);
                if (args.size() == 3 && std::strcmp(args[1], "forget") == 0)
                        return report(ctx, args[2], WifiNetworks::forget(StringView(args[2])));
                if (args.size() == 4 && std::strcmp(args[1], "priority") == 0) {
                        char      *end = nullptr;
                        const long n = std::strtol(args[3], &end, 10);
                        if (end == args[3] || *end != '\0' || n < -1000 || n > 1000) return ctx.usage();
                        return report(ctx, args[2], WifiNetworks::setPriority(StringView(args[2]), int32_t(n)));
                }
                if (args.size() == 3 && std::strcmp(args[1], "update") == 0) return runUpdate(ctx, *w, args[2]);
                return ctx.usage();
        }

} // namespace

BMDS_SHELL_COMMAND(wifi, runWifi,
                   "[scan | connect [-n] SSID [PASSPHRASE] | disconnect | saved | forget SSID | priority SSID N | "
                   "update IMAGE]",
                   "Wi-Fi's station, wlan0: where it is; the networks around; the network it joins "
                   "(net/wlan0/ssid: sysconf save keeps the choice), saved with its passphrase (a saved one's "
                   "used when none is given; -n: not joined by itself); disconnect: none joined, by itself "
                   "either, until one is chosen or the next boot; the saved networks, "
                   "one forgotten, one's priority (-1000 to 1000, higher first); its coprocessor's "
                   "firmware replaced by IMAGE (an ESP-IDF app image, written over Wi-Fi's own link)")

BMDS_NAMESPACE_END
