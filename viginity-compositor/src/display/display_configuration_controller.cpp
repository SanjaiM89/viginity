// Copyright 2015 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE.chromium file.
//
// Upstream: chromium/src/ash/display/resolution_notification_controller.cc
// Revision: 7acd40ddefff49c9d36144999aafdbb674dbd07a

#include "display/display_configuration_controller.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <format>

#include "base/event_loop.h"
#include "base/uuid.h"
#include "core/main_loop.h"
#include "display/recommended_scale.h"

namespace viginity::display {
namespace {

const DisplaySnapshot *snapshotForId(const HardwareSnapshot &hardware, const DisplayId &id)
{
    for (const auto &display : hardware.displays) {
        if (display.sessionId == id)
            return &display;
    }
    return nullptr;
}

} // namespace

DisplayConfigurationController::DisplayConfigurationController(DisplayManager *manager,
                                                               NativeDisplayDelegate *delegate,
                                                               DisplayPreferences preferences)
    : m_manager(manager)
    , m_delegate(delegate)
    , m_configurator(delegate)
    , m_preferences(std::move(preferences))
    , m_previewTimer(core::mainLoop())
{
    m_previewTimer.setSingleShot(true);
    m_previewTimer.onTimeout = [this] {
        startRevert(DisplayErrorCode::Cancelled, "Display preview timed out");
    };
    m_hardwareInvalidated = m_delegate->hardwareInvalidated.connect(
            [this](uint64_t generation) { hardwareInvalidated(generation); });
    m_linkStatus = m_delegate->linkStatusFailed.connect(
            [this](const std::string &connector) { linkStatusFailed(connector); });
    if (m_manager->hardware() && m_manager->applied()
        && !m_manager->applied()->logicalDisplays.empty()
        && m_manager->applied()->topologyGeneration == m_manager->hardware()->topologyGeneration) {
        m_lastGood = KnownGood {*m_manager->applied(),
                                makeRequest(*m_manager->hardware(), *m_manager->applied()),
                                m_manager->hardware()->topologyGeneration};
    }
}

std::string DisplayConfigurationController::nextToken(const char *prefix) const
{
    return std::string(prefix) + '-' + base::Uuid::generate().toString();
}

void DisplayConfigurationController::finish(const std::string &operationToken,
                                            ConfigurationResult result)
{
    m_operationActive = false;
    operationFinished(operationToken, std::move(result));
    if (m_pendingLinkConnector && !m_recoveringLink) {
        const std::string connector = std::move(*m_pendingLinkConnector);
        m_pendingLinkConnector.reset();
        core::mainLoop()->post([this, alive = std::weak_ptr<bool>(m_alive), connector] {
            if (!alive.expired())
                linkStatusFailed(connector);
        });
    }
}

std::string DisplayConfigurationController::test(const DisplayConfiguration &request)
{
    const std::string token = nextToken("test");
    if (m_operationActive || m_preview || m_manager->isPublishing() || m_topologyPending) {
        operationFinished(
                token,
                {false,
                 false,
                 {DisplayErrorCode::Busy, "A display preview is active", {}},
                 std::nullopt});
        return token;
    }
    if (!m_manager->hardware()) {
        finish(token,
               {false,
                false,
                {DisplayErrorCode::Unavailable, "No display hardware state", {}},
                std::nullopt});
        return token;
    }
    m_operationActive = true;
    const uint64_t revision = m_manager->applied() ? m_manager->applied()->revision : 0;
    auto exact = request;
    exact.allowModeFallback = false;
    m_configurator.test(*m_manager->hardware(), revision, exact,
                        [this, token](ConfigurationResult result) mutable {
                            finish(token, std::move(result));
                        });
    return token;
}

std::string DisplayConfigurationController::apply(const DisplayConfiguration &request,
                                              const std::string &owner, int timeoutMs)
{
    const std::string operationToken = nextToken("apply");
    if (m_operationActive || m_preview || m_manager->isPublishing()
        || (m_topologyPending && owner != "topology")) {
        operationFinished(
                operationToken,
                {false,
                 false,
                 {DisplayErrorCode::Busy, "A display transaction is active", {}},
                 std::nullopt});
        return operationToken;
    }
    if (!m_manager->hardware() || !m_manager->applied()) {
        finish(operationToken,
               {false,
                false,
                {DisplayErrorCode::Unavailable, "No applied display state", {}},
                std::nullopt});
        return operationToken;
    }
    const auto hardware = *m_manager->hardware();
    const auto previous = *m_manager->applied();
    auto exactRequest = request;
    exactRequest.allowModeFallback = owner == "topology" && timeoutMs < 0;
    const auto validated = DisplayConfigurationValidator::validateExtended(
            hardware, previous.revision, exactRequest);
    if (!validated.succeeded) {
        finish(operationToken, {false, false, validated.error, std::nullopt});
        return operationToken;
    }
    if (!previous.logicalDisplays.empty()
        && previous.topologyGeneration == hardware.topologyGeneration) {
        m_lastGood = KnownGood {previous, makeRequest(hardware, previous),
                                hardware.topologyGeneration};
    } else {
        m_lastGood.reset();
    }

    m_operationActive = true;
    m_configurator.apply(
            hardware, previous.revision, validated.normalized,
            [this, operationToken, owner, hardware, previous, validated, timeoutMs,
             epoch = m_hardwareEpoch](ConfigurationResult result) mutable {
                if (!result.succeeded) {
                    if (result.linkTrainingFailed) {
                        recoverLinkFailure(operationToken, validated.normalized, hardware,
                                           result.error.affectedDisplays, {});
                        return;
                    }
                    finish(operationToken, std::move(result));
                    return;
                }
                const auto selected = result.selected
                        ? DisplayConfigurationValidator::validateExtended(
                                  hardware, previous.revision, *result.selected)
                        : validated;
                if (!selected.succeeded) {
                    finish(operationToken, {false, false, selected.error, std::nullopt});
                    return;
                }
                AppliedConfiguration applied = result.selected
                        ? makeApplied(hardware, selected, previous.revision + 1)
                        : result.applied.value_or(
                                  makeApplied(hardware, selected, previous.revision + 1));
                if (applied.revision <= previous.revision)
                    applied.revision = previous.revision + 1;
                if (timeoutMs < 0) {
                    DisplayError error;
                    if (!m_manager->installApplied(applied, &error))
                        finish(operationToken, {false, false, error, std::nullopt});
                    else {
                        result.applied = applied;
                        m_lastOperationToken = operationToken;
                        if (epoch != m_hardwareEpoch) {
                            result.succeeded = false;
                            result.error = {
                                    DisplayErrorCode::StaleConfiguration,
                                    "Hardware changed during recovery publication",
                                    {}};
                        }
                        finish(operationToken, std::move(result));
                    }
                    return;
                }
                Preview preview;
                preview.token = nextToken("preview");
                preview.operationToken = operationToken;
                preview.owner = owner;
                preview.requested = validated.normalized;
                preview.rollbackApplied = previous;
                preview.rollbackRequest = makeRequest(hardware, previous);
                const auto now = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::system_clock::now().time_since_epoch());
                preview.deadlineMs = now.count() + std::max(1, timeoutMs);
                m_preview = std::move(preview);
                DisplayError error;
                if (!m_manager->installApplied(applied, &error)) {
                    m_operationActive = false;
                    startRevert(error.code, error.message, operationToken);
                    return;
                }
                if (epoch != m_hardwareEpoch) {
                    m_preview.reset();
                    finish(operationToken,
                           {false,
                            false,
                            {DisplayErrorCode::StaleConfiguration,
                             "Hardware changed during publication",
                             {}},
                            applied});
                    return;
                }
                if (timeoutMs == 0) {
                    if (!m_preferences.save(hardware, validated.normalized, &error)) {
                        m_operationActive = false;
                        startRevert(error.code, error.message, operationToken);
                        return;
                    }
                    m_preview.reset();
                    m_lastOperationToken = operationToken;
                    m_persisted = validated.normalized;
                    m_persistedGeneration = hardware.topologyGeneration;
                    result.applied = applied;
                    finish(operationToken, std::move(result));
                    return;
                }
                m_previewTimer.start(std::chrono::milliseconds(std::max(1, timeoutMs)));
                m_lastOperationToken = operationToken;
                result.applied = applied;
                m_operationActive = false;
                previewChanged(m_preview->token, m_preview->deadlineMs);
                operationFinished(operationToken, std::move(result));
            });
    return operationToken;
}

void DisplayConfigurationController::confirm(const std::string &token, const std::string &owner)
{
    const std::string operationToken = nextToken("confirm");
    if (!m_preview || m_preview->token != token || m_preview->owner != owner) {
        operationFinished(operationToken,
                               {false,
                                false,
                                {DisplayErrorCode::Cancelled,
                                 "The preview token is not owned by this client",
                                 {}},
                                std::nullopt});
        return;
    }
    if (m_operationActive) {
        operationFinished(operationToken,
                          {false,
                           false,
                           {DisplayErrorCode::Busy, "The display preview is being reverted", {}},
                           std::nullopt});
        return;
    }
    DisplayError error;
    if (!m_manager->hardware()
        || !m_preferences.save(*m_manager->hardware(), m_preview->requested, &error)) {
        finish(operationToken, {false, false, error, std::nullopt});
        return;
    }
    m_previewTimer.stop();
    m_persisted = m_preview->requested;
    m_persistedGeneration = m_manager->hardware()->topologyGeneration;
    m_preview.reset();
    previewChanged({}, 0);
    finish(operationToken, {true, false, {}, m_manager->applied()});
}

void DisplayConfigurationController::revert(const std::string &token, const std::string &owner)
{
    if (!m_preview || m_preview->token != token || m_preview->owner != owner) {
        operationFinished(nextToken("revert"),
                               {false,
                                false,
                                {DisplayErrorCode::Cancelled,
                                 "The preview token is not owned by this client",
                                 {}},
                                std::nullopt});
        return;
    }
    startRevert(DisplayErrorCode::Cancelled, "Display preview reverted");
}

void DisplayConfigurationController::startRevert(DisplayErrorCode reason, std::string message,
                                                 std::string failedOperation)
{
    if (!m_preview || m_operationActive)
        return;
    m_previewTimer.stop();
    const std::string operationToken =
            failedOperation.empty() ? nextToken("revert") : failedOperation;
    Preview preview = *m_preview;
    m_operationActive = true;
    const auto hardware = m_manager->hardware();
    if (!hardware || hardware->topologyGeneration != preview.rollbackApplied.topologyGeneration) {
        m_preview.reset();
        previewChanged({}, 0);
        finish(operationToken,
               {false,
                false,
                {DisplayErrorCode::RevertFailed,
                 "Display topology changed during preview",
                 {}},
                std::nullopt});
        return;
    }
    const uint64_t revision = m_manager->applied() ? m_manager->applied()->revision : 0;
    preview.rollbackRequest.base.appliedRevision = revision;
    m_configurator.apply(
            *hardware, revision, preview.rollbackRequest,
            [this, operationToken, preview, reason, failedOperation,
             message = std::move(message)](ConfigurationResult result) mutable {
                m_preview.reset();
                previewChanged({}, 0);
                if (!result.succeeded) {
                    result.error.code = DisplayErrorCode::RevertFailed;
                    finish(operationToken, std::move(result));
                    return;
                }
                AppliedConfiguration restored = preview.rollbackApplied;
                restored.revision = m_manager->applied() ? m_manager->applied()->revision + 1
                                                         : restored.revision + 1;
                DisplayError publishError;
                if (!m_manager->installApplied(restored, &publishError)) {
                    finish(operationToken, {false, false, publishError, std::nullopt});
                    return;
                }
                finish(operationToken,
                       {failedOperation.empty(), false, {reason, message, {}}, restored});
            });
}

std::string DisplayConfigurationController::setPower(const std::vector<DisplayId> &displays,
                                                 NativeDisplayDelegate::PowerState state)
{
    const std::string token = nextToken("power");
    if (m_operationActive || m_preview || m_manager->isPublishing() || m_topologyPending) {
        operationFinished(
                token,
                {false,
                 false,
                 {DisplayErrorCode::Busy, "A display transaction is active", {}},
                 std::nullopt});
        return token;
    }
    m_operationActive = true;
    m_delegate->setDisplayPower(displays, state, [this, token](ConfigurationResult result) mutable {
        finish(token, std::move(result));
    });
    return token;
}

void DisplayConfigurationController::ownerDisconnected(const std::string &owner)
{
    if (m_preview && m_preview->owner == owner)
        startRevert(DisplayErrorCode::Cancelled, "Display client disconnected");
}

void DisplayConfigurationController::hardwareInvalidated(uint64_t)
{
    ++m_hardwareEpoch;
    m_previewTimer.stop();
    m_pendingLinkConnector.reset();
    if (m_preview) {
        m_preview.reset();
        previewChanged({}, 0);
    }
}

void DisplayConfigurationController::linkStatusFailed(const std::string &connectorName)
{
    if (!m_manager->hardware() || !m_manager->applied())
        return;
    if (m_operationActive || m_recoveringLink) {
        m_pendingLinkConnector = connectorName;
        return;
    }
    const auto hardware = *m_manager->hardware();
    const auto &current = *m_manager->applied();
    if (current.logicalDisplays.empty())
        return;

    std::vector<DisplayId> affected;
    if (!connectorName.empty()) {
        for (const auto &physical : current.physicalDisplays) {
            if (physical.connectorName == connectorName)
                affected.push_back(physical.sessionId);
        }
        if (affected.empty()) {
            for (const auto &physical : hardware.displays) {
                if (physical.connectorName == connectorName) {
                    affected.push_back(physical.sessionId);
                    break;
                }
            }
        }
    }
    const bool hasLastGood =
            m_lastGood && m_lastGood->topologyGeneration == hardware.topologyGeneration;
    if (affected.empty()) {
        if (hasLastGood) {
            for (const auto &physical : current.physicalDisplays) {
                const DisplaySnapshot *good = nullptr;
                for (const auto &old : m_lastGood->applied.physicalDisplays) {
                    if (old.sessionId == physical.sessionId) {
                        good = &old;
                        break;
                    }
                }
                const bool same = physical.currentMode && good && good->currentMode
                        && *physical.currentMode == *good->currentMode;
                if (!same)
                    affected.push_back(physical.sessionId);
            }
        }
        if (affected.empty())
            return;
    }
    if (hasLastGood) {
        bool changed = false;
        for (const auto &id : affected) {
            const DisplayMode *currentMode = nullptr;
            const DisplayMode *goodMode = nullptr;
            for (const auto &physical : current.physicalDisplays)
                if (physical.sessionId == id && physical.currentMode)
                    currentMode = &*physical.currentMode;
            for (const auto &physical : m_lastGood->applied.physicalDisplays)
                if (physical.sessionId == id && physical.currentMode)
                    goodMode = &*physical.currentMode;
            if (currentMode && (!goodMode || !(*currentMode == *goodMode)))
                changed = true;
            else if (!currentMode && goodMode)
                changed = true;
        }
        if (!changed)
            return;
    } else if (m_linkRecoveredRevision == current.revision) {
        return;
    }

    std::string token;
    DisplayConfiguration requested;
    if (m_preview) {
        token = m_preview->operationToken;
        requested = m_preview->requested;
    } else {
        requested = makeRequest(hardware, current);
        requested.base = {hardware.compositorInstanceId, hardware.topologyGeneration,
                          current.revision};
        token = m_lastOperationToken;
    }
    recoverLinkFailure(std::move(token), requested, hardware, affected, connectorName);
}

void DisplayConfigurationController::recoverLinkFailure(
        std::string operationToken, const DisplayConfiguration &requested,
        const HardwareSnapshot &hardware, const std::vector<DisplayId> &affectedDisplays,
        const std::string &connectorName)
{
    std::vector<DisplayId> affected = affectedDisplays;
    if (m_preview) {
        if (operationToken.empty())
            operationToken = m_preview->operationToken;
        m_previewTimer.stop();
        m_preview.reset();
        previewChanged({}, 0);
    }
    if (operationToken.empty())
        operationToken = m_lastOperationToken;
    if (operationToken.empty())
        operationToken = nextToken("link-status");

    if (affected.empty() && !connectorName.empty()) {
        for (const auto &physical : hardware.displays) {
            if (physical.connectorName == connectorName) {
                affected.push_back(physical.sessionId);
                break;
            }
        }
    }
    if (affected.empty() && m_manager->applied()) {
        for (const auto &physical : m_manager->applied()->physicalDisplays) {
            if (physical.connectorName == connectorName) {
                affected.push_back(physical.sessionId);
                break;
            }
        }
    }
    if (affected.empty()) {
        for (const auto &request : requested.displays) {
            if (request.enabled) {
                affected.push_back(request.display);
                break;
            }
        }
    }

    const uint64_t currentRevision = m_manager->applied() ? m_manager->applied()->revision : 0;
    const uint64_t nextRevision = currentRevision + 1;
    const std::optional<DisplayMode> failedMode =
            affected.empty() ? std::nullopt
                             : modeForDisplay(requested, hardware, affected.front());

    const bool hasLastGood =
            m_lastGood && m_lastGood->topologyGeneration == hardware.topologyGeneration;
    std::optional<DisplayConfiguration> fallback;
    if (hasLastGood) {
        auto candidate = makeRequest(hardware, m_lastGood->applied);
        candidate.base = {hardware.compositorInstanceId, hardware.topologyGeneration,
                          currentRevision};
        bool differs = true;
        if (!affected.empty()) {
            for (const auto &id : affected) {
                const auto candidateMode = modeForDisplay(candidate, hardware, id);
                const auto requestedMode = modeForDisplay(requested, hardware, id);
                if (!candidateMode || !requestedMode || *candidateMode == *requestedMode)
                    differs = false;
            }
        }
        if (differs) {
            const auto checked = DisplayConfigurationValidator::validateExtended(
                    hardware, currentRevision, candidate);
            if (checked.succeeded)
                fallback = checked.normalized;
        }
    }
    if (!fallback) {
        DisplayConfiguration base = requested;
        if (hasLastGood) {
            base = makeRequest(hardware, m_lastGood->applied);
            base.base = {hardware.compositorInstanceId, hardware.topologyGeneration,
                         currentRevision};
        }
        const auto safe = safeConfiguration(hardware, currentRevision, base, affected);
        const auto checked = DisplayConfigurationValidator::validateExtended(
                hardware, currentRevision, safe);
        if (checked.succeeded)
            fallback = checked.normalized;
        else
            fallback = safe;
    }
    if (!fallback || fallback->displays.empty()) {
        finish(operationToken,
               {false,
                false,
                {DisplayErrorCode::UnsupportedMode,
                 linkFailureMessage(failedMode.value_or(DisplayMode{}), std::nullopt),
                 affected},
                std::nullopt});
        return;
    }

    const auto checkedFallback = DisplayConfigurationValidator::validateExtended(
            hardware, currentRevision, *fallback);
    if (!checkedFallback.succeeded) {
        finish(operationToken,
               {false,
                false,
                {DisplayErrorCode::UnsupportedMode,
                 linkFailureMessage(failedMode.value_or(DisplayMode{}), std::nullopt),
                 affected},
                std::nullopt});
        return;
    }
    const DisplayConfiguration fallbackRequest = checkedFallback.normalized;
    AppliedConfiguration restored = makeApplied(hardware, checkedFallback, nextRevision);
    const std::optional<DisplayMode> fallbackMode =
            affected.empty() ? std::nullopt
                             : modeForDisplay(fallbackRequest, hardware, affected.front());
    const std::string message =
            linkFailureMessage(failedMode.value_or(DisplayMode{}), fallbackMode);

    bool persistedFailed = false;
    if (m_persisted && m_persistedGeneration == hardware.topologyGeneration) {
        const auto savedMode = affected.empty()
                ? std::nullopt
                : modeForDisplay(*m_persisted, hardware, affected.front());
        persistedFailed = savedMode && failedMode && *savedMode == *failedMode;
    }

    m_recoveringLink = true;
    m_operationActive = true;
    m_configurator.apply(
            hardware, currentRevision, fallbackRequest,
            [this, alive = std::weak_ptr<bool>(m_alive), operationToken, message, affected,
             restored, fallbackRequest, hardware, persistedFailed](ConfigurationResult result) mutable {
                if (alive.expired())
                    return;
                m_recoveringLink = false;
                if (!result.succeeded) {
                    finish(operationToken,
                           {false,
                            false,
                            {DisplayErrorCode::RevertFailed,
                             message + " Reverting to the previous configuration failed.",
                             affected},
                            std::nullopt});
                    return;
                }
                AppliedConfiguration applied = restored;
                const uint64_t current =
                        m_manager->applied() ? m_manager->applied()->revision : 0;
                if (applied.revision <= current)
                    applied.revision = current + 1;
                DisplayError error;
                if (!m_manager->installApplied(applied, &error)) {
                    finish(operationToken, {false, false, error, std::nullopt});
                    return;
                }
                if (persistedFailed) {
                    m_preferences.save(hardware, fallbackRequest, nullptr);
                    m_persisted = fallbackRequest;
                    m_persistedGeneration = hardware.topologyGeneration;
                }
                m_lastGood = KnownGood {applied, fallbackRequest, hardware.topologyGeneration};
                m_linkRecoveredRevision = applied.revision;
                finish(operationToken,
                       {false,
                        false,
                        {DisplayErrorCode::UnsupportedMode, message, affected},
                        applied});
            });
}

std::optional<DisplayMode>
DisplayConfigurationController::modeForDisplay(const DisplayConfiguration &configuration,
                                               const HardwareSnapshot &hardware,
                                               const DisplayId &id)
{
    for (const auto &request : configuration.displays) {
        if (request.display == id && request.mode.isValid())
            return request.mode;
    }
    for (const auto &physical : hardware.displays) {
        if (physical.sessionId != id)
            continue;
        if (physical.currentMode)
            return *physical.currentMode;
        if (physical.nativeMode)
            return *physical.nativeMode;
        if (!physical.modes.empty())
            return physical.modes.front();
    }
    return std::nullopt;
}

std::string DisplayConfigurationController::formatMode(const DisplayMode &mode)
{
    const int whole = mode.refreshMilliHz / 1000;
    const int remainder = std::abs(mode.refreshMilliHz % 1000);
    std::string refresh;
    if (remainder == 0) {
        refresh = std::to_string(whole);
    } else {
        char buffer[24];
        std::snprintf(buffer, sizeof(buffer), "%d.%03d", whole, remainder);
        refresh = buffer;
        while (!refresh.empty() && refresh.back() == '0')
            refresh.pop_back();
        if (!refresh.empty() && refresh.back() == '.')
            refresh.pop_back();
    }
    return std::to_string(mode.pixelSize.width()) + "x"
            + std::to_string(mode.pixelSize.height()) + "@" + refresh + " Hz";
}

std::string DisplayConfigurationController::linkFailureMessage(
        const DisplayMode &failed, const std::optional<DisplayMode> &fallback)
{
    if (!failed.isValid()) {
        return "The requested display mode is not supported by this display connection (the "
               "hub/adapter cannot carry the link bandwidth). Reverted to the previous "
               "configuration.";
    }
    if (!fallback || !fallback->isValid()) {
        return std::format("{} is not supported by this display connection (the hub/adapter "
                           "cannot carry the link bandwidth). Reverted to the previous "
                           "configuration.",
                           formatMode(failed));
    }
    return std::format("{} is not supported by this display connection (the hub/adapter cannot "
                       "carry the link bandwidth). Reverted to {}.",
                       formatMode(failed), formatMode(*fallback));
}

DisplayConfiguration DisplayConfigurationController::safeConfiguration(
        const HardwareSnapshot &hardware, uint64_t revision,
        const DisplayConfiguration &requested, const std::vector<DisplayId> &affected)
{
    DisplayConfiguration result;
    result.base = {hardware.compositorInstanceId, hardware.topologyGeneration, revision};
    const auto containsMode = [](const DisplaySnapshot &display, const DisplayMode &mode) {
        return std::any_of(display.modes.begin(), display.modes.end(), [&](const auto &item) {
            return item.stableKey() == mode.stableKey();
        });
    };
    const auto preferredMode = [](const DisplaySnapshot &display) {
        if (display.nativeMode && display.nativeMode->isValid())
            return *display.nativeMode;
        for (const auto &mode : display.modes) {
            if (mode.preferred)
                return mode;
        }
        if (display.currentMode && display.currentMode->isValid())
            return *display.currentMode;
        return display.modes.empty() ? DisplayMode {} : display.modes.front();
    };
    for (const auto &request : requested.displays) {
        const DisplaySnapshot *physical = nullptr;
        for (const auto &candidate : hardware.displays) {
            if (candidate.sessionId == request.display) {
                physical = &candidate;
                break;
            }
        }
        if (!physical)
            continue;
        DisplayRequest next = request;
        if (next.enabled) {
            const bool failed =
                    std::find(affected.begin(), affected.end(), next.display) != affected.end();
            if (failed) {
                const DisplayMode failedMode =
                        next.mode.isValid() ? next.mode : preferredMode(*physical);
                std::optional<DisplayMode> best;
                for (const auto &candidate : physical->modes) {
                    if (candidate.pixelClockKHz <= 0
                        || candidate.pixelClockKHz >= failedMode.pixelClockKHz)
                        continue;
                    if (!best
                        || candidate.pixelSize.area() > best->pixelSize.area()
                        || (candidate.pixelSize.area() == best->pixelSize.area()
                            && candidate.refreshMilliHz > best->refreshMilliHz)) {
                        best = candidate;
                    }
                }
                if (best) {
                    next.mode = *best;
                } else {
                    const DisplayMode preferred = preferredMode(*physical);
                    next.mode = preferred.pixelClockKHz > 0 && failedMode.pixelClockKHz > 0
                                    && preferred.pixelClockKHz >= failedMode.pixelClockKHz
                            ? failedMode
                            : preferred;
                }
            } else if (!next.mode.isValid() || !containsMode(*physical, next.mode)) {
                next.mode = preferredMode(*physical);
            }
        } else if (!next.mode.isValid()) {
            next.mode = preferredMode(*physical);
        }
        result.displays.push_back(std::move(next));
    }
    if (result.displays.empty()) {
        for (const auto &physical : hardware.displays) {
            if (physical.modes.empty())
                continue;
            result.displays.push_back({physical.sessionId, true, preferredMode(physical),
                                       recommendedScale(physical), DisplayRotation::Normal});
        }
    }
    const auto enabled = [&](const DisplayId &id) {
        for (const auto &request : result.displays)
            if (request.display == id && request.enabled)
                return true;
        return false;
    };
    bool anyEnabled = false;
    for (const auto &request : result.displays)
        anyEnabled |= request.enabled;
    if (!anyEnabled && !result.displays.empty())
        result.displays.front().enabled = true;
    if (!enabled(result.primary)) {
        for (const auto &request : result.displays) {
            if (request.enabled) {
                result.primary = request.display;
                break;
            }
        }
    }
    result.placements.clear();
    result.mirrorGroups.clear();
    DisplayId parent = result.primary;
    for (const auto &request : result.displays) {
        if (!request.enabled || request.display == result.primary)
            continue;
        result.placements.push_back({request.display, parent, LayoutEdge::Right, 0});
        parent = request.display;
    }
    const auto checked =
            DisplayConfigurationValidator::validateExtended(hardware, revision, result);
    if (checked.succeeded)
        return checked.normalized;
    DisplayConfiguration single = result;
    single.placements.clear();
    single.mirrorGroups.clear();
    DisplayId keep = result.primary;
    for (const auto &request : result.displays) {
        if (request.enabled) {
            keep = request.display;
            break;
        }
    }
    single.primary = keep;
    for (auto &request : single.displays)
        request.enabled = request.display == keep;
    const auto checkedSingle =
            DisplayConfigurationValidator::validateExtended(hardware, revision, single);
    return checkedSingle.succeeded ? checkedSingle.normalized : single;
}

std::string DisplayConfigurationController::previewToken() const
{
    return m_preview ? m_preview->token : std::string();
}

AppliedConfiguration
DisplayConfigurationController::makeApplied(const HardwareSnapshot &hardware,
                                            const DisplayConfigurationValidator::Result &validated,
                                            uint64_t revision)
{
    AppliedConfiguration applied;
    applied.compositorInstanceId = hardware.compositorInstanceId;
    applied.topologyGeneration = hardware.topologyGeneration;
    applied.revision = revision;
    applied.physicalDisplays = hardware.displays;
    for (auto &physical : applied.physicalDisplays) {
        for (const auto &request : validated.normalized.displays) {
            if (request.display == physical.sessionId)
                physical.currentMode = request.enabled ? std::optional(request.mode) : std::nullopt;
        }
    }
    applied.placements = validated.normalized.placements;
    for (const auto &request : validated.normalized.displays) {
        if (!request.enabled)
            continue;
        bool destinationOnly = false;
        std::vector<DisplayId> destinations {request.display};
        for (const auto &group : validated.normalized.mirrorGroups) {
            if (group.front() == request.display)
                destinations = group;
            else if (std::find(group.begin() + 1, group.end(), request.display) != group.end())
                destinationOnly = true;
        }
        if (destinationOnly)
            continue;
        const auto found = validated.logicalBounds.find(request.display);
        const base::Rect bounds =
                found == validated.logicalBounds.end() ? base::Rect() : found->second;
        const auto *physical = snapshotForId(hardware, request.display);
        applied.logicalDisplays.push_back(
                {request.display, destinations,
                 physical ? physical->connectorName : request.display.value(), bounds, bounds,
                 request.scale, request.rotation, request.display == validated.normalized.primary});
    }
    return applied;
}

DisplayConfiguration
DisplayConfigurationController::makeRequest(const HardwareSnapshot &hardware,
                                            const AppliedConfiguration &applied)
{
    DisplayConfiguration result;
    result.base = {hardware.compositorInstanceId, hardware.topologyGeneration, applied.revision};
    for (const auto &physical : applied.physicalDisplays) {
        const LogicalDisplay *logical = nullptr;
        for (const auto &candidate : applied.logicalDisplays) {
            if (candidate.hasDestination(physical.sessionId)) {
                logical = &candidate;
                break;
            }
        }
        const auto mode = physical.currentMode ? physical.currentMode : physical.nativeMode;
        if (!mode)
            continue;
        result.displays.push_back({physical.sessionId, logical != nullptr, *mode,
                                   logical ? logical->scale : compositor::OutputScale(),
                                   logical ? logical->rotation : DisplayRotation::Normal});
        if (logical && logical->primary)
            result.primary = logical->destinations.front();
    }
    result.placements = applied.placements;
    for (const auto &logical : applied.logicalDisplays) {
        if (logical.destinations.size() > 1)
            result.mirrorGroups.push_back(logical.destinations);
    }
    return result;
}

} // namespace viginity::display
