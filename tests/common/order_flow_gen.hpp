#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <random>
#include <stdexcept>
#include <vector>
#include <topaz/types.hpp>
#include "random.hpp"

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
  SplitMix64 generator(seed);
  for (std::size_t i = 0; i < n; i++) {
    requests.push_back(order_flow_gen_detail::gen_request(cfg, i, generator));
  }
  return requests;
}

} // namespace tpz::test
