// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

// The Viginity application chooser: the dialog the AppChooser portal opens to
// let the user pick the application that opens a file, and, when the user
// ticks the box, the application the type opens with from then on.

#include "base/application_registry.h"
#include "base/desktop_entry.h"
#include "base/i18n.h"
#include "ui/application.h"
#include "ui/cell_layout.h"
#include "ui/check_box.h"
#include "ui/color_provider.h"
#include "ui/dialog_window.h"
#include "ui/icon.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "ui/layout.h"
#include "ui/painter.h"
#include "ui/scroll_view.h"
#include "ui/theme.h"
#include "ui/window.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace viginity;
using namespace viginity::ui;

namespace {

constexpr double kWindowWidth = 460;
constexpr double kWindowHeight = 500;
constexpr double kRowHeight = 56;
constexpr double kRowIconSize = 32;
constexpr double kRowPadding = 12;
constexpr double kRowTextLeft = 56;

// The application's desktop file id, as the portal speaks it.
std::string withoutDesktop(const std::string &id)
{
    static const std::string suffix = ".desktop";
    if (id.size() > suffix.size() && id.compare(id.size() - suffix.size(), suffix.size(), suffix) == 0)
        return id.substr(0, id.size() - suffix.size());
    return id;
}

class AppRow : public View
{
public:
    AppRow(std::string id, std::shared_ptr<const base::DesktopEntry> entry)
        : m_id(std::move(id))
    {
        const std::string name = entry && !entry->name.empty() ? entry->name : m_id;
        std::string comment;
        if (entry) {
            comment = entry->comment;
            if (comment.empty())
                comment = entry->genericName;
        }

        const std::string icon = entry && !entry->icon.empty() ? entry->icon : "application-x-executable";
        m_icon = addChild<ThemeIcon>(icon, kRowIconSize);
        m_name = addChild<Label>(name);
        m_name->setElide(Label::Elide::Right);
        m_comment = addChild<Label>(comment);
        m_comment->setFontSize(Theme::current().smallFontSize());
        m_comment->setElide(Label::Elide::Right);
        m_comment->setVisible(!comment.empty());

        setTracksHover(true);
    }

    const std::string &id() const { return m_id; }

    void setSelected(bool selected)
    {
        if (selected == m_selected)
            return;
        m_selected = selected;
        const Theme &theme = Theme::current();
        m_name->setColor(selected ? theme.highlightedText : theme.text);
        m_comment->setColor(selected ? theme.highlightedText : theme.disabledText);
        requestPaint();
    }

    std::function<void(AppRow *)> onClicked;
    std::function<void(AppRow *)> onActivated;

    SizeF sizeHint() const override { return {kWindowWidth - 48, kRowHeight}; }

protected:
    void layout() override
    {
        const double height = geometry().height;
        m_icon->setGeometry({kRowPadding, (height - kRowIconSize) / 2, kRowIconSize, kRowIconSize});
        const double width = std::max(0.0, geometry().width - kRowTextLeft - kRowPadding);
        if (m_comment->isVisible()) {
            m_name->setGeometry({kRowTextLeft, 9, width, 20});
            m_comment->setGeometry({kRowTextLeft, 30, width, 16});
        } else {
            m_name->setGeometry({kRowTextLeft, (height - 20) / 2, width, 20});
        }
    }

    void paint(Painter &painter) override
    {
        const Theme &theme = Theme::current();
        if (m_selected)
            painter.drawSmoothRectangle(localRect(), theme.smallRadius, theme.highlight);
        else if (isHovered())
            painter.drawSmoothRectangle(localRect(), theme.smallRadius, color(ColorId::ItemPressed));
    }

    bool acceptsPointer() const override { return true; }
    bool acceptsFocus() const override { return true; }

    void hoverChanged() override { requestPaint(); }

    void pointerPress(const PointerEvent &event) override
    {
        if (event.button != MouseButton::Left)
            return;
        if (onClicked)
            onClicked(this);
        if (event.clickCount >= 2 && onActivated)
            onActivated(this);
    }

private:
    std::string m_id;
    ThemeIcon *m_icon;
    Label *m_name;
    Label *m_comment;
    bool m_selected = false;
};

class Chooser
{
public:
    Chooser(Application &application, std::vector<std::string> choices, std::string lastChoice,
            std::string parent, std::string description, std::string contentType)
        : m_application(application)
        , m_choices(std::move(choices))
        , m_lastChoice(withoutDesktop(std::move(lastChoice)))
        , m_contentType(std::move(contentType))
    {
        const Theme &theme = Theme::current();

        m_window.setTitle(i18n::tr("Open With"));
        m_window.resize({kWindowWidth, kWindowHeight});
        m_window.setMinimumSize({380, 320});
        m_window.setUserResizable(false);
        m_window.setSkipTaskbar(true);
        if (!parent.empty())
            m_window.setTransientForForeign(parent, true);
        m_window.onCloseRequested = [this] { m_application.quit(0); };
        m_window.addShortcut(NoModifier, key::Escape, [this] { m_application.quit(0); });
        m_window.addShortcut(NoModifier, key::Return, [this] { accept(); });
        m_window.addShortcut(NoModifier, key::KeypadEnter, [this] { accept(); });

        auto root = std::make_unique<ColumnLayout>();
        root->setPadding({20, 20, 20, 20});
        root->setSpacing(12);

        Label *title = root->addChild<Label>(i18n::tr("Open With"));
        title->setFontSize(theme.fontSize() * 1.25);
        title->setWeight(600);

        if (!description.empty()) {
            Label *subtitle = root->addChild<Label>(std::move(description));
            subtitle->setColor(theme.disabledText);
            subtitle->setElide(Label::Elide::Middle);
        }

        m_scroll = root->addChild<ScrollView>();
        m_scroll->setLayoutHints({.fillWidth = true, .fillHeight = true, .minimumHeight = 200});
        m_scroll->setVerticalBarPolicy(ScrollView::BarPolicy::AsNeeded);
        m_list = m_scroll->setContent<ColumnLayout>();
        m_list->setSpacing(2);

        m_remember = root->addChild<CheckBox>(i18n::tr("Always use this application for this type"));
        m_remember->setLayoutHints({.fillWidth = true});
        m_remember->setEnabled(!m_contentType.empty());

        Row *buttons = root->addChild<Row>();
        buttons->setLayoutHints({.fillWidth = true});
        buttons->setSpacing(8);
        buttons->addStretch();

        DialogButton *cancel = buttons->addChild<DialogButton>(i18n::tr("Cancel"));
        cancel->onClicked = [this] { m_application.quit(0); };
        m_open = buttons->addChild<DialogButton>(i18n::tr("Open"), true);
        m_open->setEnabled(false);
        m_open->onClicked = [this] { accept(); };

        m_window.setContentView(std::move(root));
        m_changed = base::ApplicationRegistry::instance(&m_application.loop()).changed.connect([this] { rebuild(); });
        rebuild();
    }

    void show()
    {
        m_window.show();
        m_window.activate();
    }

private:
    void rebuild()
    {
        const std::string wanted = m_selected.empty() ? m_lastChoice : m_selected;
        m_rows.clear();
        while (!m_list->children().empty())
            (void)m_list->takeChild(m_list->children().front().get());

        auto &registry = base::ApplicationRegistry::instance(&m_application.loop());
        AppRow *selected = nullptr;
        for (const std::string &choice : m_choices) {
            const std::string id = withoutDesktop(choice);
            auto entry = registry.byId(id);
            AppRow *row = m_list->addChild<AppRow>(id, entry);
            LayoutHints hints;
            hints.fillWidth = true;
            hints.preferredHeight = kRowHeight;
            hints.minimumHeight = kRowHeight;
            hints.maximumHeight = kRowHeight;
            row->setLayoutHints(hints);
            row->onClicked = [this](AppRow *row) { select(row); };
            row->onActivated = [this](AppRow *) { accept(); };
            m_rows.push_back(row);
            if (id == wanted)
                selected = row;
        }

        if (!selected && !m_rows.empty())
            selected = m_rows.front();
        m_selected = selected ? selected->id() : std::string();
        for (AppRow *row : m_rows)
            row->setSelected(row == selected);
        m_open->setEnabled(selected != nullptr);
    }

    void select(AppRow *selected)
    {
        m_selected = selected->id();
        for (AppRow *row : m_rows)
            row->setSelected(row == selected);
        m_open->setEnabled(true);
    }

    void accept()
    {
        if (m_selected.empty())
            return;
        std::printf("choice=%s\nset-default=%d\n", m_selected.c_str(), m_remember->isChecked() ? 1 : 0);
        std::fflush(stdout);
        m_application.quit(0);
    }

    Application &m_application;
    std::vector<std::string> m_choices;
    std::string m_lastChoice;
    std::string m_contentType;
    Window m_window;
    ScrollView *m_scroll = nullptr;
    ColumnLayout *m_list = nullptr;
    CheckBox *m_remember = nullptr;
    DialogButton *m_open = nullptr;
    std::vector<AppRow *> m_rows;
    std::string m_selected;
    base::Subscription m_changed;
};

void usage(const char *program)
{
    std::printf("Usage: %s [options]\n"
                "Viginity application chooser\n"
                "\n"
                "Options:\n"
                "  --choice <desktop-id>      An application to offer (repeatable)\n"
                "  --last-choice <desktop-id> The application selected last time\n"
                "  --content-type <type>      The MIME type to make the pick's default\n"
                "  --description <text>       What the file is called\n"
                "  --parent-window <handle>   The portal's parent window handle\n",
                program);
}

} // namespace

int main(int argc, char **argv)
{
    std::vector<std::string> choices;
    std::string lastChoice;
    std::string parent;
    std::string description;
    std::string contentType;

    const auto value = [&](int &index, const std::string &argument, const std::string &name, std::string &output) {
        if (argument == name) {
            if (index + 1 >= argc)
                return false;
            output = argv[++index];
            return true;
        }
        if (argument.starts_with(name + "=")) {
            output = argument.substr(name.size() + 1);
            return true;
        }
        return false;
    };

    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "-h" || argument == "--help") {
            usage(argv[0]);
            return 0;
        }
        std::string choice;
        if (value(i, argument, "--choice", choice)) {
            choices.push_back(withoutDesktop(choice));
        } else if (value(i, argument, "--last-choice", lastChoice)) {
        } else if (value(i, argument, "--content-type", contentType)) {
        } else if (value(i, argument, "--description", description)) {
        } else if (value(i, argument, "--parent-window", parent)) {
        } else {
            std::fprintf(stderr, "Unknown option '%s'.\n", argument.c_str());
            return 1;
        }
    }

    Application application(argc, argv);
    application.setApplicationId("viginity-appchooser");
    i18n::setDomain("xdg-desktop-portal-viginity");

    Chooser chooser(application, std::move(choices), std::move(lastChoice), std::move(parent), std::move(description),
                    std::move(contentType));
    chooser.show();
    return application.run();
}
