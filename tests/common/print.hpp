#pragma once

#include <ostream>
#include <topaz/order_book.hpp>
#include <utility>
#include <variant>
#include <vector>

// These stay in tpz, not tpz::test: GoogleTest finds operator<< and PrintTo by
// argument-dependent lookup, which only searches the namespaces of the types.
namespace tpz {

template <typename Tag>
inline std::ostream& operator<<(std::ostream& os, StrongInt<Tag> v) {
  return os << v.val();
}

inline std::ostream& operator<<(std::ostream& os, Side side) {
  return os << (side == Side::Bid ? "Bid" : "Ask");
}

inline std::ostream& operator<<(std::ostream& os, Tif tif) {
  switch (tif) {
    case Tif::GoodTilCancel:
      return os << "GTC";
    case Tif::ImmediateOrCancel:
      return os << "IOC";
    case Tif::FillOrKill:
      return os << "FOK";
    case Tif::PostOnly:
      return os << "PO";
    case Tif::SmartPostOnly:
      return os << "SPO";
  }
  return os << "Tif(" << std::to_underlying(tif) << ')';
}

inline std::ostream& operator<<(std::ostream& os, MarketTif tif) {
  switch (tif) {
    case MarketTif::ImmediateOrCancel:
      return os << "IOC";
    case MarketTif::FillOrKill:
      return os << "FOK";
  }
  return os << "MarketTif(" << std::to_underlying(tif) << ')';
}

inline std::ostream& operator<<(std::ostream& os, const NewLimit& o) {
  return os << "NewLimit{" << o.side << ' ' << o.qty << " @ " << o.price << ' '
            << o.tif << '}';
}

inline std::ostream& operator<<(std::ostream& os, const NewMarket& o) {
  return os << "NewMarket{" << o.side << ' ' << o.qty << ' ' << o.tif << '}';
}

inline std::ostream& operator<<(std::ostream& os, const Cancel& c) {
  return os << "Cancel{#" << c.id << '}';
}

inline std::ostream& operator<<(std::ostream& os, const Modify& m) {
  return os << "Modify{#" << m.id << ' ' << m.new_qty << " @ " << m.new_price
            << '}';
}

inline std::ostream& operator<<(std::ostream& os, const Request& r) {
  std::visit([&](const auto& alt) { os << alt; }, r);
  return os;
}

inline std::ostream& operator<<(std::ostream& os, const RestingOrder& o) {
  return os << "RestingOrder{#" << o.id << ' ' << o.side << ' ' << o.qty
            << " @ " << o.price << '}';
}

inline std::ostream& operator<<(std::ostream& os, const Level& l) {
  return os << "Level{" << l.qty << " @ " << l.price << '}';
}

inline std::ostream& operator<<(std::ostream& os, const Accepted& e) {
  return os << "Accepted{#" << e.id << ' ' << e.request << '}';
}

inline std::ostream& operator<<(std::ostream& os, const Filled& e) {
  return os << "Filled{#" << e.id << ' ' << e.side << ' ' << e.qty << " @ "
            << e.price << '}';
}

inline std::ostream& operator<<(std::ostream& os, const Fulfilled& e) {
  return os << "Fulfilled{#" << e.id << '}';
}

inline std::ostream& operator<<(std::ostream& os, const Canceled& e) {
  return os << "Canceled{#" << e.id << '}';
}

inline std::ostream& operator<<(std::ostream& os, const Modified& e) {
  return os << "Modified{#" << e.id << ' ' << e.old_qty << " @ " << e.old_price
            << " -> " << e.new_qty << " @ " << e.new_price << '}';
}

inline std::ostream& operator<<(std::ostream& os, Rejected::Reason reason) {
  switch (reason) {
    case Rejected::Reason::InvalidQty:
      return os << "InvalidQty";
    case Rejected::Reason::InvalidPrice:
      return os << "InvalidPrice";
    case Rejected::Reason::OrderIdNotFound:
      return os << "OrderIdNotFound";
    case Rejected::Reason::ModifyNoChanges:
      return os << "ModifyNoChanges";
    case Rejected::Reason::PostOnlyFills:
      return os << "PostOnlyFills";
    case Rejected::Reason::CannotReprice:
      return os << "CannotReprice";
  }
  return os << "Reason(" << std::to_underlying(reason) << ')';
}

inline std::ostream& operator<<(std::ostream& os, const Rejected& e) {
  return os << "Rejected{" << e.request << ", " << e.reason << '}';
}

// Prints event lists as { A, B, ... }. GoogleTest's built-in std::variant
// printer adds the alternative's type name and index to every element, and it
// can't be overridden per element (it's a class specialization that never
// looks for PrintTo), so this overrides printing of the whole vector instead.
inline void PrintTo(const std::vector<Event>& events, std::ostream* os) {
  *os << "{ ";
  for (bool first = true; const Event& e : events) {
    if (!first) *os << ", ";
    first = false;
    std::visit([&](const auto& alt) { *os << alt; }, e);
  }
  *os << " }";
}

}  // namespace tpz
