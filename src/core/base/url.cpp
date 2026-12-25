// SPDX-License-Identifier: MIT

#include "url.h"
#include "text.h"

#include <curl/curl.h>

#include <memory>

namespace Kobold
{

Url Url::parse(std::string_view text)
{
    Url url;
    const std::unique_ptr<CURLU, decltype(&curl_url_cleanup)> handle(curl_url(), &curl_url_cleanup);
    const std::string address = Text::trimmed(text);
    if (!handle || curl_url_set(handle.get(), CURLUPART_URL, address.c_str(), CURLU_NON_SUPPORT_SCHEME | CURLU_ALLOW_SPACE) != CURLUE_OK) {
        return url;
    }
    const auto part = [&handle](CURLUPart which) {
        char *value = nullptr;
        std::string result;
        if (curl_url_get(handle.get(), which, &value, 0) == CURLUE_OK && value) {
            result = value;
        }
        curl_free(value);
        return result;
    };
    url.scheme = Text::toLower(part(CURLUPART_SCHEME));
    url.host = Text::toLower(part(CURLUPART_HOST));
    url.port = int(Text::toInteger(part(CURLUPART_PORT)).value_or(-1));
    url.path = part(CURLUPART_PATH);
    if (url.path == "/" && !address.ends_with('/')) {
        // libcurl adds the slash of an address without a path.
        url.path.clear();
    }
    url.query = part(CURLUPART_QUERY);
    url.fragment = part(CURLUPART_FRAGMENT);
    url.userInfo = part(CURLUPART_USER);
    if (const std::string password = part(CURLUPART_PASSWORD); !password.empty()) {
        url.userInfo += ':' + password;
    }
    return url;
}

std::string Url::toString() const
{
    if (!isValid()) {
        return {};
    }
    std::string text = scheme + "://";
    if (!userInfo.empty()) {
        text += userInfo + '@';
    }
    text += host;
    if (port >= 0) {
        text += ':' + std::to_string(port);
    }
    text += path;
    if (!query.empty()) {
        text += '?' + query;
    }
    if (!fragment.empty()) {
        text += '#' + fragment;
    }
    return text;
}

int Url::effectivePort() const
{
    return port >= 0 ? port : (scheme == "https" ? 443 : 80);
}

bool Url::hasSameOrigin(const Url &other) const
{
    return scheme == other.scheme && host == other.host && effectivePort() == other.effectivePort();
}

Url Url::withPath(std::string_view added) const
{
    Url url = *this;
    while (url.path.ends_with('/')) {
        url.path.pop_back();
    }
    url.path += added;
    url.query.clear();
    url.fragment.clear();
    return url;
}

UrlQuery &UrlQuery::add(std::string_view name, std::string_view value)
{
    if (!m_text.empty()) {
        m_text += '&';
    }
    m_text += Text::percentEncoded(name) + '=' + Text::percentEncoded(value);
    return *this;
}

} // namespace Kobold
