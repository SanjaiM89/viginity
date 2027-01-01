// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "dialogs/formatdialog.h"
#include "core/fileitem.h"
#include "views/style.h"

#include "base/event_loop.h"
#include "base/i18n.h"
#include "ui/cell_layout.h"
#include "ui/check_box.h"
#include "ui/combo_box.h"
#include "ui/dialog_window.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "ui/layout.h"
#include "ui/progress_bar.h"
#include "ui/text_field.h"
#include "ui/theme.h"
#include "ui/window.h"

#include <algorithm>
#include <cmath>

using viginity::i18n::format;
using viginity::i18n::tr;

namespace fm {

using diskformat::BlockInfo;

namespace {

// The form's label column, as wide as "Allocation unit size:" needs.
constexpr double kLabelWidth = 138;

ui::Label* formLabel(ui::CellLayout& parent, const std::string& text)
{
    auto* label = parent.addChild<ui::Label>(text);
    label->setLayoutHints({.preferredWidth = kLabelWidth});
    return label;
}

void endActions(ui::ColumnLayout& parent, ui::RowLayout*& actions)
{
    actions = parent.addChild<ui::RowLayout>();
    actions->setSpacing(8);
    ui::LayoutHints hints {.horizontalAlignment = ui::Alignment::End};
    hints.margins.top = 4;
    actions->setLayoutHints(hints);
}

} // namespace

class FormatVolumeDialog::Content : public ui::ColumnLayout
{
public:
    explicit Content(FormatVolumeDialog* dialog)
        : m_dialog(dialog)
    {
        setSpacing(12);
        // The dialog pads the sides and the bottom; the top takes 16 more.
        setPadding({0, 16, 0, 0});

        switch (dialog->m_state) {
        case State::Blocked: {
            auto* message = addChild<ui::Label>(dialog->m_blockedReason);
            message->setWrap(true);
            message->setLayoutHints({.fillWidth = true});
            ui::RowLayout* actions = nullptr;
            endActions(*this, actions);
            auto* close = actions->addChild<ui::DialogButton>(tr("Close"), true);
            close->onClicked = [this] { m_dialog->m_dialog->close(); };
            break;
        }
        case State::Form: {
            const BlockInfo& block = dialog->m_block;
            // Before UDisks2 answers there is no device path yet; the size
            // alone fills the line, at the same height either way.
            auto* intro = addChild<ui::Label>(block.device.empty()
                                                      ? formatSize(dialog->blockSize())
                                                      : format(tr("{device} · {size}"),
                                                               {{"device", block.device},
                                                                {"size", formatSize(dialog->blockSize())}}));
            intro->setColor(ui::ColorId::DisabledText);
            intro->setLayoutHints({.fillWidth = true});

            auto* capacityRow = addChild<ui::RowLayout>();
            capacityRow->setSpacing(12);
            formLabel(*capacityRow, tr("Capacity:"));
            auto* capacity = capacityRow->addChild<ui::Label>(formatSize(dialog->blockSize()));
            capacity->setLayoutHints({.fillWidth = true});

            auto* typeRow = addChild<ui::RowLayout>();
            typeRow->setSpacing(12);
            formLabel(*typeRow, tr("File system:"));
            m_type = typeRow->addChild<ui::ComboBox>();
            m_type->setLayoutHints({.fillWidth = true});
            m_type->setName("format:type");
            std::vector<std::string> types;
            for (const std::string& type : dialog->m_supported)
                types.push_back(diskformat::fileSystemName(type));
            m_type->setItems(types);
            m_type->setCurrentIndex(dialog->typeIndex());
            m_type->onActivated = [this](int index) { selectType(index); };

            auto* allocationRow = addChild<ui::RowLayout>();
            allocationRow->setSpacing(12);
            formLabel(*allocationRow, tr("Allocation unit size:"));
            m_allocation = allocationRow->addChild<ui::ComboBox>();
            m_allocation->setLayoutHints({.fillWidth = true});
            m_allocation->setName("format:allocation");
            fillAllocations(dialog->typeIndex());
            m_allocation->onActivated = [this](int index) {
                const auto choices = diskformat::allocationsFor(m_dialog->m_type, m_dialog->blockSize());
                if (index >= 0 && size_t(index) < choices.size())
                    m_dialog->m_allocation = choices[size_t(index)].bytes;
            };

            auto* labelRow = addChild<ui::RowLayout>();
            labelRow->setSpacing(12);
            formLabel(*labelRow, tr("Volume label:"));
            m_label = labelRow->addChild<ui::TextField>(dialog->m_label);
            m_label->setLayoutHints({.fillWidth = true});
            m_label->setName("format:label");
            m_label->onTextChanged = [this] {
                if (m_error)
                    m_error->setVisible(false);
            };

            m_error = addChild<ui::Label>();
            m_error->setName("format:error");
            m_error->setColor(style::kDanger);
            m_error->setWrap(true);
            m_error->setLayoutHints({.fillWidth = true});
            m_error->setVisible(false);

            m_quick = addChild<ui::CheckBox>(tr("Quick Format"));
            m_quick->setChecked(dialog->m_quickFormat);
            m_quick->onToggled = [this](bool checked) { m_dialog->m_quickFormat = checked; };

            auto* actions = addChild<ui::RowLayout>();
            actions->setSpacing(8);
            ui::LayoutHints actionHints {.horizontalAlignment = ui::Alignment::End};
            actionHints.margins.top = 4;
            actions->setLayoutHints(actionHints);
            auto* restore = actions->addChild<ui::DialogButton>(tr("Restore Device Defaults"));
            restore->onClicked = [this] { m_dialog->restoreDefaults(); };
            auto* spacer = actions->addChild<ui::View>();
            spacer->setLayoutHints({.fillWidth = true, .preferredWidth = 1});
            auto* cancel = actions->addChild<ui::DialogButton>(tr("Cancel"));
            cancel->onClicked = [this] { m_dialog->m_dialog->close(); };
            m_start = actions->addChild<ui::DialogButton>(tr("Start"), true);
            m_start->setName("format:start");
            // Enabled once UDisks2 has answered and the choices are real.
            m_start->setEnabled(dialog->m_loaded);
            m_start->onClicked = [this] { start(); };
            break;
        }
        case State::Busy: {
            m_heading = addChild<ui::Label>(format(tr("Formatting “{name}”"), {{"name", dialog->m_name}}));
            m_heading->setLayoutHints({.fillWidth = true});
            m_detail = addChild<ui::Label>();
            m_detail->setColor(ui::ColorId::DisabledText);
            m_detail->setWrap(true);
            m_detail->setLayoutHints({.fillWidth = true});
            m_progress = addChild<ui::ProgressBar>();
            m_progress->setIndeterminate(true);
            m_progress->setLayoutHints({.fillWidth = true});
            m_percent = addChild<ui::Label>();
            m_percent->setColor(ui::ColorId::DisabledText);
            m_percent->setVisible(false);
            ui::RowLayout* actions = nullptr;
            endActions(*this, actions);
            m_cancel = actions->addChild<ui::DialogButton>(tr("Cancel"));
            m_cancel->setEnabled(false);
            m_cancel->onClicked = [this] {
                m_cancel->setEnabled(false);
                if (m_detail)
                    m_detail->setText(tr("Cancelling…"));
                m_dialog->m_formatter.cancel();
            };
            setProgress(dialog->m_fraction, dialog->m_fractionValid, dialog->m_phase, dialog->m_cancelable);
            break;
        }
        case State::Done: {
            auto* heading = addChild<ui::Label>(tr("Format complete"));
            heading->setName("format:done");
            heading->setLayoutHints({.fillWidth = true});
            const std::string label = diskformat::normalizedLabel(dialog->m_type, dialog->m_label);
            auto* detail = addChild<ui::Label>(format(tr("“{name}” ({fileSystem}) is ready to use."),
                                                       {{"name", label.empty() ? dialog->m_name : label},
                                                        {"fileSystem", diskformat::fileSystemName(dialog->m_type)}}));
            detail->setColor(ui::ColorId::DisabledText);
            detail->setWrap(true);
            detail->setLayoutHints({.fillWidth = true});
            ui::RowLayout* actions = nullptr;
            endActions(*this, actions);
            auto* close = actions->addChild<ui::DialogButton>(tr("Close"));
            close->onClicked = [this] { m_dialog->m_dialog->close(); };
            if (!dialog->m_mountPoint.empty()) {
                auto* open = actions->addChild<ui::DialogButton>(tr("Open"), true);
                open->onClicked = [this] {
                    const std::string path = m_dialog->m_mountPoint;
                    m_dialog->m_dialog->close();
                    if (m_dialog->onOpen)
                        m_dialog->onOpen(path);
                };
            }
            break;
        }
        case State::Failed: {
            auto* heading = addChild<ui::Label>(format(tr("Couldn't format “{name}”"), {{"name", dialog->m_name}}));
            heading->setLayoutHints({.fillWidth = true});
            auto* message = addChild<ui::Label>(dialog->m_error);
            message->setColor(ui::ColorId::DisabledText);
            message->setWrap(true);
            message->setLayoutHints({.fillWidth = true});
            ui::RowLayout* actions = nullptr;
            endActions(*this, actions);
            auto* close = actions->addChild<ui::DialogButton>(tr("Close"));
            close->onClicked = [this] { m_dialog->m_dialog->close(); };
            auto* again = actions->addChild<ui::DialogButton>(tr("Try Again"), true);
            again->onClicked = [this] {
                m_dialog->m_state = State::Form;
                m_dialog->rebuild();
            };
            break;
        }
        }
    }

    void fillAllocations(int typeIndex)
    {
        const auto choices = diskformat::allocationsFor(m_dialog->m_type, m_dialog->blockSize());
        std::vector<std::string> names;
        for (const diskformat::Allocation& choice : choices)
            names.push_back(choice.name);
        m_allocation->setItems(names);
        int index = 0;
        for (size_t i = 0; i < choices.size(); ++i) {
            if (choices[i].bytes == m_dialog->m_allocation)
                index = int(i);
        }
        m_allocation->setCurrentIndex(index);
        m_allocation->setEnabled(choices.size() > 1);
    }

    void selectType(int index)
    {
        if (index < 0 || size_t(index) >= m_dialog->m_supported.size())
            return;
        m_dialog->m_typeTouched = true;
        m_dialog->m_type = m_dialog->m_supported[size_t(index)];
        m_dialog->m_allocation = 0;
        fillAllocations(index);
        if (m_error)
            m_error->setVisible(false);
    }

    void start()
    {
        const std::string label = m_label->text();
        if (const std::string error = diskformat::labelError(m_dialog->m_type, label); !error.empty()) {
            m_error->setText(error);
            m_error->setVisible(true);
            m_label->setFocus();
            return;
        }
        m_dialog->m_label = diskformat::normalizedLabel(m_dialog->m_type, label);
        m_label->setText(m_dialog->m_label);
        m_dialog->confirm();
    }

    void setProgress(double fraction, bool valid, const std::string& phase, bool cancelable)
    {
        if (!m_progress)
            return;
        if (valid) {
            m_progress->setIndeterminate(false);
            m_progress->setValue(std::clamp(fraction, 0.0, 1.0));
            m_percent->setText(format(tr("{percent}%"), {{"percent", std::to_string(int(std::llround(fraction * 100)))}}));
            m_percent->setVisible(true);
        } else {
            m_progress->setIndeterminate(true);
            m_percent->setVisible(false);
        }
        if (!phase.empty())
            m_detail->setText(phase);
        if (m_cancel)
            m_cancel->setEnabled(cancelable);
    }

    ui::ComboBox* m_type = nullptr;
    ui::ComboBox* m_allocation = nullptr;
    ui::TextField* m_label = nullptr;
    ui::CheckBox* m_quick = nullptr;
    ui::Label* m_error = nullptr;
    ui::DialogButton* m_start = nullptr;
    ui::Label* m_heading = nullptr;
    ui::Label* m_detail = nullptr;
    ui::Label* m_percent = nullptr;
    ui::ProgressBar* m_progress = nullptr;
    ui::DialogButton* m_cancel = nullptr;

private:
    FormatVolumeDialog* m_dialog;
};

uint64_t FormatVolumeDialog::blockSize() const
{
    return m_block.size > 0 ? m_block.size : m_sizeHint;
}

int FormatVolumeDialog::typeIndex() const
{
    for (size_t i = 0; i < m_supported.size(); ++i) {
        if (m_supported[i] == m_type)
            return int(i);
    }
    return m_supported.empty() ? -1 : 0;
}

FormatVolumeDialog::FormatVolumeDialog(ui::Window* parent, std::string blockPath, std::string name, uint64_t sizeHint,
                                       base::dbus::Connection* bus)
    : m_formatter(bus)
    , m_blockPath(std::move(blockPath))
    , m_name(std::move(name))
    , m_sizeHint(sizeHint)
{
    // The form at its full height from the first frame, with provisional
    // choices: every file system usable at this size, the usual default,
    // and the volume's name as its label. UDisks2's answers replace them
    // in place when they arrive; showing a small loading view first made
    // the window visibly resize (and squash its content) on open.
    m_label = m_name;
    for (const diskformat::FileSystem& system : diskformat::fileSystems()) {
        if (diskformat::typeUsable(system.type, sizeHint))
            m_supported.push_back(system.type);
    }
    m_type = diskformat::defaultType(sizeHint, "");
    if (std::find(m_supported.begin(), m_supported.end(), m_type) == m_supported.end() && !m_supported.empty())
        m_type = m_supported.front();

    m_dialog = std::make_unique<ui::DialogWindow>(parent, format(tr("Format {name}"), {{"name", m_name}}), 460);
    // The form's own Cancel (or the progress view's) closes it.
    m_dialog->setCloseVisible(false);
    m_content = m_dialog->setContent<Content>(this);
    m_dialog->onClosed = [this] {
        if (onDone)
            onDone();
    };
    m_dialog->window()->setBackgroundColor(ui::ColorId::SecondBackground);
    m_dialog->window()->addShortcut(ui::NoModifier, ui::key::Escape, [this] {
        if (m_state != State::Busy)
            m_dialog->close();
    });
    load();
}

FormatVolumeDialog::~FormatVolumeDialog()
{
    *m_alive = false;
}

ui::Window* FormatVolumeDialog::window() const
{
    return m_dialog ? m_dialog->window() : nullptr;
}

void FormatVolumeDialog::show()
{
    m_dialog->show();
}

void FormatVolumeDialog::rebuild()
{
    if (!m_dialog->window())
        return;
    m_content = m_dialog->setContent<Content>(this);
}

void FormatVolumeDialog::load()
{
    auto alive = m_alive;
    m_formatter.queryBlock(m_blockPath, [this, alive](std::optional<BlockInfo> info) {
        if (!*alive)
            return;
        if (!info) {
            m_blockedReason = tr("UDisks2 is not available, so the volume cannot be formatted.");
            m_state = State::Blocked;
            rebuild();
            return;
        }
        m_block = *info;
        if (const std::string reason = m_block.blockedReason(m_name); !reason.empty()) {
            m_blockedReason = reason;
            m_state = State::Blocked;
            rebuild();
            return;
        }
        m_formatter.querySupported(blockSize(), [this, alive](std::vector<std::string> supported) {
            if (!*alive)
                return;
            m_supported = std::move(supported);
            if (m_supported.empty()) {
                m_blockedReason = tr("No file system can be created here. The programs that create them "
                                     "(mkfs) are not installed, or UDisks2 does not offer any.");
                m_state = State::Blocked;
                rebuild();
                return;
            }
            // The device's own answers replace the provisional choices,
            // except any the user already made in the first moments.
            const std::string typedLabel = m_content && m_content->m_label ? m_content->m_label->text() : m_label;
            if (!m_typeTouched)
                m_type = diskformat::defaultType(blockSize(), m_block.idType);
            if (std::find(m_supported.begin(), m_supported.end(), m_type) == m_supported.end())
                m_type = m_supported.front();
            m_label = typedLabel == m_name ? m_block.label : typedLabel;
            m_loaded = true;
            m_state = State::Form;
            rebuild();
        });
    });
}

void FormatVolumeDialog::confirm()
{
    auto* raw = new ui::ConfirmDialog(m_dialog->window(), tr("Format volume"));
    const std::string text = format(tr("Formatting erases all data on “{name}” ({device}). This cannot be undone."),
                                     {{"name", m_name}, {"device", m_block.device}});
    raw->setText(text);
    raw->setConfirmText(tr("Format"));
    raw->setDestructive(true);
    auto alive = m_alive;
    raw->onAccepted = [this, alive, raw] {
        if (*alive)
            start();
        base::EventLoop::current()->post([raw] { delete raw; });
    };
    raw->onRejected = [raw] { base::EventLoop::current()->post([raw] { delete raw; }); };
    raw->show();
}

void FormatVolumeDialog::start()
{
    m_state = State::Busy;
    rebuild();
    diskformat::Request request;
    request.blockPath = m_blockPath;
    request.name = m_name;
    request.type = m_type;
    request.label = m_label;
    request.allocationBytes = m_allocation;
    request.quickFormat = m_quickFormat;
    auto alive = m_alive;
    m_formatter.format(
            request,
            [this, alive](double fraction, bool valid, const std::string& phase, bool cancelable) {
                if (!*alive)
                    return;
                m_fraction = fraction;
                m_fractionValid = valid;
                m_phase = phase;
                m_cancelable = cancelable;
                if (m_content)
                    m_content->setProgress(fraction, valid, phase, cancelable);
            },
            [this, alive](bool ok, const std::string& message, const std::string& mountPoint) {
                if (!*alive)
                    return;
                if (ok) {
                    m_mountPoint = mountPoint;
                    m_state = State::Done;
                } else {
                    m_error = message;
                    m_state = State::Failed;
                }
                rebuild();
            });
}

void FormatVolumeDialog::restoreDefaults()
{
    m_type = diskformat::defaultType(blockSize(), m_block.idType);
    if (std::find(m_supported.begin(), m_supported.end(), m_type) == m_supported.end() && !m_supported.empty())
        m_type = m_supported.front();
    m_allocation = 0;
    m_label = m_block.label;
    m_quickFormat = true;
    rebuild();
}

void FormatVolumeDialog::retranslate()
{
    if (!m_dialog->window())
        return;
    if (m_content && m_state == State::Form) {
        if (m_content->m_type)
            m_type = m_supported.empty() ? m_type : m_supported[size_t(std::clamp(m_content->m_type->currentIndex(), 0, int(m_supported.size()) - 1))];
        const auto choices = diskformat::allocationsFor(m_type, blockSize());
        if (m_content->m_allocation && m_content->m_allocation->currentIndex() >= 0
            && size_t(m_content->m_allocation->currentIndex()) < choices.size())
            m_allocation = choices[size_t(m_content->m_allocation->currentIndex())].bytes;
        if (m_content->m_label)
            m_label = m_content->m_label->text();
        if (m_content->m_quick)
            m_quickFormat = m_content->m_quick->isChecked();
    }
    m_dialog->setTitle(format(tr("Format {name}"), {{"name", m_name}}));
    rebuild();
}

} // namespace fm
