// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "config.h"
#include "WKDisplaySync.h"

#include "DisplayVBlankMonitorViginity.h"

using namespace WebKit;

void WKDisplaySyncSetClient(const WKDisplaySyncClient* client)
{
    DisplayVBlankMonitorViginity::setClient(client);
}

void WKDisplaySyncFired()
{
    DisplayVBlankMonitorViginity::fired();
}
