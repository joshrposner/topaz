#pragma once

// Reference implementation of the order book: a frozen copy of the naive
// `tpz::OrderBook` (src/order_book.cpp, src/match.cpp), including post-only and
// modify. Used as the trusted side of differential tests. Do not optimize or
// refactor this; its only job is to keep behaving exactly like the naive book.

#include <algorithm>
#include <functional>
#include <limits>
#include <list>
#include <map>
#include <topaz/defs.hpp>
#include <topaz/types.hpp>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace tpz::test {

namespace reference_detail {

inline bool crosses(Side side, Price level_price, Price limit) {
  switch (side) {
    case Side::Ask:
      return level_price < limit;
    case Side::Bid:
      return level_price > limit;
  }
  std::unreachable();
}

inline void emit(std::vector<Event>* out, Event e) {
  if (out) out->push_back(e);
}

template <class Map>
std::vector<Level> levels_help(
    const Map& book, const std::unordered_map<OrderId, RestingOrder>& orders) {
  std::vector<Level> out;
  out.reserve(book.size());
  for (const auto& [price, ids] : book) {
    Qty total;
    for (OrderId id : ids) {
      auto it = orders.find(id);
      TPZ_ASSERT(it != orders.end());
      total += it->second.qty;
    }
    out.push_back(Level(price, total));
  }
  return out;
}

template <class Map>
void remove_from_level(Map& book, Price price, OrderId id) {
  auto itp = book.find(price);
  TPZ_ASSERT(itp != book.end());

  std::list<OrderId>& ids = itp->second;
  auto ito = std::find(ids.begin(), ids.end(), id);
  TPZ_ASSERT(ito != ids.end());

  ids.erase(ito);
  if (ids.empty()) book.erase(itp);
}

template <class Book>
bool can_fulfill_book(Book& book,
                      std::unordered_map<OrderId, RestingOrder>& orders,
                      Side side, Price limit, Qty qty) {
  for (auto [price, ids] : book) {
    if (crosses(side, price, limit)) break;
    for (OrderId id : ids) {
      auto it = orders.find(id);
      TPZ_ASSERT(it != orders.end());
      qty -= it->second.qty;
      if (qty <= Qty(0)) break;
    }
    if (qty <= Qty(0)) break;
  }
  return qty <= Qty(0);
}

template <class Book>
bool any_fill_book(Book& book, Side side, Price limit) {
  for (auto [price, ids] : book) {
    return !crosses(side, price, limit);
  }
  return false;
}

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
      TPZ_ASSERT(ito != orders.end());

      RestingOrder& order = ito->second;
      if (order.qty >= qty) {
        emit(out, Filled(id, side, price, qty));
        emit(out, Filled(order.id, order.side, price, qty));
        order.qty -= qty;
        qty = Qty(0);
        emit(out, Fulfilled(id));
        if (order.qty == Qty(0)) {
          emit(out, Fulfilled(order.id));
          orders.erase(ito);
          iti = ids.erase(iti);
        }
        break;
      } else if (qty > order.qty) {
        emit(out, Filled(id, side, price, order.qty));
        emit(out, Filled(order.id, order.side, price, order.qty));
        qty -= order.qty;
        order.qty = Qty(0);
        emit(out, Fulfilled(order.id));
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
  ReferenceBook() noexcept : next_id_(OrderId(1)) {}

  void submit(Request request) {
    std::visit(VisitHelper([&](auto order) { dispatch(order, nullptr); },
                           [&](Cancel c) { cancel(c, nullptr); },
                           [&](Modify m) { modify(m, nullptr); }),
               request);
  }

  void submit(Request request, std::vector<Event>& out) {
    std::visit(VisitHelper([&](auto order) { dispatch(order, &out); },
                           [&](Cancel c) { cancel(c, &out); },
                           [&](Modify m) { modify(m, &out); }),
               request);
  }

  const std::unordered_map<OrderId, RestingOrder>& orders() const {
    return orders_;
  }

  [[nodiscard]] std::vector<Level> levels(Side side) const {
    switch (side) {
      case Side::Ask:
        return reference_detail::levels_help(sell_orders_, orders_);
      case Side::Bid:
        return reference_detail::levels_help(buy_orders_, orders_);
    }
    std::unreachable();
  }

 private:
  std::unordered_map<OrderId, RestingOrder> orders_;
  std::map<Price, std::list<OrderId>> sell_orders_;
  std::map<Price, std::list<OrderId>, std::greater<Price>> buy_orders_;

  OrderId next_id_;

  void cancel(Cancel c, std::vector<Event>* out) {
    auto it = orders_.find(c.id);

    if (it == orders_.end()) {
      reference_detail::emit(out,
                             Rejected(c, Rejected::Reason::OrderIdNotFound));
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

    reference_detail::emit(out, Canceled(order.id));
  }

  void modify(Modify m, std::vector<Event>* out) {
    if (m.new_price <= Price(0)) {
      reference_detail::emit(out, Rejected(m, Rejected::Reason::InvalidPrice));
      return;
    }
    if (m.new_qty <= Qty(0)) {
      reference_detail::emit(out, Rejected(m, Rejected::Reason::InvalidQty));
      return;
    }

    auto it = orders_.find(m.id);

    if (it == orders_.end()) {
      reference_detail::emit(out,
                             Rejected(m, Rejected::Reason::OrderIdNotFound));
      return;
    }

    RestingOrder& order = it->second;

    if (m.new_price != order.price || m.new_qty > order.qty) {
      reference_detail::emit(
          out, Modified(m.id, order.price, m.new_price, order.qty, m.new_qty));

      switch (order.side) {
        case Side::Ask:
          reference_detail::remove_from_level(sell_orders_, order.price,
                                              order.id);
          order.price = m.new_price;
          order.qty = m.new_qty;
          sell_orders_[order.price].push_back(order.id);
          break;
        case Side::Bid:
          reference_detail::remove_from_level(buy_orders_, order.price,
                                              order.id);
          order.price = m.new_price;
          order.qty = m.new_qty;
          buy_orders_[order.price].push_back(order.id);
          break;
      }
    } else if (m.new_qty == order.qty) {
      reference_detail::emit(out,
                             Rejected(m, Rejected::Reason::ModifyNoChanges));
      return;
    } else {
      reference_detail::emit(
          out, Modified(m.id, order.price, m.new_price, order.qty, m.new_qty));
      order.qty = m.new_qty;
    }

    order.qty = sweep(order.id, order.side, order.price, order.qty, out);
    if (order.qty == Qty(0)) {
      switch (order.side) {
        case Side::Ask:
          reference_detail::remove_from_level(sell_orders_, order.price,
                                              order.id);
          break;
        case Side::Bid:
          reference_detail::remove_from_level(buy_orders_, order.price,
                                              order.id);
          break;
      }

      orders_.erase(it);
    }
  }

  void dispatch(NewLimit order, std::vector<Event>* out) {
    if (order.qty <= Qty(0)) {
      reference_detail::emit(out,
                             Rejected(order, Rejected::Reason::InvalidQty));
      return;
    }
    if (order.price <= Price(0)) {
      reference_detail::emit(out,
                             Rejected(order, Rejected::Reason::InvalidPrice));
      return;
    }

    switch (order.tif) {
      case Tif::GoodTilCancel: {
        OrderId id = gen_id();
        reference_detail::emit(out, Accepted(id, order));
        Qty rem = sweep(id, order.side, order.price, order.qty, out);
        rest(id, order.side, order.price, rem);
        break;
      }
      case Tif::ImmediateOrCancel: {
        OrderId id = gen_id();
        reference_detail::emit(out, Accepted(id, order));
        Qty rem = sweep(id, order.side, order.price, order.qty, out);
        if (rem > Qty(0)) reference_detail::emit(out, Canceled(id));
        break;
      }
      case Tif::FillOrKill: {
        OrderId id = gen_id();
        reference_detail::emit(out, Accepted(id, order));
        if (!can_fulfill(order.side, order.price, order.qty)) {
          reference_detail::emit(out, Canceled(id));
          break;
        }
        sweep(id, order.side, order.price, order.qty, out);
        break;
      }
      case Tif::PostOnly: {
        if (any_fill(order.side, order.price))
          reference_detail::emit(
              out, Rejected(order, Rejected::Reason::PostOnlyFills));
        else
          dispatch(
              NewLimit(order.side, order.price, order.qty, Tif::GoodTilCancel),
              out);
        break;
      }
      case Tif::SmartPostOnly: {
        if (any_fill(order.side, order.price)) {
          switch (order.side) {
            case Side::Ask: {
              auto entry = buy_orders_.begin();
              TPZ_ASSERT(entry != buy_orders_.end());
              Price best_bid = entry->first;
              if (best_bid == std::numeric_limits<Price>::max()) {
                reference_detail::emit(
                    out, Rejected(order, Rejected::Reason::CannotReprice));
                break;
              }
              dispatch(NewLimit(order.side, best_bid + Price(1), order.qty,
                                Tif::GoodTilCancel),
                       out);
              break;
            }
            case Side::Bid: {
              auto entry = sell_orders_.begin();
              TPZ_ASSERT(entry != sell_orders_.end());
              Price best_ask = entry->first;
              if (best_ask <= Price(1)) {
                reference_detail::emit(
                    out, Rejected(order, Rejected::Reason::CannotReprice));
                break;
              }
              dispatch(NewLimit(order.side, best_ask - Price(1), order.qty,
                                Tif::GoodTilCancel),
                       out);
              break;
            }
          }
        } else
          dispatch(
              NewLimit(order.side, order.price, order.qty, Tif::GoodTilCancel),
              out);
        break;
      }
    }
  }

  void dispatch(NewMarket order, std::vector<Event>* out) {
    if (order.qty <= Qty(0)) {
      reference_detail::emit(out,
                             Rejected(order, Rejected::Reason::InvalidQty));
      return;
    }

    OrderId id = gen_id();
    reference_detail::emit(out, Accepted(id, order));

    Price price_max = std::numeric_limits<Price>::max();
    Price price_min = std::numeric_limits<Price>::min();
    Price sentinel_price = (order.side == Side::Ask ? price_min : price_max);

    switch (order.tif) {
      case MarketTif::ImmediateOrCancel: {
        Qty rem = sweep(id, order.side, sentinel_price, order.qty, out);
        if (rem > Qty(0)) reference_detail::emit(out, Canceled(id));
        break;
      }
      case MarketTif::FillOrKill: {
        if (!can_fulfill(order.side, sentinel_price, order.qty)) {
          reference_detail::emit(out, Canceled(id));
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

  bool any_fill(Side side, Price limit) {
    switch (side) {
      case Side::Ask:
        return reference_detail::any_fill_book(buy_orders_, side, limit);
      case Side::Bid:
        return reference_detail::any_fill_book(sell_orders_, side, limit);
    }
    std::unreachable();
  }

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
};

}  // namespace tpz::test
