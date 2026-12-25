// SPDX-License-Identifier: MIT

#include "json.h"

#include <cmath>

namespace Kobold
{

namespace JsonValue
{

const Json &member(const Json &object, const char *name)
{
    static const Json none;
    if (!object.is_object()) {
        return none;
    }
    const auto found = object.find(name);
    return found == object.end() ? none : *found;
}

bool has(const Json &object, const char *name)
{
    return object.is_object() && object.contains(name);
}

std::string text(const Json &object, const char *name, const std::string &otherwise)
{
    const Json &value = member(object, name);
    return value.is_string() ? value.get_ref<const std::string &>() : otherwise;
}

std::int64_t integer(const Json &object, const char *name, std::int64_t otherwise)
{
    const Json &value = member(object, name);
    if (value.is_number_integer()) {
        return value.get<std::int64_t>();
    }
    if (value.is_number_float()) {
        const double number = value.get<double>();
        if (std::abs(number) < 9e15 && std::trunc(number) == number) {
            return std::int64_t(number);
        }
    }
    return otherwise;
}

double number(const Json &object, const char *name, double otherwise)
{
    const Json &value = member(object, name);
    return value.is_number() ? value.get<double>() : otherwise;
}

bool boolean(const Json &object, const char *name, bool otherwise)
{
    const Json &value = member(object, name);
    return value.is_boolean() ? value.get<bool>() : otherwise;
}

const Json &array(const Json &object, const char *name)
{
    return asArray(member(object, name));
}

const Json &object(const Json &object, const char *name)
{
    return asObject(member(object, name));
}

StringList texts(const Json &object, const char *name)
{
    StringList result;
    for (const Json &value : array(object, name)) {
        if (value.is_string()) {
            result.push_back(value.get<std::string>());
        }
    }
    return result;
}

std::string asText(const Json &value)
{
    return value.is_string() ? value.get<std::string>() : std::string();
}

const Json &asArray(const Json &value)
{
    static const Json none = Json::array();
    return value.is_array() ? value : none;
}

const Json &asObject(const Json &value)
{
    static const Json none = Json::object();
    return value.is_object() ? value : none;
}

Json fromNumber(double value)
{
    if (std::abs(value) < 9e15 && std::trunc(value) == value) {
        return std::int64_t(value);
    }
    return value;
}

} // namespace JsonValue

JsonParsed parseJson(const std::string &text)
{
    JsonParsed result;
    try {
        result.value = Json::parse(text);
    } catch (const Json::parse_error &error) {
        result.offset = error.byte > 0 ? error.byte - 1 : 0;
        // "[json.exception.parse_error.101] parse error at line 1, column 2: <reason>"
        const std::string reason = error.what();
        const std::size_t start = reason.find(": ");
        result.error = Text::validUtf8(start == std::string::npos ? reason : reason.substr(start + 2));
    }
    return result;
}

std::string toCompactJson(const Json &value)
{
    return value.dump(-1, ' ', false, Json::error_handler_t::replace);
}

std::string toIndentedJson(const Json &value)
{
    return value.dump(4, ' ', false, Json::error_handler_t::replace) + '\n';
}

} // namespace Kobold
