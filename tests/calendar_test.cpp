// Compile-time checks of the clock's calendar: civil-date arithmetic (exhaustive over five
// centuries, and against Python's datetime) and Waybar's layout.

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "config/json.hpp"
#include "config/map.hpp"
#include "format.hpp"
#include "modules/calendar.hpp"
#include "modules/clock.hpp"

namespace {

using namespace nbar::modules;

// proof: exhaustive (1900-03-01 .. 2100-03-01, every leap rule: 1900 and 2100 not, 2000 yes; days_from_civil and civil_from_days invert each
// other, and consecutive days are consecutive dates)
consteval bool civil_round_trip() {
  Date d{1900, 3, 1};
  for (std::int64_t z = days_from_civil(d); d != Date{2100, 3, 1}; ++z) {
    if (days_from_civil(d) != z || civil_from_days(z) != d) return false;
    d = d.day < days_in_month(d.year, d.month) ? Date{d.year, d.month, d.day + 1}
        : d.month < 12                          ? Date{d.year, d.month + 1, 1}
                                                : Date{d.year + 1, 1, 1};
  }
  return true;
}
static_assert(civil_round_trip());

struct Witness {
  Date date;
  std::int64_t days;
  std::int32_t weekday, iso, monday, sunday;
};

// evidence: witnesses (generated with Python's datetime: epoch, leap days, century years, year
// boundaries where ISO weeks change year, and 24 random days of 1900..2099)
constexpr Witness witnesses[] = {
{{1970, 1, 1}, 0, 4, 1, 0, 0},
{{2000, 2, 29}, 11016, 2, 9, 9, 9},
{{1900, 3, 1}, -25508, 4, 9, 9, 8},
{{2100, 2, 28}, 47540, 0, 8, 8, 9},
{{1, 1, 1}, -719162, 1, 1, -1, -1},
{{9999, 12, 31}, 2932896, 5, 52, 52, 52},
{{2020, 1, 1}, 18262, 3, 1, 0, 0},
{{2020, 1, 3}, 18264, 5, 1, 0, 0},
{{2020, 1, 4}, 18265, 6, 1, 0, 0},
{{2020, 12, 28}, 18624, 1, 53, 52, 52},
{{2020, 12, 29}, 18625, 2, 53, 52, 52},
{{2020, 12, 31}, 18627, 4, 53, 52, 52},
{{2021, 1, 1}, 18628, 5, 53, 0, 0},
{{2021, 1, 3}, 18630, 0, 53, 0, 1},
{{2021, 1, 4}, 18631, 1, 1, 1, 1},
{{2021, 12, 28}, 18989, 2, 52, 52, 52},
{{2021, 12, 29}, 18990, 3, 52, 52, 52},
{{2021, 12, 31}, 18992, 5, 52, 52, 52},
{{2024, 1, 1}, 19723, 1, 1, 1, 0},
{{2024, 1, 3}, 19725, 3, 1, 1, 0},
{{2024, 1, 4}, 19726, 4, 1, 1, 0},
{{2024, 12, 28}, 20085, 6, 52, 52, 51},
{{2024, 12, 29}, 20086, 0, 52, 52, 52},
{{2024, 12, 31}, 20088, 2, 1, 53, 52},
{{2025, 1, 1}, 20089, 3, 1, 0, 0},
{{2025, 1, 3}, 20091, 5, 1, 0, 0},
{{2025, 1, 4}, 20092, 6, 1, 0, 0},
{{2025, 12, 28}, 20450, 0, 52, 51, 52},
{{2025, 12, 29}, 20451, 1, 1, 52, 52},
{{2025, 12, 31}, 20453, 3, 1, 52, 52},
{{2026, 1, 1}, 20454, 4, 1, 0, 0},
{{2026, 1, 3}, 20456, 6, 1, 0, 0},
{{2026, 1, 4}, 20457, 0, 1, 0, 1},
{{2026, 12, 28}, 20815, 1, 53, 52, 52},
{{2026, 12, 29}, 20816, 2, 53, 52, 52},
{{2026, 12, 31}, 20818, 4, 53, 52, 52},
{{2027, 1, 1}, 20819, 5, 53, 0, 0},
{{2027, 1, 3}, 20821, 0, 53, 0, 1},
{{2027, 1, 4}, 20822, 1, 1, 1, 1},
{{2027, 12, 28}, 21180, 2, 52, 52, 52},
{{2027, 12, 29}, 21181, 3, 52, 52, 52},
{{2027, 12, 31}, 21183, 5, 52, 52, 52},
{{2032, 1, 1}, 22645, 4, 1, 0, 0},
{{2032, 1, 3}, 22647, 6, 1, 0, 0},
{{2032, 1, 4}, 22648, 0, 1, 0, 1},
{{2032, 12, 28}, 23007, 2, 53, 52, 52},
{{2032, 12, 29}, 23008, 3, 53, 52, 52},
{{2032, 12, 31}, 23010, 5, 53, 52, 52},
{{2016, 3, 18}, 16878, 5, 11, 11, 11},
{{1954, 2, 19}, -5795, 5, 7, 7, 7},
{{2041, 9, 8}, 26183, 0, 36, 35, 36},
{{1917, 4, 30}, -19239, 1, 18, 18, 17},
{{1925, 12, 30}, -16073, 3, 53, 52, 52},
{{2092, 4, 22}, 44672, 2, 17, 16, 16},
{{1933, 10, 12}, -13230, 4, 41, 41, 41},
{{2031, 3, 26}, 22364, 3, 13, 12, 12},
{{1920, 10, 25}, -17965, 1, 44, 43, 43},
{{2082, 2, 5}, 40943, 4, 6, 5, 5},
{{1977, 1, 17}, 2573, 1, 3, 3, 3},
{{1913, 6, 16}, -20653, 1, 25, 24, 24},
{{1930, 11, 5}, -14302, 3, 45, 44, 44},
{{2055, 8, 14}, 31271, 6, 32, 32, 32},
{{2050, 1, 24}, 29243, 1, 4, 4, 4},
{{1925, 1, 26}, -16411, 1, 5, 4, 4},
{{1986, 5, 14}, 5977, 3, 20, 19, 19},
{{1932, 7, 21}, -13678, 4, 29, 29, 29},
{{2097, 9, 30}, 46659, 1, 40, 39, 39},
{{2052, 5, 5}, 30075, 0, 18, 18, 18},
{{1921, 3, 19}, -17820, 6, 11, 11, 11},
{{1944, 6, 5}, -9341, 1, 23, 23, 23},
{{1980, 2, 11}, 3693, 1, 7, 6, 6},
{{1922, 3, 15}, -17459, 3, 11, 11, 11}
};

consteval bool matches_python() {
  for (const auto& w : witnesses) {
    if (days_from_civil(w.date) != w.days || civil_from_days(w.days) != w.date || weekday_of(w.date) != w.weekday ||
        week_number(w.date, WeekNumbering::iso) != w.iso)
      return false;
    if (w.monday >= 0 && week_number(w.date, WeekNumbering::monday) != w.monday) return false;
    if (w.sunday >= 0 && week_number(w.date, WeekNumbering::sunday) != w.sunday) return false;
  }
  return true;
}
static_assert(matches_python());

// evidence: witnesses (month arithmetic across years, and a day clamped to the shorter month)
static_assert(add_months({2025, 11, 30}, 3) == Date{2026, 2, 28} && add_months({2025, 1, 31}, -1) == Date{2024, 12, 31} &&
              add_months({2024, 3, 31}, -1) == Date{2024, 2, 29} && add_months({2025, 6, 15}, -18) == Date{2023, 12, 15});

// evidence: witnesses (a plain month, Monday first, today marked; Waybar pads every line to 20)
static_assert(calendar({2025, 11, 1}, {2025, 11, 17}, {}) ==
              "November 2025       \n"
              "Mo Tu We Th Fr Sa Su\n"
              "                1  2\n"
              " 3  4  5  6  7  8  9\n"
              "10 11 12 13 14 15 16\n"
              "17 18 19 20 21 22 23\n"
              "24 25 26 27 28 29 30");

// evidence: witnesses (Sunday first; a short last week padded; today outside the shown month)
static_assert(calendar({2026, 2, 1}, {2025, 11, 17}, {.first_weekday = 0}) ==
              "February 2026       \n"
              "Su Mo Tu We Th Fr Sa\n"
              " 1  2  3  4  5  6  7\n"
              " 8  9 10 11 12 13 14\n"
              "15 16 17 18 19 20 21\n"
              "22 23 24 25 26 27 28");

// evidence: witnesses (the real config's formats: today wrapped twice, days around everything)
constexpr bool formatted() {
  CalendarOptions o;
  o.formats = CalendarFormats{"<m>{}</m>", "<w>{}</w>", "<d>{}</d>", "<t>{}</t>", ""};
  const auto c = calendar({2025, 11, 1}, {2025, 11, 3}, o);
  return c.starts_with("<d><m>November 2025       </m>\n<w>Mo Tu We Th Fr Sa Su</w>\n                1  2\n<t> 3</t>  4") &&
         c.ends_with("24 25 26 27 28 29 30</d>");
}
static_assert(formatted());

// evidence: witnesses (week numbers on the right: ISO, W-prefixed, the column widening the header)
constexpr bool weeks_right() {
  CalendarOptions o;
  o.weeks_pos = WeeksPos::right;
  o.numbering = WeekNumbering::iso;
  o.formats.weeks = "W{}";
  const auto c = calendar({2025, 12, 1}, {2000, 1, 1}, o);
  return c == "December 2025           \n"
              "Mo Tu We Th Fr Sa Su    \n"
              " 1  2  3  4  5  6  7 W49\n"
              " 8  9 10 11 12 13 14 W50\n"
              "15 16 17 18 19 20 21 W51\n"
              "22 23 24 25 26 27 28 W52\n"
              "29 30 31             W01";
}
static_assert(weeks_right());

// evidence: witnesses (week numbers on the left: lines after the title are right-aligned behind them)
constexpr bool weeks_left() {
  CalendarOptions o;
  o.weeks_pos = WeeksPos::left;
  const auto c = calendar({2026, 2, 1}, {2000, 1, 1}, o);
  return c == "February 2026          \n"
              "   Mo Tu We Th Fr Sa Su\n"
              "04                    1\n"   // %W, as Python's datetime gives it
              "05  2  3  4  5  6  7  8\n"
              "06  9 10 11 12 13 14 15\n"
              "07 16 17 18 19 20 21 22\n"
              "08 23 24 25 26 27 28   ";
}
static_assert(weeks_left());

// evidence: witnesses (year mode: 4 rows of 3 months, a blank line between rows, 3 spaces between months)
constexpr bool year_view() {
  CalendarOptions o;
  o.mode = CalendarMode::year;
  o.columns = 3;
  const auto c = calendar({2025, 6, 1}, {2000, 1, 1}, o);
  std::size_t lines = 1;
  for (const char ch : c) lines += ch == '\n';
  // 2025's rows take 8, 8, 7 and 7 lines (March and June have six weeks), plus 3 blank lines.
  return c.starts_with("January 2025" + std::string(11, ' ') + "February 2025" + std::string(10, ' ') + "March 2025" +
                       std::string(10, ' ') + "\n") &&
         lines == 8 + 8 + 7 + 7 + 3;
}
static_assert(year_view());

// The real config's clock: calendar section, actions, tooltip-format.
constexpr std::string_view clock_section = R"j({
  "tooltip-format": "<span size='11pt' font='JetBrainsMono Nerd Font'>{calendar}</span>",
  "calendar": {"mode": "month", "mode-mon-col": 3, "weeks-pos": "", "on-scroll": 1, "on-click-right": "mode",
               "format": {"months": "<span color='#2299ff'><b>{}</b></span>", "days": "<span color='#cccccc'><b>{}</b></span>",
                          "weeks": "<span color='#99ffdd'><b>W{}</b></span>", "weekdays": "<span color='#ffcc66'><b>{}</b></span>",
                          "today": "<span color='#ffff00'><b><u>{}</u></b></span>"}}})j";

constexpr std::optional<CalendarOptions> real_calendar() {
  std::vector<nbar::config::Diagnostic> w;
  const auto section = *nbar::json::parse(clock_section);
  const auto cfg = nbar::config::read<CalendarConfig>(*section.find("calendar"), "clock.calendar", w);
  if (!cfg || !w.empty()) return std::nullopt;
  auto o = calendar_options(*cfg);
  return o ? std::optional{*o} : std::nullopt;
}

// evidence: witnesses (the real calendar section reads without warnings: month mode, weeks hidden)
constexpr bool real_options() {
  const auto o = real_calendar();
  return o && o->mode == CalendarMode::month && o->columns == 3 && o->weeks_pos == WeeksPos::hidden &&
         o->first_weekday == 1 && o->numbering == WeekNumbering::monday &&
         o->formats.today == "<span color='#ffff00'><b><u>{}</u></b></span>";
}
static_assert(real_options());

// evidence: witnesses (rejected: mode-mon-col not dividing 12, first-day-of-week out of range)
static_assert(!calendar_options(CalendarConfig{.mode_mon_col = 5}) && !calendar_options(CalendarConfig{.mode_mon_col = 0}) &&
              !calendar_options(CalendarConfig{.first_day_of_week = 7}) && calendar_options(CalendarConfig{.mode_mon_col = 4}));

// evidence: witnesses (the real actions: right click switches mode; scroll shifts a month, a year in year mode)
constexpr bool actions() {
  CalendarView v;
  if (!clock_action("shift_up", v, 1) || v.shift != 1 || !clock_action("mode", v, 1) || v.mode != CalendarMode::year)
    return false;
  if (!clock_action("shift_down", v, 1) || v.shift != -11 || !clock_action("shift_reset", v, 1) || v.shift != 0) return false;
  return !clock_action("tz_up", v, 1) && !clock_action("nonsense", v, 1);
}
static_assert(actions());

// evidence: witnesses (the tooltip: {calendar} filled, strftime fields filled, the shift applied)
constexpr bool tooltip() {
  const auto t = *nbar::format::Template::parse("{:%H:%M}\n{calendar}");
  const auto strf = [](const std::string& spec) { return "[" + spec + "]"; };
  const auto now = clock_tooltip(t, {}, {}, {2025, 11, 17}, strf);
  const auto next = clock_tooltip(t, {}, {CalendarMode::month, 1}, {2025, 11, 17}, strf);
  return now.starts_with("[%H:%M]\nNovember 2025") && next.starts_with("[%H:%M]\nDecember 2025") &&
         !next.contains("{today}");
}
static_assert(tooltip());

}  // namespace
