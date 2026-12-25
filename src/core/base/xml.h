// SPDX-License-Identifier: MIT

#pragma once

#include <map>
#include <string>
#include <vector>

namespace Kobold
{

struct XmlElement {
    // Without its prefix.
    std::string name;
    // By name with its prefix, as in the document: "opf:scheme".
    std::map<std::string, std::string> attributes;
    // The text inside, the one of its children included.
    std::string text;

    std::string attribute(const std::string &attributeName) const;
};

// The elements of a document in the order they start; what comes before an error when it is
// damaged. Nothing outside the document is ever read: no network, no external entities.
std::vector<XmlElement> readXml(const std::string &document);

// What a reader sees of a piece of HTML: a line per paragraph, white space collapsed.
std::string textOfHtml(const std::string &html);

// "&" and what else has a meaning in XML and in a quoted attribute.
std::string escapedXml(const std::string &text);

} // namespace Kobold
