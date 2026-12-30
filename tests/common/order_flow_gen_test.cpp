#include "order_flow_gen.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <stdexcept>
#include <variant>
#include <vector>

#include "print.hpp"

using namespace tpz;
using namespace tpz::test;

namespace {

constexpr std::size_t N = 10000;

// Reports the first differing index instead of dumping both vectors.
void expect_same(const std::vector<Request>& a, const std::vector<Request>& b) {
  ASSERT_EQ(a.size(), b.size());
  for (std::size_t i = 0; i < a.size(); i++) {
    ASSERT_EQ(a[i], b[i]) << "first difference at request " << i;
  }
}

// Weights that put all of the mix on one request type.
OrderFlowWeights only(int OrderFlowWeights::* field) {
  OrderFlowWeights w{.cancel = 0,
                     .modify = 0,
                     .market_ioc = 0,
                     .market_fok = 0,
                     .limit_gtc = 0,
                     .limit_ioc = 0,
                     .limit_fok = 0,
                     .limit_po = 0,
                     .limit_spo = 0};
  w.*field = 100;
  return w;
}

}  // namespace

// Determinism

TEST(OrderFlowGenTest, ReturnsRequestedCount) {
  EXPECT_EQ(gen_order_flow(0, 0).size(), 0u);
  EXPECT_EQ(gen_order_flow(1, 0).size(), 1u);
  EXPECT_EQ(gen_order_flow(N, 0).size(), N);
}

TEST(OrderFlowGenTest, SameSeedGivesSameSequence) {
  expect_same(gen_order_flow(N, 0), gen_order_flow(N, 0));
  expect_same(gen_order_flow(N, 1234), gen_order_flow(N, 1234));
}

TEST(OrderFlowGenTest, DifferentSeedsGiveDifferentSequences) {
  EXPECT_NE(gen_order_flow(N, 0), gen_order_flow(N, 1));
  EXPECT_NE(gen_order_flow(N, 1), gen_order_flow(N, 2));
}

TEST(OrderFlowGenTest, ShorterRunIsPrefixOfLongerRun) {
  std::vector<Request> long_run = gen_order_flow(N, 7);
  std::vector<Request> short_run = gen_order_flow(N / 2, 7);
  expect_same(short_run,
              std::vector<Request>(long_run.begin(), long_run.begin() + N / 2));
}

// Ranges

TEST(OrderFlowGenTest, LimitPricesWithinSpreadOfMid) {
  for (OrderFlowConfig cfg :
       {OrderFlowConfig{},
        OrderFlowConfig{.mid_price = Price(500), .price_spread = 4},
        OrderFlowConfig{.price_spread = 0}}) {
    SCOPED_TRACE(::testing::Message()
                 << "mid " << cfg.mid_price << ", spread " << cfg.price_spread);
    Price lo = cfg.mid_price - Price(cfg.price_spread / 2);
    Price hi = cfg.mid_price + Price(cfg.price_spread / 2);
    for (const Request& r : gen_order_flow(N, 0, cfg)) {
      if (const auto* o = std::get_if<NewLimit>(&r)) {
        ASSERT_GE(o->price, lo) << r;
        ASSERT_LE(o->price, hi) << r;
      }
    }
  }
}

TEST(OrderFlowGenTest, QtysWithinConfiguredRange) {
  OrderFlowConfig cfg{.qty_lo = 5, .qty_hi = 8};
  for (const Request& r : gen_order_flow(N, 0, cfg)) {
    Qty qty;
    if (const auto* o = std::get_if<NewLimit>(&r))
      qty = o->qty;
    else if (const auto* m = std::get_if<NewMarket>(&r))
      qty = m->qty;
    else
      continue;
    ASSERT_GE(qty, Qty(cfg.qty_lo)) << r;
    ASSERT_LT(qty, Qty(cfg.qty_hi)) << r;  // qty_hi is exclusive
  }
}

TEST(OrderFlowGenTest, CancelIdsAreAtMostOnePastRequestsSoFar) {
  std::vector<Request> flow = gen_order_flow(N, 0);
  for (std::size_t i = 0; i < flow.size(); i++) {
    if (const auto* c = std::get_if<Cancel>(&flow[i])) {
      ASSERT_GE(c->id, OrderId(1)) << "request " << i;
      ASSERT_LE(c->id, OrderId(static_cast<i64>(i + 1))) << "request " << i;
    }
  }
}

TEST(OrderFlowGenTest, ModifyIdsAreAtMostOnePastRequestsSoFar) {
  std::vector<Request> flow =
      gen_order_flow(N, 0, {.weights = only(&OrderFlowWeights::modify)});
  for (std::size_t i = 0; i < flow.size(); i++) {
    if (const auto* m = std::get_if<Modify>(&flow[i])) {
      ASSERT_GE(m->id, OrderId(1)) << "request " << i;
      ASSERT_LE(m->id, OrderId(static_cast<i64>(i + 1))) << "request " << i;
    }
  }
}

TEST(OrderFlowGenTest, ModifyPricesAndQtysWithinConfiguredRanges) {
  OrderFlowConfig cfg{
      .qty_lo = 5, .qty_hi = 8, .weights = only(&OrderFlowWeights::modify)};
  Price lo = cfg.mid_price - Price(cfg.price_spread / 2);
  Price hi = cfg.mid_price + Price(cfg.price_spread / 2);
  for (const Request& r : gen_order_flow(N, 0, cfg)) {
    const auto* m = std::get_if<Modify>(&r);
    ASSERT_NE(m, nullptr) << r;
    ASSERT_GE(m->new_price, lo) << r;
    ASSERT_LE(m->new_price, hi) << r;
    ASSERT_GE(m->new_qty, Qty(cfg.qty_lo)) << r;
    ASSERT_LT(m->new_qty, Qty(cfg.qty_hi)) << r;
  }
}

// Mix

TEST(OrderFlowGenTest, OnlyCancelWeightGivesOnlyCancels) {
  for (const Request& r :
       gen_order_flow(N, 0, {.weights = only(&OrderFlowWeights::cancel)})) {
    ASSERT_TRUE(std::holds_alternative<Cancel>(r)) << r;
  }
}

TEST(OrderFlowGenTest, OnlyOneMarketWeightGivesOnlyThatTif) {
  for (const Request& r :
       gen_order_flow(N, 0, {.weights = only(&OrderFlowWeights::market_ioc)})) {
    const auto* m = std::get_if<NewMarket>(&r);
    ASSERT_NE(m, nullptr) << r;
    ASSERT_EQ(m->tif, MarketTif::ImmediateOrCancel) << r;
  }
  for (const Request& r :
       gen_order_flow(N, 0, {.weights = only(&OrderFlowWeights::market_fok)})) {
    const auto* m = std::get_if<NewMarket>(&r);
    ASSERT_NE(m, nullptr) << r;
    ASSERT_EQ(m->tif, MarketTif::FillOrKill) << r;
  }
}

TEST(OrderFlowGenTest, OnlyOneLimitWeightGivesOnlyThatTif) {
  struct Case {
    int OrderFlowWeights::* field;
    Tif tif;
  };
  for (Case c : {Case(&OrderFlowWeights::limit_gtc, Tif::GoodTilCancel),
                 Case(&OrderFlowWeights::limit_ioc, Tif::ImmediateOrCancel),
                 Case(&OrderFlowWeights::limit_fok, Tif::FillOrKill),
                 Case(&OrderFlowWeights::limit_po, Tif::PostOnly),
                 Case(&OrderFlowWeights::limit_spo, Tif::SmartPostOnly)}) {
    SCOPED_TRACE(::testing::Message() << c.tif);
    for (const Request& r : gen_order_flow(N, 0, {.weights = only(c.field)})) {
      const auto* o = std::get_if<NewLimit>(&r);
      ASSERT_NE(o, nullptr) << r;
      ASSERT_EQ(o->tif, c.tif) << r;
    }
  }
}

TEST(OrderFlowGenTest, OnlyModifyWeightGivesOnlyModifies) {
  for (const Request& r :
       gen_order_flow(N, 0, {.weights = only(&OrderFlowWeights::modify)})) {
    ASSERT_TRUE(std::holds_alternative<Modify>(r)) << r;
  }
}

TEST(OrderFlowGenTest, DefaultMixProducesEveryRequestType) {
  int n_cancel = 0, n_modify = 0, n_market = 0, n_limit = 0, n_po = 0,
      n_spo = 0;
  for (const Request& r : gen_order_flow(N, 0)) {
    if (std::holds_alternative<Cancel>(r))
      n_cancel++;
    else if (std::holds_alternative<Modify>(r))
      n_modify++;
    else if (std::holds_alternative<NewMarket>(r))
      n_market++;
    else {
      switch (std::get<NewLimit>(r).tif) {
        case Tif::PostOnly:
          n_po++;
          break;
        case Tif::SmartPostOnly:
          n_spo++;
          break;
        default:
          n_limit++;
          break;
      }
    }
  }
  EXPECT_GT(n_cancel, 0);
  EXPECT_GT(n_modify, 0);
  EXPECT_GT(n_market, 0);
  EXPECT_GT(n_limit, 0);
  EXPECT_GT(n_po, 0);
  EXPECT_GT(n_spo, 0);
}

// Invalid config

TEST(OrderFlowGenTest, WeightsNotSummingTo100Throw) {
  OrderFlowConfig cfg;
  cfg.weights.cancel += 1;
  EXPECT_THROW(gen_order_flow(1, 0, cfg), std::invalid_argument);
}

TEST(OrderFlowGenTest, OddPriceSpreadThrows) {
  EXPECT_THROW(gen_order_flow(1, 0, {.price_spread = 5}),
               std::invalid_argument);
}

TEST(OrderFlowGenTest, EmptyQtyRangeThrows) {
  EXPECT_THROW(gen_order_flow(N, 0, {.qty_lo = 10, .qty_hi = 10}),
               std::invalid_argument);
}
