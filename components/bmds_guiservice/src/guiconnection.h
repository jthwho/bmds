/**
 * @file      guiconnection.h
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 */

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <bmds/config.h>
#include <bmds/filehandle.h>
#include <bmds/clipboardtype.h>
#include <bmds/guiapplication.h>
#include <bmds/guiopener.h>
#include <bmds/guiprotocol.h>
#include <bmds/guiwindow.h>
#include <bmds/icontheme.h>
#include <bmds/list.h>
#include <bmds/mutex.h>
#include <bmds/notifier.h>
#include <bmds/semaphore.h>
#include <bmds/string.h>
#include <bmds/thread.h>
#include <bmds/widget.h>
#include <bmds/windowplacement.h>

BMDS_NAMESPACE_BEGIN

class GuiConnection;
struct GuiObject;

/** @brief 0, or a `GuiProtocol::ErrorCode`: what a class's code answers. */
using GuiStatus = uint16_t;

/** @brief The schema's entries (`sdk/gui/classes.def`, guiclasses.cpp): what a class has. */
using GuiSetter = GuiStatus (*)(GuiObject &object, const GuiProtocol::Value &value);
using GuiGetter = GuiProtocol::Value (*)(GuiObject &object); ///< Its text stays valid until the next change.
using GuiCaller = GuiStatus (*)(GuiObject &object, Span<const GuiProtocol::Value> args, GuiProtocol::Value &result);
using GuiCreator = GuiStatus (*)(GuiObject &object, GuiObject *parent);

/** @brief The most arguments a method takes, or values an event carries. */
constexpr size_t GuiMaxArgs = 6;

/** @brief A class. */
struct GuiClass {
                const char *name;
                const char *parent; ///< "None": none.
                GuiCreator  create; ///< Null: it can't be made (a base).
};

/** @brief A property. */
struct GuiProperty {
                const char      *cls;
                const char      *name;
                GuiProtocol::Tag tag;
                GuiSetter        set; ///< Null: read-only.
                GuiGetter        get; ///< Null: write-only.
                uint8_t          pixels; ///< 1: its value is pixels (`GuiPixels`).
};

/** @brief A method: its result's tag and its arguments' (checked before it runs). */
struct GuiMethod {
                const char      *cls;
                const char      *name;
                GuiProtocol::Tag result;
                GuiProtocol::Tag args[GuiMaxArgs];
                uint8_t          count;
                GuiCaller        call;
                uint8_t          pixels; ///< The arguments that are pixels, and `GuiPixels::Result`.
};

/** @brief An event. */
struct GuiEvent {
                const char      *cls;
                const char      *name;
                bool             byDefault; ///< Sent unless the client turns it off (`Listen`).
                GuiProtocol::Tag values[GuiMaxArgs];
                uint8_t          count;
                uint8_t          pixels; ///< The values that are pixels (`GuiPixels`).
};

/** @brief An Atom property's names ("across, down"). */
struct GuiValues {
                const char *cls;
                const char *property;
                const char *names;
};

/**
 * @brief An image's pixels (`PutImage`), counted: the `Image` object holds one reference and each
 *        user (a window's icon, a button's, a view's rows) another, so it outlives its object
 *        while shown. One block: the header, then the pixels (ARGB8888). The loop's thread only.
 */
struct GuiImage {
                /** @brief Enlarged copies `at()` keeps (sides). */
                static constexpr size_t MaxCopies = 4;

                uint32_t  refs = 1;
                Icon      icon; ///< Its pixels as the toolkit takes them.
                uint32_t *pixels = nullptr;
                uint32_t  version = 0; ///< Counted up as `PutImage` writes it: its copies are made again.

                /**
                 * @brief Returns it for an icon @p side pixels (`GuiStyle::IconSize`: devplan/uiscale.md
                 *        §6): itself, or a copy enlarged by the largest whole factor that fits (nearest),
                 *        kept until it goes (the toolkit may be drawing one); itself if none can be made.
                 */
                const Icon *at(uint16_t side);

                /** @brief Returns true if @p icon is it or one of its copies. */
                bool owns(const Icon *icon) const;

                /** @brief A new image of @p width × @p height (pixels cleared), one reference, or null. */
                static GuiImage *make(uint16_t width, uint16_t height);

                /** @brief Another reference to @p image (null: none). @return @p image. */
                static GuiImage *ref(GuiImage *image);

                /** @brief Drops @p image's reference (null: none), freeing it with the last; @p image is null then. */
                static void unref(GuiImage *&image);

        private:
                struct Copy {
                                Icon      icon;
                                uint32_t *pixels = nullptr;
                                uint32_t  version = 0;
                };
                Copy _copies[MaxCopies];
};

/**
 * @brief A theme icon by name, its pixels copied (the theme's cache may drop its own). Two
 *        slots: a new icon goes in the other, and the one before is freed by `dropPrevious()`
 *        once the new one is in use (the window manager may be drawing the old).
 */
class GuiIcon {
        public:
                GuiIcon() = default;
                ~GuiIcon();
                GuiIcon(const GuiIcon &) = delete;
                GuiIcon &operator=(const GuiIcon &) = delete;

                /** @brief Takes icon @p name of @p side pixels from @p theme (empty: none). @return False: no such icon. */
                bool set(IconTheme &theme, StringView name, uint16_t side);

                /** @brief Frees the icon before the current one (no longer in use). */
                void dropPrevious();

                /** @brief The icon (null: none). */
                const Icon *icon() const { return _name.isEmpty() ? nullptr : &_icons[_current]; }
                StringView  name() const { return _name.view(); }

        private:
                Icon      _icons[2];
                uint32_t *_pixels[2] = {};
                uint8_t   _current = 0;
                String    _name{MemSpace::Psram};
};

/** @brief A window made by a client: a column for its children; its close told. */
class ClientWindow final : public GuiWindow {
        public:
                ClientWindow(GuiApplication &app, const Config &config, GuiObject &object);
                ~ClientWindow() override;

                BoxLayout *column() const { return _column; }

                /** @brief Its icon: theme icon @p name's 16 × 16, copied (empty: none). @return False if none. */
                bool       setIconNamed(StringView name);

                /** @brief Its icon: @p image (a reference taken; null: its name's, if any). */
                void       setIconImage(GuiImage *image);
                StringView iconName() const { return _icon.name(); }

                /** @brief Its window menu's own item (empty: none). */
                void       setMenuItem(StringView label);
                StringView menuItem() const { return _menuItem.view(); }

                /** @brief Blocks its owner's widgets while it is shown and modal, or not (after a change). */
                void updateBlock();

                WindowPlacement placementWanted; ///< Set before it is shown: where (empty rectangle: centred).
                uint32_t        ownerId = 0;     ///< The window it belongs to (0: none).
                bool            modal = false;
                bool            above = false;
                bool            devicePixels = false; ///< Its numbers device pixels (uiscale.md §6), not logical.

        protected:
                void closedByManager() override;
                void closeRequested() override;
                void screenChanged() override;
                void resized() override;
                void activeChanged() override;
                bool keyUnused(const KeyEvent &event) override;

        private:
                static void menuItemChosen(void *arg); // the window manager's task
                static void menuItemPosted(void *arg); // the loop's

                GuiObject &_object;
                BoxLayout *_column = nullptr;
                GuiIcon    _icon;
                String     _menuItem{MemSpace::Psram};
                uint16_t   _toldWidth = 0; // the size last sent with `resized`
                uint16_t   _toldHeight = 0;
                bool       _blocking = false; // its owner's widgets are disabled for it
};

/** @brief An object a client made, by its id. */
struct GuiObject {
                uint32_t        id = 0;
                uint32_t        parent = 0; ///< Its parent's id, or 0.
                const GuiClass *cls = nullptr;
                GuiConnection  *connection = nullptr;
                Widget         *widget = nullptr;    ///< A widget's (a window's: null).
                ClientWindow   *window = nullptr;    ///< A window's.
                Widget         *container = nullptr; ///< Where its children go (a window's column, a box), or null.
                ClientWindow   *owner = nullptr;     ///< The window it is in (itself, for a window), or null.
                uint16_t        width = 0;           ///< A window's client area at first (0: its children's size).
                uint16_t        height = 0;
                uint8_t         blocked = 0; ///< A window's: modal windows shown over it (its widgets disabled).
                uint8_t  frameWanted = WindowFrame::Standard; ///< A window's frame as set (`WindowFrame`'s flags).
                uint16_t minWidth = 0;                        ///< A window's least client area.
                uint16_t minHeight = 0;
                String   text{MemSpace::Psram};             ///< A getter's made text (valid until the next).
                GuiIcon         icon;                              ///< A widget's icon by name (a tool button's).
                GuiImage        *image = nullptr;                   ///< An image it is, or shows (a reference).
                uint32_t         imageId = 0;             ///< The `Image` object it was given (its `iconImage`).
                List<GuiImage *> images{MemSpace::Psram}; ///< The images a view's rows show (references).
                int32_t  minimum = 0;   ///< A range's (a number field's, a slider's; a splitter's first side's least).
                int32_t  maximum = 100; ///< (A splitter's second side's least.)
                int32_t  step = 1;
                int64_t  longMaximum = 0; ///< A progress bar's.
                uint32_t first = 0;       ///< A splitter's sides (ids; 0: none).
                uint32_t second = 0;
                List<uint8_t> items{MemSpace::Psram}; ///< A getter's made list (valid until the next).

                /** @name A container's (null: a plain one) */
                ///@{
                GuiStatus (*adopt)(GuiObject &self, GuiObject &child) = nullptr; ///< A child made in it.
                void (*release)(GuiObject &self, GuiObject &child) = nullptr;    ///< A child going.
                void (*relayout)(GuiObject &self) = nullptr; ///< After a round of requests that changed it.
                void (*dispose)(GuiObject &self) = nullptr;  ///< After its widget is destroyed: `data` freed.
                void   *data = nullptr;                      ///< A class's own (a view's model).
                int32_t told = -1;                           ///< A view's current row as last told.
                bool    quiet = false;                       ///< A change the client made: not told back.
                List<uint32_t> entries{MemSpace::Psram};     ///< A menu's or a menu bar's, in order (0: a separator).
                bool           dirty = false;                ///< Its toolkit side is to be built again.
                uint8_t        keyUsage = 0;                 ///< A menu item's shortcut (HID usage; 0: none).
                uint8_t        keyMods = 0;                  ///< And its modifiers: Ctrl 1, Shift 2, Alt 4.
                bool (*chosen)(GuiObject &self) = nullptr;   ///< Its shortcut was typed. @return True if it acted.
                String  path{MemSpace::Psram};               ///< A tree's current path as last told.
                ///@}
                String          dropTypes{MemSpace::Psram}; ///< A widget's `dropTypes`, each ending in a newline.
                List<uint32_t>  listenOn{MemSpace::Psram};  ///< Events turned on (atoms).
                List<uint32_t>  listenOff{MemSpace::Psram}; ///< And off.
};

/**
 * @brief One client's connection (`devplan/guiprograms.md` §4a, §8): its requests read and run,
 *        its objects, its answers and events written.
 *
 * Two threads: the reader frames requests from the stream and queues them; the loop
 * (`GuiApplication::exec()`) runs them, as handlers run, and writes the answers. The connection
 * frees itself when its client goes (the stream's end) or the window system stops.
 *
 * @par Thread Safety
 * The loop's thread, but for the reader's queue (its lock).
 */
class GuiConnection {
        public:
                /**
                 * @brief Starts a connection on @p end (the service's end of the stream), as slot
                 *        @p slot. @p clientEnd is the client's end (only compared: a local client's
                 *        system calls name the connection by it). @p session is its program's (0:
                 *        none known; a remote client's).
                 */
                static Error start(FileHandle::Ptr end, Stream *clientEnd, uint8_t slot, uint32_t display,
                                   StringView program, int32_t session);

                /** @brief Makes the connections' registry (`GuiService::init()`, once at boot). */
                static void initRegistry();

                /**
                 * @brief `gui_canvas_surface` (`GuiOpener::CanvasSurface`): canvas @p canvas of the
                 *        connection whose client's end is @p clientEnd given a surface, by its loop,
                 *        after the requests it holds. The caller's thread, blocking.
                 */
                static Result<FileHandle::Ptr> canvasSurface(Stream &clientEnd, uint32_t canvas,
                                                             const GuiOpener::SurfaceConfig &config);

                /**
                 * @brief `gui_screen_capture` (`GuiOpener::ScreenCaptureFn`): the screen's changes for
                 *        the connection whose client's end is @p clientEnd, if it watches the screen
                 *        (`ScreenShare.watch`). On the caller's thread, blocking.
                 */
                static Error screenCapture(Stream &clientEnd, GuiOpener::ScreenCapture &capture);

                /** @brief True for a program on the board (a system call reaches it), not one over TCP. */
                bool isLocal() const { return _clientEnd != nullptr; }

                /** @brief The most ScreenShare objects a connection has (each its own watch: a viewer each). */
                static constexpr size_t MaxScreenShares = 4;

                /**
                 * @brief ScreenShare object @p object's screen watch (`ScreenWatch`), or -1; @p object
                 *        0: the first that watches (programs from before `share`). Any thread.
                 */
                int16_t screenWatch(uint32_t object) const;

                /** @brief Records ScreenShare @p object's watch @p id (-1: none). The loop's. @return False: no room. */
                bool setScreenWatch(uint32_t object, int16_t id);

                /** @brief The program's name, as people see it. */
                StringView displayName() const;

                /** @brief Sends @p event of @p object with @p values, if the client listens to it. */
                void emit(GuiObject &object, const char *event, Span<const GuiProtocol::Value> values);

                /**
                 * @brief Returns the scale @p object's numbers are at for its program: 100 for a
                 *        `devicePixels` window's, else the UI scale (devplan/uiscale.md §6).
                 */
                static uint16_t percentOf(const GuiObject &object);

                /** @brief True if the client listens to @p object's @p event. */
                bool listens(const GuiObject &object, const char *event) const;

                /** @brief Chooses the menu item of @p window whose shortcut @p event is. @return True if one was. */
                bool shortcut(ClientWindow *window, const KeyEvent &event);

                /** @brief A shown modal window owned by window @p ownerId, or null. */
                ClientWindow *modalOver(uint32_t ownerId) const;

                /** @brief Theme icon @p name of @p side pixels, a copy kept while the connection lasts, or null. */
                const Icon *icon(StringView name, uint16_t side);

                /** @brief Its object @p id, or null. */
                GuiObject *find(uint32_t id) const;

                /** @brief The window @p object is in changed: laid out again after this round of requests. */
                void touched(ClientWindow *window);

                GuiApplication &application() { return *_app; }

                /** @brief True if its program may use the `SHELL` extension (`gui/shell-clients`). */
                bool shellAllowed() const { return _shellAllowed; }

                /** @brief Its objects, by id. */
                Span<GuiObject *const> objects() const { return _objects.span(); }

                /** @brief The connection's notifier (`Notification`), made the first time; null without the memory. */
                Notifier *notifier();

                uint32_t clipboardOwners[3] = {}; ///< The `Clipboard` object that copied onto each selection (0: none).
                /** @brief The connection's `Clipboard` objects, told `changed` (0: a free slot). */
                uint32_t clipboards[4] = {};

                /** @brief A drop on one of its widgets whose data is being read (`dropTypes`). */
                struct PendingDrop {
                                GuiConnection *connection = nullptr;
                                uint32_t       object = 0; ///< 0: the slot is free.
                                uint32_t       drag = 0;
                                int32_t        x = 0; ///< In the widget.
                                int32_t        y = 0;
                };
                static constexpr size_t MaxPendingDrops = 4;
                PendingDrop             pendingDrops[MaxPendingDrops]; ///< The loop's thread.

                /**
                 * @brief A key claimed for its `Shell` object (`grabKey`): kept with the connection,
                 *        as the window manager's claim is, so a claim outlives its object (its
                 *        keys then go nowhere, or to the next `Shell` object claiming the chord).
                 */
                struct KeyGrab {
                                GuiConnection *connection = nullptr; // null: the slot is free
                                uint32_t       object = 0;           // the Shell object told (0: none now)
                                uint8_t        usage = 0;
                                uint8_t        modifiers = 0;
                };
                KeyGrab keyGrabs[GuiApplication::MaxGrabs]; ///< The loop's thread.

        private:
                // A canvas surface asked for (canvasSurface()), on its caller's stack until `done`.
                struct SurfaceJob {
                                uint32_t                        canvas = 0;
                                const GuiOpener::SurfaceConfig *config = nullptr;
                                FileHandle::Ptr                 handle;
                                Error                           err = Error::Ok;
                                Semaphore                       done{1, 0};
                                SurfaceJob                     *next = nullptr;
                };

                GuiConnection(FileHandle::Ptr end, Stream *clientEnd, uint8_t slot, uint32_t display);
                ~GuiConnection();

                static void notifierTold(void *arg, Notifier &notifier, uint32_t id, Notifier::Event event,
                                         uint32_t action);
                static void loopMain(void *arg);
                static void readerMain(void *arg);
                static void drainDue(void *arg);
                static void endDue(void *arg);
                static void surfacesDue(void *arg);
                void        closeSurfaces(); // out of the registry, the jobs left refused

                void drain();
                void handle(ByteSpan message);
                void hello(GuiProtocol::Reader &body);
                void internNames(GuiProtocol::Reader &body);
                void nameOf(GuiProtocol::Reader &body);
                void create(GuiProtocol::Reader &body);
                void destroy(GuiProtocol::Reader &body);
                void set(GuiProtocol::Reader &body);
                void get(GuiProtocol::Reader &body);
                void call(GuiProtocol::Reader &body, uint16_t flags);
                void listen(GuiProtocol::Reader &body);
                void describe(GuiProtocol::Reader &body);
                void putImage(GuiProtocol::Reader &body);
                void putPixels(GuiProtocol::Reader &body);
                void sync();
                void layOut();
                void fail(GuiProtocol::ErrorCode code, uint32_t bad);
                void send();
                void stop();

                Error      add(GuiObject *object);
                void       remove(GuiObject *object); // with its children, the toolkit's side too
                bool       ownsId(uint32_t id) const { return (id & ~IdMask) == idBase(); }
                uint32_t   idBase() const { return uint32_t(_slot + 1) << 24; }

                static constexpr uint32_t IdMask = 0x00ffffffu;

                FileHandle::Ptr      _end;
                Stream              *_clientEnd;             // compared only (the stream pair's block outlives us)
                SurfaceJob          *_surfaceJobs = nullptr; // in order (the registry's lock)
                uint8_t              _slot;
                uint32_t             _display;
                String               _program{MemSpace::Psram};
                GuiApplication      *_app = nullptr;
                Notifier            *_notifier = nullptr; // made at the first notification shown
                Thread               _loop;
                Thread               _reader;
                Mutex                _lock;                     // _pending
                List<uint8_t>        _pending{MemSpace::Psram}; // whole requests, as read
                Semaphore            _room{1, 0};               // the loop took requests: the reader may read again
                Semaphore            _started{1, 0};            // start() is done with _loop: the loop may run
                // The reader's news to the loop: posts a full queue can't lose (a lost drain left
                // every request after it unanswered; a lost end, the loop running on).
                GuiApplication::Pending _drainDue;
                GuiApplication::Pending _endDue;
                std::atomic<bool>    _stopping{false};
                // ScreenShare objects' watches, a pair each (0 / -1: free): under the registry's lock.
                uint32_t             _shareObjects[MaxScreenShares] = {};
                int16_t              _shareWatches[MaxScreenShares] = {-1, -1, -1, -1};
                bool                 _helloDone = false;
                bool                 _shellAllowed = false;     // the program named by gui/shell-clients
                int32_t              _session = 0;              // its program's session (launch feedback)
                uint32_t             _sequence = 0;             // the request being run
                uint16_t             _opcode = 0;               // and its opcode
                List<GuiObject *>    _objects{MemSpace::Psram}; // sorted by id
                List<ClientWindow *> _dirty{MemSpace::Psram};
                List<uint8_t>        _out{MemSpace::Psram}; // answers not yet written

                struct KeptIcon {
                                String    name{MemSpace::Psram};
                                uint16_t  side = 0;
                                Icon      icon;
                                uint32_t *pixels = nullptr;
                };
                static constexpr size_t MaxIcons = 64;
                List<KeptIcon *>        _icons{MemSpace::Psram};
};

/**
 * @brief PutPixels into canvas @p object: @p width × @p height at (@p x, @p y), raw RGB565 (1) or
 *        run-length (2). @return 0, or the error code.
 */
GuiStatus guiPutPixels(GuiObject &object, int x, int y, int width, int height, uint32_t encoding, ByteSpan data);

/**
 * @brief Gives canvas @p object a surface (`CANVAS-SURFACE`) made as @p config says, replacing any
 *        it had. @return The program's handle to it, or `Invalid` (not a canvas, the size),
 *        `NotReady` (0 × 0 asked and the canvas has no size yet), `NoMem`.
 */
Result<FileHandle::Ptr> guiCanvasSurface(GuiObject &object, const GuiOpener::SurfaceConfig &config);

/** @brief Notification @p id of @p connection's notifier came to @p event (`activated`: @p action). */
void guiNotificationTold(GuiConnection &connection, uint32_t id, Notifier::Event event, uint32_t action);

/** @brief Widget object @p object made (by its class, a tool bar...): its hooks set (a right press). */
void guiWidgetMade(GuiObject &object);

/** @brief The class named @p name, or null. */
const GuiClass *guiClass(StringView name);

/** @brief @p cls's parent class, or null. */
const GuiClass *guiParent(const GuiClass *cls);

/** @brief The property named @p atom of @p cls or its parents, or null. */
const GuiProperty *guiProperty(const GuiClass *cls, uint32_t atom);

/** @brief The method named @p atom of @p cls or its parents, or null. */
const GuiMethod *guiMethod(const GuiClass *cls, uint32_t atom);

/** @brief The event named @p atom of @p cls or its parents, or null. */
const GuiEvent *guiEvent(const GuiClass *cls, uint32_t atom);

/** @brief True if @p atom is one of @p property's names (or it has no list of names). */
bool guiAllowed(const GuiProperty &property, uint32_t atom);

/** @brief The schema's tables, whole (`Describe`). */
Span<const GuiProperty> guiProperties();
Span<const GuiMethod>   guiMethods();
Span<const GuiEvent>    guiEvents();

BMDS_NAMESPACE_END
