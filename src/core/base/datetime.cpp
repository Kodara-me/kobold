// SPDX-License-Identifier: MIT

#include "datetime.h"

#include <array>
#include <cstdio>
#include <ctime>

namespace Kobold
{

namespace
{
// Reads exactly count digits at the start of text and removes them.
bool takeNumber(std::string_view &text, std::size_t count, int *value)
{
    if (text.size() < count) {
        return false;
    }
    *value = 0;
    for (std::size_t i = 0; i < count; ++i) {
        if (text[i] < '0' || text[i] > '9') {
            return false;
        }
        *value = *value * 10 + (text[i] - '0');
    }
    text.remove_prefix(count);
    return true;
}

bool takeCharacter(std::string_view &text, char character)
{
    if (text.empty() || text.front() != character) {
        return false;
    }
    text.remove_prefix(1);
    return true;
}

std::optional<DateTime::Point> point(int year, int month, int day, int hour, int minute, int second, int milliseconds)
{
    using namespace std::chrono;
    const year_month_day date{std::chrono::year(year), std::chrono::month(unsigned(month)), std::chrono::day(unsigned(day))};
    if (!date.ok() || hour > 23 || minute > 59 || second > 59) {
        return std::nullopt;
    }
    return DateTime::Point(sys_days(date).time_since_epoch() + hours(hour) + minutes(minute) + seconds(second) + std::chrono::milliseconds(milliseconds));
}

std::tm fields(const DateTime &time, int *milliseconds)
{
    const std::int64_t total = time.milliseconds();
    *milliseconds = int(((total % 1000) + 1000) % 1000);
    const auto seconds = std::time_t((total - *milliseconds) / 1000);
    std::tm result{};
    gmtime_r(&seconds, &result);
    return result;
}

template<typename... Values>
std::string print(const char *format, Values... values)
{
    std::array<char, 96> buffer;
    std::snprintf(buffer.data(), buffer.size(), format, values...);
    return buffer.data();
}
}

DateTime DateTime::now()
{
    return DateTime(std::chrono::floor<std::chrono::milliseconds>(Clock::now()));
}

DateTime DateTime::fromMilliseconds(std::int64_t sinceEpoch)
{
    return DateTime(Point(std::chrono::milliseconds(sinceEpoch)));
}

DateTime DateTime::fromIso(std::string_view text)
{
    int year = 0;
    int month = 0;
    int day = 0;
    int hour = 0;
    int minute = 0;
    int second = 0;
    int milliseconds = 0;
    if (!takeNumber(text, 4, &year) || !takeCharacter(text, '-') || !takeNumber(text, 2, &month) || !takeCharacter(text, '-') || !takeNumber(text, 2, &day)) {
        return {};
    }
    if (!text.empty()) {
        if (!takeCharacter(text, 'T') && !takeCharacter(text, ' ')) {
            return {};
        }
        if (!takeNumber(text, 2, &hour) || !takeCharacter(text, ':') || !takeNumber(text, 2, &minute)) {
            return {};
        }
        if (takeCharacter(text, ':') && !takeNumber(text, 2, &second)) {
            return {};
        }
        if (takeCharacter(text, '.')) {
            int scale = 100;
            int digit = 0;
            bool any = false;
            while (takeNumber(text, 1, &digit)) {
                milliseconds += digit * scale;
                scale /= 10;
                any = true;
            }
            if (!any) {
                return {};
            }
        }
    }

    int offsetMinutes = 0;
    if (!text.empty() && !takeCharacter(text, 'Z')) {
        const int sign = text.front() == '-' ? -1 : 1;
        int offsetHours = 0;
        int minutes = 0;
        if ((!takeCharacter(text, '+') && !takeCharacter(text, '-')) || !takeNumber(text, 2, &offsetHours)) {
            return {};
        }
        takeCharacter(text, ':');
        if (!text.empty() && !takeNumber(text, 2, &minutes)) {
            return {};
        }
        offsetMinutes = sign * (offsetHours * 60 + minutes);
    }
    const auto result = point(year, month, day, hour, minute, second, milliseconds);
    return result && text.empty() ? DateTime(*result - std::chrono::minutes(offsetMinutes)) : DateTime();
}

DateTime DateTime::fromStamp(std::string_view text)
{
    std::array<int, 7> values{};
    const bool valid = takeNumber(text, 4, &values[0]) && takeNumber(text, 2, &values[1]) && takeNumber(text, 2, &values[2]) && takeCharacter(text, '-')
        && takeNumber(text, 2, &values[3]) && takeNumber(text, 2, &values[4]) && takeNumber(text, 2, &values[5]) && takeNumber(text, 3, &values[6]);
    if (!valid || !text.empty()) {
        return {};
    }
    const auto result = point(values[0], values[1], values[2], values[3], values[4], values[5], values[6]);
    return result ? DateTime(*result) : DateTime();
}

std::string DateTime::toIso() const
{
    if (!isValid()) {
        return {};
    }
    int milliseconds = 0;
    const std::tm time = fields(*this, &milliseconds);
    return print("%04d-%02d-%02dT%02d:%02d:%02dZ", time.tm_year + 1900, time.tm_mon + 1, time.tm_mday, time.tm_hour, time.tm_min, time.tm_sec);
}

std::string DateTime::toIsoWithMilliseconds() const
{
    if (!isValid()) {
        return {};
    }
    int milliseconds = 0;
    fields(*this, &milliseconds);
    std::string text = toIso();
    text.pop_back();
    return text + print(".%03dZ", milliseconds);
}

std::string DateTime::toStamp() const
{
    if (!isValid()) {
        return {};
    }
    int milliseconds = 0;
    const std::tm time = fields(*this, &milliseconds);
    return print("%04d%02d%02d-%02d%02d%02d%03d", time.tm_year + 1900, time.tm_mon + 1, time.tm_mday, time.tm_hour, time.tm_min, time.tm_sec, milliseconds);
}

std::string DateTime::toLocalText() const
{
    if (!isValid()) {
        return {};
    }
    int milliseconds = 0;
    fields(*this, &milliseconds);
    const auto seconds = std::time_t((this->milliseconds() - milliseconds) / 1000);
    std::tm local{};
    localtime_r(&seconds, &local);
    std::array<char, 128> buffer;
    const std::size_t size = std::strftime(buffer.data(), buffer.size(), "%x %H:%M", &local);
    return std::string(buffer.data(), size);
}

DateTime DateTime::plusDays(int days) const
{
    return m_point ? DateTime(*m_point + std::chrono::days(days)) : DateTime();
}

std::int64_t DateTime::secondsTo(const DateTime &other) const
{
    return (other.milliseconds() - milliseconds()) / 1000;
}

Date::Date(int year, int month, int day)
    : m_date(std::chrono::year(year), std::chrono::month(unsigned(month)), std::chrono::day(unsigned(day)))
{
}

Date Date::fromIso(std::string_view text)
{
    int year = 0;
    int month = 0;
    int day = 0;
    if (!takeNumber(text, 4, &year) || !takeCharacter(text, '-') || !takeNumber(text, 2, &month) || !takeCharacter(text, '-') || !takeNumber(text, 2, &day)) {
        return {};
    }
    const Date date(year, month, day);
    return text.empty() && date.isValid() ? date : Date();
}

std::string Date::toIso() const
{
    return isValid() ? print("%04d-%02d-%02d", year(), month(), day()) : std::string();
}

} // namespace Kobold
