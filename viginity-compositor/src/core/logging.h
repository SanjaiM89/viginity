// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VIGINITY_CORE_LOGGING_H_
#define VIGINITY_CORE_LOGGING_H_

#include <string_view>

#include "base/logging.h"

namespace viginity::core {

using LogCategory = base::LogCategory;

// Applies `rules` (base::logging::setRules syntax) to every category.
void setLoggingRules(std::string_view rules);

} // namespace viginity::core

extern const viginity::core::LogCategory cfWayland;
extern const viginity::core::LogCategory cfSession;
extern const viginity::core::LogCategory cfDrm;
extern const viginity::core::LogCategory cfRender;
extern const viginity::core::LogCategory cfScene;
extern const viginity::core::LogCategory cfCompositor;
extern const viginity::core::LogCategory cfInput;
extern const viginity::core::LogCategory cfInputTransitions;
extern const viginity::core::LogCategory cfCursorTransitions;

#endif // VIGINITY_CORE_LOGGING_H_
