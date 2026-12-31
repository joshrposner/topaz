#include <benchmark/benchmark.h>

#include <vector>

namespace bm = benchmark;

static void bm_vector_push_back(bm::State& state) {
  for (auto _ : state) {
    std::vector<int> v;
    v.reserve(static_cast<std::size_t>(state.range(0)));
    for (int i = 0; i < state.range(0); i++) {
      v.push_back(i);
    }
    bm::DoNotOptimize(v);
    bm::ClobberMemory();
  }
}
BENCHMARK(bm_vector_push_back)->RangeMultiplier(10)->Range(100, 1000000);

static void bm_add_non_crossing(bm::State& state) {
  for (auto _ : state) {
    // Prediction: O(log L), where L is the number of price levels on the
    // order's side. The std::map lookup of the order's level is logarithmic;
    // the empty sweep, the list append and the hash map insert are O(1).
    // Secondary effects: a new price level also allocates a map node, and
    // the hash map occasionally rehashes as the total resting order count
    // grows (amortized O(1), but a latency spike when it happens).
  }
}
BENCHMARK(bm_add_non_crossing);

static void bm_cancel(bm::State& state) {
  for (auto _ : state) {
    // Prediction: O(p + log L), where p is the cancelled order's position in
    // its level's list (at most the number of orders at that level) and L
    // is the number of price levels on its side. The linear search through
    // the level dominates; the std::map lookup of the level is logarithmic,
    // and the hash map lookup and erase are O(1) on average.
    //
    // Target after Phase 5: O(1).
  }
}
BENCHMARK(bm_cancel);

static void bm_match_sweep(bm::State& state) {
  for (auto _ : state) {
    // Prediction: O(s + f), where s is the number of price levels swept and
    // f is the number of resting orders filled. The outer loop visits levels
    // from the best price and stops at the first one that doesn't cross the
    // limit; the inner loop stops once the incoming order is filled. Each
    // fill does O(1) work on average (hash map lookup and erase, event
    // emission), so the cost depends on how much of the book the order
    // consumes, not on the book's total size. With k orders on each swept
    // level, f is at most s * k.
  }
}
BENCHMARK(bm_match_sweep);
