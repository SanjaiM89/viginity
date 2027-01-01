// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "base/dbus.h"
#include "base/i18n.h"
#include "base/locale.h"
#include "base/signal.h"
#include "base/timer.h"
#include "viginity/display/night_light.h"
#include "viginity/display/screen.h"
#include "pages/display/arrangement.h"
#include "ui/dialog_window.h"
#include "ui/keys.h"
#include "ui/label.h"
#include "ui/cell_layout.h"
#include "ui/slider.h"
#include "ui/switch.h"
#include "ui/theme.h"
#include "ui/window.h"
#include "widgets/card.h"
#include "widgets/listrow.h"
#include "widgets/metrics.h"
#include "widgets/rowcombobox.h"
#include "widgets/sections.h"
#include "widgets/sliderrow.h"
#include "window/page.h"
#include "window/pagelist.h"
#include "window/settingswindow.h"

using namespace viginity;
using namespace viginity::display;
using namespace viginity::ui;
using namespace std::chrono_literals;
using viginity::i18n::format;
using viginity::i18n::tr;
using viginity::i18n::trc;
using viginity::i18n::trn;

namespace settings {

// A time of day in the user's short time format, such as "6:00 PM".
static std::string timeOfDay(int minutes)
{
    return base::Locale::system().toString(base::ClockTime{minutes / 60, minutes % 60},
                                           base::Locale::FormatType::Short);
}

static std::string percent(double scale)
{
    // TRANSLATORS: a percentage, such as "92%".
    return format(tr("{percent}%"), {{"percent", std::to_string(int(std::lround(scale * 100)))}});
}

// A menu item marked as the best choice for the screen.
static std::string recommended(const std::string& item)
{
    return format(tr("{item} (Recommended)"), {{"item", item}});
}

namespace {

// Brightness of one display, addressed by its DRM connector name ("card0-eDP-1").
class Brightness
{
public:
    Brightness()
        : m_service(base::dbus::Connection::session(), "org.viginity.Services", "/org/viginity/Services/Brightness",
                    "org.viginity.Services.Brightness")
    {
        m_matches.push_back(m_service.onSignal("displaysChanged", [this](const base::dbus::Message&) { refresh(); }));
        m_matches.push_back(
                m_service.onSignal("displayBrightnessChanged", [this](const base::dbus::Message& message) {
                    std::string display;
                    int32_t value = 0;
                    if (message.read(display, value))
                        handleValueChanged(display, value);
                }));
    }

    void setDisplay(const std::string& display)
    {
        if (m_display == display)
            return;
        m_display = display;
        refresh();
    }

    bool available() const { return m_available; }
    // 1 to 100.
    int value() const { return m_value; }

    void setValue(int value)
    {
        if (m_available)
            m_service.send("setDisplayBrightness", m_display, int32_t(value));
    }

    // available() or value() changed.
    base::Signal<> changed;

private:
    // Read at once, as the row is shown or not from the page's first frame.
    void refresh()
    {
        const auto displays = m_service.call("displays").value<std::vector<std::string>>();
        const bool available = !m_display.empty() && displays
                               && std::find(displays->begin(), displays->end(), m_display) != displays->end();
        if (available) {
            if (const auto value = m_service.call("displayBrightness", m_display).value<int32_t>())
                handleValueChanged(m_display, *value);
        }
        if (m_available != available) {
            m_available = available;
            changed.emit();
        }
    }

    void handleValueChanged(const std::string& display, int value)
    {
        if (display != m_display || value < 0 || m_value == value)
            return;
        m_value = value;
        changed.emit();
    }

    base::dbus::Proxy m_service;
    std::vector<base::dbus::Match> m_matches;
    std::string m_display;
    bool m_available = false;
    int m_value = 0;
};

// A row whose control spans half of it, as the Qt version's RowSlider did;
// the label takes the rest.
class HalfRow : public ListRow
{
public:
    using ListRow::ListRow;

    void setControl(View* control) { m_control = control; }

protected:
    void layout() override
    {
        const double width = std::round((geometry().width - 2 * metrics::cardHorizontalPadding) / 2);
        if (m_control && m_control->layoutHints().preferredWidth != width)
            m_control->setLayoutHints({.preferredWidth = width});
        ListRow::layout();
    }

private:
    View* m_control = nullptr;
};

// The half-hour steps of a day; a time set some other way shows as the nearest.
class TimeComboBox : public RowComboBox
{
public:
    TimeComboBox()
    {
        std::vector<std::string> times;
        for (int step = 0; step < 48; ++step)
            times.push_back(timeOfDay(step * 30));
        setItems(std::move(times));
        onActivated = [this](int index) {
            if (onPicked)
                onPicked(index * 30);
        };
    }

    void setMinutes(int minutes) { setCurrentIndex(int(std::lround(minutes / 30.0)) % 48); }

    std::function<void(int minutes)> onPicked;
};

// The current mode's logical size: its pixels divided by the scale, and the
// width and height swapped for a quarter turn.
static std::pair<int, int> logicalSize(const OutputModel& model, int row)
{
    if (row < 0 || row >= model.count())
        return {1, 1};
    const std::vector<std::string> resolutions = model.resolutions(row);
    const int index = model.resolutionIndex(row);
    int width = 0;
    int height = 0;
    if (index >= 0 && index < int(resolutions.size()))
        std::sscanf(resolutions[index].c_str(), "%d %*s %d", &width, &height);
    if (width <= 0 || height <= 0) {
        width = 1920;
        height = 1080;
    }
    const double scale = model.scale(row) > 0 ? model.scale(row) : 1.0;
    int logicalWidth = std::max(1, int(std::lround(width / scale)));
    int logicalHeight = std::max(1, int(std::lround(height / scale)));
    if (model.rotation(row) == OutputModel::Left || model.rotation(row) == OutputModel::Right)
        std::swap(logicalWidth, logicalHeight);
    return {logicalWidth, logicalHeight};
}

class DisplayPage : public Page
{
public:
    explicit DisplayPage(SettingsWindow& window)
        : Page(window, tr("Display"))
    {
        m_screens = content()->addChild<ColumnLayout>();
        m_screens->setSpacing(metrics::sectionLabelSpacing);
        m_screens->setLayoutHints({.fillWidth = true});

        // The displays as they sit on the desk; a tile picks the one whose
        // resolution and arrangement follow.
        m_arrangementLabel = m_screens->addChild<SectionLabel>(tr("Arrangement"));
        m_arrangementLabel->setName("display:arrangementLabel");
        Card* arrangementCard = m_screens->addChild<Card>();
        arrangementCard->setName("display:arrangement");
        m_canvas = arrangementCard->addChild<DisplayArrangement>();
        m_canvas->setName("display:canvas");
        m_canvas->onSelected = [this](int row) { selectRow(row); };
        m_canvas->onMoved = [this](int row, OutputModel::Point position) {
            if (!outputs().setPosition(row, position))
                updateScreens();
        };
        m_arrangementHint = arrangementCard->addChild<SecondaryLabel>(
                tr("Drag displays to match their physical arrangement."));
        m_arrangementHint->setName("display:arrangementHint");
        m_arrangementHint->setWrap(true);
        m_arrangementHint->setLayoutHints({.fillWidth = true});

        m_screenName = m_screens->addChild<SectionLabel>();
        m_screenName->setName("display:name");
        // The ListView's delegate: a layout as wide as the page, as tall as it needs.
        m_screenPage = m_screens->addChild<ColumnLayout>();
        m_screenPage->setSpacing(metrics::cardSpacing);
        m_screenPage->setLayoutHints({.fillWidth = true});
        buildModes();
        buildArrangement();

        m_errorCard = content()->addChild<Card>();
        m_errorCard->setName("display:error");
        m_error = m_errorCard->addChild<Label>();
        m_error->setWrap(true);
        m_error->setLayoutHints({.fillWidth = true});

        buildNightLight();

        m_brightnessTimer.setSingleShot(true);
        m_brightnessTimer.setInterval(100ms);
        m_brightnessTimer.onTimeout = [this] {
            m_brightness.setValue(int(std::lround(m_brightnessSlider->slider()->value())));
        };
        m_temperatureTimer.setSingleShot(true);
        m_temperatureTimer.setInterval(100ms);
        m_temperatureTimer.onTimeout = [this] { m_nightLight.setTemperature(m_pendingTemperature); };

        m_subscriptions.push_back(m_screen.stateChanged.connect([this] { updateScreens(); }));
        m_subscriptions.push_back(m_screen.outputModel().rowsChanged.connect([this] { updateScreens(); }));
        m_subscriptions.push_back(m_screen.outputModel().changed.connect([this] { updateScreens(); }));
        m_subscriptions.push_back(m_brightness.changed.connect([this] { updateBrightness(); }));
        m_subscriptions.push_back(m_nightLight.changed.connect([this] { updateNightLight(); }));
        updateScreens();
        updateNightLight();
    }

    ~DisplayPage() override
    {
        m_subscriptions.clear();
    }

private:
    OutputModel& outputs() { return m_screen.outputModel(); }
    int currentRow() const
    {
        const int count = m_screen.outputModel().count();
        return std::min(std::max(m_selectedRow, 0), std::max(count - 1, 0));
    }

    // A tile on the arrangement picked a display.
    void selectRow(int row)
    {
        OutputModel& model = outputs();
        if (row < 0 || row >= model.count() || row == m_selectedRow)
            return;
        m_selectedRow = row;
        m_selectedId = model.id(row);
        m_canvas->setSelectedRow(row);
        updateScreens();
    }

    void buildModes()
    {
        Card* card = m_screenPage->addChild<Card>(Card::Style::List);
        m_brightnessRow = card->addChild<HalfRow>(tr("Brightness"));
        m_brightnessRow->setName("display:brightness");
        m_brightnessRow->setInteractive(false);
        m_brightnessRow->setMinimumRowHeight(metrics::controlRowHeight);
        m_brightnessSlider = m_brightnessRow->addContent<RowSlider>();
        m_brightnessRow->setControl(m_brightnessSlider);
        Slider* slider = m_brightnessSlider->slider();
        slider->setRange(1, 100);
        slider->setStepSize(1);
        slider->onMoved = [this](double) { m_brightnessTimer.start(); };
        slider->setValueToolTip([](double value) { return std::to_string(std::lround(value)); });

        m_resolutionRow = card->addChild<ListRow>(tr("Resolution"));
        m_resolutionRow->setInteractive(false);
        m_resolution = m_resolutionRow->addContent<RowComboBox>();
        m_resolution->setName("display:resolution");
        m_resolution->onActivated = [this](int index) { outputs().setResolutionIndex(currentRow(), index); };

        ListRow* refreshRow = card->addChild<ListRow>(tr("Refresh rate"));
        refreshRow->setInteractive(false);
        m_refreshRate = refreshRow->addContent<RowComboBox>();
        m_refreshRate->setName("display:refresh");
        m_refreshRate->onActivated = [this](int index) { outputs().setRefreshRateIndex(currentRow(), index); };

        ListRow* scaleRow = card->addChild<ListRow>(tr("Scale"));
        scaleRow->setInteractive(false);
        m_scale = scaleRow->addContent<RowComboBox>();
        m_scale->setName("display:scale");
        m_scale->onActivated = [this](int index) {
            const std::vector<double> scales = outputs().supportedScales();
            if (index >= 0 && index < int(scales.size()))
                outputs().setScale(currentRow(), scales[index]);
        };

        ListRow* rotationRow = card->addChild<ListRow>(tr("Rotation"));
        rotationRow->setInteractive(false);
        // Paired with the labels as the old rotation pictures were.
        m_rotation = rotationRow->addContent<RowComboBox>(
            std::vector<std::string>{trc("rotation", "Normal"), "90°", "180°", "270°"});
        m_rotation->setName("display:rotation");
        m_rotation->onActivated = [this](int index) {
            static const int rotations[] = {OutputModel::None, OutputModel::Left, OutputModel::Inverted,
                                            OutputModel::Right};
            if (index >= 0 && index < 4)
                outputs().setRotation(currentRow(), rotations[index]);
        };
    }

    // How a screen sits among the others.
    void buildArrangement()
    {
        m_options = m_screenPage->addChild<Card>(Card::Style::List);
        m_options->setName("display:options");
        m_enabled = m_options->addChild<SwitchRow>(tr("Enabled"));
        m_enabled->setName("display:enabled");
        m_enabled->onToggled = [this](bool checked) {
            if (!outputs().setEnabled(currentRow(), checked))
                updateScreens();
        };
        // A screen stops being primary only when another one takes over, so
        // the switch turns on and never off.
        m_primary = m_options->addChild<SwitchRow>(tr("Primary"));
        m_primary->setName("display:primary");
        m_primary->onToggled = [this](bool) {
            if (!outputs().setPrimary(currentRow()))
                updateScreens();
        };
        m_modeRow = m_options->addChild<ListRow>(tr("Mode"));
        m_modeRow->setInteractive(false);
        m_mode = m_modeRow->addContent<RowComboBox>();
        m_mode->setName("display:mode");
        m_mode->onActivated = [this](int index) {
            if (index >= 0 && index < int(m_sourceIndices.size()))
                outputs().setReplicationSourceIndex(currentRow(), m_sourceIndices[index]);
        };
    }

    void buildNightLight()
    {
        m_nightCard = content()->addChild<Card>(Card::Style::List);
        m_nightCard->setName("display:nightlight");
        m_nightSwitch = m_nightCard->addChild<SwitchRow>(tr("Night Light"));
        m_nightSwitch->onToggled = [this](bool checked) { m_nightLight.setEnabled(checked); };

        m_temperature = m_nightCard->addChild<SliderRow>(tr("Color temperature"));
        m_temperature->setCaptions(tr("Less warm"), tr("More warm"));
        m_temperature->setRange(0, 1);
        m_temperature->onMoved = [this](double value) {
            m_pendingTemperature = value;
            m_temperatureTimer.start();
        };
        m_temperature->onPressedChanged = [this] {
            const bool pressed = m_temperature->isPressed();
            // The last move goes out before the preview ends, or it would only be saved.
            if (!pressed && m_temperatureTimer.isActive()) {
                m_temperatureTimer.stop();
                m_nightLight.setTemperature(m_pendingTemperature);
            }
            m_nightLight.setPreview(pressed);
        };

        ListRow* scheduleRow = m_nightCard->addChild<ListRow>(tr("Schedule"));
        scheduleRow->setInteractive(false);
        m_schedule = scheduleRow->addContent<RowComboBox>(
            std::vector<std::string>{tr("Never"), tr("Sunset to sunrise"), tr("Custom")});
        m_schedule->setName("display:schedule");
        m_schedule->onActivated = [this](int index) { m_nightLight.setSchedule(index); };

        m_sunsetRow = m_nightCard->addChild<ListRow>(tr("Sunset"));
        m_sunsetRow->setName("display:sunset");
        m_sunsetRow->setInteractive(false);
        m_sunset = m_sunsetRow->addContent<SecondaryLabel>();
        m_sunriseRow = m_nightCard->addChild<ListRow>(tr("Sunrise"));
        m_sunriseRow->setInteractive(false);
        m_sunrise = m_sunriseRow->addContent<SecondaryLabel>();

        m_fromRow = m_nightCard->addChild<ListRow>(tr("From"));
        m_fromRow->setName("display:from");
        m_fromRow->setInteractive(false);
        m_from = m_fromRow->addContent<TimeComboBox>();
        m_from->onPicked = [this](int minutes) { m_nightLight.setCustomStart(minutes); };
        m_toRow = m_nightCard->addChild<ListRow>(tr("To"));
        m_toRow->setInteractive(false);
        m_to = m_toRow->addContent<TimeComboBox>();
        m_to->onPicked = [this](int minutes) { m_nightLight.setCustomEnd(minutes); };
    }

    void updateScreens()
    {
        OutputModel& model = outputs();
        const int count = model.count();

        // The selected display keeps its settings while the rows move around
        // it; without it, the primary is the one to show.
        int row = -1;
        for (int candidate = 0; candidate < count; ++candidate) {
            if (!m_selectedId.empty() && model.id(candidate) == m_selectedId) {
                row = candidate;
                break;
            }
        }
        if (row < 0 && count > 0) {
            row = 0;
            for (int candidate = 0; candidate < count; ++candidate) {
                if (model.isPrimary(candidate)) {
                    row = candidate;
                    break;
                }
            }
        }
        m_selectedRow = row;
        m_selectedId = count > 0 ? model.id(row) : std::string();

        std::vector<DisplayArrangement::Display> displays;
        displays.reserve(count);
        int enabled = 0;
        for (int candidate = 0; candidate < count; ++candidate) {
            const auto [width, height] = logicalSize(model, candidate);
            displays.push_back({candidate,
                                model.name(candidate).empty() ? tr("Screen") : model.name(candidate),
                                width, height, model.position(candidate), model.isEnabled(candidate),
                                model.isPrimary(candidate), model.isInternal(candidate)});
            if (model.isEnabled(candidate))
                ++enabled;
        }
        m_canvas->setDisplays(std::move(displays));
        m_canvas->setSelectedRow(row);

        m_screens->setVisible(count > 0);
        m_screenName->setVisible(count > 0 && row >= 0);
        m_arrangementHint->setVisible(count > 1);
        if (row >= 0) {
            m_screenName->setText(model.name(row).empty() ? tr("Screen") : model.name(row));
        }
        m_screenPage->setEnabled(m_screen.available() && !m_screen.busy() && !m_screen.pendingConfirmation());

        if (count > 0) {
            const std::vector<std::string> resolutions = model.resolutions(row);
            std::vector<std::string> resolutionItems;
            for (int i = 0; i < int(resolutions.size()); ++i) {
                // "Recommended" is only a hint while choosing.
                resolutionItems.push_back(i == model.recommendedResolutionIndex(row) ? recommended(resolutions[i])
                                                                                     : resolutions[i]);
            }
            setItems(m_resolution, resolutionItems);
            m_resolution->setCurrentIndex(model.resolutionIndex(row));
            const int resolution = m_resolution->currentIndex();
            m_resolution->setDisplayText(resolution >= 0 && resolution < int(resolutions.size())
                                             ? resolutions[resolution]
                                             : std::string());

            setItems(m_refreshRate, model.refreshRates(row));
            m_refreshRate->setCurrentIndex(std::max(0, model.refreshRateIndex(row)));

            const std::vector<double> scales = model.supportedScales();
            std::vector<std::string> scaleItems;
            int nearest = 0;
            for (int i = 0; i < int(scales.size()); ++i) {
                const bool recommendedScale = std::abs(scales[i] - model.recommendedScale(row)) < 0.001;
                scaleItems.push_back(recommendedScale ? recommended(percent(scales[i])) : percent(scales[i]));
                // The nearest step, for a scale set some other way.
                if (std::abs(scales[i] - model.scale(row)) < std::abs(scales[nearest] - model.scale(row)))
                    nearest = i;
            }
            setItems(m_scale, scaleItems);
            m_scale->setCurrentIndex(nearest);
            m_scale->setDisplayText(percent(scales[nearest]));

            static const int rotations[] = {OutputModel::None, OutputModel::Left, OutputModel::Inverted,
                                            OutputModel::Right};
            const auto rotation = std::find(std::begin(rotations), std::end(rotations), model.rotation(row));
            m_rotation->setCurrentIndex(rotation == std::end(rotations) ? 0 : int(rotation - std::begin(rotations)));

            m_options->setVisible(count > 1);
            m_enabled->setChecked(model.isEnabled(row));
            m_enabled->control()->setEnabled(!model.isEnabled(row) || enabled > 1);
            m_primary->setChecked(model.isPrimary(row));
            m_primary->control()->setEnabled(model.isEnabled(row) && !model.isPrimary(row)
                                             && !model.replicationSourceIndex(row));
            updateMode(row);

            m_brightness.setDisplay(model.drmConnector(row));
        } else {
            m_options->setVisible(false);
        }
        updateBrightness();

        m_errorCard->setVisible(m_screen.loaded() && (!m_screen.available() || !m_screen.error().empty()));
        m_error->setText(m_screen.available() ? m_screen.error()
                                              : tr("Display configuration is unavailable in this session."));
        updateConfirmation();

        // An apply that came back failed leaves the compositor's message in
        // error(); say it in a dialog of its own rather than only inline.
        const bool busy = m_screen.busy();
        if (m_wasBusy && !busy && m_screen.available() && !m_screen.error().empty())
            showNotice(m_screen.error());
        m_wasBusy = busy;
    }

    void updateMode(int row)
    {
        const auto& model = outputs();
        const int count = model.count();
        m_modeRow->setVisible((model.capabilities(row) & 4) != 0);
        m_modeRow->setEnabled(model.isEnabled(row));
        const auto sources = model.replicationSources(row);
        std::vector<std::string> choices{sources.front()};
        m_sourceIndices = {0};
        for (int other = 0; other < count; ++other) {
            if (other == row || !model.isEnabled(other) || !(model.capabilities(other) & 4))
                continue;
            const int index = other < row ? other + 1 : other;
            const int mirror = model.replicationSourceIndex(other);
            if (mirror && mirror != (row < other ? row + 1 : row))
                continue;
            choices.push_back(sources[index]);
            m_sourceIndices.push_back(index);
        }
        setItems(m_mode, choices);
        const auto source = std::find(m_sourceIndices.begin(), m_sourceIndices.end(),
                                      model.replicationSourceIndex(row));
        m_mode->setCurrentIndex(int(source - m_sourceIndices.begin()));
    }

    // The compositor reverted a mode the connection cannot carry and said
    // why; the message is its own, shown as it wrote it.
    void showNotice(const std::string& message)
    {
        m_notice = std::make_unique<DialogWindow>(&settingsWindow().window(),
                                                  tr("Display mode not supported"), 400);
        m_notice->setCloseVisible(false);
        auto content = std::make_unique<ColumnLayout>();
        content->setSpacing(metrics::dialogSpacing);
        Label* text = content->addChild<Label>(message);
        text->setName("display:noticeText");
        text->setWrap(true);
        text->setLayoutHints({.fillWidth = true});
        RowLayout* buttons = content->addChild<RowLayout>();
        buttons->setSpacing(metrics::dialogButtonSpacing);
        buttons->setLayoutHints({.horizontalAlignment = Alignment::End});
        DialogButton* ok = buttons->addChild<DialogButton>(tr("OK"), true);
        ok->setName("display:noticeOk");
        ok->onClicked = [this] { m_notice->close(); };
        m_notice->setContentView(std::move(content));
        m_notice->window()->addShortcut(NoModifier, key::Escape, [this] { m_notice->close(); });
        m_notice->show();
    }

    void updateBrightness()
    {
        m_brightnessRow->setVisible(m_brightness.available());
        if (!m_brightnessSlider->slider()->isPressed() && !m_brightnessTimer.isActive())
            m_brightnessSlider->slider()->setValue(m_brightness.value());
    }

    // Only when they change, so an open menu stays as it is.
    void setItems(RowComboBox* box, const std::vector<std::string>& items)
    {
        std::vector<std::string>& shown = m_items[box];
        if (shown == items)
            return;
        shown = items;
        box->setItems(items);
    }

    // The compositor reverts the previewed mode on its own deadline; the
    // dialog only relays it and goes away with the preview.
    void updateConfirmation()
    {
        if (!m_screen.pendingConfirmation()) {
            m_confirmation.reset();
            return;
        }
        const int seconds = m_screen.confirmationSeconds();
        const std::string text = trn("The previous settings come back in {n} second.",
                                     "The previous settings come back in {n} seconds.", seconds);
        if (m_confirmation) {
            m_confirmation->setText(text);
            return;
        }
        m_confirmation = std::make_unique<ConfirmDialog>(&settingsWindow().window(),
                                                         tr("Keep these display settings?"), text);
        m_confirmation->setCancelText(tr("Revert"));
        m_confirmation->setConfirmText(tr("Keep"));
        m_confirmation->onAccepted = [this] { m_screen.keep(); };
        m_confirmation->onRejected = [this] { m_screen.revert(); };
        m_confirmation->show();
    }

    void updateNightLight()
    {
        m_nightCard->setVisible(m_nightLight.available());
        m_nightCard->setEnabled(m_nightLight.loaded());
        m_nightSwitch->setChecked(m_nightLight.enabled());
        m_temperature->setValue(m_nightLight.temperature());
        m_schedule->setCurrentIndex(m_nightLight.schedule());
        const bool sunsetToSunrise = m_nightLight.schedule() == NightLight::SunsetToSunrise;
        const bool custom = m_nightLight.schedule() == NightLight::Custom;
        m_sunsetRow->setVisible(sunsetToSunrise);
        m_sunriseRow->setVisible(sunsetToSunrise);
        m_sunset->setText(timeOfDay(m_nightLight.sunset()));
        m_sunrise->setText(timeOfDay(m_nightLight.sunrise()));
        m_fromRow->setVisible(custom);
        m_toRow->setVisible(custom);
        m_from->setMinutes(m_nightLight.customStart());
        m_to->setMinutes(m_nightLight.customEnd());
    }

    Screen m_screen;
    NightLight m_nightLight;
    Brightness m_brightness;
    base::Timer m_brightnessTimer;
    base::Timer m_temperatureTimer;
    double m_pendingTemperature = 0;
    int m_selectedRow = 0;
    std::string m_selectedId;
    ColumnLayout* m_screens;
    SectionLabel* m_arrangementLabel;
    DisplayArrangement* m_canvas;
    SecondaryLabel* m_arrangementHint;
    SectionLabel* m_screenName;
    ColumnLayout* m_screenPage;
    HalfRow* m_brightnessRow;
    RowSlider* m_brightnessSlider;
    ListRow* m_resolutionRow;
    RowComboBox* m_resolution;
    RowComboBox* m_refreshRate;
    RowComboBox* m_scale;
    RowComboBox* m_rotation;
    Card* m_options;
    SwitchRow* m_enabled;
    SwitchRow* m_primary;
    ListRow* m_modeRow;
    RowComboBox* m_mode;
    std::vector<int> m_sourceIndices;
    Card* m_errorCard;
    Label* m_error;
    Card* m_nightCard;
    SwitchRow* m_nightSwitch;
    SliderRow* m_temperature;
    RowComboBox* m_schedule;
    ListRow* m_sunsetRow;
    Label* m_sunset;
    ListRow* m_sunriseRow;
    Label* m_sunrise;
    ListRow* m_fromRow;
    TimeComboBox* m_from;
    ListRow* m_toRow;
    TimeComboBox* m_to;
    std::unique_ptr<ConfirmDialog> m_confirmation;
    std::unique_ptr<DialogWindow> m_notice;
    bool m_wasBusy = false;
    std::map<RowComboBox*, std::vector<std::string>> m_items;
    std::vector<base::Subscription> m_subscriptions;
};

} // namespace

static const PageRegistration registration("display", [](SettingsWindow& window) -> std::unique_ptr<Page> {
    return std::make_unique<DisplayPage>(window);
});

} // namespace settings
