// SPDX-License-Identifier: MIT

#pragma once

#include "text.h"

#include <concepts>
#include <string>
#include <string_view>
#include <vector>

// Translated text, from the gettext catalog "kobold" (SPEC-I18N.md). The arguments replace %1, %2, …
// in any order, so that a translation can move them.
namespace Kobold
{

namespace I18n
{

inline constexpr const char *Domain = "kobold";

// Sets the locale and the catalog's folder. Call it once, before any translated text.
void setup();

// The build tree has its own catalogs and icons, so that a program can be tried without installing it.
bool runsFromBuildTree();

// The translation of text, or text itself; context may be null.
std::string translated(const char *context, const char *text);
std::string translatedPlural(const char *context, const char *singular, const char *plural, long long count);

// text with %1, %2, … replaced by the arguments; an argument is never searched for placeholders.
std::string substituted(std::string_view text, const std::vector<std::string> &arguments);

inline std::string argument(const std::string &value)
{
    return value;
}

inline std::string argument(const char *value)
{
    return value;
}

template<std::integral T>
std::string argument(T value)
{
    return std::to_string(value);
}

inline std::string argument(double value)
{
    return Text::localNumber(value);
}

} // namespace I18n

template<typename... Arguments>
std::string i18n(const char *text, const Arguments &...arguments)
{
    return I18n::substituted(I18n::translated(nullptr, text), {I18n::argument(arguments)...});
}

template<typename... Arguments>
std::string i18nc(const char *context, const char *text, const Arguments &...arguments)
{
    return I18n::substituted(I18n::translated(context, text), {I18n::argument(arguments)...});
}

// The first argument, %1, is the count that selects the form.
template<std::integral Count, typename... Arguments>
std::string i18np(const char *singular, const char *plural, Count count, const Arguments &...arguments)
{
    return I18n::substituted(I18n::translatedPlural(nullptr, singular, plural, count), {I18n::argument(count), I18n::argument(arguments)...});
}

template<std::integral Count, typename... Arguments>
std::string i18ncp(const char *context, const char *singular, const char *plural, Count count, const Arguments &...arguments)
{
    return I18n::substituted(I18n::translatedPlural(context, singular, plural, count), {I18n::argument(count), I18n::argument(arguments)...});
}

// "%1 of %2" with untranslated text.
template<typename... Arguments>
std::string formatted(std::string_view text, const Arguments &...arguments)
{
    return I18n::substituted(text, {I18n::argument(arguments)...});
}

} // namespace Kobold
