/**
 * @file      guitest.c
 * @copyright Jason Howard. All rights reserved.
 *
 * SPDX-License-Identifier: MIT
 * See LICENSE file in the project root folder for license information.
 *
 * guitest: the GUI service's board test (devplan/guiprograms.md §10, 2f). Run on the board with a
 * display; it opens one window for a moment. Checks Describe for every class, the error each bad
 * request gets, events from methods (a button's click), what a client's own change doesn't tell
 * back, containers letting go of children (tabs, a splitter, a menu, a menu bar), a one-shot
 * timer, images (shown by widgets and outliving their objects while shown), a canvas's pixels,
 * a chat view's properties and methods (its events are the user's: guigallery's Chat tab), tabs'
 * badges, attention, close buttons and places for up to 256 pages and a tree's marks (their events
 * the user's too: guigallery's Tabs tab), a line edit's cursor and taken keys, finding in a chat
 * view, a list's menu and a line's pasted lines described (their events the user's: guigallery's
 * Chat and Lists tabs), an input method's news and typing, and many objects made and destroyed.
 * Prints "guitest: ok", or each failure and exits 1.
 */

#include <bmds/guiclasses.h>

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <bmds/sys.h>

static int failures;

#define CHECK(cond)                                                                                                    \
        do {                                                                                                           \
                if (!(cond)) {                                                                                         \
                        printf("guitest: %s:%d: %s\n", __FILE__, __LINE__, #cond);                                     \
                        ++failures;                                                                                    \
                }                                                                                                      \
        } while (0)

// The errors the service reported, counted; the last one kept.
static uint32_t errorCount, lastCode, lastOpcode;

static void onError(void *arg, const bmds_gui_error_t *e) {
        (void)arg;
        ++errorCount;
        lastCode = e->code;
        lastOpcode = e->opcode;
        return;
}

// Every error so far has come: none since the last look, or exactly one of @p code.
static void expectErrors(bmds_gui_t *gui, uint32_t code, int line) {
        bmds_gui_sync(gui);
        const int ok = code == 0 ? errorCount == 0 : errorCount == 1 && lastCode == code;
        if (!ok) {
                printf("guitest: line %d: wanted %s, got %u error(s), the last %s (opcode %u)\n", line,
                       code == 0 ? "no error" : bmds_gui_error_name(code), (unsigned)errorCount,
                       errorCount != 0 ? bmds_gui_error_name(lastCode) : "-", (unsigned)lastOpcode);
                ++failures;
        }
        errorCount = 0;
        return;
}
#define EXPECT(code) expectErrors(gui, code, __LINE__)
#define EXPECT_NONE() expectErrors(gui, 0, __LINE__)

static uint32_t u32At(const uint8_t *p) {
        return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

// Class @p name's description: its parent, whether it can be made, and whether it has entry
// @p entry (a property, method or event, by @p section: 0, 1, 2) of tag @p tag (the property's;
// the method's result; the event's first value; ~0: any). @return 0, or -1 (no such class).
static int describe(bmds_gui_t *gui, const char *name, uint32_t *parent, uint32_t *creatable, int section,
                    const char *entry, uint32_t tag, int *found) {
        const uint8_t *b = NULL;
        uint32_t       n = 0;
        if (bmds_gui_describe(gui, bmds_gui_atom(gui, name), &b, &n) != 0) return -1;
        const uint32_t want = entry != NULL ? bmds_gui_atom(gui, entry) : 0;
        uint32_t       at = 0;
        *found = 0;
#define NEXT() (at + 4 <= n ? (at += 4, u32At(b + at - 4)) : (at = n + 1, 0u))
        *parent = NEXT();
        *creatable = NEXT();
        for (int s = 0; s < 3 && at <= n; ++s) {
                const uint32_t count = NEXT();
                for (uint32_t i = 0; i < count && at <= n; ++i) {
                        const uint32_t atom = NEXT();
                        uint32_t       first = NEXT(); // a property's tag; a method's result; an event's default
                        if (s == 0) {
                                (void)NEXT(); // flags
                        } else {
                                const uint32_t values = NEXT();
                                uint32_t       firstValue = ~0u;
                                for (uint32_t v = 0; v < values; ++v) {
                                        const uint32_t t = NEXT();
                                        if (v == 0) firstValue = t;
                                }
                                if (s == 2) first = firstValue;
                        }
                        if (s == section && atom == want && (tag == ~0u || first == tag)) *found = 1;
                }
        }
#undef NEXT
        return at <= n ? 0 : -1;
}

// The window the tests run in: its own events (resized when shown, activated) are skipped.
static uint32_t testWindow;

// The next event within @p ms that isn't the window's own, in @p out. @return 1, or 0 (none).
static int nextEvent(bmds_gui_t *gui, bmds_gui_event_t *out, int ms) {
        for (;;) {
                if (bmds_gui_next_event(gui, out, ms) != 1) return 0;
                if (out->source != testWindow) return 1;
        }
}

// The next event within @p ms, if it is @p name from @p source. @return 1, or 0.
static int nextEventIs(bmds_gui_t *gui, uint32_t source, const char *name, int ms) {
        bmds_gui_event_t e;
        if (nextEvent(gui, &e, ms) != 1) return 0;
        return e.source == source && bmds_gui_event_is(gui, &e, name);
}

static void describeAll(bmds_gui_t *gui) {
        // Every class, and whether it can be made (the bases can't).
        static const struct {
                        const char *name;
                        int         creatable;
        } classes[] = {
                {"Widget", 0},      {"Window", 1},   {"Box", 1},         {"Label", 1},       {"Button", 1},
                {"LineEdit", 1},    {"CheckBox", 1}, {"NumberField", 1}, {"Slider", 1},      {"ComboBox", 1},
                {"ProgressBar", 1}, {"Spacer", 1},   {"Form", 1},        {"FormSection", 1}, {"FormRow", 1},
                {"Splitter", 1},    {"Tabs", 1},     {"TabPage", 1},     {"ToolBar", 1},     {"ToolButton", 1},
                {"StatusBar", 1},   {"ItemView", 0}, {"ListView", 1},    {"DetailsView", 1}, {"IconView", 1},
                {"TreeView", 1},    {"TextEdit", 1}, {"CodeEdit", 1},    {"Terminal", 1},    {"MenuBar", 1},
                {"Menu", 1},        {"MenuItem", 1}, {"MessageBox", 1},  {"FileDialog", 1},  {"ColorDialog", 1},
                {"Timer", 1},       {"Image", 1},    {"Canvas", 1},      {"FontDialog", 1},  {"FontButton", 1},
                {"ChatView", 1},
        };
        uint32_t parent = 0, creatable = 0;
        int      found = 0;
        for (size_t i = 0; i < sizeof(classes) / sizeof(classes[0]); ++i) {
                const int r = describe(gui, classes[i].name, &parent, &creatable, 0, NULL, 0, &found);
                if (r != 0 || creatable != (uint32_t)classes[i].creatable)
                        printf("guitest: Describe %s: %s\n", classes[i].name, r != 0 ? "failed" : "creatable wrong");
                CHECK(r == 0 && creatable == (uint32_t)classes[i].creatable);
        }
        // Entries: a property's tag, a method, an event's value; the parents.
        CHECK(describe(gui, "Window", &parent, &creatable, 0, "title", BMDS_GUI_STRING, &found) == 0 && found);
        CHECK(parent == 0);
        CHECK(describe(gui, "Window", &parent, &creatable, 1, "show", ~0u, &found) == 0 && found);
        CHECK(describe(gui, "Window", &parent, &creatable, 2, "resized", BMDS_GUI_INT, &found) == 0 && found);
        CHECK(describe(gui, "TabPage", &parent, &creatable, 0, "title", BMDS_GUI_STRING, &found) == 0 && found);
        CHECK(parent == bmds_gui_atom(gui, "Box"));
        CHECK(describe(gui, "LineEdit", &parent, &creatable, 2, "accepted", BMDS_GUI_STRING, &found) == 0 && found);
        CHECK(parent == bmds_gui_atom(gui, "Widget"));
        CHECK(describe(gui, "StatusBar", &parent, &creatable, 1, "addField", BMDS_GUI_INT, &found) == 0 && found);
        // A name that isn't a class.
        CHECK(describe(gui, "NoSuchClass", &parent, &creatable, 0, NULL, 0, &found) != 0);
        EXPECT(BMDS_GUI_BAD_CLASS);
        return;
}

static void badRequests(bmds_gui_t *gui, uint32_t window) {
        // A class that isn't one; a widget with no window; a window inside a window.
        bmds_gui_create(gui, bmds_gui_new_id(gui), bmds_gui_atom(gui, "NoSuchClass"), 0, NULL, 0);
        EXPECT(BMDS_GUI_BAD_CLASS);
        CHECK(bmds_label_new(gui, 0) != 0);
        EXPECT(BMDS_GUI_BAD_MATCH);
        CHECK(bmds_window_new(gui, window) != 0);
        EXPECT(BMDS_GUI_BAD_MATCH);
        // A value not among a property's names; a write-only property read; a name not its.
        const uint32_t box = bmds_gui_new(gui, "Box", window);
        bmds_box_set_direction(gui, box, "sideways");
        EXPECT(BMDS_GUI_BAD_VALUE);
        bmds_gui_value_t v;
        CHECK(bmds_gui_get_named(gui, box, "spacing", &v) != 0);
        EXPECT(BMDS_GUI_BAD_ACCESS);
        bmds_gui_set_named(gui, box, "noSuchProperty", bmds_gui_int(1));
        EXPECT(BMDS_GUI_BAD_NAME);
        // A method with the wrong arguments; an id that isn't one.
        const bmds_gui_value_t extra = bmds_gui_int(1);
        bmds_gui_call_named(gui, window, "show", &extra, 1, NULL);
        EXPECT(BMDS_GUI_BAD_VALUE);
        bmds_gui_destroy(gui, bmds_gui_new_id(gui));
        EXPECT(BMDS_GUI_BAD_ID);
        // Menus: a bar in a box, an item in a window, a popup before its window is shown.
        CHECK(bmds_menu_bar_new(gui, box) != 0);
        EXPECT(BMDS_GUI_BAD_MATCH);
        CHECK(bmds_menu_item_new(gui, window) != 0);
        EXPECT(BMDS_GUI_BAD_MATCH);
        const uint32_t popup = bmds_menu_new(gui, window);
        bmds_menu_popup(gui, popup, 10, 10);
        EXPECT(BMDS_GUI_BAD_ACCESS);
        // A shortcut that isn't one; a timer faster than allowed.
        const uint32_t item = bmds_menu_item_new(gui, popup);
        bmds_menu_item_set_shortcut(gui, item, "Ctrl+Nonsense");
        EXPECT(BMDS_GUI_BAD_VALUE);
        bmds_menu_item_set_shortcut(gui, item, "Ctrl+Shift+F5");
        EXPECT_NONE();
        const uint32_t timer = bmds_gui_new(gui, "Timer", 0);
        bmds_timer_set_interval(gui, timer, 1);
        EXPECT(BMDS_GUI_BAD_VALUE);
        bmds_gui_destroy(gui, timer);
        bmds_gui_destroy(gui, popup);
        bmds_gui_destroy(gui, box);
        EXPECT_NONE();
        return;
}

static void events(bmds_gui_t *gui, uint32_t window) {
        // A method's event: a button clicked.
        const uint32_t button = bmds_button_new(gui, window);
        bmds_button_click(gui, button);
        CHECK(nextEventIs(gui, button, BMDS_GUI_BUTTON_CLICKED, 1000));
        // Turned off, it isn't sent.
        const uint32_t clicked = bmds_gui_atom(gui, BMDS_GUI_BUTTON_CLICKED);
        bmds_gui_listen(gui, button, &clicked, 1, 0);
        bmds_button_click(gui, button);
        bmds_gui_event_t e;
        CHECK(nextEvent(gui, &e, 200) == 0);
        // The client's own changes aren't told back: a list's current row, a text set.
        const uint32_t           list = bmds_list_view_new(gui, window);
        static const char *const rows[] = {"one", "two", "three"};
        bmds_item_view_set_items(gui, list, rows, 3);
        bmds_item_view_set_current(gui, list, 1);
        const uint32_t edit = bmds_text_edit_new(gui, window);
        bmds_text_edit_set_text(gui, edit, "hello");
        CHECK(nextEvent(gui, &e, 200) == 0);
        bmds_gui_value_t v;
        CHECK(bmds_item_view_get_current(gui, list, &v) == 0 && v.number == 1);
        CHECK(bmds_text_edit_get_text(gui, edit, &v) == 0 && v.length == 5 && memcmp(v.text, "hello", 5) == 0);
        CHECK(bmds_text_edit_get_modified(gui, edit, &v) == 0 && v.number == 0);
        // A row removed before the current one moves it: told.
        const bmds_gui_value_t first = bmds_gui_int(0);
        bmds_gui_call_named(gui, list, "removeItem", &first, 1, NULL);
        CHECK(nextEventIs(gui, list, BMDS_GUI_ITEM_VIEW_CURRENT_CHANGED, 1000));
        // A one-shot timer fires once.
        const uint32_t timer = bmds_gui_new(gui, "Timer", 0);
        bmds_timer_set_interval(gui, timer, 50);
        bmds_timer_set_repeat(gui, timer, 0);
        bmds_timer_start(gui, timer);
        CHECK(nextEventIs(gui, timer, BMDS_GUI_TIMER_TIMEOUT, 1000));
        CHECK(nextEvent(gui, &e, 300) == 0);
        CHECK(bmds_timer_get_active(gui, timer, &v) == 0 && v.number == 0);
        bmds_gui_destroy(gui, timer);
        bmds_gui_destroy(gui, edit);
        bmds_gui_destroy(gui, list);
        bmds_gui_destroy(gui, button);
        EXPECT_NONE();
        return;
}

static void containers(bmds_gui_t *gui, uint32_t window) {
        // Tabs take pages only; a splitter two sides; each lets go of a child that goes.
        const uint32_t tabs = bmds_tabs_new(gui, window);
        const uint32_t p1 = bmds_tab_page_new(gui, tabs), p2 = bmds_tab_page_new(gui, tabs);
        bmds_tab_page_set_title(gui, p1, "One");
        bmds_tab_page_set_title(gui, p2, "Two");
        CHECK(bmds_label_new(gui, tabs) != 0);
        EXPECT(BMDS_GUI_BAD_MATCH);
        const uint32_t split = bmds_splitter_new(gui, p2);
        const uint32_t s1 = bmds_label_new(gui, split);
        bmds_label_new(gui, split);
        CHECK(bmds_label_new(gui, split) != 0);
        EXPECT(BMDS_GUI_BAD_MATCH);
        bmds_gui_destroy(gui, p1);
        bmds_gui_destroy(gui, s1);
        bmds_label_new(gui, split); // a side again
        bmds_gui_value_t v;
        CHECK(bmds_tabs_get_current(gui, tabs, &v) == 0 && v.number == 0);
        EXPECT_NONE();
        // A menu bar and its menus, a submenu and items, taken apart while shown.
        const uint32_t bar = bmds_menu_bar_new(gui, window);
        const uint32_t file = bmds_menu_new(gui, bar);
        bmds_menu_set_title(gui, file, "&File");
        const uint32_t more = bmds_menu_new(gui, file);
        bmds_menu_set_title(gui, more, "&More");
        bmds_menu_item_set_text(gui, bmds_menu_item_new(gui, more), "Deep");
        bmds_menu_add_separator(gui, file);
        bmds_menu_item_set_text(gui, bmds_menu_item_new(gui, file), "&Quit");
        bmds_gui_sync(gui);
        bmds_gui_destroy(gui, more);
        bmds_gui_destroy(gui, file);
        bmds_gui_destroy(gui, bar);
        bmds_gui_destroy(gui, tabs);
        EXPECT_NONE();
        return;
}

// Images: their pixels by PutImage, shown by buttons, windows, menus and rows, outliving their
// objects while shown.
static void images(bmds_gui_t *gui, uint32_t window) {
        static uint32_t pixels[16 * 16];
        for (int i = 0; i < 16 * 16; ++i) pixels[i] = 0xff000000u | (uint32_t)(i * 0x010203);
        const uint32_t image = bmds_gui_new(gui, "Image", 0);
        CHECK(bmds_gui_put_image(gui, image, 16, 16, pixels) == 0);
        bmds_gui_value_t v;
        CHECK(bmds_image_get_width(gui, image, &v) == 0 && v.number == 16);
        CHECK(bmds_image_get_height(gui, image, &v) == 0 && v.number == 16);
        EXPECT_NONE();
        // Too big; not an image; an image without pixels yet; an image under a window.
        static uint32_t row[600];
        bmds_gui_put_image(gui, image, 600, 1, row);
        EXPECT(BMDS_GUI_BAD_VALUE);
        const uint32_t label = bmds_label_new(gui, window);
        bmds_gui_put_image(gui, label, 16, 16, pixels);
        EXPECT(BMDS_GUI_BAD_MATCH);
        const uint32_t empty = bmds_gui_new(gui, "Image", 0);
        const uint32_t button = bmds_button_new(gui, window);
        bmds_button_set_icon_image(gui, button, empty);
        EXPECT(BMDS_GUI_BAD_MATCH);
        bmds_button_set_icon_image(gui, button, label);
        EXPECT(BMDS_GUI_BAD_MATCH);
        CHECK(bmds_gui_new(gui, "Image", window) != 0);
        EXPECT(BMDS_GUI_BAD_MATCH);
        // Shown by a button, the window, a menu item and list rows; then destroyed while shown.
        bmds_button_set_icon_image(gui, button, image);
        bmds_window_set_icon_image(gui, window, image);
        CHECK(bmds_button_get_icon_image(gui, button, &v) == 0 && v.number == image);
        const uint32_t popup = bmds_menu_new(gui, window);
        bmds_menu_item_set_icon_image(gui, bmds_menu_item_new(gui, popup), image);
        const uint32_t           list = bmds_list_view_new(gui, window);
        static const char *const rows[] = {"a", "b", "c"};
        bmds_item_view_set_items(gui, list, rows, 3);
        for (int i = 0; i < 3; ++i) bmds_item_view_set_icon_image(gui, list, i, image);
        EXPECT_NONE();
        bmds_gui_destroy(gui, image);
        CHECK(bmds_gui_put_image(gui, image, 16, 16, pixels) == 0);
        EXPECT(BMDS_GUI_BAD_ID); // its id is free at once
        const bmds_gui_value_t first = bmds_gui_int(0);
        bmds_gui_call_named(gui, list, "removeItem", &first, 1, NULL);
        bmds_item_view_clear(gui, list);
        bmds_gui_destroy(gui, list);
        bmds_gui_destroy(gui, popup);
        bmds_window_set_icon_image(gui, window, 0);
        bmds_gui_destroy(gui, button);
        bmds_gui_destroy(gui, empty);
        bmds_gui_destroy(gui, label);
        EXPECT_NONE();
        // A big one, in pieces (512 × 512: 8 pieces).
        static uint32_t big[512 * 512];
        const uint32_t  large = bmds_gui_new(gui, "Image", 0);
        CHECK(bmds_gui_put_image(gui, large, 512, 512, big) == 0);
        CHECK(bmds_image_get_width(gui, large, &v) == 0 && v.number == 512);
        bmds_gui_destroy(gui, large);
        EXPECT_NONE();
        return;
}

// A canvas: its size told when laid out, pixels raw and run-length coded, a rectangle outside
// its picture dropped.
static void canvasTest(bmds_gui_t *gui, uint32_t window) {
        const uint32_t c = bmds_canvas_new(gui, window);
        bmds_canvas_set_preferred_width(gui, c, 64);
        bmds_canvas_set_preferred_height(gui, c, 48);
        bmds_gui_event_t e;
        int              sized = 0;
        while (!sized && nextEvent(gui, &e, 1000) == 1)
                sized = e.source == c && bmds_gui_event_is(gui, &e, BMDS_GUI_CANVAS_RESIZED) && e.count == 2 &&
                        e.values[0].number > 0 && e.values[1].number > 0;
        CHECK(sized);
        bmds_gui_value_t v;
        CHECK(bmds_canvas_get_width(gui, c, &v) == 0 && v.number > 0);
        static uint16_t pixels[32 * 32];
        for (int i = 0; i < 32 * 32; ++i) pixels[i] = (uint16_t)(i * 37); // varied: sent raw
        CHECK(bmds_gui_put_pixels(gui, c, 0, 0, 32, 32, pixels, 32) == 0);
        for (int i = 0; i < 32 * 32; ++i) pixels[i] = 0xf800; // one colour: run-length coded
        CHECK(bmds_gui_put_pixels(gui, c, 8, 8, 32, 32, pixels, 32) == 0);
        CHECK(bmds_gui_put_pixels(gui, c, 10000, 10000, 32, 32, pixels, 32) == 0); // outside: dropped
        CHECK(bmds_gui_put_pixels(gui, c, -16, -16, 32, 32, pixels, 32) == 0);     // partly: cut
        EXPECT_NONE();
        const uint32_t label = bmds_label_new(gui, window);
        bmds_gui_put_pixels(gui, label, 0, 0, 32, 32, pixels, 32);
        EXPECT(BMDS_GUI_BAD_MATCH);
        bmds_gui_destroy(gui, label);
        bmds_gui_destroy(gui, c);
        EXPECT_NONE();
        return;
}

// A canvas laid out at about 64 x 48 (its resized event waited for).
static uint32_t sizedCanvas(bmds_gui_t *gui, uint32_t window, uint32_t *width, uint32_t *height) {
        const uint32_t c = bmds_canvas_new(gui, window);
        bmds_canvas_set_preferred_width(gui, c, 64);
        bmds_canvas_set_preferred_height(gui, c, 48);
        bmds_gui_event_t e;
        int              sized = 0;
        while (!sized && nextEvent(gui, &e, 1000) == 1)
                sized = e.source == c && bmds_gui_event_is(gui, &e, BMDS_GUI_CANVAS_RESIZED) && e.count == 2 &&
                        e.values[0].number > 0 && e.values[1].number > 0;
        CHECK(sized);
        bmds_gui_value_t v;
        CHECK(bmds_canvas_get_width(gui, c, &v) == 0);
        *width = (uint32_t)v.number;
        CHECK(bmds_canvas_get_height(gui, c, &v) == 0);
        *height = (uint32_t)v.number;
        return c;
}

static int surfaceInfo(int fd, bmds_surface_info_t *info) {
        memset(info, 0, sizeof(*info));
        info->size = sizeof(*info);
        return bmds_surface_control(fd, BMDS_SURFACE_INFO, info, sizeof(*info));
}

// One frame: a buffer taken, its top half filled by the CPU and its bottom by the 2D-DMA, presented.
static int frame(int fd, uint32_t width, uint32_t height, uint16_t top, uint16_t bottom) {
        const int32_t index = bmds_surface_acquire(fd, 1000);
        if (index < 0) return index;
        bmds_surface_buffer_t b = {sizeof(b), (uint32_t)index, NULL, 0};
        int32_t               r = bmds_surface_buffer(fd, &b);
        if (r < 0) return r;
        for (uint32_t y = 0; y < height / 2; ++y) {
                uint16_t *row = (uint16_t *)((uint8_t *)b.pixels + y * b.stride);
                for (uint32_t x = 0; x < width; ++x) row[x] = top;
        }
        bmds_surface_piece_t piece = {0, (int32_t)(height / 2), width, height - height / 2, 0, 0};
        bmds_surface_blit_t  bl = {sizeof(bl), (uint32_t)index, BMDS_BLIT_FILL, bottom, 1, &piece};
        r = bmds_surface_control(fd, BMDS_SURFACE_BLIT, &bl, sizeof(bl));
        if (r < 0) return r;
        bmds_surface_present_t p = {sizeof(p), (uint32_t)index, NULL, 0};
        r = bmds_surface_present(fd, &p);
        return r < 0 ? r : 0;
}

// CANVAS-SURFACE: a canvas's swap chain, drawn and presented as a game's (local connections).
static void canvasSurfaceTest(bmds_gui_t *gui, uint32_t window) {
        CHECK(bmds_gui_has_extension(gui, "CANVAS-SURFACE") == 1);
        uint32_t       width = 0, height = 0;
        const uint32_t c = sizedCanvas(gui, window, &width, &height);
        const int      fd = bmds_gui_canvas_surface_open(gui, c, NULL); // the canvas's size, RGB565
        CHECK(fd >= 0);
        bmds_surface_info_t info;
        CHECK(surfaceInfo(fd, &info) == 0 && info.shown == 1 && info.picture_width == width &&
              info.picture_height == height && info.presents == 0);
        bmds_surface_buffer_t b = {sizeof(b), 0, NULL, 0};
        CHECK(bmds_surface_buffer(fd, &b) == 0 && b.pixels != NULL && b.stride == width * 2);
        for (int i = 0; i < 10; ++i) CHECK(frame(fd, width, height, (uint16_t)(0x001f << (i % 3)), 0x07e0) == 0);
        CHECK(surfaceInfo(fd, &info) == 0 && info.presents == 10);
        // A window's: no title, palette or pointer mode; no events.
        CHECK(bmds_surface_control(fd, BMDS_SURFACE_TITLE, "x", 1) == -BMDS_EINVAL);
        uint32_t mode = BMDS_POINTER_HIDDEN;
        CHECK(bmds_surface_control(fd, BMDS_SURFACE_POINTER, &mode, sizeof(mode)) == -BMDS_EINVAL);

        // Another, its size given, in BGR24 with 3 buffers: the canvas shows it instead.
        bmds_surface_config_t config = {sizeof(config), 32, 16, BMDS_PIXEL_BGR24, 3, 0, 0, 0, NULL};
        const int             fd2 = bmds_gui_canvas_surface_open(gui, c, &config);
        CHECK(fd2 >= 0);
        CHECK(surfaceInfo(fd2, &info) == 0 && info.shown == 1 && info.picture_width == 32 && info.picture_height == 16);
        CHECK(surfaceInfo(fd, &info) == 0 && info.shown == 0); // replaced: presents still work
        CHECK(frame(fd, width, height, 0xffff, 0) == 0);
        const int32_t index = bmds_surface_acquire(fd2, 1000);
        CHECK(index >= 0);
        bmds_surface_present_t p = {sizeof(p), (uint32_t)index, NULL, 0};
        CHECK(bmds_surface_present(fd2, &p) >= 0);
        CHECK(bmds_surface_present(fd2, &p) == -BMDS_EINVAL); // presented already: not the program's

        // Refused: a palette's format, half a size, too big, not a canvas, no such object.
        config.format = BMDS_PIXEL_L8;
        CHECK(bmds_gui_canvas_surface_open(gui, c, &config) == -1 && errno == EINVAL);
        config.format = BMDS_PIXEL_RGB565;
        config.width = 0;
        CHECK(bmds_gui_canvas_surface_open(gui, c, &config) == -1 && errno == EINVAL);
        config.width = BMDS_SURFACE_MAX_SIDE + 4;
        CHECK(bmds_gui_canvas_surface_open(gui, c, &config) == -1 && errno == EINVAL);
        const uint32_t label = bmds_label_new(gui, window);
        CHECK(bmds_gui_canvas_surface_open(gui, label, NULL) == -1 && errno == EINVAL);
        CHECK(bmds_gui_canvas_surface_open(gui, (c & 0xff000000u) | 0xfffff0u, NULL) == -1 && errno == ENOENT);
        CHECK(bmds_gui_canvas_surface(-1, c, NULL) == -BMDS_EBADF);
        CHECK(bmds_gui_canvas_surface(1, c, NULL) == -BMDS_ENOTTY); // stdout: not a GUI connection
        bmds_gui_destroy(gui, label);

        // The canvas going first: the fd still presents, shown nowhere.
        bmds_gui_destroy(gui, c);
        CHECK(bmds_gui_sync(gui) == 0);
        CHECK(surfaceInfo(fd2, &info) == 0 && info.shown == 0);
        CHECK(frame(fd, width, height, 0, 0) == 0);
        close(fd);
        close(fd2);

        // The fd going first: the canvas keeps the last picture until it goes.
        const uint32_t c2 = sizedCanvas(gui, window, &width, &height);
        const int      fd3 = bmds_gui_canvas_surface_open(gui, c2, NULL);
        CHECK(fd3 >= 0 && frame(fd3, width, height, 0xf800, 0x001f) == 0);
        close(fd3);
        CHECK(bmds_gui_sync(gui) == 0);
        bmds_gui_destroy(gui, c2);
        EXPECT_NONE();
        return;
}

// The next event @p name from @p source within @p ms (others skipped), in @p out. @return 1, or 0.
static int waitFor(bmds_gui_t *gui, uint32_t source, const char *name, int ms, bmds_gui_event_t *out) {
        while (nextEvent(gui, out, ms) == 1)
                if (out->source == source && bmds_gui_event_is(gui, out, name)) return 1;
        return 0;
}

// @p clip's paste of @p type from @p selection, waited for: its bytes in @p out (NUL-ended, at most
// @p max), its length returned; or -1 (pasteFailed: its reason's atom in @p why), -2 (no answer).
static int pasteOf(bmds_gui_t *gui, uint32_t clip, const char *selection, const char *type, char *out, size_t max,
                   uint32_t *why) {
        bmds_clipboard_paste(gui, clip, selection, type);
        bmds_gui_event_t e;
        while (nextEvent(gui, &e, 3000) == 1) {
                if (e.source != clip) continue;
                if (bmds_gui_event_is(gui, &e, BMDS_GUI_CLIPBOARD_PASTED) && e.count == 3) {
                        const size_t n = e.values[2].length < max - 1 ? e.values[2].length : max - 1;
                        memcpy(out, e.values[2].text, n);
                        out[n] = '\0';
                        return (int)e.values[2].length;
                }
                if (bmds_gui_event_is(gui, &e, BMDS_GUI_CLIPBOARD_PASTE_FAILED) && e.count == 3) {
                        if (why != NULL) *why = (uint32_t)e.values[2].number;
                        return -1;
                }
        }
        return -2;
}

// The clipboard (CLIPBOARD): copies and pastes between two connections, offers answered on
// request, losses, refusals. The user's clipboard text is put back after.
static void clipboardTest(bmds_gui_t *gui) {
        CHECK(bmds_gui_has_extension(gui, "CLIPBOARD") == 1);
        bmds_gui_t *other = bmds_gui_connect(NULL);
        CHECK(other != NULL);
        if (other == NULL) return;
        bmds_gui_on_error(other, onError, NULL);
        const uint32_t a = bmds_clipboard_new(gui, 0), b = bmds_clipboard_new(other, 0);
        static char    saved[2][4096], got[256];
        int            savedLength[2];
        uint32_t       why = 0;
        savedLength[0] = pasteOf(other, b, "clipboard", "text", saved[0], sizeof(saved[0]), NULL);
        savedLength[1] = pasteOf(other, b, "primary", "text", saved[1], sizeof(saved[1]), NULL);

        // Text copied by one, pasted by the other; every Clipboard object told of the change.
        bmds_clipboard_copy_text(gui, a, "clipboard", "hello, clipboard");
        bmds_gui_sync(gui);
        bmds_gui_event_t e;
        CHECK(waitFor(other, b, BMDS_GUI_CLIPBOARD_CHANGED, 3000, &e) && e.count == 1 &&
              e.values[0].number == bmds_gui_atom(other, "clipboard"));
        bmds_gui_value_t v;
        CHECK(bmds_clipboard_owns(gui, a, "clipboard", &v) == 0 && v.number == 1);
        CHECK(bmds_clipboard_types(other, b, "clipboard", &v) == 0 && v.count == 1);
        CHECK(pasteOf(other, b, "clipboard", "text/plain", got, sizeof(got), NULL) == 16 &&
              strcmp(got, "hello, clipboard") == 0);
        CHECK(pasteOf(other, b, "clipboard", "image/png", got, sizeof(got), &why) == -1 &&
              why == bmds_gui_atom(other, "notOffered"));

        // An offer answered on request, its bytes any (a NUL among them), in two pieces.
        const char *types[] = {"application/x-guitest", "text"};
        bmds_clipboard_offer(gui, a, "primary", types, 2);
        bmds_gui_sync(gui);
        bmds_clipboard_paste(other, b, "primary", "application/x-guitest");
        bmds_gui_flush(other);
        CHECK(waitFor(gui, a, BMDS_GUI_CLIPBOARD_REQUESTED, 3000, &e) && e.count == 3 &&
              e.values[1].number == bmds_gui_atom(gui, "primary") && e.values[2].length == 21 &&
              memcmp(e.values[2].text, "application/x-guitest", 21) == 0);
        const int32_t request = (int32_t)e.values[0].number;
        bmds_clipboard_answer(gui, a, request, "ab\0", 3);
        bmds_clipboard_answer(gui, a, request, "cd", 2);
        bmds_clipboard_finish(gui, a, request);
        bmds_gui_flush(gui);
        CHECK(waitFor(other, b, BMDS_GUI_CLIPBOARD_PASTED, 3000, &e) && e.count == 3 &&
              e.values[2].tag == BMDS_GUI_BYTES && e.values[2].length == 5 &&
              memcmp(e.values[2].text, "ab\0cd", 5) == 0);
        bmds_clipboard_finish(gui, a, request); // finished already
        EXPECT(BMDS_GUI_BAD_VALUE);
        // Its own offer pasted: it has it.
        CHECK(pasteOf(gui, a, "primary", "text", got, sizeof(got), &why) == -1 && why == bmds_gui_atom(gui, "own"));

        // Copied over by the other: lost.
        bmds_clipboard_copy_text(other, b, "primary", "mine now");
        bmds_gui_flush(other);
        CHECK(waitFor(gui, a, BMDS_GUI_CLIPBOARD_LOST, 3000, &e) && e.count == 1 &&
              e.values[0].number == bmds_gui_atom(gui, "primary"));
        CHECK(bmds_clipboard_owns(gui, a, "primary", &v) == 0 && v.number == 0);
        CHECK(pasteOf(gui, a, "primary", "text", got, sizeof(got), NULL) == 8 && strcmp(got, "mine now") == 0);

        // Cleared by its owner only; empty pastes fail.
        bmds_clipboard_clear(other, b, "clipboard"); // not its copy: left
        CHECK(bmds_clipboard_types(other, b, "clipboard", &v) == 0 && v.count == 1);
        bmds_clipboard_clear(gui, a, "clipboard");
        bmds_gui_sync(gui);
        CHECK(bmds_clipboard_types(other, b, "clipboard", &v) == 0 && v.count == 0);
        CHECK(pasteOf(other, b, "clipboard", "text", got, sizeof(got), &why) == -1 &&
              why == bmds_gui_atom(other, "empty"));

        // An offer goes with its object.
        bmds_clipboard_offer(gui, a, "clipboard", types, 2);
        bmds_gui_destroy(gui, a);
        bmds_gui_sync(gui);
        CHECK(bmds_clipboard_types(other, b, "clipboard", &v) == 0 && v.count == 0);

        // Refused: a selection that isn't one, no types, an unknown request.
        const uint32_t c = bmds_clipboard_new(gui, 0);
        bmds_clipboard_copy_text(gui, c, "drag", "x");
        EXPECT(BMDS_GUI_BAD_VALUE);
        bmds_clipboard_offer(gui, c, "clipboard", types, 0);
        EXPECT(BMDS_GUI_BAD_VALUE);
        bmds_clipboard_answer(gui, c, 12345, "x", 1);
        EXPECT(BMDS_GUI_BAD_VALUE);

        // The user's text back (or nothing, as it was).
        for (int i = 0; i < 2; ++i) {
                const char *selection = i == 0 ? "clipboard" : "primary";
                if (savedLength[i] >= 0)
                        bmds_clipboard_copy_text(other, b, selection, saved[i]);
                else
                        bmds_clipboard_clear(other, b, selection); // only if its copy is there
        }
        bmds_gui_sync(other);
        bmds_gui_destroy(gui, c);
        EXPECT_NONE();
        bmds_gui_close(other);
        // The changes told to its objects since (Clipboard.changed): not the later tests' events.
        while (nextEvent(gui, &e, 200) == 1) continue;
        return;
}

// Drops (dropTypes): set and read back, refused when not types. (A drop itself needs a drag:
// tried by hand in the gallery.)
static void dropTypesTest(bmds_gui_t *gui, uint32_t window) {
        const uint32_t    label = bmds_label_new(gui, window);
        const char *const types[] = {"text/uri-list", "text/plain;charset=utf-8"};
        bmds_widget_set_drop_types(gui, label, types, 2);
        bmds_gui_value_t v, item;
        CHECK(bmds_widget_get_drop_types(gui, label, &v) == 0 && v.count == 2 &&
              bmds_gui_list_item(&v, 1, &item) == 0 && item.length == 24 &&
              memcmp(item.text, "text/plain;charset=utf-8", 24) == 0);
        const char *const bad[] = {"not a type"};
        bmds_widget_set_drop_types(gui, label, bad, 1);
        EXPECT(BMDS_GUI_BAD_VALUE);
        bmds_widget_set_drop_types(gui, label, NULL, 0); // none: takes no drops
        CHECK(bmds_widget_get_drop_types(gui, label, &v) == 0 && v.count == 0);
        // Its place in the window, as laid out (4d).
        bmds_label_set_text(gui, label, "a label in its place");
        bmds_gui_sync(gui);
        CHECK(bmds_widget_get_geometry(gui, label, &v) == 0 && v.tag == BMDS_GUI_RECT && v.width > 0 && v.height > 0);
        if (v.width == 0)
                printf("guitest: geometry %d %d %u %u (tag %u)\n", (int)v.x, (int)v.y, (unsigned)v.width,
                       (unsigned)v.height, (unsigned)v.tag);
        bmds_gui_destroy(gui, label);
        EXPECT_NONE();
        return;
}

// A string property's value is @p want.
static int stringIs(bmds_gui_t *gui, uint32_t id, const char *name, const char *want) {
        bmds_gui_value_t v;
        return bmds_gui_get_named(gui, id, name, &v) == 0 && v.length == strlen(want) &&
               memcmp(v.text, want, v.length) == 0;
}

// Fonts (devplan/fonts.md §4i, §6i): a widget's own font, a role, its height in a bigger one; a
// font button; a font dialog's properties, opened and destroyed.
static void fontTest(bmds_gui_t *gui, uint32_t window) {
        const uint32_t label = bmds_label_new(gui, window);
        bmds_label_set_text(gui, label, "Fonts");
        bmds_gui_sync(gui);
        bmds_gui_value_t v;
        CHECK(stringIs(gui, label, "font", ""));
        CHECK(bmds_widget_get_geometry(gui, label, &v) == 0);
        const uint32_t before = v.height;
        bmds_widget_set_font(gui, label, "IBM Plex Serif 40");
        bmds_gui_sync(gui);
        CHECK(stringIs(gui, label, "font", "IBM Plex Serif 40"));
        CHECK(bmds_widget_get_geometry(gui, label, &v) == 0 && v.height > before);
        bmds_widget_set_font(gui, label, "mono");
        CHECK(stringIs(gui, label, "font", "mono"));
        bmds_widget_set_font(gui, label, "IBM Plex Sans 900"); // too big
        EXPECT(BMDS_GUI_BAD_VALUE);
        bmds_widget_set_font(gui, label, "");
        CHECK(stringIs(gui, label, "font", ""));
        bmds_gui_destroy(gui, label);
        EXPECT_NONE();

        const uint32_t button = bmds_font_button_new(gui, window);
        bmds_widget_set_font(gui, button, "IBM Plex Mono 13");
        CHECK(stringIs(gui, button, "font", "IBM Plex Mono 13"));
        bmds_font_button_set_filter(gui, button, "monospace");
        CHECK(bmds_font_button_get_filter(gui, button, &v) == 0 && v.tag == BMDS_GUI_ATOM &&
              strcmp(bmds_gui_atom_name(gui, (uint32_t)v.number), "monospace") == 0);
        bmds_font_button_set_filter(gui, button, "sideways");
        EXPECT(BMDS_GUI_BAD_VALUE);
        bmds_gui_destroy(gui, button);
        EXPECT_NONE();

        const uint32_t dialog = bmds_font_dialog_new(gui, 0);
        bmds_font_dialog_set_title(gui, dialog, "guitest font");
        bmds_font_dialog_set_font(gui, dialog, "IBM Plex Sans 14 bold");
        bmds_font_dialog_set_sample(gui, dialog, "Sample");
        bmds_font_dialog_set_filter(gui, dialog, "scalable");
        CHECK(stringIs(gui, dialog, "font", "IBM Plex Sans 14 bold"));
        CHECK(stringIs(gui, dialog, "sample", "Sample"));
        bmds_font_dialog_set_font(gui, dialog, "not a font 0 0");
        EXPECT(BMDS_GUI_BAD_VALUE);
        bmds_font_dialog_open(gui, dialog);
        bmds_gui_sync(gui);
        bmds_gui_destroy(gui, dialog); // closed with it, nothing told
        EXPECT_NONE();
        return;
}

// @p list's element @p index is the string @p want.
static int itemIs(const bmds_gui_value_t *list, uint32_t index, const char *want) {
        bmds_gui_value_t item;
        return bmds_gui_list_item(list, index, &item) == 0 && item.length == strlen(want) &&
               memcmp(item.text, want, item.length) == 0;
}

// A chat's input line (devplan/chatview.md §10): its cursor, and keys taken (their presses are the
// user's: guigallery's Chat tab shows them).
static void lineEditKeysTest(bmds_gui_t *gui, uint32_t window) {
        uint32_t parent = 0, creatable = 0;
        int      found = 0;
        CHECK(describe(gui, "LineEdit", &parent, &creatable, 0, "cursor", BMDS_GUI_INT, &found) == 0 && found);
        CHECK(describe(gui, "LineEdit", &parent, &creatable, 0, "keys", BMDS_GUI_LIST, &found) == 0 && found);
        CHECK(describe(gui, "LineEdit", &parent, &creatable, 2, "keyPressed", BMDS_GUI_ATOM, &found) == 0 && found);
        const uint32_t   edit = bmds_line_edit_new(gui, window);
        bmds_gui_value_t v;
        bmds_line_edit_set_text(gui, edit, "hello");
        CHECK(bmds_line_edit_get_cursor(gui, edit, &v) == 0 && v.number == 5); // at the end
        bmds_line_edit_set_cursor(gui, edit, 2);
        CHECK(bmds_line_edit_get_cursor(gui, edit, &v) == 0 && v.number == 2);
        bmds_line_edit_set_cursor(gui, edit, 6);
        EXPECT(BMDS_GUI_BAD_VALUE);
        bmds_line_edit_set_cursor(gui, edit, -1);
        EXPECT(BMDS_GUI_BAD_VALUE);
        CHECK(bmds_line_edit_get_keys(gui, edit, &v) == 0 && v.count == 0);
        static const char *const keys[] = {"Tab", "Up", "Down"};
        bmds_line_edit_set_keys(gui, edit, keys, 3);
        CHECK(bmds_line_edit_get_keys(gui, edit, &v) == 0 && v.count == 3 && itemIs(&v, 0, "Tab") &&
              itemIs(&v, 2, "Down"));
        static const char *const bad[] = {"Tab", "Enter"};
        bmds_line_edit_set_keys(gui, edit, bad, 2);
        EXPECT(BMDS_GUI_BAD_VALUE);
        CHECK(bmds_line_edit_get_keys(gui, edit, &v) == 0 && v.count == 3); // kept
        bmds_line_edit_set_keys(gui, edit, NULL, 0);
        CHECK(bmds_line_edit_get_keys(gui, edit, &v) == 0 && v.count == 0);
        bmds_gui_event_t e;
        CHECK(nextEvent(gui, &e, 200) == 0);
        bmds_gui_destroy(gui, edit);
        EXPECT_NONE();
        return;
}

// Tabs for many pages (devplan/tabs.md): the additions described; more than the 16 tabs there used
// to be, up to 256 (the next refused); each page's badge (cut on a character), attention, close
// button and place (moving one, the current one followed); the row hidden; a tree's marks; none
// of it told back (the events come from the user's clicks).
// devplan/gui.md §4v: a chat view's find (from the selection, round once, case ignored), and
// described: a list's menuRequested, a line's pasteLines and pasteRequested (the user's events).
static void findAndMenusTest(bmds_gui_t *gui, uint32_t window) {
        uint32_t parent = 0, creatable = 0;
        int      found = 0;
        CHECK(describe(gui, "ItemView", &parent, &creatable, 2, "menuRequested", BMDS_GUI_INT, &found) == 0 && found);
        CHECK(describe(gui, "ChatView", &parent, &creatable, 1, "find", ~0u, &found) == 0 && found);
        CHECK(describe(gui, "LineEdit", &parent, &creatable, 0, "pasteLines", BMDS_GUI_BOOL, &found) == 0 && found);
        CHECK(describe(gui, "LineEdit", &parent, &creatable, 2, "pasteRequested", BMDS_GUI_STRING, &found) == 0 &&
              found);
        CHECK(describe(gui, "Label", &parent, &creatable, 2, "clicked", BMDS_GUI_INT, &found) == 0 && found); // §4w

        const uint32_t   edit = bmds_line_edit_new(gui, window);
        bmds_gui_value_t v;
        CHECK(bmds_line_edit_get_paste_lines(gui, edit, &v) == 0 && v.number == 0); // off by default
        bmds_line_edit_set_paste_lines(gui, edit, 1);
        CHECK(bmds_line_edit_get_paste_lines(gui, edit, &v) == 0 && v.number == 1);
        bmds_gui_destroy(gui, edit);

        const uint32_t           chat = bmds_chat_view_new(gui, window);
        static const char *const lines[] = {"12:00 \x02nick\x02\tplain text",
                                            "12:01 a\tone",
                                            "12:02 longer nick\ttwo",
                                            "a line without a gutter",
                                            "",
                                            "12:03 b\tafter the marker"};
        bmds_chat_view_append_many(gui, chat, lines, 6);
        // Nothing selected: forward from the first line; then on from the match.
        CHECK(bmds_chat_view_find(gui, chat, "ONE", 0, &v) == 0 && v.number == 1);
        CHECK(stringIs(gui, chat, "selectedText", "one"));
        CHECK(bmds_chat_view_find(gui, chat, "the", 0, &v) == 0 && v.number == 1);
        CHECK(stringIs(gui, chat, "selectedText", "the"));
        // Backward from there; then round from the first line to the last.
        CHECK(bmds_chat_view_find(gui, chat, "nick", 1, &v) == 0 && v.number == 1);
        CHECK(stringIs(gui, chat, "selectedText", "nick"));
        CHECK(bmds_chat_view_find(gui, chat, "plain", 1, &v) == 0 && v.number == 1);
        CHECK(bmds_chat_view_find(gui, chat, "marker", 1, &v) == 0 && v.number == 1);
        CHECK(stringIs(gui, chat, "selectedText", "marker"));
        // None: false, the selection kept; an empty text finds nothing.
        CHECK(bmds_chat_view_find(gui, chat, "absent", 0, &v) == 0 && v.number == 0);
        CHECK(stringIs(gui, chat, "selectedText", "marker"));
        CHECK(bmds_chat_view_find(gui, chat, "", 0, &v) == 0 && v.number == 0);
        bmds_gui_destroy(gui, chat);
        // A find may leave the end (scrolledBack, the view's as a user's scroll is); nothing else.
        bmds_gui_event_t e;
        while (nextEvent(gui, &e, 200) == 1)
                CHECK(e.source == chat && bmds_gui_event_is(gui, &e, BMDS_GUI_CHAT_VIEW_SCROLLED_BACK));
        EXPECT_NONE();
        return;
}

static void tabsTest(bmds_gui_t *gui, uint32_t window) {
        uint32_t parent = 0, creatable = 0;
        int      found = 0;
        CHECK(describe(gui, "Tabs", &parent, &creatable, 0, "barVisible", BMDS_GUI_BOOL, &found) == 0 && found);
        CHECK(describe(gui, "TabPage", &parent, &creatable, 0, "badge", BMDS_GUI_STRING, &found) == 0 && found);
        CHECK(describe(gui, "TabPage", &parent, &creatable, 0, "attention", BMDS_GUI_INT, &found) == 0 && found);
        CHECK(describe(gui, "TabPage", &parent, &creatable, 0, "closable", BMDS_GUI_BOOL, &found) == 0 && found);
        CHECK(describe(gui, "TabPage", &parent, &creatable, 0, "index", BMDS_GUI_INT, &found) == 0 && found);
        CHECK(describe(gui, "TabPage", &parent, &creatable, 2, "closeRequested", ~0u, &found) == 0 && found);
        CHECK(describe(gui, "TabPage", &parent, &creatable, 2, "menuRequested", BMDS_GUI_INT, &found) == 0 && found);
        CHECK(describe(gui, "TreeView", &parent, &creatable, 1, "setBadge", ~0u, &found) == 0 && found);
        CHECK(describe(gui, "TreeView", &parent, &creatable, 1, "setAttention", ~0u, &found) == 0 && found);
        CHECK(describe(gui, "TreeView", &parent, &creatable, 2, "menuRequested", BMDS_GUI_STRING, &found) == 0 &&
              found);

        // 20 pages: past the 16 there used to be.
        const uint32_t   tabs = bmds_tabs_new(gui, window);
        static uint32_t  pages[256];
        bmds_gui_value_t v;
        char             title[16];
        for (int i = 0; i < 20; ++i) {
                pages[i] = bmds_tab_page_new(gui, tabs);
                snprintf(title, sizeof(title), "page %d", i);
                bmds_tab_page_set_title(gui, pages[i], title);
        }
        EXPECT_NONE();
        CHECK(bmds_tab_page_get_index(gui, pages[19], &v) == 0 && v.number == 19);
        CHECK(bmds_tabs_get_bar_visible(gui, tabs, &v) == 0 && v.number == 1);
        CHECK(stringIs(gui, pages[3], "badge", ""));
        CHECK(bmds_tab_page_get_attention(gui, pages[3], &v) == 0 && v.number == 0);
        CHECK(bmds_tab_page_get_closable(gui, pages[3], &v) == 0 && v.number == 0);

        // A badge: seven bytes at most, cut on a character; empty: none.
        bmds_tab_page_set_badge(gui, pages[3], "12");
        CHECK(stringIs(gui, pages[3], "badge", "12"));
        bmds_tab_page_set_badge(gui, pages[3], "123456789");
        CHECK(stringIs(gui, pages[3], "badge", "1234567"));
        bmds_tab_page_set_badge(gui, pages[3], "123456\xc3\xa9"); // é across the seventh byte: left out
        CHECK(stringIs(gui, pages[3], "badge", "123456"));
        bmds_tab_page_set_badge(gui, pages[3], "");
        CHECK(stringIs(gui, pages[3], "badge", ""));

        // Attention: 0 to 2; others refused, the level kept.
        bmds_tab_page_set_attention(gui, pages[4], 2);
        CHECK(bmds_tab_page_get_attention(gui, pages[4], &v) == 0 && v.number == 2);
        bmds_tab_page_set_attention(gui, pages[4], 3);
        EXPECT(BMDS_GUI_BAD_VALUE);
        bmds_tab_page_set_attention(gui, pages[4], -1);
        EXPECT(BMDS_GUI_BAD_VALUE);
        CHECK(bmds_tab_page_get_attention(gui, pages[4], &v) == 0 && v.number == 2);
        bmds_tab_page_set_attention(gui, pages[4], 1);
        CHECK(bmds_tab_page_get_attention(gui, pages[4], &v) == 0 && v.number == 1);

        bmds_tab_page_set_closable(gui, pages[5], 1);
        CHECK(bmds_tab_page_get_closable(gui, pages[5], &v) == 0 && v.number == 1);
        bmds_tab_page_set_closable(gui, pages[5], 0);
        CHECK(bmds_tab_page_get_closable(gui, pages[5], &v) == 0 && v.number == 0);

        // Moving a page: the others shift, the current page followed, the marks go with it.
        bmds_tabs_set_current(gui, tabs, 4);
        bmds_tab_page_set_index(gui, pages[4], 0);
        CHECK(bmds_tab_page_get_index(gui, pages[4], &v) == 0 && v.number == 0);
        CHECK(bmds_tab_page_get_index(gui, pages[0], &v) == 0 && v.number == 1);
        CHECK(bmds_tab_page_get_index(gui, pages[5], &v) == 0 && v.number == 5);
        CHECK(bmds_tabs_get_current(gui, tabs, &v) == 0 && v.number == 0);
        CHECK(bmds_tab_page_get_attention(gui, pages[4], &v) == 0 && v.number == 1);
        bmds_tab_page_set_index(gui, pages[4], 19);
        CHECK(bmds_tab_page_get_index(gui, pages[4], &v) == 0 && v.number == 19);
        CHECK(bmds_tab_page_get_index(gui, pages[19], &v) == 0 && v.number == 18);
        CHECK(bmds_tabs_get_current(gui, tabs, &v) == 0 && v.number == 19);
        bmds_tab_page_set_index(gui, pages[4], 20);
        EXPECT(BMDS_GUI_BAD_VALUE);
        bmds_tab_page_set_index(gui, pages[4], -1);
        EXPECT(BMDS_GUI_BAD_VALUE);
        CHECK(bmds_tab_page_get_index(gui, pages[4], &v) == 0 && v.number == 19);

        // A page destroyed: those after it shift.
        bmds_gui_destroy(gui, pages[0]); // at 0
        CHECK(bmds_tab_page_get_index(gui, pages[1], &v) == 0 && v.number == 0);
        CHECK(bmds_tab_page_get_index(gui, pages[4], &v) == 0 && v.number == 18);
        pages[0] = 0;

        // The row hidden: a stack of pages.
        bmds_tabs_set_bar_visible(gui, tabs, 0);
        CHECK(bmds_tabs_get_bar_visible(gui, tabs, &v) == 0 && v.number == 0);
        bmds_tabs_set_bar_visible(gui, tabs, 1);
        EXPECT_NONE();

        // 256 at most: the next refused.
        int made = 19;
        for (int i = 20; i < 256; ++i) {
                pages[i] = bmds_tab_page_new(gui, tabs);
                ++made;
        }
        EXPECT_NONE();
        CHECK(made == 255);
        const uint32_t last = bmds_tab_page_new(gui, tabs);
        CHECK(bmds_tab_page_get_index(gui, last, &v) == 0 && v.number == 255);
        const uint32_t past = bmds_tab_page_new(gui, tabs);
        EXPECT(BMDS_GUI_NO_MEM);
        (void)past;
        bmds_gui_event_t e;
        CHECK(nextEvent(gui, &e, 200) == 0); // its own changes, not told back
        bmds_gui_destroy(gui, tabs);         // its pages with it
        EXPECT_NONE();

        // A tree's rows marked by path, shown or not yet.
        const uint32_t tree = bmds_tree_view_new(gui, window);
        bmds_tree_view_add_root(gui, tree, "net");
        static const char *const children[] = {"#a", "#b"};
        bmds_tree_view_set_children(gui, tree, "net", children, 2);
        bmds_tree_view_set_badge(gui, tree, "net/#a", "3");
        bmds_tree_view_set_attention(gui, tree, "net/#a", 2);
        bmds_tree_view_set_attention(gui, tree, "net/#later", 1); // not a row yet
        bmds_tree_view_set_badge(gui, tree, "net/#a", "");
        bmds_tree_view_set_attention(gui, tree, "net/#a", 0); // unmarked: forgotten
        EXPECT_NONE();
        bmds_tree_view_set_attention(gui, tree, "net/#a", 3);
        EXPECT(BMDS_GUI_BAD_VALUE);
        char longPath[80];
        memset(longPath, 'x', sizeof(longPath) - 1);
        longPath[sizeof(longPath) - 1] = '\0';
        bmds_tree_view_set_badge(gui, tree, longPath, "1"); // past 63 bytes
        EXPECT(BMDS_GUI_BAD_VALUE);
        bmds_tree_view_clear(gui, tree); // the marks too
        CHECK(nextEvent(gui, &e, 200) == 0);
        bmds_gui_destroy(gui, tree);
        EXPECT_NONE();
        return;
}

// ChatView (devplan/chatview.md): its entries described, its properties' defaults and bad values,
// the palette, every method; none of the client's own changes is told back (its two events come
// from the user's scrolling and clicks).
static void chatViewTest(bmds_gui_t *gui, uint32_t window) {
        uint32_t parent = 0, creatable = 0;
        int      found = 0;
        CHECK(describe(gui, "ChatView", &parent, &creatable, 0, "palette", BMDS_GUI_LIST, &found) == 0 && found);
        CHECK(parent == bmds_gui_atom(gui, "Widget"));
        CHECK(describe(gui, "ChatView", &parent, &creatable, 1, "appendMany", ~0u, &found) == 0 && found);
        CHECK(describe(gui, "ChatView", &parent, &creatable, 2, "linkActivated", BMDS_GUI_STRING, &found) == 0 &&
              found);
        CHECK(describe(gui, "ChatView", &parent, &creatable, 2, "scrolledBack", BMDS_GUI_BOOL, &found) == 0 && found);

        const uint32_t   chat = bmds_chat_view_new(gui, window);
        bmds_gui_value_t v;
        CHECK(bmds_chat_view_get_max_lines(gui, chat, &v) == 0 && v.number == 2000);
        CHECK(bmds_chat_view_get_follow_end(gui, chat, &v) == 0 && v.number == 1);
        CHECK(bmds_chat_view_get_wrap(gui, chat, &v) == 0 && v.number == 1);
        CHECK(stringIs(gui, chat, "selectedText", ""));
        CHECK(stringIs(gui, chat, "font", ""));

        // Lines: one, many, styled, a gutter, a link; the marker; the end; a copy of nothing.
        bmds_chat_view_append(gui, chat,
                              "12:00 \x02nick\x02\tplain, \x03"
                              "04red\x03 and https://example.com/");
        static const char *const lines[] = {"12:01 a\tone", "12:02 longer nick\ttwo", "a line without a gutter", ""};
        bmds_chat_view_append_many(gui, chat, lines, 4);
        bmds_chat_view_set_marker(gui, chat, "new since you looked");
        bmds_chat_view_append(gui, chat, "12:03 b\tafter the marker");
        bmds_chat_view_clear_marker(gui, chat);
        bmds_chat_view_set_marker(gui, chat, "");
        bmds_chat_view_scroll_to_end(gui, chat);
        bmds_chat_view_copy(gui, chat);
        bmds_chat_view_set_wrap(gui, chat, 0);
        CHECK(bmds_chat_view_get_wrap(gui, chat, &v) == 0 && v.number == 0);
        bmds_chat_view_set_wrap(gui, chat, 1);
        bmds_widget_set_font(gui, chat, "mono");
        CHECK(stringIs(gui, chat, "font", "mono"));
        bmds_widget_set_font(gui, chat, "");
        bmds_gui_event_t e;
        CHECK(nextEvent(gui, &e, 200) == 0); // its own changes, not told back
        CHECK(bmds_chat_view_get_follow_end(gui, chat, &v) == 0 && v.number == 1);
        EXPECT_NONE();

        // The most lines kept: 1 to 100000; fewer drop the oldest.
        bmds_chat_view_set_max_lines(gui, chat, 3);
        CHECK(bmds_chat_view_get_max_lines(gui, chat, &v) == 0 && v.number == 3);
        bmds_chat_view_set_max_lines(gui, chat, 0);
        EXPECT(BMDS_GUI_BAD_VALUE);
        bmds_chat_view_set_max_lines(gui, chat, 100001);
        EXPECT(BMDS_GUI_BAD_VALUE);
        CHECK(bmds_chat_view_get_max_lines(gui, chat, &v) == 0 && v.number == 3);

        // The palette: IRC's 99; the first ones set, the rest IRC's again; an empty list all IRC's.
        CHECK(bmds_chat_view_get_palette(gui, chat, &v) == 0 && v.count == 99 && itemIs(&v, 0, "#ffffff") &&
              itemIs(&v, 4, "#ff0000") && itemIs(&v, 98, "#ffffff"));
        static const char *const mine[] = {"#123456", "ABCDEF"};
        bmds_chat_view_set_palette(gui, chat, mine, 2);
        CHECK(bmds_chat_view_get_palette(gui, chat, &v) == 0 && v.count == 99 && itemIs(&v, 0, "#123456") &&
              itemIs(&v, 1, "#abcdef") && itemIs(&v, 2, "#00007f"));
        static const char *const one[] = {"#000001"};
        bmds_chat_view_set_palette(gui, chat, one, 1);
        CHECK(bmds_chat_view_get_palette(gui, chat, &v) == 0 && itemIs(&v, 0, "#000001") && itemIs(&v, 1, "#000000"));
        static const char *const bad[] = {"#12345g"};
        bmds_chat_view_set_palette(gui, chat, bad, 1);
        EXPECT(BMDS_GUI_BAD_VALUE);
        static const char *const shortOne[] = {"#12345"};
        bmds_chat_view_set_palette(gui, chat, shortOne, 1);
        EXPECT(BMDS_GUI_BAD_VALUE);
        static const char *hundred[100];
        for (int i = 0; i < 100; ++i) hundred[i] = "#000000";
        bmds_chat_view_set_palette(gui, chat, hundred, 100);
        EXPECT(BMDS_GUI_BAD_VALUE);
        CHECK(bmds_chat_view_get_palette(gui, chat, &v) == 0 && itemIs(&v, 0, "#000001")); // as it was
        bmds_chat_view_set_palette(gui, chat, NULL, 0);
        CHECK(bmds_chat_view_get_palette(gui, chat, &v) == 0 && itemIs(&v, 0, "#ffffff"));

        // Read only: followEnd, selectedText.
        (void)bmds_gui_set_named(gui, chat, "followEnd", bmds_gui_bool(0));
        EXPECT(BMDS_GUI_BAD_ACCESS);

        // Many lines at once, past the most kept; cleared.
        bmds_chat_view_set_max_lines(gui, chat, 50);
        static const char *batch[200];
        for (int i = 0; i < 200; ++i) batch[i] = (i % 2) != 0 ? "12:04 c\todd www.example.org" : "12:05 d\teven";
        bmds_chat_view_append_many(gui, chat, batch, 200);
        bmds_chat_view_clear(gui, chat);
        CHECK(stringIs(gui, chat, "selectedText", ""));
        CHECK(nextEvent(gui, &e, 200) == 0);
        bmds_gui_destroy(gui, chat);
        EXPECT_NONE();
        return;
}

// A notification's fields read back, shown (silent, transient, briefly) until it expires, shown
// again in place and closed.
static void notificationTest(bmds_gui_t *gui) {
        const uint32_t n = bmds_notification_new(gui, 0);
        bmds_notification_set_title(gui, n, "guitest");
        bmds_notification_set_body(gui, n, "A notification from guitest");
        bmds_notification_set_urgency(gui, n, "low");
        bmds_notification_set_timeout(gui, n, 300);
        bmds_notification_set_silent(gui, n, 1);
        bmds_notification_set_transient(gui, n, 1);
        const char *const actions[] = {"One", "Two"};
        bmds_notification_set_actions(gui, n, actions, 2);
        bmds_gui_value_t v, item;
        CHECK(bmds_notification_get_title(gui, n, &v) == 0 && v.length == 7 && memcmp(v.text, "guitest", 7) == 0);
        CHECK(bmds_notification_get_urgency(gui, n, &v) == 0 && v.number == bmds_gui_atom(gui, "low"));
        CHECK(bmds_notification_get_timeout(gui, n, &v) == 0 && v.number == 300);
        CHECK(bmds_notification_get_actions(gui, n, &v) == 0 && v.count == 2 && bmds_gui_list_item(&v, 1, &item) == 0 &&
              item.length == 3 && memcmp(item.text, "Two", 3) == 0);
        CHECK(bmds_notification_get_silent(gui, n, &v) == 0 && v.number == 1);
        EXPECT_NONE();
        // Refused: four actions, a timeout under -1, an urgency that isn't one.
        const char *const four[] = {"1", "2", "3", "4"};
        bmds_notification_set_actions(gui, n, four, 4);
        EXPECT(BMDS_GUI_BAD_VALUE);
        bmds_notification_set_timeout(gui, n, -2);
        EXPECT(BMDS_GUI_BAD_VALUE);
        bmds_notification_set_urgency(gui, n, "loud");
        EXPECT(BMDS_GUI_BAD_VALUE);
        bmds_notification_show(gui, n);
        bmds_gui_event_t e;
        CHECK(waitFor(gui, n, "expired", 5000, &e));
        bmds_notification_set_body(gui, n, "Shown again in place");
        bmds_notification_set_timeout(gui, n, -1);
        bmds_notification_show(gui, n);
        bmds_notification_close(gui, n);
        bmds_notification_close(gui, n); // closed already: fine
        bmds_gui_destroy(gui, n);
        EXPECT_NONE();
        return;
}

// A tray icon's fields read back, shown and hidden, its menu, its image (16 x 16 only), and the
// application's four.
static void trayTest(bmds_gui_t *gui) {
        const uint32_t t = bmds_tray_icon_new(gui, 0);
        bmds_tray_icon_set_icon(gui, t, "dialog-information");
        bmds_tray_icon_set_tool_tip(gui, t, "guitest's tray icon");
        bmds_tray_icon_set_category(gui, t, "system");
        bmds_gui_value_t v;
        CHECK(bmds_tray_icon_get_icon(gui, t, &v) == 0 && v.length == 18);
        CHECK(bmds_tray_icon_get_category(gui, t, &v) == 0 && v.number == bmds_gui_atom(gui, "system"));
        CHECK(bmds_tray_icon_get_visible(gui, t, &v) == 0 && v.number == 0);
        bmds_tray_icon_set_visible(gui, t, 1);
        CHECK(bmds_tray_icon_get_visible(gui, t, &v) == 0 && v.number == 1);
        CHECK(bmds_tray_icon_get_available(gui, t, &v) == 0); // the panel's tray, if it has one
        const uint32_t menu = bmds_menu_new(gui, t);
        bmds_menu_item_set_text(gui, bmds_menu_item_new(gui, menu), "An item");
        EXPECT_NONE();
        bmds_tray_icon_set_category(gui, t, "elsewhere");
        EXPECT(BMDS_GUI_BAD_VALUE);
        static uint32_t pixels[16 * 16], wide[32 * 16];
        for (int i = 0; i < 16 * 16; ++i) pixels[i] = 0xff00a000u | (uint32_t)i;
        const uint32_t image = bmds_gui_new(gui, "Image", 0), big = bmds_gui_new(gui, "Image", 0);
        CHECK(bmds_gui_put_image(gui, image, 16, 16, pixels) == 0);
        CHECK(bmds_gui_put_image(gui, big, 32, 16, wide) == 0);
        bmds_tray_icon_set_icon_image(gui, t, image);
        CHECK(bmds_tray_icon_get_icon_image(gui, t, &v) == 0 && v.number == image);
        bmds_tray_icon_set_icon_image(gui, t, big);
        EXPECT(BMDS_GUI_BAD_VALUE);
        bmds_tray_icon_set_icon_image(gui, t, 0); // its name's again
        CHECK(bmds_tray_icon_get_icon_image(gui, t, &v) == 0 && v.number == 0);
        // The application's tray icons: eight at most, shown (four until the panel needed five of
        // its own: devplan/vnc.md R9). This one and eight more: the last refused.
        uint32_t more[8];
        for (int i = 0; i < 8; ++i) {
                more[i] = bmds_tray_icon_new(gui, 0);
                bmds_tray_icon_set_visible(gui, more[i], 1);
        }
        EXPECT(BMDS_GUI_BAD_ACCESS);
        for (int i = 0; i < 8; ++i) bmds_gui_destroy(gui, more[i]);
        bmds_tray_icon_set_visible(gui, t, 0);
        bmds_gui_destroy(gui, t); // its menu with it
        bmds_gui_destroy(gui, menu);
        EXPECT(BMDS_GUI_BAD_ID);
        bmds_gui_destroy(gui, image);
        bmds_gui_destroy(gui, big);
        EXPECT_NONE();
        return;
}

// The service bus (SERVICES) between two connections: a name registered, watched coming and
// going, messages of any bytes sent to it, the refusals; names released with their object and
// with their connection.
static void servicesTest(bmds_gui_t *gui) {
        CHECK(bmds_gui_has_extension(gui, "SERVICES") == 1);
        bmds_gui_t *other = bmds_gui_connect(NULL);
        CHECK(other != NULL);
        if (other == NULL) return;
        bmds_gui_on_error(other, onError, NULL);
#define EXPECT_OTHER(code) expectErrors(other, code, __LINE__)
        const char      *name = "org.bmds.guitest";
        const uint32_t   a = bmds_services_new(gui, 0), b = bmds_services_new(other, 0);
        bmds_gui_value_t v;
        bmds_gui_event_t e;
        CHECK(bmds_services_has(other, b, name, &v) == 0 && v.number == 0);
        bmds_services_watch(other, b, name);
        bmds_services_watch(other, b, name); // watched already: fine
        bmds_gui_sync(other);
        bmds_services_register(gui, a, name);
        bmds_gui_sync(gui);
        CHECK(waitFor(other, b, BMDS_GUI_SERVICES_CHANGED, 3000, &e) && e.count == 2 && e.values[0].length == 16 &&
              memcmp(e.values[0].text, name, 16) == 0 && e.values[1].number == 1);
        CHECK(bmds_services_has(other, b, name, &v) == 0 && v.number == 1);
        EXPECT_NONE();
        // Taken: by itself again, and by the other.
        bmds_services_register(gui, a, name);
        EXPECT(BMDS_GUI_BAD_ACCESS);
        bmds_services_register(other, b, name);
        EXPECT_OTHER(BMDS_GUI_BAD_ACCESS);
        // A message, a NUL among its bytes; then one to nobody, a name too long, too many bytes.
        bmds_services_send(other, b, name, "hi\0there", 8);
        bmds_gui_flush(other);
        CHECK(waitFor(gui, a, BMDS_GUI_SERVICES_MESSAGE, 3000, &e) && e.count == 2 && e.values[0].length == 16 &&
              e.values[1].tag == BMDS_GUI_BYTES && e.values[1].length == 8 &&
              memcmp(e.values[1].text, "hi\0there", 8) == 0);
        EXPECT_NONE();
        bmds_services_send(other, b, "org.bmds.nobody", "x", 1);
        EXPECT_OTHER(BMDS_GUI_BAD_NAME);
        bmds_services_send(other, b, "org.bmds.a.name.longer.than.31.bytes", "x", 1);
        EXPECT_OTHER(BMDS_GUI_BAD_VALUE);
        static char big[5000];
        bmds_services_send(other, b, name, big, sizeof(big));
        EXPECT_OTHER(BMDS_GUI_BAD_VALUE);
        // Given up, and again (not its own now); registered again and gone with its object.
        bmds_services_unregister(gui, a, name);
        bmds_gui_sync(gui);
        CHECK(waitFor(other, b, BMDS_GUI_SERVICES_CHANGED, 3000, &e) && e.count == 2 && e.values[1].number == 0);
        bmds_services_unregister(gui, a, name);
        EXPECT(BMDS_GUI_BAD_VALUE);
        bmds_services_register(gui, a, name);
        bmds_gui_destroy(gui, a);
        bmds_gui_sync(gui);
        CHECK(bmds_services_has(other, b, name, &v) == 0 && v.number == 0);
        // The other's name goes with its connection.
        bmds_services_register(other, b, name);
        bmds_gui_sync(other);
        const uint32_t c = bmds_services_new(gui, 0);
        CHECK(bmds_services_has(gui, c, name, &v) == 0 && v.number == 1);
        bmds_services_watch(gui, c, name);
        bmds_gui_sync(gui);
        bmds_gui_close(other);
        CHECK(waitFor(gui, c, BMDS_GUI_SERVICES_CHANGED, 5000, &e) && e.count == 2 && e.values[1].number == 0);
        bmds_gui_destroy(gui, c);
        EXPECT_NONE();
#undef EXPECT_OTHER
        return;
}

// A Shell's windowChanged for @p window (0: whichever comes), waited for; its window in @p id,
// its state names checked for @p name (NULL: none). @return 1 if it came and @p name is (or
// isn't, @p has 0) among them.
static int shellChanged(bmds_gui_t *gui, uint32_t shell, const char *title, const char *name, int has, int32_t *id) {
        bmds_gui_event_t e;
        while (waitFor(gui, shell, BMDS_GUI_SHELL_WINDOW_CHANGED, 3000, &e)) {
                if (e.count != 3 || e.values[1].length != strlen(title) ||
                    memcmp(e.values[1].text, title, e.values[1].length) != 0)
                        continue;
                *id = (int32_t)e.values[0].number;
                int found = 0;
                for (uint32_t i = 0; name != NULL && i < e.values[2].count; ++i) {
                        bmds_gui_value_t item;
                        if (bmds_gui_list_item(&e.values[2], i, &item) == 0 && item.length == strlen(name) &&
                            memcmp(item.text, name, item.length) == 0)
                                found = 1;
                }
                if (name == NULL || found == has) return 1;
        }
        return 0;
}

// The shell (SHELL), for programs gui/shell-clients names. Without it: the refusals. With it:
// another window followed (opened, minimized, restored, its icon, closed by asking), the work
// area a panel of our own reserves, the refusals.
static void shellTest(bmds_gui_t *gui) {
        const int      allowed = bmds_gui_has_extension(gui, "SHELL");
        const uint32_t probe = bmds_window_new(gui, 0);
        bmds_window_set_level(gui, probe, "desktop");
        if (!allowed) {
                EXPECT(BMDS_GUI_BAD_ACCESS);
                bmds_window_set_reserve(gui, probe, 24);
                EXPECT(BMDS_GUI_BAD_ACCESS);
                bmds_window_set_level(gui, probe, "normal"); // anyone's
                bmds_gui_destroy(gui, probe);
                EXPECT_NONE();
                bmds_shell_new(gui, 0);
                EXPECT(BMDS_GUI_BAD_ACCESS);
                printf("guitest: no SHELL here (gui/shell-clients): its refusals checked only\n");
                return;
        }
        bmds_window_set_reserve(gui, probe, 24);
        bmds_gui_value_t v;
        CHECK(bmds_window_get_level(gui, probe, &v) == 0 && v.number == bmds_gui_atom(gui, "desktop"));
        CHECK(bmds_window_get_reserve(gui, probe, &v) == 0 && v.number == 24);
        bmds_gui_destroy(gui, probe);
        EXPECT_NONE();
        const uint32_t shell = bmds_shell_new(gui, 0);
        bmds_shell_new(gui, 0); // one a connection
        EXPECT(BMDS_GUI_BAD_ACCESS);
        bmds_gui_value_t work;
        CHECK(bmds_shell_get_work_area(gui, shell, &work) == 0 && work.tag == BMDS_GUI_RECT && work.width > 0);

        // Another window: opened, minimized and restored, its icon copied, closed by asking.
        const uint32_t other = bmds_window_new(gui, 0);
        bmds_window_set_title(gui, other, "guitest shell");
        bmds_window_set_icon(gui, other, "dialog-information");
        bmds_window_show(gui, other);
        int32_t id = 0, again = 0;
        CHECK(shellChanged(gui, shell, "guitest shell", "icon", 1, &id));
        bmds_shell_act(gui, shell, id, "minimize");
        CHECK(shellChanged(gui, shell, "guitest shell", "minimized", 1, &again) && again == id);
        bmds_shell_act(gui, shell, id, "restore");
        CHECK(shellChanged(gui, shell, "guitest shell", "minimized", 0, &again) && again == id);
        const uint32_t image = bmds_gui_new(gui, "Image", 0);
        CHECK(bmds_shell_copy_icon(gui, shell, id, image, &v) == 0 && v.number == 1);
        CHECK(bmds_image_get_width(gui, image, &v) == 0 && v.number == 16);
        EXPECT_NONE();
        bmds_shell_act(gui, shell, id, "explode");
        EXPECT(BMDS_GUI_BAD_VALUE);
        bmds_shell_act(gui, shell, 0, "raise");
        EXPECT(BMDS_GUI_BAD_VALUE);
        bmds_shell_copy_icon(gui, shell, id, other, &v); // not an image
        EXPECT(BMDS_GUI_BAD_MATCH);
        const uint32_t closeRequested = bmds_gui_atom(gui, BMDS_GUI_WINDOW_CLOSE_REQUESTED);
        bmds_gui_listen(gui, other, &closeRequested, 1, 1);
        bmds_shell_act(gui, shell, id, "close");
        bmds_gui_event_t e;
        CHECK(waitFor(gui, other, BMDS_GUI_WINDOW_CLOSE_REQUESTED, 3000, &e)); // asked, not closed
        bmds_gui_destroy(gui, other);
        CHECK(waitFor(gui, shell, BMDS_GUI_SHELL_WINDOW_CLOSED, 3000, &e) && e.count == 1 && e.values[0].number == id);

        // A panel of our own at the bottom: the work area shrinks by its strip, and comes back.
        bmds_gui_value_t screen;
        CHECK(bmds_gui_display(gui, "screen", &screen) == 0);
        const uint32_t panel = bmds_window_new(gui, 0);
        bmds_window_set_level(gui, panel, "panel");
        bmds_window_set_reserve(gui, panel, 24);
        bmds_window_set_frame(gui, panel, 0);
        bmds_window_set_title_bar(gui, panel, 0);
        char where[64];
        snprintf(where, sizeof(where), "0 %u %u 24", (unsigned)(screen.height - 24), (unsigned)screen.width);
        bmds_window_set_placement(gui, panel, where);
        bmds_window_show(gui, panel);
        CHECK(waitFor(gui, shell, BMDS_GUI_SHELL_WORK_AREA_CHANGED, 3000, &e) && e.count == 1 &&
              e.values[0].height == work.height - 24);
        bmds_window_set_level(gui, panel, "normal"); // shown: too late
        EXPECT(BMDS_GUI_BAD_ACCESS);
        bmds_gui_destroy(gui, panel);
        CHECK(waitFor(gui, shell, BMDS_GUI_SHELL_WORK_AREA_CHANGED, 3000, &e) && e.count == 1 &&
              e.values[0].height == work.height);

        // A key claimed, again by the same object (fine), and a bad usage.
        bmds_shell_grab_key(gui, shell, 0x45, 0x05); // Ctrl+Alt+F12
        bmds_shell_grab_key(gui, shell, 0x45, 0x05);
        EXPECT_NONE();
        bmds_shell_grab_key(gui, shell, 0, 0);
        EXPECT(BMDS_GUI_BAD_VALUE);
        bmds_gui_destroy(gui, image);
        bmds_gui_destroy(gui, shell);
        EXPECT_NONE();
        return;
}

// A string property becomes @p want within a second (keys typed reach it through the window
// manager's task).
static int stringBecomes(bmds_gui_t *gui, uint32_t id, const char *name, const char *want) {
        for (int i = 0; i < 20; ++i) {
                if (stringIs(gui, id, name, want)) return 1;
                usleep(50 * 1000);
        }
        return 0;
}

// INPUT-METHOD (devplan/tablet.md §5): told the field at once and when a line edit takes and loses
// the focus; text and a key typed into it; one at a time; its window's property. Skipped when
// another input method runs (the on-screen keyboard).
static void inputMethodTest(bmds_gui_t *gui, uint32_t window) {
        const uint32_t im = bmds_input_method_new(gui, 0);
        EXPECT_NONE();
        bmds_input_method_start(gui, im);
        bmds_gui_sync(gui);
        if (errorCount == 1 && lastCode == BMDS_GUI_BAD_ACCESS) {
                errorCount = 0;
                printf("guitest: another input method runs: its test skipped\n");
                bmds_gui_destroy(gui, im);
                return;
        }
        EXPECT_NONE();
        bmds_gui_event_t e;
        CHECK(waitFor(gui, im, "keyboardsChanged", 2000, &e) && e.count == 1 && e.values[0].number >= 0);
        bmds_gui_value_t v;
        CHECK(bmds_input_method_get_keyboards(gui, im, &v) == 0 && v.number == e.values[0].number);
        // A line edit takes the focus in the focused window: its field, on the screen.
        bmds_window_raise(gui, window);
        const uint32_t edit = bmds_line_edit_new(gui, window);
        bmds_gui_sync(gui);
        usleep(200 * 1000);
        bmds_widget_set_focus(gui, edit);
        CHECK(waitFor(gui, im, "fieldChanged", 2000, &e) && e.count == 2 && e.values[0].number == 1 &&
              e.values[1].width > 0 && e.values[1].height > 0);
        // Typed: text (a character no key types too), then a key.
        bmds_input_method_commit_text(gui, im, "ab\xc2\xa3");
        CHECK(stringBecomes(gui, edit, "text", "ab\xc2\xa3"));
        bmds_input_method_send_key(gui, im, 0x2a, 0); /* Backspace */
        CHECK(stringBecomes(gui, edit, "text", "ab"));
        bmds_input_method_send_key(gui, im, 0, 0);
        EXPECT(BMDS_GUI_BAD_VALUE);
        // One at a time.
        const uint32_t other = bmds_input_method_new(gui, 0);
        bmds_input_method_start(gui, other);
        EXPECT(BMDS_GUI_BAD_ACCESS);
        bmds_input_method_commit_text(gui, other, "x");
        EXPECT(BMDS_GUI_BAD_ACCESS);
        bmds_gui_destroy(gui, other);
        // Its window: before it is shown.
        const uint32_t keys = bmds_window_new(gui, 0);
        bmds_input_method_set_window(gui, im, keys);
        EXPECT_NONE();
        CHECK(bmds_input_method_get_window(gui, im, &v) == 0 && v.number == keys);
        bmds_input_method_set_window(gui, im, window);
        EXPECT(BMDS_GUI_BAD_ACCESS);
        bmds_gui_destroy(gui, keys);
        // The field gone: told.
        bmds_gui_destroy(gui, edit);
        CHECK(waitFor(gui, im, "fieldChanged", 2000, &e) && e.values[0].number == 0);
        bmds_input_method_stop(gui, im);
        bmds_gui_destroy(gui, im);
        EXPECT_NONE();
        return;
}

// Touch for canvases (devplan/tablet.md §6): the property, and four a window at most. Contacts
// themselves come from a finger (or `win touch`): guigallery's.
static void canvasTouchTest(bmds_gui_t *gui) {
        const uint32_t w = bmds_window_new(gui, 0);
        uint32_t       c[5];
        for (int i = 0; i < 5; ++i) c[i] = bmds_canvas_new(gui, w);
        bmds_gui_value_t v;
        CHECK(bmds_canvas_get_touch(gui, c[0], &v) == 0 && v.number == 0);
        for (int i = 0; i < 4; ++i) bmds_canvas_set_touch(gui, c[i], 1);
        EXPECT_NONE();
        CHECK(bmds_canvas_get_touch(gui, c[0], &v) == 0 && v.number == 1);
        bmds_canvas_set_touch(gui, c[4], 1);
        EXPECT(BMDS_GUI_BAD_ACCESS);
        bmds_canvas_set_touch(gui, c[0], 0); // one let go: room for another
        bmds_canvas_set_touch(gui, c[4], 1);
        EXPECT_NONE();
        bmds_gui_destroy(gui, c[1]); // destroyed, it is let go too
        const uint32_t sixth = bmds_canvas_new(gui, w);
        bmds_canvas_set_touch(gui, sixth, 1);
        EXPECT_NONE();
        bmds_gui_destroy(gui, w);
        EXPECT_NONE();
        return;
}

// Many windows with children made and destroyed; the service answers throughout.
static void many(bmds_gui_t *gui) {
        for (int i = 0; i < 100; ++i) {
                const uint32_t w = bmds_window_new(gui, 0);
                bmds_label_set_text(gui, bmds_label_new(gui, w), "a label");
                const uint32_t row = bmds_gui_new(gui, "Box", w);
                bmds_button_new(gui, row);
                bmds_combo_box_add_item(gui, bmds_combo_box_new(gui, row), "an item");
                bmds_gui_destroy(gui, w);
        }
        EXPECT_NONE();
        return;
}

// `guitest touch SECONDS`: a window with a canvas taking touch; its contacts printed as they come
// (a finger's, or `win touch`'s).
static int touchWatch(bmds_gui_t *gui, int seconds) {
        const uint32_t w = bmds_window_new(gui, 0);
        bmds_window_set_title(gui, w, "touch");
        const uint32_t c = bmds_canvas_new(gui, w);
        bmds_canvas_set_preferred_width(gui, c, 300);
        bmds_canvas_set_preferred_height(gui, c, 200);
        bmds_canvas_set_touch(gui, c, 1);
        bmds_window_show(gui, w);
        EXPECT_NONE();
        printf("guitest: touch the canvas within %d s\n", seconds);
        int              downs = 0, ups = 0;
        bmds_gui_event_t e;
        for (int ms = 0; ms < seconds * 1000; ms += 100) {
                if (bmds_gui_next_event(gui, &e, 100) != 1 || e.source != c) continue;
                if (bmds_gui_event_is(gui, &e, "touched") && e.count == 6) {
                        const char *name = bmds_gui_atom_name(gui, (uint32_t)e.values[1].number);
                        const char *action = name != NULL ? name : "?";
                        printf("guitest: touched %d %s at %d,%d pressure %d, %d down\n", (int)e.values[0].number,
                               action, (int)e.values[2].number, (int)e.values[3].number, (int)e.values[4].number,
                               (int)e.values[5].number);
                        downs += strcmp(action, "down") == 0;
                        ups += strcmp(action, "up") == 0 || strcmp(action, "cancel") == 0;
                } else if (bmds_gui_event_is(gui, &e, "pressed")) {
                        printf("guitest: pressed (the mouse's)\n");
                }
        }
        CHECK(downs == ups);
        bmds_gui_destroy(gui, w);
        return failures != 0;
}

int main(int argc, char **argv) {
        bmds_gui_t *gui = bmds_gui_connect(NULL);
        if (gui == NULL) {
                printf("guitest: no GUI\n");
                return 1;
        }
        bmds_gui_on_error(gui, onError, NULL);
        if (argc == 3 && strcmp(argv[1], "touch") == 0) {
                const int r = touchWatch(gui, atoi(argv[2]));
                bmds_gui_close(gui);
                return r;
        }
        bmds_gui_value_t screen;
        CHECK(bmds_gui_display(gui, "screen", &screen) == 0 && screen.width > 0 && screen.height > 0);
        describeAll(gui);
        const uint32_t window = bmds_window_new(gui, 0);
        testWindow = window;
        bmds_window_set_title(gui, window, "guitest");
        badRequests(gui, window);
        bmds_window_show(gui, window);
        events(gui, window);
        containers(gui, window);
        images(gui, window);
        canvasTest(gui, window);
        canvasSurfaceTest(gui, window);
        clipboardTest(gui);
        dropTypesTest(gui, window);
        fontTest(gui, window);
        chatViewTest(gui, window);
        tabsTest(gui, window);
        lineEditKeysTest(gui, window);
        findAndMenusTest(gui, window);
        notificationTest(gui);
        trayTest(gui);
        servicesTest(gui);
        shellTest(gui);
        inputMethodTest(gui, window);
        canvasTouchTest(gui);
        many(gui);
        bmds_gui_close(gui);
        if (failures != 0) {
                printf("guitest: %d failure(s)\n", failures);
                return 1;
        }
        printf("guitest: ok\n");
        return 0;
}
