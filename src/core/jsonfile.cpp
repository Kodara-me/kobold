// SPDX-License-Identifier: MIT

#include "jsonfile.h"
#include "base/files.h"
#include "base/i18n.h"

namespace Kobold
{

JsonFileReadResult readJsonObjectFile(const std::string &filePath)
{
    JsonFileReadResult result;
    if (!Files::exists(filePath)) {
        result.status = JsonFileReadResult::Status::Missing;
        return result;
    }
    const auto content = Files::read(filePath);
    if (!content) {
        result.errorString = i18n("cannot read %1: %2", filePath, Files::lastError());
        return result;
    }

    JsonParsed parsed = parseJson(*content);
    if (!parsed.value) {
        result.errorString = i18n("invalid JSON in %1 at offset %2: %3", filePath, parsed.offset, parsed.error);
        return result;
    }
    if (!parsed.value->is_object()) {
        result.errorString = i18n("invalid content in %1: expected a JSON object", filePath);
        return result;
    }

    result.status = JsonFileReadResult::Status::Ok;
    result.object = std::move(*parsed.value);
    return result;
}

bool writeJsonObjectFile(const std::string &filePath, const Json &object, std::string *errorString)
{
    const std::string directory = Files::parentOf(filePath);
    if (!Files::createFolders(directory)) {
        *errorString = i18n("cannot create directory %1", directory);
        return false;
    }
    if (!Files::writeAtomically(filePath, toIndentedJson(object))) {
        *errorString = i18n("cannot write %1: %2", filePath, Files::lastError());
        return false;
    }
    return true;
}

} // namespace Kobold
