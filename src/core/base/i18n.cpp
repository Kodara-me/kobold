// SPDX-License-Identifier: MIT

#include "i18n.h"

#include <langinfo.h>
#include <libintl.h>

#include <clocale>
#include <filesystem>

namespace Kobold::I18n
{

namespace
{
// The build tree has its own catalogs, so that a program can be tried without installing it.
std::string catalogFolder()
{
    std::error_code error;
    const std::filesystem::path program = std::filesystem::read_symlink("/proc/self/exe", error);
    if (!error && std::filesystem::equivalent(program.parent_path(), KOBOLD_BUILD_DIR "/bin", error) && !error) {
        return KOBOLD_BUILD_DIR "/locale";
    }
    return KOBOLD_LOCALE_DIR;
}
}

void setup()
{
    std::setlocale(LC_ALL, "");
    // Names of files are UTF-8 whatever the locale, the plain C one included.
    if (std::string_view(nl_langinfo(CODESET)) != "UTF-8") {
        std::setlocale(LC_CTYPE, "C.UTF-8");
    }
    bindtextdomain(Domain, catalogFolder().c_str());
    bind_textdomain_codeset(Domain, "UTF-8");
    textdomain(Domain);
}

std::string translated(const char *context, const char *text)
{
    if (!context) {
        return *text ? dgettext(Domain, text) : "";
    }
    // How gettext stores a message with a context.
    const std::string key = std::string(context) + '\004' + text;
    const char *const translation = dgettext(Domain, key.c_str());
    return translation == key.c_str() ? text : translation;
}

std::string translatedPlural(const char *context, const char *singular, const char *plural, long long count)
{
    const auto number = static_cast<unsigned long>(count < 0 ? -count : count);
    if (!context) {
        return dngettext(Domain, singular, plural, number);
    }
    const std::string key = std::string(context) + '\004' + singular;
    const char *const translation = dngettext(Domain, key.c_str(), plural, number);
    return translation == key.c_str() ? singular : translation;
}

std::string substituted(std::string_view text, const std::vector<std::string> &arguments)
{
    std::string result;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%' && i + 1 < text.size() && text[i + 1] >= '1' && text[i + 1] <= '9') {
            const std::size_t index = std::size_t(text[i + 1] - '1');
            if (index < arguments.size()) {
                result += arguments[index];
                ++i;
                continue;
            }
        }
        result += text[i];
    }
    return result;
}

} // namespace Kobold::I18n
