// SPDX-License-Identifier: MIT
#include "earthforge/input/xinput2_touch_source.hpp"
#include <X11/Xlib.h>
#include <X11/extensions/XInput2.h>
#include <stdexcept>

namespace earthforge {
struct XInput2TouchSource::State {
    Display* display = XOpenDisplay(nullptr);
    int opcode = 0;
    Window window = 0;
    ~State() { if (display) XCloseDisplay(display); }
};

XInput2TouchSource::XInput2TouchSource(unsigned long window)
    : state_(std::make_unique<State>()) {
    auto* d = state_->display;
    if (!d || !window) throw std::runtime_error("XInput2 requires a live X11 drawable");
    int event = 0, error = 0, major = 2, minor = 2;
    if (!XQueryExtension(d, "XInputExtension", &state_->opcode, &event, &error)
        || XIQueryVersion(d, &major, &minor) != Success
        || major < 2 || (major == 2 && minor < 2))
        throw std::runtime_error("XInput2 version 2.2 or newer required");
    unsigned char bits[XIMaskLen(XI_TouchEnd)]{};
    XISetMask(bits, XI_TouchBegin);
    XISetMask(bits, XI_TouchUpdate);
    XISetMask(bits, XI_TouchEnd);
    XIEventMask mask{XIAllMasterDevices, sizeof(bits), bits};
    state_->window = window;
    if (XISelectEvents(d, window, &mask, 1) != Success)
        throw std::runtime_error("Cannot select XInput2 touch events");
    XSelectInput(d, window, StructureNotifyMask);
    XFlush(d);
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
        if (!XGetEventData(d, &event.xcookie)) continue;
        const auto* touch = static_cast<const XIDeviceEvent*>(event.xcookie.data);
        const PointerEvent contact{
            static_cast<std::int64_t>(touch->detail),
            type == XI_TouchBegin ? PointerPhase::down :
            type == XI_TouchEnd ? PointerPhase::up : PointerPhase::move,
            touch->event_x, touch->event_y};
        const bool matches = touch->event == state_->window;
        XFreeEventData(d, &event.xcookie);
        if (matches) result.push_back(contact);
    }
    return result;
}
}
