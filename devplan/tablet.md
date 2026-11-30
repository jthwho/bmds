# Tablet Support

First-class use of a touch screen without a keyboard or mouse (devplan/tab5.md §7, step 15): the
Tab5, and any later board with a touch panel. Fingers are a first-class input, not a mouse
pretending.

## 1. Where it stands (surveyed 2026-11-25)

- **Touch becomes a mouse at the driver.** `PanelTouch` (`bmds_input`) reads the ST7121's report
  (up to 10 contacts, with area and intensity) but keeps only the first contact, and turns it
  into absolute `PointerEvent`s: a tap clicks, a drag past 8 logical pixels drags, 500 ms held is
  the right button. `PointerEvent::touch` reaches the window manager only to hide the arrow; no
  window, widget or program knows a finger was involved.
- **Scrolling** is the wheel and scroll bars only. A drag inside a view already means something
  (text selection, rubber-band selection, drag and drop).
- **Rotation is fixed at `display start`** (`display/rotation`, `AtStart`): the surface's turn
  and the window manager's screen size are taken once. Touch already follows the running turn.
- **The 1280×720 limit** is written in one place in the ABI: `bmds_surface_config_t`'s `width`
  and `height` and `BMDS_SURFACE_MAXIMIZED` (`sys.h`), enforced by program surfaces. Hello's
  `screen` is sent once; only `Shell.workAreaChanged` tells of a change.
- **Sizes at the Tab5's 175 %:** title bar 35 px, frame buttons 32, menu items 35, buttons 39,
  scroll bars 28, the panel about 49. A fingertip wants about 7-9 mm: 50-60 px at the Tab5's
  ~210 PPI.
- **Text focus is the toolkit's own:** nothing marks a text field, and nothing outside a program
  knows one has focus. Any local program can inject keys and pointer (`ScreenShare.injectKey`),
  but a keyboard window would take focus when tapped (`WindowConfig::focusOnPress` isn't a
  `Window` property).

## 2. Phases (ABI-free first)

1. **Touch inside the system, no ABI:** `touch` carried to windows and widgets (an internal
   `MouseEvent` field); **drag to scroll** in scroll areas when the drag is a finger's, with
   momentum; a long press keeps its right button; text selection by touch from a long press in a
   text field. **Two fingers:** `PanelTouch` reads every contact; a two-finger tap is the right
   button, two-finger drag scrolls everywhere (also where one finger selects).
2. **Touch mode (sizes):** larger hit targets and spacing where a finger is the input: title
   bars, frame buttons, menus, scroll bars, the panel; through UiScale's style, not a second
   mechanism (devplan/uiscale.md). When it's on: the user's decision (§3).
3. **Rotation at run time:** the window manager's screen resized live (as UI scale re-lays out
   live); `display/rotation` no longer `AtStart`; **auto-rotate** from the IMU's orientation (a
   few readings a second while it's on, with the hysteresis built). Between the two landscapes
   (0/180 turns of the desktop) programs see nothing change; portrait is the user's decision (§3).
4. **On-screen keyboard:** an ordinary application on the public GUI API (no OS code knows it),
   which needs a public **input method** interface (§3): told when a text field takes or loses
   focus (and where it is, to stay clear of it), injecting text and keys, and a window that
   doesn't take focus when tapped. Layouts as data (the keyboard's, like the Tab5 Keyboard's
   keymap). Shown when a text field is focused and no hardware keyboard is attached.
5. **Touch for programs:** contacts with ids (down, move, up; pressure where the panel has it) as
   new events, appended: `Canvas` and SDK surfaces; programs that don't ask keep the pointer.
6. **Gestures:** pinch to zoom where a view zooms (image viewer, editor), edge swipes (the panel,
   the window list).
7. Selection handles and copy/paste by touch.

The shell's tablet layout (frameless windows, the status bar and its shade, Home, the overview)
and the toolkit's layouts and scrolling for small screens: `devplan/tablet-shell.md`.

## 3. Decisions (the user, 2026-11-25)

- **Portrait is allowed:** the surface limits widen to the screen's size and programs get a
  screen-changed event (appended; an `ABI:` change when it is built); auto-rotate follows how the
  board is held, all four ways.
- **Touch mode is automatic with a setting:** on by itself when no keyboard or mouse is attached
  or a finger was the last input; a setting forces it on or off.
- **One finger scrolls** in text views (as phones do); a long press starts selecting; two fingers
  scroll everywhere.
- **Input methods get their own class,** `InputMethod`, under its own extension name: focus in
  and out with the field's rectangle, text and key injection, a window that doesn't take focus.

The questions as they were asked:

1. **Portrait.** Keep the desktop landscape (auto-rotate flips between the two landscapes; the
   ABI's 1280×720 stays), or allow portrait (720×1280: widen the surface limits to "the screen's
   size", a screen-changed event for programs; an `ABI:` change).
2. **Touch mode.** On by itself (no keyboard or mouse attached, or the last input a finger), a
   setting, or both (automatic with a setting to force it).
3. **One-finger drag in a text view.** Scrolls (selection from a long press, as phones do), or
   selects (scroll with two fingers or the bar).
4. **Input method interface.** A new GUI class for it (`InputMethod`: focus events and injection,
   a non-activating window; appended, an extension name), or extend `ScreenShare` and `Window`.

## 4. Built

### Phase 1: touch inside the system (2026-11-25)

- **PanelTouch** reads the first two contacts and decides the gesture: a tap clicks; a drag past
  8 logical pixels is *a finger's drag* (its press marked `PointerEvent::touchDrag`); held still
  500 ms, then lifted: the right button; held, then moved: the left button's drag (a selection);
  two fingers tapped (within 500 ms): the right button at their midpoint; two fingers moved: pixel
  scrolls (`PointerEvent::scrollX`/`scrollY`, the content following them). A finger that comes
  or goes mid-gesture ends it until every finger lifts. The right button now comes at the lift,
  not while still holding (a held finger may yet select).
- **The window manager** tells windows a press's `touch` and `touchDrag` (`MouseEvent`), and
  gives two fingers' pixels to a window's new `scroll` callback, or to its wheel (a notch every 40
  logical pixels) where it has none: programs' surfaces and canvases see wheel notches.
- **The toolkit:** `Widget::canTouchScroll()`/`touchScroll()`; `ScrollArea` (so `ScrollView`,
  `TextEdit`, `ItemView`, `FormLayout`, `ChatView`) scrolls by pixels when it has more than shows.
  A finger's drag over one drags its content (the press isn't the widget's); let go while still
  moving (within 100 ms, faster than 0.3 px/ms) it coasts on a 16 ms timer, slowing by 5 % a step
  (about half in 200 ms), until it stops or meets an end; a touch stops it. Two fingers scroll
  what scrolls under them, else turn the wheel.
- Checked by the user on the Tab5 ("seems ok for now"). The terminal (not a `ScrollArea`) scrolls
  with two fingers only. No ABI.

### Phase 2: touch mode (2026-11-25)

- **`UiScale::touch()`** (`bmds_core`), with `setTouch()` and a policy (`setTouchMode()`: Auto,
  On, Off). A change tells the UI scale's listeners, so everything lays out again exactly as for
  a new scale (fonts, the window manager's frames, the toolkit, the panel): no second mechanism.
  `UiScale::PxTouch`/`PxTouchColumn` (and `pxTouch()`) are sizes with a larger value for fingers.
- **Sizes for fingers** (logical pixels, then scaled): title bar 36 (was 20), frame buttons a
  glyph step larger (16 × (text factor + 1)), menu items 40 (20), buttons and so the panel 40
  (22), scroll bars 24 (16). At the Tab5's 175 %: title bar 63 px, menu items and buttons 70,
  the panel 80 (was 52), scroll bars 44.
- **`display/touch-mode`** (`auto`, `on`, `off`; on the Settings app's Display page, "Sizes for
  fingers"), applied live with the scale. `auto`: on at start where the board has a touch
  screen, on at a finger's touch, off when a mouse moves (the window manager notices in
  `applyPointer()` and applies it in its loop with its lock free, since the layout that follows
  takes the lock). A keyboard alone doesn't switch it: typing on the Tab5's keyboard while
  using the screen keeps the finger sizes.
- Checked on the Tab5: the panel 80 px with touch mode on, 52 off, switched live by the setting;
  bmds0 (a mouse, no touch screen) unchanged. No ABI.

### Phase 3: rotation at run time (2026-11-25)

- **The surface turns in place:** a panel's surface 0 is always scanned through the PPA (even at
  0°, which before scanned it directly), so `Surface::setTurn()` can change its turn: a quarter
  turn swaps its sides over the same bytes (the tile maps and the line buffer sized for either
  way), the picture black until drawn, every tile sent to the scan by the next two presents.
  `Display::setTurn()` swaps the desktop's view and the glass's size with it. The window manager's
  text strip is sized for the longer side.
- **Who turns it:** the window manager, which draws it. The display keeps the turn asked
  (`requestTurn()`: the setting, or auto-rotate) and tells its handler; the window manager's
  loop applies it under its lock and fits the windows: one that filled the screen fills the new
  one (the desktop), a full-width bar keeps its edge (the panel), maximized windows follow the
  work area, the rest keep their size inside the screen (shrunk where it is narrower). The
  window list's watchers are told (the panel takes the new screen); each window too (below).
- **`display/rotation`** applies at once (no longer at `display start`); `held` follows the
  motion sensor: a task (3 KB, made the first time) reads the accelerometer alone (25 Hz, the
  gyroscope off: `Imu::acquire(false)`) four times a second while the picture shows, and asks
  for a turn once the same edge has been up for three readings (lying flat changes nothing);
  with the picture off it lets the sensor go.
- **A program's full screen is landscape:** `WindowManager::holdLandscape()` turns a portrait
  screen to the landscape turn (the setting's, else the board's) while it lasts, and turns asked
  meanwhile wait until it ends. It is a count, each program surface giving back the one it took:
  with a single flag, a full screen leaving as another took the screen let go of the other's hold
  and turned the screen portrait under it (2026-11-29). The turn is made on the window manager's task, the caller waiting
  for it (at most 2 s): made on the caller's, a program surface's task (4 KB), laying every window
  out again overflowed its stack and restarted the board as Doom went full screen with the Tab5
  held portrait (2026-11-29).
- **Maximized windows across a turn** (fixed 2026-11-29, the user: a window stuck under the panel
  after turning): `screenChangedLocked()` fitted the windows in stack order; the panel's resize,
  before a maximized window in the loop, gave that window the new work area, then its own old
  place clamped to the screen (720×720 at the top, under the panel) took it back, and the closing
  `workAreaChanged()` found the area unchanged and left it. Maximized windows are skipped in the
  loop and fitted to the work area after it: 720×1200 below the panel, 1280×640, and back.
- **The ABI** (2026-11-25): `BMDS_SURFACE_MAX_SIDE` (2048: a surface's width and height each at most
  that, room for larger screens than these; the width was at most 1280, the height 720),
  `BMDS_EVENT_SCREEN` (9: the screen's size, its turn, the work area's size) to every open surface,
  `bmds_surface_info_t` grown 60 → 72 bytes (`screen_width`, `screen_height`, `rotation`); a surface
  taller or wider than the landscape screen stays a window (cut at the screen's edges, as a large
  window always was). The GUI protocol's `Window.screenChanged(Rect screen, Rect workArea)` (logical
  pixels) to every shown window, and Angel's `Window::onScreenChanged`; window sizes, minimum sizes,
  a canvas's preferred size and the GUI's other lengths, up to 2048 (were 1280, heights 720). Locked
  in `abilock.c`, `gui.lock` and `api.lock`.
- **Checked:** the user turned the Tab5 all ways with auto-rotate; `progtest screen 15` opened a
  720×1280 surface, read the screen from the info (an older 60-byte info untouched), was refused a
  2049-pixel side (2048×2048 opened: 16 MB), and was told the turn to portrait (720×1280 at 0°, work
  area 720×1200). bmds0 (HDMI) unchanged.

## 5. Phase 4: the on-screen keyboard (designed 2026-11-25)

Nothing in the system knows the keyboard: it is an input method like any other, which a separate
program could replace through the GUI protocol.

- **Text focus, from the toolkit:** `Widget::acceptsText()` (an editable `LineEdit` or `TextEdit`,
  a `TerminalWidget`); a `GuiWindow` tells the window manager its focus widget's rectangle when it
  takes text, else none (`WindowManager::setTextField()`, in the window's client coordinates),
  checked where it sends its updates. A GUI-protocol client's widgets live in the service, so its
  fields count by themselves; a program's surface or canvas has none (later, a property).
- **The window manager** keeps each window's field and, each round, works out *the* text focus:
  the focused window's field, on the screen. A change is told to the one **input method**
  registered (`setInputMethod()`; `Busy` if another has it): the field (or none), the window, and
  how many keyboards are attached. The input method types into the focused window as any keyboard
  does (`key()`: a press and a release with the character, `codepoint`, and the key where the US
  map has it), so shortcuts and every text field work unchanged. Its window is `focusable = false`
  (already built for notifications): a tap on it leaves the focus where it was.
- **Started when first wanted:** with no input method registered, a field focused, touch mode on
  and no keyboard attached, the window manager runs the command `wm/input-method` names (default
  `keyboard`; empty: none) once, as `wm/controls` is run. Nothing runs on a board without a touch
  screen.
- **Keyboards attached:** `Input::keyboards()` (USB keyboards and the Tab5 Keyboard), with
  listeners; the window manager re-tells the input method when it changes.
- **The protocol:** the extension `INPUT-METHOD` (local connections, as `CANVAS-SURFACE`): the
  class `InputMethod` (`start()`, `BadAccess` while another runs; `stop()`; the events
  `fieldChanged(Bool focused, Rect field)` in logical pixels and `keyboardsChanged(Int)`;
  `keyboards`; `commitText(String)` types each character, `sendKey(Int usage, Int modifiers)` a
  key's press and release). `Window.focusable` (before `show`) for anyone. Appended: an `ABI:`
  change.
- **`keyboard`, the on-screen keyboard** (`bmds_keyboard`, a built-in program on the toolkit):
  shown when a field takes the focus and no keyboard is attached, hidden when it loses it or by
  its own key; across the work area's width, at its bottom (its top when the field would be
  under it); an `above` window without a frame. Layouts are data (rows of keys: a label, what it
  types, a width): US letters with Shift (a double tap: Caps Lock), digits and symbols, more
  symbols; Backspace repeats while held; a key shows pressed. Finger-sized at any scale.

### Phase 4: the on-screen keyboard, as built (2026-11-25)

- **As designed above,** with these choices: the toolkit checks a window's field where it sends
  its redraws (`GuiApplication::flush()`), so a focus change costs one call to the window
  manager. The terminal (its own window, no widgets) says its whole client area is its field.
  `GuiApplication::setInputMethod()`/`typeText()`/`typeKey()` serve both the keyboard and the
  protocol's class; news reaches the application's loop by a `Pending` call (never lost to a full
  queue).
- **The keyboard's window is at the `Notification` level** (above the panel, never focused, in no
  window list or Alt+Tab): the protocol's `InputMethod.window` puts a client's there. A general
  `Window.focusable` wasn't needed.
- **`keyboard`** (`bmds_keyboard`): pages letters, digits and symbols, more symbols (Latin-1:
  £ ¥ ¢ ° § « » © ® ± × ÷ ¿ ¡), a top row for terminals (Esc, Tab, Ctrl, the arrows), Shift (twice:
  Caps Lock), Ctrl and a letter as the letter's key with Ctrl. Rows 44 logical pixels, or what
  keeps it within 45 % of the work area. A key lights as a finger goes down (the pointer's move
  that comes first) and for 120 ms after the tap. `keyboard -a` shows it with a keyboard
  attached too. Each showing starts on letters.
- **`wm/input-method`** (the Settings app's Display page, "On-screen keyboard command"), default
  `keyboard`.
- **Not yet:** a key repeating while held (a held finger becomes the right button at its lift:
  phase 5's raw touch will let the keyboard see it); a field reporting just its cursor's line
  (an editor's or terminal's whole area is its field, so the keyboard stays at the bottom over
  its last lines); Hide lasts until the focus leaves the window (tapping the same field doesn't
  bring it back).
- **Checked on the Tab5** (portrait, the Tab5 Keyboard attached, so with `keyboard -a`): shown
  720×389 at the bottom over a terminal, which kept the focus; `ls` and Enter typed and ran; the
  symbol pages typed `£` and `` ` `` (a character no key types) and Backspace removed them; Hide
  hid it; another window focused (Settings, no field) left it hidden; the terminal raised again
  showed it; typed into the editor's `TextEdit`. `guitest`'s new part: told the keyboards at
  once and a line edit's field when focused, `commitText("ab£")` and Backspace typed into it,
  a second `start()` refused, the window property, the field's loss told. **Not checked:** the
  window manager starting `keyboard` by itself (the Tab5 Keyboard attached: unplugged, a field
  tapped should bring it up).
- `guitest` with touch mode on fails its font check (a label's height doesn't grow with a 40 pt
  font: finger-sized widgets fill its window); off, it passes. Not this phase's.

## 6. Phase 5: touch for programs (built 2026-11-25)

- **Contacts from the driver:** `PanelTouch` reads every point of the report (ten at most) with
  its area and intensity. The report has no contact numbers (each point a valid bit, its place
  not promised), so each report's points are matched to the contacts down by distance (nearest
  pairs first, within a quarter of the screen's longer side); the rest are new contacts, the
  contacts left over lifted. Each is told as a `PointerEvent` whose `contact` is `Down`, `Move` or
  `Up` (`Cancel` for later), with its number (unique while down), the contacts down after it, its
  pressure and area (the panel's bytes, 0 unknown). Order: the report's downs and moves, then the
  pointer's gesture from the two oldest contacts (as before), then its lifts, so a gesture's
  contacts come before its pointer events and end after them.
- **One queue:** contacts travel through `Input::pointer()` and the window manager's pointer
  queue (now 48: a contact's moves merge with its own last move, never with the pointer's), so
  they stay in order with the gesture's pointer events and the window manager decides on its own
  task, with no query from the driver into its lock (which `stop()` holds while it sets the sink:
  that would have deadlocked).
- **Who takes a gesture:** its first contact's window (the full screen's, if one shows), when it
  went down in one of that window's touch areas (`WindowManager::setTouchAreas()`, four at most,
  client coordinates; the full screen's: the whole screen) and no menu is open. Then every
  contact goes to its `touch` callback, in client coordinates, until the last lifts, and the
  gesture's pointer events (`touch` set) are dropped; otherwise contacts are dropped and the
  pointer is as before. A contact also turns touch mode on (automatic), as a finger's pointer
  event did.
- **The toolkit:** `GuiWindow::setTouchWidget()` (four a window); their rectangles are its touch
  areas, told where it sends its redraws (as the text field); a gesture goes to the touch widget
  its first finger went down on (`Widget::touchEvent()`).
- **The keyboard** takes its own fingers: a key types as the finger goes down, fingers may
  overlap, and Backspace and the arrows repeat while held (500 ms, then every 60 ms). A mouse
  still clicks it.
- **The ABI:** `BMDS_SURFACE_TOUCH` (0x10) and `BMDS_EVENT_TOUCH` (10: flags `BMDS_TOUCH_DOWN` 1,
  `MOVE` 2, `UP` 3, `CANCEL` 4; data x, y in the surface's pixels, number | contacts down << 8,
  pressure | area << 8), mapped as the pointer's (windowed or full screen); the GUI protocol's
  `Canvas.touch` and `touched(id, action, x, y, pressure, contacts)` at the picture's point.
  Locked in `abilock.c`, `gui.lock`, `api.lock`.
- **`win touch ID X Y down|move|up [CONTACTS]`** tells a contact as the driver would (a test aid).
- **Checked on the Tab5** with `win touch`: the keyboard typed from contacts and Backspace held
  for a second removed three characters; `progtest touch` (a 320×240 surface shown ×2) was told
  two fingers' downs, a move, both ups at the right picture points with the counts right and no
  pointer buttons; `guitest touch` a canvas's down, move and up in logical points; `guitest`'s
  `Canvas.touch` (four a window, let go when destroyed) passes. **Not checked:** real fingers
  (the matching, pressure and area values, several at once): the user's.
- **Not yet:** contacts to a canvas's local surface (`CANVAS-SURFACE`: its events are the
  protocol's); `Cancel` isn't sent by this driver (a lost point is told up).
