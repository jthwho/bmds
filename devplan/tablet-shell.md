# Tablet Shell

A tablet layout for the desktop's shell: the window manager, the panel and the toolkit, so that
applications (the built-in ones and those installed on the card) work well with only fingers on a
small screen. It follows `devplan/tablet.md` (touch inside the system, touch mode, rotation, the
on-screen keyboard, touch for programs) and comes before its phases 6-7 (gestures, selection by
touch), some of which it uses. Planned 2026-11-29 with the user (§3).

## 1. Where it stands (surveyed 2026-11-29, the Tab5 at 175 % with touch mode on)

- **The shell's chrome takes a fifth of a landscape screen.** The panel is 80 px tall and a title
  bar 63 px: 143 of 720 px (20 %) before an application draws, 11 % of a portrait screen. Touch
  mode's sizes (`devplan/tablet.md` §4, phase 2) are both what is drawn and what is hit, so they
  overshoot the ~50-60 px a fingertip needs (7-9 mm at the Tab5's ~210 PPI). Applications whose
  own widgets grew with touch mode are squeezed into what is left.
- **Window frames do little on a tablet:** windows are moved and resized by fingers rarely; the
  title, the frame buttons and the borders cost the space above and switching is by the panel's
  window list, whose buttons are narrow at a finger's size.
- **The launcher's category submenus have no icons.** `PanelApp::buildMenu`
  (`components/bmds_panel/src/panelapp.cpp`) adds them with `addSubmenu(category, *sub)` and no
  icon; they never had one. Up to `panel/launcher/submenus` (12) entries the launcher is a flat
  list with each entry's icon, so the card's applications, taking it past 12, made the icons seem
  to go.
- **Settings doesn't fit a portrait screen.** Its sidebar is a fixed `SidebarWidth` of 224 logical
  pixels (392 px at 175 %) in a `Splitter`, leaving ~330 px of a 720 px screen for pages of label
  and field rows. Nothing in the toolkit changes a layout when it has no room.
- **Scrolling by a finger isn't smooth.** It coasts (`GuiWindow::mouse` and `flickTick`), but:
  - every step repaints the whole viewport (`ScrollArea::scrollTo` invalidates all of it), which
    on the Tab5 is then composed and turned by the PPA: a scroll costs a window's redraw;
  - the coasting moves by its speed × 16 ms at each tick of a 16 ms repeating timer, so when a
    step takes longer the ticks come late and it slows and stutters instead of keeping its speed
    in real time;
  - measured in step 2 (§4.7): the worst of it is the form pages' `ScrollView`, which scrolls
    by whole rows.
- **What is known of attached devices:** `Input::keyboards()` with listeners (USB keyboards and
  the Tab5 Keyboard; not a remote one); mice only as `UsbHost`'s statistics (`mice`), with no
  count or listener in `Input`.

## 2. The shape of it

- **One panel application with two layouts,** not a second application: about 9,400 lines of
  the panel are the launcher's entries, the tray and its icons, notifications, network, battery,
  volume, screen sharing, the desktop and folders, and they are the same on a tablet. Only the
  outer layout differs (§4.3). The panel stays an ordinary application on the public GUI API
  (no OS code knows it).
- **Tablet mode is the window manager's layout policy, apart from touch mode.** Touch mode
  (sizes for fingers) changes at a finger's touch or a mouse's move; swapping the whole shell's
  layout at each would jar. Tablet mode changes only as devices are attached or detached, or by
  its setting.
- **The toolkit's changes reach the GUI protocol's programs without their changing,** since their
  widgets are the toolkit's: scrolling, overlay scroll indicators, hit areas, layouts that adapt
  to their width.

## 3. Decisions (the user, 2026-11-29)

- **Tablet mode is a setting, `auto`, `on` or `off`;** `auto` follows the keyboards and mice
  attached (§4.1).
- **The overview shows icons and titles,** not thumbnails of the windows.
- **Dialogs are frameless in tablet mode** (§4.2).
- **The status bar pulls down,** as Android's does: a thin bar with the time and the tray's icons,
  and dragged down, a shade with larger controls to use (§4.4).
- **One panel with a tablet layout** (§2), and this document before building.

## 4. Design

### 4.1 Tablet mode

- **`wm/tablet-mode`** (`auto`, `on`, `off`; default `auto`), beside `wm/input-method`, on the
  Settings app's Display page ("Tablet layout"), applied live.
- **`auto`:** tablet mode where the board has a touch screen and not both a keyboard and a mouse
  are attached. So the Tab5 alone, or with only the Tab5 Keyboard, is a tablet; with a USB mouse
  and a keyboard it is a desktop; a board without a touch screen (the Olimex, bmds0) never is.
  A change waits until the devices have been steady for a second (a mouse's plug bouncing, a hub
  enumerating). Remote input (`ScreenShare`) doesn't count.
- **`Input::mice()`** and its listener, as `Input::keyboards()` has, counted by the USB host's HID
  driver.
- **`WindowManager::tablet()`** and a listener (the window list's watchers told, as for a new
  screen), which the panel and the toolkit follow. Touch mode stays as it is; tablet mode turns
  it on as it starts (a mouse's move may still turn it off).

### 4.2 The window manager in tablet mode

- **Top-level windows fill the work area, frameless,** as they open and as tablet mode starts.
  Their own placement (normal rectangle, maximized) is kept and given back as tablet mode ends,
  as the turns at run time already fit windows to a new screen (`devplan/tablet.md`, phase 3).
  A window with a minimum size larger than the work area is shown at the work area's size
  anyway (cut, as a large window always was), to be measured with the applications we have.
- **Dialogs are sheets:** frameless, centred, their size their own (within the work area), a
  border to set them apart and the screen behind them dimmed. The toolkit's dialogs show their
  title as a heading row in the sheet (no title bar to show it). They are closed by their
  buttons or Esc, never by a tap outside (that would lose what was typed). Which windows are
  dialogs (an owner, a fixed size, frame flags without maximize): settled in step 4 against the
  windows we have.
- **Full screen is as before:** a program's full screen (`holdLandscape()` included) covers the
  status bar too.
- **No moving or resizing by fingers** in tablet mode; the window menu (Restore, Minimize, Close)
  stays reachable from the overview.

### 4.3 The panel in tablet mode

- **A status bar at the top,** 28 logical pixels (49 px at 175 %; touch mode doesn't grow it,
  its hit areas reach past what is drawn, §4.6): at the left the launcher's button and the
  overview's, then the focused window's title; at the right the tray's icons and the clock.
  The work area is the screen less this bar: 7 % of a landscape screen, 4 % of a portrait one.
- **Home is the launcher:** the desktop window shows the applications as a grid of large icons
  with their names, in sections by category (the launcher's categories, each with its icon,
  §5 step 1), a tap starting one. Its button and an empty overview bring it to the front.
  The desktop's files and folders stay the folder windows'.
- **The window list** isn't in the bar: the overview (§4.5) is how windows are switched.

### 4.4 The pull-down shade

- **Pulled from the bar:** a finger going down on the status bar and dragging down pulls the
  shade after it (the bar is the panel's own window, so its touch widget takes the drag: no edge
  gesture needed); let go past a third of the way, it opens the rest of the way, else it goes
  back. A tap on the bar's empty part opens it too; dragged up, tapped outside or Esc, it closes.
  Taps on the bar's buttons and icons are still theirs.
- **What it holds,** top to bottom:
  - the date and the time, the battery's charge and state;
  - **tiles,** finger-sized toggles with a label and their state: Wi-Fi (a long press: the
    network's menu), auto-rotate, the on-screen keyboard, tablet mode, screenshot, Do Not Disturb
    where notifications have it;
  - **sliders:** brightness and volume;
  - **notifications,** newest first, each dismissed by a swipe or its ×, Clear All;
  - the tray icons of programs (the tray protocol's), as rows: a tap is their click, a long press
    their menu;
  - Settings and Shut Down.
- **Tiles come from the tray's icons** where a built-in one has a toggle (`TrayIcon` grows an
  optional tile: a label, a state, the toggle), so one piece of code serves the desktop's tray
  and the shade. Programs' tray icons get no tile (no ABI now; later, appended, if wanted).
- **Its window** covers the screen over the applications (the work area doesn't change), made
  as it is first pulled and kept in PSRAM while tablet mode lasts; its cost measured in step 6.

### 4.5 The overview

- **A full-screen list of the windows,** each a finger-sized row (or a grid where wide): its large
  icon (Alt+Tab's, `largeIcon`) and title, and a × that asks it to close (`CloseRequest`, as the
  frame's close box). A tap brings it to the front; a swipe sideways closes it. No thumbnails.
- **The window manager's switcher** (`SwitcherLayout`, Alt+Tab's) at a finger's size, so Alt+Tab
  and the overview are one thing; opened by the status bar's button and Alt+Tab alike, and
  later by a swipe up from the bottom edge (`devplan/tablet.md` phase 6).
- **Closing is the overview's (the user, 2026-11-29):** in tablet mode a filled window has no frame,
  so no close box; the overview is where an application is closed, by its × or a swipe. The close
  asks, as the frame's close box does (`CloseRequest`): an application with unsaved work can say
  so (its own dialog, a sheet), and the row stays until the window is gone. With a mouse or a
  keyboard: Alt+Tab's switcher closes the selected window with Delete as well.

### 4.6 The toolkit

1. **Hit areas apart from drawn sizes:** in touch mode a widget's target reaches past what it
   draws, to the touch size, where its neighbours leave room (the nearest target wins). Then
   touch mode's drawn sizes can come back down towards the desktop's, measured on the Tab5:
   the largest win of space across every application.
   Built (2026-11-30, step 9): targets 40 logical px, buttons and fields drawn 30.
2. **Overlay scroll indicators in touch mode:** thin bars over the content while it scrolls, and a
   short while after, instead of 44 px scroll bars; dragging one still moves the view. The finger
   drags the content itself. Built (2026-11-29): in touch mode a `ScrollArea` shows no bars (its
   viewport all of it); a scroll shows a thumb 4 logical pixels thick, 2 in from the viewport's
   right (bottom: across) edge, at least 24 long, in the face's dark colour, for `IndicatorMs`
   (800 ms) after the last scroll. It is drawn over the children (`Widget::paintOverChildren()`,
   new), and its strip is redrawn at each scroll, not moved with the pixels. A finger's drag
   starting within 28 logical pixels of the edge and 12 of the shown thumb takes the thumb
   (`Widget::touchDragStarted()`, `Moved()`, `Ended()`, new; asked by `GuiWindow` before a finger
   scrolls), which then moves the view as a bar's thumb does. A mouse's move (touch mode off)
   brings the bars back.
   **Not over a backdrop:** a scroll area whose content scrolls over something that doesn't (the
   desktop's icons over its wallpaper) can't move its pixels: the wallpaper would move with them
   and tear against what is drawn after. `ScrollArea::scrollsPixels()` (true by default; the icon
   view's false while it has a backdrop) redraws its viewport instead (2026-11-29).
3. **Scrolling by moving pixels:** the viewport's pixels moved in the window's buffer and only the
   uncovered strip painted, where nothing else in the viewport changed; the window manager told
   the damage as usual. Built (2026-11-29): `ScrollArea::scrollTo()` asks its window to move its
   viewport's pixels at the next round (`GuiWindow::scheduleScroll()`, four areas a round, more:
   the viewport redrawn) and a window manager's update for it (`WindowManager::update()`, which
   takes no lock, asked with the application's held so no redraw comes between); the redraw moves
   them (`Painter::scroll()`, the 2D-DMA) and paints the tree only over what that uncovered and
   the damage. A round decided before the scroll was asked (`Painter::isUpdate()` false) draws as
   usual and the scroll waits; what it drew is repainted after the move, where it was and where
   the move took it. A page dragged down and back by 300 px is the same picture to the pixel.
   **The turn:** the moved pixels are changed pixels, so the turn still copied the viewport, at
   the PPA's 14.8 Mpixel/s even upright (the Tab5 in portrait: 435 k pixels, ~23 ms). An upright
   surface's changes now go into its RGB565 scan by the 2D-DMA, narrowing as it copies
   (`BlitChain::Conversion::Rgb888ToRgb565`): ~8.5 ms; turned, the PPA as before. `display
   compare` checks every pixel shown against the picture drawn: 0 differ upright and at 270°.
4. **Coasting in real time:** each step's distance from the time since the last one (not 16 ms),
   so a slow frame doesn't slow the coast. Built, and tuned (2026-11-29, the user: a fast flick
   coasted too little): the speed at the lift is the finger's travel over its last 100 ms (it was
   a running average of every move, which a finger slowing as it lifts, and moves merged while
   the application painted, pulled down), and it slows with a 400 ms time constant (it lost 5 %
   each 16 ms: a 312 ms one) as phones' lists do; a 2.4 px/ms flick coasts ~2 s.
5. **Layouts that adapt to their width:**
   - a **master-detail view:** a list and a page side by side where both fit, else the list
     alone, a tap showing the page with a Back row at its top; Settings first, then the folder
     windows and any sidebar;
   - **`FormLayout`** putting each label above its field when the two don't fit side by side.
6. **`ScrollView` by pixels** (§4.7): its rows placed at the pixel the finger puts them, one
   partly above the viewport included, and moved without being laid out again.

### 4.7 Scrolling as measured (step 2, 2026-11-29)

Measured on the Tab5 in portrait, touch mode on, Settings maximized, with `win swipe` (a finger's
drag as `PanelTouch` makes it, a move every 10 ms; it lists each frame with `frames`) and the new
`touch0.*` counters:

| What scrolled | Frames a second, dragging | Coasting | A round's drawing | Turned a present |
|---|---|---|---|---|
| All Settings' key list (`DetailsView`, ~340×160) | 50-57 | 50-56, ~0.9 s | ~5 ms | 68 k px, ~4 ms |
| The Display page (`ScrollView`, ~380×1000) | none until lifted | 14-16 | 29-38 ms | 454 k px, ~24 ms |
| The same, by pixels (widget-coordinates.md) | ~17 | ~17 | ~33 ms | 435 k px, ~23 ms |
| The same, pixels moved, 2D-DMA turn (below) | 30-39 | ~30, ~2 s | ~15 ms | 435 k px, ~8.5 ms |

- **Views that scroll by pixels are smooth** where their viewport is small: paint and turn take
  ~9 ms a frame, under the scan's 15.6.
- **`ScrollView` scrolls by rows, and that is the "weird" scrolling.** Every `scrollTo` ends in
  `scrolled()`, which snaps to a row, at least one row the way it moved: each 13 px move of a
  finger jumps a whole form row (a label, its field and its wrapped help: often 200 px and
  more), so a flick reaches the page's end at once. Rows snap because a widget's rectangle can't
  start above the window (`Rect` is unsigned, as the painter's origin), so a row partly above the
  viewport has nowhere to be.
- **And it stalls the drag:** each snap places every row again (`place()`, `setGeometry` on each,
  their help text wrapped again), which keeps the application's task busy for the whole drag;
  every redraw the window manager asks for meanwhile finds the application's lock taken and is
  put off (`Painter::defer()`): `win swipe frames` showed frames 1-12 of a 300 ms flick each with
  one redraw deferred and nothing turned, then the page drawn whole after the lift.
- **A large viewport costs ~60 ms a frame** even when it is drawn: the page's paint (~31-38 ms)
  then its turn by the PPA (~24 ms for 454 k pixels, the presenter waiting). Moving the pixels
  (§4.6 item 3) takes the paint down to the uncovered strip; the turn of the viewport stays (the
  scan's buffer is turned from the drawn one), so a full-height viewport is held near 30 frames
  a second by the PPA alone until the surface is drawn turned (devplan/tab5.md step 17).
- **The drag's start:** the press goes where the finger went down and the first move where it
  is, past the 8-logical-pixel slop: the content catches up with the finger then, as it should.
- **Coasting** now covers the real time since its last step (built: `GuiWindow::flickTick`);
  with the list's fast frames it coasts as before (~0.9 s, 53-55 frames a second).

**Fixing `ScrollView` (decided 2026-11-29, the user: the first, "do it right"; planned in
`devplan/widget-coordinates.md`):** smooth scrolling needs rows that start above the viewport.
Either
1. **widgets placed relative to their parent** (as Qt's): a scroll area's children in its
   content's coordinates, its painter and hit tests offset by the scroll; every use of a
   widget's `geometry()` as window coordinates (popups, tooltips, the input method's field,
   invalidation) goes through a mapping. The general fix, and the larger: the toolkit's widgets
   all hold window coordinates today;
2. **a signed offset for a scroll area's children only:** `ScrollView` keeps its rows' tops in
   content coordinates and gives the painter and `widgetAt()` an offset while it paints and hit
   tests its children, their `geometry()` staying window coordinates for the rows wholly shown
   (a row partly above the top is the only one drawn offset). Smaller, specific to scroll areas;
3. or keep snapping to rows, but animate between them (a row's height in ~150 ms) and only once
   a finger has moved a row's worth: cheaper still, but a finger isn't followed.

## 5. Steps and status

- [x] 1. The launcher's category submenus with icons (the theme's freedesktop.org names:
  `applications-system`, `preferences-desktop`, `applications-utilities`,
  `applications-development`, `applications-internet`, `applications-office`,
  `applications-education`, `applications-science`, `applications-graphics`,
  `applications-multimedia`, `applications-games`, `applications-other`). (2026-11-29: looked up
  by name, as Shut Down's, so another theme's serve too; the bmds theme lacked education and
  science: appended, flat-color's `graduation_cap` and `biotech` (a DNA strand). Host tests pass;
  seen on the Tab5: System, Utility, Office, Graphics, AudioVideo and Game, each with its icon.)
- [x] 2. Scrolling: measure a step (paint, compose, turn, present) and a coast's frame rate on the
  Tab5; coasting in real time (§4.6 item 4); `ScrollView` by pixels (item 6, its design to
  decide, §4.7); moving pixels (item 3); overlay indicators (item 2). (2026-11-29: measured,
  §4.7; `win swipe` and `touch0.reads`, `.reports`, `.read_us`; coasting in real time;
  `ScrollView` by pixels through `devplan/widget-coordinates.md`: Settings' pages follow a
  finger, ~17 frames a second, the page's paint and turn each frame. The content lagged the
  finger: the application's queue merged a finger's moves by keeping the last one's motion only,
  so moves made while it painted were lost; merged moves now add their motion, and a finger's
  scroll follows its place, not the sum of its motions: a 300 px drag moves the page 300 px.
  Pixels moved and the 2D-DMA's upright copy: 30-39 frames a second; coasting like phones'.
  Overlay indicators: §4.6 item 2. Checked on the Tab5: Settings' pages full width in touch mode,
  the thumb shown while scrolling and gone after, dragged to move the page; `display compare` 0
  differ; the bars back with a mouse.)
- [x] 3. Tablet mode's state: `Input::mice()`, `wm/tablet-mode` with `auto` (§4.1), the setting in
  Settings, `WindowManager::tablet()` and its listener; `win` showing it. (2026-11-29: `Input`
  counts mice (the USB host's) and touch screens (`PanelTouch`, once its controller answers) and
  tells a devices listener of any keyboard, mouse or touch screen; `wm/tablet-mode` followed by
  `WmConfig`; `WindowManager::setTabletMode()`, `isTablet()`: decided at the start and when set,
  and under `auto` once the devices have been steady for 1 s (the loop woken then); going on
  turns touch mode on; the window list's watchers told. Settings' Display page "Tablet layout";
  `win tablet` shows it and the devices. Checked on the Tab5: `auto` on (a touch screen, no
  keyboard or mouse), off and on by the setting, back to `auto`. Not checked: a USB keyboard and
  mouse attached (`auto` off), the Tab5 Keyboard alone (on), bmds0 (no touch screen: off).)
- [x] 4. The window manager in tablet mode (§4.2): filling the work area frameless, placements
  given back, dialogs as sheets. (2026-11-29: by a window's own decorations, so programs need no
  change: an application's window that can be maximized fills the work area, frameless and
  maximized (it follows the work area as maximized windows do); one with a title bar and no
  maximize (the toolkit's dialogs and message boxes, a program's dialog) is a sheet: its client
  area kept, a border, centred in the work area; the rest as they are. Each keeps what it had
  (decorations, place, maximized, where a restore goes) and gets it back when tablet mode ends;
  windows opened meanwhile take the layout at once; a restore leaves a filled window filled; a
  program's `setDecorations()` changes what it gets back. Every window is told (its screen
  changed), and a `Dialog` or `MessageBox` shows its title as a heading row while it is a sheet.
  Checked on the Tab5: Settings filling the work area frameless, back to its own 720×560 and
  frame with `wm/tablet-mode off`, filled again; following the work area as the panel shrank;
  its password dialog a sheet with its heading, Esc closing it. **Left out:** the screen dimmed
  behind a sheet (a blend of everything under it, each time it is drawn).)
- [~] 5. The panel's status bar and Home's grid (§4.3). (2026-11-29: the panel follows the window
  manager's tablet mode (told through the window list, applied posted): its bar 28 logical
  pixels (not grown for fingers) with Home (`go-home`: every application's window minimized, the
  desktop focused), the overview (`window-new`: the window manager's `openSwitcher()`, Alt+Tab's
  list, until step 7), the focused window's title, the tray and the clock, whatever
  `panel/items` says; the desktop is Home: the launcher's applications by category (the
  launcher's order) then name, under their names (Name=), flowing across then down and scrolled,
  each opened by a tap (`ItemView::setOpensOnClick()`); its icon menus, renames, drags, drops,
  desktop menu and saved places off (they are the launcher's entries, not the desktop's files).
  Checked on the Tab5: the bar 49 px; Home's applications in rows; Edit opened by a click,
  filling the work area, its title in the bar; Home minimized it; the overview listed it; `off`
  gave the classic panel and desktop back, `auto` the bar and Home. **Not yet:** the categories
  as headed sections in Home (the icon view has no section rows: in category order without
  headings for now); a bolder overview icon (the ROM's room, below).)
  **The ROM's room (found 2026-11-29):** a new icon (the overview's, `layer-group`) made the icon
  pack 2836 KB; the update writes a changed file beside the old one, and the 10 MB `rom`
  partition's largest free run is 2808 KB (3236 KB free, 428 KB of holes `rom compact --full`
  can't close: moving the pack needs the same run). Any change to the icon pack fails to update
  in place now. **Decided (the user, 2026-11-29): the pack split by size**, built the same day:
  `tools/mkrom.py icons` writes `bmds-16.icons` to `bmds-48.icons` (186 KB, 410 KB, 724 KB,
  1.6 MB: the `BMIC` format as it was, one size each, every icon's name in each), and
  `IconPacks` (`bmds_core`) answers as one pack of them (`IconTheme`; the window manager's frame
  icons map the 16-pixel pack, `win bench gui.icons` the 32, Preso the pack of the size it
  wants). Host tests: every icon of every pack, packs of other icons refused. On the Tab5 after
  the update: the four packs, 3184 KB free in one run, the overview's icon (`view-overview`,
  `layer-group`) back. **The transition (open, for the release):** the first update to the
  split writes the four packs (2.9 MB) beside the old one, which goes only at the next boot;
  this board's ROM had 3236 KB free in runs of at most 2808 KB, and the update's check refused
  it until `rom remove share/icons/bmds.icons` and a reboot freed the old pack first. A board
  updating from a published release may hit the same refusal. To decide before the release:
  the update's check counting the space of files the new tree drops (it installs from recovery,
  where the old system isn't running and maps nothing), or the release notes saying to remove
  the old pack first.
- [~] 6. The pull-down shade (§4.4): tiles from `TrayIcon`, the sliders, notifications. (2026-11-29: `ShadeWindow` (panel), a panel-level window over the work
  area under the bar: the date and time, the battery; tiles Wi-Fi (`net/wlan0/enabled`, where
  there is one), Auto-rotate (`display/rotation` `held` or `auto`), Do Not Disturb
  (`notify/quiet`), Tablet layout (`wm/tablet-mode` `off` from tablet mode, `on` from the
  classic) and Screenshot (taken 300 ms after the shade closes); Brightness and Volume sliders
  (applied as they move, saved when let go); Notifications (the centre, `openCentre()` made
  public), Settings, Shut Down. The rest of the work area darkened: a tap there, Esc, or the
  bar's title again closes it. The bar's title (`ShadeHandle`) opens it at a tap or a drag down.
  **Not as planned, for now:** the tiles are the shade's own (the settings directly), not
  `TrayIcon`'s; programs' tray icons aren't listed; it opens at the drag rather than following
  the finger down; no on-screen keyboard tile; a tile's on and off differ only as a button's
  pressed look (subtle). Checked on the Tab5: opened from the bar's title, under the bar over the
  work area; the battery, the tiles as their settings are (Wi-Fi, Auto-rotate and Tablet layout
  on); Do Not Disturb on and off again by its tile (`notify/quiet` followed); closed by a tap
  below it and by Esc. The date from `Clock::localTime()` (the system's zone, as the panel's
  clock): `localtime_r()` in the panel gave UTC, and newlib's `strftime()` stopped at `%-d`. Not
  tried: the Screenshot tile (it writes the user's folder), the sliders, Shut Down.)
- [x] 7. The overview (§4.5). (2026-11-30: the window manager's switcher in tablet mode
  (`SwitcherLayout::layoutRows()`): over the work area under the bar, a row a window (64 logical
  pixels, shorter when they don't fit; 360 at least wide, three columns at most where wide, left
  to right then down): its large icon, its title (no `[ ]` for the minimized: Home minimizes
  them all), and the frame's close glyph at the right where its own frame has a close box
  (`closableLocked()`, the frame it gets back; Alt+F4 in tablet mode was refused, as filled
  windows have none, and now asks too). A tap goes to a window; a tap on × or a drag sideways
  past a third of the row's width asks it to close (`requestCloseLocked()`, the close box's
  way); the row follows the finger across the screen and goes back if let go short; one asked
  is dimmed, and the list is filled again as each window goes (`switchRefill()`: Alt+Tab's box
  resized to it), closed when none is left. An application's window opening while it shows
  (Edit's "save the changes?") closes it, so the question is seen; a tap off the rows (the bar's
  button again) closes it. Keys: Tab and the arrows move, Enter or Space chooses, Delete closes,
  Esc cancels; Alt+Tab there makes it Alt+Tab's (Alt's release chooses). Alt+Tab opens the rows
  in tablet mode and the box otherwise, and Delete closes the chosen window in either. Checked on
  the Tab5 (`win tap X Y`, new: a finger's tap): rows for Test and two terminals; closed by ×
  (the row went, the overview stayed), by a swipe (the row drawn at 60 a second), a short swipe
  back in place; Down, Delete, Enter; Esc; Alt+Tab held and let go; Edit with unsaved text asked
  by its sheet, answered No, gone; the classic Alt+Tab box with Delete (`wm/tablet-mode off`,
  put back to `auto`). Found on the way: Alt+Tab's icons weren't drawn at 175 % (an 84-pixel
  cell put them 18 pixels in, off the 4-pixel columns pictures need: the inset is on a column
  now); a `MessageBox` sheet's heading was empty (its title went to the window manager only).
  **Not yet:** a swipe up from the bottom edge to open it (`devplan/tablet.md` phase 6).)
- [x] 8. Adaptive layouts (§4.6 item 5): the master-detail view and `FormLayout`; Settings on it.
  (2026-11-30: `MasterDetail` (the toolkit, a `Splitter`): a list in `master()` and a page in
  `detail()`, side by side where the list's width and the page's least fit with the handle
  (`SplitterLayout::fits()`); else the page alone under a bar (≡, drawn, and the page's title)
  whose tap slides the list in over the page from the left as a drawer (the user, 2026-11-30: a
  hamburger menu rather than the list first and a Back row, as first built). The drawer is the
  list's own layer, made after the page: drawn over it, its children offset and clipped as it
  slides (`SlideMs`, 160 ms, each step by the time since the last), the rest of the layer
  unpainted (the page shows) and a tap there closing it; a dark edge beside it, no dimming (a
  blend of the page at each redraw). Esc (outside a text field) or `closeMaster()` closes it too;
  turned side by side, it goes. `Widget::widgetAt()` takes the last child made where children
  overlap (drawn over the others; it took the first). `Splitter::setAlone()` (protected) gives one
  side all the room. `FormLayout` puts each label over its field (`FormRow::setStacked()`) where
  the widest label would take more than half the width or leave the fields less than 160 logical
  pixels (`FormLabels::stacked()`, pure); the label column was cut at two fifths before.
  Settings on it: in a portrait Tab5 (392 + 560 at 175 % don't fit 720) the page alone, "≡
  General" over it (the page's own heading hidden), the groups and the search in the drawer; a
  group chosen closes it onto its page, a search's match onto its page with the setting lit;
  Ctrl+F opens it. Checked on the Tab5: the drawer opened over General, Display chosen in it,
  closed by a tap beside it and by Esc; landscape side by side with the pages' headings, turned
  with the drawer open; Display's form stacked in portrait and beside its labels in landscape
  (stacked there at first with the two-fifths rule: changed to half). **The slide moves the
  drawer's pixels** (the user, 2026-11-30): `GuiWindow::scheduleMove()` (any widget's area,
  across or down; `scheduleScroll()` is one now) and `Painter::move()` (`scroll()` across too:
  moving left one copy, right in bands no wider than the step from the right, as a job's reads
  run ahead of its writes); steps in whole columns, and only the edges and what a step uncovers
  drawn. Checked on the Tab5: the page the same to the pixel before and after a slide in and out,
  and beside the open drawer; the drawer the same as the list drawn side by side (only the
  focus's colour differs). Measured: 8 presents a slide (4 to 8 painting it each step), ~22 ms
  a round either way: moving the 392 × 1231 drawer reads and writes ~1.4 MB, which costs about
  what painting Settings' list (white, a few icons and lines) does; the move wins as the
  drawer's content costs more. **Not yet:** the folder windows (the files are the page there, the tree optional: a drawer of the tree by
  View > Folders).
  **Finger rows** (the user, 2026-11-30: the groups were small for a finger, 25-50 % larger):
  `DetailsView::setTouchRows()`, rows at least `TouchRow` (28 logical pixels) in touch mode, the
  name's box and focus ring centred in them; Settings' groups use it (35 px to 49 at 175 %, 40 %
  more), the folder windows' dense lists don't. Checked on the Tab5: the drawer's and the side by
  side list's rows 49 px, a tap on Display opening Display.
  **The wm task's stack overflowed** (the user, 2026-11-30: a crash scrolling Appearance): its
  10 KB held a round (2.2 KB), a page's widgets and clipped painters, and at the bottom a glyph
  rendered the first time it is drawn (`stb_truetype` and its allocations). The pixel-moving
  round cost 2 KB more than a plain one (`paintScrolled()`'s 1168-byte frame and a clipped
  painter's 880 under every glyph). Now: the moves made in `moveScrolled()`, which returns before
  drawing, what to draw kept in the window; clipped painters' rectangles in the tools' clip
  scratch (`Painter::takeClipScratch()`, 256 in PSRAM; 352 bytes a level, not ~900); and the
  stack 12 KB. Measured with a 16 KB stack and its stale frames read back: 10.8 KB at worst
  (Appearance through the drawer, scrolled), 1452 bytes left of 12 KB, no crash in three rounds
  and in landscape. **Later:** glyphs rendered on a worker's stack of their own would take the
  deepest, least bounded part off the wm task. **Found on the way:** `Thread::start()` stored
  its handle after creating the task; the updater's Wi-Fi thread, whose first act is `detach()`,
  asserted at boot three times running and the Tab5 went to recovery (got back by an update
  sent over the serial console: `rz`, `update apply`). The handle (the TCB) is set first now.
  **The shade pulled from anywhere on the bar** (the user, 2026-11-30: hard to bring up): only the
  title took a drag, under half of a portrait bar. Now the bar's window takes every finger's drag
  in tablet layout (`canTouchScroll()`, nothing on the bar scrolls) and a drag down
  `ShadeHandle::PullDistance` opens the shade (only opens: a drag down with it open leaves it);
  taps stay the buttons', the tray's and the clock's. Checked on the Tab5: drags from Home, the
  overview's button, the title, two tray icons and the clock each opened it; a tap on Home
  didn't, one on the title did.
  **The shade follows the finger** (the user, 2026-11-30): once a drag on the bar has gone down
  `PullDistance`, the shade shows and its contents' bottom stays under the finger
  (`ShadeWindow::follow()`, the bar's window telling the panel where the finger is); let go past
  a third of their height, it slides on open, else back up and closes (`release()`, `SlideMs`
  200 ms by real time); a tap on the title slides it down. Its column is offset and clipped as it
  slides (as `MasterDetail`'s drawer), each step's pixels moved (`scheduleMove()`, down or up), the
  work area under it darkened at once (a fill, not a blend). Checked on the Tab5: halfway and
  further down under a slow pull; let go at 400 px it opened, at 200 it closed; open after a pull
  the same to the pixel as after a tap (only the tray's CPU graph differs). `win touch` alone
  makes no finger drag: `win swipe` does (run in the background to screenshot mid-pull).)
- [x] 9. Hit areas apart from drawn sizes (§4.6 item 1), then touch mode's sizes revisited.
  (2026-11-30: a widget that takes presses says so (`Widget::isTouchTarget()`: buttons, check
  boxes, fields, combo boxes, sliders, lists, text views, swatches, a label with a click; the
  panel's and keyboard's own), and `ownsTouchAt()` answers for parts beside children (a tab
  row, a splitter's handle, the open drawer's strip, below the shade). In touch mode a finger's
  press that lands on nothing owning it goes to the nearest target within reach
  (`GuiWindow::aimTouch()`): one drawn smaller than `GuiStyle::TouchTarget` (40 logical px)
  reaches half the shortfall past each edge (`TouchReach`, pure, host-tested), measured from what
  of it shows, and only where nothing covers it (a page under the drawer isn't reached). The
  target holds the press: the finger's places within its reach are clamped onto it, so a finger
  rolling off the edge still clicks. A drag still scrolls whatever is under it. Sizes revisited:
  buttons, fields, combo boxes and swatches are drawn 30 logical px high in touch mode (40
  before; Material's 36 in 48), 52 px at 175 %, their reach 9 px above and below. Menu items,
  list rows and title bars stay as they were: their neighbours touch, so there is no room to
  reach into. On the Tab5: a tap 6 px below Settings' Choose… opened its dialog, 12 px below
  did nothing; the General page is ~110 px shorter; a tap beside the open drawer still closes
  it.)
- [~] 10. Checked on the Tab5 both ways up with the card's applications, with and without the Tab5
  Keyboard and a USB mouse; bmds0 unchanged.
  (2026-11-30: the 15 applications on Home's grid (Files, Format, Settings, System Monitor,
  Terminal, Updater, Edit, Text Editor, Preso, Image Viewer, Media Player, Patchbay, Blocks, Doom,
  Lucky Duck) each opened from the grid maximized in portrait and in landscape, and closed; no
  crash, no stack short. Found and fixed: status bars' fixed fields were scaled twice (the
  applications passed `UiScale::PxColumn{N}` where `addField()` takes logical pixels: 1.75² at
  175 %, Media Player's "Stopped" cut); a toolbar too narrow for its buttons' texts (Files in
  portrait) now shows their icons alone, the texts their tooltips (`Button::setTextShown()`);
  System Monitor's Overview squeezed its problems list to less than its header in landscape (the
  graphs now share the room, from 48 logical px). Desktop mode on the Tab5 (`wm/tablet-mode off`,
  as a keyboard and a mouse make it): the bar with Apps and window buttons, framed windows.
  Left: Lucky Duck (bmds-apps) draws at a fixed size and is cut at both sides in portrait;
  with the real Tab5 Keyboard and a USB mouse attached (the user's hands). bmds0: its update was
  refused, the new `share/icons/bmds.icons` (2.8 MB, changed by step 1's icons) finding no free
  run that long, and `rom repack` couldn't gather one; the repack now slides a large file down
  over its own place (devplan/rom.md §12s), and bmds0 took the update: its desktop as before at
  100 %, the Files toolbar's buttons icons alone in its 640-pixel window.)

## 6. ABI

None planned: tablet mode, the shade, the overview and the toolkit's changes are inside the
system, and protocol programs gain them through the toolkit. Telling programs of tablet mode
(an event, appended) waits until one needs it; so does a tile for a program's tray icon.

## 7. Resources (budgets, to be measured)

- The status bar's window: the screen's width × 49 px × 2 bytes (~125 KB at 1280), in place of the
  panel's 80 px (~200 KB).
- The shade: a screen-sized window (1.8 MB at 1280×720, PSRAM) while tablet mode lasts, or made
  at each pull if that is fast enough (measured in step 6).
- The overview: no thumbnails; drawn straight to the screen as Alt+Tab's box (no buffer of its
  own), its list ~22 KB of PSRAM while it shows (titles, ids, the asked marks, a doubled icon).
- No polling: tablet mode follows the attach listeners; the shade and indicators animate only
  while they move.
