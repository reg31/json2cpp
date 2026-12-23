// Generator unit tests: call compile() directly with documents built in memory.
#include "json2cpp.hpp"

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
std::string joined(const std::vector<std::string> &lines)
{
  std::string result;
  for (const auto &line : lines) result += line + '\n';
  return result;
}

std::string utf8_bmp(char32_t code_point)
{
  return { static_cast<char>(0xE0u | (code_point >> 12u)),
    static_cast<char>(0x80u | ((code_point >> 6u) & 0x3Fu)),
    static_cast<char>(0x80u | (code_point & 0x3Fu)) };
}
}// namespace

TEST_CASE("Regular objects are hash-indexed from 32 keys")
{
  const auto indexed = [](int count) {
    nlohmann::json object = nlohmann::json::object();
    for (int i = 0; i != count; ++i) object["k" + std::to_string(i)] = i;
    return joined(compile("cutoff", object).impl).contains("make_key_index");
  };
  CHECK_FALSE(indexed(31));
  CHECK(indexed(32));
  CHECK(indexed(63));
}

TEST_CASE("Invalid UTF-8 is rejected for short and long strings and keys")
{
  const std::vector<std::string> invalid{
    "\x80", "ab\xC3", "\xC0\x80", "\xED\xA0\x80", "\xF4\x90\x80\x80", "\xE2\x82"
  };
  for (const auto &bad : invalid) {
    for (const auto &text : { bad, "prefix-long-" + bad + "-suffix" }) {
      CHECK_THROWS_AS(compile("bad", nlohmann::json(text)), std::invalid_argument);
      nlohmann::json object = nlohmann::json::object();
      object[text] = 1;
      CHECK_THROWS_AS(compile("bad", object), std::invalid_argument);
    }
  }
}

TEST_CASE("Valid UTF-8 of every length is accepted")
{
  const nlohmann::json document =
    nlohmann::json::array({ "\xC2\x80", "\xE0\xA0\x80", "\xEF\xBF\xBF", "\xF0\x90\x80\x80", "\xF4\x8F\xBF\xBF" });
  CHECK_NOTHROW(compile("valid", document));
}

TEST_CASE("Output is deterministic and pure ASCII")
{
  nlohmann::json document = nlohmann::json::object();
  for (int i = 0; i != 80; ++i) {
    document["key" + std::to_string(i)] = nlohmann::json::array({ "shared long value " + std::to_string(i % 5),
      "caf\xC3\xA9 au lait " + std::to_string(i),
      "dup\xC3\xA9",
      i % 3 });
  }
  const auto first = compile("det", document);
  const auto second = compile("det", document);
  CHECK(first.hpp == second.hpp);
  CHECK(first.impl == second.impl);
  const auto text = joined(first.impl);
  CHECK(std::ranges::all_of(text, [](const char c) { return static_cast<unsigned char>(c) < 0x80u; }));
}

TEST_CASE("Strings whose UTF-16 form is inline still pool in UTF-8")
{
  nlohmann::json document = nlohmann::json::array();
  for (char32_t i = 0; i != 40; ++i) {
    document.push_back(utf8_bmp(0x4E00u + i * 3u) + utf8_bmp(0x4E01u + i * 3u) + utf8_bmp(0x4E02u + i * 3u));
  }
  const auto impl = joined(compile("inline16", document).impl);
  // 40 strings of nine bytes, one terminator, and one UTF-16 terminator because no string needs UTF-16 storage.
  CHECK(impl.find("J2_BLOCK(q0,361,1,") != std::string::npos);
  CHECK(impl.find("J2_UTF8(") != std::string::npos);
}

TEST_CASE("Adjacent pooled strings never form a trigraph")
{
  nlohmann::json document = nlohmann::json::array();
  for (int i = 0; i != 40; ++i)
    document.push_back(i % 2 == 0 ? "question" + std::to_string(i) + "?" : "?=answer" + std::to_string(i));
  const auto impl = joined(compile("trigraph", document).impl);
  CHECK(impl.find("J2_BLOCK(q0,") != std::string::npos);
  CHECK(impl.find("??") == std::string::npos);
}

TEST_CASE("ASCII documents use the compact pool and plain literals")
{
  nlohmann::json document = nlohmann::json::array();
  for (int i = 0; i != 40; ++i) document.push_back("ascii-item-" + std::to_string(i));
  const auto impl = joined(compile("compact", document).impl);
  CHECK(impl.find("J2_BLOCK(q0,") != std::string::npos);
  CHECK(impl.find("J2_INLINE") == std::string::npos);
  CHECK(impl.find("u8\"\"") == std::string::npos);
}

TEST_CASE("A bare short non-ASCII root uses J2_U8")
{
  const auto impl = joined(compile("root", nlohmann::json(std::string("caf\xC3\xA9"))).impl);
  CHECK(impl.find("constexpr auto document = json{ J2_U8(\"caf\\u00E9\") };") != std::string::npos);
}
// Generator unit tests: call compile() directly with documents built in memory.
#include "json2cpp.hpp"

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
std::string joined(const std::vector<std::string> &lines)
{
  std::string result;
  for (const auto &line : lines) result += line + '\n';
  return result;
}

std::string utf8_bmp(char32_t code_point)
{
  return { static_cast<char>(0xE0u | (code_point >> 12u)),
    static_cast<char>(0x80u | ((code_point >> 6u) & 0x3Fu)),
    static_cast<char>(0x80u | (code_point & 0x3Fu)) };
}
}// namespace

TEST_CASE("Invalid UTF-8 is rejected for short and long strings and keys")
{
  const std::vector<std::string> invalid{
    "\x80", "ab\xC3", "\xC0\x80", "\xED\xA0\x80", "\xF4\x90\x80\x80", "\xE2\x82"
  };
  for (const auto &bad : invalid) {
    for (const auto &text : { bad, "prefix-long-" + bad + "-suffix" }) {
      CHECK_THROWS_AS(compile("bad", nlohmann::json(text)), std::invalid_argument);
      nlohmann::json object = nlohmann::json::object();
      object[text] = 1;
      CHECK_THROWS_AS(compile("bad", object), std::invalid_argument);
    }
  }
}

TEST_CASE("Valid UTF-8 of every length is accepted")
{
  const nlohmann::json document =
    nlohmann::json::array({ "\xC2\x80", "\xE0\xA0\x80", "\xEF\xBF\xBF", "\xF0\x90\x80\x80", "\xF4\x8F\xBF\xBF" });
  CHECK_NOTHROW(compile("valid", document));
}

TEST_CASE("Output is deterministic and pure ASCII")
{
  nlohmann::json document = nlohmann::json::object();
  for (int i = 0; i != 80; ++i) {
    document["key" + std::to_string(i)] = nlohmann::json::array({ "shared long value " + std::to_string(i % 5),
      "caf\xC3\xA9 au lait " + std::to_string(i),
      "dup\xC3\xA9",
      i % 3 });
  }
  const auto first = compile("det", document);
  const auto second = compile("det", document);
  CHECK(first.hpp == second.hpp);
  CHECK(first.impl == second.impl);
  const auto text = joined(first.impl);
  CHECK(std::ranges::all_of(text, [](const char c) { return static_cast<unsigned char>(c) < 0x80u; }));
}

TEST_CASE("Strings whose UTF-16 form is inline still pool in UTF-8")
{
  nlohmann::json document = nlohmann::json::array();
  for (char32_t i = 0; i != 40; ++i) {
    document.push_back(utf8_bmp(0x4E00u + i * 3u) + utf8_bmp(0x4E01u + i * 3u) + utf8_bmp(0x4E02u + i * 3u));
  }
  const auto impl = joined(compile("inline16", document).impl);
  // 40 strings of nine bytes, one terminator, and one UTF-16 terminator because no string needs UTF-16 storage.
  CHECK(impl.find("J2_BLOCK(q0,361,1,") != std::string::npos);
  CHECK(impl.find("J2_UTF8(") != std::string::npos);
}

TEST_CASE("Adjacent pooled strings never form a trigraph")
{
  nlohmann::json document = nlohmann::json::array();
  for (int i = 0; i != 40; ++i)
    document.push_back(i % 2 == 0 ? "question" + std::to_string(i) + "?" : "?=answer" + std::to_string(i));
  const auto impl = joined(compile("trigraph", document).impl);
  CHECK(impl.find("J2_BLOCK(q0,") != std::string::npos);
  CHECK(impl.find("??") == std::string::npos);
}

TEST_CASE("ASCII documents use the compact pool and plain literals")
{
  nlohmann::json document = nlohmann::json::array();
  for (int i = 0; i != 40; ++i) document.push_back("ascii-item-" + std::to_string(i));
  const auto impl = joined(compile("compact", document).impl);
  CHECK(impl.find("J2_BLOCK(q0,") != std::string::npos);
  CHECK(impl.find("J2_INLINE") == std::string::npos);
  CHECK(impl.find("u8\"\"") == std::string::npos);
}

TEST_CASE("A bare short non-ASCII root uses J2_U8")
{
  const auto impl = joined(compile("root", nlohmann::json(std::string("caf\xC3\xA9"))).impl);
  CHECK(impl.find("constexpr auto document = json{ J2_U8(\"caf\\u00E9\") };") != std::string::npos);
}
