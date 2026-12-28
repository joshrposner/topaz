#include <gtest/gtest.h>

#include "common/runner.hpp"

TEST(RandomOrderFlowTest, Run) {
  tpz::test::run_random_order_flow(10000, 0);
  tpz::test::run_random_order_flow(10000, 1);
  tpz::test::run_random_order_flow(10000, 2);
}
