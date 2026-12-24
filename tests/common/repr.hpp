#pragma once

#include <sstream>
#include <string>

#include <topaz/order_book.hpp>
#include <utility>
#include <variant>
#include "topaz/types.hpp"

namespace tpz::test {

namespace repr_detail {

template <typename T>
std::string to_string_helper(const T& val) {
    std::ostringstream oss;
    oss << val;
    return oss.str();
}

template <typename First, typename... Rest>
std::string join(First first, Rest... rest) {
    std::string ret = to_string_helper(first);
    ((ret += ' ' + to_string_helper(rest)), ...);
    return ret;
}

}  // namespace repr_detail

inline std::string repr(Rejected::Reason r) {
  switch (r) {
    case Rejected::Reason::InvalidQty:
      return "INVALID QTY";
    case Rejected::Reason::InvalidPrice:
      return "INVALID PRICE";
    case Rejected::Reason::OrderIdNotFound:
      return "NOT FOUND";
  }
}

// Only non-default TIFs are printed: GTC for limits, IOC for market orders.
inline std::string repr(Request r) {
  return std::visit(VisitHelper(
    [](NewLimit nl) {
      std::string s = repr_detail::join(nl.side == Side::Ask ? "SELL" : "BUY", nl.qty.val(), '@', nl.price.val());
      if (nl.tif == Tif::ImmediateOrCancel) s += " IOC";
      if (nl.tif == Tif::FillOrKill) s += " FOK";
      return s;
    },
    [](NewMarket nm) {
      std::string s = repr_detail::join(nm.side == Side::Ask ? "SELL" : "BUY", nm.qty.val(), "MARKET");
      if (nm.tif == MarketTif::FillOrKill) s += " FOK";
      return s;
    },
    [](Cancel c) { return repr_detail::join("CANCEL", c.id.val()); }
  ), r);
}

inline std::string repr(Event e) {
  return std::visit(VisitHelper(
    [](Accepted a) { return repr_detail::join("ACCEPTED", a.id.val(), repr(a.request)); },
    [](Filled f) { return repr_detail::join("FILLED", f.id.val(), f.side == Side::Ask ? "ASK" : "BID", f.qty.val(), '@', f.price.val()); },
    [](Fulfilled ff) { return repr_detail::join("FULFILLED", ff.id.val()); },
    [](Canceled c) { return repr_detail::join("CANCELED", c.id.val()); },
    [](Rejected r) { return repr_detail::join("REJECTED", repr(r.request), repr(r.reason)); }
  ), e);
}

}  // namespace tpz::test
