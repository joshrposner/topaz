#include <format>
#include <variant>

#include <gtest/gtest.h>

#include <topaz/order_book.hpp>
#include <topaz/types.hpp>

#include "common/order_flow_gen.hpp"
#include "common/invariants.hpp"
#include "common/repr.hpp"
#include "common/print.hpp"

using namespace tpz::test;
using tpz::OrderBook, tpz::Event, tpz::Request;
using tpz::u64, tpz::VisitHelper, tpz::Filled;

static void run_random_order_flow(std::size_t n_requests, u64 seed) {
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

TEST(RandomOrderFlowTest, Run) {
  run_random_order_flow(10000, 0);
  run_random_order_flow(10000, 1);
  run_random_order_flow(10000, 2);
}
