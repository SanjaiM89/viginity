// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "testutil.h"

#include "core/diskformat.h"
#include "dialogs/formatdialog.h"

#include "base/dbus.h"
#include "ui/application.h"
#include "ui/combo_box.h"
#include "ui/dialog_window.h"
#include "ui/label.h"
#include "ui/test_input.h"
#include "ui/text_field.h"
#include "ui/window.h"

#include <gtest/gtest.h>

#include <tuple>

using namespace viginity;
using base::dbus::Connection;
using base::dbus::MethodCall;
using base::dbus::ObjectPath;
using base::dbus::Variant;
using base::dbus::VariantMap;
using fm::diskformat::Formatter;
using fm::diskformat::Request;

extern ui::Application* s_app;

namespace {

constexpr uint64_t kGiB = 1024ull * 1024 * 1024;

std::vector<uint8_t> bytesOf(const std::string& text, bool nul = false)
{
    std::vector<uint8_t> bytes(text.begin(), text.end());
    if (nul)
        bytes.push_back(0);
    return bytes;
}

struct Fake {
    std::string formatType;
    VariantMap formatOptions;
    int formatCalls = 0;
    bool failFormat = false;
    int unmountCalls = 0;
    bool unmountBusy = false;
    std::vector<std::string> events;
};

// UDisks2 on the test session bus: one exFAT stick that cannot be NTFS,
// because its mkfs.ntfs is missing.
class FakeUdisks
{
public:
    bool start(base::EventLoop& loop)
    {
        m_client = Connection::session(&loop);
        m_service = Connection::open(Connection::Bus::Session, &loop);
        if (!m_client || !m_service || !m_service->requestName("org.freedesktop.UDisks2"))
            return false;
        m_manager = std::make_unique<base::dbus::Object>(m_service.get(), "/org/freedesktop/UDisks2/Manager",
                                                         "org.freedesktop.UDisks2.Manager");
        m_manager->addMethod("CanFormat", [](const std::string& type) {
            return std::tuple<bool, std::string> {type != "ntfs", type == "ntfs" ? "mkfs.ntfs not found" : ""};
        });

        m_block = std::make_unique<base::dbus::Object>(m_service.get(), blockPath, "org.freedesktop.UDisks2.Block");
        m_block->addProperty("Device", [] { return bytesOf("/dev/sdb1", true); });
        m_block->addProperty("Size", [] { return uint64_t(500) * 1024 * 1024 * 1024; });
        m_block->addProperty("IdUsage", [] { return std::string("filesystem"); });
        m_block->addProperty("IdType", [] { return std::string("exfat"); });
        m_block->addProperty("IdLabel", [] { return std::string("SHARED"); });
        m_block->addProperty("HintSystem", [] { return false; });
        m_block->addProperty("ReadOnly", [] { return false; });
        m_block->addProperty("CryptoBackingDevice", [] { return ObjectPath{"/"}; });
        m_block->addMethod("Format", "sa{sv}", "",
                           [this](MethodCall& call) {
                               std::string type;
                               VariantMap options;
                               if (!call.read(type, options)) {
                                   call.replyError("org.freedesktop.UDisks2.Error.Failed", "bad arguments");
                                   return;
                               }
                               ++fake.formatCalls;
                               fake.events.push_back("format");
                               fake.formatType = type;
                               fake.formatOptions = options;
                               if (fake.failFormat) {
                                   call.replyError("org.freedesktop.UDisks2.Error.Failed",
                                                   "Error creating filesystem: boom");
                                   return;
                               }
                               call.reply();
                           });

        m_filesystem
                = std::make_unique<base::dbus::Object>(m_service.get(), blockPath, "org.freedesktop.UDisks2.Filesystem");
        m_filesystem->addProperty("MountPoints", [] {
            return std::vector<std::vector<uint8_t>> {bytesOf("/media/u/SHARED")};
        });
        m_filesystem->addMethod("Mount", "a{sv}", "s", [this](MethodCall& call) {
            fake.events.push_back("mount");
            call.reply(std::string("/media/u/SHARED"));
        });
        m_filesystem->addMethod("Unmount", "a{sv}", "", [this](MethodCall& call) {
            ++fake.unmountCalls;
            fake.events.push_back("unmount");
            if (fake.unmountBusy) {
                call.replyError("org.freedesktop.UDisks2.Error.Failed",
                                "Failed to unmount /dev/sdb1: Device or resource busy");
            } else {
                call.reply();
            }
        });
        return m_manager->publish() && m_block->publish() && m_filesystem->publish();
    }

    Connection* client() const { return m_client; }
    static constexpr const char* blockPath = "/org/freedesktop/UDisks2/block_devices/sdb1";

    Fake fake;

private:
    Connection* m_client = nullptr;
    std::unique_ptr<Connection> m_service;
    std::unique_ptr<base::dbus::Object> m_manager;
    std::unique_ptr<base::dbus::Object> m_block;
    std::unique_ptr<base::dbus::Object> m_filesystem;
};

ui::View* findView(ui::View* view, const std::string& name)
{
    if (!view)
        return nullptr;
    if (view->name() == name)
        return view;
    for (const auto& child : view->children()) {
        if (ui::View* found = findView(child.get(), name))
            return found;
    }
    return nullptr;
}

bool subtreeHasLabel(ui::View* view, const std::string& text)
{
    if (const auto* label = dynamic_cast<ui::Label*>(view)) {
        if (label->text() == text)
            return true;
    }
    for (const auto& child : view->children()) {
        if (subtreeHasLabel(child.get(), text))
            return true;
    }
    return false;
}

ui::DialogButton* findButton(ui::View* view, const std::string& text)
{
    if (!view)
        return nullptr;
    if (auto* button = dynamic_cast<ui::DialogButton*>(view)) {
        if (subtreeHasLabel(button, text))
            return button;
    }
    for (const auto& child : view->children()) {
        if (ui::DialogButton* found = findButton(child.get(), text))
            return found;
    }
    return nullptr;
}

void clickView(ui::Window& window, ui::View* view)
{
    const ui::RectF& rect = view->geometry();
    ui::TestInput::click(window, view->mapToWindow({rect.width / 2, rect.height / 2}));
}

} // namespace

TEST(DiskFormatChoices, AllocationSizesVaryByFileSystem)
{
    const auto fat = fm::diskformat::allocationsFor("vfat", 500 * kGiB);
    EXPECT_EQ(fat.front().bytes, 0u);
    EXPECT_EQ(fat.front().name, "Default allocation size");
    EXPECT_EQ(fat.back().bytes, 64ull * 1024);

    const auto exfat = fm::diskformat::allocationsFor("exfat", 500 * kGiB);
    EXPECT_EQ(exfat.back().bytes, 2ull * 1024 * 1024);

    const auto ext4 = fm::diskformat::allocationsFor("ext4", 500 * kGiB);
    ASSERT_EQ(ext4.size(), 4u);
    EXPECT_EQ(ext4[1].bytes, 1024u);
    EXPECT_EQ(ext4[3].bytes, 4096u);

    // Btrfs has no allocation unit to pick.
    EXPECT_EQ(fm::diskformat::allocationsFor("btrfs", 500 * kGiB).size(), 1u);

    // A unit bigger than a sixteenth of a small stick is not offered.
    const auto small = fm::diskformat::allocationsFor("exfat", 16 * 1024 * 1024);
    for (const auto& choice : small)
        EXPECT_LE(choice.bytes, 1024ull * 1024);
    EXPECT_EQ(small.back().bytes, 1024ull * 1024);
}

TEST(DiskFormatChoices, DefaultsPreferTheCurrentFileSystem)
{
    EXPECT_EQ(fm::diskformat::defaultType(500 * kGiB, "exfat"), "exfat");
    EXPECT_EQ(fm::diskformat::defaultType(500 * kGiB, "vfat"), "vfat");
    EXPECT_EQ(fm::diskformat::defaultType(500 * kGiB, ""), "exfat");
    EXPECT_EQ(fm::diskformat::defaultType(500 * kGiB, "crypto_LUKS"), "exfat");
    // FAT32 is not offered for a device too small to hold it.
    EXPECT_FALSE(fm::diskformat::typeUsable("vfat", 16 * 1024 * 1024));
    EXPECT_TRUE(fm::diskformat::typeUsable("vfat", 128 * 1024 * 1024));
    EXPECT_EQ(fm::diskformat::defaultType(16 * 1024 * 1024, "vfat"), "exfat");
}

TEST(DiskFormatChoices, MkfsArgumentsFollowTheFileSystem)
{
    EXPECT_EQ(fm::diskformat::mkfsArgs("vfat", 0), (std::vector<std::string> {"-F", "32"}));
    EXPECT_EQ(fm::diskformat::mkfsArgs("vfat", 4096), (std::vector<std::string> {"-F", "32", "-s", "8"}));
    EXPECT_EQ(fm::diskformat::mkfsArgs("exfat", 32768), (std::vector<std::string> {"-c", "32768"}));
    EXPECT_EQ(fm::diskformat::mkfsArgs("ntfs", 4096), (std::vector<std::string> {"-c", "4096"}));
    EXPECT_EQ(fm::diskformat::mkfsArgs("ext4", 1024), (std::vector<std::string> {"-b", "1024"}));
    EXPECT_EQ(fm::diskformat::mkfsArgs("xfs", 4096), (std::vector<std::string> {"-b", "size=4096"}));
    EXPECT_TRUE(fm::diskformat::mkfsArgs("btrfs", 4096).empty());
    EXPECT_TRUE(fm::diskformat::mkfsArgs("exfat", 0).empty());
}

TEST(DiskFormatChoices, LabelsAreCheckedPerFileSystem)
{
    EXPECT_TRUE(fm::diskformat::labelError("vfat", "").empty());
    EXPECT_TRUE(fm::diskformat::labelError("vfat", "SHARED").empty());
    EXPECT_FALSE(fm::diskformat::labelError("vfat", "THISLABELISTOOLONG").empty());
    EXPECT_FALSE(fm::diskformat::labelError("vfat", "BAD/LABEL").empty());
    EXPECT_FALSE(fm::diskformat::labelError("exfat", std::string(16, 'x')).empty());
    EXPECT_TRUE(fm::diskformat::labelError("exfat", std::string(15, 'x')).empty());
    EXPECT_FALSE(fm::diskformat::labelError("ext4", std::string(17, 'x')).empty());
    EXPECT_FALSE(fm::diskformat::labelError("ntfs", "a|b").empty());
    EXPECT_EQ(fm::diskformat::normalizedLabel("vfat", " shared "), "SHARED");
    EXPECT_EQ(fm::diskformat::normalizedLabel("ext4", "shared"), "shared");
}

TEST(DiskFormatChoices, OptionsCarryQuickAndFullFormat)
{
    Request quick;
    quick.blockPath = "/org/freedesktop/UDisks2/block_devices/sdb1";
    quick.type = "exfat";
    quick.label = "Data";
    quick.allocationBytes = 4096;
    VariantMap options = fm::diskformat::formatOptions(quick);
    EXPECT_EQ(options.at("label").value<std::string>(), "Data");
    EXPECT_FALSE(options.contains("erase"));
    EXPECT_EQ(options.at("mkfs-args").value<std::vector<std::string>>(), (std::vector<std::string> {"-c", "4096"}));
    EXPECT_TRUE(options.at("take-ownership").value<bool>());
    EXPECT_TRUE(options.at("update-partition-type").value<bool>());

    Request full = quick;
    full.quickFormat = false;
    full.label = "";
    options = fm::diskformat::formatOptions(full);
    EXPECT_EQ(options.at("erase").value<std::string>(), "zero");
    EXPECT_FALSE(options.contains("label"));

    Request fat;
    fat.type = "vfat";
    fat.label = "usb";
    options = fm::diskformat::formatOptions(fat);
    EXPECT_EQ(options.at("label").value<std::string>(), "USB");
}

TEST(DiskFormatChoices, BlockedDevicesSayWhy)
{
    fm::diskformat::BlockInfo info;
    info.idUsage = "filesystem";
    info.idType = "exfat";
    info.mountPoints = {"/media/u/SHARED"};
    EXPECT_TRUE(info.blockedReason("SHARED").empty());

    info.readOnly = true;
    EXPECT_FALSE(info.blockedReason("SHARED").empty());
    info.readOnly = false;

    info.hintSystem = true;
    info.mountPoints = {"/"};
    EXPECT_FALSE(info.blockedReason("Computer").empty());
    info.mountPoints = {"/media/u/SHARED"};
    EXPECT_TRUE(info.blockedReason("SHARED").empty());
    info.hintSystem = false;

    info.cryptoBackingDevice = "/org/freedesktop/UDisks2/block_devices/sdb1";
    EXPECT_FALSE(info.blockedReason("Stick").empty());
}

TEST(DiskFormatService, QueriesAndFormatsThroughUdisks)
{
    base::EventLoop& loop = s_app->loop();
    FakeUdisks service;
    ASSERT_TRUE(service.start(loop));

    Formatter formatter(service.client());

    std::optional<fm::diskformat::BlockInfo> info;
    formatter.queryBlock(FakeUdisks::blockPath, [&info](std::optional<fm::diskformat::BlockInfo> got) { info = got; });
    ASSERT_TRUE(fmtest::runUntil(loop, [&] { return info.has_value(); }));
    EXPECT_EQ(info->device, "/dev/sdb1");
    EXPECT_EQ(info->size, 500ull * 1024 * 1024 * 1024);
    EXPECT_EQ(info->idType, "exfat");
    EXPECT_EQ(info->label, "SHARED");
    ASSERT_EQ(info->mountPoints.size(), 1u);
    EXPECT_EQ(info->mountPoints.front(), "/media/u/SHARED");
    EXPECT_TRUE(info->blockedReason("SHARED").empty());

    std::vector<std::string> supported;
    bool supportedDone = false;
    formatter.querySupported(info->size, [&supported, &supportedDone](std::vector<std::string> types) {
        supported = std::move(types);
        supportedDone = true;
    });
    ASSERT_TRUE(fmtest::runUntil(loop, [&] { return supportedDone; }));
    EXPECT_EQ(supported, (std::vector<std::string> {"vfat", "exfat", "ext4", "xfs", "btrfs"}));

    Request request;
    request.blockPath = FakeUdisks::blockPath;
    request.type = "vfat";
    request.label = "usb stick";
    request.allocationBytes = 8192;
    bool finished = false;
    bool ok = false;
    std::string mountPoint;
    formatter.format(
            request, [](double, bool, const std::string&, bool) {},
            [&finished, &ok, &mountPoint](bool success, const std::string&, const std::string& point) {
                finished = true;
                ok = success;
                mountPoint = point;
            });
    ASSERT_TRUE(fmtest::runUntil(loop, [&] { return finished; }));
    EXPECT_TRUE(ok);
    EXPECT_EQ(mountPoint, "/media/u/SHARED");
    // Unmounted first, formatted, mounted again.
    EXPECT_EQ(service.fake.events, (std::vector<std::string> {"unmount", "format", "mount"}));
    EXPECT_EQ(service.fake.formatCalls, 1);
    EXPECT_EQ(service.fake.formatType, "vfat");
    EXPECT_EQ(service.fake.formatOptions.at("label").value<std::string>(), "USB STICK");
    EXPECT_EQ(service.fake.formatOptions.at("mkfs-args").value<std::vector<std::string>>(),
              (std::vector<std::string> {"-F", "32", "-s", "16"}));

    service.fake.failFormat = true;
    finished = false;
    ok = false;
    std::string message;
    formatter.format(
            request, [](double, bool, const std::string&, bool) {},
            [&finished, &ok, &message](bool success, const std::string& text, const std::string&) {
                finished = true;
                ok = success;
                message = text;
            });
    ASSERT_TRUE(fmtest::runUntil(loop, [&] { return finished; }));
    EXPECT_FALSE(ok);
    EXPECT_NE(message.find("boom"), std::string::npos);
}

TEST(DiskFormatService, ABusyVolumeIsNotFormattedAndSaysWhy)
{
    base::EventLoop& loop = s_app->loop();
    FakeUdisks service;
    ASSERT_TRUE(service.start(loop));
    service.fake.unmountBusy = true;

    Formatter formatter(service.client());
    Request request;
    request.blockPath = FakeUdisks::blockPath;
    request.name = "SHARED";
    request.type = "exfat";
    request.label = "SHARED";
    bool finished = false;
    bool ok = true;
    std::string message;
    formatter.format(
            request, [](double, bool, const std::string&, bool) {},
            [&finished, &ok, &message](bool success, const std::string& text, const std::string&) {
                finished = true;
                ok = success;
                message = text;
            });
    ASSERT_TRUE(fmtest::runUntil(loop, [&] { return finished; }));
    EXPECT_FALSE(ok);
    EXPECT_EQ(service.fake.unmountCalls, 1);
    // Never reached the format call, and the volume was left alone.
    EXPECT_EQ(service.fake.formatCalls, 0);
    EXPECT_NE(message.find("SHARED"), std::string::npos);
    EXPECT_NE(message.find("in use"), std::string::npos);
}

TEST(DiskFormatDialog, OffersTheFormAndFormatsAfterConfirming)
{
    base::EventLoop& loop = s_app->loop();
    FakeUdisks service;
    ASSERT_TRUE(service.start(loop));

    ui::Window parent;
    parent.resize({900, 700});
    fm::FormatVolumeDialog dialog(&parent, FakeUdisks::blockPath, "SHARED", 0, service.client());
    dialog.show();
    fmtest::runFor(loop, 200);
    ASSERT_TRUE(dialog.window() != nullptr);
    ui::Window& window = *dialog.window();
    window.grab();

    auto* type = dynamic_cast<ui::ComboBox*>(findView(window.contentView(), "format:type"));
    auto* allocation = dynamic_cast<ui::ComboBox*>(findView(window.contentView(), "format:allocation"));
    auto* label = dynamic_cast<ui::TextField*>(findView(window.contentView(), "format:label"));
    ASSERT_TRUE(type && allocation && label);
    EXPECT_EQ(type->currentText(), "exFAT");
    EXPECT_EQ(type->items(), (std::vector<std::string> {"FAT32", "exFAT", "ext4", "XFS", "Btrfs"}));
    ASSERT_FALSE(allocation->items().empty());
    EXPECT_EQ(allocation->items().front(), "Default allocation size");
    EXPECT_EQ(label->text(), "SHARED");

    // An unusable label is refused in the form, before anything is asked.
    label->setText("BAD/LABEL");
    auto* start = findView(window.contentView(), "format:start");
    ASSERT_TRUE(start);
    clickView(window, start);
    window.grab();
    EXPECT_EQ(service.fake.formatCalls, 0);
    ui::View* error = findView(window.contentView(), "format:error");
    ASSERT_TRUE(error != nullptr);
    EXPECT_TRUE(error->isVisible());

    // A usable one asks for confirmation, then formats and mounts again.
    label->setText("BACKUP");
    clickView(window, start);
    fmtest::runFor(loop, 100);
    window.grab();

    ui::DialogButton* confirm = nullptr;
    for (ui::Window* candidate : s_app->windows()) {
        if (candidate == &window)
            continue;
        candidate->grab();
        if (ui::DialogButton* button = findButton(candidate->contentView(), "Format"))
            confirm = button;
    }
    ASSERT_TRUE(confirm != nullptr);
    clickView(*confirm->window(), confirm);
    ASSERT_TRUE(fmtest::runUntil(loop, [&] { return service.fake.formatCalls == 1; }));
    EXPECT_EQ(service.fake.formatType, "exfat");
    EXPECT_EQ(service.fake.formatOptions.at("label").value<std::string>(), "BACKUP");
    ASSERT_TRUE(fmtest::runUntil(
            loop, [&] { return findView(window.contentView(), "format:done") != nullptr; }));
}
