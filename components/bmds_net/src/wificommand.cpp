/**
 * @file      wificommand.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * `wifi`: Wi-Fi's station, wlan0 (devplan/network.md §38): where it is, a scan, the network to
 * join (net/wlan0/ssid and passphrase, as sysconf would set them).
 */

#include <cstdio>
#include <cstring>
#include <bmds/shell.h>
#include <bmds/sysconf.h>
#include <bmds/wifidevice.h>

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
                if (s.antennaSwitch)
                        ctx.printf("  antenna %s (net/wlan0/antenna)\n", s.externalAntenna ? "external" : "internal");
                if (s.associated) {
                        ctx.printf("  joined %s (%s), channel %u, %s, signal %d dBm\n", s.ssid, b, unsigned(s.channel),
                                   NetDevice::securityName(s.security), int(s.rssi));
                } else if (s.ssid[0] != '\0') {
                        ctx.printf("  joining %s", s.ssid);
                        if (s.lastReason != 0) ctx.printf(" (last left: reason %u)", unsigned(s.lastReason));
                        ctx.printf("\n");
                } else {
                        ctx.printf("  no network set (wifi connect SSID [PASSPHRASE])\n");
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

        int runConnect(CommandContext &ctx, const char *ssid, const char *pass) {
                Error err = SysConf::set(StringView("net/wlan0/ssid"), StringView(ssid));
                if (err.isOk()) err = SysConf::set(StringView("net/wlan0/passphrase"), StringView(pass));
                if (err.isError()) {
                        ctx.eprintf("wifi: %s\n", err.desc());
                        return Shell::ExitFailure;
                }
                ctx.printf("wlan0 joins %s (sysconf save keeps it)\n", ssid[0] != '\0' ? ssid : "nothing");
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
                if ((args.size() == 3 || args.size() == 4) && std::strcmp(args[1], "connect") == 0)
                        return runConnect(ctx, args[2], args.size() == 4 ? args[3] : "");
                if (args.size() == 2 && std::strcmp(args[1], "disconnect") == 0) return runConnect(ctx, "", "");
                return ctx.usage();
        }

} // namespace

BMDS_SHELL_COMMAND(wifi, runWifi, "[scan | connect SSID [PASSPHRASE] | disconnect]",
                   "Wi-Fi's station, wlan0: where it is; the networks around; the network it joins "
                   "(net/wlan0/ssid and passphrase: sysconf save keeps them)")

BMDS_NAMESPACE_END
