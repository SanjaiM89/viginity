// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#pragma once

#include "core/common.h"

#include "base/dbus.h"
#include "base/signal.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace fm::diskformat {

// One file system the format dialog offers, as UDisks writes its type.
struct FileSystem
{
    std::string type;
    std::string name;
};

// The file systems offered, in dialog order.
std::vector<FileSystem> fileSystems();
// The display name of a type, or the type itself.
std::string fileSystemName(const std::string& type);

// One allocation unit size choice; 0 is the file system's default.
struct Allocation
{
    uint64_t bytes = 0;
    std::string name;
};

// "Default allocation size" first, then the sizes the file system accepts
// on a device of `deviceSize` bytes, in the language of now.
std::vector<Allocation> allocationsFor(const std::string& type, uint64_t deviceSize);
// A type the device is large enough for, preferring the file system it has.
std::string defaultType(uint64_t deviceSize, const std::string& currentType);
// Whether the file system can be offered for a device of this size at all.
bool typeUsable(const std::string& type, uint64_t deviceSize);

// The label as it should be stored: trimmed, and upper case for FAT.
std::string normalizedLabel(const std::string& type, std::string label);
// Why the label cannot be used on `type`, or empty when it can. An empty
// label is allowed everywhere.
std::string labelError(const std::string& type, const std::string& label);

// Extra mkfs arguments for an allocation size; empty for the default, save
// that FAT32 is always asked for explicitly.
std::vector<std::string> mkfsArgs(const std::string& type, uint64_t allocationBytes);

// What the format dialog asks for.
struct Request
{
    // The block device's UDisks2 object path.
    std::string blockPath;
    // The volume's name, for messages about it.
    std::string name;
    std::string type;
    std::string label;
    uint64_t allocationBytes = 0;
    // Unchecked in the dialog: the device is zeroed before formatting.
    bool quickFormat = true;
};

// The UDisks2 options for a request.
base::dbus::VariantMap formatOptions(const Request& request);

// What UDisks2 reports about the block device.
struct BlockInfo
{
    std::string device;
    uint64_t size = 0;
    std::string idUsage;
    std::string idType;
    std::string label;
    bool hintSystem = false;
    bool readOnly = false;
    // The LUKS container behind an unlocked volume; "/" for none.
    std::string cryptoBackingDevice = "/";
    std::vector<std::string> mountPoints;

    // Why this device cannot be formatted here, or empty when it can.
    std::string blockedReason(const std::string& name) const;
};

// Formatting through UDisks2 on the system bus: the questions the dialog
// needs, the format itself with its job's progress and cancellation, and
// the mount afterwards so the volume is ready to use, as Windows leaves it.
class Formatter
{
public:
    explicit Formatter(base::dbus::Connection* bus = base::dbus::Connection::system());
    ~Formatter();

    Formatter(const Formatter&) = delete;
    Formatter& operator=(const Formatter&) = delete;

    void queryBlock(const std::string& blockPath, std::function<void(std::optional<BlockInfo>)> done);
    // The offered types UDisks2 says it can format here, including a
    // FAT32-sized device. File systems without their mkfs program are left
    // out.
    void querySupported(uint64_t deviceSize, std::function<void(std::vector<std::string>)> done);

    using Progress = std::function<void(double fraction, bool valid, const std::string& phase, bool cancelable)>;
    using Finished = std::function<void(bool ok, const std::string& message, const std::string& mountPoint)>;
    void format(const Request& request, Progress progress, Finished done);
    // Cancels the running format's job, when UDisks2 made one that can be.
    void cancel();

private:
    void unmount(const Request& request);
    void doFormat(const Request& request);
    void watchJobs(const std::string& blockPath);
    void jobChanged(const base::dbus::VariantMap& changed, const std::vector<std::string>& invalidated);
    void readJob(const std::string& path);
    void reportProgress();
    void finish(bool ok, const std::string& message);
    void finish(bool ok, const std::string& message, const std::string& mountPoint);
    void mount(const std::string& blockPath, const std::string& message);

    base::dbus::Connection* m_bus = nullptr;
    std::map<int, base::dbus::PendingCall> m_calls;
    int m_nextCall = 1;
    base::dbus::Match m_jobs;
    base::dbus::Match m_jobsGone;
    std::unique_ptr<base::dbus::Proxy> m_job;
    base::dbus::Match m_jobChanged;
    std::string m_jobPath;
    std::string m_blockPath;
    Progress m_progress;
    Finished m_finished;
    bool m_running = false;
    bool m_cancelRequested = false;
    double m_fraction = 0;
    bool m_fractionValid = false;
    bool m_cancelable = false;
    std::string m_phase;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace fm::diskformat
