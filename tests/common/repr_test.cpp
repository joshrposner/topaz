#include "repr.hpp"

#include <gtest/gtest.h>

#include "builders.hpp"

using namespace tpz;
using namespace tpz::test;

// Requests

TEST(ReprTest, NewLimitSell) {
  EXPECT_EQ("SELL 10 @ 10125", repr(ask(Price(10125), Qty(10))));
}

TEST(ReprTest, NewLimitBuy) {
  EXPECT_EQ("BUY 5 @ 10124", repr(bid(Price(10124), Qty(5))));
}

TEST(ReprTest, NewMarketSell) {
  EXPECT_EQ("SELL 20 MARKET", repr(askm(Qty(20))));
}

TEST(ReprTest, NewMarketBuy) {
  EXPECT_EQ("BUY 40 MARKET", repr(bidm(Qty(40))));
}

TEST(ReprTest, Cancel) { EXPECT_EQ("CANCEL 2", repr(Cancel(OrderId(2)))); }

TEST(ReprTest, NewLimitPostOnly) {
  EXPECT_EQ("BUY 5 @ 10124 PO",
            repr(NewLimit(Side::Bid, Price(10124), Qty(5), Tif::PostOnly)));
}

TEST(ReprTest, NewLimitSmartPostOnly) {
  EXPECT_EQ("SELL 10 @ 10125 SPO", repr(NewLimit(Side::Ask, Price(10125),
                                                 Qty(10), Tif::SmartPostOnly)));
}

TEST(ReprTest, Modify) {
  EXPECT_EQ("MODIFY 3 8 @ 10126",
            repr(Modify(OrderId(3), Price(10126), Qty(8))));
}

// Rejection reasons

TEST(ReprTest, ReasonInvalidQty) {
  EXPECT_EQ("INVALID QTY", repr(Rejected::Reason::InvalidQty));
}

TEST(ReprTest, ReasonInvalidPrice) {
  EXPECT_EQ("INVALID PRICE", repr(Rejected::Reason::InvalidPrice));
}

TEST(ReprTest, ReasonOrderIdNotFound) {
  EXPECT_EQ("NOT FOUND", repr(Rejected::Reason::OrderIdNotFound));
}

TEST(ReprTest, ReasonModifyNoChanges) {
  EXPECT_EQ("NO CHANGES", repr(Rejected::Reason::ModifyNoChanges));
}

TEST(ReprTest, ReasonPostOnlyFills) {
  EXPECT_EQ("POST-ONLY WOULD FILL", repr(Rejected::Reason::PostOnlyFills));
}

TEST(ReprTest, ReasonCannotReprice) {
  EXPECT_EQ("CANNOT REPRICE", repr(Rejected::Reason::CannotReprice));
}

// Events

TEST(ReprTest, AcceptedLimitSell) {
  EXPECT_EQ("ACCEPTED 1 SELL 10 @ 10125",
            repr(Accepted(OrderId(1), ask(Price(10125), Qty(10)))));
}

TEST(ReprTest, AcceptedLimitBuy) {
  EXPECT_EQ("ACCEPTED 2 BUY 5 @ 10124",
            repr(Accepted(OrderId(2), bid(Price(10124), Qty(5)))));
}

TEST(ReprTest, AcceptedMarketSell) {
  EXPECT_EQ("ACCEPTED 1 SELL 20 MARKET",
            repr(Accepted(OrderId(1), askm(Qty(20)))));
}

TEST(ReprTest, AcceptedMarketBuy) {
  EXPECT_EQ("ACCEPTED 2 BUY 40 MARKET",
            repr(Accepted(OrderId(2), bidm(Qty(40)))));
}

TEST(ReprTest, AcceptedCancel) {
  EXPECT_EQ("ACCEPTED 3 CANCEL 1",
            repr(Accepted(OrderId(3), Cancel(OrderId(1)))));
}

TEST(ReprTest, FilledAsk) {
  EXPECT_EQ("FILLED 1 ASK 10 @ 10125",
            repr(Filled(OrderId(1), Side::Ask, Price(10125), Qty(10))));
}

TEST(ReprTest, FilledBid) {
  EXPECT_EQ("FILLED 2 BID 5 @ 10124",
            repr(Filled(OrderId(2), Side::Bid, Price(10124), Qty(5))));
}

TEST(ReprTest, Fulfilled) {
  EXPECT_EQ("FULFILLED 4", repr(Fulfilled(OrderId(4))));
}

TEST(ReprTest, Canceled) {
  EXPECT_EQ("CANCELED 7", repr(Canceled(OrderId(7))));
}

TEST(ReprTest, Modified) {
  EXPECT_EQ(
      "MODIFIED 3 5 @ 10124 -> 8 @ 10126",
      repr(Modified(OrderId(3), Price(10124), Price(10126), Qty(5), Qty(8))));
}

TEST(ReprTest, RejectedLimitInvalidQty) {
  EXPECT_EQ(
      "REJECTED BUY 0 @ 10124 INVALID QTY",
      repr(Rejected(bid(Price(10124), Qty(0)), Rejected::Reason::InvalidQty)));
}

TEST(ReprTest, RejectedMarketInvalidQty) {
  EXPECT_EQ("REJECTED SELL 0 MARKET INVALID QTY",
            repr(Rejected(askm(Qty(0)), Rejected::Reason::InvalidQty)));
}

TEST(ReprTest, RejectedLimitInvalidPrice) {
  EXPECT_EQ(
      "REJECTED BUY 5 @ 0 INVALID PRICE",
      repr(Rejected(bid(Price(0), Qty(5)), Rejected::Reason::InvalidPrice)));
}

TEST(ReprTest, RejectedCancelNotFound) {
  EXPECT_EQ(
      "REJECTED CANCEL 99 NOT FOUND",
      repr(Rejected(Cancel(OrderId(99)), Rejected::Reason::OrderIdNotFound)));
}
