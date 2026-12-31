#pragma once

#include <gtest/gtest.h>

#include <topaz/types.hpp>
#include <vector>

#include "book_concept.hpp"
#include "repr.hpp"

namespace tpz::test {

template <Book B1, Book B2>
inline void run_differential(B1 b1, B2 b2,
                             const std::vector<Request>& requests) {
  std::vector<Event> o1, o2;
  for (Request r : requests) {
    o1.clear();
    o2.clear();
    b1.submit(r, o1);
    b2.submit(r, o2);
    ASSERT_EQ(b1.orders(), b2.orders())
        << "on request (" << repr(r) << "): orders() mismatch";
    ASSERT_EQ(b1.levels(Side::Ask), b2.levels(Side::Ask))
        << "on request (" << repr(r) << "): levels(Ask) mismatch";
    ASSERT_EQ(b1.levels(Side::Bid), b2.levels(Side::Bid))
        << "on request (" << repr(r) << "): levels(Bid) mismatch";
    ASSERT_LE(o1.size(), o2.size())
        << "on request (" << repr(r)
        << "): book 1 emitted more events than book 2";
    ASSERT_LE(o2.size(), o1.size())
        << "on request (" << repr(r)
        << "): book 1 emitted less events than book 2";
    for (std::size_t i = 0; i < o1.size(); i++) {
      ASSERT_EQ(o1[i], o2[i])
          << "on request (" << repr(r) << "): book 1 emitted (" << repr(o1[i])
          << "), book 2 emitted (" << repr(o2[i]) << ")";
    }
  }
}

}  // namespace tpz::test
