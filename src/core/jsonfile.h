// SPDX-License-Identifier: MIT

#pragma once

#include "base/json.h"

#include <string>

namespace Kobold
{

struct JsonFileReadResult {
    enum class Status {
        Ok,
        Missing,
        Error,
    };

    Status status = Status::Error;
    Json object;
    std::string errorString;
};

// Reads a file whose top-level JSON value must be an object.
JsonFileReadResult readJsonObjectFile(const std::string &filePath);

// Writes atomically, creating the parent directory if needed.
bool writeJsonObjectFile(const std::string &filePath, const Json &object, std::string *errorString);

} // namespace Kobold
