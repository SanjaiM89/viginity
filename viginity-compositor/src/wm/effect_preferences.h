// Copyright 2026 Jordi Gomez <gnugomez@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VIGINITY_WM_EFFECT_PREFERENCES_H_
#define VIGINITY_WM_EFFECT_PREFERENCES_H_

namespace viginity::wm {

// compositor.conf's [Effects].
struct EffectPreferences {
    double genieDurationMs = 490;
    double genieGridResolution = 30;
};

// Read again only when the file has changed since.
const EffectPreferences &effectPreferences();

} // namespace viginity::wm

#endif // VIGINITY_WM_EFFECT_PREFERENCES_H_
