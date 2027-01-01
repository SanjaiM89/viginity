// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include <string>
#include <vector>

#include "pages/network/datausage/usage.h"
#include "ui/view.h"

namespace viginity::ui {
class Label;
}

namespace settings::network {

// A grouped bar chart of download and upload traffic: one pair of bars per
// hour, day or month, with a shared scale, a legend, and a value axis at the
// right. The bars sit on the baseline and the axis starts at zero, so the
// comparison is honest.
class UsageChart : public viginity::ui::View
{
public:
    UsageChart();
    ~UsageChart() override;

    void setPoints(std::vector<usage::Point> points, usage::Scale scale);

    viginity::ui::SizeF sizeHint() const override { return {560, 220}; }

protected:
    void layout() override;
    void paint(viginity::ui::Painter& painter) override;

private:
    void updateMaximum();
    std::string tickText(size_t index) const;

    std::vector<usage::Point> m_points;
    usage::Scale m_scale = usage::Scale::Days;
    double m_maximum = 0;

    viginity::ui::RectF m_plot;
    double m_textBaseline = 0;

    viginity::ui::Label* m_measure;
    viginity::ui::Label* m_empty;
    viginity::ui::Label* m_download;
    viginity::ui::Label* m_upload;
    std::vector<viginity::ui::Label*> m_valueLabels;
    std::vector<viginity::ui::Label*> m_tickLabels;
};

} // namespace settings::network
