#pragma once

#include <gtest/gtest.h>

#include <topaz/order_book.hpp>

namespace tpz::test {

inline Request bid(Price price, Qty qty) {
  return NewLimit(Side::Bid, price, qty, Tif::GoodTilCancel);
}

inline Request ask(Price price, Qty qty) {
  return NewLimit(Side::Ask, price, qty, Tif::GoodTilCancel);
}

inline Request bidm(Qty qty) {
  return NewMarket(Side::Bid, qty, MarketTif::ImmediateOrCancel);
}

inline Request askm(Qty qty) {
  return NewMarket(Side::Ask, qty, MarketTif::ImmediateOrCancel);
}

}  // namespace tpz::test
