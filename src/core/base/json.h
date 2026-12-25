// SPDX-License-Identifier: MIT

#pragma once

#include "text.h"

// Implicit conversions make std::optional<Json> ambiguous with some builds of the library.
#define JSON_USE_IMPLICIT_CONVERSIONS 0
#include <nlohmann/json.hpp>

#include <optional>
#include <string>

namespace Kobold
{

using Json = nlohmann::json;

// Reads JSON written by others without ever throwing: a missing member or one of another type is
// the default value, as if it were not there.
namespace JsonValue
{

const Json &member(const Json &object, const char *name);
bool has(const Json &object, const char *name);
std::string text(const Json &object, const char *name, const std::string &otherwise = {});
std::int64_t integer(const Json &object, const char *name, std::int64_t otherwise = 0);
double number(const Json &object, const char *name, double otherwise = 0);
bool boolean(const Json &object, const char *name, bool otherwise = false);
// An empty array or object when the member is something else.
const Json &array(const Json &object, const char *name);
const Json &object(const Json &object, const char *name);
// The texts of an array; the other values are left out.
StringList texts(const Json &object, const char *name);

std::string asText(const Json &value);
// value itself, or an empty array or object when it is something else.
const Json &asArray(const Json &value);
const Json &asObject(const Json &value);
// A whole number stays one: 3 instead of 3.0.
Json fromNumber(double value);

} // namespace JsonValue

struct JsonParsed {
    std::optional<Json> value;
    // Set when the text is not JSON.
    std::string error;
    std::size_t offset = 0;
};
JsonParsed parseJson(const std::string &text);

// On one line, or indented for a file a person may read.
std::string toCompactJson(const Json &value);
std::string toIndentedJson(const Json &value);

} // namespace Kobold
