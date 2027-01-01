// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef VIGINITY_PICTURE_PICTURE_READER_H_
#define VIGINITY_PICTURE_PICTURE_READER_H_

#include <string>

#include "base/geometry.h"
#include "ui/bitmap.h"

namespace viginity::picture {

// The picture at `path`, scaled to cover `target`. Empty when the file
// cannot be read.
ui::Bitmap readCovering(const std::string &path, const base::Size &target);

// The PNG data without its content credentials chunk (caBX): a manifest that
// says who made the picture and what was done to it. The decoder refuses
// such a file, so the chunk is dropped and the picture read from a copy.
// Empty when there is no such chunk to drop.
std::string withoutContentCredentials(const std::string &data);

} // namespace viginity::picture

#endif // VIGINITY_PICTURE_PICTURE_READER_H_
