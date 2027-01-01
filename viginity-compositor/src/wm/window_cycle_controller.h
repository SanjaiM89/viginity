// Copyright 2012 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE.chromium file.
//
// Upstream: chromium/src/ash/wm/window_cycle/window_cycle_controller.h
//           window_cycle_list.h and window_cycle_event_filter.h
// Revision: 8abbac30b9cf2fe976422c58c000c94685648b65
//
// Adapted for Viginity: the three classes fold into one, and what is cycled
// through is one window per entry, in the order the windows were last used,
// on the desk in use. As in Ash, stepping only moves the selection; the
// chosen window comes forward, and comes back if it was minimized, once the
// modifier is released. The list is a WindowCycleView.

#ifndef VIGINITY_WM_WINDOW_CYCLE_CONTROLLER_H_
#define VIGINITY_WM_WINDOW_CYCLE_CONTROLLER_H_

#include <cstdint>
#include <optional>
#include <string>
#include <vector>


#include "base/geometry.h"
#include "base/signal.h"
#include "base/timer.h"

namespace viginity::wm {

class MruWindowTracker;
class Window;
class WindowManager;

class WindowCycleView
{
public:
    virtual ~WindowCycleView() = default;

    // `entries` holds the windows being cycled through, most recently used
    // first, centred on the output named `output`. A list that changes while
    // shown is shown again.
    virtual void showWindowCycle(const std::vector<Window *> &entries, int selected,
                                 const std::string &output) = 0;
    virtual void selectWindowCycleEntry(int index) = 0;
    virtual void hideWindowCycle() = 0;

    // `location` is in global logical coordinates.
    virtual bool windowCycleViewContains(const base::PointF &location) const = 0;
    virtual int windowCycleEntryAt(const base::PointF &location) const = 0;
    // Moves a list too long for one screenful by `rows` rows, as the wheel
    // asks, and answers whether it moved. Views that show every entry at once
    // need not.
    virtual bool scrollWindowCycleRows(int) { return false; }
};

class WindowCycleController
{
public:
    enum class Direction {
        Forward,
        Backward,
    };

    static constexpr int kShowDelayMs = 150;
    static constexpr double kMouseMovementThreshold = 5;

    WindowCycleController(WindowManager *manager, MruWindowTracker *mruTracker);
    WindowCycleController(const WindowCycleController &) = delete;
    WindowCycleController &operator=(const WindowCycleController &) = delete;
    ~WindowCycleController();

    bool canCycle() const;

    void handleCycleWindow(Direction direction);

    bool isCycling() const { return m_cycling; }

    // Switches to the selected window.
    void completeCycling();

    void cancelCycling();

    void setView(WindowCycleView *view);

    // The windows in list order, one entry each.
    std::vector<Window *> entries() const;
    int selectedIndex() const { return m_currentIndex; }
    bool isViewShown() const { return m_viewShown; }

    void showViewNowForTesting();

    // Key and pointer events seen while cycling. Ash's WindowCycleEventFilter:
    // Escape cancels, and every other key is held back from the focused window
    // until cycling ends; the arrow keys and ` step, Q quits and H hides the
    // application of the selected window. Releasing the modifiers that started
    // the cycle completes it; the AcceleratorFilter knows which those are.
    // Returns true when the event was consumed.
    bool onKey(uint32_t keysym, bool pressed);

    void onPointerMotion(const base::PointF &location);
    bool onPointerButtonPressed(const base::PointF &location);
    // The wheel over the list scrolls the rows the panel cannot show at once,
    // a click of it a row. Answers whether the event was consumed.
    bool onPointerAxis(const base::PointF &location, const base::PointF &offset);

private:
    void startCycling();
    void step(Direction direction, bool startingCycle);
    void stopCycling(bool accept);
    void switchToWindow(Window *window);
    void showView();
    void hideView();
    std::string outputForView() const;
    void onWindowRemoved(Window *window);

    WindowManager *m_manager = nullptr;
    MruWindowTracker *m_mruTracker = nullptr;
    WindowCycleView *m_view = nullptr;
    base::Subscription m_windowRemoved;
    base::Timer m_showTimer;
    bool m_cycling = false;
    // The windows being cycled through on the active desk, most recently used
    // first.
    std::vector<Window *> m_windows;
    int m_currentIndex = 0;
    bool m_viewShown = false;
    std::optional<base::PointF> m_pointerOrigin;
    // Wheel travel not yet turned into rows; a touchpad sends fractions of a
    // click at a time.
    double m_scrollUnits = 0;
};

} // namespace viginity::wm

#endif // VIGINITY_WM_WINDOW_CYCLE_CONTROLLER_H_
