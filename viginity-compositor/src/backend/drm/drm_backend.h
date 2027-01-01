// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VIGINITY_BACKEND_DRM_DRM_BACKEND_H_
#define VIGINITY_BACKEND_DRM_DRM_BACKEND_H_

#include "backend/drm/drm_output.h"
#include "base/signal.h"
#include "base/timer.h"

#include <cstdint>
#include <deque>
#include <memory>
#include <set>
#include <string>
#include <vector>

struct gbm_device;

namespace viginity::render {
class EglRenderer;
}

namespace viginity::backend {

class DrmDevice;
class DrmDeviceApi;
class DrmOutput;
class DrmHotplugMonitor;
class Session;

class DrmBackend
{
public:
    explicit DrmBackend(Session *session);
    ~DrmBackend();

    DrmBackend(const DrmBackend &) = delete;
    DrmBackend &operator=(const DrmBackend &) = delete;

    // An empty `devicePath` picks the card selectDisplayDevice() prefers.
    bool open(const std::string &devicePath = {});

    bool createOutputs();
    bool tryNextConfigurationResources();
    bool reprobe();
    void retainFlipEvent(std::unique_ptr<DrmOutput::FlipEvent> event);

    bool initRenderer();
    bool refreshDevices();
    std::vector<DrmOutput *> allOutputs(bool retiring = false) const;

    bool hasMonotonicPresentationClock() const { return m_monotonicPresentationClock; }

    int fd() const { return m_fd; }

    const std::string &devicePath() const { return m_devicePath; }

    std::string deviceKey() const;

    const std::string &driverName() const { return m_driverName; }

    uint64_t topologyEpoch() const { return m_topologyEpoch; }

    // Whether this device's connectors, or any device it drives, changed since
    // the last snapshot. Updates the cached signatures.
    bool refreshTopologySnapshot();

    gbm_device *gbmDevice() const { return m_renderBackend ? m_renderBackend->gbmDevice() : m_gbm; }

    bool usesForeignRenderer() const { return m_renderBackend != nullptr; }

    uint32_t format() const { return m_format; }

    Session *session() const { return m_session; }

    render::EglRenderer *renderer() const
    {
        return m_renderBackend ? m_renderBackend->renderer() : m_renderer.get();
    }

    // Valid between open() and destruction.
    DrmDeviceApi *device() const;

    DrmOutput *primaryOutput() const
    {
        const auto outputs = allOutputs();
        return outputs.empty() ? nullptr : outputs.front();
    }

    const std::vector<std::unique_ptr<DrmOutput>> &outputs() const { return m_outputs; }

    const std::vector<std::unique_ptr<DrmOutput>> &retiringOutputs() const
    {
        return m_retiringOutputs;
    }

    base::Signal<> outputsInvalidated;
    void invalidateOutputsLater();
    // A connector's "link-status" property turned BAD: the kernel failed link
    // training for the mode just committed and reported it through a hotplug.
    // Emitted with the connector name, such as "DP-1".
    base::Signal<const std::string &> linkStatusFailed;

private:
    std::string connectorSignature() const;
    std::string primaryDeviceList() const;
    void invalidateOutputs();
    // Reads every connector's link-status property and reports BAD ones.
    void checkLinkStatus();
    void reportLinkStatusFailed(const std::string &connector);
    // An output stopped completing flips without a hotplug event: exclude
    // its connector from reprobes until it answers again.
    void onSignalLost(uint32_t connectorId);
    void retrySignalLost();
    // A connector answered connected with no modes yet (EDID unreadable while
    // the link is retrained): retry until it offers modes again.
    void retryAwaitingConnectors();
    void stopWatching();
    void onDrmEvent();
    void readFlips();
    void dispatchFlips();
    bool waitForFlip();
    void onSessionActiveChanged(bool active);
    void closeDevice();
    void retireDevice();

    static void pageFlipHandler(int fd, unsigned int sequence, unsigned int tvSec,
                                unsigned int tvUsec, unsigned int crtcId, void *userData);

    Session *m_session = nullptr;
    DrmBackend *m_renderBackend = nullptr;
    bool m_autoDevices = false;
    int m_routeAlternative = 0;
    bool m_linearAttempt = false;
    std::vector<std::unique_ptr<DrmBackend>> m_devices;
    std::vector<std::unique_ptr<DrmBackend>> m_retiredDevices;

    bool m_monotonicPresentationClock = false;
    int m_fd = -1;
    bool m_atomic = false;
    int m_deviceId = -1;
    std::string m_devicePath;
    std::string m_driverName;
    std::string m_connectorSignature;
    std::string m_deviceList;

    std::unique_ptr<DrmDevice> m_device;
    gbm_device *m_gbm = nullptr;
    uint32_t m_format = 0;

    int m_watch = 0;
    base::Subscription m_sessionActive;
    base::Subscription m_forwardInvalidation;
    std::vector<base::Subscription> m_hotplugSubscriptions;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
    std::unique_ptr<render::EglRenderer> m_renderer;
    std::vector<std::unique_ptr<DrmOutput>> m_outputs;
    std::vector<std::unique_ptr<DrmOutput>> m_retiringOutputs;
    std::unique_ptr<DrmHotplugMonitor> m_hotplugMonitor;
    uint64_t m_topologyEpoch = 0;
    // Connectors declared signal-less (powered off or link lost while the
    // kernel still calls them connected), excluded from output creation
    // until a probe finds them answering again.
    std::set<uint32_t> m_signalLost;
    std::set<uint32_t> m_awaitingConnectors;
    std::set<uint32_t> m_reportedBadLinkStatus;
    std::vector<base::Subscription> m_outputSubscriptions;
    base::Timer m_signalRetry {core::mainLoop()};
    base::Timer m_connectorRetry {core::mainLoop()};
    std::vector<std::unique_ptr<DrmOutput::FlipEvent>> m_retiredEvents;
    struct Flip {
        DrmOutput::FlipEvent *event = nullptr;
        uint32_t seconds = 0;
        uint32_t microseconds = 0;
        uint32_t sequence = 0;
    };
    // Read from the kernel but not yet passed to their outputs.
    std::deque<Flip> m_flips;
};

} // namespace viginity::backend

#endif // VIGINITY_BACKEND_DRM_DRM_BACKEND_H_
