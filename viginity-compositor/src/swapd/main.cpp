// Copyright 2026 sanjaim89 <sanjaim89@users.noreply.codeberg.org>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// viginity-swapd keeps a pool of disk swap behind zram.
//
// It is deliberately a system service: the compositor runs as the logged-in
// user and must never hold CAP_SYS_ADMIN, while swap is global and has to work
// even before a graphical session exists.

#include "swapd/swapd_config.h"
#include "swapd/swapd_manager.h"
#include "swapd/swapd_policy.h"
#include "swapd/swapd_proc.h"

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>

#include <ctime>
#include <unistd.h>

namespace {

volatile std::sig_atomic_t g_stop = 0;

void onSignal(int)
{
    g_stop = 1;
}

void logMessage(const std::string &message)
{
    std::fprintf(stderr, "viginity-swapd: %s\n", message.c_str());
}

void sleepFor(std::uint64_t seconds)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    while (!g_stop) {
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline)
            break;

        const auto remaining =
                std::chrono::duration_cast<std::chrono::nanoseconds>(deadline - now);
        timespec delay {};
        delay.tv_sec = static_cast<time_t>(remaining.count() / 1000000000);
        delay.tv_nsec = static_cast<long>(remaining.count() % 1000000000);
        if (nanosleep(&delay, nullptr) != 0 && errno != EINTR)
            break;
    }
}

void usage(FILE *out)
{
    std::fprintf(out,
                 "Usage: viginity-swapd [options]\n"
                 "  --config PATH   read configuration from PATH "
                 "(default: %s)\n"
                 "  --status        print memory, swap and the next action, then exit\n"
                 "  --dry-run       log decisions without changing swap\n"
                 "  -h, --help      show this help\n",
                 viginity::swapd::kDefaultConfigPath);
}

const char *actionName(viginity::swapd::Action action)
{
    switch (action) {
    case viginity::swapd::Action::Grow:
        return "grow";
    case viginity::swapd::Action::Shrink:
        return "shrink";
    case viginity::swapd::Action::None:
        break;
    }
    return "none";
}

std::string summary(const viginity::swapd::Config &config,
                    const viginity::swapd::MemoryInfo &memory,
                    const viginity::swapd::SwapInfo &swap, std::uint64_t diskAvailable)
{
    return "RAM " + std::to_string(memory.mem_total_kb / 1024) + " MiB total, "
            + std::to_string(memory.mem_available_kb / 1024) + " MiB available; swap "
            + std::to_string(memory.swap_total_kb / 1024) + " MiB total, "
            + std::to_string(memory.swap_free_kb / 1024) + " MiB free; disk swap "
            + std::to_string(swap.disk_swap_kb / 1024) + " MiB in "
            + std::to_string(swap.disk_files) + " file(s); " + config.directory.string() + " has "
            + std::to_string(diskAvailable) + " MiB free";
}

} // namespace

int main(int argc, char **argv)
{
    viginity::swapd::Config config;
    std::filesystem::path configPath = viginity::swapd::kDefaultConfigPath;
    bool configExplicit = false;
    bool statusOnly = false;
    bool dryRun = false;

    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--config") {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "viginity-swapd: --config needs a path\n");
                return 2;
            }
            configPath = argv[++i];
            configExplicit = true;
        } else if (argument == "--status") {
            statusOnly = true;
        } else if (argument == "--dry-run") {
            dryRun = true;
        } else if (argument == "--help" || argument == "-h") {
            usage(stdout);
            return 0;
        } else {
            std::fprintf(stderr, "viginity-swapd: unknown argument: %s\n", argument.c_str());
            usage(stderr);
            return 2;
        }
    }

    std::error_code ec;
    if (std::filesystem::exists(configPath, ec)) {
        std::string error;
        const auto loaded = viginity::swapd::loadConfig(configPath, &error);
        if (!loaded) {
            std::fprintf(stderr, "viginity-swapd: %s\n", error.c_str());
            return 1;
        }
        config = *loaded;
    } else if (configExplicit) {
        std::fprintf(stderr, "viginity-swapd: cannot read %s\n", configPath.c_str());
        return 1;
    }

    viginity::swapd::Manager manager(config);

    if (statusOnly) {
        std::string error;
        const auto memory = viginity::swapd::readMemoryInfo(&error);
        if (!memory) {
            std::fprintf(stderr, "viginity-swapd: %s\n", error.c_str());
            return 1;
        }
        const auto swap = viginity::swapd::readSwapInfo(&error);
        if (!swap) {
            std::fprintf(stderr, "viginity-swapd: %s\n", error.c_str());
            return 1;
        }
        const auto available = viginity::swapd::diskAvailableMb(config.directory, &error);
        if (!available) {
            std::fprintf(stderr, "viginity-swapd: %s\n", error.c_str());
            return 1;
        }

        const auto decision = viginity::swapd::decide(config, *memory, *swap, *available);
        std::printf("%s\n", summary(config, *memory, *swap, *available).c_str());
        std::printf("next action: %s (%s)\n", actionName(decision.action),
                    decision.reason.c_str());
        return 0;
    }

    if (!dryRun && geteuid() != 0) {
        std::fprintf(stderr, "viginity-swapd: must run as root (try --status)\n");
        return 1;
    }

    std::string error;
    if (!dryRun) {
        if (!manager.prepare(&error)) {
            logMessage(error);
            return 1;
        }

        const auto swap = viginity::swapd::readSwapInfo(&error);
        if (!swap) {
            logMessage(error);
            return 1;
        }
        for (const auto &path : manager.removeStale(swap->active_paths))
            logMessage("removed stale " + path);
    }

    std::signal(SIGTERM, onSignal);
    std::signal(SIGINT, onSignal);

    logMessage("started: directory=" + config.directory.string() + " chunk="
               + std::to_string(config.chunk_mb) + " MiB min_free="
               + std::to_string(config.min_free_swap_mb) + " MiB reserve="
               + std::to_string(config.reserve_mb) + " MiB" + (dryRun ? " (dry run)" : ""));

    std::string lastReport;
    while (!g_stop) {
        std::string loopError;
        const auto memory = viginity::swapd::readMemoryInfo(&loopError);
        const auto swap = viginity::swapd::readSwapInfo(&loopError);
        const auto available =
                viginity::swapd::diskAvailableMb(config.directory, &loopError);
        if (!memory || !swap || !available) {
            const std::string message = "cannot read memory state: " + loopError;
            if (message != lastReport) {
                logMessage(message);
                lastReport = message;
            }
            sleepFor(config.interval_seconds);
            continue;
        }

        const auto decision = viginity::swapd::decide(config, *memory, *swap, *available);
        if (decision.action == viginity::swapd::Action::Grow) {
            if (dryRun) {
                const std::string message = "would grow: " + decision.reason;
                if (message != lastReport) {
                    logMessage(message);
                    lastReport = message;
                }
            } else if (manager.addChunk(&loopError)) {
                logMessage("grew: " + manager.lastPath() + " (" + decision.reason + ")");
                lastReport.clear();
            } else {
                const std::string message = "cannot grow: " + loopError;
                if (message != lastReport) {
                    logMessage(message);
                    lastReport = message;
                }
            }
        } else if (decision.action == viginity::swapd::Action::Shrink) {
            if (dryRun) {
                const std::string message = "would shrink: " + decision.reason;
                if (message != lastReport) {
                    logMessage(message);
                    lastReport = message;
                }
            } else if (manager.removeFile(decision.path, swap->active_paths, &loopError)) {
                logMessage("shrank: removed " + manager.lastPath() + " (" + decision.reason
                           + ")");
                lastReport.clear();
            } else {
                const std::string message = "cannot shrink: " + loopError;
                if (message != lastReport) {
                    logMessage(message);
                    lastReport = message;
                }
            }
        } else if (memory->swap_free_kb / 1024 < config.min_free_swap_mb) {
            // Free swap is low but it is not safe to grow. Say so once instead
            // of failing silently.
            const std::string message = "swap is low but cannot grow: " + decision.reason;
            if (message != lastReport) {
                logMessage(message);
                lastReport = message;
            }
        }

        sleepFor(config.interval_seconds);
    }

    logMessage("stopping; swapfiles stay active");
    return 0;
}
