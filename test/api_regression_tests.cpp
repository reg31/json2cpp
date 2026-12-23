// Linked public-API regression for generated documents (input: examples/layouts.json).
// - Runtime checks go through compiled_json::layouts::get(), defined in the generated
//   layouts.cpp that is compiled and linked into this executable.
// - Constant-evaluation checks use compiled_json::layouts::impl::document from layouts_impl.hpp.

#include "index_cutoff.hpp"
#include "index_cutoff_impl.hpp"
#include "large_root.hpp"
#include "large_root_impl.hpp"
#include "layouts.hpp"
#include "layouts_impl.hpp"

#include <catch2/catch_test_macros.hpp>

#include <concepts>
#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

namespace {
constexpr const auto &layouts_impl = compiled_json::layouts::impl::document;
}

TEST_CASE("Objects on both sides of the index cutoff behave the same", "[api]")
{
  constexpr const auto &constant = compiled_json::index_cutoff::impl::document;
  const json2cpp::json &doc = compiled_json::index_cutoff::get();
  REQUIRE(doc.size() == 10u);
  REQUIRE(doc == constant);
  for (const auto &[name, object] : doc.items()) {
    CAPTURE(name.getString());
    const bool sorted = name.getString().starts_with("sorted");
    CHECK(object.is_sorted_obj() == (sorted && object.size() < 64u));
    const auto items = object.items();
    REQUIRE(items.size() == object.size());
    for (std::size_t i = 0; i < items.size(); ++i) {
      const std::string key{ items[i].first.getString() };
      CHECK(&object.at(std::string_view{ key }) == &items[i].second);
      CHECK(&object[std::string_view{ key }] == &items[i].second);
      CHECK(object.find_entry(std::string_view{ key }) == &items[i]);
      CHECK(object.find_entry(std::string_view{ key }, json2cpp::json::calc_hash(key)) == &items[i]);
      CHECK(object.contains(std::string_view{ key }));
      CHECK(object.index(items[i].second) == i);
      const json2cpp::json copy = items[i].second;
      CHECK(object.index(copy) == i);
      if (copy.is_string()) CHECK(object.index(copy.getString()) == i);
      for (const auto &absent : { key + "x", key.substr(0, key.size() - 1u), "~" + key.substr(1) }) {
        CHECK_FALSE(object.contains(std::string_view{ absent }));
        CHECK(object.find_entry(std::string_view{ absent }) == nullptr);
        CHECK_THROWS_AS(object.at(std::string_view{ absent }), std::out_of_range);
      }
    }
    CHECK(object.index("absent") == json2cpp::json::npos);
    CHECK_FALSE(object.contains(""));
  }

  STATIC_REQUIRE(constant["sorted31"].is_sorted_obj());
  STATIC_REQUIRE(constant["sorted32"].is_sorted_obj());
  STATIC_REQUIRE(constant["sorted63"].is_sorted_obj());
  STATIC_REQUIRE(!constant["sorted64"].is_sorted_obj());
  STATIC_REQUIRE(!constant["mixed32"].is_sorted_obj());
  STATIC_REQUIRE((constant["sorted32"]["key131"] == 31 && constant["sorted32"].index(31) == 31u));
  STATIC_REQUIRE((constant["mixed63"].contains("k137") && !constant["mixed63"].contains("k138")));
  STATIC_REQUIRE(constant["mixed33"].index("a longer string value 31") == 31u);
}

TEST_CASE("Public API return types are exact", "[api]")
{
  STATIC_REQUIRE(std::same_as<decltype(compiled_json::layouts::get()), const json2cpp::json &>);
  STATIC_REQUIRE(
    std::same_as<decltype(compiled_json::layouts::get()[std::declval<std::string_view>()]), const json2cpp::json &>);
  STATIC_REQUIRE(std::same_as<decltype(compiled_json::layouts::get().items()), json2cpp::items_t>);
  STATIC_REQUIRE(std::same_as<json2cpp::items_t, json2cpp::object_t>);
  STATIC_REQUIRE(std::same_as<decltype(compiled_json::layouts::get().find_entry(std::declval<std::string_view>())),
    const json2cpp::value_pair_t *>);
  STATIC_REQUIRE(
    std::same_as<decltype(compiled_json::layouts::get().find_entry("unique")), const json2cpp::value_pair_t *>);
  STATIC_REQUIRE(std::same_as<std::remove_cvref_t<decltype(layouts_impl)>, json2cpp::json>);
}

TEST_CASE("Generated impl document is usable in constant evaluation", "[api][constexpr]")
{
  STATIC_REQUIRE(layouts_impl.size() == 9);
  STATIC_REQUIRE(layouts_impl["wide"].size() == 300);
  STATIC_REQUIRE(layouts_impl["wide"]["w123"] == 123);
  STATIC_REQUIRE(layouts_impl["unique"]["only"].get<std::string_view>() == "here");
  STATIC_REQUIRE(layouts_impl["dense"]["2"] == "c");
  STATIC_REQUIRE(layouts_impl["points"][1].items().back().second == 4);
  STATIC_REQUIRE(layouts_impl["unique"].find_entry("only") != nullptr);
  STATIC_REQUIRE(layouts_impl["unique"].find_entry("missing") == nullptr);
}

TEST_CASE("Linked get() matches the generated impl document", "[api]")
{
  const json2cpp::json &doc = compiled_json::layouts::get();
  REQUIRE(doc.is_object());
  REQUIRE(doc == layouts_impl);
}

TEST_CASE("Runtime std::string_view keys through linked get()", "[api]")
{
  const json2cpp::json &doc = compiled_json::layouts::get();

  // Keys built at runtime so no literal/prehash overload can be selected.
  const std::string unique_key = std::string{ "uni" } + "que";
  const json2cpp::json &unique = doc[std::string_view{ unique_key }];
  REQUIRE(unique["only"].get<std::string_view>() == "here");
  REQUIRE(unique["once"].get<bool>());

  // "wide" (300 keys) exercises the hash-indexed object path.
  const std::string wide_key = std::string{ "w" } + "123";
  REQUIRE(doc["wide"][std::string_view{ wide_key }].get<int>() == 123);

  // "dense" exercises direct numeric lookup.
  const std::string dense_key = std::to_string(3);
  REQUIRE(doc["dense"][std::string_view{ dense_key }] == "d");

  const std::string missing_key = std::string{ "mis" } + "sing";
  REQUIRE_THROWS_AS(doc.at(std::string_view{ missing_key }), std::out_of_range);
}

TEST_CASE("items() and find_entry() through linked get()", "[api]")
{
  const json2cpp::json &doc = compiled_json::layouts::get();

  const json2cpp::items_t top = doc.items();
  REQUIRE(top.size() == 9u);
  REQUIRE(top.front().first == "wide");
  REQUIRE(top.back().first == "empty_arr");

  const json2cpp::items_t point = doc["points"][1].items();
  REQUIRE(point.size() == 2u);
  REQUIRE(point.front().first == "x");
  REQUIRE(point.back().second.get<int>() == 4);

  const std::string only_key = std::string{ "on" } + "ly";
  const json2cpp::value_pair_t *entry = doc["unique"].find_entry(std::string_view{ only_key });
  REQUIRE(entry != nullptr);
  REQUIRE(entry->first == "only");
  REQUIRE(entry->second.get<std::string_view>() == "here");

  const std::string absent_key = std::string{ "w" } + "300";
  REQUIRE(doc["wide"].find_entry(std::string_view{ absent_key }) == nullptr);
}

TEST_CASE("Large indexed root keeps contiguous pairs and constexpr lookup", "[api]")
{
  using namespace compiled_json::large_root::impl;
  STATIC_REQUIRE(offsetof(root_storage, slots) == 0);
  STATIC_REQUIRE(offsetof(root_storage, entries) < offsetof(root_storage, hashes));
  STATIC_REQUIRE(document["k127"] == "v127");
  STATIC_REQUIRE(document.find_entry("k0") == root_data.entries.data() + 1u);
  STATIC_REQUIRE(document.find_entry("absent") == nullptr);

  const auto &root = compiled_json::large_root::get();
  REQUIRE(root.size() == 128u);
  for (std::size_t i = 0; i < root.size(); ++i) {
    const auto key = std::string{ "k" } + std::to_string(i);
    const auto value = std::string{ "v" } + std::to_string(i);
    const auto &pair = root.items()[i];
    REQUIRE(pair.first.getString() == key);
    REQUIRE(pair.second.getString() == value);
    REQUIRE(root.find_entry(std::string_view{ key }) == &pair);
    REQUIRE(&root.at(std::string_view{ key }) == &pair.second);
    REQUIRE(root.index(std::string_view{ value }) == i);
  }
}
