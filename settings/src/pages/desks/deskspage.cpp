// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "base/i18n.h"
#include "base/signal.h"
#include "pages/desks/desks.h"
#include "ui/dialog_window.h"
#include "ui/icon.h"
#include "ui/label.h"
#include "ui/layout.h"
#include "ui/text_field.h"
#include "ui/theme.h"
#include "widgets/card.h"
#include "widgets/formdialog.h"
#include "widgets/iconbutton.h"
#include "widgets/listrow.h"
#include "widgets/sections.h"
#include "widgets/standardbutton.h"
#include "window/page.h"
#include "window/pagelist.h"
#include "window/settingswindow.h"

using namespace viginity;
using namespace viginity::ui;
using viginity::i18n::format;
using viginity::i18n::tr;

namespace settings {

namespace {

// The check before the name of the desktop the user is on.
class ActiveMark : public View
{
public:
    ActiveMark() { m_check = addChild<Icon>("check", 16); }

    void setActive(bool active) { m_check->setVisible(active); }

    Icon* check() const { return m_check; }

    SizeF sizeHint() const override { return {16, 16}; }

protected:
    void layout() override
    {
        m_check->setColor(Theme::current().highlight);
        m_check->setGeometry(localRect());
    }

private:
    Icon* m_check;
};

// A wrapped secondary text in a padded card.
class NoteCard : public Card
{
public:
    explicit NoteCard(std::string text)
    {
        m_label = addChild<Label>(std::move(text));
        m_label->setWrap(true);
        m_label->setLayoutHints({.fillWidth = true});
    }

protected:
    void layout() override
    {
        m_label->setColor(Theme::current().disabledText);
        Card::layout();
    }

private:
    Label* m_label;
};

std::string deskName(const std::string& name, int index)
{
    if (!name.empty())
        return name;
    return format(tr("Desk {number}"), {{"number", std::to_string(index + 1)}});
}

IconButton* addAction(ListRow* row, const std::string& glyph, const std::string& tooltip, bool enabled)
{
    auto* button = row->addContent<IconButton>(glyph, 20);
    button->setToolTip(tooltip);
    button->setEnabled(enabled);
    button->setColor(enabled ? Theme::current().text : Theme::current().disabledText);
    return button;
}

// One desktop: its name, a check while it is active, and the actions that
// rename it, move it, or remove it.
class DeskRow : public ListRow
{
public:
    DeskRow(int index, int count, const std::string& name, bool active, bool canRemove, bool busy)
        : ListRow(name)
    {
        m_mark = setLeading<ActiveMark>();
        m_mark->setActive(active);
        m_mark->check()->setName("desks:check" + std::to_string(index));

        m_up = addAction(this, "chevron-up", tr("Move up"), !busy && index > 0);
        m_up->setName("desks:up" + std::to_string(index));
        m_up->setVisible(index > 0);
        m_up->onClicked = [this, index] {
            if (onMove)
                onMove(index, index - 1);
        };

        m_down = addAction(this, "chevron-down", tr("Move down"), !busy && index + 1 < count);
        m_down->setName("desks:down" + std::to_string(index));
        m_down->setVisible(index + 1 < count);
        m_down->onClicked = [this, index] {
            if (onMove)
                onMove(index, index + 1);
        };

        m_rename = addAction(this, themeIconPath("edit-rename", 22), tr("Rename"), !busy);
        m_rename->setName("desks:rename" + std::to_string(index));
        m_rename->onClicked = [this, index] {
            if (onRename)
                onRename(index);
        };

        m_remove = addAction(this, themeIconPath("edit-delete", 22), tr("Remove"), !busy && canRemove);
        m_remove->setName("desks:remove" + std::to_string(index));
        m_remove->setVisible(canRemove);
        m_remove->onClicked = [this, index] {
            if (onRemove)
                onRemove(index);
        };

        setEnabled(!busy);
        onClicked = [this, index] {
            if (onActivate)
                onActivate(index);
        };
    }

    std::function<void(int)> onActivate;
    std::function<void(int, int)> onMove;
    std::function<void(int)> onRename;
    std::function<void(int)> onRemove;

    ActiveMark* mark() const { return m_mark; }

private:
    ActiveMark* m_mark;
    IconButton* m_up;
    IconButton* m_down;
    IconButton* m_rename;
    IconButton* m_remove;
};

// The name of one desktop; an empty name goes back to the default one the
// compositor words itself.
class RenameDeskDialog : public FormDialog
{
public:
    RenameDeskDialog(SettingsWindow& parent, const std::string& name,
                     std::function<void(const std::string&)> renamed)
        : FormDialog(parent, tr("Rename Desktop"), 420)
        , m_renamed(std::move(renamed))
    {
        m_name = content()->addChild<TextField>(name);
        m_name->setName("desks:renameField");
        m_name->setPlaceholder(tr("Desktop name"));
        m_name->setLayoutHints({.fillWidth = true});

        RowLayout* buttons = addButtonRow();
        DialogButton* cancel = buttons->addChild<DialogButton>(tr("Cancel"));
        cancel->setName("desks:renameCancel");
        cancel->onClicked = [this] { requestClose(); };
        DialogButton* rename = buttons->addChild<DialogButton>(tr("Rename"), true);
        rename->setName("desks:renameConfirm");
        rename->onClicked = [this] {
            if (m_renamed)
                m_renamed(m_name->text());
            close();
        };

        onShown = [this] {
            m_name->setFocus();
            m_name->selectAll();
        };
    }

private:
    std::function<void(const std::string&)> m_renamed;
    TextField* m_name;
};

class DesksPage : public Page
{
public:
    explicit DesksPage(SettingsWindow& window)
        : Page(window, tr("Virtual Desktops"))
    {
        m_unavailable = content()->addChild<NoteCard>(
                tr("Virtual desktops are managed by the Viginity compositor. They are not available in "
                   "this session."));
        m_unavailable->setName("desks:unavailable");

        m_section = content()->addChild<Section>(tr("Desktops"));
        m_section->setName("desks:section");
        m_card = m_section->addChild<Card>(Card::Style::List);
        m_card->setName("desks:card");

        m_add = m_section->addChild<StandardButton>(tr("Add Desktop"));
        m_add->setName("desks:add");
        m_add->onClicked = [this] { m_desks.addDesk(); };

        m_note = m_section->addChild<Footnote>();
        m_note->setName("desks:note");

        m_changed = m_desks.changed.connect([this] { update(); });
        update();
    }

private:
    void update()
    {
        const bool available = m_desks.isAvailable();
        m_unavailable->setVisible(!available);
        m_section->setVisible(available);

        while (!m_card->children().empty())
            m_card->takeChild(m_card->children().front().get());

        if (!available) {
            m_add->setVisible(false);
            return;
        }

        const int count = m_desks.count();
        const int active = m_desks.active();
        const bool busy = m_desks.isBusy();
        const bool canRemove = m_desks.canRemove();
        const auto& names = m_desks.names();
        for (int i = 0; i < count; ++i) {
            DeskRow* row = m_card->addChild<DeskRow>(i, count, deskName(names[size_t(i)], i),
                                                     i == active, canRemove, busy);
            row->setName("desks:row" + std::to_string(i));
            row->onActivate = [this](int index) { m_desks.activateDesk(index); };
            row->onMove = [this](int from, int to) { m_desks.moveDesk(from, to); };
            row->onRename = [this](int index) { rename(index); };
            row->onRemove = [this](int index) { remove(index); };
        }

        m_add->setVisible(m_desks.canAdd());
        m_add->setEnabled(!busy);
        if (count >= m_desks.maximum()) {
            m_note->setText(format(tr("This is the maximum of {max} desktops."),
                                   {{"max", std::to_string(m_desks.maximum())}}));
        } else {
            m_note->setText(tr("Click a desktop to switch to it. Use the buttons to rename it, move it, or "
                               "remove it."));
        }
    }

    void rename(int index)
    {
        const auto& names = m_desks.names();
        if (index < 0 || index >= int(names.size()))
            return;
        m_rename = std::make_unique<RenameDeskDialog>(
                settingsWindow(), deskName(names[size_t(index)], index), [this, index](const std::string& name) {
                    m_desks.renameDesk(index, name);
                });
        m_rename->show();
    }

    void remove(int index)
    {
        const auto& names = m_desks.names();
        if (index < 0 || index >= int(names.size()))
            return;
        m_confirm = std::make_unique<ConfirmDialog>(
                &settingsWindow().window(), tr("Remove Desktop"),
                format(tr("Remove “{name}”? Its windows move to another desktop."),
                       {{"name", deskName(names[size_t(index)], index)}}));
        m_confirm->setCancelText(tr("Cancel"));
        m_confirm->setConfirmText(tr("Remove"));
        m_confirm->setDestructive(true);
        m_confirm->onAccepted = [this, index] { m_desks.removeDesk(index); };
        m_confirm->show();
    }

    Desks m_desks;
    base::Subscription m_changed;
    NoteCard* m_unavailable;
    Section* m_section;
    Card* m_card;
    StandardButton* m_add;
    Footnote* m_note;
    std::unique_ptr<RenameDeskDialog> m_rename;
    std::unique_ptr<ConfirmDialog> m_confirm;
};

} // namespace

static const PageRegistration registration("desks", [](SettingsWindow& window) -> std::unique_ptr<Page> {
    return std::make_unique<DesksPage>(window);
});

} // namespace settings
