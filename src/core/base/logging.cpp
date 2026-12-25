// SPDX-License-Identifier: MIT

#include "logging.h"
#include "files.h"

#include <algorithm>
#include <atomic>
#include <iostream>
#include <mutex>

namespace Kobold::Log
{

namespace
{
std::mutex s_mutex;
std::atomic_bool s_details = false;
std::function<void(const std::string &)> s_handler;

const char *nameOf(Category category)
{
    switch (category) {
    case Category::Komga:
        return "komga";
    case Category::Sync:
        return "sync";
    case Category::Convert:
        return "convert";
    case Category::Device:
        return "device";
    case Category::Progress:
        break;
    }
    return "progress";
}

bool isDetailed(const char *category)
{
    if (s_details) {
        return true;
    }
    static const StringList categories = Text::splitNonEmpty(Files::environment("KOBOLD_DEBUG"), ',');
    return std::any_of(categories.begin(), categories.end(), [category](const std::string &name) {
        return name == "all" || name == category;
    });
}
}

void write(Category category, Level level, const std::string &message)
{
    const char *const name = nameOf(category);
    const std::string line = std::string("kobold.") + name + ": " + message;
    const std::lock_guard lock(s_mutex);
    if (s_handler) {
        s_handler(line);
    } else if (level != Level::Debug || isDetailed(name)) {
        std::cerr << line << '\n';
    }
}

void showDetails()
{
    s_details = true;
}

void setHandler(std::function<void(const std::string &)> handler)
{
    const std::lock_guard lock(s_mutex);
    s_handler = std::move(handler);
}

} // namespace Kobold::Log
