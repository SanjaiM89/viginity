// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "log.h"

namespace services {

const viginity::base::LogCategory &log()
{
    static const viginity::base::LogCategory category("viginity.services");
    return category;
}

} // namespace services
