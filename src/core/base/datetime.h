// SPDX-License-Identifier: MIT

#pragma once

#include <chrono>
#include <compare>
#include <optional>
#include <string>
#include <string_view>

namespace Kobold
{

// A point in time to the millisecond, in UTC, or no time at all.
class DateTime
{
public:
    using Clock = std::chrono::system_clock;
    using Point = std::chrono::sys_time<std::chrono::milliseconds>;

    DateTime() = default;
    explicit DateTime(Point point)
        : m_point(point)
    {
    }

    static DateTime now();
    static DateTime fromMilliseconds(std::int64_t sinceEpoch);
    // "2026-09-01T10:00:00.000Z", with or without milliseconds and offset; a time without an
    // offset is in UTC. Not valid when the text is something else.
    static DateTime fromIso(std::string_view text);
    // "20260901-100000000".
    static DateTime fromStamp(std::string_view text);

    bool isValid() const
    {
        return m_point.has_value();
    }
    std::int64_t milliseconds() const
    {
        return m_point ? m_point->time_since_epoch().count() : 0;
    }

    // "2026-09-01T10:00:00Z"; empty when not valid.
    std::string toIso() const;
    // "2026-09-01T10:00:00.000Z".
    std::string toIsoWithMilliseconds() const;
    std::string toStamp() const;
    // Local time in the short form of the user's language.
    std::string toLocalText() const;

    DateTime plusDays(int days) const;
    // Seconds from this time to other.
    std::int64_t secondsTo(const DateTime &other) const;

    auto operator<=>(const DateTime &other) const = default;

private:
    std::optional<Point> m_point;
};

// A calendar date, or none.
class Date
{
public:
    Date() = default;
    Date(int year, int month, int day);

    // "2026-09-01".
    static Date fromIso(std::string_view text);

    bool isValid() const
    {
        return m_date.ok();
    }
    int year() const
    {
        return int(m_date.year());
    }
    int month() const
    {
        return int(unsigned(m_date.month()));
    }
    int day() const
    {
        return int(unsigned(m_date.day()));
    }
    // Empty when not valid.
    std::string toIso() const;

    bool operator==(const Date &other) const = default;

private:
    std::chrono::year_month_day m_date{std::chrono::year(0), std::chrono::month(0), std::chrono::day(0)};
};

} // namespace Kobold
