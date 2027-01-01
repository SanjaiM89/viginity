// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "application.h"

#include "base/i18n.h"
#include "ui/application.h"

int main(int argc, char *argv[])
{
    viginity::ui::Application app(argc, argv);
    app.setApplicationId("viginity-services");
    viginity::i18n::setDomain("viginity-core");
    Application services;
    return app.run();
}
