# Widget Coordinates

The toolkit's widgets placed relative to their parents, as Qt's are, with Qt's translation
functions; painting and events in a widget's own coordinates. Asked for by
`devplan/tablet-shell.md` §4.7 (the user's choice, 2026-11-29: "do it right"), so that scroll
areas can place their children at any pixel, a row partly above the viewport included.

## 1. Where it stands (2026-11-29)

- **A widget's `geometry()` is in its window's client coordinates** (`Rect`: unsigned 16-bit x and
  y). Widgets paint at their geometry through the window's painter, take mouse events in client
  coordinates, and lay their children out in client coordinates.
- **Moving a widget moves its subtree:** `Widget::setGeometry()` moves every child by the same
  amount, recursively, invalidating as it goes.
- **Nothing can start above the window:** a scroll area's content can't be partly above its
  viewport. `ScrollView` scrolls by whole rows for that reason, and places its hidden rows below
  the viewport; every scroll moves every row (devplan/tablet-shell.md §4.7: what makes Settings'
  pages jump and stall).
- **The painter's origin is unsigned** (`Painter::_originX`, `_originY`); its text, image and pixel
  calls already take signed positions and cut what is off the surface; its `Rect` calls (`fill`,
  `cover`, `isVisible`, `tiled`, `scroll`) don't.
- **What already carries signed coordinates:** the window manager's `MouseEvent` (`int16_t`, a
  press held outside the window), `InputHookEvent` (`int`), and the GUI protocol's `Rect` (`int32_t`
  x and y): the protocol needs no change.

## 2. Design

### 2.1 Types

- **`Point`** (`bmds_core`, `bmds/rect.h`): `int32_t x, y`. A widget's position and every mapped
  point.
- **`Rect`** stays as it is (unsigned): a widget's own rectangle (`rect()`, from 0, 0), its
  geometry in its parent's content (below), clips, and the surface.
- **`SignedRect`** (`bmds_core`): `int32_t x, y; uint16_t width, height`, with `Rect`'s methods
  (`right()`, `bottom()`, `intersects()`, `intersected()`, `contains()`), and `clipped()` to the
  unsigned `Rect` of its part at or past 0, 0. What mapping a rectangle into the window gives.

### 2.2 A widget's place

- **`geometry()`** is the widget's rectangle **in its parent's content coordinates** (`Rect`,
  unsigned, as Qt's is relative to the parent). For most parents the content is the parent
  itself.
- **`childOffset(child)`** (virtual, `Point`, 0, 0 by default): where a child's coordinates
  start in the parent's own. A scroll area's content's is its viewport's corner less the scroll
  (`viewport().x - scrollX`, ...): negative as it scrolls down; its own bars' is 0, 0 (they are
  children too, and don't scroll). So a child's position in its
  parent is `geometry().x + childOffset().x` and may be negative; its geometry never is.
  Scrolling changes one offset: no child is moved, no layout runs.
- **`pos()`** (`Point`): the widget in its parent's own coordinates (geometry plus the parent's
  content offset). **`rect()`**: `Rect{0, 0, width, height}`. **`size()`**: `GuiSize`.
- **`setGeometry(const Rect &)`** sets it in the parent's content; a move no longer touches the
  children. **`move(x, y)`** and **`resize(width, height)`** as Qt's.

### 2.3 Translation functions (Qt's names)

- `mapToParent(Point)`, `mapFromParent(Point)`;
- `mapTo(const Widget *ancestor, Point)`, `mapFrom(const Widget *ancestor, Point)`;
- `mapToWindow(Point)`, `mapFromWindow(Point)`: the window's client area (the root widget's
  coordinates, which the window manager's events and invalidations use);
- `mapToGlobal(Point)`, `mapFromGlobal(Point)`: the screen (the client area's place,
  `GuiWindow`'s `_screen`, as tooltips and popups use today);
- `windowRect()` (`SignedRect`): `rect()` in the window; **`visibleRect()`** (`Rect`, in the
  window, unsigned): the part of it its ancestors' clips (`childClip()`) and the window leave
  showing, empty if none. What `update()` invalidates, what the input method is told as a text
  field (`takeTextField()`), what a popup is anchored to.

### 2.4 Painting

- **A widget paints in its own coordinates:** `paint(Painter &)` draws `rect()`, not
  `geometry()`. `GuiWindow::paintTree()` translates the painter to each widget's place before
  its `paint()` and back after its children (`Painter::translate(dx, dy)`, an origin change: no
  copy, no new clip), and clips a parent's children to its `childClip()` (in the parent's own
  coordinates) as now.
- **The painter's origin becomes signed** (`int32_t`); its `Rect` calls map their rectangle with
  signed arithmetic and cut it to the surface's non-negative quadrant before clipping (a widget
  partly above the window paints only what shows).
- **Columns:** text starts on a 4-pixel column of the surface. A window's client area starts on
  one, layouts place children across on columns (`LineLayout`'s unit, column-sized margins), and a
  scroll's x stays on one: so **a widget's x in its parent is on a column**, and its own columns
  are the surface's. Widgets keep aligning text in their own coordinates as they did in the
  window's (`(Pad + 3) & ~3`); a widget placed off a column loses its text (`Invalid`), as today.
- `fillOutsideChildren()` works in the widget's own coordinates (its children at `pos()`).
- **A pattern shared across widgets is anchored to the window**, not to each widget: the desktop's
  wallpaper is drawn by the window around its icon view and by the view inside it, and each
  tiling from its own corner tore it at the view's edges (seen on the Tab5 in landscape, a seam
  top to bottom at x = 720, 2026-11-29). `Backdrop::paint()` and `paintIcon()` take where the
  painter is in the pattern's coordinates (`at`: a widget's `mapToWindow()`).

### 2.5 Events

- **Mouse, touch, drop and input-hook events reach a widget in its own coordinates.**
  `GuiWindow` maps the window manager's client point with `mapFromWindow()` for the widget it
  goes to (the one under it, or the one holding the grab: negative or past its size while a
  press is held outside it, as `MouseEvent` allows).
- **`widgetAt(x, y)`** takes the widget's own coordinates, descends through `pos()`, and skips a
  child where the point is outside the parent's `childClip()` (a scrolled row out of sight isn't
  hit).

### 2.6 What outside the toolkit sees

- **The GUI protocol is unchanged.** `Widget.geometry` is "where it is in its window's client
  area": `windowRect()` (signed, as the protocol's `Rect` is; a row scrolled partly out of sight
  is told where it truly is, where before it was told the place it was hidden at). Points given to
  programs (a canvas's mouse, touch and drops: the picture's, from the canvas's corner) are the
  canvas's own coordinates, which is what they were computed to be.
- **Built-in applications** (the panel, Settings, the editors, the players) are converted with
  the toolkit; they use the public toolkit only.
- No ABI change: the SDK, the protocol's messages and `gui.lock` stay as they are.

### 2.7 Scroll areas

- **`ScrollArea::childOffset()`** is its viewport's corner less the scroll; `childClip()` its
  viewport (its own coordinates). `scrollTo()` changes the scroll and asks its window to move
  the viewport's pixels at the next round, only what that uncovers redrawn (tablet-shell §4.6
  item 3, built 2026-11-29); a scroll across redraws the viewport.
- **`ScrollView` scrolls by pixels:** its rows laid out once at their content tops (when its width
  or its rows change), never moved by a scroll. The bar, a finger, and `reveal()` scroll to any
  pixel; the wheel keeps a row's steps (from the row at the top, cut or whole), not animated.
  `place()` runs only as the layout changes; the snapping in `scrolled()` and `RowScroll` went.
- Views that paint their own content (`ItemView`, `TextEdit`, `ChatView`, `TreeView`, the
  terminal) work in their own coordinates; their content's math (rows from the scroll) is
  unchanged.

## 3. Costs

- **Smaller and faster:** a move is O(1) where it was the subtree; a scroll is one offset and an
  invalidation where it was every row's move (and their wrapped text measured again).
- **Mapping:** `update()` and the translation functions walk the ancestors (a few levels: the
  toolkit's trees are shallow); `paintTree()` adds a translation a widget (two additions).
- **Memory:** none per widget (the content offset is computed, the position is the geometry).
- No ABI, protocol or on-disk change.

## 4. Steps and status

- [x] 1. The core (2026-11-29): `Point`, `SignedRect` (`bmds/rect.h`, a host test); the painter's
  signed origin and `translate()`, its `Rect` calls mapped with signed arithmetic and cut to the
  surface, a clipped painter's limit and fills kept on the surface (so a translated clipped
  painter fills in place); `Widget`'s relative geometry, `childOffset(child)` (per child: a
  scroll area's bars don't scroll), `pos()`, `rect()`, `size()`, `move()`, `resize()`, the
  translation functions, `windowRect()`, `visibleRect()`, `update(area)`, `widgetAt()` and
  `fillOutsideChildren()` in its own coordinates (a move no longer touches the children);
  `GuiWindow` painting through translations, mouse, touch, drop (`GuiDropEvent::setTarget()`) and
  input-hook events in the widget's own coordinates, the input method's field and touch areas
  from `visibleRect()`.
- [x] 2. Every widget converted (2026-11-29): own areas from `rect()`, invalidations through
  `update(area)`, popups and menus placed with `mapToGlobal()`; `ScrollArea::windowX/Y` renamed
  `viewX/Y`; `TabWidget`'s menu callback keeps its window coordinates (mapped). Callbacks whose
  contracts are window or screen coordinates map at the boundary.
- [x] 3. Scroll areas (2026-11-29): `ScrollArea::childOffset()` and `childClip()` for its content;
  `ScrollView` by pixels, its rows placed once; the wheel a row a notch from the row at the top;
  `reveal()` as little as shows the row. `RowScroll` (row snapping) and its host test removed.
- [x] 4. The GUI service (`Widget.geometry` as `windowRect()`, a context menu's point mapped to
  the window, canvases' mouse and touch and drops in their own coordinates), the panel (the
  launcher's anchor, the tray's cells, the desktop's and folders' drops), Settings, the editor's
  completion popup, the patch bay, the updater, the player, the image viewer, the format and
  welcome applications, the keyboard (2026-11-29).
- [~] 5. Checked on the Tab5 (2026-11-29): the desktop, the panel, a notification; Settings'
  Display page laid out as before in both sizes, dragged by pixels with a row cut at the top; a
  combo box's popup under it in a scrolled page; the launcher's menu; `tests/board/gui.as` ok;
  `guitest` ok (with touch mode on, only its known font check fails, as before). `win swipe`
  over the Display page: frames during the drag now (the deferred redraws gone but one in four),
  ~17 a second: a frame is the page's paint (~33 ms) and its turn (~23 ms), which moving the
  pixels takes on (devplan/tablet-shell.md §4.6 item 3). **Not yet:** bmds0 (HDMI, a mouse),
  the other applications' windows and dialogs by eye, drag and drop, the input method's field.
