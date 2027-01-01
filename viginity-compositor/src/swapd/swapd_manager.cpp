// Copyright 2026 sanjaim89 <sanjaim89@users.noreply.codeberg.org>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "swapd/swapd_manager.h"

#include "swapd/swapd_proc.h"

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <csignal>
#include <cstring>
#include <string_view>
#include <system_error>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace viginity::swapd {

namespace {

std::string findTool(const char *name)
{
    for (const char *directory : {"/usr/sbin", "/sbin", "/usr/bin", "/bin"}) {
        const std::string path = std::string(directory) + "/" + name;
        if (access(path.c_str(), X_OK) == 0)
            return path;
    }
    return {};
}

bool parseIndex(std::string_view text, std::uint64_t &value)
{
    if (text.empty())
        return false;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    return result.ec == std::errc() && result.ptr == text.data() + text.size();
}

std::string errorString(const std::string &what, int number)
{
    return what + ": " + std::strerror(number);
}

} // namespace

Manager::Manager(Config config)
    : m_config(std::move(config))
    , m_mkswap(findTool("mkswap"))
    , m_swapon(findTool("swapon"))
    , m_swapoff(findTool("swapoff"))
{
}

bool Manager::prepare(std::string *error)
{
    std::error_code ec;
    std::filesystem::create_directories(m_config.directory, ec);
    if (ec) {
        if (error)
            *error = "cannot create " + m_config.directory.string() + ": " + ec.message();
        return false;
    }
    if (!std::filesystem::is_directory(m_config.directory, ec)) {
        if (error)
            *error = m_config.directory.string() + " is not a directory";
        return false;
    }
    if (chmod(m_config.directory.c_str(), 0700) != 0) {
        if (error)
            *error = errorString("cannot chmod " + m_config.directory.string(), errno);
        return false;
    }
    return true;
}

bool Manager::isSwapfileName(const std::string &name) const
{
    constexpr std::string_view prefix = "swapfile.";
    if (name.rfind(prefix, 0) != 0)
        return false;
    std::uint64_t index = 0;
    return parseIndex(std::string_view(name).substr(prefix.size()), index);
}

std::vector<std::filesystem::path> Manager::files() const
{
    std::vector<std::pair<std::uint64_t, std::filesystem::path>> indexed;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(m_config.directory, ec), end; !ec && it != end;
         it.increment(ec)) {
        const std::string name = it->path().filename().string();
        constexpr std::string_view prefix = "swapfile.";
        if (name.rfind(prefix, 0) != 0)
            continue;

        std::uint64_t index = 0;
        if (!parseIndex(std::string_view(name).substr(prefix.size()), index))
            continue;
        indexed.emplace_back(index, it->path());
    }

    std::sort(indexed.begin(), indexed.end(),
              [](const auto &left, const auto &right) { return left.first < right.first; });

    std::vector<std::filesystem::path> result;
    result.reserve(indexed.size());
    for (auto &entry : indexed)
        result.push_back(std::move(entry.second));
    return result;
}

std::uint64_t Manager::nextIndex() const
{
    std::uint64_t next = 0;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(m_config.directory, ec), end; !ec && it != end;
         it.increment(ec)) {
        const std::string name = it->path().filename().string();
        constexpr std::string_view prefix = "swapfile.";
        if (name.rfind(prefix, 0) != 0)
            continue;

        std::uint64_t index = 0;
        if (parseIndex(std::string_view(name).substr(prefix.size()), index))
            next = std::max(next, index + 1);
    }
    return next;
}

std::vector<std::string> Manager::removeStale(const std::set<std::string> &activePaths)
{
    std::vector<std::string> removed;
    for (const auto &path : files()) {
        const std::string key = path.string();
        if (activePaths.count(key))
            continue;

        std::error_code ec;
        if (std::filesystem::remove(path, ec) && !ec)
            removed.push_back(key);
    }
    return removed;
}

bool Manager::addChunk(std::string *error)
{
    const auto available = diskAvailableMb(m_config.directory, error);
    if (!available)
        return false;
    if (*available < m_config.reserve_mb + m_config.chunk_mb) {
        if (error) {
            *error = "only " + std::to_string(*available) + " MiB free on disk; keeping "
                    + std::to_string(m_config.reserve_mb) + " MiB reserved";
        }
        return false;
    }

    const std::filesystem::path path =
            m_config.directory / ("swapfile." + std::to_string(nextIndex()));
    const std::uint64_t bytes = m_config.chunk_mb * 1024ULL * 1024ULL;

    const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0) {
        if (error)
            *error = errorString("cannot create " + path.string(), errno);
        return false;
    }

    int result = fallocate(fd, 0, 0, static_cast<off_t>(bytes));
    if (result != 0) {
        const int saved = errno;
        if (saved == EOPNOTSUPP || saved == ENOSYS || saved == EINVAL) {
            result = posix_fallocate(fd, 0, static_cast<off_t>(bytes));
            if (result != 0) {
                close(fd);
                unlink(path.c_str());
                if (error)
                    *error = errorString("cannot allocate " + path.string(), result);
                return false;
            }
        } else {
            close(fd);
            unlink(path.c_str());
            if (error)
                *error = errorString("cannot allocate " + path.string(), saved);
            return false;
        }
    }

    if (close(fd) != 0) {
        const int saved = errno;
        unlink(path.c_str());
        if (error)
            *error = errorString("cannot close " + path.string(), saved);
        return false;
    }

    if (m_mkswap.empty() || m_swapon.empty()) {
        unlink(path.c_str());
        if (error)
            *error = "mkswap or swapon is not installed";
        return false;
    }

    if (!run({m_mkswap, "-q", path.string()}, error)) {
        unlink(path.c_str());
        return false;
    }

    if (!run({m_swapon, "-p", std::to_string(m_config.priority), path.string()}, error)) {
        unlink(path.c_str());
        return false;
    }

    m_lastPath = path.string();
    return true;
}

bool Manager::removeFile(const std::string &path, const std::set<std::string> &activePaths,
                         std::string *error)
{
    const std::filesystem::path file(path);

    // The path comes from /proc/swaps, but validate anyway: this daemon runs as
    // root and must never unlink something it did not create.
    if (file.parent_path().lexically_normal() != m_config.directory.lexically_normal()
        || !isSwapfileName(file.filename().string())) {
        if (error)
            *error = "refusing to remove " + path;
        return false;
    }

    std::error_code ec;
    if (!std::filesystem::exists(file, ec)) {
        if (error)
            *error = path + " does not exist";
        return false;
    }

    if (activePaths.count(path)) {
        if (m_swapoff.empty()) {
            if (error)
                *error = "swapoff is not installed";
            return false;
        }
        if (!run({m_swapoff, path}, error))
            return false;
    }

    if (!std::filesystem::remove(file, ec) || ec) {
        if (error)
            *error = "cannot remove " + path + (ec ? ": " + ec.message() : std::string());
        return false;
    }

    m_lastPath = path;
    return true;
}

bool Manager::run(const std::vector<std::string> &command, std::string *error) const
{
    std::vector<char *> argv;
    argv.reserve(command.size() + 1);
    for (const auto &argument : command)
        argv.push_back(const_cast<char *>(argument.c_str()));
    argv.push_back(nullptr);

    const pid_t pid = fork();
    if (pid < 0) {
        if (error)
            *error = errorString("cannot fork", errno);
        return false;
    }
    if (pid == 0) {
        signal(SIGTERM, SIG_DFL);
        signal(SIGINT, SIG_DFL);
        execv(argv[0], argv.data());
        _exit(127);
    }

    int status = 0;
    for (;;) {
        const pid_t waited = waitpid(pid, &status, 0);
        if (waited == pid)
            break;
        if (waited < 0 && errno == EINTR)
            continue;
        if (error)
            *error = errorString("cannot wait for " + command.front(), errno);
        return false;
    }

    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        if (error) {
            if (WIFEXITED(status))
                *error = command.front() + " exited with status "
                        + std::to_string(WEXITSTATUS(status));
            else
                *error = command.front() + " was terminated by a signal";
        }
        return false;
    }

    return true;
}

} // namespace viginity::swapd
