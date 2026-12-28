#pragma once

// Reference implementation of the order book: a frozen copy of the Phase 1
// naive `tpz::OrderBook` (src/order_book.cpp, src/match.cpp). Used as the
// trusted side of differential tests. Do not optimize or refactor this; its
// only job is to keep behaving exactly like the Phase 1 book.

#include <algorithm>
#include <functional>
#include <limits>
#include <list>
#include <map>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include <topaz/defs.hpp>
#include <topaz/types.hpp>

namespace tpz::test {

namespace reference_detail {

// Helper to compare a price to the limit.
inline bool crosses(Side side, Price level_price, Price limit) {
  switch (side) {
    case Side::Ask:
      return level_price < limit;
    case Side::Bid:
      return level_price > limit;
  }
  std::unreachable();
}

inline void emit_event(std::vector<Event>* out, Event e) {
  if (out) out->push_back(e);
}

// Per-side implementation of `ReferenceBook::levels`. `Book` is one side's map.
template <class Book>
std::vector<Level> levels_of(
    const Book& book, const std::unordered_map<OrderId, RestingOrder>& orders) {
  std::vector<Level> out;
  out.reserve(book.size());
  for (const auto& [price, ids] : book) {
    Qty total;
    for (OrderId id : ids) {
      auto it = orders.find(id);
      TPZ_ASSERT(it != orders.end());  // this would be an internal error
      total += it->second.qty;
    }
    out.push_back(Level(price, total));
  }
  return out;
}

// Per-side implementation of the level removal in `ReferenceBook::cancel`.
// `Book` is the order's own side's map. Removes the level if it becomes empty.
// No emissions.
template <class Book>
void remove_from_level(Book& book, Price price, OrderId id) {
  auto itp = book.find(price);
  TPZ_ASSERT(itp != book.end());  // this would be an internal error

  std::list<OrderId>& ids = itp->second;
  auto ito = std::find(ids.begin(), ids.end(), id);
  TPZ_ASSERT(ito != ids.end());  // this would be an internal error

  ids.erase(ito);
  if (ids.empty()) book.erase(itp);
}

// Per-side implementation of `ReferenceBook::can_fulfill`. `Book` is the
// opposite side's map. No emissions.
template <class Book>
bool can_fulfill_book(Book& book,
                      std::unordered_map<OrderId, RestingOrder>& orders,
                      Side side, Price limit, Qty qty) {
  for (auto [price, ids] : book) {
    if (crosses(side, price, limit)) break;
    for (OrderId id : ids) {
      auto it = orders.find(id);
      TPZ_ASSERT(it != orders.end());  // this would be an internal error
      qty -= it->second.qty;
      if (qty <= Qty(0)) break;
    }
    if (qty <= Qty(0)) break;
  }
  return qty <= Qty(0);
}

// Per-side implementation of `ReferenceBook::sweep`. `Book` is the opposite
// side's map. Responsible only for emission of `Filled`/`Fulfilled`
template <class Book>
Qty sweep_book(Book& book, std::unordered_map<OrderId, RestingOrder>& orders,
               OrderId id, Side side, Price limit, Qty qty,
               std::vector<Event>* out) {
  for (auto itp = book.begin(); itp != book.end();) {
    Price price = itp->first;
    std::list<OrderId>& ids = itp->second;
    if (crosses(side, price, limit)) break;

    for (auto iti = ids.begin(); iti != ids.end();) {
      auto ito = orders.find(*iti);
      TPZ_ASSERT(ito != orders.end());  // this would be an internal error

      RestingOrder& order = ito->second;
      if (order.qty >= qty) {
        // sufficient quantity, incoming order fulfilled, resting order
        // partially filled (or resting order fulfilled if equal qtys)
        emit_event(out, Filled(id, side, price, qty));
        emit_event(out, Filled(order.id, order.side, price, qty));
        order.qty -= qty;
        qty = Qty(0);
        emit_event(out, Fulfilled(id));
        if (order.qty == Qty(0)) {
          emit_event(out, Fulfilled(order.id));
          orders.erase(ito);
          iti = ids.erase(iti);
        }
        break;
      } else if (qty > order.qty) {
        // insufficient quantity, incoming order partially filled, resting order
        // fulfilled
        emit_event(out, Filled(id, side, price, order.qty));
        emit_event(out, Filled(order.id, order.side, price, order.qty));
        qty -= order.qty;
        order.qty = Qty(0);
        emit_event(out, Fulfilled(order.id));
        orders.erase(ito);
        iti = ids.erase(iti);
      }
    }
    if (ids.empty())
      itp = book.erase(itp);
    else
      itp++;

    if (qty == Qty(0)) break;
  }
  return qty;
}

}  // namespace reference_detail

/// @brief Frozen copy of the Phase 1 `tpz::OrderBook`, used as the reference
/// implementation in differential tests.
class ReferenceBook {
 public:
  /// @brief Creates an empty order book
  ReferenceBook() noexcept : next_id_(OrderId(1)) {}

  /// @brief Submits a request to the engine.
  /// A request is a new market order, a new limit order, or a cancel.
  void submit(Request request) {
    std::visit(VisitHelper([&](auto order) { dispatch(order, nullptr); },
                           [&](Cancel c) { cancel(c, nullptr); }),
               request);
  }

  /// @brief Submits a request to the engine and records events.
  /// A request is a new market order, a new limit order, or a cancel.
  /// @param out A vector to push events generated by the engine into.
  void submit(Request request, std::vector<Event>& out) {
    std::visit(VisitHelper([&](auto order) { dispatch(order, &out); },
                           [&](Cancel c) { cancel(c, &out); }),
               request);
  }

  /// @brief Gets a map of order ID -> order
  const std::unordered_map<OrderId, RestingOrder>& orders() const {
    return orders_;
  }

  /// @brief Gets an L2 snapshot of one side of the book.
  /// @return Every price level on @p side, best price first, each with the
  /// total remaining qty resting at it. The best bid or ask is the first
  /// element.
  [[nodiscard]] std::vector<Level> levels(Side side) const {
    switch (side) {
      case Side::Ask:
        return reference_detail::levels_of(sell_orders_, orders_);
      case Side::Bid:
        return reference_detail::levels_of(buy_orders_, orders_);
    }
    std::unreachable();
  }

 private:
  std::unordered_map<OrderId, RestingOrder> orders_;
  std::map<Price, std::list<OrderId>> sell_orders_;
  std::map<Price, std::list<OrderId>, std::greater<Price>> buy_orders_;

  OrderId next_id_;

  // Responsible only for emission of `Rejected` or `Cancelled`
  void cancel(Cancel c, std::vector<Event>* out) {
    auto it = orders_.find(c.id);

    if (it == orders_.end()) {
      emit(out, Rejected(c, Rejected::Reason::OrderIdNotFound));
      return;
    }

    RestingOrder order = it->second;

    switch (order.side) {
      case Side::Ask:
        reference_detail::remove_from_level(sell_orders_, order.price,
                                            order.id);
        break;
      case Side::Bid:
        reference_detail::remove_from_level(buy_orders_, order.price, order.id);
        break;
    }

    orders_.erase(it);

    emit(out, Canceled(order.id));
  }

  // Responsible only for emission of `Rejected`/`Accepted` and `Canceled` for
  // IOC/FOK
  void dispatch(NewLimit order, std::vector<Event>* out) {
    if (order.qty <= Qty(0)) {
      emit(out, Rejected(order, Rejected::Reason::InvalidQty));
      return;
    }
    if (order.price <= Price(0)) {
      emit(out, Rejected(order, Rejected::Reason::InvalidPrice));
      return;
    }

    OrderId id = gen_id();
    emit(out, Accepted(id, order));

    switch (order.tif) {
      case Tif::GoodTilCancel: {
        Qty rem = sweep(id, order.side, order.price, order.qty, out);
        rest(id, order.side, order.price, rem);
        break;
      }
      case Tif::ImmediateOrCancel: {
        Qty rem = sweep(id, order.side, order.price, order.qty, out);
        if (rem > Qty(0)) emit(out, Canceled(id));
        break;
      }
      case Tif::FillOrKill: {
        if (!can_fulfill(order.side, order.price, order.qty)) {
          emit(out, Canceled(id));
          break;
        }
        sweep(id, order.side, order.price, order.qty, out);
        break;
      }
    }
  }

  // Responsible only for emission of `Rejected`/`Accepted` and `Canceled` for
  // IOC/FOK
  void dispatch(NewMarket order, std::vector<Event>* out) {
    if (order.qty <= Qty(0)) {
      emit(out, Rejected(order, Rejected::Reason::InvalidQty));
      return;
    }

    OrderId id = gen_id();
    emit(out, Accepted(id, order));

    Price price_max = std::numeric_limits<Price>::max();
    Price price_min = std::numeric_limits<Price>::min();
    Price sentinel_price = (order.side == Side::Ask ? price_min : price_max);

    switch (order.tif) {
      case MarketTif::ImmediateOrCancel: {
        Qty rem = sweep(id, order.side, sentinel_price, order.qty, out);
        if (rem > Qty(0)) emit(out, Canceled(id));
        break;
      }
      case MarketTif::FillOrKill: {
        if (!can_fulfill(order.side, sentinel_price, order.qty)) {
          emit(out, Canceled(id));
          break;
        }
        sweep(id, order.side, sentinel_price, order.qty, out);
        break;
      }
    }
  }

  [[nodiscard]] OrderId gen_id() {
    next_id_ += OrderId(1);
    return next_id_ - OrderId(1);
  }

  // No emissions.
  bool can_fulfill(Side side, Price limit, Qty qty) {
    switch (side) {
      case Side::Ask:
        return reference_detail::can_fulfill_book(buy_orders_, orders_, side,
                                                  limit, qty);
      case Side::Bid:
        return reference_detail::can_fulfill_book(sell_orders_, orders_, side,
                                                  limit, qty);
    }
    std::unreachable();
  }

  // Responsible only for emission of `Filled`/`Fulfilled`
  Qty sweep(OrderId id, Side side, Price limit, Qty qty,
            std::vector<Event>* out) {
    switch (side) {
      case Side::Ask:
        return reference_detail::sweep_book(buy_orders_, orders_, id, side,
                                            limit, qty, out);
      case Side::Bid:
        return reference_detail::sweep_book(sell_orders_, orders_, id, side,
                                            limit, qty, out);
    }
    std::unreachable();
  }

  // No emissions.
  void rest(OrderId id, Side side, Price price, Qty rem) {
    if (rem <= Qty(0)) return;

    RestingOrder rest(id, side, price, rem);
    orders_[id] = rest;
    switch (side) {
      case Side::Ask:
        sell_orders_[price].push_back(id);
        break;
      case Side::Bid:
        buy_orders_[price].push_back(id);
        break;
    }
  }

  void emit(std::vector<Event>* out, Event e) {
    if (out) out->push_back(e);
  }
};

}  // namespace tpz::test
