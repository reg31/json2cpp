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

#ifndef CONSTEXPR_JSON_HPP_INCLUDED
#define CONSTEXPR_JSON_HPP_INCLUDED

#include <array>
#include <bit>
#include <cassert>
#include <concepts>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>
#include <stdexcept>
#include <string_view>
#include <type_traits>
#include <utility>

#if defined(_MSC_VER)
#define JSON2CPP_LOOKUP __declspec(noinline)
#define JSON2CPP_FIND __declspec(noinline)
#elif defined(__GNUC__) || defined(__clang__)
#define JSON2CPP_LOOKUP [[gnu::noinline]]
#define JSON2CPP_FIND [[gnu::noinline, gnu::pure]]
#else
#define JSON2CPP_LOOKUP
#define JSON2CPP_FIND
#endif

namespace json2cpp {

template<typename CharType> struct basic_json;

namespace detail {
  template<typename Exception> [[noreturn]] constexpr void throw_exception(const char *msg)
  {
    if consteval {
      throw msg;
    } else {
      throw Exception(msg);
    }
  }

  [[noreturn]] constexpr void throw_out_of_range(const char *msg) { throw_exception<std::out_of_range>(msg); }

  [[noreturn]] constexpr void throw_domain_error(const char *msg) { throw_exception<std::domain_error>(msg); }

  template<typename CharType> constexpr uint64_t load_le(const CharType *p, size_t count) noexcept
  {
    uint64_t word = 0;
    for (size_t i = 0; i < count; ++i)
      word |= uint64_t{ static_cast<std::make_unsigned_t<CharType>>(p[i]) } << (i * 8u * sizeof(CharType));
    return word;
  }

  template<typename CharType> inline uint64_t load_tail(const CharType *p, size_t count, bool word_before) noexcept
  {
    const auto bytes = count * sizeof(CharType);
    const auto *b = reinterpret_cast<const unsigned char *>(p);
    if (word_before) {
      uint64_t word = 0;
      std::memcpy(&word, b + bytes - sizeof word, sizeof word);
      return word >> ((sizeof word - bytes) * 8u);
    }
    if (bytes >= 4u) {
      uint32_t lo = 0;
      uint32_t hi = 0;
      std::memcpy(&lo, b, sizeof lo);
      std::memcpy(&hi, b + bytes - sizeof hi, sizeof hi);
      return lo | (uint64_t{ hi } << ((bytes - sizeof hi) * 8u));
    }
    if (bytes >= 2u) {
      uint16_t lo = 0;
      uint16_t hi = 0;
      std::memcpy(&lo, b, sizeof lo);
      std::memcpy(&hi, b + bytes - sizeof hi, sizeof hi);
      return lo | (uint64_t{ hi } << ((bytes - sizeof hi) * 8u));
    }
    return b[0];
  }

  template<typename CharType> constexpr uint32_t hash_key(std::basic_string_view<CharType> str) noexcept
  {
    constexpr size_t per_word = sizeof(uint64_t) / sizeof(CharType);
    uint64_t h = 0x9e3779b97f4a7c15ull ^ str.size();
    const CharType *p = str.data();
    size_t remaining = str.size();
    for (; remaining >= per_word; remaining -= per_word, p += per_word) {
      uint64_t word = 0;
      if consteval {
        word = load_le(p, per_word);
      } else {
        if constexpr (std::endian::native == std::endian::little)
          std::memcpy(&word, p, sizeof word);
        else
          word = load_le(p, per_word);
      }
      h = (h ^ word) * 0xbf58476d1ce4e5b9ull;
      h ^= h >> 31u;
    }
    if (remaining != 0u) {
      uint64_t tail = 0;
      if consteval {
        tail = load_le(p, remaining);
      } else {
        if constexpr (std::endian::native == std::endian::little)
          tail = load_tail(p, remaining, str.size() >= per_word);
        else
          tail = load_le(p, remaining);
      }
      h = (h ^ tail) * 0x94d049bb133111ebull;
      h ^= h >> 29u;
    }
    h *= 0xff51afd7ed558ccdull;
    h ^= h >> 32u;
    const auto result = static_cast<uint32_t>(h) & 0x0FFFFFFFu;
    return result != 0u ? result : 1u;
  }

  template<typename T, typename CharType>
  concept string_like = !std::same_as<std::remove_cvref_t<T>, basic_json<CharType>>
                        && (std::convertible_to<T, std::basic_string_view<CharType>> || requires(const T &value) {
                             { value.data() } -> std::convertible_to<const CharType *>;
                             { value.size() } -> std::convertible_to<size_t>;
                           });

  template<typename CharType, typename T>
  constexpr std::basic_string_view<CharType> make_string_view(const T &value) noexcept
  {
    if constexpr (std::convertible_to<T, std::basic_string_view<CharType>>)
      return std::basic_string_view<CharType>(value);
    else
      return { value.data(), static_cast<size_t>(value.size()) };
  }

  template<typename CharType> constexpr bool same_chars(const CharType *a, const CharType *b, size_t n) noexcept
  {
    constexpr size_t per_word = sizeof(uint64_t) / sizeof(CharType);
    if consteval {
      for (size_t i = 0; i < n; ++i)
        if (a[i] != b[i]) return false;
      return true;
    } else {
      if (n < per_word) {
        for (size_t i = 0; i < n; ++i)
          if (a[i] != b[i]) return false;
        return true;
      }
      uint64_t x = 0;
      uint64_t y = 0;
      for (size_t i = 0; i + per_word < n; i += per_word) {
        std::memcpy(&x, a + i, sizeof x);
        std::memcpy(&y, b + i, sizeof y);
        if (x != y) return false;
      }
      std::memcpy(&x, a + n - per_word, sizeof x);
      std::memcpy(&y, b + n - per_word, sizeof y);
      return x == y;
    }
  }

  template<typename CharType, size_t N>
  constexpr std::basic_string_view<CharType> array_view(const CharType (&str)[N]) noexcept
  {
    const CharType *end = std::char_traits<CharType>::find(str, N, CharType{});
    return { str, end != nullptr ? static_cast<size_t>(end - str) : N };
  }

  template<typename CharType, size_t N>
  constexpr std::basic_string_view<CharType> literal_view(const CharType (&str)[N]) noexcept
  {
    return { str, N - (str[N - 1u] == CharType{} ? 1u : 0u) };
  }

  template<std::integral T> [[nodiscard]] constexpr bool float_fits([[maybe_unused]] double v) noexcept
  {
    if constexpr (std::same_as<std::remove_cv_t<T>, bool>) {
      return true;
    } else {
      constexpr double magnitude = 2.0 * static_cast<double>(std::numeric_limits<T>::max() / 2 + 1);
      if constexpr (std::is_signed_v<T>)
        return (v >= -magnitude || v > -magnitude - 1.0) && v < magnitude;
      else
        return v > -1.0 && v < magnitude;
    }
  }

  template<typename Slot> struct indexed_key_header
  {
    const Slot *data;
    uint32_t mask;
  };
  struct indexed_value_header
  {
    const uint8_t *data;
  };

  template<typename CharType> struct CompileTimeKey
  {
    const CharType *data;
    uint32_t size;
    uint32_t hash;

    template<size_t N>
    consteval CompileTimeKey(const CharType (&str)[N]) noexcept
      : data(str), size(static_cast<uint32_t>(literal_view(str).size())), hash(hash_key(value()))
    {}

    [[nodiscard]] constexpr std::basic_string_view<CharType> value() const noexcept { return { data, size }; }
    constexpr operator std::basic_string_view<CharType>() const noexcept { return value(); }
  };
}// namespace detail

template<typename F, typename S> struct pair
{
  F first;
  S second;
};
template<typename CharType> using basic_value_pair_t = pair<basic_json<CharType>, basic_json<CharType>>;
template<typename CharType> using basic_object_t = std::span<const basic_value_pair_t<CharType>>;
template<typename CharType> struct basic_dense_object_t
{
  basic_object_t<CharType> value;
};
template<typename CharType> struct basic_indexed_object_ref_t
{
  const basic_value_pair_t<CharType> *entries;
  uint16_t size;
};
template<typename CharType> using basic_indexed_object_t = basic_indexed_object_ref_t<CharType>;
template<typename CharType> using basic_array_t = std::span<const basic_json<CharType>>;
template<typename CharType> using basic_items_t = basic_object_t<CharType>;
template<typename CharType> using basic_item_key_t = basic_json<CharType>;
template<typename CharType> using basic_item_view_t = basic_value_pair_t<CharType>;
template<typename CharType> using basic_entry_view_t = const basic_value_pair_t<CharType> *;

template<typename CharType> struct basic_json
{
  enum class Type : uint8_t { Null, Boolean, String, Integer, UInteger, Float, Array, Object };

private:
  static constexpr size_t capacity = sizeof(uint64_t) / sizeof(CharType);
  static constexpr uint32_t dense_object_mask = 1u << 4u;
  static constexpr uint32_t indexed_object_mask = 1u << 5u;
  static constexpr uint32_t object_kind_mask = 0b111u | dense_object_mask | indexed_object_mask;
  static constexpr uint32_t object_tag = static_cast<uint32_t>(Type::Object);
  static constexpr uint32_t wide_slots_bit = 1u << 31u;

  uint32_t length_ = 0;
  uint32_t metadata_ = 0;
  union {
    const basic_json *array_value;
    const basic_value_pair_t<CharType> *object_value;
    const uint8_t *byte_data;
    const uint16_t *word_data;
    const CharType *long_data;
    std::array<CharType, capacity> short_data;
    int64_t int_value;
    uint64_t uint_value;
    double float_value;
    bool boolean_value;
  } data_storage_;

  constexpr void set_metadata(Type t, size_t len, bool sorted, uint32_t hash_val) noexcept
  {
    assert(!std::cmp_greater(len, std::numeric_limits<uint32_t>::max()));
    length_ = static_cast<uint32_t>(len);
    metadata_ =
      (std::to_underlying(t) & 0b111u) | ((static_cast<uint32_t>(sorted) & 0b1) << 3) | ((hash_val & 0x0FFFFFFF) << 4);
  }

  [[nodiscard]] constexpr uint32_t object_kind() const noexcept { return metadata_ & object_kind_mask; }
  [[nodiscard]] constexpr bool is_dense_object() const noexcept
  {
    return object_kind() == (object_tag | dense_object_mask);
  }
  [[nodiscard]] constexpr bool is_indexed_object() const noexcept
  {
    return object_kind() == (object_tag | indexed_object_mask);
  }

  static constexpr uint32_t key_metadata(uint32_t hash) noexcept
  {
    return static_cast<uint32_t>(Type::String) | (hash << 4u);
  }
  [[nodiscard]] static constexpr bool
    key_matches(const basic_json &candidate, std::basic_string_view<CharType> key, uint32_t metadata) noexcept
  {
    return candidate.metadata_ == metadata && candidate.length_ == key.size()
           && detail::same_chars(candidate.data(), key.data(), key.size());
  }

  [[nodiscard]] constexpr size_t dense_index(std::basic_string_view<CharType> key) const noexcept
  {
    if (key.empty() || (key.size() > 1u && key.front() == static_cast<CharType>('0'))) return npos;
    size_t index = 0;
    for (const auto character : key) {
      if (character < static_cast<CharType>('0') || character > static_cast<CharType>('9')) return npos;
      const auto digit = static_cast<size_t>(character - static_cast<CharType>('0'));
      if (index > (std::numeric_limits<size_t>::max() - digit) / 10u) return npos;
      index = index * 10u + digit;
      if (index >= length_) return npos;
    }
    return index;
  }

  [[nodiscard]] constexpr size_t
    find_indexed(std::basic_string_view<CharType> key, uint32_t metadata, uint32_t hash) const noexcept
  {
    const auto *entries = data_storage_.object_value;
    const auto &header = entries[-1].first;
    const bool wide = (header.length_ & wide_slots_bit) != 0u;
    const auto mask = header.length_ & ~wide_slots_bit;
    for (auto slot = hash & mask;; slot = (slot + 1u) & mask) {
      const uint32_t encoded = wide ? header.data_storage_.word_data[slot] : header.data_storage_.byte_data[slot];
      if (encoded == 0u) return npos;
      if (key_matches(entries[encoded - 1u].first, key, metadata)) return encoded - 1u;
    }
  }

  JSON2CPP_FIND constexpr size_t find_sorted(const CharType *data, size_t size) const noexcept
  {
    const std::basic_string_view<CharType> key{ data, size };
    const auto *entries = data_storage_.object_value;
    auto *first = entries;
    auto count = length_;
    auto result = npos;
    while (count != 0u) {
      const auto step = count / 2u;
      const auto *middle = first + step;
      const auto order = middle->first.getString().compare(key);
      if (order < 0) {
        first = middle + 1u;
        count -= step + 1u;
      } else {
        if (order == 0) result = static_cast<size_t>(middle - entries);
        count = step;
      }
    }
    return result;
  }

  [[nodiscard]] constexpr size_t find_index_impl(const CharType *data, size_t size, uint32_t hash) const noexcept
  {
    const std::basic_string_view<CharType> key{ data, size };
    const auto metadata = key_metadata(hash);
    switch (object_kind()) {
    case object_tag: {
      if (length_ >= 256u && is_sorted_obj()) return find_sorted(data, size);
      const auto *entries = data_storage_.object_value;
      for (size_t i = 0; i < length_; ++i)
        if (key_matches(entries[i].first, key, metadata)) return i;
      return npos;
    }
    case object_tag | indexed_object_mask:
      return find_indexed(key, metadata, hash);
    case object_tag | dense_object_mask:
      return dense_index(key);
    default:
      return npos;
    }
  }

  JSON2CPP_FIND constexpr size_t find_index_raw(const CharType *data, size_t size, uint32_t hash) const noexcept
  {
    return find_index_impl(data, size, hash);
  }
  JSON2CPP_FIND constexpr size_t find_index_raw(const CharType *data, size_t size) const noexcept
  {
    return find_index_impl(data, size, calc_hash({ data, size }));
  }
  JSON2CPP_LOOKUP constexpr const basic_json &value_by_key(const CharType *data, size_t size, uint32_t hash) const
  {
    return value_or_throw(find_index_impl(data, size, hash));
  }

  [[nodiscard]] constexpr size_t find_index(std::basic_string_view<CharType> key) const noexcept
  {
    return is_dense_object() ? dense_index(key) : find_index_raw(key.data(), key.size());
  }

  [[nodiscard]] constexpr const basic_value_pair_t<CharType> *entry_at(size_t index) const noexcept
  {
    return index == npos ? nullptr : data_storage_.object_value + index;
  }

  [[nodiscard]] constexpr const basic_json &value_or_throw(size_t index) const
  {
    if (index == npos) [[unlikely]]
      detail::throw_out_of_range("Key not found");
    return data_storage_.object_value[index].second;
  }

  [[noreturn]] static constexpr void index_error(Type t)
  {
    if (t != Type::Array && t != Type::Object) detail::throw_domain_error("JSON value is not an array or object");
    detail::throw_out_of_range("Index out of range");
  }

  constexpr bool eq_bool(bool other) const noexcept { return is_boolean() && data_storage_.boolean_value == other; }

  constexpr bool eq_int(int64_t other) const noexcept
  {
    const auto t = type();
    return t == Type::Integer
             ? data_storage_.int_value == other
             : (t == Type::UInteger && other >= 0 && data_storage_.uint_value == static_cast<uint64_t>(other));
  }

  constexpr bool eq_uint(uint64_t other) const noexcept
  {
    const auto t = type();
    return t == Type::UInteger ? data_storage_.uint_value == other
                               : (t == Type::Integer && data_storage_.int_value >= 0
                                   && static_cast<uint64_t>(data_storage_.int_value) == other);
  }

  constexpr bool eq_float(double other) const noexcept
  {
    switch (type()) {
    case Type::Float:
      return data_storage_.float_value == other;
    case Type::Integer:
      return static_cast<double>(data_storage_.int_value) == other;
    case Type::UInteger:
      return static_cast<double>(data_storage_.uint_value) == other;
    default:
      return false;
    }
  }

  static constexpr bool equal_string_storage(const basic_json &lhs, const basic_json &rhs) noexcept
  {
    if (lhs.length_ != rhs.length_ || lhs.metadata_ != rhs.metadata_) return false;
    if (lhs.length_ <= capacity) return lhs.data_storage_.short_data == rhs.data_storage_.short_data;
    if !consteval {
      if (lhs.data_storage_.long_data == rhs.data_storage_.long_data) return true;
    }
    return detail::same_chars(lhs.data_storage_.long_data, rhs.data_storage_.long_data, lhs.length_);
  }

  constexpr bool eq_string(std::basic_string_view<CharType> other) const noexcept
  {
    return is_string() && length_ == other.size() && detail::same_chars(data(), other.data(), other.size());
  }

  constexpr bool eq_json(const basic_json &other) const noexcept
  {
    const auto t = type();
    if (this == &other) return true;
    if (t != other.type() || length_ != other.length_) return false;
    switch (t) {
    case Type::Null:
      return true;
    case Type::Boolean:
      return data_storage_.boolean_value == other.data_storage_.boolean_value;
    case Type::Integer:
      return data_storage_.int_value == other.data_storage_.int_value;
    case Type::UInteger:
      return data_storage_.uint_value == other.data_storage_.uint_value;
    case Type::Float:
      return data_storage_.float_value == other.data_storage_.float_value;
    case Type::String:
      return equal_string_storage(*this, other);
    case Type::Array:
      if (data_storage_.array_value == other.data_storage_.array_value) return true;
      for (size_t i = 0; i < length_; ++i)
        if (!(data_storage_.array_value[i] == other.data_storage_.array_value[i])) return false;
      return true;
    case Type::Object: {
      const auto lhs = data_storage_.object_value;
      const auto rhs = other.data_storage_.object_value;
      if (lhs == rhs) return true;
      if (is_dense_object() && other.is_dense_object()) {
        for (size_t i = 0; i < length_; ++i)
          if (!(lhs[i].second == rhs[i].second)) return false;
        return true;
      }
      for (size_t i = 0; i < length_; ++i) {
        const auto &a = lhs[i];
        const auto &b = rhs[i];
        if (!equal_string_storage(a.first, b.first) || !(a.second == b.second)) return false;
      }
      return true;
    }
    }
    return false;
  }

public:
  static constexpr size_t npos = static_cast<size_t>(-1);
  [[nodiscard]] static constexpr uint32_t calc_hash(std::basic_string_view<CharType> sv) noexcept
  {
    return detail::hash_key(sv);
  }
  static constexpr const basic_json &null_value() noexcept
  {
    static constexpr basic_json value{};
    return value;
  }

  [[nodiscard]] constexpr const basic_value_pair_t<CharType> *find_entry(std::basic_string_view<CharType> key,
    uint32_t target_hash) const noexcept
  {
    return entry_at(find_index_raw(key.data(), key.size(), target_hash));
  }

  [[nodiscard]] constexpr const basic_value_pair_t<CharType> *find_entry(
    std::basic_string_view<CharType> key) const noexcept
  {
    return entry_at(find_index(key));
  }

  template<size_t N>
  [[nodiscard]] constexpr const basic_value_pair_t<CharType> *find_entry(const CharType (&key)[N]) const noexcept
  {
    return find_entry(detail::literal_view(key));
  }

  template<size_t N>
  [[nodiscard]] constexpr const basic_value_pair_t<CharType> *find_entry(CharType (&key)[N]) const noexcept
  {
    return find_entry(detail::array_view(key));
  }

  template<typename Key>
  [[nodiscard]] constexpr const basic_value_pair_t<CharType> *find_entry(const Key &key) const noexcept
    requires(detail::string_like<Key, CharType> && !std::convertible_to<Key, std::basic_string_view<CharType>>)
  {
    return find_entry(detail::make_string_view<CharType>(key));
  }

  [[nodiscard]] constexpr const basic_value_pair_t<CharType> *find_entry(
    detail::CompileTimeKey<CharType> key) const noexcept
  {
    return entry_at(find_index_raw(key.data, key.size, key.hash));
  }

  [[nodiscard]] constexpr Type type() const noexcept { return static_cast<Type>(metadata_ & 0b111); }

  [[nodiscard]] constexpr size_t size() const noexcept { return length_; }

  [[nodiscard]] constexpr bool is_sorted_obj() const noexcept { return (metadata_ >> 3) & 0b1; }

  [[nodiscard]] constexpr uint32_t hash() const noexcept { return (metadata_ >> 4) & 0x0FFFFFFF; }

  constexpr basic_json() noexcept : length_(0), metadata_(0), data_storage_{ .short_data = {} } {}

  constexpr basic_json(std::nullptr_t) noexcept : data_storage_{ .short_data = {} }
  {
    set_metadata(Type::Null, 0, false, 0);
  }

  template<size_t N> constexpr basic_json(const CharType (&v)[N]) noexcept : basic_json(detail::array_view(v)) {}

  constexpr basic_json(const CharType *v) noexcept : basic_json(std::basic_string_view<CharType>(v)) {}

  constexpr basic_json(bool v) noexcept : data_storage_{ .boolean_value = v }
  {
    set_metadata(Type::Boolean, 0, false, 0);
  }

  constexpr basic_json(std::signed_integral auto v) noexcept : data_storage_{ .int_value = v }
  {
    set_metadata(Type::Integer, 0, false, 0);
  }

  constexpr basic_json(std::unsigned_integral auto v) noexcept : data_storage_{ .uint_value = v }
  {
    set_metadata(Type::UInteger, 0, false, 0);
  }

  constexpr basic_json(std::floating_point auto v) noexcept : data_storage_{ .float_value = v }
  {
    set_metadata(Type::Float, 0, false, 0);
  }

  template<int = 0> constexpr basic_json(basic_array_t<CharType> v) noexcept : data_storage_{ .array_value = v.data() }
  {
    set_metadata(Type::Array, v.size(), false, 0);
  }

  template<int = 0> constexpr basic_json(basic_object_t<CharType> v) : data_storage_{ .object_value = v.data() }
  {
    bool sorted = true;
    for (size_t i = 0; i < v.size(); ++i) {
      if (!v[i].first.is_string()) [[unlikely]]
        detail::throw_domain_error("JSON object keys must be strings");
      if (sorted && i != 0u && v[i - 1u].first.getString() > v[i].first.getString()) sorted = false;
    }
    set_metadata(Type::Object, v.size(), sorted, 0);
  }

  constexpr basic_json(basic_dense_object_t<CharType> v) : basic_json(v.value) { metadata_ |= dense_object_mask; }

  constexpr basic_json(basic_indexed_object_ref_t<CharType> v) noexcept : data_storage_{ .object_value = v.entries }
  {
    bool sorted = v.size < 64u;
    for (size_t i = 1; sorted && i < v.size; ++i)
      sorted = v.entries[i - 1u].first.getString() <= v.entries[i].first.getString();
    set_metadata(Type::Object, v.size, sorted, 0);
    metadata_ |= indexed_object_mask;
  }

  constexpr basic_json(detail::indexed_key_header<uint8_t> v) noexcept
    : length_(v.mask), metadata_(0), data_storage_{ .byte_data = v.data }
  {}

  constexpr basic_json(detail::indexed_key_header<uint16_t> v) noexcept
    : length_(v.mask | wide_slots_bit), metadata_(0), data_storage_{ .word_data = v.data }
  {}

  constexpr basic_json(detail::indexed_value_header v) noexcept : data_storage_{ .byte_data = v.data } {}

  constexpr basic_json(std::basic_string_view<CharType> v) noexcept
  {
    set_metadata(Type::String, v.size(), false, calc_hash(v));

    if (v.size() <= capacity) {
      std::array<CharType, capacity> temp_short_data{};
      for (size_t i = 0; i < v.size(); ++i) temp_short_data[i] = v[i];
      data_storage_.short_data = temp_short_data;
    } else {
      data_storage_.long_data = v.data();
    }
  }

  [[nodiscard]] constexpr bool empty() const noexcept { return length_ == 0; }
  [[nodiscard]] constexpr bool is_object() const noexcept { return type() == Type::Object; }
  [[nodiscard]] constexpr bool is_array() const noexcept { return type() == Type::Array; }
  [[nodiscard]] constexpr bool is_string() const noexcept { return type() == Type::String; }
  [[nodiscard]] constexpr bool is_number() const noexcept
  {
    auto t = type();
    return t == Type::Integer || t == Type::UInteger || t == Type::Float;
  }
  [[nodiscard]] constexpr bool is_boolean() const noexcept { return type() == Type::Boolean; }
  [[nodiscard]] constexpr bool is_null() const noexcept { return type() == Type::Null; }

  [[nodiscard]] constexpr const basic_json &operator[](std::integral auto index) const { return at(index); }

  [[nodiscard]] constexpr const basic_json &operator[](detail::CompileTimeKey<CharType> key) const { return at(key); }

  template<size_t N> [[nodiscard]] constexpr const basic_json &operator[](CharType (&key)[N]) const
  {
    return at(detail::array_view(key));
  }

  template<typename Key>
  [[nodiscard]] constexpr const basic_json &operator[](const Key &key) const
    requires(detail::string_like<Key, CharType> && !std::is_array_v<std::remove_reference_t<Key>>)
  {
    return at(key);
  }

  constexpr bool operator==(const basic_json &other) const noexcept { return eq_json(other); }

  template<typename T> constexpr bool operator==(const T &other) const noexcept
  {
    if constexpr (std::is_same_v<T, bool>) {
      return eq_bool(other);
    } else if constexpr (std::is_integral_v<T> && std::is_signed_v<T>) {
      return eq_int(other);
    } else if constexpr (std::is_integral_v<T>) {
      return eq_uint(other);
    } else if constexpr (std::is_floating_point_v<T>) {
      return eq_float(other);
    } else if constexpr (std::convertible_to<T, std::basic_string_view<CharType>>) {
      return eq_string(std::basic_string_view<CharType>(other));
    } else {
      return false;
    }
  }

  constexpr const basic_json &at(std::integral auto index) const
  {
    const auto position = static_cast<size_t>(index);
    const auto t = type();
    if (t == Type::Array) {
      if (position >= length_) [[unlikely]]
        index_error(t);
      return data_storage_.array_value[position];
    }
    if (t != Type::Object || position >= length_) [[unlikely]]
      index_error(t);
    return data_storage_.object_value[position].second;
  }

  template<size_t N> [[nodiscard]] constexpr const basic_json &at(CharType (&key)[N]) const
  {
    return at(detail::array_view(key));
  }

  [[nodiscard]] constexpr const basic_json &at(detail::CompileTimeKey<CharType> key) const
  {
    return value_by_key(key.data, key.size, key.hash);
  }

  template<typename Key>
  [[nodiscard]] constexpr const basic_json &at(const Key &key) const
    requires(detail::string_like<Key, CharType> && !std::is_array_v<std::remove_reference_t<Key>>)
  {
    return value_or_throw(find_index(detail::make_string_view<CharType>(key)));
  }

  template<typename Key>
  [[nodiscard]] constexpr bool contains(Key &&key) const noexcept
    requires std::same_as<std::remove_cvref_t<Key>, std::basic_string_view<CharType>>
  {
    return find_index(key) != npos;
  }

  template<typename Key>
  [[nodiscard]] constexpr bool contains(const Key &key) const noexcept
    requires(detail::string_like<Key, CharType> && !std::is_array_v<std::remove_reference_t<Key>>
             && !std::same_as<std::remove_cvref_t<Key>, std::basic_string_view<CharType>>)
  {
    return find_index(detail::make_string_view<CharType>(key)) != npos;
  }

  [[nodiscard]] constexpr bool contains(detail::CompileTimeKey<CharType> key) const noexcept
  {
    return find_index_raw(key.data, key.size, key.hash) != npos;
  }

  template<size_t N> [[nodiscard]] constexpr bool contains(CharType (&key)[N]) const noexcept
  {
    return contains(detail::array_view(key));
  }

  [[nodiscard]] constexpr size_t index(std::basic_string_view<CharType> value) const noexcept
  {
    if (!is_array() && !is_object()) return npos;
    const auto target_hash = calc_hash(value);
    if (is_array()) {
      for (size_t i = 0; i < length_; ++i) {
        const auto &current = data_storage_.array_value[i];
        if (current.is_string() && current.hash() == target_hash && current.getString() == value) return i;
      }
      return npos;
    }
    const auto entries = data_storage_.object_value;
    const auto matches = [&](size_t i) {
      const auto &current = entries[i].second;
      return current.is_string() && current.hash() == target_hash && current.getString() == value;
    };
    if (!is_indexed_object() || length_ < 64u) {
      for (size_t i = 0; i < length_; ++i)
        if (matches(i)) return i;
      return npos;
    }
    const auto hashes = entries[-1].second.data_storage_.byte_data;
    const auto fingerprint = static_cast<uint8_t>(target_hash);
    if consteval {
      for (size_t i = 0; i < length_; ++i)
        if (hashes[i] == fingerprint && matches(i)) return i;
    } else {
      auto first = hashes;
      auto remaining = static_cast<size_t>(length_);
      while (remaining != 0u) {
        const auto found = static_cast<const uint8_t *>(std::memchr(first, fingerprint, remaining));
        if (found == nullptr) return npos;
        const auto index = static_cast<size_t>(found - hashes);
        if (matches(index)) return index;
        first = found + 1;
        remaining = static_cast<size_t>(hashes + length_ - first);
      }
    }
    return npos;
  }

  [[nodiscard]] constexpr size_t index(const basic_json &value) const noexcept
  {
    if (is_array()) {
      if consteval {
        for (size_t i = 0; i < length_; ++i)
          if (&value == &data_storage_.array_value[i]) return i;
      } else {
        const auto address = reinterpret_cast<std::uintptr_t>(&value);
        const auto first = reinterpret_cast<std::uintptr_t>(data_storage_.array_value);
        const auto distance = address - first;
        if (distance < sizeof(basic_json) * length_) return distance / sizeof(basic_json);
      }
      for (size_t i = 0; i < length_; ++i)
        if (data_storage_.array_value[i] == value) return i;
      return npos;
    }
    if (is_object()) {
      const auto entries = data_storage_.object_value;
      if consteval {
        for (size_t i = 0; i < length_; ++i)
          if (&value == &entries[i].second) return i;
      } else {
        if (length_ != 0u) {
          const auto address = reinterpret_cast<std::uintptr_t>(&value);
          const auto first = reinterpret_cast<std::uintptr_t>(&entries[0].second);
          if (address >= first) {
            const auto distance = address - first;
            if (distance % sizeof(basic_value_pair_t<CharType>) == 0u
                && distance / sizeof(basic_value_pair_t<CharType>) < length_)
              return distance / sizeof(basic_value_pair_t<CharType>);
          }
        }
      }
      for (size_t i = 0; i < length_; ++i)
        if (entries[i].second == value) return i;
    }
    return npos;
  }

  template<typename T> [[nodiscard]] constexpr size_t index(const T &value) const noexcept
  {
    if constexpr (detail::string_like<T, CharType>) {
      return index(detail::make_string_view<CharType>(value));
    } else if (is_array()) {
      for (size_t i = 0; i < length_; ++i)
        if (data_storage_.array_value[i] == value) return i;
    } else if (is_object()) {
      const auto entries = data_storage_.object_value;
      for (size_t i = 0; i < length_; ++i)
        if (entries[i].second == value) return i;
    }
    return npos;
  }

  [[nodiscard]] constexpr basic_object_t<CharType> items() const
  {
    if (!is_object()) [[unlikely]]
      detail::throw_domain_error("JSON value is not an object");
    return { data_storage_.object_value, length_ };
  }

  [[nodiscard]] constexpr const basic_json *begin() const noexcept
  {
    return is_array() ? data_storage_.array_value : nullptr;
  }

  [[nodiscard]] constexpr const basic_json *end() const noexcept
  {
    if (!is_array()) return nullptr;
    return length_ == 0u ? data_storage_.array_value : data_storage_.array_value + length_;
  }

  constexpr operator std::span<const basic_json>() const noexcept
  {
    if (!is_array()) return {};
    return { data_storage_.array_value, length_ };
  }

  [[nodiscard]] constexpr const CharType *data() const noexcept
  {
    return length_ <= capacity ? data_storage_.short_data.data() : data_storage_.long_data;
  }

  [[nodiscard]] constexpr std::basic_string_view<CharType> getString() const noexcept { return { data(), length_ }; }

  [[nodiscard]] constexpr double getNumber() const
  {
    switch (type()) {
    case Type::UInteger:
      return static_cast<double>(data_storage_.uint_value);
    case Type::Integer:
      return static_cast<double>(data_storage_.int_value);
    case Type::Float:
      return data_storage_.float_value;
    default:
      detail::throw_domain_error("JSON value is not a number");
    }
  }

  template<typename T> [[nodiscard]] constexpr T get() const
  {
    if constexpr (std::is_same_v<T, std::basic_string_view<CharType>>) {
      if (!is_string()) [[unlikely]]
        detail::throw_domain_error("JSON value is not a string");
      return getString();
    } else if constexpr (std::is_same_v<T, bool>) {
      if (!is_boolean()) [[unlikely]]
        detail::throw_domain_error("JSON value is not a boolean");
      return data_storage_.boolean_value;
    } else if constexpr (std::is_floating_point_v<T>) {
      return static_cast<T>(getNumber());
    } else if constexpr (std::is_integral_v<T>) {
      const auto t = type();
      if (t == Type::Integer) return static_cast<T>(data_storage_.int_value);
      if (t == Type::UInteger) return static_cast<T>(data_storage_.uint_value);
      if (t != Type::Float) [[unlikely]]
        detail::throw_domain_error("JSON value is not a number");
      assert(detail::float_fits<T>(data_storage_.float_value));
      return static_cast<T>(data_storage_.float_value);
    } else {
      static_assert(sizeof(T) == 0, "Unsupported type for get<T>()");
    }
  }
};

namespace detail {
  template<typename CharType, size_t N>
  consteval auto make_key_index(const std::array<basic_value_pair_t<CharType>, N> &entries, size_t = 0)
  {
    static_assert(N < 0xFFFFu, "indexed objects hold at most 65534 keys");
    using slot_t = std::conditional_t<(N < 0xFFu), uint8_t, uint16_t>;
    constexpr auto capacity = std::bit_ceil(N * 2u);
    std::array<slot_t, capacity> result{};
    for (size_t i = 0; i < N; ++i) {
      auto slot = entries[i].first.hash() & (capacity - 1u);
      while (result[slot] != 0u) slot = (slot + 1u) & (capacity - 1u);
      result[slot] = static_cast<slot_t>(i + 1u);
    }
    return result;
  }

  template<typename CharType, size_t N, typename Slot, size_t KeySize, size_t HashSize>
  consteval auto make_indexed_entries(const std::array<basic_value_pair_t<CharType>, N> &entries,
    const std::array<Slot, KeySize> &key_index,
    const std::array<uint8_t, HashSize> &value_hashes)
  {
    std::array<basic_value_pair_t<CharType>, N + 1u> result{};
    result[0] = { basic_json<CharType>{
                    indexed_key_header<Slot>{ key_index.data(), static_cast<uint32_t>(KeySize - 1u) } },
      basic_json<CharType>{ indexed_value_header{ value_hashes.data() } } };
    for (size_t i = 0; i < N; ++i) result[i + 1u] = entries[i];
    return result;
  }

  template<typename CharType, size_t N>
  consteval auto make_value_hashes(const std::array<basic_value_pair_t<CharType>, N> &entries)
  {
    std::array<uint8_t, (N < 64u ? 0u : N)> result{};
    for (size_t i = 0; i < result.size(); ++i)
      result[i] = entries[i].second.is_string() ? static_cast<uint8_t>(entries[i].second.hash()) : 0u;
    return result;
  }
}// namespace detail

#ifdef JSON2CPP_USE_UTF16
using basicType = char16_t;
#else
using basicType = char;
#endif

using json = basic_json<basicType>;
using array_t = basic_array_t<basicType>;
using object_t = basic_object_t<basicType>;
using dense_object_t = basic_dense_object_t<basicType>;
using indexed_object_t = basic_indexed_object_t<basicType>;
using indexed_object_ref_t = basic_indexed_object_ref_t<basicType>;
using items_t = basic_items_t<basicType>;
using item_key_t = basic_item_key_t<basicType>;
using item_view_t = basic_item_view_t<basicType>;
using entry_view_t = basic_entry_view_t<basicType>;
using value_pair_t = basic_value_pair_t<basicType>;

#undef JSON2CPP_LOOKUP
#undef JSON2CPP_FIND

}// namespace json2cpp

#endif
