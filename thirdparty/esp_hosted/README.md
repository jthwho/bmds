# esp-hosted (vendored, trimmed)

Espressif's ESP-Hosted, <https://github.com/espressif/esp-hosted-mcu>, the coprocessor side only:
what `coprocessor/esp32c6` builds into the Tab5's Wi-Fi firmware (`devplan/update.md` §22,
`devplan/network.md` §38). BMDS's host driver is its own (`components/bmds_net/src/hostedlink.cpp`,
`wifidevice.cpp`); none of this code runs on the P4. License: `LICENSE` (Apache-2.0) and
`LICENSES/`; protobuf-c's `common/serializers/third_party/msg_codec/protobuf-c/LICENSE`
(BSD-2-Clause).

- **Version:** 3.1.0 (`idf_component.yml`), commit `918feb3db96aee6bb9d5d6205430b7eb70e7c9ce`
  (2026-11-20), with its submodule protobuf-c at `abc67a11c6db271bedbb9f58be85d6f4e2ea8389`
  (v1.4.1).
- **Trimmed:** only the files a clean configure and build of `coprocessor/esp32c6` opens (traced
  with `strace`, 2026-11-24), and the include folders its CMake names (whole: they are headers):
  304 files, 4.2 MB of the checkout's 33 MB. Left out: `examples/`, `docs/`, `tests/`, the host
  side's sources, `tools/` but its CMake check, and the submodules `esp_wifi_remote` and
  `esp-idf-kconfig` (the checkout check looks for them only where `.gitmodules` is, and it isn't
  vendored). The folder is named `esp_hosted`: ESP-IDF takes the component's name from it, and
  esp-hosted's CMake refuses another.
- **Changes:** none. sha256 of every file but this one, concatenated in sorted path order
  (`find . -type f -not -name README.md -print0 | sort -z | xargs -0 cat | sha256sum`):
  `73475883021844fdd04290e378fe027be05f8e044985062490c9aa1934995569`.
- **Updating:** check out the new tag with its submodules, build `coprocessor/esp32c6` against it
  under `strace -f -e trace=open,openat,stat,newfstatat,access`, copy what it opened (and the
  include folders) here, and build again from this copy alone. Its RPC ids are append-only, so
  BMDS's driver keeps working; its start-up exchange is what changed from 1.x to 2.x (the host
  must answer the private start-up event before RPCs start: `WifiDevice::answerStartup()`).
