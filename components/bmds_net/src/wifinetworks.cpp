/**
 * @file      wifinetworks.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * Wi-Fi's saved networks as settings (devplan/network.md §38.5).
 */

#include <cstdio>
#include <cstring>
#include <bmds/configtypes.h>
#include <bmds/mutex.h>
#include <bmds/staticobject.h>
#include <bmds/sysconf.h>
#include <bmds/wifinetworks.h>

BMDS_NAMESPACE_BEGIN

namespace {

        constexpr const char *KeyRecent = "net/wifi/recent";
        constexpr size_t      KeyBytes = 40;
        constexpr size_t      MaxName = 32; // an SSID's bytes

        constinit StaticObject<Mutex> lock;

        void keyOf(char (&out)[KeyBytes], size_t slot, const char *field) {
                std::snprintf(out, sizeof(out), "net/wifi/saved/%u/%s", unsigned(slot), field);
                return;
        }

        // The recent list: slots, most recently joined first.
        size_t readRecent(uint8_t (&out)[WifiNetworks::MaxSaved]) {
                String text;
                (void)SysConf::get(StringView(KeyRecent), text);
                size_t     n = 0;
                StringView rest = text.view();
                while (!rest.isEmpty() && n < WifiNetworks::MaxSaved) {
                        size_t at = 0;
                        while (at < rest.size() && rest[at] == ' ') ++at;
                        unsigned v = 0;
                        bool     digits = false;
                        while (at < rest.size() && rest[at] >= '0' && rest[at] <= '9') {
                                v = v * 10 + unsigned(rest[at++] - '0');
                                digits = true;
                        }
                        if (!digits) break;
                        bool seen = false;
                        for (size_t i = 0; i < n; ++i) seen = seen || out[i] == v;
                        if (v < WifiNetworks::MaxSaved && !seen) out[n++] = uint8_t(v);
                        rest = rest.mid(at);
                }
                return n;
        }

        Error writeRecent(const uint8_t *slots, size_t n) {
                char   text[WifiNetworks::MaxSaved * 3 + 1] = {};
                size_t at = 0;
                for (size_t i = 0; i < n; ++i)
                        at += size_t(
                                std::snprintf(text + at, sizeof(text) - at, i == 0 ? "%u" : " %u", unsigned(slots[i])));
                return SysConf::set(StringView(KeyRecent), StringView(text, at));
        }

        int8_t recencyOf(size_t slot) {
                uint8_t      recent[WifiNetworks::MaxSaved];
                const size_t n = readRecent(recent);
                for (size_t i = 0; i < n; ++i)
                        if (recent[i] == slot) return int8_t(i);
                return -1;
        }

        void readSlot(size_t slot, WifiNetworks::Saved &out) {
                char   key[KeyBytes];
                String value;
                out = WifiNetworks::Saved{};
                out.slot = uint8_t(slot);
                keyOf(key, slot, "ssid");
                if (SysConf::get(StringView(key), value).isOk())
                        std::snprintf(out.ssid, sizeof(out.ssid), "%s", value.cStr());
                keyOf(key, slot, "auto-join");
                const Result<bool> autoJoin = SysConf::getBool(StringView(key));
                out.autoJoin = !autoJoin.isOk() || autoJoin.value();
                keyOf(key, slot, "priority");
                const Result<int32_t> priority = SysConf::getInt(StringView(key));
                out.priority = priority.isOk() ? priority.value() : 0;
                keyOf(key, slot, "passphrase");
                out.hasPassphrase = SysConf::get(StringView(key), value).isOk() && !value.isEmpty();
                out.recency = recencyOf(slot);
                return;
        }

        // The slot holding @p ssid, or -1. The lock held.
        int slotOf(StringView ssid) {
                char   key[KeyBytes];
                String value;
                for (size_t i = 0; i < WifiNetworks::MaxSaved; ++i) {
                        keyOf(key, i, "ssid");
                        if (SysConf::get(StringView(key), value).isOk() && !value.isEmpty() && value.view() == ssid)
                                return int(i);
                }
                return -1;
        }

        // Saves @p slot's keys (and the recent list) in one write of the store.
        Error saveSlot(size_t slot) {
                static constexpr const char *Fields[] = {"ssid", "passphrase", "auto-join", "priority"};
                SysConf::Id                  ids[5];
                size_t                       n = 0;
                for (const char *field : Fields) {
                        char key[KeyBytes];
                        keyOf(key, slot, field);
                        auto [id, err] = SysConf::find(StringView(key));
                        if (err.isError()) return err;
                        ids[n++] = id;
                }
                auto [recent, rerr] = SysConf::find(StringView(KeyRecent));
                if (rerr.isError()) return rerr;
                ids[n++] = recent;
                return SysConf::save(Span<const SysConf::Id>(ids, n));
        }

        // @p slot moved to the front of the recent list (@p add), or out of it.
        Error touchRecent(size_t slot, bool add) {
                uint8_t      recent[WifiNetworks::MaxSaved];
                const size_t n = readRecent(recent);
                uint8_t      next[WifiNetworks::MaxSaved];
                size_t       m = 0;
                if (add) next[m++] = uint8_t(slot);
                for (size_t i = 0; i < n && m < WifiNetworks::MaxSaved; ++i)
                        if (recent[i] != slot) next[m++] = recent[i];
                return writeRecent(next, m);
        }

} // namespace

Error WifiNetworks::declare() {
        if (!lock.isCreated()) lock.create();
        Config::Param recent;
        recent.key = KeyRecent;
        recent.type = Config::Type::String;
        recent.help = "The saved Wi-Fi networks' slots, the one joined most recently first";
        if (auto [id, err] = SysConf::declareKernel(recent); err.isError()) return err;
        for (size_t i = 0; i < MaxSaved; ++i) {
                char ssid[KeyBytes], pass[KeyBytes], autoJoin[KeyBytes], priority[KeyBytes];
                keyOf(ssid, i, "ssid");
                keyOf(pass, i, "passphrase");
                keyOf(autoJoin, i, "auto-join");
                keyOf(priority, i, "priority");
                Config::Param p[4];
                p[0].key = ssid;
                p[0].type = Config::Type::String;
                p[0].help = "A saved Wi-Fi network's name (empty: a free slot)";
                p[0].max = int32_t(MaxName);
                p[1].key = pass;
                p[1].type = Config::Type::Secret;
                p[1].help = "Its passphrase (empty: an open network)";
                p[1].max = 64;
                p[2].key = autoJoin;
                p[2].type = Config::Type::Bool;
                p[2].defaultValue = "true";
                p[2].help = "It may be joined by itself, when no network is chosen";
                p[3].key = priority;
                p[3].type = Config::Type::Int;
                p[3].defaultValue = "0";
                p[3].help = "Joined before saved networks of lower priority";
                p[3].min = -1000;
                p[3].max = 1000;
                for (const Config::Param &param : p) {
                        if (auto [id, err] = SysConf::declareKernel(param); err.isError()) return err;
                }
        }
        return Error::Ok;
}

size_t WifiNetworks::list(Span<Saved> out) {
        if (!lock.isCreated()) return 0;
        Mutex::Locker l(*lock, WaitForever);
        size_t        n = 0;
        for (size_t i = 0; i < MaxSaved && n < out.size(); ++i) {
                Saved s;
                readSlot(i, s);
                if (s.ssid[0] == '\0') continue;
                // In order as it goes: priority, then recency (never joined last).
                size_t at = n;
                while (at > 0) {
                        const Saved &p = out[at - 1];
                        const auto   rank = [](const Saved &x) {
                                return x.recency < 0 ? 127 : x.recency;
                        };
                        if (p.priority > s.priority || (p.priority == s.priority && rank(p) <= rank(s))) break;
                        out[at] = p;
                        --at;
                }
                out[at] = s;
                ++n;
        }
        return n;
}

Error WifiNetworks::find(StringView ssid, Saved &out) {
        if (!lock.isCreated()) return Error::NotExist;
        Mutex::Locker l(*lock, WaitForever);
        const int     slot = slotOf(ssid);
        if (slot < 0) return Error::NotExist;
        readSlot(size_t(slot), out);
        return Error::Ok;
}

Error WifiNetworks::save(StringView ssid, StringView passphrase, int autoJoin) {
        if (ssid.isEmpty() || ssid.size() > MaxName) return Error::Invalid;
        if (!lock.isCreated()) return Error::InvalidState;
        Mutex::Locker l(*lock, WaitForever);
        int           slot = slotOf(ssid);
        const bool    fresh = slot < 0;
        if (fresh) {
                // A free slot, else the one joined longest ago that may not join by itself.
                Saved   candidates[MaxSaved];
                uint8_t count = 0;
                for (size_t i = 0; i < MaxSaved && slot < 0; ++i) {
                        readSlot(i, candidates[count]);
                        if (candidates[count].ssid[0] == '\0')
                                slot = int(i);
                        else if (!candidates[count].autoJoin)
                                ++count;
                }
                if (slot < 0 && count > 0) { // the least recent (never joined: least of all)
                        size_t best = 0;
                        for (size_t i = 1; i < count; ++i) {
                                const int a = candidates[i].recency < 0 ? 127 : candidates[i].recency;
                                const int b = candidates[best].recency < 0 ? 127 : candidates[best].recency;
                                if (a > b) best = i;
                        }
                        slot = candidates[best].slot;
                }
                if (slot < 0) return Error::Full;
        }
        char key[KeyBytes];
        if (!fresh) {
                // Nothing new (a rejoin): no write.
                String now;
                keyOf(key, size_t(slot), "passphrase");
                const bool samePass = SysConf::getSecret(StringView(key), now).isOk() && now.view() == passphrase;
                keyOf(key, size_t(slot), "auto-join");
                const Result<bool> on = SysConf::getBool(StringView(key));
                if (samePass && (autoJoin < 0 || (on.isOk() && on.value() == (autoJoin != 0)))) return Error::Ok;
        }
        Error err = Error::Ok;
        keyOf(key, size_t(slot), "ssid");
        err = SysConf::set(StringView(key), ssid);
        keyOf(key, size_t(slot), "passphrase");
        if (err.isOk()) err = SysConf::set(StringView(key), passphrase);
        keyOf(key, size_t(slot), "auto-join");
        if (err.isOk() && (autoJoin >= 0 || fresh))
                err = SysConf::set(StringView(key), autoJoin == 0 ? StringView("false") : StringView("true"));
        keyOf(key, size_t(slot), "priority");
        if (err.isOk() && fresh) err = SysConf::set(StringView(key), "0");
        if (err.isOk() && fresh) err = touchRecent(size_t(slot), false); // a replaced one's place gone
        if (err.isOk()) err = saveSlot(size_t(slot));
        return err;
}

Error WifiNetworks::forget(StringView ssid) {
        if (!lock.isCreated()) return Error::NotExist;
        Mutex::Locker l(*lock, WaitForever);
        const int     slot = slotOf(ssid);
        if (slot < 0) return Error::NotExist;
        char  key[KeyBytes];
        Error err = Error::Ok;
        // Each back to its default (saved as that: out of the store).
        static constexpr const char *Defaults[][2] = {
                {"ssid", ""}, {"passphrase", ""}, {"auto-join", "true"}, {"priority", "0"}};
        for (const auto &d : Defaults) {
                keyOf(key, size_t(slot), d[0]);
                if (err.isOk()) err = SysConf::set(StringView(key), StringView(d[1]));
        }
        if (err.isOk()) err = touchRecent(size_t(slot), false);
        if (err.isOk()) err = saveSlot(size_t(slot));
        return err;
}

Error WifiNetworks::setPriority(StringView ssid, int32_t priority) {
        if (!lock.isCreated()) return Error::NotExist;
        Mutex::Locker l(*lock, WaitForever);
        const int     slot = slotOf(ssid);
        if (slot < 0) return Error::NotExist;
        char key[KeyBytes], text[16];
        keyOf(key, size_t(slot), "priority");
        std::snprintf(text, sizeof(text), "%ld", long(priority));
        Error err = SysConf::set(StringView(key), StringView(text));
        if (err.isOk()) err = saveSlot(size_t(slot));
        return err;
}

Error WifiNetworks::reorder(Span<const StringView> ssids) {
        if (!lock.isCreated()) return Error::NotExist;
        Mutex::Locker l(*lock, WaitForever);
        SysConf::Id   ids[MaxSaved];
        size_t        n = 0;
        for (size_t i = 0; i < ssids.size() && n < MaxSaved; ++i) {
                const int slot = slotOf(ssids[i]);
                if (slot < 0) continue;
                char key[KeyBytes], text[16];
                keyOf(key, size_t(slot), "priority");
                std::snprintf(text, sizeof(text), "%u", unsigned(ssids.size() - 1 - i));
                if (Error err = SysConf::set(StringView(key), StringView(text)); err.isError()) return err;
                auto [id, ferr] = SysConf::find(StringView(key));
                if (ferr.isError()) return ferr;
                ids[n++] = id;
        }
        return n == 0 ? Error(Error::Ok) : SysConf::save(Span<const SysConf::Id>(ids, n));
}

Error WifiNetworks::setAutoJoin(StringView ssid, bool autoJoin) {
        if (!lock.isCreated()) return Error::NotExist;
        Mutex::Locker l(*lock, WaitForever);
        const int     slot = slotOf(ssid);
        if (slot < 0) return Error::NotExist;
        char key[KeyBytes];
        keyOf(key, size_t(slot), "auto-join");
        Error err = SysConf::set(StringView(key), autoJoin ? StringView("true") : StringView("false"));
        if (err.isOk()) err = saveSlot(size_t(slot));
        return err;
}

Error WifiNetworks::markJoined(StringView ssid) {
        if (!lock.isCreated()) return Error::NotExist;
        Mutex::Locker l(*lock, WaitForever);
        const int     slot = slotOf(ssid);
        if (slot < 0) return Error::NotExist;
        uint8_t recent[MaxSaved];
        if (readRecent(recent) > 0 && recent[0] == slot) return Error::Ok; // no write for nothing
        Error err = touchRecent(size_t(slot), true);
        if (err.isOk()) err = saveSlot(size_t(slot));
        return err;
}

Error WifiNetworks::passphrase(StringView ssid, String &out) {
        out.clear();
        if (!lock.isCreated()) return Error::NotExist;
        Mutex::Locker l(*lock, WaitForever);
        const int     slot = slotOf(ssid);
        if (slot < 0) return Error::NotExist;
        char key[KeyBytes];
        keyOf(key, size_t(slot), "passphrase");
        return SysConf::getSecret(StringView(key), out);
}

BMDS_NAMESPACE_END
