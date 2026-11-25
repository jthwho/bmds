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
