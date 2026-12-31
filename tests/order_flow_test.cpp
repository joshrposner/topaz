#include <gtest/gtest.h>

#include <format>
#include <topaz/order_book.hpp>
#include <topaz/types.hpp>
#include <variant>

#include "common/invariants.hpp"
#include "common/order_flow_gen.hpp"
#include "common/print.hpp"
#include "common/repr.hpp"

using namespace tpz::test;
using tpz::OrderBook, tpz::Event, tpz::Request;
using tpz::u64, tpz::VisitHelper, tpz::Filled;

static void run(u64 seed) {
  OrderBook book;
  std::vector<Event> out;
  std::size_t i = 0;
  for (Request r : gen_order_flow(10000, seed)) {
    book.submit(r, out);
    SCOPED_TRACE(std::format("(seed={}) Request #{}: {}", seed, i, repr(r)));
    check_invariants(book);
    i++;
  }
  int n_filled = 0;
  for (Event e : out) {
    std::visit(VisitHelper([&](Filled) { n_filled++; }, [&](auto) {}), e);
  }
  ASSERT_GT(n_filled, 0) << "no orders were filled (seed=" << seed << ")";
}

TEST(OrderFlowTest, RunSeed0) { run(0); }

TEST(OrderFlowTest, RunSeed1) { run(1); }

TEST(OrderFlowTest, RunSeed2) { run(2); }

TEST(OrderFlowTest, RunRandomSeed) { run(get_random_seed()); }
