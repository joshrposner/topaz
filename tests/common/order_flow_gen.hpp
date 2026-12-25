#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <random>
#include <stdexcept>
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

struct UniformInt {
  using result_type = i64;
  i64 lo, hi;

  // hi is exclusive
  UniformInt(i64 lo, i64 hi) : lo(lo), hi(hi) {
    if (hi <= lo) throw std::invalid_argument("lo should be strictly less than hi");
  }

  template <std::uniform_random_bit_generator G>
  result_type operator()(G& g) {
    static_assert(G::min() == 0, "generator minimum should be 0");
    static_assert(G::max() == std::numeric_limits<u64>::max(), "generator maximum should be unsigned 64-bit max");
    auto width = u64(hi) - u64(lo);
    auto offset = g() % width;
    return i64(u64(lo) + offset);
  }

  result_type min() const { return lo; }
  result_type max() const { return hi - 1; }
};

struct BinomialHalf {
  using result_type = unsigned;
  unsigned n;

  explicit BinomialHalf(unsigned n) : n(n) {
    if (n > 64) throw std::invalid_argument("n should be <= 64");
  }

  template <std::uniform_random_bit_generator G>
  result_type operator()(G& g) {
    static_assert(G::min() == 0, "generator minimum should be 0");
    static_assert(G::max() == std::numeric_limits<u64>::max(), "generator maximum should be unsigned 64-bit max");
    
    auto r = g();
    if (n == 0) return 0;
    else return static_cast<unsigned>(std::popcount(r >> (64 - n))); // high n bits
  }

  result_type min() const { return 0; }
  result_type max() const { return n; }
};

} // namespace order_flow_gen_detail

inline std::vector<Request> gen_order_flow(std::size_t n, u64 seed) {
  std::vector<Request> requests(n);
  for (std::size_t i = 0; i < n; i++) {

  }
}

} // namespace tpz::test
