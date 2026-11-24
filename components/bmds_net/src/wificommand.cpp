/**
 * @file      wificommand.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * `wifi`: the Wi-Fi coprocessor (devplan/network.md §38). For now `probe`, the bring-up's: the
 * coprocessor started, what it sends at start shown, then powered off.
 */

#include <cinttypes>
#include <cstring>
#include <sdmmc_cmd.h>
#include <bmds/board.h>
#include <bmds/clock.h>
#include <bmds/shell.h>
#include "hostedlink.h"

BMDS_NAMESPACE_BEGIN

namespace {

        constexpr unsigned int ProbeMs = 3000;

        const char *interfaceName(HostedLink::Interface i) {
                switch (i) {
                        case HostedLink::Interface::Station: return "station";
                        case HostedLink::Interface::AccessPoint: return "access point";
                        case HostedLink::Interface::Serial: return "serial (RPC)";
                        case HostedLink::Interface::Hci: return "HCI";
                        case HostedLink::Interface::Private: return "private";
                        case HostedLink::Interface::Test: return "test";
                }
                return "?";
        }

        void hex(CommandContext &ctx, Span<const uint8_t> bytes, size_t most) {
                for (size_t i = 0; i < bytes.size() && i < most; ++i)
                        ctx.printf("%s%02x", i % 16 == 0 ? "\n    " : " ", bytes[i]);
                if (bytes.size() > most) ctx.printf(" ...");
                ctx.printf("\n");
                return;
        }

        // The start-up event (type 0x22): TLVs of a byte's tag and a byte's length.
        void showPrivate(CommandContext &ctx, Span<const uint8_t> p) {
                if (p.size() < 2) return;
                ctx.printf("  event 0x%02x, %u bytes of TLVs\n", p[0], unsigned(p[1]));
                size_t       at = 2;
                const size_t end = 2 + size_t(p[1]) < p.size() ? 2 + size_t(p[1]) : p.size();
                while (at + 2 <= end) {
                        const uint8_t tag = p[at], len = p[at + 1];
                        if (at + 2 + len > end) break;
                        const char *name = tag == 0x11   ? "capabilities"
                                           : tag == 0x12 ? "chip"
                                           : tag == 0x13 ? "test raw throughput"
                                           : tag == 0x14 ? "rx queue"
                                           : tag == 0x15 ? "tx queue"
                                           : tag == 0x16 ? "extended capabilities"
                                                         : "?";
                        ctx.printf("    tag 0x%02x (%s), %u bytes:", tag, name, unsigned(len));
                        for (uint8_t i = 0; i < len; ++i) ctx.printf(" %02x", p[at + 2 + i]);
                        ctx.printf("\n");
                        at += 2 + len;
                }
                return;
        }

        // A protobuf varint at @p at (advanced). False: past @p end.
        bool varint(Span<const uint8_t> p, size_t &at, uint64_t &out) {
                out = 0;
                for (unsigned int shift = 0; at < p.size() && shift < 64; shift += 7) {
                        const uint8_t b = p[at++];
                        out |= uint64_t(b & 0x7f) << shift;
                        if ((b & 0x80) == 0) return true;
                }
                return false;
        }

        // Field @p field of message @p p: a varint's value, or a length-delimited one's bytes.
        bool field(Span<const uint8_t> p, uint32_t field, uint64_t &value, Span<const uint8_t> &bytes) {
                size_t at = 0;
                while (at < p.size()) {
                        uint64_t key = 0, v = 0;
                        if (!varint(p, at, key)) return false;
                        const uint32_t type = uint32_t(key & 7);
                        if (type == 0) {
                                if (!varint(p, at, v)) return false;
                                if ((key >> 3) == field) {
                                        value = v;
                                        return true;
                                }
                        } else if (type == 2) {
                                if (!varint(p, at, v) || at + v > p.size()) return false;
                                if ((key >> 3) == field) {
                                        bytes = p.mid(at, size_t(v));
                                        return true;
                                }
                                at += size_t(v);
                        } else {
                                return false; // the RPCs use varints and messages only
                        }
                }
                return false;
        }

        // An RPC frame's body: TLVs (a byte's type, a 16-bit little-endian length): 1 the
        // endpoint, 2 the protobuf.
        Span<const uint8_t> rpcBody(Span<const uint8_t> p, Span<const uint8_t> &endpoint) {
                size_t              at = 0;
                Span<const uint8_t> body;
                while (at + 3 <= p.size()) {
                        const uint8_t t = p[at];
                        const size_t  n = size_t(p[at + 1]) | size_t(p[at + 2]) << 8;
                        if (at + 3 + n > p.size()) break;
                        if (t == 1) endpoint = p.mid(at + 3, n);
                        if (t == 2) body = p.mid(at + 3, n);
                        at += 3 + n;
                }
                return body;
        }

        // Rpc{msg_type 1 (a request), msg_id 350, uid 1, req_get_coprocessor_fwversion (350): {}}
        // in TLVs; the host names its requests' endpoint "RPCRsp" (esp-hosted's compose_tlv()).
        constexpr uint8_t FwVersionRequest[] = {0x01, 0x06, 0x00, 'R',  'P',  'C',  'R',  's',  'p',  0x02, 0x0a,
                                                0x00, 0x08, 0x01, 0x10, 0xde, 0x02, 0x18, 0x01, 0xf2, 0x15, 0x00};

        void showRpc(CommandContext &ctx, Span<const uint8_t> payload) {
                Span<const uint8_t>       endpoint;
                const Span<const uint8_t> body = rpcBody(payload, endpoint);
                uint64_t                  type = 0, id = 0;
                Span<const uint8_t>       none;
                (void)field(body, 1, type, none);
                (void)field(body, 2, id, none);
                ctx.printf("  %.*s: type %u, id %u (0x%x)\n", int(endpoint.size()),
                           reinterpret_cast<const char *>(endpoint.data()), unsigned(type), unsigned(id), unsigned(id));
                Span<const uint8_t> resp;
                uint64_t            unused = 0;
                if (id == 606 && field(body, 606, unused, resp)) {
                        uint64_t r = 0, major = 0, minor = 0, patch = 0;
                        (void)field(resp, 1, r, none);
                        (void)field(resp, 2, major, none);
                        (void)field(resp, 3, minor, none);
                        (void)field(resp, 4, patch, none);
                        ctx.printf("  firmware %u.%u.%u (resp %d)\n", unsigned(major), unsigned(minor), unsigned(patch),
                                   int(int32_t(uint32_t(r))));
                }
                return;
        }

        int runProbe(CommandContext &ctx) {
                if (board().wifi.chip != BoardWifiChip::Hosted) {
                        ctx.eprintf("wifi: this board has no hosted Wi-Fi coprocessor\n");
                        return Shell::ExitFailure;
                }
                HostedLink    link;
                const int64_t t0 = Clock::monotonicNs();
                const Error   err = link.start();
                if (err.isError()) {
                        ctx.eprintf("wifi: the coprocessor didn't start: %s\n", err.desc());
                        return Shell::ExitFailure;
                }
                const sdmmc_card_t *c = link.card();
                ctx.printf("SDIO up in %" PRId64 " ms: %d functions, %d kHz, %u-bit, OCR %08" PRIx32 "\n",
                           (Clock::monotonicNs() - t0) / 1'000'000, c->num_io_functions, c->real_freq_khz,
                           unsigned(1u << c->log_bus_width), c->ocr);
                const int64_t until = Clock::monotonicNs() + int64_t(ProbeMs) * 1'000'000;
                size_t        frames = 0;
                bool          asked = false;
                while (Clock::monotonicNs() < until) {
                        const int64_t left = (until - Clock::monotonicNs()) / 1'000'000;
                        auto [bytes, rerr] = link.receive(unsigned(left > 0 ? left : 1));
                        if (rerr.isError()) {
                                ctx.eprintf("wifi: reading: %s\n", rerr.desc());
                                break;
                        }
                        if (bytes == 0) continue;
                        ctx.printf("read %u bytes%s\n", unsigned(bytes), link.isThrottled() ? " (throttled)" : "");
                        frames += link.forEachFrame(bytes, [&](const HostedLink::Frame &f) {
                                ctx.printf("  %s %u, type 0x%02x, flags %02x, seq %u, %u bytes",
                                           interfaceName(f.interface), unsigned(f.number), f.type, f.flags,
                                           unsigned(f.sequence), unsigned(f.payload.size()));
                                hex(ctx, f.payload, 64);
                                if (f.interface == HostedLink::Interface::Private) showPrivate(ctx, f.payload);
                                if (f.interface == HostedLink::Interface::Serial) showRpc(ctx, f.payload);
                        });
                        // Once it is up (its first RPC event in): its firmware's version asked for.
                        if (!asked && frames >= 2) {
                                asked = true;
                                const Error serr =
                                        link.send(HostedLink::Interface::Serial, 0,
                                                  Span<const uint8_t>(FwVersionRequest, sizeof(FwVersionRequest)), 500);
                                ctx.printf("asked for its firmware's version: %s\n", serr.desc());
                        }
                }
                ctx.printf("%u frames, %u bad; powering it off\n", unsigned(frames), unsigned(link.badFrames()));
                link.stop();
                return Shell::ExitSuccess;
        }

        int runWifi(CommandContext &ctx) {
                const auto args = ctx.args();
                if (args.size() == 2 && std::strcmp(args[1], "probe") == 0) return runProbe(ctx);
                return ctx.usage();
        }

} // namespace

BMDS_SHELL_COMMAND(wifi, runWifi, "probe",
                   "The Wi-Fi coprocessor: 'probe' starts it and shows what it sends at start (bring-up)")

BMDS_NAMESPACE_END
