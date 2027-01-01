// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "ui/geometry.h"
#include "world/sky.h"

namespace clockapp::world {

// The colours of a city's face and card at its sky, blended continuously
// from night through twilight to day, for the window's dark page.
struct SkyPalette
{
    // The face's dial, top to bottom.
    viginity::ui::Color dialTop;
    viginity::ui::Color dialBottom;
    viginity::ui::Color rim;
    viginity::ui::Color ticks;
    viginity::ui::Color numerals;
    viginity::ui::Color hands;
    viginity::ui::Color handShadow;
    // Over the card's top, fading into the card.
    viginity::ui::Color glow;
    // Stars over the dial, 0 by day.
    double stars = 0;

    static SkyPalette of(const Sky& sky);
};

viginity::ui::Color mix(viginity::ui::Color a, viginity::ui::Color b, double t);

// The second hand, the same in every sky.
inline constexpr viginity::ui::Color kSecondHand = viginity::ui::Color::rgb(0xFF7A1A);

} // namespace clockapp::world
