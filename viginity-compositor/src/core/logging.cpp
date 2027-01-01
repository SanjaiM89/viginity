// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "core/logging.h"

namespace viginity::core {

void setLoggingRules(std::string_view rules)
{
    base::logging::setRules(rules);
}

} // namespace viginity::core

const viginity::core::LogCategory cfWayland("viginity.wayland");
const viginity::core::LogCategory cfSession("viginity.session");
const viginity::core::LogCategory cfDrm("viginity.drm");
const viginity::core::LogCategory cfRender("viginity.render");
const viginity::core::LogCategory cfScene("viginity.scene");
const viginity::core::LogCategory cfCompositor("viginity.compositor");
const viginity::core::LogCategory cfInput("viginity.input");
const viginity::core::LogCategory cfInputTransitions("viginity.input.transitions");
const viginity::core::LogCategory cfCursorTransitions("viginity.cursor.transitions");
