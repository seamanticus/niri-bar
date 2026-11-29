#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "config/json.hpp"
#include "format.hpp"
#include "modules/modules.hpp"

// The clock's {calendar}, laid out the way Waybar's clock.cpp lays it out: month or year
// mode, mode-mon-col columns, week numbers left or right, the months / weekdays / days /
// weeks / today formats. Dates are proleptic Gregorian civil dates in plain integers; names
// are the C locale's, which is what the bar formats in.
namespace nbar::modules {

struct Date {
  std::int32_t year;
  std::int32_t month;  // 1..12
  std::int32_t day;    // 1..31
  friend constexpr bool operator==(Date, Date) = default;
};

// Days since 1970-01-01 (Howard Hinnant's days_from_civil), and back.
[[nodiscard]] constexpr std::int64_t days_from_civil(Date d) {
  const std::int64_t y = d.year - (d.month <= 2);
  const std::int64_t era = (y >= 0 ? y : y - 399) / 400;
  const std::int64_t yoe = y - era * 400;
  const std::int64_t doy = (153 * (d.month + (d.month > 2 ? -3 : 9)) + 2) / 5 + d.day - 1;
  const std::int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

[[nodiscard]] constexpr Date civil_from_days(std::int64_t z) {
  z += 719468;
  const std::int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const std::int64_t doe = z - era * 146097;
  const std::int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const std::int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const std::int64_t mp = (5 * doy + 2) / 153;
  const auto day = static_cast<std::int32_t>(doy - (153 * mp + 2) / 5 + 1);
  const auto month = static_cast<std::int32_t>(mp < 10 ? mp + 3 : mp - 9);
  return {static_cast<std::int32_t>(yoe + era * 400 + (month <= 2)), month, day};
}

// 0 Sunday .. 6 Saturday.
[[nodiscard]] constexpr std::int32_t weekday_of(Date d) {
  const auto z = days_from_civil(d);
  return static_cast<std::int32_t>(z >= -4 ? (z + 4) % 7 : (z + 5) % 7 + 6);
}

[[nodiscard]] constexpr std::int32_t days_in_month(std::int32_t year, std::int32_t month) {
  constexpr std::array<std::int32_t, 12> d{31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
  return month == 2 && leap ? 29 : d[static_cast<std::size_t>(month - 1)];
}

// Months later (negative: earlier), keeping the day only to validate it (the calendar shows months).
[[nodiscard]] constexpr Date add_months(Date d, std::int32_t n) {
  const std::int64_t m = std::int64_t{d.year} * 12 + (d.month - 1) + n;
  const auto year = static_cast<std::int32_t>(m >= 0 ? m / 12 : -((-m + 11) / 12));
  const auto month = static_cast<std::int32_t>(m - std::int64_t{year} * 12 + 1);
  return {year, month, std::min(d.day, days_in_month(year, month))};
}

enum class WeekNumbering : std::uint8_t { iso, monday, sunday };

// ISO 8601 week (%V), or the week of the year starting on Monday (%W) or Sunday (%U).
[[nodiscard]] constexpr std::int32_t week_number(Date d, WeekNumbering n) {
  const auto z = days_from_civil(d);
  const auto doy = static_cast<std::int32_t>(z - days_from_civil({d.year, 1, 1}));
  const auto wd = weekday_of(d);
  if (n == WeekNumbering::sunday) return (doy + 7 - wd) / 7;
  const auto monday_based = (wd + 6) % 7;  // 0 Monday
  if (n == WeekNumbering::monday) return (doy + 7 - monday_based) / 7;
  // ISO: the week holding this week's Thursday, counted in that Thursday's year.
  const auto thursday = civil_from_days(z - monday_based + 3);
  const auto t_doy = days_from_civil(thursday) - days_from_civil({thursday.year, 1, 1});
  return static_cast<std::int32_t>(t_doy / 7 + 1);
}

enum class CalendarMode : std::uint8_t { month, year };
enum class WeeksPos : std::uint8_t { hidden, left, right };

struct CalendarFormats {
  std::string months = "{}", weekdays = "{}", days = "{}", today = "{}", weeks = "";  // weeks empty: plain number
};

struct CalendarOptions {
  CalendarMode mode = CalendarMode::month;
  std::int32_t columns = 1;  // months per row in year mode: 1, 2, 3, 4, 6 or 12
  WeeksPos weeks_pos = WeeksPos::hidden;
  WeekNumbering numbering = WeekNumbering::monday;
  std::int32_t first_weekday = 1;  // 0 Sunday .. 6 Saturday
  CalendarFormats formats = {};
};

namespace detail {

constexpr std::array<std::string_view, 12> month_names{"January", "February", "March",     "April",   "May",      "June",
                                                       "July",    "August",   "September", "October", "November", "December"};
constexpr std::array<std::string_view, 7> weekday_names{"Su", "Mo", "Tu", "We", "Th", "Fr", "Sa"};

[[nodiscard]] constexpr std::string number(std::int64_t v, std::size_t width, char pad) {
  std::string s;
  bool negative = v < 0;
  for (auto u = negative ? -v : v;; u /= 10) {
    s.insert(s.begin(), static_cast<char>('0' + u % 10));
    if (u < 10) break;
  }
  if (negative) s.insert(s.begin(), '-');
  while (s.size() < width) s.insert(s.begin(), pad);
  return s;
}

// One format with {} replaced by text (Waybar formats each with fmt; braces are the only field).
[[nodiscard]] constexpr std::string fill(std::string_view fmt, std::string_view text) {
  const auto t = format::Template::parse(fmt);
  if (!t) return std::string{text};
  return t->render([&](std::string_view) { return format::Arg{std::string{text}}; },
                   [](const std::string&) { return std::string{}; });
}

// Rows of one month: title, weekday names, then each week. today marks a day as "{today}".
[[nodiscard]] constexpr std::vector<std::string> month_lines(std::int32_t year, std::int32_t month,
                                                             std::optional<std::int32_t> today, std::int32_t first) {
  std::vector<std::string> out;
  out.push_back(std::string{month_names[static_cast<std::size_t>(month - 1)]} + " " + number(year, 0, ' '));
  std::string names;
  for (std::int32_t i = 0; i < 7; ++i) {
    if (i) names.push_back(' ');
    names += weekday_names[static_cast<std::size_t>((first + i) % 7)];
  }
  out.push_back(names);
  const auto lead = (weekday_of({year, month, 1}) - first + 7) % 7;
  const auto last = days_in_month(year, month);
  std::string line(static_cast<std::size_t>(lead * 3), ' ');
  std::int32_t col = lead;
  bool first_on_line = true;
  for (std::int32_t d = 1; d <= last; ++d) {
    if (!first_on_line) line.push_back(' ');
    first_on_line = false;
    line += today == d ? std::string{"{today}"} : number(d, 2, ' ');
    if (++col == 7 || d == last) {
      if (col < 7) line += std::string(static_cast<std::size_t>((7 - col) * 3), ' ');
      out.push_back(std::move(line));
      line.clear();
      col = 0;
      first_on_line = true;
    }
  }
  return out;
}

}  // namespace detail

// The calendar text for `shown` (the month, or the year, it centres on) with `today` marked.
// Waybar's month column is 20 characters wide; week numbers add their own width.
[[nodiscard]] constexpr std::string calendar(Date shown, Date today, const CalendarOptions& o) {
  const bool year_mode = o.mode == CalendarMode::year;
  const std::int32_t columns = year_mode ? o.columns : 1;
  const std::int32_t rows = year_mode ? 12 / columns : 1;
  const auto week_text = [&](Date first_of_line) {
    const auto n = detail::number(week_number(first_of_line, o.numbering), 2, '0');
    return o.formats.weeks.empty() ? n : detail::fill(o.formats.weeks, n);
  };
  // Waybar's cldWnLen_: two digits and a space, plus the weeks format's visible text
  // outside its {} ("W{}" adds 1).
  std::size_t week_width = 0;
  if (o.weeks_pos != WeeksPos::hidden) {
    week_width = 3;
    const auto visible = markup_to_text(o.formats.weeks);
    for (std::size_t i = 0; i < visible.size(); ++i) {
      if (visible[i] == '{') {
        const auto close = visible.find('}', i);
        if (close == visible.npos) break;
        i = close;
        continue;
      }
      week_width += (static_cast<unsigned char>(visible[i]) & 0xC0) != 0x80;
    }
  }
  std::string out;
  const std::string pads(week_width, ' ');
  for (std::int32_t row = 0; row < rows; ++row) {
    std::vector<std::vector<std::string>> months;
    std::vector<std::pair<std::int32_t, std::int32_t>> which;
    for (std::int32_t col = 0; col < columns; ++col) {
      const std::int32_t m = year_mode ? row * columns + col + 1 : shown.month;
      const bool has_today = today.year == shown.year && today.month == m;
      months.push_back(detail::month_lines(shown.year, m, has_today ? std::optional{today.day} : std::nullopt, o.first_weekday));
      which.emplace_back(shown.year, m);
    }
    std::size_t lines = 0;
    for (const auto& m : months) lines = std::max(lines, m.size());
    for (std::size_t line = 0; line < lines; ++line) {
      std::string text;
      for (std::size_t col = 0; col < months.size(); ++col) {
        if (col) text += "   ";
        const auto& m = months[col];
        const std::string cell = line < m.size() ? m[line] : std::string{};
        std::string week;
        if (o.weeks_pos != WeeksPos::hidden && line >= 2) {
          if (line < m.size()) {
            // The line's first day (Waybar's cldGetWeekForLine): the 1st, then each later
            // occurrence of the first weekday.
            const auto [y, mo] = which[col];
            const auto lead = (weekday_of({y, mo, 1}) - o.first_weekday + 7) % 7;
            const auto first_day = line == 2 ? 1 : 7 * static_cast<std::int32_t>(line - 2) - lead + 1;
            week = week_text({y, mo, first_day});
          }
        }
        if (o.weeks_pos == WeeksPos::left && line >= 2) text += line < m.size() ? week + " " : pads;
        // Waybar pads each month to 20 columns, the title and weekday lines to 20 plus the
        // week column; right-aligned when weeks are on the left, except the title. The
        // length counts {today} as written, before it is replaced.
        const std::size_t width = 20 + (line < 2 ? week_width : 0);
        const std::size_t len = format::code_points(cell);
        const std::string fill_spaces(width > len ? width - len : 0, ' ');
        const bool right = o.weeks_pos == WeeksPos::left && line != 0;
        text += right ? fill_spaces + cell : cell + fill_spaces;
        if (o.weeks_pos == WeeksPos::right && line >= 2) text += line < m.size() ? " " + week : pads;
      }
      if (line == 0) text = detail::fill(o.formats.months, text);
      else if (line == 1) text = detail::fill(o.formats.weekdays, text);
      out += text;
      if (line + 1 != lines || (row + 1 != rows && year_mode)) out.push_back('\n');
    }
    if (row + 1 != rows && year_mode) out.push_back('\n');
  }
  // days wraps everything; {today} is the day in its own format.
  const auto days = detail::fill(o.formats.days, out);
  const std::string marked = detail::fill(o.formats.today, detail::number(today.day, 2, ' '));
  std::string result;
  for (std::size_t i = 0; i < days.size();) {
    if (std::string_view{days}.substr(i).starts_with("{today}")) {
      result += marked;
      i += 7;
    } else {
      result.push_back(days[i++]);
    }
  }
  return result;
}

}  // namespace nbar::modules
