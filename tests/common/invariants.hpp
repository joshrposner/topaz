#pragma once

#include <gtest/gtest.h>

#include <cstddef>
#include <topaz/order_book.hpp>
#include <topaz/types.hpp>
#include <unordered_map>

namespace tpz::test {

struct OrderBookAccess {
  static const auto& orders(const OrderBook& b) { return b.orders_; }
  static const auto& sell_orders(const OrderBook& b) { return b.sell_orders_; }
  static const auto& buy_orders(const OrderBook& b) { return b.buy_orders_; }
};

namespace invariants_detail {

// If both levels nonempty, highest bid < lowest ask.
inline void check_bid_vs_ask(const OrderBook& b) {
  if (OrderBookAccess::buy_orders(b).empty() ||
      OrderBookAccess::sell_orders(b).empty())
    return;

  EXPECT_LT(OrderBookAccess::buy_orders(b).begin()->first,
            OrderBookAccess::sell_orders(b).begin()->first)
      << "best bid should be less than best ask";
}

// No price levels with zero orders exist.
inline void check_no_empty_levels(const OrderBook& b) {
  for (const auto& entry : OrderBookAccess::buy_orders(b)) {
    EXPECT_FALSE(entry.second.empty())
        << "bid price level " << entry.first << " is empty";
  }
  for (const auto& entry : OrderBookAccess::sell_orders(b)) {
    EXPECT_FALSE(entry.second.empty())
        << "ask price level " << entry.first << " is empty";
  }
}

// Every resting order has qty > 0.
inline void check_positive_qtys(const OrderBook& b) {
  for (const auto& entry : OrderBookAccess::orders(b)) {
    EXPECT_GT(entry.second.qty, Qty(0))
        << "order #" << entry.first << " should have qty > 0";
  }
}

// Checks three things about the levels() snapshot:
//  1) the totals add up
//  2) each order's side and price match its level
//  3) levels are strictly sorted best-first
inline void check_levels(const OrderBook& b) {
  auto bid_levels = b.levels(Side::Bid);
  auto ask_levels = b.levels(Side::Ask);

  Price last_price(-1);
  for (const auto& level : bid_levels) {
    EXPECT_TRUE(last_price == Price(-1) || level.price < last_price)
        << "bid levels are not sorted highest to lowest";
    Qty total(0);
    for (OrderId id : OrderBookAccess::buy_orders(b).at(level.price)) {
      auto it = OrderBookAccess::orders(b).find(id);
      ASSERT_NE(it, OrderBookAccess::orders(b).end())
          << "order in `buy_orders_` not found in `orders_`";
      RestingOrder order = it->second;
      EXPECT_EQ(order.side, Side::Bid)
          << "ask order contained in `buy_orders_`";
      EXPECT_EQ(order.price, level.price)
          << "bid order with different price contained in price level";
      total += order.qty;
    }
    EXPECT_EQ(total, level.qty) << "incorrect qty sum at a price level";
    last_price = level.price;
  }
  last_price = Price(-1);
  for (const auto& level : ask_levels) {
    EXPECT_TRUE(last_price == Price(-1) || level.price > last_price)
        << "ask levels are not sorted lowest to highest";
    Qty total(0);
    for (OrderId id : OrderBookAccess::sell_orders(b).at(level.price)) {
      auto it = OrderBookAccess::orders(b).find(id);
      ASSERT_NE(it, OrderBookAccess::orders(b).end())
          << "order in `sell_orders_` not found in `orders_`";
      RestingOrder order = it->second;
      EXPECT_EQ(order.side, Side::Ask)
          << "bid order contained in `sell_orders_`";
      EXPECT_EQ(order.price, level.price)
          << "ask order with different price contained in price level";
      total += order.qty;
    }
    EXPECT_EQ(total, level.qty) << "incorrect qty sum at a price level";
    last_price = level.price;
  }
}

// Every order id stored in a level exists in the id → order map,
// and every order in the map appears in exactly one level.
inline void check_map_sync(const OrderBook& b) {
  std::unordered_map<OrderId, std::size_t> counts;

  for (const auto& entry : OrderBookAccess::buy_orders(b)) {
    for (OrderId id : entry.second) {
      ++counts[id];
      EXPECT_TRUE(OrderBookAccess::orders(b).contains(id))
          << "order in `buy_orders_` not found in `orders_`";
    }
  }
  for (const auto& entry : OrderBookAccess::sell_orders(b)) {
    for (OrderId id : entry.second) {
      ++counts[id];
      EXPECT_TRUE(OrderBookAccess::orders(b).contains(id))
          << "order in `sell_orders_` not found in `orders_`";
    }
  }

  for (const auto& entry : OrderBookAccess::orders(b)) {
    ASSERT_TRUE(counts.contains(entry.first))
        << "order in `orders_` not found in `buy_orders_` or `sell_orders_`";
    EXPECT_EQ(counts.at(entry.first), 1)
        << "order in `orders_` appears more than once in "
           "`buy_orders_`/`sell_orders_`";
  }
}

}  // namespace invariants_detail

inline void check_invariants(const OrderBook& b) {
  invariants_detail::check_bid_vs_ask(b);
  invariants_detail::check_no_empty_levels(b);
  invariants_detail::check_positive_qtys(b);
  invariants_detail::check_levels(b);
  invariants_detail::check_map_sync(b);
}

}  // namespace tpz::test
