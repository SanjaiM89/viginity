// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VIGINITY_CORE_PROCESS_ENVIRONMENT_H_
#define VIGINITY_CORE_PROCESS_ENVIRONMENT_H_

#include <string>
#include <vector>

namespace viginity {

std::vector<std::string> childEnvironment();

} // namespace viginity

#endif // VIGINITY_CORE_PROCESS_ENVIRONMENT_H_
