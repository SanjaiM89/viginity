// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "picture/picture_reader.h"

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <optional>
#include <sys/stat.h>

#include "base/file.h"
#include "base/paths.h"

namespace viginity::picture {

namespace {

// A PNG's first eight bytes.
const char kSignature[8] = {'\x89', 'P', 'N', 'G', '\r', '\n', '\x1a', '\n'};

// The directory the copies are made in, made when it is not there yet.
bool makeDirectory(const std::string &path)
{
    if (::mkdir(path.c_str(), 0700) == 0 || errno == EEXIST)
        return true;
    return false;
}

} // namespace

std::string withoutContentCredentials(const std::string &data)
{
    if (data.size() < sizeof(kSignature) || std::memcmp(data.data(), kSignature, sizeof(kSignature)) != 0)
        return {};

    std::string out(data.data(), sizeof(kSignature));
    size_t offset = sizeof(kSignature);
    bool dropped = false;
    while (data.size() - offset >= 12) {
        // A chunk's length comes before its name, most significant byte first.
        const uint32_t length = (uint32_t(uint8_t(data[offset])) << 24)
                | (uint32_t(uint8_t(data[offset + 1])) << 16)
                | (uint32_t(uint8_t(data[offset + 2])) << 8) | uint32_t(uint8_t(data[offset + 3]));
        if (length > data.size() - offset - 12)
            return {}; // Broken: nothing to salvage.
        const std::string type(data, offset + 4, 4);
        const size_t total = 12 + size_t(length);
        if (type == "caBX")
            dropped = true;
        else
            out.append(data, offset, total);
        offset += total;
        if (type == "IEND")
            break;
    }
    return dropped ? out : std::string();
}

ui::Bitmap readCovering(const std::string &path, const base::Size &target)
{
    ui::Bitmap image = ui::Bitmap::decodeFile(path, target, ui::Bitmap::Scaling::Cover, true);
    if (!image.isNull())
        return image;

    // A picture the decoder will not read is no picture: a PNG with a content
    // credentials chunk is read without it.
    const std::optional<std::string> data = base::file::read(path);
    if (!data)
        return {};
    const std::string stripped = withoutContentCredentials(*data);
    if (stripped.empty())
        return {};

    const std::string directory = base::paths::cacheHome() + "/viginity";
    if (!makeDirectory(directory))
        return {};
    // The copy goes away with the file that holds it.
    base::file::TemporaryFile temporary(directory, "picture");
    if (!temporary.isValid() || !temporary.write(stripped))
        return {};
    return ui::Bitmap::decodeFile(temporary.path(), target, ui::Bitmap::Scaling::Cover, true);
}

} // namespace viginity::picture
