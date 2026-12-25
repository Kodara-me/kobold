// SPDX-License-Identifier: MIT

#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Kobold
{

// The parts of an http(s) address, as they are written: nothing is decoded.
struct Url {
    std::string scheme;
    std::string userInfo;
    std::string host;
    // -1 when the address has none.
    int port = -1;
    std::string path;
    std::string query;
    std::string fragment;

    // Scheme and host in lower case. Not valid when the text is not an address.
    static Url parse(std::string_view text);

    bool isValid() const
    {
        return !scheme.empty() && !host.empty();
    }
    std::string toString() const;
    // With the default port of the scheme when there is none.
    int effectivePort() const;
    bool hasSameOrigin(const Url &other) const;
    // path added to the path of this address, without query or fragment.
    Url withPath(std::string_view added) const;

    bool operator==(const Url &other) const = default;
};

// The parameters of an address, encoded.
class UrlQuery
{
public:
    UrlQuery &add(std::string_view name, std::string_view value);
    const std::string &toString() const
    {
        return m_text;
    }

private:
    std::string m_text;
};

} // namespace Kobold
