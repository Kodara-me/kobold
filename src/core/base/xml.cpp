// SPDX-License-Identifier: MIT

#include "xml.h"
#include "text.h"

#include <libxml/HTMLparser.h>
#include <libxml/xmlreader.h>

#include <algorithm>
#include <array>
#include <limits>
#include <memory>
#include <string_view>

namespace Kobold
{

namespace
{
std::string fromXml(const xmlChar *text)
{
    return text ? reinterpret_cast<const char *>(text) : "";
}

bool isBlock(std::string_view name)
{
    static constexpr std::array<std::string_view, 18> Names{"address", "article", "blockquote", "br", "dd", "div", "dt", "h1", "h2",
                                                            "h3",      "h4",      "h5",         "h6", "hr", "li",  "p",  "tr", "ul"};
    return std::find(Names.begin(), Names.end(), name) != Names.end();
}

// Ends the current line, unless it is empty.
void endLine(std::string &text)
{
    while (text.ends_with(' ')) {
        text.pop_back();
    }
    if (!text.empty() && !text.ends_with('\n')) {
        text += '\n';
    }
}

void collectText(const xmlNode *node, std::string &text, int depth)
{
    // Deeper than any page someone wrote.
    if (depth > 200) {
        return;
    }
    for (; node; node = node->next) {
        if (node->type == XML_TEXT_NODE || node->type == XML_CDATA_SECTION_NODE) {
            for (const char character : fromXml(node->content)) {
                const bool space = character == ' ' || character == '\n' || character == '\t' || character == '\r';
                if (!space) {
                    text += character;
                } else if (!text.empty() && !text.ends_with(' ') && !text.ends_with('\n')) {
                    text += ' ';
                }
            }
            continue;
        }
        if (node->type != XML_ELEMENT_NODE) {
            continue;
        }
        const std::string name = fromXml(node->name);
        if (name == "script" || name == "style" || name == "head") {
            continue;
        }
        if (isBlock(name)) {
            endLine(text);
        }
        collectText(node->children, text, depth + 1);
        if (isBlock(name) && name != "br") {
            endLine(text);
        }
    }
}
}

std::string XmlElement::attribute(const std::string &attributeName) const
{
    const auto found = attributes.find(attributeName);
    return found == attributes.end() ? std::string() : found->second;
}

std::vector<XmlElement> readXml(const std::string &document)
{
    std::vector<XmlElement> elements;
    if (document.empty() || document.size() > std::size_t(std::numeric_limits<int>::max())) {
        return elements;
    }
    const std::unique_ptr<xmlTextReader, decltype(&xmlFreeTextReader)> reader(
        xmlReaderForMemory(document.data(), int(document.size()), nullptr, nullptr, XML_PARSE_NONET | XML_PARSE_NOERROR | XML_PARSE_NOWARNING),
        &xmlFreeTextReader);
    if (!reader) {
        return elements;
    }
    // The elements the reader is in, by their index.
    std::vector<std::size_t> open;
    while (xmlTextReaderRead(reader.get()) == 1) {
        switch (xmlTextReaderNodeType(reader.get())) {
        case XML_READER_TYPE_ELEMENT: {
            const bool isEmpty = xmlTextReaderIsEmptyElement(reader.get()) == 1;
            XmlElement element;
            element.name = fromXml(xmlTextReaderConstLocalName(reader.get()));
            while (xmlTextReaderMoveToNextAttribute(reader.get()) == 1) {
                element.attributes[fromXml(xmlTextReaderConstName(reader.get()))] = fromXml(xmlTextReaderConstValue(reader.get()));
            }
            elements.push_back(std::move(element));
            if (!isEmpty) {
                open.push_back(elements.size() - 1);
            }
            break;
        }
        case XML_READER_TYPE_END_ELEMENT:
            if (!open.empty()) {
                open.pop_back();
            }
            break;
        case XML_READER_TYPE_TEXT:
        case XML_READER_TYPE_CDATA:
        case XML_READER_TYPE_SIGNIFICANT_WHITESPACE:
            // The containers of a whole document do not need the text of everything they hold.
            for (std::size_t i = open.size(); i > 0 && open.size() - i < 8; --i) {
                elements[open[i - 1]].text += fromXml(xmlTextReaderConstValue(reader.get()));
            }
            break;
        default:
            break;
        }
    }
    return elements;
}

std::string textOfHtml(const std::string &html)
{
    if (html.empty() || html.size() > std::size_t(std::numeric_limits<int>::max())) {
        return {};
    }
    const std::string document = Text::validUtf8(html);
    const std::unique_ptr<xmlDoc, decltype(&xmlFreeDoc)> parsed(
        htmlReadMemory(document.data(), int(document.size()), nullptr, "UTF-8", HTML_PARSE_RECOVER | HTML_PARSE_NONET | HTML_PARSE_NOERROR | HTML_PARSE_NOWARNING),
        &xmlFreeDoc);
    std::string text;
    if (parsed) {
        collectText(xmlDocGetRootElement(parsed.get()), text, 0);
    }
    return Text::trimmed(text);
}

std::string escapedXml(const std::string &text)
{
    std::string result;
    for (const char character : text) {
        switch (character) {
        case '&':
            result += "&amp;";
            break;
        case '<':
            result += "&lt;";
            break;
        case '>':
            result += "&gt;";
            break;
        case '"':
            result += "&quot;";
            break;
        default:
            result += character;
        }
    }
    return result;
}

} // namespace Kobold
