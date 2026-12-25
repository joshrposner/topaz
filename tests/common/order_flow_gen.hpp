#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>
#include "topaz/types.hpp"

namespace tpz::test {

namespace order_flow_gen_detail {

struct SplitMix64 {
  using result_type = u64;
  u64 state;

  constexpr explicit SplitMix64(u64 seed = 0) noexcept : state(seed) {}

  static constexpr result_type min() noexcept { return 0; }
  static constexpr result_type max() noexcept { return std::numeric_limits<result_type>::max(); }

  constexpr result_type operator()() noexcept {
    u64 z = state += 0x9e3779b97f4a7c15ull;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
  }
};

} // namespace order_flow_gen_detail

std::vector<Request> gen_order_flow(std::size_t n, u64 seed) {
  std::vector<Request> requests(n);
  for (std::size_t i = 0; i < n; i++) {

  }
}

} // namespace tpz::test
