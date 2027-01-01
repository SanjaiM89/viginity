// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "core/common.h"
#include "core/diskformat.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace viginity::ui {
class DialogWindow;
class Window;
}

namespace fm {

// Formatting a volume, as Windows' Format dialog: the capacity, the file
// system, its allocation unit size, a volume label and quick format, with
// the device's defaults one button away. Starting asks once more, because
// everything on the volume goes; then the job's progress is shown until
// UDisks2 answers, and the volume is mounted again.
class FormatVolumeDialog
{
public:
    FormatVolumeDialog(ui::Window* parent, std::string blockPath, std::string name, uint64_t sizeHint,
                       base::dbus::Connection* bus = base::dbus::Connection::system());
    ~FormatVolumeDialog();

    void show();
    ui::Window* window() const;
    // The choices made stay.
    void retranslate();
    std::function<void()> onDone;
    // The volume was formatted and mounted again at this path.
    std::function<void(const std::string& path)> onOpen;

private:
    class Content;
    enum class State {
        Form,
        Busy,
        Done,
        Failed,
        Blocked,
    };

    void load();
    void rebuild();
    void confirm();
    void start();
    void restoreDefaults();
    uint64_t blockSize() const;
    int typeIndex() const;

    std::unique_ptr<ui::DialogWindow> m_dialog;
    Content* m_content = nullptr;
    diskformat::Formatter m_formatter;
    std::string m_blockPath;
    std::string m_name;
    uint64_t m_sizeHint;
    diskformat::BlockInfo m_block;
    std::vector<std::string> m_supported;
    State m_state = State::Form;
    // UDisks2 has answered: the provisional choices were replaced by the
    // device's own, and Start is enabled.
    bool m_loaded = false;
    bool m_typeTouched = false;
    std::string m_blockedReason;
    std::string m_error;
    std::string m_mountPoint;
    std::string m_label;
    std::string m_type;
    uint64_t m_allocation = 0;
    bool m_quickFormat = true;
    double m_fraction = 0;
    bool m_fractionValid = false;
    bool m_cancelable = false;
    std::string m_phase;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace fm
