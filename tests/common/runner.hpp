#pragma once

// Test runners. See scenarios.hpp for the scenario file format.

#include <format>
#include <print>
#include <variant>

#include <gtest/gtest.h>

#include <topaz/order_book.hpp>

#include "scenarios.hpp"
#include "invariants.hpp"
#include "order_flow_gen.hpp"
#include "topaz/types.hpp"

namespace tpz::test {

inline void run_scenario(const fs::path& path) {
  Scenario s = parse_scenario(path);
  OrderBook book = make_book(s.book);

  for (const ScenarioItem& item : s.items) {
    SCOPED_TRACE(std::format("{}:{}: {}", path.filename().string(),
                             item.line_no, item.line));
    if (const auto* step = std::get_if<ScenarioStep>(&item.item)) {
      Events actual = submit(book, step->req);
      check_invariants(book);
      if (step->events) {
        EXPECT_EQ(actual, *step->events);
      }
    }
    else {
      run_check(book, s.book, std::get<Check>(item.item));
    }
  }
}

inline void run_random_order_flow(std::size_t n_requests, u64 seed) {
  OrderBook book;
  std::vector<Event> out;
  std::size_t i = 0;
  for (Request r : gen_order_flow(n_requests, seed)) {
    book.submit(r, out);
    SCOPED_TRACE(std::format("(seed={}) Request #{}: {}", seed, i, repr(r)));
    check_invariants(book);
    i++;
  }
  int n_filled = 0;
  for (Event e : out) {
    std::visit(VisitHelper([&](Filled _) { n_filled++; },
                           [&](auto _) {}),
             e);
  }
  ASSERT_GT(n_filled, 0);
}

}  // namespace tpz::test
