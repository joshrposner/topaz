#pragma once

#include <cstdint>
#include <functional>
#include <limits>
#include <variant>

namespace tpz {

typedef std::int64_t i64;
typedef std::uint64_t u64;
typedef unsigned char u8;

/// @brief Integer wrapper that makes each @p Tag a distinct,
/// non-interchangeable type.
///
/// Prevents mixing up values that share a representation, such as passing a
/// price where a quantity is expected. Construction from a raw integer is
/// explicit, so every value is labeled at the call site: `Price(10125)`, not
/// `10125`. Supports comparison only; there is no arithmetic yet.
///
/// All members are `constexpr`, so values can be used in constant expressions
/// and `static_assert`.
///
/// @tparam Tag Empty struct that only distinguishes one StrongInt type from
/// another.
template <typename Tag>
class StrongInt {
 public:
  /// @brief Underlying integer representation.
  using Rep = i64;

  /// @brief Creates a value of zero.
  constexpr StrongInt() : val_(0) {};

  /// @brief Wraps the raw integer @p val.
  constexpr explicit StrongInt(Rep val) : val_(val) {}

  /// @brief Adds @p rhs to the underlying value.
  constexpr StrongInt& operator+=(StrongInt rhs) {
    val_ += rhs.val_;
    return *this;
  }
  /// @brief Subtracts @p rhs from the underlying value.
  constexpr StrongInt& operator-=(StrongInt rhs) {
    val_ -= rhs.val_;
    return *this;
  }

  /// @brief Sum of the underlying values.
  friend constexpr StrongInt operator+(StrongInt lhs, StrongInt rhs) {
    return lhs += rhs;
  }
  /// @brief Difference of the underlying values.
  friend constexpr StrongInt operator-(StrongInt lhs, StrongInt rhs) {
    return lhs -= rhs;
  }

  /// @brief Returns the underlying integer.
  [[nodiscard]] constexpr Rep val() const { return val_; }

  /// @brief Compares by underlying value. Also provides `==` and `!=`.
  friend constexpr auto operator<=>(StrongInt, StrongInt) = default;

 private:
  Rep val_;
};

struct PriceTag {};
struct QtyTag {};
struct OrderIdTag {};

/// @brief Price in integer ticks. Never floating point.
using Price = StrongInt<PriceTag>;
/// @brief Order quantity in whole units.
using Qty = StrongInt<QtyTag>;
/// @brief Book-assigned order identifier, reported in `Accepted`. A Cancel or
/// Modify uses it to find its order.
using OrderId = StrongInt<OrderIdTag>;

/// @brief Side of the book an order belongs to.
enum class Side {
  Bid,  ///< Buy order.
  Ask,  ///< Sell order.
};

/// @brief Time in force for a limit order: what happens when it does not fill
/// on arrival.
///
/// The post-only values are strictly execution instructions rather than times
/// in force, but post-only is only valid with GTC semantics, so folding them in
/// here keeps invalid combinations (post-only IOC/FOK) unrepresentable.
enum class Tif {
  /// Fill what is possible now; the remainder rests on the book until filled or
  /// cancelled.
  GoodTilCancel,
  /// Fill what is possible now; cancel the remainder. Never rests on the book.
  ImmediateOrCancel,
  /// Fill the entire quantity now, or cancel the whole order with no fills.
  FillOrKill,
  /// Post-only: rest like GTC, but reject the whole order if it would trade on
  /// arrival.
  PostOnly,
  /// Smart post-only: rest like GTC; if it would trade on arrival, reprice it
  /// to one tick inside the best opposite price so that it rests instead. If
  /// that price is not valid, reject the whole order.
  SmartPostOnly,
};

/// @brief Time in force for a market order. Same meanings as the matching Tif
/// values.
///
/// There is no GoodTilCancel: a market order has no price, so its remainder
/// cannot rest on the book. Separate from Tif so that combination cannot be
/// represented.
///
/// @note The underlying values differ from Tif's, so convert with a `switch`,
/// not a cast.
enum class MarketTif {
  /// Fill what is possible now; cancel the remainder. Never rests on the book.
  ImmediateOrCancel,
  /// Fill the entire quantity now, or cancel the whole order with no fills.
  FillOrKill,
};

/// @brief Request to submit a limit order.
///
/// Matches only at @c price or better: at or below @c price for a bid, at or
/// above it for an ask. What happens to unfilled quantity depends on @c tif.
struct NewLimit {
  Side side;
  Price price;  ///< Worst acceptable price.
  Qty qty;
  Tif tif;

  friend bool operator==(const NewLimit&, const NewLimit&) = default;
};

/// @brief Request to submit a market order.
///
/// Matches at any price, best price first, until filled or the opposite side
/// runs out. Never rests on the book; what happens to unfilled quantity depends
/// on @c tif.
struct NewMarket {
  Side side;
  Qty qty;
  MarketTif tif;

  friend bool operator==(const NewMarket&, const NewMarket&) = default;
};

/// @brief Request to cancel the resting order with @c id.
struct Cancel {
  OrderId id;

  friend bool operator==(const Cancel&, const Cancel&) = default;
};

/// @brief Request to modify the resting order with @c id.
///
/// Any change in price or an increase in quantity will lose time priority.
/// A decrease in quantity will keep time priority.
struct Modify {
  OrderId id;
  Price new_price;
  Qty new_qty;

  friend bool operator==(const Modify&, const Modify&) = default;
};

/// @brief Any request the engine accepts.
using Request = std::variant<NewLimit, NewMarket, Cancel, Modify>;

/// @brief Order waiting on the book to be matched.
struct RestingOrder {
  OrderId id;
  Side side;
  Price price;
  Qty qty;  ///< Remaining unfilled quantity, which can be less than the
            ///< original order's.

  friend bool operator==(const RestingOrder&, const RestingOrder&) = default;
};

/// @brief One price level of one side of the book, as in L2 market data.
struct Level {
  Price price;
  Qty qty;  ///< Total remaining qty of the orders resting at @c price.

  friend bool operator==(const Level&, const Level&) = default;
};

struct Accepted {
  OrderId id;  // assigned by the book
  Request request;

  friend bool operator==(const Accepted&, const Accepted&) = default;
};

struct Filled {
  OrderId id;
  Side side;
  Price price;
  Qty qty;

  friend bool operator==(const Filled&, const Filled&) = default;
};

struct Fulfilled {
  OrderId id;

  friend bool operator==(const Fulfilled&, const Fulfilled&) = default;
};

struct Canceled {
  OrderId id;

  friend bool operator==(const Canceled&, const Canceled&) = default;
};

struct Modified {
  OrderId id;
  Price old_price, new_price;
  Qty old_qty, new_qty;

  friend bool operator==(const Modified&, const Modified&) = default;
};

struct Rejected {
  enum class Reason {
    InvalidQty,
    InvalidPrice,
    OrderIdNotFound,
    ModifyNoChanges,
    PostOnlyFills,
    /// A smart post-only order would trade, and one tick inside the best
    /// opposite price is not a valid price (0 or less, or past the maximum).
    CannotReprice,
  };
  Request request;
  Reason reason;

  friend bool operator==(const Rejected&, const Rejected&) = default;
};

using Event =
    std::variant<Accepted, Filled, Fulfilled, Canceled, Modified, Rejected>;

/// @brief Helper utility to match variants
template <class... Ts>
struct VisitHelper : Ts... {
  using Ts::operator()...;
};
template <class... Ts>
VisitHelper(Ts...) -> VisitHelper<Ts...>;

}  // namespace tpz

template <typename Tag>
struct std::hash<tpz::StrongInt<Tag>> {
  std::size_t operator()(tpz::StrongInt<Tag> v) const noexcept {
    return std::hash<typename tpz::StrongInt<Tag>::Rep>{}(v.val());
  }
};

template <typename Tag>
struct std::numeric_limits<tpz::StrongInt<Tag>>
    : std::numeric_limits<typename tpz::StrongInt<Tag>::Rep> {
  using T = tpz::StrongInt<Tag>;
  using R = std::numeric_limits<typename T::Rep>;
  static constexpr T min() noexcept { return T(R::min()); }
  static constexpr T max() noexcept { return T(R::max()); }
  static constexpr T lowest() noexcept { return T(R::lowest()); }
};
