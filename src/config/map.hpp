#pragma once

#include <cstdint>
#include <expected>
#include <limits>
#include <meta>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

#include "config/json.hpp"

// Reads JSON objects into plain structs by reflection. The key of a member is its name with
// '_' written as '-' (format_wifi <- "format-wifi"); a missing key keeps the member's default.
// Supported member types: bool, std::int32_t, std::string, enum classes (by enumerator name,
// same spelling rule), std::vector and std::optional of those, json::Value (kept raw), and
// nested structs of the same kind. Members of public base classes are read as the struct's own.
namespace nbar::config {

using Diagnostic = json::Error;  // line, column, message

[[nodiscard]] constexpr std::string key_of(std::string_view identifier) {
  std::string k{identifier};
  for (auto& c : k)
    if (c == '_') c = '-';
  return k;
}

namespace detail {

template <class T> struct is_vector : std::false_type {};
template <class T> struct is_vector<std::vector<T>> : std::true_type {};
template <class T> struct is_optional : std::false_type {};
template <class T> struct is_optional<std::optional<T>> : std::true_type {};

[[nodiscard]] constexpr Diagnostic at(const json::Value& v, std::string message) {
  return Diagnostic{v.line, v.column, std::move(message)};
}

// GCC 16 reports each template-for expansion as shadowing the previous one.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wshadow"

// The only way from text to an enum value; the loop visits every enumerator.
template <class E>
  requires std::is_enum_v<E>
[[nodiscard]] consteval auto enumerators() {
  return std::define_static_array(std::meta::enumerators_of(^^E));
}

template <class E>
  requires std::is_enum_v<E>
[[nodiscard]] constexpr std::optional<E> enum_from(std::string_view s) {
  template for (constexpr auto e : enumerators<E>()) {
    if (key_of(std::meta::identifier_of(e)) == s) return [:e:];
  }
  return std::nullopt;
}

template <class E>
  requires std::is_enum_v<E>
[[nodiscard]] constexpr std::string enum_names() {
  std::string out;
  template for (constexpr auto e : enumerators<E>()) {
    if (!out.empty()) out += ", ";
    out += "\"" + key_of(std::meta::identifier_of(e)) + "\"";
  }
  return out;
}

template <class T>
[[nodiscard]] consteval auto fields() {
  return std::define_static_array(std::meta::nonstatic_data_members_of(^^T, std::meta::access_context::current()));
}

// Base classes as types, so a struct can share keys by inheriting them.
template <class T>
[[nodiscard]] consteval auto bases() {
  std::vector<std::meta::info> out;
  for (const auto b : std::meta::bases_of(^^T, std::meta::access_context::current())) out.push_back(std::meta::type_of(b));
  return std::define_static_array(out);
}

template <class T>
[[nodiscard]] constexpr bool has_field(std::string_view key) {
  template for (constexpr auto m : fields<T>()) {
    if (key_of(std::meta::identifier_of(m)) == key) return true;
  }
  template for (constexpr auto b : bases<T>()) {
    if (has_field<typename[:b:]>(key)) return true;
  }
  return false;
}

template <class T>
constexpr std::optional<Diagnostic> read_into(T& out, const json::Value& v, std::string_view where,
                                              std::vector<Diagnostic>& warnings);
template <class T>
constexpr std::optional<Diagnostic> read_members(T& out, const json::Value& v, std::string_view where,
                                                 std::vector<Diagnostic>& warnings);

template <class T>
constexpr std::optional<Diagnostic> read_value(T& out, const json::Value& v, std::string_view where,
                                               std::vector<Diagnostic>& warnings) {
  if constexpr (std::is_same_v<T, json::Value>) {
    out = v;
  } else if constexpr (std::is_same_v<T, bool>) {
    if (!v.boolean()) return at(v, std::string{where} + ": expected true or false");
    out = *v.boolean();
  } else if constexpr (std::is_same_v<T, std::int32_t>) {
    const auto n = v.number() ? v.number()->integer() : std::nullopt;
    if (!n || *n < std::numeric_limits<std::int32_t>::min() || *n > std::numeric_limits<std::int32_t>::max())
      return at(v, std::string{where} + ": expected a whole number");
    out = static_cast<std::int32_t>(*n);
  } else if constexpr (std::is_same_v<T, std::string>) {
    if (!v.string()) return at(v, std::string{where} + ": expected a string");
    out = *v.string();
  } else if constexpr (std::is_enum_v<T>) {
    const auto e = v.string() ? enum_from<T>(*v.string()) : std::nullopt;
    if (!e) return at(v, std::string{where} + ": expected one of " + enum_names<T>());
    out = *e;
  } else if constexpr (is_optional<T>::value) {
    typename T::value_type inner{};
    if (auto e = read_value(inner, v, where, warnings)) return e;
    out = std::move(inner);
  } else if constexpr (is_vector<T>::value) {
    if (!v.array()) return at(v, std::string{where} + ": expected a list");
    out.clear();
    for (const auto& item : *v.array()) {
      typename T::value_type inner{};
      if (auto e = read_value(inner, item, where, warnings)) return e;
      out.push_back(std::move(inner));
    }
  } else {
    static_assert(std::is_class_v<T> && std::is_aggregate_v<T>, "unsupported config member type");
    return read_into(out, v, where, warnings);
  }
  return std::nullopt;
}

template <class T>
constexpr std::optional<Diagnostic> read_members(T& out, const json::Value& v, std::string_view where,
                                                 std::vector<Diagnostic>& warnings) {
  template for (constexpr auto b : bases<T>()) {
    using Base = typename[:b:];
    if (auto e = read_members(static_cast<Base&>(out), v, where, warnings)) return e;
  }
  template for (constexpr auto f : fields<T>()) {
    if (const auto* item = v.find(key_of(std::meta::identifier_of(f)))) {
      const std::string path = std::string{where} + "." + key_of(std::meta::identifier_of(f));
      if (auto e = read_value(out.[:f:], *item, path, warnings)) return e;
    }
  }
  return std::nullopt;
}

template <class T>
constexpr std::optional<Diagnostic> read_into(T& out, const json::Value& v, std::string_view where,
                                              std::vector<Diagnostic>& warnings) {
  const auto* obj = v.object();
  if (!obj) return at(v, std::string{where} + ": expected an object");
  for (const auto& m : *obj)
    if (!has_field<T>(m.key)) warnings.push_back(at(m.value, std::string{where} + ": unknown key \"" + m.key + "\""));
  return read_members(out, v, where, warnings);
}

#pragma GCC diagnostic pop

}  // namespace detail

using detail::enum_from;
using detail::has_field;

// Reads v into a T whose members start at their defaults. Unknown keys are warnings; a key
// of the wrong type is an error naming where it is.
template <class T>
[[nodiscard]] constexpr std::expected<T, Diagnostic> read(const json::Value& v, std::string_view where,
                                                          std::vector<Diagnostic>& warnings) {
  T out{};
  if (auto e = detail::read_into(out, v, where, warnings)) return std::unexpected{std::move(*e)};
  return out;
}

}  // namespace nbar::config
