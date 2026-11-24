# UI scale (HiDPI)

Planned 2026-11-23, from the Tab5 port (`tab5.md`, step 8b): the Tab5's 5" panel is 720×1280, about
294 pixels an inch, and shows the 1280×720 desktop pixel for pixel; a monitor shows the same desktop
at 60-90. Text in the 13-pixel UI font is about 1.1 mm tall on the Tab5, 3-5 times smaller than on
the Olimex board's monitor. The user asked for the display's density to be accounted for in drawing.

## 1. Goal

- One number, the **UI scale** (`display/scale`: 100 % and up), that every size the system draws
  goes through: fonts, window frames, menus, the panel, widgets, icons, the pointer, the terminal.
- Its default chosen from the display's density and kind (`auto`): about 175 % on the Tab5, 100 % on
  a monitor at 720p, so the Olimex board looks exactly as it does today.
- Drawn sharp at the scale, never a smaller picture blown up (the PPA could double a 640×360
  desktop as it turns it, but its scaler interpolates: blurred text; and every program would see a
  640×360 screen).
- Programs keep working unchanged (Prime Directive 1): what they were promised in pixels stays
  true for them (§6); programs that know about the scale can draw sharp at it.
- Changed live, as fonts are today (`GuiStyle::follow()`, `Widget::restyle()`).
- The touch work (`tab5.md` step 9, tablet mode `devplan/tablet.md`) builds on it: hit targets
  sized for a finger are the scale plus tablet mode's own margins, not a second mechanism.

Not a goal: per-window or per-monitor scales (one display), fractional font hinting tricks, or
scaling programs' own surfaces (full-screen and windowed surfaces keep their own pixel scaling,
`BMDS_SURFACE_WHOLE`).

## 2. What sizes things today (survey, 2026-11-23)

Almost every size is a fixed pixel constant; a few follow the font's ink box; nothing knows DPI.

| Where | What | How sized |
|---|---|---|
| `bmds_ui` `windowstack.h` `WindowFrame` | border 4, title 20, buttons 16, gaps 4, outline 4 | constants, used in 18 files |
| `bmds_ui` `windowmanager.cpp` | pointer pictures (arrow 12×19, beams, drag shapes 21×21, hourglass 24×27) | ASCII art, fixed |
| `bmds_ui` `menulayout.h` | item 20 (min), pad 4, separator 8, icon 16, gaps | constants; item height max(ink + 4, 20) |
| `bmds_ui` `switcherlayout.h` | icon 32, title 24 | constants |
| `bmds_panel` `panelapp.cpp` | panel height | from the UI font's button height + 2×3 |
| `bmds_gui` `widget.h` `GuiStyle` | button pad 8, min height 22, icon 16, text column 4 | constants; heights from the font's ink box |
| `bmds_gui` widgets | scroll bar 16, check box 13, slider 22, arrows 16, dialog margin 12, form gap 8, icon cells 80×76, tray cell 20 | constants |
| `bmds_fonts` | `font/ui` etc.: "IBM Plex Sans 13" | pixels (no points, no DPI) |
| bitmap fonts | unscii-16 only; whole multiples (32, 48), never smoothed | |
| `bmds_terminal`, `TerminalWidget`, TextEdit, CodeEdit | the 8×16 unscii cell | fixed; `font/terminal` isn't read |
| icons | 16 and 32 only (`tools/render-icons` from 48-grid SVGs), `IconTheme::find(side)` exact | fixed |

The toolkit runs in the OS (`guiprograms.md` P1): a program sends a description and the system
lays it out, so most of the scale needs no program's help.

Two existing rules constrain it: drawing into PSRAM is on **4-pixel columns** (`Surface::Align`,
`GuiStyle::Column`: x and widths of copies), and **bitmap fonts only multiply whole**.

## 3. The scale

- `display/scale`: `auto` (default) or a percentage from 100 to 300 in steps of 25. Whole-number
  steps (100, 200, 300) are exact everywhere; 125-175 and 250 are allowed, rounded per size (§3.2).
- **Density:** a display's physical size: a panel's from its model (`DsiPanelModel` gains its active
  area in mm; the Tab5's: 5" at 16:9, about 62 × 111 mm, to be confirmed from the panels' data), a monitor's from its EDID (`widthCm`,
  `heightCm`; 0: unknown, 100 %). `Display::ppi()`; `display` shows it.
- **`auto`:** a panel held in the hand is seen from ~35 cm, a monitor from ~60: the reference
  density is 160 PPI for a panel, 96 for a monitor (Android's and the desktop's). Scale = PPI /
  reference, rounded to the nearest step, at least 100 %. The Tab5: 294 / 160 = 1.84 → 175 %; a
  24" 1080p monitor showing 720p: 61 / 96 → 100 %. Checked by eye on the Tab5 and kept (§8:
  150 % gives a roomier 853×480 desktop, 200 % the sharpest whole-number one, 640×360).
- **`Ui::scale()`** (bmds_ui, or bmds_gui if lower) returns it as a fixed-point value (percent), with
  watchers (as `GuiStyle::follow()`): every user re-lays out when it changes.

### 3.1 Logical and device pixels

The desktop surface stays the display's own pixels (1280×720 on both boards). Every size in the
system's code is written in **logical pixels** (today's numbers: the look at 100 %) and turned into
device pixels by `Ui::px(n)` (n × scale, rounded) where it is used. The work is mostly mechanical:
each constant in §2 becomes `px(Constant)` (or a member computed at restyle time when it is used in
hot loops), and `WindowFrame`'s constants become functions.

### 3.2 Rounding

- Sizes that must sit on the 4-pixel columns (x and widths of things blitted: text strips, icon
  columns, `GuiStyle::Column`) round to a multiple of 4 (`Ui::pxColumn(n)`).
- Line widths (borders, outlines, focus rings) round down to whole pixels, at least 1.
- Bitmap pictures (the pointer, the title bar's 16-pixel glyphs, `icons16`) multiply by the nearest
  whole factor not above the scale (175 % draws them ×1; 200-275 % ×2; 300 % ×3); vector sources
  (icons' SVGs, TrueType fonts) are drawn at the exact size.

## 4. Fonts

- Font settings keep their pixel sizes as logical ones (`font/ui` "IBM Plex Sans 13"): opened at
  px(13) device pixels. TrueType is exact at any size; no setting changes meaning at 100 %.
- Bitmap fonts at the whole multiple nearest the scale (unscii 16 → 32 at 200 %; at 175 %, 32 too:
  a terminal font a little big beats one too small; settable).
- **The terminal reads `font/terminal`** (today it is fixed unscii-16 in `terminalapp.cpp` and
  `terminalwidget.cpp`) and sizes its cell from the font's advance and line height; TextEdit and
  CodeEdit likewise. At 200 % the 1280×720 desktop holds an 80×22 terminal.
- fonts.md's open question (the title bar's height from its font, §6i) is answered by this: the
  bar is px(20) or the title font's height + px(4), whichever is more.

## 5. The system's drawing

1. **Window manager:** `WindowFrame` sizes through the scale; menus, the switcher, the outline,
   resize handles, snap zones; the pointer pictures ×whole factor (and its hot spot); the desktop's
   icon grid cells. Windows already open are resized by the factor when the scale changes (their
   client areas in logical pixels stay the same).
2. **Panel:** already from the font; its margins and tray cells through the scale.
3. **Toolkit (`bmds_gui`):** `GuiStyle`'s constants, and every widget's own (§2's list) through
   it; `restyle()` already re-lays out on font changes, the scale joins that.
4. **Icons:** `tools/render-icons` also renders 24, 48 and 64 (the SVGs are on a 48 grid: 24 and
   48 are crisp); `IconTheme::find(side)` takes the nearest size at or above and draws it as is,
   or exactly at the side asked when one exists. Icon sides asked for are px(16) and px(32). The
   ROM's icon pack grows: measured before it lands (the icons in use only, not the whole set, if
   it is too big).
5. **Built-in apps** (terminal, files, settings, sysmon, editor, panel): no special cases; they use
   the toolkit (`builtin-apps-not-special`) and their own constants go through `px()`.
6. **Recovery's screen** (`recovery/main/recoveryscreen.cpp`, its own drawing: the band, the
   panel's text, the progress bar, an 8×16-cell terminal over 1280×720): the same scale (it reads
   `display/scale` as the main firmware does, `auto` from the panel), its cells at the bitmap
   font's whole factor. Seen on the Tab5 (the user, 2026-11-23): right, but the text too small.
7. **Text wraps wherever a scale shortens the line** (the user, 2026-11-23: "make sure text wrap
   is going to work"): at 200 % the 1280-pixel desktop holds 80 columns of the terminal font, at
   175 % ~91, recovery's panel half its 1280/8. So every place that lays text into a width checks
   that it wraps (word-wise, a long word broken) rather than clips: recovery's panel and messages,
   dialogs and message boxes, notifications, labels with a width, tooltips, the panel's buttons
   (elided with … where wrapping can't fit), the desktop icons' two-line names, menus (elided).
   Step 6 lists each and checks it at the Tab5's scale.

## 6. Programs (the ABI)

What programs were promised stays true; the scale is something they can ask about and opt into.

- **Appended:** `bmds_gui_display(gui, "scale", ...)` (gui-protocol.md: display values "are appended
  by name"): the scale in percent. The font calls (`font_open`, `font_info`) keep device pixels.
- **GUI programs (the toolkit's widgets):** their windows are laid out by the system, so their
  widgets scale with no change. The open question is the **numbers they pass**: `Window.width`/
  `height`/`minWidth`/`minHeight`, `margin`, `spacing`, `Canvas.preferredWidth`/`Height`, and
  `Widget.geometry`/`screen`/`workArea` read back. Proposed: for a program that hasn't said it knows
  the scale, these are **logical pixels** (multiplied going in, divided coming out), and a Canvas is
  painted at its logical size and doubled (×whole factor) onto the screen; a program that declares
  itself scale-aware (a flag appended to its window or connection) gets device pixels and draws its
  canvases sharp. At 100 % both are today's behaviour exactly. **This is a decision for the user**
  (§8): logical pixels by default changes what a number means only at a scale nobody has used yet,
  but it is a meaning, and ABI.md freezes meanings.
- **Surfaces (`bmds_surface_*`, games, full screens):** unchanged: device pixels, their own
  whole-multiple window scale (`BMDS_SURFACE_WHOLE`), the 1280×720 limit. Their window's default
  scale is at least the UI scale's whole factor, so a 320×200 game isn't postage-stamp sized.
- **Tray icons** (`BMDS_TRAY_ICON_SIDE` 16, ARGB): drawn ×whole factor.
- `docs/ABI.md` and the SDK docs say all this; ABI lock tests for the appended names.

**As built (2026-11-24, step 5):**

- **One table, one place.** The service keeps which values of which entries are pixels (`guipixels`:
  class, entry, the values or arguments that are lengths or points; a `Rect` whole), and converts
  where requests and events pass: `Create`/`Set` (in: `px()`), `Get` and method results (out:
  device ÷ scale, rounded), method arguments (in), events (out). Each class's code sees device
  pixels only; the toolkit's own logical lengths (`GuiLength`) are handed `GuiLength::pixels()`.
  `Window.placement`'s text (`X Y W H`) is converted in its own code. `ScreenShare`'s injected
  pointer stays the screen's (device) pixels: it is the screen's.
- **Whose numbers:** an object's window's (`GuiObject::owner`). **`Window.devicePixels`** (Bool,
  appended), set before `show`, makes that window's numbers, and its widgets', device pixels.
  Objects outside a window (`Shell`) are logical, as Hello's `screen` and `workArea` are; a program
  that wants device pixels there scales by **`scale`**, the display value appended to Hello.
- **A canvas** of a logical window is a picture at its logical size (`width`, `height`, PutPixels
  and its surface's, the mouse's points), shown stretched to its device size by the PPA (scale16 =
  percent × 16 / 100: every 25 % step is a whole number of 16ths, 175 % is 28) into a device-sized
  copy the 2D-DMA paints; at 100 % no copy and no PPA job. A `devicePixels` window's canvas is
  device pixels, drawn as before: sharp.
- **Program images** (`Image`: icons, `iconImage`) are drawn at the icon side asked (`PxIcon`), a
  smaller picture enlarged by a whole factor (nearest), as the tray's 16 × 16 pictures are.

## 7. Steps

1. **Density and the setting:** the panels' sizes, EDID's, `Display::ppi()`, `display/scale`
   with `auto`, `Ui::scale()`/`px()`/`pxColumn()` and their watchers; `display` shows PPI and scale.
2. **Fonts and the terminal:** fonts at px(size); bitmap fonts by whole factor; the terminal, TextEdit
   and CodeEdit from `font/terminal`.
3. **Window manager and panel:** `WindowFrame` and the rest of §5.1-2; the pointer; live changes.
4. **Toolkit:** `GuiStyle` and every widget; icons at 24/48/64 (ROM measured).
5. **Programs:** the ABI additions and the decided meaning of program numbers (§6); SDK example;
   lock tests.
6. **Checks:** text wraps (or elides) everywhere §5.7 lists, at 175 % and 200 %; recovery's screen
   at the Tab5's scale. At 100 % the Olimex board's desktop is **pixel-identical** to before (screenshots of a
   fixed set of windows compared byte for byte); on the Tab5, `auto` and its neighbours by eye, with
   the built-in apps' windows fitting the smaller logical desktop (window defaults and minimum sizes
   checked against 731×411 at 175 %, 640×360 at 200 %).

## 8. Decisions for the user

1. **Program numbers (§6):** logical pixels for programs that don't declare scale awareness (the
   proposal), or device pixels always (programs on a scaled display look small until they adapt)?
2. **Fractional steps:** allow 125-175 % (rounded per size; small unevenness in spacing), or whole
   steps only (100, 200, 300: exact, but the Tab5 then chooses between tiny and 640×360)?
3. **The Tab5's default:** 175 % by the formula, or decided by eye between 150, 175 and 200 once step 3
   runs.

**Decided (the user, 2026-11-23):** 1. logical pixels for programs that don't declare scale
awareness (the proposal; an opt-in flag for device pixels); 2. fractional steps allowed (100-300 %
by 25); 3. the Tab5's default by eye among 150, 175 and 200 once step 3 runs (175 % until then).
On 2026-11-24, having seen it: **175 %**, what `auto` gives the Tab5 (the formula stands; the host
test `automatic(294, true) == 175` holds it).

## 9. Status

- [x] 1. Density and the setting. (2026-11-23: `UiScale` in bmds_core (host-tested: `px`,
  `pxColumn`, `whole`, `textWhole`, `iconSide`, `automatic`, listeners), each display's density
  (the panel model's millimetres, a monitor's EDID), `display/scale`, `display`'s `Scale:` line;
  the Tab5 175 % (293 PPI), the Olimex 100 % (54).)
- [x] 2. Fonts and the terminal. (Font roles at the scale: TrueType by `px`, bitmap families by
  `textWhole` (nearest, ties down); re-applied as it changes. `Painter::cells()` and
  `GlyphRenderer::drawCellsScaled()` draw bitmap glyphs at a whole factor in 16-row bands (the
  painter's strip). The terminal app and widget at the factor, a new terminal capped to the work
  area. `font/terminal` (any font for the terminal) left for later.)
- [~] 3. Window manager and panel. (`WindowFrame`'s sizes at the scale (`applyScale`), windows
  re-framed around their client areas as it changes; the title-bar glyphs, the pointer (×
  `textWhole`, save-under sized for 3×), bevel rings `textWhole` thick, menus, the switcher.
  `Settings → Display`: Size (the scale), Panel (rotation, brightness). 2026-11-24: the panel
  grows and shrinks with a live change (`GuiWindow::setReserve`, `WindowManager::setReserve`).)
- [~] 4. Toolkit and icons. (Layout constants as `UiScale::Px`/`PxColumn`/`PxText`/`PxIcon`, which
  read at the scale where used (about 100 of them); arrows, ticks and tree boxes in units of
  `textWhole`. Icons rendered at 16, 24, 32 and 48 (the pack 0.9 → 2.9 MB, the ROM 7.1 of 10 MB);
  sides through `PxIcon` (175 %: 32 and 48), the theme falling back to the nearest it has.
  Every widget's paint, layout and hit-testing gone through (2026-11-24): offsets, lines, focus
  rings, tabs, tooltips, sliders, scroll bars, headers kept off the bevels, a single-column list
  filling its width; sizes programs and dialogs pass are logical (`GuiLength`). The panel's tray
  pictures, notifications, volume popup and wallpaper pattern, Settings' swatches and previews,
  folder windows, the monitor, patch bay, viewer, player and editor too. The Olimex at 100 %
  checked pixel-identical (a screenshot before and after). Left: the user's look on the Tab5.)
- [x] 5. Programs. (2026-11-24, §6 "As built": a program's numbers logical through one table
  (`GuiPixels`), `Window.devicePixels`, Hello's `scale`; a logical canvas stretched by the PPA;
  program images enlarged to the icon size. The SDK's gallery at 175 % on the Olimex laid out as
  at 100 %, its canvas drawn under the pointer. The gui and AngelScript locks appended.)
- [x] 6. Checks on both boards. (2026-11-24, by screenshots of the Olimex at 175 %: the panel and
  tray, the Apps menu, a long notification (title two lines, body wrapped in its font, "…" when
  cut; it wrapped short and lost its title's end before), the gallery and its message box, a tray
  tooltip (tooltips now wrap in their font at 400 logical pixels), a folder's icon names (two
  lines, "…"). Recovery's screen at the text factor, its panel's texts wrapped (`TextWrap`, now
  bmds_core's), seen right on the Tab5 by the user. A live change: windows kept below a grown
  panel, the panel's and folder windows' icons found again at the new sizes; the file icons
  were asked for at 16 or 32 whatever the view wanted (now its size). Known: other applications'
  icons follow a live change when they are opened again; a window asked 440 wide reads back 441
  (the window manager's 4-pixel columns).)
