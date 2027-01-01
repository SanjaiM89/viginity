// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "core/diskformat.h"
#include "core/fileitem.h"

#include "base/event_loop.h"
#include "base/i18n.h"
#include "base/strings.h"

#include <algorithm>
#include <cctype>
#include <unistd.h>

namespace fm::diskformat {

using base::dbus::ObjectPath;
using base::dbus::Variant;
using base::dbus::VariantMap;
using viginity::i18n::format;
using viginity::i18n::tr;

namespace {

constexpr const char* kService = "org.freedesktop.UDisks2";
constexpr const char* kManagerPath = "/org/freedesktop/UDisks2";
constexpr const char* kBlockInterface = "org.freedesktop.UDisks2.Block";
constexpr const char* kFilesystemInterface = "org.freedesktop.UDisks2.Filesystem";
constexpr const char* kManagerInterface = "org.freedesktop.UDisks2.Manager";
constexpr const char* kJobInterface = "org.freedesktop.UDisks2.Job";
// Formatting can zero a whole drive; respect a shutdown deadline that is
// far beyond any disk, so the call is never cut short at 25 seconds.
constexpr std::chrono::seconds kFormatTimeout(86400);

// FAT32 needs at least 65525 clusters; give it a little room.
constexpr uint64_t kFat32Minimum = 64ull * 1024 * 1024;

struct Definition
{
    const char* type;
    const char* name;
    // Largest allocation unit the file system takes, and the smallest.
    uint64_t largestAllocation;
    uint64_t smallestAllocation;
    // The label's length limit, in characters for the unicode file systems
    // and in bytes for the rest.
    size_t labelLimit;
    bool unicodeLabel;
};

constexpr Definition kDefinitions[] = {
    {"vfat", "FAT32", 64ull * 1024, 512, 11, false},
    {"exfat", "exFAT", 2ull * 1024 * 1024, 512, 15, true},
    {"ntfs", "NTFS", 64ull * 1024, 512, 32, true},
    {"ext4", "ext4", 4096, 1024, 16, false},
    {"xfs", "XFS", 4096, 512, 12, false},
    {"btrfs", "Btrfs", 0, 0, 255, false},
};

const Definition* definition(const std::string& type)
{
    for (const Definition& entry : kDefinitions) {
        if (type == entry.type)
            return &entry;
    }
    return nullptr;
}

void addAllocation(std::vector<Allocation>& list, uint64_t bytes)
{
    list.push_back({bytes, formatSize(bytes)});
}

size_t characterCount(const std::string& text)
{
    size_t count = 0;
    for (const unsigned char byte : text) {
        if ((byte & 0xc0) != 0x80)
            ++count;
    }
    return count;
}

std::string bytesText(const std::vector<uint8_t>& bytes)
{
    std::string text(bytes.begin(), bytes.end());
    while (!text.empty() && text.back() == '\0')
        text.pop_back();
    return text;
}

std::string textProperty(const VariantMap& properties, const char* name)
{
    const auto found = properties.find(name);
    return found != properties.end() ? found->second.value<std::string>() : std::string();
}

bool boolProperty(const VariantMap& properties, const char* name)
{
    const auto found = properties.find(name);
    return found != properties.end() && found->second.value<bool>();
}

bool mentions(const std::string& text, const std::string& needle)
{
    std::string haystack = text;
    std::transform(haystack.begin(), haystack.end(), haystack.begin(),
                   [](unsigned char c) { return char(std::tolower(c)); });
    return haystack.find(needle) != std::string::npos;
}

// Windows' wording for a volume with files open on it, instead of the raw
// "Device or resource busy" from deep inside the wipe.
std::string inUseMessage(const std::string& name)
{
    if (name.empty())
        return tr("The volume is in use. Close any files or windows open there, then try again.");
    return format(tr("“{name}” is in use. Close any files or windows open there, then try again."),
                  {{"name", name}});
}

} // namespace

std::vector<FileSystem> fileSystems()
{
    std::vector<FileSystem> systems;
    for (const Definition& entry : kDefinitions)
        systems.push_back({entry.type, tr(entry.name)});
    return systems;
}

std::string fileSystemName(const std::string& type)
{
    return definition(type) ? tr(definition(type)->name) : type;
}

std::vector<Allocation> allocationsFor(const std::string& type, uint64_t deviceSize)
{
    std::vector<Allocation> list;
    list.push_back({0, tr("Default allocation size")});
    const Definition* entry = definition(type);
    if (!entry || entry->largestAllocation == 0)
        return list;
    for (uint64_t size = entry->smallestAllocation; size <= entry->largestAllocation;
         size = size == 512 ? 1024 : size * 2) {
        // A unit bigger than a sixteenth of the device wastes more than it
        // saves; Windows greys those out too.
        if (deviceSize > 0 && size > 512 && size > deviceSize / 16)
            continue;
        if (deviceSize > 0 && size >= deviceSize)
            continue;
        addAllocation(list, size);
    }
    return list;
}

bool typeUsable(const std::string& type, uint64_t deviceSize)
{
    if (type == "vfat")
        return deviceSize == 0 || deviceSize >= kFat32Minimum;
    return definition(type) != nullptr;
}

std::string defaultType(uint64_t deviceSize, const std::string& currentType)
{
    if (definition(currentType) && typeUsable(currentType, deviceSize))
        return currentType;
    // exFAT is the Windows default for a drive without a usable history.
    if (typeUsable("exfat", deviceSize))
        return "exfat";
    return "ext4";
}

std::string normalizedLabel(const std::string& type, std::string label)
{
    label = base::strings::trimmed(label);
    if (type == "vfat") {
        for (char& character : label)
            character = char(std::toupper(static_cast<unsigned char>(character)));
    }
    return label;
}

std::string labelError(const std::string& type, const std::string& label)
{
    const Definition* entry = definition(type);
    const std::string text = normalizedLabel(type, label);
    if (text.empty() || !entry)
        return {};
    const size_t length = entry->unicodeLabel ? characterCount(text) : text.size();
    if (length > entry->labelLimit) {
        return format(tr("The volume label is too long for {fileSystem} (maximum {limit} characters)."),
                      {{"fileSystem", fileSystemName(type)}, {"limit", std::to_string(entry->labelLimit)}});
    }
    const std::string forbidden = "\\/:*?\"<>|";
    for (const char character : text) {
        if (static_cast<unsigned char>(character) < 0x20 || forbidden.find(character) != std::string::npos) {
            return tr("The volume label contains a character that cannot be used: \\ / : * ? \" < > |");
        }
    }
    return {};
}

std::vector<std::string> mkfsArgs(const std::string& type, uint64_t allocationBytes)
{
    if (type == "vfat") {
        // The dialog says FAT32; let mkfs choose the FAT size by the device
        // and a small stick would come back FAT16.
        std::vector<std::string> args {"-F", "32"};
        if (allocationBytes > 0)
            args.insert(args.end(), {"-s", std::to_string(allocationBytes / 512)});
        return args;
    }
    if (allocationBytes == 0)
        return {};
    // mkfs.exfat's -s is the sector size; the cluster size is -c.
    if (type == "exfat")
        return {"-c", std::to_string(allocationBytes)};
    if (type == "ntfs")
        return {"-c", std::to_string(allocationBytes)};
    if (type == "ext4")
        return {"-b", std::to_string(allocationBytes)};
    if (type == "xfs")
        return {"-b", "size=" + std::to_string(allocationBytes)};
    return {};
}

VariantMap formatOptions(const Request& request)
{
    VariantMap options;
    const std::string label = normalizedLabel(request.type, request.label);
    if (!label.empty())
        options["label"] = Variant(label);
    if (!request.quickFormat)
        options["erase"] = Variant(std::string("zero"));
    if (const std::vector<std::string> args = mkfsArgs(request.type, request.allocationBytes); !args.empty())
        options["mkfs-args"] = Variant(args);
    // The root of a file system that has owners is the caller's.
    options["take-ownership"] = Variant(true);
    options["update-partition-type"] = Variant(true);
    options["tear-down"] = Variant(true);
    return options;
}

std::string BlockInfo::blockedReason(const std::string& name) const
{
    const auto quoted = [&name] { return format(tr("“{name}”"), {{"name", name}}); };
    if (readOnly)
        return format(tr("{name} is read-only and cannot be formatted."), {{"name", quoted()}});
    if (cryptoBackingDevice != "/" || idType == "crypto_LUKS") {
        return format(tr("{name} is an encrypted volume. Formatting it here would destroy the encryption "
                         "without protecting the data underneath, so it is not offered."),
                      {{"name", quoted()}});
    }
    const bool systemMount = hintSystem && std::any_of(mountPoints.begin(), mountPoints.end(), [](const std::string& point) {
        return point == "/" || point.starts_with("/boot");
    });
    if (systemMount || (hintSystem && mountPoints.empty() && idUsage != "filesystem")) {
        return format(tr("{name} belongs to the running system and cannot be formatted."),
                      {{"name", quoted()}});
    }
    if (!idUsage.empty() && idUsage != "filesystem") {
        return format(tr("{name} does not hold a filesystem and cannot be formatted here."),
                      {{"name", quoted()}});
    }
    return {};
}

Formatter::Formatter(base::dbus::Connection* bus)
    : m_bus(bus)
{
}

Formatter::~Formatter()
{
    *m_alive = false;
}

void Formatter::queryBlock(const std::string& blockPath, std::function<void(std::optional<BlockInfo>)> done)
{
    if (!m_bus) {
        done(std::nullopt);
        return;
    }
    BlockInfo info;
    auto alive = m_alive;
    base::dbus::Proxy block(m_bus, kService, blockPath, kBlockInterface);
    const int id = m_nextCall++;
    m_calls[id] = block.getAllAsync([this, alive, done, info, blockPath](const base::dbus::Reply& reply) mutable {
        const auto properties = reply.value<VariantMap>();
        if (!properties || !*alive)
            return;
        if (const auto found = properties->find("Device"); found != properties->end())
            info.device = bytesText(found->second.value<std::vector<uint8_t>>());
        if (const auto found = properties->find("Size"); found != properties->end())
            info.size = found->second.value<uint64_t>();
        info.idUsage = textProperty(*properties, "IdUsage");
        info.idType = textProperty(*properties, "IdType");
        info.label = textProperty(*properties, "IdLabel");
        info.hintSystem = boolProperty(*properties, "HintSystem");
        info.readOnly = boolProperty(*properties, "ReadOnly");
        if (const auto found = properties->find("CryptoBackingDevice"); found != properties->end()) {
            if (const auto path = found->second.get<ObjectPath>())
                info.cryptoBackingDevice = path->path;
        }
        base::dbus::Proxy filesystem(m_bus, kService, blockPath, kFilesystemInterface);
        const int fsId = m_nextCall++;
        m_calls[fsId] = filesystem.getAllAsync([this, alive, done, info](const base::dbus::Reply& fsReply) mutable {
            if (!*alive)
                return;
            if (const auto properties = fsReply.value<VariantMap>()) {
                if (const auto found = properties->find("MountPoints"); found != properties->end()) {
                    if (const auto points = found->second.get<std::vector<std::vector<uint8_t>>>()) {
                        for (const std::vector<uint8_t>& point : *points)
                            info.mountPoints.push_back(bytesText(point));
                    }
                }
            }
            done(info);
        });
    });
}

void Formatter::querySupported(uint64_t deviceSize, std::function<void(std::vector<std::string>)> done)
{
    std::vector<std::string> wanted;
    for (const FileSystem& system : fileSystems()) {
        if (typeUsable(system.type, deviceSize))
            wanted.push_back(system.type);
    }
    if (!m_bus || wanted.empty()) {
        done({});
        return;
    }
    auto alive = m_alive;
    auto remaining = std::make_shared<size_t>(wanted.size());
    auto available = std::make_shared<std::vector<std::string>>();
    base::dbus::Proxy manager(m_bus, kService, std::string(kManagerPath) + "/Manager", kManagerInterface);
    for (const std::string& type : wanted) {
        const int id = m_nextCall++;
        m_calls[id] = manager.callAsync(
                "CanFormat",
                [this, alive, remaining, available, done, type](const base::dbus::Reply& reply) {
                    if (!*alive)
                        return;
                    bool usable = false;
                    if (!reply.isError()) {
                        const auto arguments = reply.arguments();
                        if (arguments.size() >= 2) {
                            std::string reason;
                            reply.read(usable, reason);
                        } else if (arguments.size() == 1) {
                            if (const auto parsed = arguments.front().get<std::tuple<bool, std::string>>())
                                usable = std::get<0>(*parsed);
                        }
                    }
                    if (usable)
                        available->push_back(type);
                    if (--*remaining == 0) {
                        std::vector<std::string> ordered;
                        for (const FileSystem& system : fileSystems()) {
                            if (std::find(available->begin(), available->end(), system.type) != available->end())
                                ordered.push_back(system.type);
                        }
                        done(std::move(ordered));
                    }
                },
                type);
    }
}

void Formatter::watchJobs(const std::string& blockPath)
{
    if (!m_bus)
        return;
    auto alive = m_alive;
    m_jobs = m_bus->subscribe({.sender = kService,
                               .path = kManagerPath,
                               .interface = "org.freedesktop.DBus.ObjectManager",
                               .member = "InterfacesAdded"},
                              [this, alive, blockPath](const base::dbus::Message& message) {
                                  if (!*alive)
                                      return;
                                  ObjectPath path;
                                  std::map<std::string, VariantMap> interfaces;
                                  if (!message.read(path, interfaces))
                                      return;
                                  const auto job = interfaces.find(kJobInterface);
                                  if (job == interfaces.end())
                                      return;
                                  const auto objects = job->second.find("Objects");
                                  if (objects == job->second.end())
                                      return;
                                  const auto list = objects->second.get<std::vector<ObjectPath>>();
                                  if (!list || std::none_of(list->begin(), list->end(), [&blockPath](const ObjectPath& object) {
                                          return object.path == blockPath;
                                      }))
                                      return;
                                  readJob(path.path);
                              });
    m_jobsGone = m_bus->subscribe({.sender = kService,
                                   .path = kManagerPath,
                                   .interface = "org.freedesktop.DBus.ObjectManager",
                                   .member = "InterfacesRemoved"},
                                  [this, alive](const base::dbus::Message& message) {
                                      if (!*alive || m_jobPath.empty())
                                          return;
                                      ObjectPath path;
                                      std::vector<std::string> interfaces;
                                      if (message.read(path, interfaces) && path.path == m_jobPath) {
                                          m_job.reset();
                                          m_jobChanged.reset();
                                          m_jobPath.clear();
                                          m_fractionValid = false;
                                          m_cancelable = false;
                                          reportProgress();
                                      }
                                  });
}

void Formatter::readJob(const std::string& path)
{
    m_jobPath = path;
    m_job = std::make_unique<base::dbus::Proxy>(m_bus, kService, path, kJobInterface);
    auto alive = m_alive;
    m_jobChanged = m_job->onPropertiesChanged(
            [this, alive](const VariantMap& changed, const std::vector<std::string>&) { jobChanged(changed, {}); });
    // Read the job as it stands; PropertiesChanged takes it from there.
    const int id = m_nextCall++;
    m_calls[id] = m_job->getAllAsync([this, alive](const base::dbus::Reply& reply) {
        if (!*alive)
            return;
        if (const auto properties = reply.value<VariantMap>())
            jobChanged(*properties, {});
    });
}

void Formatter::jobChanged(const VariantMap& changed, const std::vector<std::string>&)
{
    const std::string operation = textProperty(changed, "Operation");
    if (!operation.empty())
        m_phase = operation == "format-erase" ? tr("Erasing…") : tr("Creating the file system…");
    if (const auto found = changed.find("Progress"); found != changed.end())
        m_fraction = found->second.value<double>();
    if (const auto found = changed.find("ProgressValid"); found != changed.end())
        m_fractionValid = found->second.value<bool>();
    if (const auto found = changed.find("Cancelable"); found != changed.end())
        m_cancelable = found->second.value<bool>();
    reportProgress();
}

void Formatter::reportProgress()
{
    if (m_progress)
        m_progress(m_fraction, m_fractionValid, m_phase, m_cancelable);
}

void Formatter::cancel()
{
    if (!m_job || m_jobPath.empty())
        return;
    m_cancelRequested = true;
    const int id = m_nextCall++;
    m_calls[id] = m_job->callAsync("Cancel", [](const base::dbus::Reply&) {}, VariantMap{});
}

void Formatter::format(const Request& request, Progress progress, Finished done)
{
    m_progress = std::move(progress);
    m_finished = std::move(done);
    m_blockPath = request.blockPath;
    m_fraction = 0;
    m_fractionValid = false;
    m_cancelable = false;
    m_phase = request.quickFormat ? tr("Creating the file system…") : tr("Erasing…");
    m_cancelRequested = false;
    m_running = true;
    reportProgress();

    if (!m_bus) {
        finish(false, tr("UDisks2 is not available."));
        return;
    }
    unmount(request);
}

void Formatter::unmount(const Request& request)
{
    // A mounted volume cannot be wiped: the device opens exclusively and
    // fails with EBUSY while anything has files open. Unmount first, and
    // say so plainly when something is still using it, instead of letting
    // the format fail halfway with libblockdev's raw error.
    base::dbus::Proxy filesystem(m_bus, kService, request.blockPath, kFilesystemInterface);
    filesystem.setInteractiveAuthorizationAllowed(true);
    const int id = m_nextCall++;
    auto alive = m_alive;
    const std::string name = request.name;
    m_calls[id] = filesystem.callAsync(
            "Unmount",
            [this, alive, request, name](const base::dbus::Reply& reply) {
                if (!*alive)
                    return;
                if (!reply.isError()) {
                    doFormat(request);
                    return;
                }
                const std::string text = reply.error().name + ": " + reply.error().message;
                // Not mounted is fine: there was nothing to unmount.
                if (mentions(text, "not mounted")) {
                    doFormat(request);
                    return;
                }
                if (mentions(reply.error().name, "NotAuthorized")
                    || mentions(reply.error().name, "InteractiveAuthorizationRequired")) {
                    finish(false, tr("Formatting was cancelled because administrator authentication was dismissed."));
                    return;
                }
                finish(false, inUseMessage(name));
            },
            VariantMap{});
}

void Formatter::doFormat(const Request& request)
{
    watchJobs(request.blockPath);
    base::dbus::Message message
            = m_bus->newMethodCall(kService, request.blockPath, kBlockInterface, "Format");
    message.appendAs(Variant(request.type));
    message.appendAs(Variant(formatOptions(request)));
    message.setAllowInteractiveAuthorization(true);
    const int id = m_nextCall++;
    auto alive = m_alive;
    const std::string name = request.name;
    m_calls[id] = m_bus->callAsync(
            message,
            [this, alive, name](const base::dbus::Reply& reply) {
                if (!*alive)
                    return;
                m_running = false;
                m_jobs.reset();
                m_jobsGone.reset();
                if (!reply.isError()) {
                    mount(m_blockPath, {});
                    return;
                }
                std::string text;
                if (m_cancelRequested) {
                    text = tr("Formatting was cancelled. The volume may be left unusable; format it again to use it.");
                } else if (reply.error().name.find("NotAuthorized") != std::string::npos
                           || reply.error().name.find("InteractiveAuthorizationRequired") != std::string::npos) {
                    text = tr("Formatting was cancelled because administrator authentication was dismissed.");
                } else if (mentions(reply.error().message, "busy")) {
                    text = inUseMessage(name);
                } else if (!reply.error().message.empty()) {
                    text = reply.error().message;
                } else {
                    text = tr("Formatting failed.");
                }
                finish(false, text);
            },
            kFormatTimeout);
}

void Formatter::mount(const std::string& blockPath, const std::string&)
{
    base::dbus::Proxy filesystem(m_bus, kService, blockPath, kFilesystemInterface);
    filesystem.setInteractiveAuthorizationAllowed(true);
    const int id = m_nextCall++;
    auto alive = m_alive;
    m_calls[id] = filesystem.callAsync(
            "Mount",
            [this, alive](const base::dbus::Reply& reply) {
                if (!*alive)
                    return;
                std::string point;
                if (!reply.isError())
                    reply.read(point);
                finish(true, {}, point);
            },
            VariantMap{});
}

void Formatter::finish(bool ok, const std::string& message)
{
    finish(ok, message, {});
}

void Formatter::finish(bool ok, const std::string& message, const std::string& mountPoint)
{
    m_running = false;
    m_job.reset();
    m_jobChanged.reset();
    m_jobPath.clear();
    if (m_finished) {
        Finished done = std::move(m_finished);
        m_finished = nullptr;
        m_progress = nullptr;
        done(ok, message, mountPoint);
    }
}

} // namespace fm::diskformat
