// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "pages/network/datausage/usagechart.h"

#include <algorithm>
#include <cmath>
#include <ctime>

#include "base/i18n.h"
#include "base/locale.h"
#include "ui/color_provider.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/theme.h"
#include "widgets/colors.h"
#include "widgets/metrics.h"

using namespace viginity;
using namespace viginity::ui;
using viginity::i18n::tr;

namespace settings::network {

namespace {

constexpr double kLegendSwatch = 10;
constexpr double kLegendSwatchHeight = 6;

Color downloadColor()
{
    return accent::blue;
}

Color uploadColor()
{
    return accent::purple;
}

} // namespace

UsageChart::UsageChart()
{
    m_measure = addChild<Label>();
    m_measure->setVisible(false);

    m_empty = addChild<Label>(tr("No data recorded yet"));
    m_empty->setColor(Theme::current().disabledText);
    m_empty->setTextAlignment(Label::TextAlignment::Center);

    m_download = addChild<Label>(tr("Download"));
    m_upload = addChild<Label>(tr("Upload"));

    for (int i = 0; i < 3; ++i)
        m_valueLabels.push_back(addChild<Label>());
    for (int i = 0; i < 7; ++i)
        m_tickLabels.push_back(addChild<Label>());
}

UsageChart::~UsageChart() = default;

void UsageChart::setPoints(std::vector<usage::Point> points, usage::Scale scale)
{
    m_points = std::move(points);
    m_scale = scale;
    updateMaximum();
    requestLayout();
    requestPaint();
}

void UsageChart::updateMaximum()
{
    uint64_t largest = 0;
    for (const usage::Point& point : m_points)
        largest = std::max({largest, point.totals.rx, point.totals.tx});
    // Leave a little air over the tallest bar, and keep an empty chart at a
    // friendly scale rather than dividing by zero. The two bars sit side by
    // side, so each is measured against the tallest of them, not their sum.
    m_maximum = std::max(1024.0, double(largest) * 1.08);
}

void UsageChart::layout()
{
    const Theme& theme = Theme::current();
    const double fontSize = theme.smallFontSize();
    const double width = geometry().width;
    const double height = geometry().height;

    for (Label* label : {m_download, m_upload, m_empty}) {
        label->setFontSize(fontSize);
        label->setColor(theme.disabledText);
    }
    for (Label* label : m_valueLabels)
        label->setFontSize(fontSize);
    for (Label* label : m_tickLabels) {
        label->setFontSize(fontSize);
        label->setColor(theme.disabledText);
        label->setTextAlignment(Label::TextAlignment::Center);
    }
    m_measure->setFontSize(fontSize);
    m_measure->setText("0 B");

    const double lineHeight = std::ceil(m_measure->ascent() + m_measure->descent());
    const double headerHeight = lineHeight + metrics::s;

    const SizeF downloadSize = m_download->sizeHint();
    const SizeF uploadSize = m_upload->sizeHint();
    m_download->setGeometry({kLegendSwatch + metrics::xs, 0, downloadSize.width, downloadSize.height});
    m_upload->setGeometry({kLegendSwatch + metrics::xs + downloadSize.width + metrics::xl, 0, uploadSize.width,
                           uploadSize.height});
    m_textBaseline = m_download->baselineOffset();

    const auto valueText = [this](double value) { return usage::formatBytes(uint64_t(std::llround(value))); };
    double axisWidth = 0;
    for (const std::string& text : {std::string("0 B"), valueText(m_maximum)}) {
        m_measure->setText(text);
        axisWidth = std::max(axisWidth, m_measure->sizeHint().width);
    }

    const double tickHeight = lineHeight + metrics::s;
    m_plot = {0, headerHeight + metrics::s,
              std::max(10.0, width - axisWidth - metrics::s),
              std::max(20.0, height - headerHeight - tickHeight - metrics::s * 2)};

    m_empty->setGeometry({m_plot.x, m_plot.y + (m_plot.height - lineHeight) / 2, m_plot.width, lineHeight});
    bool empty = true;
    for (const usage::Point& point : m_points)
        empty = empty && point.totals.isEmpty();
    m_empty->setVisible(empty);

    for (size_t i = 0; i < m_valueLabels.size(); ++i) {
        Label* label = m_valueLabels[i];
        const double share = 1.0 - double(i) / 2.0;
        const double value = m_maximum * share;
        label->setText(valueText(value));
        label->setColor(theme.disabledText);
        const SizeF size = label->sizeHint();
        const double y = m_plot.y + m_plot.height * (1.0 - share);
        label->setGeometry({m_plot.right() + metrics::s, y - size.height / 2, size.width, size.height});
    }

    if (m_points.empty()) {
        for (Label* label : m_tickLabels)
            label->setVisible(false);
        return;
    }

    // Pick a handful of ticks, not one per bar: hourly bars need a clock
    // reading every six hours, months need only a few names.
    std::vector<size_t> ticks;
    if (m_scale == usage::Scale::Hours) {
        ticks = {0, 6, 12, 18};
    } else if (m_scale == usage::Scale::Days && m_points.size() <= 7) {
        for (size_t i = 0; i < m_points.size(); ++i)
            ticks.push_back(i);
    } else {
        const size_t count = std::min<size_t>(6, m_points.size());
        const size_t step = std::max<size_t>(1, (m_points.size() - 1) / std::max<size_t>(1, count - 1));
        for (size_t i = 0; i < m_points.size(); i += step) {
            ticks.push_back(i);
            if (ticks.size() == count)
                break;
        }
        if (!ticks.empty() && ticks.back() != m_points.size() - 1 && ticks.size() < count + 1)
            ticks.push_back(m_points.size() - 1);
    }

    const double slot = m_plot.width / double(m_points.size());
    for (size_t i = 0; i < m_tickLabels.size(); ++i) {
        Label* label = m_tickLabels[i];
        label->setVisible(i < ticks.size());
        if (i >= ticks.size())
            continue;
        const size_t index = ticks[i];
        label->setText(tickText(index));
        const double labelWidth = std::max(24.0, label->sizeHint().width);
        const double centre = m_plot.x + slot * (double(index) + 0.5);
        // Keep the first and last readings inside the plot instead of letting
        // them hang past the card's text edge.
        const double x = std::clamp(centre - labelWidth / 2, m_plot.x, m_plot.right() - labelWidth);
        label->setGeometry({x, m_plot.bottom() + metrics::s, labelWidth, lineHeight});
    }
}

std::string UsageChart::tickText(size_t index) const
{
    if (index >= m_points.size())
        return {};
    std::time_t time = std::time_t(m_points[index].start);
    std::tm parts{};
    gmtime_r(&time, &parts);

    const base::Locale& locale = base::Locale::system();
    if (m_scale == usage::Scale::Hours)
        return locale.toString(base::ClockTime{parts.tm_hour, 0}, base::Locale::FormatType::Short);
    if (m_scale == usage::Scale::Months)
        return locale.toString(base::CalendarDate{parts.tm_year + 1900, parts.tm_mon + 1, parts.tm_mday}, "MMM yy");
    if (m_points.size() <= 7) {
        const int day = ((parts.tm_wday + 6) % 7) + 1;
        return locale.standaloneDayName(day, base::Locale::FormatType::Short);
    }
    return locale.toString(base::CalendarDate{parts.tm_year + 1900, parts.tm_mon + 1, parts.tm_mday}, "d MMM");
}

void UsageChart::paint(Painter& painter)
{
    const Color grid = color(SettingsColor::GraphGrid);
    const Color baseline = color(SettingsColor::GraphBaseline);
    const double hairline = 1 / painter.scale();

    for (int i = 0; i < 3; ++i) {
        const double y = m_plot.y + m_plot.height * (double(i) / 2.0);
        painter.drawRoundedRect({m_plot.x, y, m_plot.width, hairline}, {}, i == 2 ? baseline : grid);
    }

    // The legend's swatches, level with the middle of the labels' capitals.
    const auto swatch = [this, &painter](Label* label, Color color, bool first) {
        const double x = first ? 0 : label->geometry().x - kLegendSwatch - metrics::xs;
        const double y = m_textBaseline - label->xHeight() / 2 - kLegendSwatchHeight / 2;
        painter.fillRoundedRect({x, y, kLegendSwatch, kLegendSwatchHeight}, kLegendSwatchHeight / 2, color);
    };
    swatch(m_download, downloadColor(), true);
    swatch(m_upload, uploadColor(), false);

    if (m_points.empty())
        return;

    const double slot = m_plot.width / double(m_points.size());
    const double group = std::min(22.0, slot * 0.62);
    const double gap = std::min(2.0, group * 0.14);
    const double barWidth = (group - gap) / 2;
    for (size_t i = 0; i < m_points.size(); ++i) {
        const usage::Totals& totals = m_points[i].totals;
        const double x = m_plot.x + slot * double(i) + (slot - group) / 2;

        if (totals.total() == 0)
            continue;
        // A little traffic on a 1 KB axis would otherwise round away to
        // nothing; a hairline still shows the day was not empty.
        const auto barHeight = [this](uint64_t bytes) {
            if (bytes == 0)
                return 0.0;
            return std::max(1.5, m_plot.height * std::min(1.0, double(bytes) / m_maximum));
        };
        const double rxHeight = barHeight(totals.rx);
        const double txHeight = barHeight(totals.tx);
        if (rxHeight > 0.5) {
            painter.fillRoundedRect({x, m_plot.bottom() - rxHeight, barWidth, rxHeight},
                                    std::min(2.5, rxHeight / 2), downloadColor());
        }
        if (txHeight > 0.5) {
            painter.fillRoundedRect({x + barWidth + gap, m_plot.bottom() - txHeight, barWidth, txHeight},
                                    std::min(2.5, txHeight / 2), uploadColor());
        }
    }
}

} // namespace settings::network
