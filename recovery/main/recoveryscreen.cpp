/**
 * @file      recoveryscreen.cpp
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * Recovery's screen (devplan/update.md §12), at the UI scale (devplan/uiscale.md §5.6). Text goes
 * through a strip of internal DMA RAM, one 1x row of cells high, and is copied to the surface (a
 * scaled row in bands of it); the bands and the bar are fills. The panel's texts wrap. One task
 * draws what the terminal's changes, the update's progress and the start ask for.
 */

#include <atomic>
#include <cstdio>
#include <cstring>
#include <new>
#include <bmds/display.h>
#include <bmds/font.h>
#include <bmds/glyphrenderer.h>
#include <bmds/input.h>
#include <bmds/log.h>
#include <bmds/memory.h>
#include <bmds/screenconsole.h>
#include <bmds/semaphore.h>
#include <bmds/system.h>
#include <bmds/terminalkeys.h>
#include <bmds/terminalview.h>
#include <bmds/textwrap.h>
#include <bmds/thread.h>
#include <bmds/uiscale.h>
#include <bmds/utf8.h>
#include <bmds/update.h>
#include <bmds/videomodes.h>
#include "recoveryscreen.h"

BMDS_NAMESPACE_BEGIN

namespace {

        constexpr uint16_t Width = 1280;
        constexpr uint16_t Height = 720;
        constexpr uint16_t StripRows = 16; // the strip: one 1x row of cells; scaled text in bands of it
        constexpr size_t   StripStride = size_t(Width) * 3;
        constexpr uint16_t MaxRows = Height / 16;    // the terminal's, at 1x
        constexpr uint16_t MaxLineCells = Width / 8; // a line of the panel's, at 1x
        constexpr size_t   MaxWrapped = 8;           // the lines one of the panel's texts wraps into
        constexpr size_t   MaxItems = 3;             // the panel's texts and its bar
        constexpr size_t   TextBytes = 192;

        constexpr uint32_t BandBackground = 0x6a1010;
        constexpr uint32_t BandText = 0xffc040;
        constexpr uint32_t PanelBackground = 0x1c1c1c;
        constexpr uint32_t PanelText = 0xe8e8e8;
        constexpr uint32_t PanelDim = 0x9c9c9c;
        constexpr uint32_t BarBackground = 0x3c3c3c;
        constexpr uint32_t BarFill = 0xffb020;
        constexpr uint32_t GoodText = 0x70e070;
        constexpr uint32_t BadText = 0xff7070;
        constexpr uint32_t TerminalBackground = 0x000000;

        constexpr unsigned DrawTimeoutMs = 1000;

        // Panel redraws the panel; Progress too, while an update runs. Each line replaces its pixels
        // in one go (with one buffer, a fill first would flicker).
        enum Dirty : uint32_t {
                Band = 1u << 0,
                Panel = 1u << 1,
                Progress = 1u << 2,
                Terminal = 1u << 3
        };

        enum class Phase : uint8_t {
                Idle,
                Running,
                Applied,
                FailedRestarting,
                FailedStaying
        };

        // The screen's sizes at the UI scale's text factor (devplan/uiscale.md §5.6): the 8x16
        // font's cells, and everything around them, that many times; the band, the panel (as tall
        // as its longest texts wrap to: §5.7), a rule, then the terminal.
        struct Layout {
                        uint16_t factor = 1;
                        uint16_t cellWidth = 8, cellHeight = 16;
                        uint16_t margin = 16; // the text's left edge in the band and the panel
                        uint16_t textWidth = 0, panelColumns = 0;
                        uint16_t bandHeight = 32;
                        uint16_t panelTop = 0, panelHeight = 0, panelLines = 0;
                        uint16_t padding = 12, pitch = 22; // the panel's: above its first line, line to line
                        uint16_t ruleTop = 0, ruleHeight = 2;
                        uint16_t terminalX = 8, terminalY = 0, columns = 0, rows = 0;
                        uint16_t barHeight = 12, barGap = 16, barWidth = 0, percentWidth = 0;

                        static Layout at(uint16_t factor) {
                                Layout l;
                                l.factor = factor;
                                l.cellWidth = uint16_t(8 * factor);
                                l.cellHeight = uint16_t(16 * factor);
                                l.margin = uint16_t(16 * factor);
                                l.textWidth = uint16_t(Width - 2 * l.margin);
                                l.panelColumns = uint16_t(l.textWidth / l.cellWidth);
                                if (l.panelColumns > MaxLineCells) l.panelColumns = MaxLineCells;
                                l.bandHeight = uint16_t(32 * factor);
                                l.panelTop = l.bandHeight;
                                l.padding = uint16_t(12 * factor);
                                l.pitch = uint16_t(22 * factor);
                                l.ruleHeight = uint16_t(2 * factor);
                                l.terminalX = uint16_t(8 * factor);
                                l.barHeight = uint16_t(12 * factor);
                                l.barGap = uint16_t(16 * factor);
                                l.percentWidth = uint16_t(5 * l.cellWidth);
                                l.barWidth = uint16_t(l.textWidth - l.barGap - l.percentWidth);
                                return l;
                        }

                        // With the panel's line count known: the panel's height and the terminal below.
                        void place(uint16_t lines) {
                                panelLines = lines;
                                panelHeight = uint16_t(2 * padding + lines * pitch - (pitch - cellHeight));
                                ruleTop = uint16_t(panelTop + panelHeight);
                                terminalY = uint16_t(ruleTop + ruleHeight + 6 * factor);
                                columns = uint16_t((Width - 2 * terminalX) / cellWidth);
                                const int room = Height - terminalY - 4 * factor;
                                rows = uint16_t(room > 0 ? room / cellHeight : 0);
                                if (rows > MaxRows) rows = MaxRows;
                                return;
                        }

                        uint16_t lineTop(uint16_t line) const { return uint16_t(panelTop + padding + line * pitch); }
        };

        // What the panel says: texts, and the bar where an update's progress shows.
        struct PanelContent {
                        struct Item {
                                        const char *text = nullptr; // null: the bar
                                        uint32_t    color = 0;
                        };

                        Item   items[MaxItems];
                        size_t count = 0;
                        char   buffers[MaxItems][TextBytes] = {};

                        void add(const char *text, uint32_t color) {
                                if (count < MaxItems) items[count++] = Item{text, color};
                                return;
                        }

                        template <typename... Args> void addf(uint32_t color, const char *format, Args... args) {
                                if (count >= MaxItems) return;
                                std::snprintf(buffers[count], TextBytes, format, args...);
                                add(buffers[count], color);
                                return;
                        }

                        void addBar() {
                                add(nullptr, 0);
                                return;
                        }
        };

        // The panel's texts for a phase (the update's @p version, @p failure, @p stage).
        void compose(PanelContent &t, Phase phase, const char *version, const char *failure, const char *stage) {
                switch (phase) {
                        case Phase::Idle:
                                t.add("No update is waiting.", PanelText);
                                t.add("Install one from the card with the keyboard below: update check FILE, then "
                                      "update apply FILE. update status shows the last one.",
                                      PanelDim);
                                t.add("reboot starts the system again, if it is whole.", PanelDim);
                                break;
                        case Phase::Running:
                                t.addf(PanelText, "Installing BMDS %s", version);
                                t.addf(PanelDim, "%s. Don't turn the power off.", stage);
                                t.addBar();
                                break;
                        case Phase::Applied:
                                t.addf(GoodText, "BMDS %s is installed.", version);
                                t.add("Restarting...", PanelDim);
                                t.addBar();
                                break;
                        case Phase::FailedRestarting:
                                t.addf(BadText, "The update wasn't installed: %s.", failure);
                                t.add("The system is as it was. Restarting it...", PanelDim);
                                break;
                        case Phase::FailedStaying: {
                                const bool didntStart = std::strcmp(failure, Update::SystemDidntStart) == 0;
                                if (didntStart || std::strcmp(failure, Update::SystemKeptRestarting) == 0) {
                                        // No update ran: recovery was started because the system didn't, or
                                        // because it kept crashing.
                                        t.add(didntStart ? "The system didn't start." : "The system kept restarting.",
                                              BadText);
                                        t.add("Install an update from the card with the keyboard below: update "
                                              "apply FILE (update check FILE first).",
                                              PanelDim);
                                        t.add("reboot tries the system again.", PanelDim);
                                        break;
                                }
                                t.addf(BadText, "The update wasn't installed: %s.", failure);
                                t.add("The system can't start until an update is installed. Put a card with one in "
                                      "and type update apply FILE,",
                                      PanelDim);
                                t.add("or restart to try the same one again.", PanelDim);
                                break;
                        }
                }
                return;
        }

        // The panel lines @p text takes at @p columns.
        uint16_t linesOf(const PanelContent &text, uint16_t columns) {
                StringView lines[MaxWrapped];
                uint16_t   n = 0;
                for (size_t i = 0; i < text.count; ++i) {
                        const PanelContent::Item &item = text.items[i];
                        n = uint16_t(n + (item.text == nullptr ? 1
                                                               : TextWrap::wrap(StringView(item.text), columns,
                                                                                Span<StringView>(lines, MaxWrapped))));
                }
                return n;
        }

        // The most lines any phase's texts take at @p columns, with the longest values they hold.
        uint16_t mostLines(uint16_t columns) {
                static constexpr const char LongVersion[] = "0000000000000000000000000000000"; // 31: versionText's
                static constexpr const char LongWords[] = "wwwwwww wwwwwww wwwwwww wwwwwww wwwwwww wwwwwww "
                                                          "wwwwwww wwwwwww wwwwwww wwwwwww wwwwwww wwwwwww";
                static constexpr Phase Phases[] = {Phase::Idle, Phase::Running, Phase::Applied, Phase::FailedRestarting,
                                                   Phase::FailedStaying};
                static constexpr const char *Failures[] = {LongWords, Update::SystemDidntStart};
                uint16_t                     most = 0;
                for (const Phase phase : Phases) {
                        for (const char *failure : Failures) {
                                PanelContent text;
                                compose(text, phase, LongVersion, failure, LongWords);
                                const uint16_t n = linesOf(text, columns);
                                if (n > most) most = n;
                        }
                }
                return most;
        }

        struct State {
                        State() : wake(1, 0), console("screen", MemSpace::Psram) {}

                        Surface              *surface = nullptr;
                        Layout                layout;
                        Semaphore             wake;
                        ScreenConsole         console;
                        Thread                drawer;
                        std::atomic<uint32_t> dirty{Band | Panel | Terminal};
                        std::atomic<bool>     applicationCursor{false};
                        // The update, as the observer hears it.
                        std::atomic<Phase>         phase{Phase::Idle};
                        std::atomic<Update::Stage> stage{Update::Stage::Checking};
                        std::atomic<uint32_t>      permille{0};
                        char                       version[33] = {};
                        const char                *failure = nullptr; // written before `phase`
                        // The drawing task's.
                        uint8_t         *strip = nullptr;     // a 1x row of cells, internal DMA RAM
                        TextCell        *cells = nullptr;     // the terminal's, copied under its lock
                        TextCell        *lineCells = nullptr; // a line of the panel's
                        uint32_t         rowHash[MaxRows] = {};
                        Input::Sink      sink;
                        Update::Observer observer;
        };

        State *state = nullptr;

        void poke(uint32_t bits) {
                state->dirty.fetch_or(bits, std::memory_order_acq_rel);
                state->wake.release();
                return;
        }

        // The strip's pixels [from, to) of every row in @p rgb.
        void fillStrip(uint8_t *strip, uint16_t from, uint16_t to, uint32_t rgb) {
                for (uint16_t y = 0; y < StripRows; ++y) {
                        uint8_t *p = strip + size_t(y) * StripStride + size_t(from) * 3;
                        for (uint16_t x = from; x < to; ++x) {
                                *p++ = uint8_t(rgb);
                                *p++ = uint8_t(rgb >> 8);
                                *p++ = uint8_t(rgb >> 16);
                        }
                }
                return;
        }

        // @p cells at (@p x, @p y), @p width wide (the rest @p bg): a scaled row of cells, a band of
        // the strip at a time.
        void drawCellRow(GlyphRenderer &renderer, Span<const TextCell> cells, uint16_t x, uint16_t y, uint16_t width,
                         uint32_t bg) {
                const Layout &l = state->layout;
                for (uint16_t band = 0; band < l.cellHeight; band = uint16_t(band + StripRows)) {
                        size_t         used = 0;
                        const uint16_t w = renderer.drawCellsScaled(cells, Fonts::unscii16, l.factor, band, StripRows,
                                                                    state->strip, StripStride, width, used);
                        if (w < width) fillStrip(state->strip, w, width, bg);
                        (void)state->surface->blit(Rect{x, uint16_t(y + band), width, StripRows}, state->strip,
                                                   StripStride, DrawTimeoutMs);
                }
                return;
        }

        // @p text (as much as a line holds) at (@p x, @p y), @p width wide, @p fg on @p bg.
        void drawText(GlyphRenderer &renderer, uint16_t x, uint16_t y, uint16_t width, StringView text, uint32_t fg,
                      uint32_t bg) {
                size_t n = 0, at = 0;
                while (at < text.size() && n < MaxLineCells)
                        state->lineCells[n++] = TextCell{Utf8::decode(text, at), fg, bg, 0};
                drawCellRow(renderer, Span<const TextCell>(state->lineCells, n), x, y, width, bg);
                return;
        }

        void drawBand(GlyphRenderer &renderer) {
                const Layout &l = state->layout;
                (void)state->surface->fill(Rect{0, 0, Width, l.bandHeight}, BandBackground, DrawTimeoutMs);
                const SystemInfo info = System::info();
                char             line[MaxLineCells + 1];
                const int        left = std::snprintf(line, sizeof(line), "Recovery Mode");
                char             right[64];
                const int r = std::snprintf(right, sizeof(right), "BMDS %s  %s", info.buildVersion, info.boardName);
                const int        columns = l.panelColumns;
                if (left > 0 && r > 0 && left + r < columns) { // the version and board when they fit beside it
                        std::memset(line + left, ' ', size_t(columns - left - r));
                        std::memcpy(line + columns - r, right, size_t(r) + 1);
                }
                drawText(renderer, l.margin, uint16_t((l.bandHeight - l.cellHeight) / 2), l.textWidth, StringView(line),
                         BandText, BandBackground);
                (void)state->surface->fill(Rect{0, l.ruleTop, Width, l.ruleHeight}, BandBackground, DrawTimeoutMs);
                return;
        }

        void drawBar(GlyphRenderer &renderer, uint16_t y, uint32_t permille) {
                const Layout  &l = state->layout;
                const uint16_t filled = uint16_t(uint32_t(l.barWidth) * (permille > 1000 ? 1000 : permille) / 1000);
                const uint16_t barY = uint16_t(y + (l.cellHeight - l.barHeight) / 2);
                if (filled > 0)
                        (void)state->surface->fill(Rect{l.margin, barY, filled, l.barHeight}, BarFill, DrawTimeoutMs);
                if (filled < l.barWidth) {
                        (void)state->surface->fill(
                                Rect{uint16_t(l.margin + filled), barY, uint16_t(l.barWidth - filled), l.barHeight},
                                BarBackground, DrawTimeoutMs);
                }
                char percent[16];
                std::snprintf(percent, sizeof(percent), "%3u%%", static_cast<unsigned>(permille / 10));
                drawText(renderer, uint16_t(l.margin + l.barWidth + l.barGap), y, l.percentWidth, StringView(percent),
                         PanelText, PanelBackground);
                return;
        }

        // The panel's lines, each over the one before (no flicker), then the lines it no longer uses.
        void drawPanel(GlyphRenderer &renderer) {
                const Layout &l = state->layout;
                const Phase   phase = state->phase.load(std::memory_order_acquire);
                PanelContent  text;
                compose(text, phase, state->version, state->failure != nullptr ? state->failure : "",
                        Update::stageText(state->stage.load(std::memory_order_relaxed)));
                const uint32_t permille =
                        phase == Phase::Applied ? 1000 : state->permille.load(std::memory_order_relaxed);
                uint16_t line = 0;
                for (size_t i = 0; i < text.count && line < l.panelLines; ++i) {
                        const PanelContent::Item &item = text.items[i];
                        if (item.text == nullptr) {
                                drawBar(renderer, l.lineTop(line++), permille);
                                continue;
                        }
                        StringView   lines[MaxWrapped];
                        const size_t n = TextWrap::wrap(StringView(item.text), l.panelColumns,
                                                        Span<StringView>(lines, MaxWrapped));
                        for (size_t k = 0; k < n && line < l.panelLines; ++k)
                                drawText(renderer, l.margin, l.lineTop(line++), l.textWidth, lines[k], item.color,
                                         PanelBackground);
                }
                if (line < l.panelLines) {
                        const uint16_t top = l.lineTop(line);
                        (void)state->surface->fill(Rect{0, top, Width, uint16_t(l.panelTop + l.panelHeight - top)},
                                                   PanelBackground, DrawTimeoutMs);
                }
                return;
        }

        uint32_t hashCells(const TextCell *cells, size_t n) {
                uint32_t h = 2166136261u;
                for (size_t i = 0; i < n; ++i) {
                        const uint32_t words[3] = {cells[i].codepoint, cells[i].fg,
                                                   cells[i].bg ^ (uint32_t(cells[i].flags) << 24)};
                        for (uint32_t w : words) h = (h ^ w) * 16777619u;
                }
                return h;
        }

        void drawTerminal(GlyphRenderer &renderer) {
                const Layout &l = state->layout;
                // Changes from here on ask again: none is lost between the copy and this.
                state->console.drawn();
                const TerminalColors colors;
                {
                        ScreenConsole::Locked lock(state->console);
                        TerminalScreen       &screen = lock.screen();
                        state->applicationCursor.store(screen.isApplicationCursorKeys(), std::memory_order_relaxed);
                        const int cursorRow = screen.isCursorVisible() ? screen.cursorRow() : -1;
                        for (uint16_t r = 0; r < l.rows && r < screen.rows(); ++r) {
                                TextCell    *row = state->cells + size_t(r) * l.columns;
                                const size_t n = TerminalView::row(
                                        screen, r, colors, r == cursorRow ? screen.cursorColumn() : -1, row, l.columns);
                                for (size_t i = n; i < l.columns; ++i)
                                        row[i] = TextCell{' ', colors.text, colors.background, 0};
                        }
                }
                for (uint16_t r = 0; r < l.rows; ++r) {
                        const TextCell *row = state->cells + size_t(r) * l.columns;
                        const uint32_t  h = hashCells(row, l.columns);
                        if (h == state->rowHash[r]) continue;
                        state->rowHash[r] = h;
                        drawCellRow(renderer, Span<const TextCell>(row, l.columns), l.terminalX,
                                    uint16_t(l.terminalY + r * l.cellHeight), uint16_t(l.columns * l.cellWidth),
                                    colors.background);
                }
                return;
        }

        void drawMain(void *) {
                GlyphRenderer renderer(GlyphRenderer::best());
                for (;;) {
                        (void)state->wake.acquire(WaitForever);
                        const uint32_t dirty = state->dirty.exchange(0, std::memory_order_acq_rel);
                        if ((dirty & Band) != 0) drawBand(renderer);
                        if ((dirty & (Panel | Progress)) != 0) drawPanel(renderer);
                        if ((dirty & Terminal) != 0) drawTerminal(renderer);
                        // Shown: at once single-buffered; turned onto a panel, by its present.
                        if (dirty != 0) (void)state->surface->present(DrawTimeoutMs);
                }
        }

        void onKey(void *, const KeyEvent &event) {
                char         bytes[TerminalKeys::MaxBytes];
                const size_t n =
                        TerminalKeys::encode(event, state->applicationCursor.load(std::memory_order_relaxed), bytes);
                if (n > 0) (void)state->console.pushInput(ByteSpan(reinterpret_cast<const uint8_t *>(bytes), n));
                return;
        }

        void onStarted(void *, const Update::Report &report) {
                std::snprintf(state->version, sizeof(state->version), "%s", report.package.versionText);
                state->permille.store(0, std::memory_order_relaxed);
                state->phase.store(Phase::Running, std::memory_order_release);
                poke(Panel);
                return;
        }

        void onProgress(void *, Update::Stage stage, uint64_t done, uint64_t total) {
                const uint32_t      permille = total != 0 ? uint32_t(done * 1000 / total) : 0;
                const Update::Stage was = state->stage.exchange(stage, std::memory_order_relaxed);
                const uint32_t      last = state->permille.load(std::memory_order_relaxed);
                // A redraw every half percent at most: the job reports every 16 KB.
                if (was == stage && permille < last + 5 && permille != 1000) return;
                state->permille.store(permille, std::memory_order_relaxed);
                if (state->phase.load(std::memory_order_relaxed) == Phase::Running) poke(Progress);
                return;
        }

        void onFinished(void *, const Update::Report &report, const char *failure, bool restarting) {
                if (report.package.versionText[0] != '\0') {
                        std::snprintf(state->version, sizeof(state->version), "%s", report.package.versionText);
                }
                state->failure = failure;
                state->phase.store(failure == nullptr ? Phase::Applied
                                   : restarting       ? Phase::FailedRestarting
                                                      : Phase::FailedStaying,
                                   std::memory_order_release);
                poke(Panel);
                return;
        }

} // namespace

Error RecoveryScreen::init() {
        auto [display, derr] = Display::display(0);
        auto [mode, merr] = VideoModes::timing(Width, Height, 60);
        Error err = derr.isError() ? derr : merr;
        if (err.isOk()) err = display->claim("recovery");
        if (err.isOk()) err = display->start(mode, Surface::Buffering::Single, 0); // the default lane rate
        // A panel not turned to landscape (display/rotation 0 or 180 on the Tab5's portrait one)
        // hasn't the screen's size: the serial console only.
        if (err.isOk() && (display->timing().hActive != Width || display->timing().vActive != Height)) {
                display->stop();
                err = Error::NotSupported;
        }
        if (err.isError()) {
                bmdsWarn("Recovery: no screen (%s): the serial console only", err.desc());
                return Error::Ok;
        }
        // The scale Display::start() set (display/scale), at the bitmap font's whole factor.
        const uint16_t factor = uint16_t(UiScale::textWhole() > 3 ? 3 : UiScale::textWhole());
        Layout         layout = Layout::at(factor);
        layout.place(mostLines(layout.panelColumns));
        void *memory = Memory::alloc(MemSpace::Internal, sizeof(State));
        auto *strip = static_cast<uint8_t *>(Memory::alloc(MemSpace::InternalDma, StripStride * StripRows));
        auto *cells = static_cast<TextCell *>(Memory::alloc(
                MemSpace::Psram, sizeof(TextCell) * (size_t(layout.columns) * layout.rows + MaxLineCells)));
        if (memory == nullptr || strip == nullptr || cells == nullptr) {
                Memory::free(memory);
                Memory::free(strip);
                Memory::free(cells);
                display->stop();
                return Error::NoMem;
        }
        state = new (memory) State;
        state->surface = &display->surface();
        state->layout = layout;
        state->strip = strip;
        state->cells = cells;
        state->lineCells = cells + size_t(layout.columns) * layout.rows;
        for (uint32_t &h : state->rowHash) h = ~0u; // every row drawn the first time
        err = state->console.resize(layout.columns, layout.rows);
        if (err.isError()) return err;
        (void)state->surface->fill(state->surface->bounds(), TerminalBackground, DrawTimeoutMs);
        (void)state->surface->fill(Rect{0, layout.panelTop, Width, layout.panelHeight}, PanelBackground, DrawTimeoutMs);
        state->console.setChangedHook([](void *) { poke(Terminal); }, nullptr);
        state->sink.key = onKey;
        Input::setSink(&state->sink);
        state->observer.started = onStarted;
        state->observer.progress = onProgress;
        state->observer.finished = onFinished;
        Update::setObserver(&state->observer);
        Thread::Config config;
        config.name = "screen";
        config.stackBytes = 8192;
        config.stackSpace = MemSpace::Internal; // it waits on the 2D-DMA
        config.priority = 3;
        config.kernel = true;
        err = state->drawer.start(config, drawMain, nullptr);
        if (err.isOk()) poke(Band | Panel | Terminal);
        return err;
}

Console *RecoveryScreen::console() {
        return state != nullptr ? &state->console : nullptr;
}

BMDS_NAMESPACE_END
