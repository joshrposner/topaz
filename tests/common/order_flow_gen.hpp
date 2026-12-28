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

struct OrderFlowWeights {
  int cancel = 10;
  int market_ioc = 4;
  int market_fok = 1;
  int limit_gtc = 65;
  int limit_ioc = 10;
  int limit_fok = 10;

  constexpr int total() const { return cancel + market_ioc + market_fok + limit_gtc + limit_ioc + limit_fok; }
  constexpr int market() const { return market_ioc + market_fok; }
  constexpr int limit() const { return limit_gtc + limit_ioc + limit_fok; }
};

struct OrderFlowConfig {
  Price mid_price = Price(10000);
  unsigned price_spread = 20; // number of bits for binomial, should be even and <= 64
  i64 qty_lo = 0;  // inclusive; 0 occasionally exercises invalid qty
  i64 qty_hi = 51; // exclusive
  OrderFlowWeights weights{};
};

namespace order_flow_gen_detail {

struct SplitMix64 {
  using result_type = u64;
  u64 state;

  constexpr explicit SplitMix64(u64 seed = 0) noexcept : state(seed) {}

  static constexpr result_type min() noexcept { return 0; }
  static constexpr result_type max() noexcept { return std::numeric_limits<result_type>::max(); }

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

inline Side rand_side(SplitMix64& g) {
  return BinomialHalf(1)(g) == 1 ? Side::Ask : Side::Bid;
}

inline Qty rand_qty(const OrderFlowConfig& cfg, SplitMix64& g) {
  return Qty(UniformInt(cfg.qty_lo, cfg.qty_hi)(g));
}

inline Price rand_price(const OrderFlowConfig& cfg, SplitMix64& g) {
  return cfg.mid_price + Price(int(BinomialHalf(cfg.price_spread)(g)) - int(cfg.price_spread / 2));
}

inline OrderId rand_id(std::size_t iteration, SplitMix64& g) {
  return OrderId(UniformInt(1, static_cast<i64>(iteration + 2))(g));
}

inline MarketTif rand_market_tif(const OrderFlowConfig& cfg, SplitMix64& g) {
  return UniformInt(0, cfg.weights.market())(g) < cfg.weights.market_ioc ? MarketTif::ImmediateOrCancel : MarketTif::FillOrKill;
}

inline Tif rand_tif(const OrderFlowConfig& cfg, SplitMix64& g) {
  int r = int(UniformInt(0, cfg.weights.limit())(g));
  if (r < cfg.weights.limit_gtc) return Tif::GoodTilCancel;
  else if (r < cfg.weights.limit_gtc + cfg.weights.limit_ioc) return Tif::ImmediateOrCancel;
  else return Tif::FillOrKill;
}

inline Cancel gen_cancel(std::size_t iteration, SplitMix64& g) {
  return Cancel(rand_id(iteration, g));
}

inline NewMarket gen_market(const OrderFlowConfig& cfg, SplitMix64& g) {
  // line-by-line to ensure determinism between different compilers
  Side side = rand_side(g);
  Qty qty = rand_qty(cfg, g);
  MarketTif tif = rand_market_tif(cfg, g);
  return NewMarket(side, qty, tif);
}

inline NewLimit gen_limit(const OrderFlowConfig& cfg, SplitMix64& g) {
  // line-by-line to ensure determinism between different compilers
  Side side = rand_side(g);
  Price price = rand_price(cfg, g);
  Qty qty = rand_qty(cfg, g);
  Tif tif = rand_tif(cfg, g);
  return NewLimit(side, price, qty, tif);
}

inline Request gen_request(const OrderFlowConfig& cfg, std::size_t iteration, SplitMix64& g) {
  int r = int(UniformInt(0, cfg.weights.total())(g));
  if (r < cfg.weights.cancel) return gen_cancel(iteration, g);
  else if (r < cfg.weights.cancel + cfg.weights.market()) return gen_market(cfg, g);
  else return gen_limit(cfg, g);
}

} // namespace order_flow_gen_detail


inline std::vector<Request> gen_order_flow(std::size_t n, u64 seed, OrderFlowConfig cfg = {}) {
  if (cfg.weights.total() != 100) throw std::invalid_argument("order flow weights should add up to 100");
  if (cfg.price_spread % 2 != 0) throw std::invalid_argument("price spread should be even");

  std::vector<Request> requests;
  requests.reserve(n);
  order_flow_gen_detail::SplitMix64 generator(seed);
  for (std::size_t i = 0; i < n; i++) {
    requests.push_back(order_flow_gen_detail::gen_request(cfg, i, generator));
  }
  return requests;
}

} // namespace tpz::test
