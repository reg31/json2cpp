/*
MIT License

Copyright (c) 2026 Jason Turner, Regis Duflaut-Averty

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/

#include <algorithm>
#include <bit>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <nlohmann/json.hpp>
#include <ranges>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

struct compile_results
{
  std::vector<std::string> hpp;
  std::vector<std::string> impl;
};

namespace {

std::string sanitize_identifier(std::string_view name)
{
  static constexpr std::string_view keywords[] = { "alignas",
    "alignof",
    "and",
    "and_eq",
    "asm",
    "auto",
    "bitand",
    "bitor",
    "bool",
    "break",
    "case",
    "catch",
    "char",
    "char8_t",
    "char16_t",
    "char32_t",
    "class",
    "compl",
    "concept",
    "const",
    "consteval",
    "constexpr",
    "constinit",
    "const_cast",
    "continue",
    "co_await",
    "co_return",
    "co_yield",
    "decltype",
    "default",
    "delete",
    "do",
    "double",
    "dynamic_cast",
    "else",
    "enum",
    "explicit",
    "export",
    "extern",
    "false",
    "float",
    "for",
    "friend",
    "goto",
    "if",
    "inline",
    "int",
    "long",
    "mutable",
    "namespace",
    "new",
    "noexcept",
    "not",
    "not_eq",
    "nullptr",
    "operator",
    "or",
    "or_eq",
    "private",
    "protected",
    "public",
    "register",
    "reinterpret_cast",
    "requires",
    "return",
    "short",
    "signed",
    "sizeof",
    "static",
    "static_assert",
    "static_cast",
    "struct",
    "switch",
    "template",
    "this",
    "thread_local",
    "throw",
    "true",
    "try",
    "typedef",
    "typeid",
    "typename",
    "union",
    "unsigned",
    "using",
    "virtual",
    "void",
    "volatile",
    "wchar_t",
    "while",
    "xor",
    "xor_eq" };
  std::string result;
  result.reserve(name.size());
  for (char c : name) {
    if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
      result.push_back(c);
    } else if (result.empty() || result.back() != '_') {
      result.push_back('_');
    }
  }
  if (result.empty()) return "json_doc";
  if (result[0] >= '0' && result[0] <= '9') result.insert(0, "json_");
  if (result[0] == '_') result.insert(0, "json");
  if (std::ranges::contains(keywords, result)) result += '_';
  return result;
}

std::string escape_string(const std::string_view str)
{
  std::string result;
  result.reserve(str.size());
  for (const char character : str) {
    switch (character) {
    case '"':
      result += "\\\"";
      break;
    case '\\':
      result += "\\\\";
      break;
    case '\b':
      result += "\\b";
      break;
    case '\f':
      result += "\\f";
      break;
    case '\n':
      result += "\\n";
      break;
    case '\r':
      result += "\\r";
      break;
    case '\t':
      result += "\\t";
      break;
    case '?':
      result += (!result.empty() && result.back() == '?') ? "\\?" : "?";
      break;
    default: {
      const auto byte = static_cast<unsigned char>(character);
      if (byte < 0x20u || byte == 0x7Fu) {
        result += '\\';
        result += static_cast<char>('0' + ((byte >> 6u) & 0x07u));
        result += static_cast<char>('0' + ((byte >> 3u) & 0x07u));
        result += static_cast<char>('0' + (byte & 0x07u));
      } else {
        result += character;
      }
      break;
    }
    }
  }
  return result;
}

constexpr bool is_ascii(std::string_view str) noexcept
{
  return std::ranges::all_of(str, [](const char character) { return static_cast<unsigned char>(character) < 0x80u; });
}

struct UnicodeLiteral
{
  std::string text;
  std::size_t units = 0;
};

// Validates UTF-8 and spells it as ASCII plus \uXXXX / \UXXXXXXXX. `units` counts UTF-16 code units.
UnicodeLiteral unicode_literal(std::string_view str)
{
  UnicodeLiteral result;
  std::size_t run_begin = 0;
  const auto flush_ascii = [&](const std::size_t run_end) {
    if (run_end == run_begin) return;
    result.text += escape_string(str.substr(run_begin, run_end - run_begin));
    result.units += run_end - run_begin;
  };

  for (std::size_t position = 0; position < str.size();) {
    const auto unit = [&str](const std::size_t index) { return static_cast<unsigned char>(str[index]); };
    const auto lead = unit(position);
    if (lead < 0x80u) {
      ++position;
      continue;
    }
    flush_ascii(position);

    const std::size_t length = lead < 0xC2u ? 0u : lead < 0xE0u ? 2u : lead < 0xF0u ? 3u : lead < 0xF5u ? 4u : 0u;
    bool valid = length != 0u && str.size() - position >= length;
    std::uint32_t code_point = valid ? lead & (0xFFu >> (length + 1u)) : 0u;
    for (std::size_t offset = 1; valid && offset < length; ++offset) {
      const auto continuation = unit(position + offset);
      valid = (continuation & 0xC0u) == 0x80u;
      code_point = (code_point << 6u) | (continuation & 0x3Fu);
    }
    // Overlong forms, UTF-16 surrogates and values past U+10FFFF are not Unicode scalar values.
    static constexpr std::uint32_t minimum[] = { 0u, 0u, 0x80u, 0x800u, 0x10000u };
    if (!valid || code_point < minimum[length] || code_point > 0x10FFFFu
        || (code_point >= 0xD800u && code_point <= 0xDFFFu))
      throw std::invalid_argument(std::format("Invalid UTF-8 in JSON string at byte offset {}", position));

    result.text += code_point < 0x10000u ? std::format("\\u{:04X}", code_point) : std::format("\\U{:08X}", code_point);
    result.units += code_point < 0x10000u ? 1u : 2u;
    position += length;
    run_begin = position;
  }
  flush_ascii(str.size());
  return result;
}

// One spelling for both encodings: u8"" and u"" literals turn the same UCNs into UTF-8 or UTF-16 units.
std::string string_literal(std::string_view str)
{
  return std::format("\"{}\"", is_ascii(str) ? escape_string(str) : unicode_literal(str).text);
}

std::string format_json_string(std::string_view str)
{
  return is_ascii(str) ? std::format("RAW_PREFIX(\"{}\")", escape_string(str))
                       : std::format("J2_U8(\"{}\")", unicode_literal(str).text);
}

using StringCount = std::pair<const std::string, int>;

struct LiteralPool
{
  struct Reference
  {
    std::string expression;
    std::string block_definition;
  };
  std::unordered_map<std::string_view, Reference> refs;
  std::string prelude;
  std::string epilogue;
};

void append_literal_pieces(std::string &result, std::string_view text)
{
  // Split source lines only between complete escape sequences.
  std::size_t start = 0;
  for (std::size_t end = 0; end < text.size();) {
    if (end - start >= 1014) {
      result += std::format("\"{}\"\n", text.substr(start, end - start));
      start = end;
    }
    if (text[end++] != '\\') continue;
    const char escape = text[end++];
    if (escape == 'u')
      end += 4;
    else if (escape == 'U')
      end += 8;
    else if (escape >= '0' && escape <= '7')
      for (unsigned i = 0; i != 2 && end != text.size() && text[end] >= '0' && text[end] <= '7'; ++i) ++end;
  }
  if (start != text.size()) result += std::format("\"{}\"\n", text.substr(start));
}

// Packs long strings back to back, without separators, into blocks of at most 2047 bytes in document order.
// A string is its block's pointer plus an (offset, length) handle, resolved by consteval code.
LiteralPool make_literal_pool(const std::vector<const StringCount *> &ordered)
{
  constexpr unsigned offset_bits = 11;
  constexpr std::size_t block_capacity = 1u << offset_bits;
  constexpr std::size_t inline_bytes = sizeof(std::uint64_t);
  constexpr std::size_t minimum_strings = 32;
  std::vector<std::string_view> text;
  std::size_t ascii_count = 0;
  for (const auto *entry : ordered) {
    const std::string_view str = entry->first;
    if (str.size() <= inline_bytes || str.size() >= block_capacity) continue;
    text.emplace_back(str);
    if (is_ascii(str)) ++ascii_count;
  }
  // Mostly-ASCII documents pool only their ASCII strings and skip the second (UTF-16) offset.
  const std::size_t unicode_count = text.size() - ascii_count;
  const bool dual = unicode_count != 0 && unicode_count * 14 >= ascii_count;
  if (!dual) std::erase_if(text, [](std::string_view str) { return !is_ascii(str); });
  if (text.size() < minimum_strings) return {};

  LiteralPool result;
  result.refs.reserve(text.size());
  unsigned utf16_shift = 0;
  if (dual) {
    std::size_t max_length = 0;
    for (const auto str : text) max_length = std::max(max_length, str.size());
    const unsigned length_bits = static_cast<unsigned>(std::bit_width(max_length));
    utf16_shift = 2 * offset_bits + length_bits;
    result.prelude = std::format(R"(
#ifdef JSON2CPP_USE_UTF16
#define J2_UTF8(...)
#define J2_INLINE(b,p,s) J2V(u"" s)
#else
#define J2_UTF8(...) __VA_ARGS__
#define J2_INLINE(b,p,s) b(p)
#endif
consteval std::basic_string_view<basicType> j2_pool_ref(const basicType *data, unsigned long long p) noexcept
{{
  if constexpr (sizeof(basicType) == 1)
    return {{data + (p & {0}), static_cast<std::uint32_t>((p >> {1}) & {2})}};
  else
    return {{data + ((p >> {3}) & {0}), static_cast<std::uint32_t>(p >> {4})}};
}}
#define J2_BLOCK(b,n8,n16,...) \
  alignas(basicType) constexpr basicType j2_##b[] = RAW_LIT(__VA_ARGS__); \
  static_assert(sizeof(j2_##b) / sizeof(basicType) == (sizeof(basicType) == 1 ? n8 : n16)); \
  consteval auto b(unsigned long long p) noexcept {{ return j2_pool_ref(j2_##b,p); }}
)",
      block_capacity - 1,
      2 * offset_bits,
      (1u << length_bits) - 1u,
      offset_bits,
      utf16_shift);
    result.epilogue = "#undef J2_BLOCK\n#undef J2_INLINE\n#undef J2_UTF8\n";
  } else {
    result.prelude = R"(
consteval std::basic_string_view<basicType> j2_pool_ref(const basicType *data, unsigned p) noexcept
{
  return {data + (p & 2047u), p >> 11};
}
#define J2_BLOCK(b,n,...) \
  alignas(basicType) constexpr basicType j2_##b[] = RAW_LIT(__VA_ARGS__); \
  static_assert(sizeof(j2_##b) / sizeof(basicType) == n); \
  consteval auto b(unsigned p) noexcept { return j2_pool_ref(j2_##b,p); }
)";
    result.epilogue = "#undef J2_BLOCK\n";
  }

  const auto block_name = [](std::size_t id) {
    constexpr std::string_view digits = "0123456789abcdefghijklmnopqrstuvwxyz";
    std::string name;
    do {
      name += digits[id % digits.size()];
      id /= digits.size();
    } while (id != 0);
    name += 'q';
    std::ranges::reverse(name);
    return name;
  };

  std::size_t block_id = 0;
  for (std::size_t first = 0; first < text.size();) {
    std::size_t size8 = 0, end = first;
    while (end < text.size() && text[end].size() < block_capacity - size8) size8 += text[end++].size();

    const auto name = block_name(block_id++);
    std::size_t off8 = 0, off16 = 0;
    bool only_utf8 = false;
    std::string pieces, fragment;
    const auto flush = [&] {
      if (fragment.empty()) return;
      if (only_utf8) pieces += "J2_UTF8(\n";
      append_literal_pieces(pieces, fragment);
      if (only_utf8) pieces += ")\n";
      fragment.clear();
    };
    // Adjacent literals never merge a "?" pair into a trigraph.
    const auto append = [&](std::string_view spelling, bool narrow) {
      if (narrow != only_utf8 || (fragment.ends_with('?') && spelling.starts_with('?'))) flush();
      only_utf8 = narrow;
      fragment += spelling;
    };

    for (std::size_t i = first; i != end; ++i) {
      const auto str = text[i];
      const auto lit = unicode_literal(str);
      // Strings of up to four UTF-16 units stay inline there and take no UTF-16 storage.
      const bool narrow = dual && lit.units <= inline_bytes / sizeof(char16_t);
      std::string expression;
      if (dual) {
        const auto packed = (std::uint64_t{ lit.units } << utf16_shift)
                            | (std::uint64_t{ str.size() } << (2 * offset_bits))
                            | (std::uint64_t{ off16 } << offset_bits) | off8;
        expression = narrow ? std::format("J2_INLINE({},0x{:x},\"{}\")", name, packed, lit.text)
                            : std::format("{}(0x{:x})", name, packed);
      } else {
        expression = std::format("{}(0x{:x})", name, (str.size() << offset_bits) | off8);
      }
      result.refs.emplace(str, LiteralPool::Reference{ std::move(expression), {} });
      append(lit.text, narrow);
      off8 += str.size();
      if (!narrow) off16 += lit.units;
    }
    flush();
    result.refs.at(text[first]).block_definition =
      dual ? std::format("J2_BLOCK({},{},{},\n{});", name, size8 + 1, off16 + 1, pieces)
           : std::format("J2_BLOCK({},{},\n{});", name, size8 + 1, pieces);
    first = end;
  }
  return result;
}

inline void hash_combine(std::size_t &seed, std::size_t value)
{
  seed ^= value + 0x9e3779b9 + (seed << 6) + (seed >> 2);
}

struct JsonHasher
{
  std::size_t operator()(const nlohmann::ordered_json &j) const
  {
    std::size_t seed = 0;

    hash_combine(seed, static_cast<std::size_t>(j.type()));
    switch (j.type()) {
    case nlohmann::ordered_json::value_t::null:
    case nlohmann::ordered_json::value_t::discarded:
      break;
    case nlohmann::ordered_json::value_t::object:
      for (auto it = j.begin(); it != j.end(); ++it) {
        hash_combine(seed, std::hash<std::string>{}(it.key()));
        hash_combine(seed, (*this)(it.value()));
      }
      break;
    case nlohmann::ordered_json::value_t::array:
      for (const auto &element : j) { hash_combine(seed, (*this)(element)); }
      break;
    case nlohmann::ordered_json::value_t::string:
      hash_combine(seed, std::hash<std::string>{}(j.get_ref<const std::string &>()));
      break;
    case nlohmann::ordered_json::value_t::boolean:
      hash_combine(seed, std::hash<bool>{}(j.get<bool>()));
      break;
    case nlohmann::ordered_json::value_t::number_integer:
      hash_combine(seed, std::hash<std::int64_t>{}(j.get<std::int64_t>()));
      break;
    case nlohmann::ordered_json::value_t::number_unsigned:
      hash_combine(seed, std::hash<std::uint64_t>{}(j.get<std::uint64_t>()));
      break;
    case nlohmann::ordered_json::value_t::number_float:
      hash_combine(seed, std::hash<std::uint64_t>{}(std::bit_cast<std::uint64_t>(j.get<double>())));
      break;
    default:
      break;
    }
    return seed;
  }
};

struct JsonEqual
{
  bool operator()(const nlohmann::ordered_json &a, const nlohmann::ordered_json &b) const
  {
    // Reuse only subtrees that emit the same types, order, and floating-point bits.
    if (a.type() != b.type() || a.size() != b.size()) return false;
    if (a.is_number_float())
      return std::bit_cast<std::uint64_t>(a.get<double>()) == std::bit_cast<std::uint64_t>(b.get<double>());
    if (a.is_array()) return std::ranges::equal(a, b, *this);
    if (a.is_object()) {
      auto right = b.begin();
      for (auto left = a.begin(); left != a.end(); ++left, ++right)
        if (left.key() != right.key() || !(*this)(left.value(), right.value())) return false;
      return true;
    }
    return a == b;
  }
};

struct StringDuplicateTracker
{
  std::unordered_map<std::string, int> string_counts;
  std::vector<const StringCount *> string_order;// first-seen document order
  std::unordered_map<std::string, std::string> string_to_var;
  std::vector<std::string> definitions;
  std::string pool_prelude;
  std::string pool_epilogue;
  std::size_t lit_counter = 0;
  std::size_t var_counter = 0;
  std::size_t min_string_length = 4;
  bool has_non_ascii = false;// literals need the u8"" prefix
  bool needs_short_u8 = false;// some string of at most 8 bytes is not ASCII, so J2_U8 must be defined

  void count_string(const std::string &str, bool force = false)
  {
    if (!(has_non_ascii && needs_short_u8) && !is_ascii(str)) {
      has_non_ascii = true;
      needs_short_u8 = needs_short_u8 || str.size() <= 8u;
    }
    if (force || str.length() >= min_string_length) {
      const auto [it, inserted] = string_counts.try_emplace(str, 0);
      if (inserted) string_order.push_back(&*it);
      ++it->second;
    }
  }

  void generate_definitions()
  {
    auto pool = make_literal_pool(string_order);
    pool_prelude = std::move(pool.prelude);
    pool_epilogue = std::move(pool.epilogue);
    for (const auto *entry : string_order) {
      const auto &[str, count] = *entry;
      std::string repr;
      if (str.size() > 8u) {
        if (auto it = pool.refs.find(str); it != pool.refs.end()) {
          if (!it->second.block_definition.empty()) definitions.emplace_back(std::move(it->second.block_definition));
          repr = std::move(it->second.expression);
        } else {
          const auto id = lit_counter++;
          definitions.emplace_back(
            std::format("alignas(basicType) constexpr basicType l{}[] = RAW_LIT({});", id, string_literal(str)));
          repr = std::format("J2V(l{})", id);
        }
        if (count == 1) string_to_var[str] = repr;
      } else {
        repr = format_json_string(str);
      }
      if (count > 1) {
        std::string var_name = std::format("s{}", var_counter++);
        string_to_var[str] = var_name;
        definitions.emplace_back(std::format("constexpr json {}{{ {} }};", var_name, repr));
      }
    }
    if (!definitions.empty()) definitions.emplace_back();
  }

  std::string get_string_representation(const std::string &str)
  {
    auto it = string_to_var.find(str);
    if (it != string_to_var.end()) {
      return it->second;
    } else {
      return format_json_string(str);
    }
  }

  const std::vector<std::string> &get_definitions() const { return definitions; }
  std::size_t get_reused_count() const
  {
    return static_cast<std::size_t>(
      std::ranges::count_if(string_to_var, [this](const auto &entry) { return string_counts.at(entry.first) > 1; }));
  }
  int32_t get_total_references_saved() const
  {
    int32_t count = 0;
    for (const auto &[str, _] : string_to_var) { count += string_counts.at(str) - 1; }
    return count;
  }
};

struct DuplicateTracker
{
  using Entry = std::pair<const nlohmann::ordered_json, int>;
  std::unordered_map<nlohmann::ordered_json, int, JsonHasher, JsonEqual> counts;
  std::vector<const Entry *> order;// first-seen document order
  std::unordered_map<nlohmann::ordered_json, std::string, JsonHasher, JsonEqual> value_to_var;
  std::set<std::string> processed_vars;
  std::size_t counter = 0;
  const std::string prefix;
  std::size_t min_size = 1;

  DuplicateTracker(std::string p) : prefix(std::move(p)) {}

  void track(const nlohmann::ordered_json &value)
  {
    if ((value.is_object() || value.is_array()) && value.size() >= min_size) {
      const auto [it, inserted] = counts.try_emplace(value, 0);
      if (inserted) order.push_back(&*it);
      ++it->second;
    }
  }

  void prepare_variables()
  {
    for (const auto *entry : order) {
      if (entry->second > 1) { value_to_var[entry->first] = std::format("{}{}", prefix, counter++); }
    }
  }

  std::size_t get_reused_count() const { return value_to_var.size(); }

  int32_t get_total_references_saved() const
  {
    int32_t total = 0;
    for (const auto &[val, var] : value_to_var) { total += counts.at(val) - 1; }
    return total;
  }
};

void analyze_containers(const nlohmann::ordered_json &value,
  DuplicateTracker &object_tracker,
  DuplicateTracker &array_tracker)
{
  if (!value.is_object() && !value.is_array()) return;
  (value.is_object() ? object_tracker : array_tracker).track(value);
  for (const auto &child : value) analyze_containers(child, object_tracker, array_tracker);
}

// Counts the strings that are actually emitted: a repeated container is emitted once, so its contents count once.
void analyze_strings(const nlohmann::ordered_json &value,
  StringDuplicateTracker &string_tracker,
  const DuplicateTracker &object_tracker,
  const DuplicateTracker &array_tracker,
  std::set<std::string_view> &emitted)
{
  if (value.is_object() || value.is_array()) {
    const auto &tracker = value.is_object() ? object_tracker : array_tracker;
    if (const auto shared = tracker.value_to_var.find(value);
        shared != tracker.value_to_var.end() && !emitted.insert(shared->second).second)
      return;
    for (auto item = value.begin(); item != value.end(); ++item) {
      if (value.is_object()) string_tracker.count_string(item.key(), true);
      analyze_strings(*item, string_tracker, object_tracker, array_tracker, emitted);
    }
  } else if (value.is_string()) {
    string_tracker.count_string(value.get_ref<const std::string &>());
  }
}

std::string compile_dispatch(const nlohmann::ordered_json &value,
  std::size_t &obj_count,
  std::vector<std::string> &lines,
  StringDuplicateTracker &string_tracker,
  DuplicateTracker &object_tracker,
  DuplicateTracker &array_tracker);

bool is_indexed_object(const nlohmann::ordered_json &value)
{
  return value.is_object() && value.size() >= 64u && value.size() < 0xFFFFu;
}

bool is_dense_object(const nlohmann::ordered_json &value)
{
  if (!value.is_object() || value.size() < 4u) return false;
  std::size_t index = 0;
  for (auto item = value.begin(); item != value.end(); ++item, ++index) {
    char digits[24];
    const auto end = std::to_chars(digits, digits + sizeof digits, index).ptr;
    if (item.key() != std::string_view(digits, static_cast<std::size_t>(end - digits))) return false;
  }
  return true;
}

std::string generate_node_body(const nlohmann::ordered_json &value,
  std::size_t &obj_count,
  std::vector<std::string> &lines,
  StringDuplicateTracker &string_tracker,
  DuplicateTracker &object_tracker,
  DuplicateTracker &array_tracker)
{
  const auto current_object_number = obj_count++;
  const std::string obj_name = std::format("d{}", current_object_number);

  if (value.is_object()) {
    std::vector<std::string> pairs;
    for (auto itr = value.begin(); itr != value.end(); ++itr) {
      const auto key_repr = string_tracker.get_string_representation(itr.key());
      pairs.emplace_back(std::format("{{{}, {}}},",
        key_repr,
        compile_dispatch(*itr, obj_count, lines, string_tracker, object_tracker, array_tracker)));
    }

    lines.emplace_back(
      std::format("alignas(json) constexpr std::array<value_pair_t, {}> {} = {{{{", pairs.size(), obj_name));
    for (const auto &pair : pairs) { lines.emplace_back(std::format("  {}", pair)); }
    lines.emplace_back("}};");
    if (is_dense_object(value)) return std::format("dense_object_t{{object_t{{{}}}}}", obj_name);
    if (is_indexed_object(value)) {
      if (current_object_number == 0u && value.size() >= 128u && value.size() < 255u) {
        lines.emplace_back(R"(struct alignas(16) root_storage {
  decltype(json2cpp::detail::make_key_index(d0)) slots;
  std::array<value_pair_t, d0.size() + 1> entries{};
  decltype(json2cpp::detail::make_value_hashes(d0)) hashes;
  constexpr root_storage()
  {
    if consteval {
      slots = json2cpp::detail::make_key_index(d0);
      hashes = json2cpp::detail::make_value_hashes(d0);
      entries = json2cpp::detail::make_indexed_entries(d0, slots, hashes);
    } else {
      throw "root_storage must be constant initialized";
    }
  }
};
constexpr root_storage root_data;)");
        return std::format("indexed_object_ref_t{{root_data.entries.data() + 1u, {}}}", value.size());
      }
      lines.emplace_back(
        std::format("constexpr auto {}_key_index = json2cpp::detail::make_key_index({});", obj_name, obj_name));
      lines.emplace_back(
        std::format("constexpr auto {}_value_hashes = json2cpp::detail::make_value_hashes({});", obj_name, obj_name));
      lines.emplace_back(std::format(
        "alignas(json) constexpr auto {}_indexed = json2cpp::detail::make_indexed_entries({}, {}_key_index, "
        "{}_value_hashes);",
        obj_name,
        obj_name,
        obj_name,
        obj_name));
      return std::format("indexed_object_ref_t{{{}_indexed.data() + 1u, {}}}", obj_name, value.size());
    }
    return std::format("object_t{{{}}}", obj_name);

  } else if (value.is_array()) {
    std::vector<std::string> entries;
    for (const auto &child : value) {
      entries.emplace_back(std::format(
        "{{{}}},", compile_dispatch(child, obj_count, lines, string_tracker, object_tracker, array_tracker)));
    }

    lines.emplace_back(std::format("alignas(json) constexpr std::array<json, {}> {} = {{{{", entries.size(), obj_name));
    for (const auto &entry : entries) { lines.emplace_back(std::format("  {}", entry)); }
    lines.emplace_back("}};");
    return std::format("array_t{{{}}}", obj_name);
  }

  return "";
}


std::string compile_dispatch(const nlohmann::ordered_json &value,
  std::size_t &obj_count,
  std::vector<std::string> &lines,
  StringDuplicateTracker &string_tracker,
  DuplicateTracker &object_tracker,
  DuplicateTracker &array_tracker)
{
  if (value.is_object() || value.is_array()) {
    auto &tracker = value.is_object() ? object_tracker : array_tracker;
    const auto shared = tracker.value_to_var.find(value);
    if (shared != tracker.value_to_var.end()) {
      const auto &var_name = shared->second;
      if (tracker.processed_vars.insert(var_name).second) {
        auto body = generate_node_body(value, obj_count, lines, string_tracker, object_tracker, array_tracker);
        lines.emplace_back(std::format("constexpr auto {} = json{{ {} }};", var_name, body));
      }
      return var_name;
    }
    return generate_node_body(value, obj_count, lines, string_tracker, object_tracker, array_tracker);
  } else if (value.is_number_float()) {
    return std::format("double{{{:#}}}", value.get<double>());
  } else if (value.is_number_unsigned()) {
    return std::format("std::uint64_t{{{}u}}", value.get<std::uint64_t>());
  } else if (value.is_number()) {
    const auto v = value.get<std::int64_t>();
    if (v == std::numeric_limits<std::int64_t>::min()) return "std::int64_t{-9223372036854775807 - 1}";
    return std::format("std::int64_t{{{}}}", v);
  } else if (value.is_boolean()) {
    return std::format("bool{{{}}}", value.get<bool>());
  } else if (value.is_string()) {
    return string_tracker.get_string_representation(value.get_ref<const std::string &>());
  } else if (value.is_null()) {
    return "std::nullptr_t{}";
  }

  return "unhandled";
}

compile_results compile_impl(const std::string_view original_name, const nlohmann::ordered_json &json)
{
  const std::string document_name = sanitize_identifier(original_name);
  StringDuplicateTracker string_tracker;
  DuplicateTracker object_tracker("o");
  DuplicateTracker array_tracker("a");
  compile_results results;

  analyze_containers(json, object_tracker, array_tracker);
  object_tracker.prepare_variables();
  array_tracker.prepare_variables();
  std::set<std::string_view> emitted;
  analyze_strings(json, string_tracker, object_tracker, array_tracker, emitted);
  string_tracker.generate_definitions();

  results.hpp.emplace_back(std::format("#ifndef {}_COMPILED_JSON", document_name));
  results.hpp.emplace_back(std::format("#define {}_COMPILED_JSON", document_name));
  results.hpp.emplace_back("#include <json2cpp/json2cpp.hpp>");
  results.hpp.emplace_back(std::format("namespace compiled_json::{} {{", document_name));
  results.hpp.emplace_back("  const json2cpp::json &get();");
  results.hpp.emplace_back("}");
  results.hpp.emplace_back("#endif");

  results.impl.emplace_back(std::format("#ifndef {}_COMPILED_JSON_IMPL", document_name));
  results.impl.emplace_back(std::format("#define {}_COMPILED_JSON_IMPL", document_name));
  results.impl.emplace_back("#include <json2cpp/json2cpp.hpp>");
  static constexpr std::string_view short_u8_helper = R"j2(
  #ifdef JSON2CPP_USE_UTF16
  #define J2_U8(str) u"" str ""sv
  #else
  template<std::size_t N> consteval json j2_u8(const char8_t (&text)[N]) noexcept
  {
    static_assert(N <= 9);
    char buf[N]{};
    for (std::size_t i = 0; i < N; ++i) buf[i] = static_cast<char>(text[i]);
    return std::string_view{ buf, N - 1 };
  }
  #define J2_U8(str) j2_u8(u8"" str)
  #endif)j2";
  results.impl.emplace_back(std::format(R"(
using namespace std::literals::string_view_literals;
namespace compiled_json::{}::impl {{
  #ifdef JSON2CPP_USE_UTF16
  typedef char16_t basicType;
  #define RAW_PREFIX(str) u"" str ""sv
  #define RAW_LIT(...) u"" __VA_ARGS__
  #else
  typedef char basicType;
  #define RAW_PREFIX(str) str ""sv
  #define RAW_LIT(...) {}__VA_ARGS__
  #endif
  template<std::size_t N> constexpr std::basic_string_view<basicType> J2V(const basicType (&text)[N]) noexcept
  {{
    return {{ text, N - 1 }};
  }}
  using json = json2cpp::basic_json<basicType>;
  using array_t = json2cpp::basic_array_t<basicType>;
  using object_t = json2cpp::basic_object_t<basicType>;
  using dense_object_t = json2cpp::basic_dense_object_t<basicType>;
  using indexed_object_ref_t = json2cpp::basic_indexed_object_ref_t<basicType>;
  using value_pair_t = json2cpp::basic_value_pair_t<basicType>;{}
  )",
    document_name,
    string_tracker.has_non_ascii ? "u8\"\" " : "",
    string_tracker.needs_short_u8 ? short_u8_helper : std::string_view{}));

  if (!string_tracker.pool_prelude.empty()) results.impl.emplace_back(string_tracker.pool_prelude);
  const auto &string_defs = string_tracker.get_definitions();
  results.impl.insert(results.impl.end(), string_defs.begin(), string_defs.end());

  std::size_t obj_count = 0;
  const auto last_obj_name =
    compile_dispatch(json, obj_count, results.impl, string_tracker, object_tracker, array_tracker);

  const std::string undefs = string_tracker.pool_epilogue + (string_tracker.needs_short_u8 ? "#undef J2_U8\n" : "");
  results.impl.emplace_back(std::format(R"(
  constexpr auto document = json{{ {} }};
{}  #undef RAW_PREFIX
  #undef RAW_LIT
}}
#endif)",
    last_obj_name,
    undefs));

  std::cout << obj_count << " JSON nodes emitted.\n";
  const auto report_reuse = [](std::string_view kind, std::string_view threshold, const auto &tracker, auto minimum) {
    if (const auto reused = tracker.get_reused_count(); reused != 0u)
      std::cout << reused << " duplicate " << kind << " reused (" << threshold << ": " << minimum << "), saving "
                << tracker.get_total_references_saved() << " references.\n";
  };
  report_reuse("strings", "min length", string_tracker, string_tracker.min_string_length);
  report_reuse("arrays", "min size", array_tracker, array_tracker.min_size);
  report_reuse("objects", "min size", object_tracker, object_tracker.min_size);

  return results;
}


}// namespace

compile_results compile(const std::string_view document_name, const nlohmann::json &json)
{
  return compile_impl(document_name, nlohmann::ordered_json(json));
}

compile_results compile(const std::string_view document_name, const std::filesystem::path &filename)
{
  std::cout << "Loading file: '" << filename.string() << "'\n";
  std::ifstream input(filename);
  if (!input) throw std::runtime_error(std::format("Unable to open input file '{}'", filename.string()));

  // parse() requires the whole file to be one JSON value; operator>> stops after the first
  // value and would silently drop anything that follows it.
  nlohmann::ordered_json document;
  try {
    document = nlohmann::ordered_json::parse(input);
  } catch (const nlohmann::ordered_json::parse_error &error) {
    // nlohmann's message already carries the line and column; add the file it refers to.
    throw std::runtime_error(std::format("Unable to parse input file '{}': {}", filename.string(), error.what()));
  }
  std::cout << "File loaded\n";
  return compile_impl(document_name, document);
}

void write_compilation(std::string_view document_name,
  const compile_results &results,
  const std::filesystem::path &base_output)
{
  const std::string sanitized_name = sanitize_identifier(document_name);
  const auto append_extension = [](std::filesystem::path name, std::string_view ext) { return name += ext; };
  const auto hpp_name = append_extension(base_output, ".hpp");
  const auto cpp_name = append_extension(base_output, ".cpp");
  const auto impl_name = append_extension(base_output, "_impl.hpp");

  if (const auto parent = base_output.parent_path(); !parent.empty()) std::filesystem::create_directories(parent);

  const auto write_lines = [](const std::filesystem::path &path, const std::vector<std::string> &lines) {
    std::ofstream output(path);
    if (!output) throw std::runtime_error(std::format("Unable to open output file '{}'", path.string()));
    for (const auto &line : lines) output << line << '\n';
    output.flush();
    if (!output) throw std::runtime_error(std::format("Unable to write output file '{}'", path.string()));
  };

  write_lines(hpp_name, results.hpp);
  write_lines(impl_name, results.impl);

  std::ofstream cpp(cpp_name);
  if (!cpp) throw std::runtime_error(std::format("Unable to open output file '{}'", cpp_name.string()));
  cpp << std::format("#include \"{}\"\n", impl_name.filename().string());
  cpp << std::format(
    "namespace compiled_json::{} {{\nconst json2cpp::json &get() {{ return compiled_json::{}::impl::document; }}\n}}\n",
    sanitized_name,
    sanitized_name);
  cpp.flush();
  if (!cpp) throw std::runtime_error(std::format("Unable to write output file '{}'", cpp_name.string()));
}

void compile_to(const std::string_view document_name,
  const nlohmann::json &json,
  const std::filesystem::path &base_output)
{
  write_compilation(document_name, compile(document_name, json), base_output);
}

void compile_to(const std::string_view document_name,
  const std::filesystem::path &filename,
  const std::filesystem::path &base_output)
{
  write_compilation(document_name, compile(document_name, filename), base_output);
}
