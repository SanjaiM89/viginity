// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by the BSD-style license that can be
// found in the LICENSE file.

#ifndef VIGINITY_SCENE_ANIMATION_TYPES_H_
#define VIGINITY_SCENE_ANIMATION_TYPES_H_

namespace viginity::scene {

enum class MinimizeEffect : int {
    Scale = 0,
    Genie = 1,
};

constexpr MinimizeEffect minimizeEffectFromInt(int value)
{
    return value == int(MinimizeEffect::Genie) ? MinimizeEffect::Genie : MinimizeEffect::Scale;
}

} // namespace viginity::scene

#endif // VIGINITY_SCENE_ANIMATION_TYPES_H_
