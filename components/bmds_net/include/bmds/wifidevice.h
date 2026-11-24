/**
 * @file      wifidevice.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <bmds/config.h>
#include <bmds/ethernet.h>
#include <bmds/mutex.h>
#include <bmds/netdevice.h>
#include <bmds/semaphore.h>
#include <bmds/spinlock.h>
#include <bmds/sysconf.h>
#include <bmds/task.h>

BMDS_NAMESPACE_BEGIN

class HostedLink;

/**
 * @brief Wi-Fi's station, `wlan0`, through a hosted coprocessor (`BoardWifi`: Espressif's
 *        esp-hosted slave on SDIO, devplan/network.md §38): a `NetDevice` whose link is up while
 *        it is associated.
 *
 * Two tasks: the reader (`wlan0`) takes what the coprocessor sends (station frames to the
 * receiver, RPC replies, events) as its interrupt says; the control task (`wlan0c`) powers it,
 * starts Wi-Fi on it, and joins the network the settings name (`net/wlan0/ssid`,
 * `net/wlan0/passphrase`), again after each loss. `net/wlan0/enabled` off powers the coprocessor
 * off; `net/wlan0/antenna` chooses the antenna where the board has a switch. Received frames are copied out of the read buffer into the device's own (the coprocessor
 * sends them back to back); sent ones into the transfer's.
 *
 * @par Thread Safety
 * Thread-safe in tasks. Not ISR-safe.
 */
class WifiDevice final : public NetDevice {
        public:
                /** @brief Receive buffers the receiver may hold. */
                static constexpr size_t RxBuffers = 16;

                /** @brief An access point a scan found. */
                struct AccessPoint {
                                char       ssid[33] = {};
                                MacAddress bssid;
                                uint8_t    channel = 0;
                                int8_t     rssi = 0;
                                uint8_t    auth = 0; ///< `authName()`'s.
                };

                /** @brief Where it is. */
                struct Status {
                                bool       enabled = false;
                                bool       powered = false;    ///< The coprocessor is up and Wi-Fi started on it.
                                bool       associated = false; ///< The link.
                                char       firmware[16] = {};  ///< The coprocessor's ("1.4.1").
                                char       ssid[33] = {};      ///< The network joined, or being joined.
                                MacAddress bssid;
                                uint8_t    channel = 0;
                                int8_t     rssi = 0; ///< At the last look (`status()` asks while associated).
                                uint8_t    auth = 0;
                                uint32_t   lastReason = 0; ///< Why it last lost the network (802.11's reason codes).
                                uint32_t   connects = 0;   ///< Associations since boot.
                                bool       antennaSwitch = false;   ///< The board can choose an antenna.
                                bool       externalAntenna = false; ///< The external one is in use.
                };

                /** @brief Boot stage: makes the board's `wlan0` (registered as a network device), if it has one. */
                static Error init();

                /** @brief Returns `wlan0`, or nullptr. */
                static WifiDevice *instance();

                /** @brief Returns an auth mode's name ("open", "WPA2-PSK", ...). */
                static const char *authName(uint8_t auth);

                WifiDevice();

                /**
                 * @brief Scans every channel and returns what it found, strongest first.
                 * @return The access points written (at most `out.size()`); `NotReady` while the
                 *         coprocessor isn't up, `Timeout`.
                 * @blocking Several seconds.
                 */
                Result<size_t> scan(Span<AccessPoint> out, unsigned int timeoutMs);

                /** @brief Returns where it is (the signal asked for while associated). @blocking Briefly. */
                Status status();

                // NetDevice
                Kind             kind() const override { return Kind::Wifi; }
                const char      *name() const override { return "wlan0"; }
                MacAddress       address() const override;
                MacAddress       factoryAddress() const override { return address(); }
                Error            setAddress(const MacAddress &address) override;
                Error            setMulticast(Span<const MacAddress> groups) override;
                Link             link() const override;
                Counters         counters() const override;
                bool             checksumsReceived() const override { return false; }
                void             setReceiver(Receiver receiver, void *arg) override;
                Receiver         receiver(void *&arg) const override;
                void             setLinkHandler(LinkHandler handler, void *arg) override;
                void             setTxDone(TxDone done, void *arg) override;
                void             release(const RxFrame &frame) override;
                Result<uint32_t> transmit(Span<const uint8_t> frame, uint32_t flags, unsigned int timeoutMs) override;
                Result<uint32_t> transmit(Span<const Span<const uint8_t>> pieces, uint32_t flags,
                                          unsigned int timeoutMs) override;
                Result<uint32_t> transmitInPlace(Span<const Span<const uint8_t>> pieces, uint32_t flags, void *token,
                                                 unsigned int timeoutMs) override;
                bool             radio(Radio &out) const override;

                struct Impl; // the driver's state (wifidevice.cpp)

        private:
                static void readerEntry(void *arg);
                static void controlEntry(void *arg);
                static void settingsChanged(void *arg);

                void  rpcIn(Span<const uint8_t> body); // a reply or an event, the reader's
                void  setLink(bool up);
                Error powerUp();
                void  powerDown();
                Error join(const char *ssid, const char *pass);
                void  applyAntenna();
                void  refreshSignal(); // the RSSI asked for while joined (the tray's bars)

                Impl *_impl = nullptr;
};

BMDS_NAMESPACE_END
