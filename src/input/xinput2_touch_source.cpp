// SPDX-License-Identifier: MIT
#include "earthforge/input/xinput2_touch_source.hpp"
#include <X11/Xlib.h>
#include <X11/extensions/XInput2.h>
#include <mutex>
#include <stdexcept>

namespace earthforge {
namespace {
// Xlib error handlers are process-wide. Forward errors from other displays.
std::mutex selection_mutex;
thread_local Display* selection_display = nullptr;
thread_local int selection_error = 0;
XErrorHandler previous_handler = nullptr;
int selection_handler(Display* display, XErrorEvent* event) {
    if (display == selection_display) {
        selection_error = event->error_code;
        return 0;
    }
    return previous_handler ? previous_handler(display, event) : 0;
}
} // namespace

/// Own the private X11 connection and event selection identity.
struct XInput2TouchSource::State {
    Display* display = XOpenDisplay(nullptr); ///< Owned display connection.
    int opcode = 0;                           ///< XInput extension opcode.
    Window window = 0;                        ///< Selected native window.
    ~State() {
        if (display)
            XCloseDisplay(display);
    }
};

XInput2TouchSource::XInput2TouchSource(unsigned long window) : state_(std::make_unique<State>()) {
    auto* d = state_->display;
    if (!d || !window)
        throw std::runtime_error("XInput2 requires a live X11 drawable");
    int event = 0, error = 0, major = 2, minor = 2;
    if (!XQueryExtension(d, "XInputExtension", &state_->opcode, &event, &error) ||
        XIQueryVersion(d, &major, &minor) != Success || major < 2 || (major == 2 && minor < 2))
        throw std::runtime_error("XInput2 version 2.2 or newer required");
    unsigned char bits[XIMaskLen(XI_TouchEnd)]{};
    XISetMask(bits, XI_TouchBegin);
    XISetMask(bits, XI_TouchUpdate);
    XISetMask(bits, XI_TouchEnd);
    XIEventMask mask{XIAllMasterDevices, sizeof(bits), bits};
    state_->window = window;
    std::lock_guard lock(selection_mutex);
    selection_display = d;
    selection_error = 0;
    previous_handler = XSetErrorHandler(selection_handler);
    const auto status = XISelectEvents(d, window, &mask, 1);
    XSelectInput(d, window, StructureNotifyMask);
    XSync(d, False);
    XSetErrorHandler(previous_handler);
    selection_display = nullptr;
    if (status != Success || selection_error)
        throw std::runtime_error("Cannot select XInput2 touch events on drawable");
}

XInput2TouchSource::~XInput2TouchSource() = default;

std::vector<PointerEvent> XInput2TouchSource::poll() {
    std::vector<PointerEvent> result;
    auto* d = state_->display;
    for (int i = 0; i < 256 && XPending(d); ++i) {
        XEvent event{};
        XNextEvent(d, &event);
        if (event.type == UnmapNotify || event.type == DestroyNotify) {
            result.push_back({0, PointerPhase::cancel, 0, 0});
            continue;
        }
        if (event.type != GenericEvent || event.xcookie.extension != state_->opcode)
            continue;
        const int type = event.xcookie.evtype;
        if (type != XI_TouchBegin && type != XI_TouchUpdate && type != XI_TouchEnd)
            continue;
        if (!XGetEventData(d, &event.xcookie))
            continue;
        const auto* touch = static_cast<const XIDeviceEvent*>(event.xcookie.data);
        const PointerEvent contact{static_cast<std::int64_t>(touch->detail),
                                   type == XI_TouchBegin ? PointerPhase::down
                                   : type == XI_TouchEnd ? PointerPhase::up
                                                         : PointerPhase::move,
                                   touch->event_x, touch->event_y};
        const bool matches = touch->event == state_->window;
        XFreeEventData(d, &event.xcookie);
        if (matches)
            result.push_back(contact);
    }
    return result;
}
} // namespace earthforge
