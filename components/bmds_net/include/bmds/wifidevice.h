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
 * off; `net/wlan0/antenna` chooses the antenna where the board has a switch;
 * `net/wlan0/powersave` its modem sleep. Received frames are copied out of the read buffer into the device's own (the coprocessor
 * sends them back to back); sent ones into the transfer's.
 *
 * @par Thread Safety
 * Thread-safe in tasks. Not ISR-safe.
 */
class WifiDevice final : public NetDevice {
        public:
                /** @brief Receive buffers the receiver may hold. */
                static constexpr size_t RxBuffers = 16;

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
                                Security   security = Security::Open;
                                uint32_t   lastReason = 0; ///< Why it last lost the network (802.11's reason codes).
                                uint32_t   connects = 0;   ///< Associations since boot.
                                bool       antennaSwitch = false;   ///< The board can choose an antenna.
                                bool       externalAntenna = false; ///< The external one is in use.
                                bool       autoJoin = true;         ///< It may join a saved network by itself.
                                bool       looking = false;         ///< None to join: looking for a saved one around.
                                uint32_t   lookAtMs = 0;            ///< Its next look (uptime ms; 0: now).
                                uint8_t    powerSave = 0; ///< As set: 0 none, 1 light, 2 deep (`net/wlan0/powersave`).
                };

                /** @brief Boot stage: makes the board's `wlan0` (registered as a network device), if it has one. */
                static Error init();

                /** @brief Returns `wlan0`, or nullptr. */
                static WifiDevice *instance();

                WifiDevice();

                /** @brief Returns where it is (the signal asked for while associated). @blocking Briefly. */
                Status status();

                /**
                 * @brief Returns the coprocessor firmware's version this firmware comes with (the
                 *        update package's, devplan/update.md §22: "3.1.0"), or "" if none.
                 */
                static const char *expectedFirmware();

                /** @brief Told the coprocessor's firmware version each time it comes up (the control task). */
                using FirmwareSeen = void (*)(void *arg, const char *version);

                /**
                 * @brief Powers the coprocessor if it is off (kept up a while, as for a scan) and waits
                 *        until it is up (`status().firmware` then says its version).
                 * @return `Ok`; `InvalidState` (disabled), `NotReady` (not up within @p timeoutMs).
                 * @blocking
                 */
                Error wake(unsigned int timeoutMs);

                /**
                 * @brief Told where the board's power comes from (the power service, devplan/power.md
                 *        §2): `net/wlan0/powersave` = `auto` is light on battery, off otherwise.
                 * @nonblocking
                 */
                void setOnBattery(bool onBattery);

                /** @brief Has @p fn told each power-up's version (null: nobody). */
                void setFirmwareSeen(FirmwareSeen fn, void *arg);

                /** @brief An update's image: fills @p out from where it is. @return The bytes (0: the end). */
                using ImageSource = Result<size_t> (*)(void *arg, Span<uint8_t> out);

                /** @brief Told after each piece of an update's image is written. */
                using Progress = void (*)(void *arg, size_t written);

                /**
                 * @brief Replaces the coprocessor's firmware (devplan/network.md §38.3 step 8): the
                 *        ESP-IDF app image @p source reads, written to its other OTA slot by
                 *        esp-hosted's OTA calls (Begin, Write, End; Activate from 2.x), then the
                 *        coprocessor restarted into it and Wi-Fi started again. The slot it runs
                 *        isn't touched: an image it refuses (`OTAEnd` checks it: its chip, its hash)
                 *        leaves it as it was.
                 * @return `Ok` once it is up on the new firmware (`status().firmware`); `InvalidState`
                 *         (disabled), `Busy` (an update runs), `Invalid` (not an app image),
                 *         `NotReady`, `Timeout`, the coprocessor's refusal, or @p source's error.
                 * @blocking Tens of seconds.
                 */
                Error updateFirmware(ImageSource source, void *arg, Progress progress, void *progressArg);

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
                Result<size_t>   scan(Span<AccessPoint> out, unsigned int timeoutMs) override;

                struct Impl; // the driver's state (wifidevice.cpp)

        private:
                static void readerEntry(void *arg);
                static void controlEntry(void *arg);
                static void settingsChanged(void *arg);

                void  rpcIn(Span<const uint8_t> body); // a reply or an event, the reader's
                void  answerStartup();                 // the host's configuration, the reader's
                void  setLink(bool up);
                Error powerUp();
                void  powerDown();
                Error join(const char *ssid, const char *pass);
                void  applyAntenna();
                void  applyPowerSave(); // net/wlan0/powersave on the coprocessor, while it is up
                void  refreshSignal(); // the RSSI asked for while joined (the tray's bars)
                Result<size_t> scanPowered(Span<AccessPoint> out, uint32_t untilMs); // up, the scan lock held
                void           pickNetwork(const char *chosen); // a saved network to join by itself (control)

                Impl *_impl = nullptr;
};

BMDS_NAMESPACE_END
