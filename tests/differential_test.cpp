#include <format>
#include <vector>
#include "common/order_flow_gen.hpp"
#include "common/random.hpp"
#include "common/reference_book.hpp"
#include "topaz/types.hpp"

#include <gtest/gtest.h>

#include "common/differential.hpp"
#include "common/print.hpp"

using namespace tpz::test;
using tpz::Request, tpz::OrderBook, tpz::u64;

static void run(u64 seed) {
  std::vector<Request> order_flow = gen_order_flow(10000, seed);
  SCOPED_TRACE(std::format("seed={}", seed));
  run_differential(ReferenceBook(), OrderBook(), order_flow);
}

TEST(DifferentialTest, RunSeed3) {
  run(3);
}

TEST(DifferentialTest, RunSeed4) {
  run(4);
}

TEST(DifferentialTest, RunSeed5) {
  run(5);
}

TEST(DifferentialTest, RunRandomSeed) {
  run(get_random_seed());
}
