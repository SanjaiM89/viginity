// Copyright 2012 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE.chromium file.
//
// Upstream: chromium/src/ash/wm/window_cycle/window_cycle_controller.cc
//           window_cycle_list.cc and window_cycle_event_filter.cc
// Revision: 8abbac30b9cf2fe976422c58c000c94685648b65

#include "wm/window_cycle_controller.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include <xkbcommon/xkbcommon-keysyms.h>

#include "core/logging.h"
#include "core/main_loop.h"
#include "display/display_manager.h"
#include "input/seat.h"
#include "input/types.h"
#include "wm/activation.h"
#include "wm/desks/desks_controller.h"
#include "wm/mru_window_tracker.h"
#include "wm/toplevel_event_handler.h"
#include "wm/window.h"
#include "wm/window_manager.h"
#include "wm/window_state.h"

namespace viginity::wm {

WindowCycleController::WindowCycleController(WindowManager *manager, MruWindowTracker *mruTracker)
    : m_manager(manager)
    , m_mruTracker(mruTracker)
    , m_showTimer(core::mainLoop())
{
    m_windowRemoved = m_manager->windowRemoved.connect([this](Window *window) {
        onWindowRemoved(window);
    });
    m_showTimer.setSingleShot(true);
    m_showTimer.setInterval(std::chrono::milliseconds(kShowDelayMs));
    m_showTimer.onTimeout = [this] {
        showView();
    };
}

WindowCycleController::~WindowCycleController()
{
    m_windowRemoved.reset();
}

bool WindowCycleController::canCycle() const
{
    if (!m_manager->allowsActivation())
        return false;
    if (m_manager->eventHandler()->draggedWindow())
        return false;
    return true;
}

void WindowCycleController::handleCycleWindow(Direction direction)
{
    if (!canCycle())
        return;
    const bool starting = !m_cycling;
    if (starting)
        startCycling();
    step(direction, starting);
}

void WindowCycleController::completeCycling()
{
    if (m_cycling)
        stopCycling(/*accept=*/true);
}

void WindowCycleController::cancelCycling()
{
    if (m_cycling)
        stopCycling(/*accept=*/false);
}

void WindowCycleController::setView(WindowCycleView *view)
{
    if (view == m_view)
        return;
    hideView();
    m_view = view;
    if (m_cycling && !m_showTimer.isActive())
        showView();
}

std::vector<Window *> WindowCycleController::entries() const
{
    return m_windows;
}

void WindowCycleController::showViewNowForTesting()
{
    m_showTimer.stop();
    showView();
}

bool WindowCycleController::onKey(uint32_t keysym, bool pressed)
{
    if (!m_cycling)
        return false;
    if (!pressed)
        return true;
    switch (keysym) {
    case XKB_KEY_Escape:
        cancelCycling();
        break;
    case XKB_KEY_grave:
    case XKB_KEY_Left:
        step(Direction::Backward, false);
        break;
    case XKB_KEY_Right:
        step(Direction::Forward, false);
        break;
    case XKB_KEY_q:
        // The list follows as its windows close; one asking about unsaved
        // work stays.
        if (!m_windows.empty())
            m_manager->quitApplication(m_windows[m_currentIndex]);
        break;
    case XKB_KEY_h:
        if (!m_windows.empty()) {
            Window *window = m_windows[m_currentIndex];
            if (window->isHidden())
                m_manager->unhideApplication(window);
            else
                m_manager->hideApplication(window);
        }
        break;
    default:
        break;
    }
    return true;
}

void WindowCycleController::onPointerMotion(const base::PointF &location)
{
    if (!m_cycling || !isViewShown())
        return;
    if (m_pointerOrigin) {
        const base::PointF moved = location - *m_pointerOrigin;
        if (std::hypot(moved.x(), moved.y()) <= kMouseMovementThreshold)
            return;
        m_pointerOrigin.reset();
    }
    const int index = m_view->windowCycleEntryAt(location);
    if (index < 0 || index >= static_cast<int>(m_windows.size()) || index == m_currentIndex)
        return;
    m_currentIndex = index;
    m_view->selectWindowCycleEntry(m_currentIndex);
}

bool WindowCycleController::onPointerButtonPressed(const base::PointF &location)
{
    if (!m_cycling)
        return false;
    if (!isViewShown()) {
        completeCycling();
        return false;
    }
    const int index = m_view->windowCycleEntryAt(location);
    if (index >= 0 && index < static_cast<int>(m_windows.size())) {
        m_currentIndex = index;
        completeCycling();
    }
    return true;
}

bool WindowCycleController::onPointerAxis(const base::PointF &location, const base::PointF &offset)
{
    if (!m_cycling || !isViewShown() || !m_view)
        return false;
    // Only over the list: elsewhere, cycling has no use for the wheel either.
    if (!m_view->windowCycleViewContains(location))
        return false;
    // A wheel click is kAxisUnitsPerClick; a touchpad's fractions add up to one.
    m_scrollUnits += offset.y();
    while (std::abs(m_scrollUnits) >= input::kAxisUnitsPerClick) {
        const int rows = m_scrollUnits > 0 ? 1 : -1;
        m_scrollUnits -= rows * input::kAxisUnitsPerClick;
        m_view->scrollWindowCycleRows(rows);
    }
    return true;
}

void WindowCycleController::startCycling()
{
    m_windows.clear();
    // One entry per window, on the desk in use: another desk's windows are
    // out of reach from here until the user switches desks. A window on every
    // desk, or one the desks controller has not assigned, belongs here too.
    const DesksController *desks = m_manager->desks();
    for (Window *window : m_mruTracker->buildWindowListForCycling()) {
        if (desks && desks->deskOf(window) && !desks->belongsToActiveDesk(window))
            continue;
        m_windows.push_back(window);
    }
    m_currentIndex = 0;
    m_cycling = true;
    m_pointerOrigin.reset();
    m_scrollUnits = 0;
    if (const input::Seat *seat = m_manager->seat())
        m_pointerOrigin = seat->pointerLocation();
    m_showTimer.start();
    CF_DEBUG(cfInputTransitions) << "window cycle started over" << m_windows.size() << "windows";
}

void WindowCycleController::step(Direction direction, bool startingCycle)
{
    if (m_windows.empty())
        return;

    int offset = direction == Direction::Forward ? 1 : -1;
    // When the first window is not the active one - every window is
    // minimized, or the desktop has the keyboard - the first forward step
    // goes to it rather than past it. A window with a modal dialog stands for
    // the dialog, which is the window actually active.
    if (startingCycle && direction == Direction::Forward) {
        Window *active = m_manager->activation()->activeWindow();
        if (!active || m_manager->activation()->activatableFor(m_windows.front()) != active) {
            offset = 0;
            m_currentIndex = 0;
        }
    }

    const int count = static_cast<int>(m_windows.size());
    const int index = ((m_currentIndex + offset) % count + count) % count;
    if (index == m_currentIndex && !startingCycle)
        return;
    m_currentIndex = index;
    if (isViewShown())
        m_view->selectWindowCycleEntry(m_currentIndex);
}

void WindowCycleController::stopCycling(bool accept)
{
    m_cycling = false;
    m_scrollUnits = 0;
    m_showTimer.stop();
    hideView();
    const auto windows = std::exchange(m_windows, {});
    if (accept && !windows.empty())
        switchToWindow(windows[m_currentIndex]);
    CF_DEBUG(cfInputTransitions) << "window cycle" << (accept ? "completed" : "cancelled");
}

void WindowCycleController::switchToWindow(Window *window)
{
    if (!window)
        return;
    // Switching to a hidden window brings its application back, as one on
    // another desk is brought back by switching desks.
    if (window->isHidden())
        m_manager->unhideApplication(window);
    // A window whose application is not hidden but that was minimized comes
    // back on its own.
    if (window->state()->isMinimized())
        window->restore();
    m_manager->raise(window);
    m_manager->activation()->activate(window);
}

void WindowCycleController::showView()
{
    if (!m_cycling || !m_view || m_windows.empty())
        return;
    m_viewShown = true;
    m_view->showWindowCycle(entries(), m_currentIndex, outputForView());
}

void WindowCycleController::hideView()
{
    if (!std::exchange(m_viewShown, false))
        return;
    if (m_view)
        m_view->hideWindowCycle();
}

std::string WindowCycleController::outputForView() const
{
    const display::DisplayManager *displays = m_manager->displayManager();
    if (!displays || !displays->applied())
        return {};
    const base::Rect bounds = m_manager->outputForNewWindow();
    for (const auto &logical : displays->applied()->logicalDisplays) {
        if (logical.bounds == bounds)
            return logical.waylandName;
    }
    return {};
}

void WindowCycleController::onWindowRemoved(Window *window)
{
    if (!m_cycling)
        return;
    const auto it = std::find(m_windows.begin(), m_windows.end(), window);
    if (it == m_windows.end())
        return;
    const int index = static_cast<int>(it - m_windows.begin());
    m_windows.erase(it);
    if (m_windows.empty()) {
        stopCycling(/*accept=*/false);
        return;
    }
    if (index < m_currentIndex || m_currentIndex >= static_cast<int>(m_windows.size()))
        --m_currentIndex;
    if (isViewShown())
        showView();
}

} // namespace viginity::wm
