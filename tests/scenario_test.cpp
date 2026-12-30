#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <topaz/order_book.hpp>

#include "common/invariants.hpp"
#include "common/scenarios.hpp"

using namespace tpz::test;

using tpz::OrderBook;

class ScenarioTest : public ::testing::TestWithParam<fs::path> {};

TEST_P(ScenarioTest, Run) {
  Scenario s = parse_scenario(GetParam());
  OrderBook book = make_book(s.book);

  for (const ScenarioItem& item : s.items) {
    SCOPED_TRACE(std::format("{}:{}: {}", GetParam().filename().string(),
                             item.line_no, item.line));
    if (const auto* step = std::get_if<ScenarioStep>(&item.item)) {
      Events actual = submit(book, step->req);
      check_invariants(book);
      if (step->events) {
        EXPECT_EQ(actual, *step->events);
      }
    } else {
      run_check(book, s.book, std::get<Check>(item.item));
    }
  }
}

static std::vector<fs::path> collect_scenarios() {
  std::vector<fs::path> out;
  for (auto& e : fs::recursive_directory_iterator(TPZ_SCENARIO_DIR))
    if (e.path().extension() == ".txt") out.push_back(e.path());
  std::sort(out.begin(), out.end());  // stable ordering for ctest discovery
  return out;
}

INSTANTIATE_TEST_SUITE_P(
    Scenarios, ScenarioTest, ::testing::ValuesIn(collect_scenarios()),
    [](const auto& param_info) {
      // "id/first_order_gets_id_one.txt" -> "id_first_order_gets_id_one"
      auto rel =
          fs::relative(param_info.param, TPZ_SCENARIO_DIR).replace_extension();
      std::string name = rel.generic_string();
      std::replace(name.begin(), name.end(), '/', '_');
      return name;
    });
