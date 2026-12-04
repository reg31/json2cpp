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

UnicodeLiteral unicode_literal(std::string_view str, std::string *octal = nullptr)
{
  UnicodeLiteral result;
  std::size_t run_begin = 0;
  const auto flush_ascii = [&](const std::size_t run_end) {
    if (run_end == run_begin) return;
    const auto escaped = escape_string(str.substr(run_begin, run_end - run_begin));
    if (octal) *octal += escaped;
    result.text += escaped;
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

    if (octal)
      for (std::size_t offset = 0; offset < length; ++offset)
        *octal += std::format("\\{:03o}", static_cast<unsigned>(unit(position + offset)));
    result.text += code_point < 0x10000u ? std::format("\\u{:04X}", code_point) : std::format("\\U{:08X}", code_point);
    result.units += code_point < 0x10000u ? 1u : 2u;
    position += length;
    run_begin = position;
  }
  flush_ascii(str.size());
  return result;
}

// Ordinary literals use octal bytes in UTF-8 and universal character names in UTF-16.
std::string string_literal(const std::string &str)
{
  if (is_ascii(str)) return std::format("\"{}\"", escape_string(str));
  std::string narrow;
  const auto wide = unicode_literal(str, &narrow);
  return std::format("RAW_ENC(\"{}\", \"{}\")", narrow, wide.text);
}

std::string format_json_string(const std::string &str) { return std::format("RAW_PREFIX({})", string_literal(str)); }

struct LiteralPool
{
  struct Reference
  {
    std::string expression;
    std::string block_definition;
  };
  std::unordered_map<std::string_view, Reference> refs;
  std::string prelude;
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

LiteralPool make_literal_pool(const std::unordered_map<std::string, int> &strings)
{
  constexpr unsigned offset_bits = 11;
  constexpr std::size_t block_capacity = 1u << offset_bits;
  constexpr std::size_t inline_bytes = sizeof(std::uint64_t);
  std::size_t unicode_bytes = 0;
  std::size_t max_length = 0;
  std::vector<std::string_view> text;
  for (const auto &[str, count] : strings) {
    if (str.size() <= inline_bytes) continue;
    text.emplace_back(str);
    if (str.size() >= block_capacity) continue;
    max_length = std::max(max_length, str.size());
    unicode_bytes += static_cast<std::size_t>(
      std::ranges::count_if(str, [](char c) { return static_cast<unsigned char>(c) >= 0x80u; }));
  }
  // Small or mostly ASCII documents do not benefit enough to change their layout.
  if (unicode_bytes < 32 * 1024) return {};

  const unsigned length_bits = static_cast<unsigned>(std::bit_width(max_length));
  const unsigned utf16_shift = 2 * offset_bits + length_bits;
  LiteralPool result;
  result.refs.reserve(text.size());
  result.prelude = std::format(R"(
#ifdef JSON2CPP_USE_UTF16
#define J2_TEXT u""
#define J2_UTF8(...)
#define J2_INLINE(b,p,s) J2V(u"" s)
#else
#define J2_TEXT u8""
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
  alignas(basicType) constexpr basicType j2_##b[] = J2_TEXT __VA_ARGS__; \
  static_assert(sizeof(j2_##b) / sizeof(basicType) == (sizeof(basicType) == 1 ? n8 : n16)); \
  consteval auto b(unsigned long long p) noexcept {{ return j2_pool_ref(j2_##b,p); }}
)",
    block_capacity - 1,
    2 * offset_bits,
    (1u << length_bits) - 1u,
    offset_bits,
    utf16_shift);

  std::size_t block_id = 0;
  for (std::size_t first = 0; first < text.size();) {
    std::size_t size8 = 0, end = first;
    while (end < text.size() && text[end].size() < block_capacity - size8) size8 += text[end++].size() + 1;
    if (first == end) {// Oversized literals stay on the ordinary path.
      ++first;
      continue;
    }

    constexpr std::string_view digits = "0123456789abcdefghijklmnopqrstuvwxyz";
    auto id = block_id++;
    std::string name;
    do {
      name += digits[id % digits.size()];
      id /= digits.size();
    } while (id != 0);
    name += 'b';
    std::ranges::reverse(name);

    std::vector<UnicodeLiteral> literals;
    for (std::size_t i = first; i != end; ++i) literals.emplace_back(unicode_literal(text[i]));
    const auto inline16 = [](const UnicodeLiteral &s) { return s.units <= inline_bytes / sizeof(char16_t); };
    const auto first_wide = static_cast<std::size_t>(std::ranges::find_if_not(literals, inline16) - literals.begin());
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
    const auto append = [&](std::string_view spelling, bool narrow) {
      if (narrow != only_utf8) flush();
      only_utf8 = narrow;
      fragment += spelling;
    };

    // GCC emits these arrays in reverse declaration order; retain their byte order within the block.
    for (std::size_t i = literals.size(); i-- != 0;) {
      const auto &lit = literals[i];
      const auto str = text[first + i];
      const bool narrow = inline16(lit);// The old UTF-16 build does not emit storage for inline strings.
      const auto packed = (std::uint64_t{ lit.units } << utf16_shift)
                          | (std::uint64_t{ str.size() } << (2 * offset_bits)) | (std::uint64_t{ off16 } << offset_bits)
                          | off8;
      auto expr = narrow ? std::format("J2_INLINE({},0x{:x},\"{}\")", name, packed, lit.text)
                         : std::format("{}(0x{:x})", name, packed);
      result.refs.emplace(str, LiteralPool::Reference{ std::move(expr), {} });
      append(lit.text, narrow);
      if (i != 0) {
        const char next = text[first + i - 1].front();
        append(next >= '0' && next <= '7' ? "\\000" : "\\0", narrow || i <= first_wide);
      }
      off8 += str.size() + 1;
      if (!narrow) off16 += lit.units + 1;
    }
    flush();
    result.refs.at(text[first]).block_definition =
      std::format("J2_BLOCK({},{},{},\n{});", name, size8, std::max<std::size_t>(off16, 1), pieces);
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
  std::unordered_map<std::string, std::string> string_to_var;
  std::vector<std::string> definitions;
  std::string pool_prelude;
  std::size_t counter = 0;
  std::size_t min_string_length = 4;
  bool needs_dual_encoding = false;// some key or string is not ASCII, so RAW_ENC must be defined

  void count_string(const std::string &str, bool force = false)
  {
    if (!needs_dual_encoding && !is_ascii(str)) needs_dual_encoding = true;
    if (force || str.length() >= min_string_length) { string_counts[str]++; }
  }

  void generate_definitions()
  {
    auto pool = needs_dual_encoding ? make_literal_pool(string_counts) : LiteralPool{};
    pool_prelude = std::move(pool.prelude);
    for (const auto &[str, count] : string_counts) {
      std::string repr;
      if (str.size() > 8u) {
        const auto id = counter++;
        if (auto it = pool.refs.find(str); it != pool.refs.end()) {
          if (!it->second.block_definition.empty()) definitions.emplace_back(std::move(it->second.block_definition));
          repr = std::move(it->second.expression);
        } else {
          definitions.emplace_back(
            std::format("alignas(basicType) constexpr basicType l{}[] = RAW_LIT({});", id, string_literal(str)));
          repr = std::format("J2V(l{})", id);
        }
        if (count == 1) string_to_var[str] = repr;
      } else {
        repr = format_json_string(str);
      }
      if (count > 1) {
        std::string var_name = std::format("s{}", counter++);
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
  std::unordered_map<nlohmann::ordered_json, int, JsonHasher, JsonEqual> counts;
  std::unordered_map<nlohmann::ordered_json, std::string, JsonHasher, JsonEqual> value_to_var;
  std::set<std::string> processed_vars;
  std::size_t counter = 0;
  const std::string prefix;
  std::size_t min_size = 1;

  DuplicateTracker(std::string p) : prefix(std::move(p)) {}

  void track(const nlohmann::ordered_json &value)
  {
    if (value.is_object() && value.size() >= min_size) {
      counts[value]++;
    } else if (value.is_array() && value.size() >= min_size) {
      counts[value]++;
    }
  }

  void prepare_variables()
  {
    for (const auto &[value, count] : counts) {
      if (count > 1) { value_to_var[value] = std::format("{}{}", prefix, counter++); }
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

void analyze_for_duplicates(const nlohmann::ordered_json &value,
  StringDuplicateTracker &string_tracker,
  DuplicateTracker &object_tracker,
  DuplicateTracker &array_tracker)
{
  if (value.is_object()) {
    object_tracker.track(value);
    for (auto itr = value.begin(); itr != value.end(); ++itr) {
      string_tracker.count_string(itr.key(), true);
      analyze_for_duplicates(*itr, string_tracker, object_tracker, array_tracker);
    }
  } else if (value.is_array()) {
    array_tracker.track(value);
    for (const auto &item : value) { analyze_for_duplicates(item, string_tracker, object_tracker, array_tracker); }
  } else if (value.is_string()) {
    string_tracker.count_string(value.get<std::string>());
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
  for (auto item = value.begin(); item != value.end(); ++item, ++index)
    if (item.key() != std::to_string(index)) return false;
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
        lines.emplace_back(std::format("constexpr auto {} = json{{{{ {} }}}};", var_name, body));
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
    return string_tracker.get_string_representation(value.get<std::string>());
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

  analyze_for_duplicates(json, string_tracker, object_tracker, array_tracker);
  string_tracker.generate_definitions();
  object_tracker.prepare_variables();
  array_tracker.prepare_variables();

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
  results.impl.emplace_back(std::format(R"(
using namespace std::literals::string_view_literals;
namespace compiled_json::{}::impl {{
  #ifdef JSON2CPP_USE_UTF16
  typedef char16_t basicType;
  #define RAW_PREFIX(str) u"" str ""sv
  #define RAW_LIT(str) u"" str
  #else
  typedef char basicType;
  #define RAW_PREFIX(str) str ""sv
  #define RAW_LIT(str) str
  #endif{}
  template<std::size_t N> constexpr std::basic_string_view<basicType> J2V(const basicType (&text)[N]) noexcept
  {{
    return {{ text, N - 1 }};
  }}
  using json = json2cpp::basic_json<basicType>;
  using array_t = json2cpp::basic_array_t<basicType>;
  using object_t = json2cpp::basic_object_t<basicType>;
  using dense_object_t = json2cpp::basic_dense_object_t<basicType>;
  using indexed_object_ref_t = json2cpp::basic_indexed_object_ref_t<basicType>;
  using value_pair_t = json2cpp::basic_value_pair_t<basicType>;
  )",
    document_name,
    string_tracker.needs_dual_encoding ? R"(
  #ifdef JSON2CPP_USE_UTF16
  #define RAW_ENC(utf8, utf16) utf16
  #else
  #define RAW_ENC(utf8, utf16) utf8
  #endif)"
                                       : ""));

  if (!string_tracker.pool_prelude.empty()) results.impl.emplace_back(string_tracker.pool_prelude);
  const auto &string_defs = string_tracker.get_definitions();
  results.impl.insert(results.impl.end(), string_defs.begin(), string_defs.end());

  std::size_t obj_count = 0;
  const auto last_obj_name =
    compile_dispatch(json, obj_count, results.impl, string_tracker, object_tracker, array_tracker);

  if (!string_tracker.pool_prelude.empty())
    results.impl.emplace_back("#undef J2_BLOCK\n#undef J2_INLINE\n#undef J2_UTF8\n#undef J2_TEXT");
  results.impl.emplace_back(std::format(R"(
  constexpr auto document = json{{{{ {} }}}};
  #undef RAW_PREFIX
  #undef RAW_LIT{}
}}
#endif)",
    last_obj_name,
    string_tracker.needs_dual_encoding ? "\n  #undef RAW_ENC" : ""));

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
