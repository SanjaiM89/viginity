// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#ifndef SYNTAXTHEME_H
#define SYNTAXTHEME_H

#include "syntax.h"

#include "ui/geometry.h"

// The text area's own colours and one per syntax style, in a light and a dark
// variant that follow the system appearance.
struct SyntaxTheme
{
    viginity::ui::Color background;
    viginity::ui::Color text;
    viginity::ui::Color gutterText;
    viginity::ui::Color currentLine;
    viginity::ui::Color selection;
    viginity::ui::Color match;
    viginity::ui::Color currentMatch;
    viginity::ui::Color bracket;
    viginity::ui::Color whitespace;
    viginity::ui::Color styles[int(SyntaxStyle::Count)];

    static SyntaxTheme theme(bool dark, viginity::ui::Color accent);
    // The background the theme gives the text area, which the window takes.
    static viginity::ui::Color windowBackground(bool dark);
};

#endif
