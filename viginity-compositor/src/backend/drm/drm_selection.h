// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VIGINITY_BACKEND_DRM_DRM_SELECTION_H_
#define VIGINITY_BACKEND_DRM_DRM_SELECTION_H_

#include <xf86drmMode.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace viginity::backend {

struct ConnectorInfo {
    uint32_t id = 0;
    uint32_t type = 0;
    uint32_t typeId = 0;
    uint32_t connection = 0;
    int modeCount = 0;
    // A head-mounted display, which a VR runtime leases instead.
    bool nonDesktop = false;
};

bool isDesktopOutput(const ConnectorInfo& connector);

std::optional<int> selectConnector(const std::vector<ConnectorInfo>& connectors);

// Preferred mode, else the largest progressive one by pixel area (highest
// refresh breaks ties), else the largest interlaced one, else nothing.
std::optional<drmModeModeInfo> selectMode(const drmModeModeInfo* modes, int count);

// Modes differing only in sync positions count as one; a preferred duplicate
// replaces the one kept.
std::vector<drmModeModeInfo> distinctModes(const drmModeModeInfo* modes, int count);

// `crtcIds` is in drmModeRes order; the connector's current CRTC wins when
// free, avoiding a modeset. 0 when none is available.
uint32_t selectCrtc(uint32_t possibleCrtcs,
                    const std::vector<uint32_t>& crtcIds,
                    uint32_t usedCrtcMask,
                    uint32_t currentCrtcId = 0);

// What a card that can render has plugged into it.
enum class ConnectedDisplay {
    None,
    External,
    Internal,
};

ConnectedDisplay connectedDisplay(const std::vector<ConnectorInfo>& connectors);

struct DrmDeviceCandidate {
    std::string path;
    std::string driver;
    // /sys/.../device/boot_vga.
    bool bootVga = false;
    ConnectedDisplay display = ConnectedDisplay::None;
};

// The card with the built-in panel first, then one with any display, then the
// boot display, then the preferred drivers, then enumeration order.
std::vector<std::string> orderDisplayDevices(const std::vector<DrmDeviceCandidate>& candidates);

// The first card in that order. One that its display alone puts ahead must pass
// `canRender`, since a card can light a display without a working GL driver.
std::optional<std::string>
selectDisplayDevice(const std::vector<DrmDeviceCandidate>& candidates,
                    const std::function<bool(const std::string&)>& canRender);

double refreshRate(const drmModeModeInfo& mode);

std::string connectorName(uint32_t type, uint32_t typeId);

// What a connector currently offers the desktop. A udev change event whose
// connectors all have the same topology as before did not change what the
// compositor can drive.
struct ConnectorTopology {
    uint32_t id = 0;
    uint32_t connection = 0;
    bool nonDesktop = false;
    uint32_t widthMm = 0;
    uint32_t heightMm = 0;
    uint32_t subpixel = 0;
    std::string edid;
    std::vector<drmModeModeInfo> modes;
};

// A stable, order-independent serialization of every connector's state, modes
// and EDID. Equal signatures mean no connector changed.
std::string connectorTopologySignature(std::vector<ConnectorTopology> connectors);

} // namespace viginity::backend

#endif // VIGINITY_BACKEND_DRM_DRM_SELECTION_H_
