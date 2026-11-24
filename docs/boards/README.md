# Boards

One document a board BMDS runs on: the human-readable reference its board definition
(`components/bmds_board/boards/<board>/bmds/boarddef.h`) is built from. Update both together; chip
facts that hold on every board go in [`../platforms/`](../platforms/) instead.

| Board | Board directory (`BMDS_BOARD`) | Document | Status |
|---|---|---|---|
| Olimex ESP32-P4-PC | `olimex_esp32p4_pc` | [`olimex-esp32p4-pc.md`](olimex-esp32p4-pc.md) | supported |
| M5Stack Tab5 | `m5stack_tab5` | [`m5stack-tab5.md`](m5stack-tab5.md) | being ported (`devplan/tab5.md`) |

A build is for one board, chosen when it is configured (`docs/BUILDING.md`): its update packages
name it, and a board refuses another board's package.
