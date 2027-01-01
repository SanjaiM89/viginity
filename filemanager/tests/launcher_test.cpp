// SPDX-FileCopyrightText: 2026 Reion Wong <reionwong@gmail.com>
// SPDX-License-Identifier: BSD-3-Clause

#include "core/launcher.h"
#include "testutil.h"

#include "base/process.h"

#include <gtest/gtest.h>

#include <climits>
#include <csignal>
#include <filesystem>
#include <string>

#include <sys/socket.h>
#include <unistd.h>

using namespace viginity;

static std::string target(const std::string& link)
{
    char buffer[PATH_MAX];
    const ssize_t length = ::readlink(link.c_str(), buffer, sizeof(buffer));
    return length > 0 ? std::string(buffer, size_t(length)) : std::string();
}

// Whether the program's descriptors include the socket this process holds at fd.
static bool childHolds(pid_t pid, int fd)
{
    const std::string socket = target("/proc/self/fd/" + std::to_string(fd));
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator("/proc/" + std::to_string(pid) + "/fd", error)) {
        if (target(entry.path().string()) == socket)
            return true;
    }
    return false;
}

static bool spawnedChildHolds(int fd)
{
    // posix_spawn returns once the program is executed, so its descriptors are final.
    const pid_t pid = base::Process::startDetached("sleep", {"30"});
    EXPECT_GT(pid, 0);
    if (pid <= 0)
        return false;
    const bool holds = childHolds(pid, fd);
    ::kill(pid, SIGKILL);
    return holds;
}

TEST(LauncherTest, HandedDescriptorStaysOutOfChildren)
{
    int pair[2];
    ASSERT_EQ(::socketpair(AF_UNIX, SOCK_STREAM, 0, pair), 0);

    // As the session hands it over: inheritable.
    EXPECT_TRUE(spawnedChildHolds(pair[0]));

    ASSERT_TRUE(fm::launcher::keepFromChildren(pair[0]));
    EXPECT_FALSE(spawnedChildHolds(pair[0]));
    EXPECT_FALSE(fm::launcher::keepFromChildren(-1));

    ::close(pair[0]);
    ::close(pair[1]);
}

TEST(LauncherTest, ReadsHowATerminalTakesADirectory)
{
    fmtest::TemporaryDir directory;
    ASSERT_TRUE(directory.isValid());

    // As Ghostty's entry has it: the folder is appended to the argument.
    const std::string ghostty = directory.filePath("ghostty.desktop");
    ASSERT_TRUE(fmtest::writeFile(ghostty, "[Desktop Entry]\n"
                                           "Type=Application\n"
                                           "Exec=ghostty\n"
                                           "X-TerminalArgDir=--working-directory=\n"));
    EXPECT_EQ("--working-directory=", fm::launcher::terminalDirectoryArgument(ghostty));

    // An entry without the key names no way to pass a directory.
    const std::string plain = directory.filePath("plain.desktop");
    ASSERT_TRUE(fmtest::writeFile(plain, "[Desktop Entry]\nType=Application\nExec=xterm\n"));
    EXPECT_TRUE(fm::launcher::terminalDirectoryArgument(plain).empty());

    // Nor does one that names it in an action, which launches something else.
    const std::string action = directory.filePath("action.desktop");
    ASSERT_TRUE(fmtest::writeFile(action, "[Desktop Entry]\n"
                                          "Type=Application\n"
                                          "Exec=terminal\n"
                                          "[Desktop Action here]\n"
                                          "Name=Here\n"
                                          "X-TerminalArgDir=--here=\n"));
    EXPECT_TRUE(fm::launcher::terminalDirectoryArgument(action).empty());

    EXPECT_TRUE(fm::launcher::terminalDirectoryArgument(directory.filePath("missing.desktop")).empty());
}

TEST(LauncherTest, DisablesGtkSingleInstanceWhenOpeningFolderInGhostty)
{
    const std::vector<std::string> ghosttySingle = {"ghostty", "--gtk-single-instance=true"};
    const std::vector<std::string> expectedGhostty = {
        "ghostty",
        "--gtk-single-instance=false",
        "--working-directory=/home/user/Projects",
    };
    EXPECT_EQ(expectedGhostty,
              fm::launcher::terminalCommandForDirectory(ghosttySingle, "--working-directory=", "/home/user/Projects"));

    const std::vector<std::string> ghosttyPlain = {"/usr/bin/ghostty"};
    const std::vector<std::string> expectedPlain = {
        "/usr/bin/ghostty",
        "--gtk-single-instance=false",
        "--working-directory=/home/user/Projects",
    };
    EXPECT_EQ(expectedPlain,
              fm::launcher::terminalCommandForDirectory(ghosttyPlain, "--working-directory=", "/home/user/Projects"));

    const std::vector<std::string> alacritty = {"alacritty"};
    const std::vector<std::string> expectedAlacritty = {"alacritty", "--working-directory=/home/user/Projects"};
    EXPECT_EQ(expectedAlacritty,
              fm::launcher::terminalCommandForDirectory(alacritty, "--working-directory=", "/home/user/Projects"));
}

// Run in the launch prompt, a launcher stops asking until it is edited.
TEST(LauncherTest, RunLauncherStaysTrustedUntilEdited)
{
    fmtest::TemporaryDir directory;
    ASSERT_TRUE(directory.isValid());
    const std::string launcher = directory.filePath("game.desktop");
    ASSERT_TRUE(fmtest::writeFile(launcher, "[Desktop Entry]\nType=Application\nName=Game\nExec=true\n"));
    fm::Preferences preferences(directory.filePath("filemanager.conf"));

    EXPECT_FALSE(fm::launcher::isTrusted(launcher, preferences));
    ASSERT_TRUE(fm::launcher::trustAndLaunch(launcher, preferences));
    EXPECT_TRUE(fm::launcher::isTrusted(launcher, preferences));
    EXPECT_TRUE(fm::launcher::isTrusted(launcher, fm::Preferences(directory.filePath("filemanager.conf"))));

    ASSERT_TRUE(fmtest::writeFile(launcher, "[Desktop Entry]\nType=Application\nName=Game\nExec=false\n"));
    EXPECT_FALSE(fm::launcher::isTrusted(launcher, preferences));

    const std::string link = directory.filePath("site.desktop");
    ASSERT_TRUE(fmtest::writeFile(link, "[Desktop Entry]\nType=Link\nName=Site\nURL=https://viginity.lazyconverter.space\n"));
    EXPECT_FALSE(fm::launcher::isApplication(link));
    EXPECT_FALSE(fm::launcher::trustAndLaunch(link, preferences));
    EXPECT_FALSE(fm::launcher::isTrusted(link, preferences));
}
