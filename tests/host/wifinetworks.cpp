/**
 * @file      wifinetworks.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * Wi-Fi's saved networks over the registry (devplan/network.md §38.5): slots, the order they are
 * listed in, which one goes when all are taken, and that they outlive a restart.
 */

#include <doctest.h>

#include <cstdio>
#include <string>
#include <bmds/blockdevices.h>
#include <bmds/configtypes.h>
#include <bmds/ramflashdevice.h>
#include <bmds/sysconf.h>
#include <bmds/vfs.h>
#include <bmds/wifinetworks.h>

using bmds::Error;
using bmds::Span;
using bmds::String;
using bmds::StringView;
namespace Config = bmds::Config;
namespace SysConf = bmds::SysConf;
namespace Vfs = bmds::Vfs;
namespace WifiNetworks = bmds::WifiNetworks;

namespace {

        struct Flash {
                        Flash() {
                                REQUIRE(Vfs::init().isOk());
                                REQUIRE(device.allocate(4096, 64, bmds::MemSpace::Psram).isOk());
                                char name[bmds::BlockDevices::MaxName + 1];
                                REQUIRE(bmds::BlockDevices::addNumbered(device, "wflash", name).isOk());
                                REQUIRE(Vfs::format(device, bmds::FsFormat::Auto).isOk());
                                REQUIRE(Vfs::mount("/flash", device).isOk());
                        }
                        ~Flash() {
                                Vfs::eject(device);
                                bmds::BlockDevices::remove(device);
                        }
                        bmds::RamFlashDevice device;
        };

        constexpr Config::Param Params[] = {
                {"home", Config::Type::Path, "/flash/home", "Home", 0, 0, nullptr, nullptr},
        };

        // The registry started again from its store (a restart), the slots declared.
        void boot() {
                REQUIRE(SysConf::initForHost(Params, "/flash/sysconf").isOk());
                REQUIRE(WifiNetworks::declare().isOk());
        }

        std::string names() {
                WifiNetworks::Saved s[WifiNetworks::MaxSaved];
                const size_t        n = WifiNetworks::list(Span<WifiNetworks::Saved>(s, WifiNetworks::MaxSaved));
                std::string         out;
                for (size_t i = 0; i < n; ++i) out += std::string(i == 0 ? "" : " ") + s[i].ssid;
                return out;
        }

        std::string pass(const char *ssid) {
                String      p;
                const Error err = WifiNetworks::passphrase(StringView(ssid), p);
                return err.isOk() ? std::string(p.cStr()) : std::string("!") + err.name();
        }

} // namespace

TEST_CASE("WifiNetworks: saved as joined, listed by priority then recency, kept across a restart") {
        Flash f;
        boot();
        CHECK(names() == "");
        CHECK(WifiNetworks::save("home", "correct horse", -1).isOk());
        WifiNetworks::Saved s;
        REQUIRE(WifiNetworks::find("home", s).isOk());
        CHECK(s.autoJoin); // a new one may join by itself
        CHECK(s.priority == 0);
        CHECK(s.recency == -1);
        CHECK(s.hasPassphrase);
        CHECK(pass("home") == "correct horse");
        // The secret isn't read back through the plain get.
        char   key[40];
        String plain;
        std::snprintf(key, sizeof(key), "net/wifi/saved/%u/passphrase", unsigned(s.slot));
        REQUIRE(SysConf::get(StringView(key), plain).isOk());
        CHECK(plain.view() != "correct horse");

        CHECK(WifiNetworks::save("cafe", "", 0).isOk()); // open, not by itself
        CHECK(WifiNetworks::save("work", "w0rkw0rk", 1).isOk());
        CHECK(WifiNetworks::markJoined("work").isOk());
        CHECK(WifiNetworks::markJoined("home").isOk());
        CHECK(names() == "home work cafe"); // equal priority: the last joined first, never joined last
        CHECK(WifiNetworks::setPriority("cafe", 5).isOk());
        CHECK(names() == "cafe home work");
        CHECK(WifiNetworks::setPriority("nowhere", 1) == Error::NotExist);
        {
                // Settings' Up and Down: the order given, numbered from the top down.
                const StringView order[] = {"work", "nowhere", "cafe", "home"};
                CHECK(WifiNetworks::reorder(Span<const StringView>(order)).isOk());
                CHECK(names() == "work cafe home");
                REQUIRE(WifiNetworks::find("work", s).isOk());
                CHECK(s.priority == 3);
                const StringView back[] = {"cafe", "home", "work"};
                CHECK(WifiNetworks::reorder(Span<const StringView>(back)).isOk());
                CHECK(names() == "cafe home work");
                CHECK(WifiNetworks::setPriority("cafe", 5).isOk()); // as it was
        }

        // Saved again: its slot updated, its own choices kept unless given.
        CHECK(WifiNetworks::save("home", "new horse", -1).isOk());
        CHECK(pass("home") == "new horse");
        REQUIRE(WifiNetworks::find("cafe", s).isOk());
        CHECK_FALSE(s.autoJoin);
        CHECK(WifiNetworks::save("cafe", "", -1).isOk());
        REQUIRE(WifiNetworks::find("cafe", s).isOk());
        CHECK_FALSE(s.autoJoin);
        CHECK(s.priority == 5);

        // Everything saved: a restart keeps it.
        boot();
        CHECK(names() == "cafe home work");
        CHECK(pass("work") == "w0rkw0rk");

        // Forgotten: the slot free, the secret gone.
        CHECK(WifiNetworks::forget("work").isOk());
        CHECK(names() == "cafe home");
        CHECK(pass("work") == "!NotExist");
        CHECK(WifiNetworks::forget("work") == Error::NotExist);
        boot();
        CHECK(names() == "cafe home");
        CHECK(WifiNetworks::save("", "x", 1) == Error::Invalid);
        CHECK(WifiNetworks::save("an ssid longer than thirty-two bytes", "x", 1) == Error::Invalid);
}

TEST_CASE("WifiNetworks: all slots taken, the one joined longest ago that may not join by itself goes") {
        Flash f;
        boot();
        char name[16];
        for (unsigned i = 0; i < WifiNetworks::MaxSaved; ++i) {
                std::snprintf(name, sizeof(name), "net%u", i);
                CHECK(WifiNetworks::save(StringView(name), "passphrase", 1).isOk());
        }
        CHECK(WifiNetworks::save("one more", "passphrase", 1) == Error::Full);
        // Two that may not join by itself: the one never joined goes before the one joined.
        CHECK(WifiNetworks::setAutoJoin("net3", false).isOk());
        CHECK(WifiNetworks::setAutoJoin("net7", false).isOk());
        CHECK(WifiNetworks::markJoined("net3").isOk());
        CHECK(WifiNetworks::save("one more", "passphrase", 1).isOk());
        WifiNetworks::Saved s;
        CHECK(WifiNetworks::find("net7", s) == Error::NotExist);
        CHECK(WifiNetworks::find("net3", s).isOk());
        REQUIRE(WifiNetworks::find("one more", s).isOk());
        CHECK(s.autoJoin);
        CHECK(s.recency == -1); // the replaced one's place in the recent list isn't its
        CHECK(WifiNetworks::save("and another", "passphrase", 1).isOk()); // net3 now
        CHECK(WifiNetworks::find("net3", s) == Error::NotExist);
        CHECK(WifiNetworks::save("a third", "passphrase", 1) == Error::Full);
}
