// Copyright 2026 sanjaim89 <sanjaim89@users.noreply.codeberg.org>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "swapd/swapd_config.h"

#include <charconv>
#include <fstream>
#include <sstream>
#include <string_view>

namespace viginity::swapd {

namespace {

std::string_view trim(std::string_view text)
{
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t' || text.front() == '\r'))
        text.remove_prefix(1);
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r'))
        text.remove_suffix(1);
    return text;
}

bool parseUnsigned(std::string_view text, std::uint64_t &value)
{
    if (text.empty())
        return false;
    const auto *begin = text.data();
    const auto *end = begin + text.size();
    const auto result = std::from_chars(begin, end, value);
    return result.ec == std::errc() && result.ptr == end;
}

bool parseSigned(std::string_view text, int &value)
{
    if (text.empty())
        return false;
    const auto *begin = text.data();
    const auto *end = begin + text.size();
    const auto result = std::from_chars(begin, end, value);
    return result.ec == std::errc() && result.ptr == end;
}

bool fail(std::string *error, std::size_t line, const std::string &message)
{
    if (error)
        *error = "line " + std::to_string(line) + ": " + message;
    return false;
}

} // namespace

std::optional<Config> parseConfig(std::istream &input, std::string *error)
{
    Config config;
    std::string line;
    std::size_t lineNumber = 0;

    while (std::getline(input, line)) {
        ++lineNumber;
        std::string_view view = trim(line);
        if (view.empty() || view.front() == '#')
            continue;

        const auto equals = view.find('=');
        if (equals == std::string_view::npos) {
            fail(error, lineNumber, "expected key=value");
            return std::nullopt;
        }

        const std::string key(trim(view.substr(0, equals)));
        const std::string_view value = trim(view.substr(equals + 1));
        std::uint64_t number = 0;

        if (key == "directory") {
            if (value.empty()) {
                fail(error, lineNumber, "directory cannot be empty");
                return std::nullopt;
            }
            config.directory = std::string(value);
        } else if (key == "chunk_mb") {
            if (!parseUnsigned(value, number) || number < 64 || number > 1048576) {
                fail(error, lineNumber, "chunk_mb must be between 64 and 1048576");
                return std::nullopt;
            }
            config.chunk_mb = number;
        } else if (key == "min_free_swap_mb") {
            if (!parseUnsigned(value, number) || number < 128 || number > 1048576) {
                fail(error, lineNumber, "min_free_swap_mb must be between 128 and 1048576");
                return std::nullopt;
            }
            config.min_free_swap_mb = number;
        } else if (key == "shrink_free_swap_mb") {
            if (!parseUnsigned(value, number) || number > 1048576) {
                fail(error, lineNumber, "shrink_free_swap_mb must be at most 1048576");
                return std::nullopt;
            }
            config.shrink_free_swap_mb = number;
        } else if (key == "reserve_mb") {
            if (!parseUnsigned(value, number) || number < 1024 || number > 1048576) {
                fail(error, lineNumber, "reserve_mb must be between 1024 and 1048576");
                return std::nullopt;
            }
            config.reserve_mb = number;
        } else if (key == "interval_seconds") {
            if (!parseUnsigned(value, number) || number < 1 || number > 3600) {
                fail(error, lineNumber, "interval_seconds must be between 1 and 3600");
                return std::nullopt;
            }
            config.interval_seconds = number;
        } else if (key == "priority") {
            int priority = 0;
            if (!parseSigned(value, priority) || priority < 0 || priority > 32767) {
                fail(error, lineNumber, "priority must be between 0 and 32767");
                return std::nullopt;
            }
            config.priority = priority;
        } else {
            fail(error, lineNumber, "unknown key: " + key);
            return std::nullopt;
        }
    }

    if (error)
        error->clear();
    return config;
}

std::optional<Config> loadConfig(const std::filesystem::path &path, std::string *error)
{
    std::ifstream input(path);
    if (!input) {
        if (error)
            *error = "cannot open " + path.string();
        return std::nullopt;
    }
    return parseConfig(input, error);
}

} // namespace viginity::swapd
