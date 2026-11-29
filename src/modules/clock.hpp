#pragma once

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "config/json.hpp"
#include "format.hpp"
#include "modules/calendar.hpp"
#include "modules/modules.hpp"

// The clock's tooltip: its calendar settings, Waybar's clock actions, and the tooltip text.
namespace nbar::modules {

struct CalendarFormatKeys {
  std::optional<std::string> months, weekdays, days, weeks, today;
};

struct CalendarConfig {
  std::optional<CalendarMode> mode = std::nullopt;
  std::optional<std::int32_t> mode_mon_col = std::nullopt;
  std::optional<std::string> weeks_pos = std::nullopt;  // "left", "right"; anything else hides them, as in Waybar
  std::optional<std::int32_t> on_scroll = std::nullopt;  // months per shift action
  std::optional<std::string> on_click_right = std::nullopt;  // an old spelling of actions.on-click-right; read for compatibility
  std::optional<std::int32_t> first_day_of_week = std::nullopt;  // 0 Sunday .. 6 Saturday
  bool iso8601 = false;
  std::optional<WeekNumbering> weeks_numbering = std::nullopt;
  CalendarFormatKeys format = {};
};

// The options a calendar section gives, or why it is wrong.
[[nodiscard]] constexpr std::expected<CalendarOptions, std::string> calendar_options(const CalendarConfig& c) {
  CalendarOptions o;
  o.mode = c.mode.value_or(CalendarMode::month);
  const auto cols = c.mode_mon_col.value_or(o.mode == CalendarMode::year ? 3 : 1);
  if (cols <= 0 || 12 % cols != 0) return std::unexpected{"calendar.mode-mon-col: expected 1, 2, 3, 4, 6 or 12"};
  o.columns = cols;
  o.weeks_pos = c.weeks_pos == "left" ? WeeksPos::left : c.weeks_pos == "right" ? WeeksPos::right : WeeksPos::hidden;
  if (c.first_day_of_week && (*c.first_day_of_week < 0 || *c.first_day_of_week > 6))
    return std::unexpected{"calendar.first-day-of-week: expected 0 (Sunday) to 6"};
  // Waybar takes the first day from the locale; this bar has no locale, and Monday is the
  // first day in most of them. iso8601 forces Monday.
  o.first_weekday = c.iso8601 ? 1 : c.first_day_of_week.value_or(1);
  o.numbering = c.weeks_numbering.value_or(c.iso8601 ? WeekNumbering::iso
                                           : o.first_weekday == 1 ? WeekNumbering::monday
                                                                  : WeekNumbering::sunday);
  const auto& f = c.format;
  o.formats = {f.months.value_or("{}"), f.weekdays.value_or("{}"), f.days.value_or("{}"), f.today.value_or("{}"),
               f.weeks.value_or("")};
  for (const auto* s : {&o.formats.months, &o.formats.weekdays, &o.formats.days, &o.formats.today, &o.formats.weeks})
    if (const auto t = format::Template::parse(*s); !t)
      return std::unexpected{"calendar.format: " + t.error()};
  return o;
}

// The calendar's state a click or scroll changes.
struct CalendarView {
  CalendarMode mode = CalendarMode::month;
  std::int32_t shift = 0;  // months from now
  friend constexpr bool operator==(CalendarView, CalendarView) = default;
};

// Waybar's clock actions: mode, shift_up, shift_down, shift_reset. false for others (tz_up and
// tz_down change between timezones, which this bar does not list).
constexpr bool clock_action(std::string_view action, CalendarView& v, std::int32_t on_scroll) {
  const std::int32_t step = (v.mode == CalendarMode::year ? 12 : 1) * on_scroll;
  if (action == "mode") v.mode = v.mode == CalendarMode::year ? CalendarMode::month : CalendarMode::year;
  else if (action == "shift_up") v.shift += step;
  else if (action == "shift_down") v.shift -= step;
  else if (action == "shift_reset") v.shift = 0;
  else return false;
  return true;
}

// The tooltip-format with {calendar} and strftime fields filled. today is the local date.
[[nodiscard]] constexpr std::string clock_tooltip(const format::Template& fmt, CalendarOptions o, CalendarView v,
                                                  Date today, auto&& strftime) {
  o.mode = v.mode;
  const auto shown = add_months(today, v.shift);
  return fmt.render(
      [&](std::string_view f) -> format::Arg {
        if (f == "calendar") return calendar(shown, today, o);
        return std::string{};
      },
      strftime);
}

}  // namespace nbar::modules
