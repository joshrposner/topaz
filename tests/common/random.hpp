#pragma once

#include <bit>
#include <random>
#include <stdexcept>
#include <topaz/types.hpp>

namespace tpz::test {

inline u64 get_random_seed() {
  std::random_device rd;
  const u64 hi = static_cast<u64>(rd());
  const u64 lo = static_cast<u64>(rd());
  return (hi << 32) | lo;
}

struct SplitMix64 {
  using result_type = u64;
  u64 state;

  constexpr explicit SplitMix64(u64 seed = 0) noexcept : state(seed) {}

  static constexpr result_type min() noexcept { return 0; }
  static constexpr result_type max() noexcept {
    return std::numeric_limits<result_type>::max();
  }

  constexpr result_type operator()() noexcept {
    u64 z = (state += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
  }
};

struct UniformInt {
  using result_type = i64;
  i64 lo, hi;

  // hi is exclusive
  UniformInt(i64 low, i64 high) : lo(low), hi(high) {
    if (hi <= lo)
      throw std::invalid_argument("lo should be strictly less than hi");
  }

  template <std::uniform_random_bit_generator G>
  result_type operator()(G& g) {
    static_assert(G::min() == 0, "generator minimum should be 0");
    static_assert(G::max() == std::numeric_limits<u64>::max(),
                  "generator maximum should be unsigned 64-bit max");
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

  explicit BinomialHalf(unsigned n_bits) : n(n_bits) {
    if (n > 64) throw std::invalid_argument("n should be <= 64");
  }

  template <std::uniform_random_bit_generator G>
  result_type operator()(G& g) {
    static_assert(G::min() == 0, "generator minimum should be 0");
    static_assert(G::max() == std::numeric_limits<u64>::max(),
                  "generator maximum should be unsigned 64-bit max");

    auto r = g();
    if (n == 0)
      return 0;
    else
      return static_cast<unsigned>(
          std::popcount(r >> (64 - n)));  // high n bits
  }

  result_type min() const { return 0; }
  result_type max() const { return n; }
};

}  // namespace tpz::test
