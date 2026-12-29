#include <cstdlib>
#include <string_view>
#include "common/order_flow_gen.hpp"
#include "common/reference_book.hpp"

#include <gtest/gtest.h>

#include "common/snapshot.hpp"

using namespace tpz::test;
using tpz::Request;

static bool update_mode() {
  const char* v = std::getenv("TPZ_UPDATE_SNAPSHOT");
  return v != nullptr && std::string_view(v) == "1";
}

TEST(SnapshotTest, Run) {
  std::vector<Request> order_flow = gen_order_flow(10000, 0);
  std::string golden_dir = std::string(TPZ_SNAPSHOT_DIR) + "/golden.txt";
  std::string test_dir = std::string(TPZ_SNAPSHOT_DIR) + "/test.txt";
  if (update_mode()) {
    ReferenceBook book;
    create_snapshot(book, order_flow, golden_dir);
    GTEST_SKIP() << "snapshot test ran in update mode";
  }
  else {
    ReferenceBook book;
    create_snapshot(book, order_flow, test_dir);
    compare_snapshots(golden_dir, test_dir);
  }
}
