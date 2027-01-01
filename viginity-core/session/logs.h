// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "base/logging.h"

inline const viginity::base::LogCategory& sessionLog()
{
    static const viginity::base::LogCategory category("viginity.session");
    return category;
}
