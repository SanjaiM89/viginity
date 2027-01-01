// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VIGINITY_SHELL_COMMON_TEXT_MATCH_H_
#define VIGINITY_SHELL_COMMON_TEXT_MATCH_H_

#include <string>
#include <string_view>

namespace viginity::shell {

bool containsIgnoringCase(std::string_view text, std::string_view needle);

std::string toLower(std::string_view text);

} // namespace viginity::shell

#endif // VIGINITY_SHELL_COMMON_TEXT_MATCH_H_
