// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include <algorithm>
#include <cmath>

#include "base/i18n.h"
#include "shell/controlcenter/level_slider.h"
#include "shell/controlcenter/panel_style.h"
#include "shell/controlcenter/status_panel.h"
#include "shell/controlcenter/tiles.h"
#include "ui/label.h"
#include "ui/painter.h"
#include "ui/scroll_view.h"
#include "ui/switch.h"
#include "ui/theme.h"
#include "ui/window.h"

using viginity::i18n::tr;
using viginity::i18n::trNoop;

namespace viginity::shell {

using namespace status_panel;

// NetworkManager scans rarely while connected, so an open list asks for more.
static constexpr std::chrono::milliseconds kScanInterval {15000};

// Gap between a row's label and what trails it.
static constexpr double kRowSpacing = 12;

class Separator final : public ui::View
{
protected:
    void paint(ui::Painter &painter) override { painter.fillRect(localRect(), panel::textColor(this, 0.08)); }
};

class PanelRowList final : public ui::View
{
public:
    double heightForWidth(double) const override
    {
        double height = 0;
        int count = 0;
        for (const auto &child : children()) {
            if (!child->isVisible())
                continue;
            height += child->heightForWidth(kWidth);
            ++count;
        }
        return count > 0 ? height + (count - 1) * kListSpacing : 0;
    }

protected:
    void layout() override
    {
        double y = 0;
        for (const auto &child : children()) {
            if (!child->isVisible())
                continue;
            const double height = child->heightForWidth(kWidth);
            child->setGeometry({kBackgroundMargin, y, geometry().width - 2 * kBackgroundMargin, height});
            y += height + kListSpacing;
        }
    }
};

std::string ethernetStatus(NetworkDevices::Ethernet state)
{
    using Ethernet = NetworkDevices::Ethernet;
    switch (state) {
    case Ethernet::Connected:
        return tr("Connected");
    case Ethernet::Connecting:
        return tr("Connecting");
    case Ethernet::Disconnecting:
        return tr("Disconnecting");
    default:
        return tr("Disconnected");
    }
}

EthernetPanel::EthernetPanel(ControlCenterServices &services)
    : StatusPanelView(tr("Ethernet"), tr("Ethernet Settings"), "ethernet", services)
{
    m_ipv4 = body()->addChild<ui::Label>();
    m_ipv6 = body()->addChild<ui::Label>();
    m_ipv6->setWrap(true);
    m_ipv6->setWrapAnywhere(true);
    refresh();
}

void EthernetPanel::retranslate()
{
    setTitles(tr("Ethernet"), tr("Ethernet Settings"));
    refresh();
}

void EthernetPanel::refresh()
{
    const NetworkDevices devices = services().networkDevices();
    setTitleDetail(ethernetStatus(devices.ethernet));
    m_ipv4->setText(devices.ipv4);
    m_ipv6->setText(devices.ipv6);
    m_ipv4->setVisible(!devices.ipv4.empty());
    m_ipv6->setVisible(!devices.ipv6.empty());
    setBodyVisible(m_ipv4->isVisible() || m_ipv6->isVisible());
    contentChanged();
}

double EthernetPanel::bodyHeight() const
{
    double height = 0;
    for (const auto *label : {m_ipv4, m_ipv6}) {
        if (label->isVisible())
            height += label->heightForWidth(panelWidth() - 2 * kHorizontalPadding);
    }
    return height;
}

void EthernetPanel::layoutBody(double top)
{
    const double width = panelWidth() - 2 * kHorizontalPadding;
    for (auto *label : {m_ipv4, m_ipv6}) {
        if (!label->isVisible())
            continue;
        label->setColor(panel::ink(this));
        const double height = label->heightForWidth(width);
        label->setGeometry({kHorizontalPadding, top, width, height});
        top += height;
    }
}

// The network rows, laid out in the scroll view edge to edge so its bar sits
// on the panel's edge. Inset rows reach kBackgroundMargin from the sides;
// a list of sections is laid out full width instead.
class NetworkPanel::List final : public ui::View
{
public:
    explicit List(bool inset = true)
        : m_inset(inset)
    {
    }

    double heightForWidth(double) const override
    {
        double height = 0;
        int count = 0;
        for (const auto &child : children()) {
            if (!child->isVisible())
                continue;
            height += child->heightForWidth(kWidth);
            ++count;
        }
        return count > 0 ? height + (count - 1) * kListSpacing : 0;
    }

protected:
    void layout() override
    {
        double y = 0;
        for (const auto &child : children()) {
            if (!child->isVisible())
                continue;
            const double height = child->heightForWidth(kWidth);
            const double inset = m_inset ? kBackgroundMargin : 0;
            child->setGeometry({inset, y, geometry().width - 2 * inset, height});
            y += height + kListSpacing;
        }
    }

private:
    bool m_inset;
};

// A section's name, with its switch at the right edge.
class NetworkPanel::SectionHeader final : public ui::View
{
public:
    explicit SectionHeader(std::string text)
    {
        m_label = addChild<ui::Label>(std::move(text));
        m_label->setWeight(kDemiBold);
        m_label->setColor(panel::secondaryTextColor(this));
        m_switch = addChild<ui::Switch>();
        m_switch->setPadding({0, 0, 0, 0});
        m_switch->setLayoutHints({.preferredHeight = kHeaderHeight});
    }

    ui::Switch *toggle() const { return m_switch; }
    void setText(std::string text) { m_label->setText(std::move(text)); }

    double heightForWidth(double) const override { return kHeaderHeight; }

protected:
    void layout() override
    {
        const double inset = kRowMargin - kBackgroundMargin + kRowInset;
        const ui::SizeF size = m_switch->sizeHint();
        m_switch->setGeometry({geometry().width - inset - size.width,
                               (geometry().height - size.height) / 2, size.width, size.height});
        const double labelWidth = std::max(0.0, geometry().width - 2 * inset - size.width - kRowSpacing);
        const double labelHeight = m_label->sizeHint().height;
        m_label->setGeometry({inset, (geometry().height - labelHeight) / 2, labelWidth, labelHeight});
    }

private:
    ui::Label *m_label;
    ui::Switch *m_switch;
};

NetworkPanel::NetworkPanel(ControlCenterServices &services)
    : StatusPanelView(tr("Network"), tr("Network Settings"), "network", services)
{
    m_separator = body()->addChild<Separator>();
    m_scroll = body()->addChild<ui::ScrollView>();
    m_scroll->setScrollDirections(false, true);
    m_list = m_scroll->setContent<List>(false);

    // The sections keep their switches: a refresh may rebuild their rows
    // while one of those switches is handling its own click.
    m_wiredHeader = m_list->addChild<SectionHeader>(tr("Wired"));
    m_wiredList = m_list->addChild<List>();
    m_wirelessHeader = m_list->addChild<SectionHeader>(tr("Wi-Fi"));
    m_wifiList = m_list->addChild<List>();

    m_wiredSwitch = m_wiredHeader->toggle();
    m_wiredSwitch->onToggled = [this](bool checked) { this->services().enableWired(checked); };

    m_wirelessSwitch = m_wirelessHeader->toggle();
    m_wirelessSwitch->onToggled = [this](bool checked) {
        this->services().enableWireless(checked);
        if (checked)
            this->services().requestScan();
    };

    m_hotspot = m_wifiList->addChild<PanelRow>();
    m_hotspot->setGlyph("network-wireless-hotspot");
    m_hotspot->setActive(true);
    m_hotspot->setBold(true);
    m_hotspot->setDetail(tr("Hotspot"));
    m_hotspot->onClicked = [this] { this->services().stopHotspot(); };

    m_scanTimer.setInterval(kScanInterval);
    m_scanTimer.onTimeout = [this] { this->services().requestScan(); };
    refresh();
}

NetworkPanel::~NetworkPanel() = default;

void NetworkPanel::opened()
{
    setShownForScans(true);
    if (services().wirelessEnabled())
        services().requestScan();
}

void NetworkPanel::retranslate()
{
    setTitles(tr("Network"), tr("Network Settings"));
    m_wiredHeader->setText(tr("Wired"));
    m_wirelessHeader->setText(tr("Wi-Fi"));
    m_hotspot->setDetail(tr("Hotspot"));
    refresh();
}

void NetworkPanel::setShownForScans(bool shown)
{
    if (shown && services().wirelessEnabled())
        m_scanTimer.start();
    else
        m_scanTimer.stop();
}

void NetworkPanel::refresh()
{
    ControlCenterServices &services = this->services();
    const bool wired = services.wiredAvailable();
    const bool wireless = services.wirelessHardwareEnabled();

    m_wiredHeader->setVisible(wired);
    m_wiredList->setVisible(wired);
    m_wirelessHeader->setVisible(wireless);
    m_wifiList->setVisible(wireless);

    m_wiredSwitch->setEnabled(wired);
    m_wiredSwitch->setChecked(services.wiredEnabled());
    m_wirelessSwitch->setEnabled(wireless);
    m_wirelessSwitch->setChecked(services.wirelessEnabled());
    setShownForScans(isShown());

    m_hotspot->setVisible(services.hotspotActive());
    m_hotspot->setText(services.hotspotName());

    std::vector<WiredNetwork> wiredNetworks = services.wiredNetworks();
    if (wiredNetworks != m_wiredNetworks) {
        while (m_wiredRows.size() > wiredNetworks.size()) {
            m_wiredList->takeChild(m_wiredRows.back());
            m_wiredRows.pop_back();
        }
        while (m_wiredRows.size() < wiredNetworks.size()) {
            PanelRow *row = m_wiredList->addChild<PanelRow>();
            const size_t index = m_wiredRows.size();
            row->onClicked = [this, index] {
                if (index >= m_wiredNetworks.size())
                    return;
                if (this->services().activateWired(m_wiredNetworks[index]) && onCloseRequested)
                    onCloseRequested();
            };
            m_wiredRows.push_back(row);
        }
        for (size_t i = 0; i < wiredNetworks.size(); ++i) {
            const WiredNetwork &network = wiredNetworks[i];
            PanelRow *row = m_wiredRows[i];
            const bool connected = network.state == WiredNetwork::State::Activated;
            row->setGlyph(network.icon);
            row->setText(network.name);
            // The connected connection is marked by its accent badge alone.
            row->setActive(connected);
            row->setBold(connected);
            row->setBusy(network.state == WiredNetwork::State::Activating);
            row->setRowEnabled(connected || network.state == WiredNetwork::State::Deactivated);
        }
        m_wiredNetworks = std::move(wiredNetworks);
        m_list->requestLayout();
    }

    // Wi-Fi off leaves its switch, but no networks to list.
    std::vector<WirelessNetwork> networks =
            services.wirelessEnabled() ? services.wirelessNetworks() : std::vector<WirelessNetwork>();
    if (networks != m_networks) {
        while (m_rows.size() > networks.size()) {
            m_wifiList->takeChild(m_rows.back());
            m_rows.pop_back();
        }
        while (m_rows.size() < networks.size()) {
            PanelRow *row = m_wifiList->addChild<PanelRow>();
            const size_t index = m_rows.size();
            row->onClicked = [this, index] {
                if (index >= m_networks.size())
                    return;
                if (this->services().activateNetwork(m_networks[index]) && onCloseRequested)
                    onCloseRequested();
            };
            m_rows.push_back(row);
        }
        for (size_t i = 0; i < networks.size(); ++i) {
            const WirelessNetwork &network = networks[i];
            PanelRow *row = m_rows[i];
            const bool connected = network.state == WirelessNetwork::State::Activated;
            row->setGlyph(network.icon);
            row->setText(network.name);
            // The connected network is marked by its accent badge alone.
            row->setActive(connected);
            row->setBold(connected);
            row->setBusy(network.state == WirelessNetwork::State::Activating);
            row->setLocked(network.security != WirelessNetwork::Security::None
                           && network.security != WirelessNetwork::Security::Unknown);
            row->setRowEnabled(connected || network.state == WirelessNetwork::State::Deactivated);
        }
        m_networks = std::move(networks);
        m_list->requestLayout();
    }
    // The sections keep their switches when nothing is listed, so the panel
    // stays open with either kind of hardware.
    setBodyVisible(wired || wireless);
    contentChanged();
}

double NetworkPanel::listHeight() const
{
    return m_list->heightForWidth(kWidth);
}

static constexpr double kHeaderLineGap = 14;

double NetworkPanel::listLead() const
{
    return kHeaderLineGap - kHorizontalPadding + 1 + kHeaderLineGap - kBadgeInset;
}

double NetworkPanel::bodyInkInset() const
{
    return kBadgeInset;
}

double NetworkPanel::bodyHeight() const
{
    const bool listed = services().wiredAvailable() || services().wirelessHardwareEnabled();
    return listed ? listLead() + std::min(listHeight(), std::max(0.0, bodyMaximumHeight() - listLead())) : 0;
}

void NetworkPanel::layoutBody(double top)
{
    const bool listed = services().wiredAvailable() || services().wirelessHardwareEnabled();
    m_scroll->setVisible(listed);
    m_separator->setVisible(listed);
    const double baseline = top - kHorizontalPadding;
    const double lineY = snapToDevice(baseline + kHeaderLineGap, windowScale(this));
    m_separator->setGeometry({kHorizontalPadding, lineY, panelWidth() - 2 * kHorizontalPadding, 1});
    const double height = std::min(listHeight(), std::max(0.0, bodyMaximumHeight() - listLead()));
    m_scroll->setGeometry({0, top + listLead(), panelWidth(), height});
}

VolumePanel::VolumePanel(ControlCenterServices &services)
    : StatusPanelView(tr("Sound"), tr("Sound Settings"), "sound", services)
{
    m_noOutput = body()->addChild<ui::Label>(tr("No output device"));
    m_slider = body()->addChild<LevelSlider>();
    m_slider->setRange(0, 1, 0.01);
    m_slider->onMoved = [this](double value) {
        if (!this->services().hasSink())
            return;
        this->services().setVolume(value);
        this->services().setMuted(value == 0);
    };
    if (isSeparate()) {
        // The modules' line, its knob always shown.
        m_slider->setLine(true);
        m_low = body()->addChild<SvgIcon>();
        m_high = body()->addChild<SvgIcon>();
    }
    // TRANSLATORS: the heading above the list of sound output devices.
    m_heading = body()->addChild<ui::Label>(tr("Output"));
    m_heading->setWeight(kDemiBold);
    m_separator = body()->addChild<Separator>();
    refresh();
}

VolumePanel::~VolumePanel() = default;

void VolumePanel::retranslate()
{
    setTitles(tr("Sound"), tr("Sound Settings"));
    m_noOutput->setText(tr("No output device"));
    // TRANSLATORS: the heading above the list of sound output devices.
    m_heading->setText(tr("Output"));
    refresh();
}

void VolumePanel::refresh()
{
    ControlCenterServices &services = this->services();
    const bool sink = services.hasSink();
    m_noOutput->setVisible(!sink);
    m_slider->setVisible(sink);
    m_slider->setValue(sink ? services.volume() : 0);
    m_slider->setIcon(panel::artwork(volumeIconName(sink, services.volume()), false));
    if (m_low) {
        m_low->setVisible(sink);
        m_high->setVisible(sink);
    }

    std::vector<AudioOutput> outputs = services.outputs();
    if (outputs != m_outputs) {
        while (m_rows.size() > outputs.size()) {
            body()->takeChild(m_rows.back());
            m_rows.pop_back();
        }
        while (m_rows.size() < outputs.size()) {
            PanelRow *row = body()->addChild<PanelRow>();
            row->setGlyph("audio-volume-high");
            const size_t index = m_rows.size();
            row->onClicked = [this, index] {
                if (index < m_outputs.size() && !m_outputs[index].isDefault)
                    this->services().setDefaultOutput(m_outputs[index].id);
            };
            m_rows.push_back(row);
        }
        for (size_t i = 0; i < outputs.size(); ++i) {
            m_rows[i]->setText(outputs[i].name);
            m_rows[i]->setActive(outputs[i].isDefault);
        }
        m_outputs = std::move(outputs);
    }
    m_heading->setVisible(!m_outputs.empty());
    contentChanged();
}

static constexpr double kOutputLineAbove = 14;
static constexpr double kOutputLineBelow = 10;

double VolumePanel::bodyInkInset() const
{
    if (!m_outputs.empty())
        return kBadgeInset;
    if (m_slider->isVisible())
        return 0;
    return m_noOutput->isVisible() ? descent(m_noOutput) : 0;
}

double VolumePanel::bodyHeight() const
{
    std::vector<double> heights;
    if (m_noOutput->isVisible())
        heights.push_back(m_noOutput->sizeHint().height);
    if (m_slider->isVisible())
        heights.push_back(LevelSlider::kHeight);
    if (!m_outputs.empty()) {
        heights.push_back(kOutputLineAbove - kSectionSpacing + 1 + kOutputLineBelow + m_heading->sizeHint().height);
        double rows = 0;
        for (const PanelRow *row : m_rows)
            rows += row->heightForWidth(kWidth);
        heights.push_back(rows + (m_rows.size() - 1) * kListSpacing);
    }
    double height = 0;
    for (double value : heights)
        height += value;
    return heights.empty() ? 0 : height + (heights.size() - 1) * kSectionSpacing;
}

static constexpr double kLowIcon = 14;
static constexpr double kHighIcon = 18;

void VolumePanel::layoutLine(double x, double y, double width)
{
    const bool white = panel::dark(this);
    const ui::Color tint = panel::textColor(this);
    m_low->setFile(panel::artwork("audio-volume-low-symbolic", white));
    m_high->setFile(panel::artwork("audio-volume-high-symbolic", white));
    m_low->setTint(tint);
    m_high->setTint(tint);
    const double centre = y + LevelSlider::kHeight / 2;
    const double spacing = ui::Theme::current().smallSpacing * 1.5;
    m_low->setGeometry({x, centre - kLowIcon / 2, kLowIcon, kLowIcon});
    m_high->setGeometry({x + width - kHighIcon, centre - kHighIcon / 2, kHighIcon, kHighIcon});
    const double left = x + kLowIcon + spacing;
    const double right = x + width - kHighIcon - spacing;
    m_slider->setGeometry({left, y, std::max(0.0, right - left), LevelSlider::kHeight});
}

void VolumePanel::layoutBody(double top)
{
    const double x = kHorizontalPadding;
    const double width = panelWidth() - 2 * kHorizontalPadding;
    double y = top;
    m_noOutput->setColor(panel::secondaryTextColor(this));
    m_heading->setColor(panel::secondaryTextColor(this));
    if (m_noOutput->isVisible()) {
        m_noOutput->setGeometry({x, y, width, m_noOutput->sizeHint().height});
        y += m_noOutput->sizeHint().height + kSectionSpacing;
    }
    if (m_slider->isVisible()) {
        if (m_low)
            layoutLine(x, y, width);
        else
            m_slider->setGeometry({x, y, width, LevelSlider::kHeight});
        y += LevelSlider::kHeight + kSectionSpacing;
    }
    m_separator->setVisible(!m_outputs.empty());
    if (m_outputs.empty())
        return;
    const double separator = snapToDevice(y - kSectionSpacing + kOutputLineAbove, windowScale(this));
    m_separator->setGeometry({x, separator, width, 1});
    y = separator + 1 + kOutputLineBelow;
    m_heading->setGeometry({x, y, width, m_heading->sizeHint().height});
    y += m_heading->sizeHint().height + kSectionSpacing;
    for (PanelRow *row : m_rows) {
        const double height = row->heightForWidth(kWidth);
        row->setGeometry({kBackgroundMargin, y, panelWidth() - 2 * kBackgroundMargin, height});
        y += height + kListSpacing;
    }
}

static std::string deviceArtwork(const std::string &icon)
{
    std::string path = icon.empty() ? std::string() : ui::themeIconPath(icon, int(kGlyphSize));
    if (path.empty())
        path = ui::themeIconPath("bluetooth", int(kGlyphSize));
    return path;
}

static constexpr std::chrono::milliseconds kRequestTimeout {5000};

BluetoothPanel::BluetoothPanel(ControlCenterServices &services)
    : StatusPanelView(tr("Bluetooth"), tr("Bluetooth Settings"), "bluetooth", services)
{
    m_switch = addChild<ui::Switch>();
    m_switch->setPadding({0, 0, 0, 0});
    m_switch->setLayoutHints({.preferredHeight = kHeaderHeight});
    m_switch->onToggled = [this](bool checked) {
        // BlueZ reports other changes before the adapter's power state follows.
        m_requested = checked;
        m_requestTimer.start();
        this->services().setBluetoothEnabled(checked);
        refresh();
    };
    setAccessory(m_switch);

    m_separator = body()->addChild<Separator>();
    m_scroll = body()->addChild<ui::ScrollView>();
    m_scroll->setScrollDirections(false, true);
    m_list = m_scroll->setContent<PanelRowList>();

    m_requestTimer.setSingleShot(true);
    m_requestTimer.setInterval(kRequestTimeout);
    m_requestTimer.onTimeout = [this] {
        m_requested.reset();
        refresh();
    };
    refresh();
}

BluetoothPanel::~BluetoothPanel() = default;

void BluetoothPanel::retranslate()
{
    setTitles(tr("Bluetooth"), tr("Bluetooth Settings"));
    refresh();
}

bool BluetoothPanel::shownEnabled() const
{
    return m_requested.value_or(services().bluetoothEnabled());
}

void BluetoothPanel::refresh()
{
    ControlCenterServices &services = this->services();
    if (m_requested && *m_requested == services.bluetoothEnabled()) {
        m_requested.reset();
        m_requestTimer.stop();
    }
    m_switch->setChecked(shownEnabled());

    std::vector<BluetoothDevice> devices = services.bluetoothDevices();
    if (devices != m_devices) {
        while (m_rows.size() > devices.size()) {
            m_list->takeChild(m_rows.back());
            m_rows.pop_back();
        }
        while (m_rows.size() < devices.size()) {
            PanelRow *row = m_list->addChild<PanelRow>();
            const size_t index = m_rows.size();
            row->onClicked = [this, index] {
                if (index < m_devices.size())
                    this->services().setBluetoothDeviceConnected(m_devices[index].path, !m_devices[index].connected);
            };
            m_rows.push_back(row);
        }
        for (size_t i = 0; i < devices.size(); ++i) {
            const BluetoothDevice &device = devices[i];
            PanelRow *row = m_rows[i];
            if (i >= m_devices.size() || device.icon != m_devices[i].icon)
                row->setArtwork(deviceArtwork(device.icon));
            row->setText(device.name);
            row->setActive(device.connected);
            row->setBold(device.connected);
            row->setBusy(device.busy);
            row->setRowEnabled(!device.busy);
            row->setTrailingText(device.batteryPercentage >= 0 ? std::to_string(device.batteryPercentage) + "%"
                                                               : std::string());
        }
        m_devices = std::move(devices);
        m_list->requestLayout();
    }
    setBodyVisible(shownEnabled() && !m_devices.empty());
    contentChanged();
}

double BluetoothPanel::listHeight() const
{
    return m_list->heightForWidth(kWidth);
}

double BluetoothPanel::listLead() const
{
    return kHeaderLineGap - kHorizontalPadding + 1 + kHeaderLineGap - kBadgeInset;
}

double BluetoothPanel::bodyInkInset() const
{
    return kBadgeInset;
}

double BluetoothPanel::bodyHeight() const
{
    if (m_devices.empty())
        return 0;
    return listLead() + std::min(listHeight(), std::max(0.0, bodyMaximumHeight() - listLead()));
}

void BluetoothPanel::layoutBody(double top)
{
    const bool listed = !m_devices.empty();
    m_separator->setVisible(listed);
    m_scroll->setVisible(listed);
    const double baseline = top - kHorizontalPadding;
    const double lineY = snapToDevice(baseline + kHeaderLineGap, windowScale(this));
    m_separator->setGeometry({kHorizontalPadding, lineY, panelWidth() - 2 * kHorizontalPadding, 1});
    const double height = std::min(listHeight(), std::max(0.0, bodyMaximumHeight() - listLead()));
    m_scroll->setGeometry({0, top + listLead(), panelWidth(), height});
}

static const char *const kProfiles[] = {"power-saver", "balanced", "performance"};
static const char *const kProfileNames[] = {trNoop("Power save"), trNoop("Balanced"), trNoop("Performance")};

BatteryPanel::BatteryPanel(ControlCenterServices &services)
    : StatusPanelView(tr("Battery"), tr("Battery Settings"), "battery", services)
{
    m_source = body()->addChild<ui::Label>();
    m_source->setWrap(true);
    m_state = body()->addChild<ui::Label>();
    m_state->setWrap(true);
    m_separator = body()->addChild<Separator>();
    m_heading = body()->addChild<ui::Label>(tr("Power Mode"));
    m_heading->setWeight(kDemiBold);
    for (size_t i = 0; i < std::size(kProfiles); ++i) {
        PanelRow *row = body()->addChild<PanelRow>();
        row->setArtwork(panel::artwork(std::string("power-profile-") + kProfiles[i]));
        row->setText(tr(kProfileNames[i]));
        row->onClicked = [this, i] { this->services().setPowerProfile(kProfiles[i]); };
        m_rows.push_back(row);
    }
    refresh();
}

BatteryPanel::~BatteryPanel() = default;

void BatteryPanel::retranslate()
{
    setTitles(tr("Battery"), tr("Battery Settings"));
    m_heading->setText(tr("Power Mode"));
    for (size_t i = 0; i < m_rows.size(); ++i)
        m_rows[i]->setText(tr(kProfileNames[i]));
    refresh();
}

void BatteryPanel::refresh()
{
    ControlCenterServices &services = this->services();
    setTitleDetail(std::to_string(services.chargePercent()) + "%");
    m_source->setText(services.onBattery() ? tr("Power Source: Battery") : tr("Power Source: Power Adapter"));
    const std::string state = services.batteryStatus();
    m_state->setText(state);
    m_state->setVisible(!state.empty());
    m_profiles = services.powerProfiles();
    const std::string current = services.powerProfile();
    for (size_t i = 0; i < m_rows.size(); ++i) {
        m_rows[i]->setVisible(std::find(m_profiles.begin(), m_profiles.end(), kProfiles[i]) != m_profiles.end());
        m_rows[i]->setActive(current == kProfiles[i]);
    }
    m_heading->setVisible(!m_profiles.empty());
    m_separator->setVisible(!m_profiles.empty());
    contentChanged();
}

double BatteryPanel::bodyInkInset() const
{
    if (!m_profiles.empty())
        return kBadgeInset;
    return descent(m_state->isVisible() ? m_state : m_source);
}

double BatteryPanel::bodyHeight() const
{
    const double width = kWidth - 2 * kHorizontalPadding;
    double height = m_source->heightForWidth(width);
    if (m_state->isVisible())
        height += 3 + m_state->heightForWidth(width);
    if (m_profiles.empty())
        return height;
    const double margin = std::max(0.0, kSeparatorSpacing - kSectionSpacing);
    height += kSectionSpacing + margin + 1 + margin;
    height += kSectionSpacing + m_heading->sizeHint().height;
    double rows = 0;
    int count = 0;
    for (const PanelRow *row : m_rows) {
        if (!row->isVisible())
            continue;
        rows += row->heightForWidth(kWidth);
        ++count;
    }
    if (count > 0)
        height += kSectionSpacing + rows + (count - 1) * kListSpacing;
    return height;
}

void BatteryPanel::layoutBody(double top)
{
    const double x = kHorizontalPadding;
    const double width = kWidth - 2 * kHorizontalPadding;
    m_source->setColor(panel::secondaryTextColor(this));
    m_state->setColor(panel::secondaryTextColor(this));
    m_heading->setColor(panel::secondaryTextColor(this));
    double y = top;
    const double sourceHeight = m_source->heightForWidth(width);
    m_source->setGeometry({x, y, width, sourceHeight});
    y += sourceHeight;
    if (m_state->isVisible()) {
        const double stateHeight = m_state->heightForWidth(width);
        m_state->setGeometry({x, y + 3, width, stateHeight});
        y += 3 + stateHeight;
    }
    if (m_profiles.empty())
        return;
    const double margin = std::max(0.0, kSeparatorSpacing - kSectionSpacing);
    const double separator = snapToDevice(y + kSectionSpacing + margin, windowScale(this));
    m_separator->setGeometry({x, separator, width, 1});
    y = separator + 1 + margin + kSectionSpacing;
    m_heading->setGeometry({x, y, width, m_heading->sizeHint().height});
    y += m_heading->sizeHint().height + kSectionSpacing;
    for (PanelRow *row : m_rows) {
        if (!row->isVisible())
            continue;
        const double height = row->heightForWidth(kWidth);
        row->setGeometry({kBackgroundMargin, y, kWidth - 2 * kBackgroundMargin, height});
        y += height + kListSpacing;
    }
}

} // namespace viginity::shell
