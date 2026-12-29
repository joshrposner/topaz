#pragma once

#include <concepts>
#include <unordered_map>
#include <vector>
#include <topaz/types.hpp>

namespace tpz::test {

template<typename T>
concept Book = requires(T t, Request r, std::vector<Event>& o, Side s){
  t.submit(r, o);
  { t.orders() } -> std::same_as<const std::unordered_map<OrderId, RestingOrder>&>;
  { t.levels(s) } -> std::same_as<std::vector<Level>>;
};

} // namespace tpz::test
