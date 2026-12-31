# Design decisions

## `tpz::dsa::List`

### Forward-owning nodes (2026-10-28)

**Decision:** Each node owns the next one. `head_` and `next_` are `std::unique_ptr`; `tail_` and `prev_` are raw, non-owning pointers.

**Reasoning:** A doubly linked list has two links into each node, but only one of them can own it. Owning in the forward direction keeps memory management in the types: no manual `delete`, and moves come almost for free.

**Alternatives considered:**
- *All `unique_ptr`*: impossible, because every node would have two unique owners (the previous node's `next` and the next node's `prev`). In practice that means double frees, or not compiling at all.
- *All raw pointers*: works, but every insert, erase, move, and the destructor need hand-written `new`/`delete`, which makes leaks and double frees easy to introduce.

### Iterative destruction (2026-10-29)

**Decision:** `clear()` frees nodes one at a time in a loop. The destructor and move assignment both call it.

**Reasoning:** With forward ownership, letting `head_` go out of scope destroys the chain recursively: each node's `next_` destructor frees the next node. That is one stack frame per element, so a long list overflows the stack. The loop cuts each `next_` link before the node is freed, so stack depth stays constant.

**Alternatives considered:**
- *Recursive (default) destruction*: no code needed, but stack depth grows with the list length. `LongListDestroysWithoutStackOverflow` tests that we avoid this.

## Core Shared Types

### Shared types live in `tpz`, in `topaz/types.hpp` (2026-10-30)

**Decision:** `Price`, `Qty`, `OrderId`, `Side`, and the request types live directly in namespace `tpz`, in `include/topaz/types.hpp`.

**Reasoning:** These types are the vocabulary of the whole system, not engine internals. `tpz::net` needs them to encode and decode order entry and market data messages, and the GUI needs them to display and submit orders. Keeping them out of `tpz::eng` means neither has to depend on the engine just to name a price.

**Alternatives considered:**
- *`tpz::eng` in `topaz/engine/types.hpp`*: also workable, since `net` depending on `eng` is the allowed direction. Rejected because anything that needs a `Price` would then depend on the engine.
- *`defs.hpp` / `common.hpp`*: vague names like these tend to collect unrelated macros and helpers over time. Headers are named after what they contain, like `assert.hpp`.

*Update (2026-11-07):* the engine itself has since moved into `tpz` too (see "Namespaces" below). The header split described here still applies: `types.hpp` stays separate from the engine header (`order_book.hpp`), so `net` and the GUI still don't pull in the engine just to name a price.

### `StrongInt` has an `explicit` constructor (2026-10-30)

**Decision:** `StrongInt`'s constructor from `Rep` is `explicit`, so raw integers don't convert implicitly to `Price`, `Qty`, or `OrderId`.

**Reasoning:** The point of strong types is to make mix-ups fail to compile. With an implicit constructor, a `Price` still can't be passed as a `Qty`, but raw integers convert to any strong type, so `NewLimit{1, Side::Bid, 100, 10125}` with price and qty swapped would compile. With `explicit`, every value is labeled at the call site: `NewLimit{OrderId{1}, Side::Bid, Price{10125}, Qty{100}}`.

**Alternatives considered:**
- *Implicit constructor*: shorter tests and call sites, but swapped integer literals compile without complaint. Rejected because that's exactly the kind of bug these types exist to catch.

### Requests are a `std::variant`; the book stores `RestingOrder` (2026-10-30)

**Decision:** Incoming requests are `Request = std::variant<NewLimit, NewMarket, Cancel>`. The book stores a single concrete type, `RestingOrder`.

**Reasoning:** The set of request types is small and closed, which is what `std::variant` is for. `std::visit` doesn't compile if a case is unhandled, so adding a request type (e.g. modify) makes the compiler point out every place that needs updating. Alternatives are stored inline (size of the largest alternative plus a discriminant), so there's no per-request heap allocation or virtual dispatch. That should be fast, but it hasn't been measured yet.

Only limit orders ever rest, because a market order trades immediately and any unfilled remainder is cancelled. So the variant is only for input. If the book stored a variant, every read of a resting order would have to visit something that can only be one type.

**Alternatives considered:**
- *Inheritance* (`NewLimit`, `NewMarket` derive from a base `Request`): suits an open, extensible set of types. Here it would put every request behind a pointer, which means a heap allocation per request plus virtual dispatch, all for a set of types we know in advance.
- *One struct with an order-type enum* (like FIX's `OrdType`, with `price` ignored for market orders): simple and fixed-size, but it allows invalid states like a market order with a price, and nothing forces every type to be handled.
- *Variant for stored orders too* (`Order = std::variant<MarketOrder, LimitOrder>` in the book): rejected because market orders never rest; see above.

### Market orders use `MarketTif`, which has no GTC (2026-10-30)

**Decision:** `NewMarket::tif` is a separate `MarketTif` enum with only `ImmediateOrCancel` and `FillOrKill`. `NewLimit` keeps the full `Tif`.

**Reasoning:** A market order has no price, so its remainder can't rest on the book, and market + GTC is meaningless. Making the field's type unable to hold GTC removes that case entirely: the engine has nothing to check, assert, or reject, and matching code can't forget to handle it. It's the same reasoning as rejecting the single-struct request in favour of a variant.

The wire decoder still has to reject a GTC value in a market order message, but that's ordinary input validation it already does for any out-of-range field.

`MarketTif` and `Tif` share value names but not underlying values, so code that needs one TIF type converts with a `switch`, not a cast.

**Alternatives considered:**
- *Precondition + `TPZ_ASSERT`*: makes the engine's contract explicit, but `TPZ_ASSERT` becomes `[[assume]]` in Release, so a violation is undefined behaviour rather than a crash. Since requests will come from clients over `tpz::net`, this only works if every request source validates first, and nothing in the types enforces that.
- *Runtime reject in the engine*: safe and cheap (one predictable branch per market order), but it puts input validation into matching code and still leaves an invalid state representable.
- *Treat market + GTC as IOC*: silently changes what the client asked for. Rejected because it hides client bugs.

### Events live in `types.hpp` alongside requests (2026-11-07)

**Decision:** The event types (`Accepted`, `Filled`, `Fulfilled`, `Canceled`, `Rejected`, and `Event`) move from `include/topaz/event.hpp` into `include/topaz/types.hpp`, and `event.hpp` is removed.

**Reasoning:** Events are shared vocabulary for the same reason requests are. `tpz::net` will encode them as execution reports and market data, and the GUI will display them, and neither should have to include the engine to do that. Requests and events are the input and output of the same interface, so they belong in the same header. `Accepted` and `Rejected` already contain a `Request`, so `event.hpp` could never be used without `types.hpp` anyway.

`order_book.hpp` is still the only engine header, so `types.hpp` still doesn't pull in the book.

**Alternatives considered:**
- *Keep `event.hpp` separate*: smaller headers, and a file named after exactly what's in it. Rejected because the split was between two halves of one interface, not between unrelated things, and every user of events needed requests too.
- *Split `types.hpp` further* (e.g. `strong_int.hpp`, `request.hpp`, `event.hpp`): worth doing if `types.hpp` grows to the point of being hard to navigate. Not yet, at around 230 lines.

## `tpz::OrderBook`

### Matching is a private member of `OrderBook` (2026-10-31)

**Decision:** Matching is implemented as private helper(s) on `OrderBook`, called from `submit()`. There is no separate `Matcher` type.

**Reasoning:** Matching changes the book's own state: it walks the opposite side's price levels, reduces or removes resting orders, and emits events. A separate matcher would need references to `orders_`, `buy_orders_`, `sell_orders_`, and the output buffer, so it would just be the book's internals moved somewhere else, without any real decoupling. Keeping matching as a member keeps those invariants inside one class, and the containers stay private.

There is also no need to swap matching rules. The book implements price-time priority, and that's the only algorithm planned. Phase 2's differential tests compare against the whole naive book, not a different matcher, so they don't need a swappable matcher either.

Matching is tested through the public `submit()` API and the events it emits, which tests behaviour rather than internal structure.

**Alternatives considered:**
- *`Matcher` with static methods, taking references to the book's state*: the same coupling as a member function, but the book's containers have to be exposed or passed around, so encapsulation is weaker and nothing is gained.
- *Pure `Matcher` that returns the new book state and events instead of mutating in place*: easier to reason about in isolation, but it means copying the price-level maps and order map on every submit. That's heap allocation and O(book size) work on the hot path, which goes against the "Hot path first" principle.
- *`Matcher` interface injected into `OrderBook`*: modular, but it adds a virtual call to every submit for flexibility we don't need. If swappable rules are ever needed (e.g. pro-rata matching, or self-trade prevention modes), a template parameter (`OrderBook<MatchPolicy>`) would provide them with no virtual dispatch. That can be added later without changing the public API.

### Events go into a caller-owned buffer (2026-11-01)

**Decision:** `OrderBook` writes its events into a buffer the caller provides: `void submit(Request request, std::vector<Event>& out)`. The book keeps no event state of its own, it isn't templated on an event sink, and its implementation lives in `src/order_book.cpp`.

**Reasoning:** The engine stays plain data in, data out. Tests submit a request and compare `out` against the expected events with `EXPECT_EQ`, which is also what Phase 2's golden and differential tests need. Determinism is easy to see, because the output is just a sequence of values.

Because the caller owns the buffer, the caller decides how long it lives. It can clear and reuse one vector across calls, and once the vector's capacity has grown it stops allocating. The book has no buffer that grows when nobody drains it, and it never keeps events nobody asked for.

If events are ever produced outside a request (e.g. session-end expiry of day orders, or a book-level halt), the operation that produces them takes an `out` parameter too, e.g. `expire_day_orders(out)`. Every event still has an obvious cause: the call that produced it.

**Alternatives considered:**
- *Internal buffer drained with `pop_events()`*: also non-templated with no virtual dispatch, but the book owns a buffer that grows without limit unless someone drains it. `std::exchange(events_, {})` also throws away the buffer's capacity on every pop, so the book keeps allocating.
- *Template sink constrained by a concept* (`OrderBook<EventSink Sink>` calling `sink_.on(event)`): nothing is buffered, and the sink's code can be inlined straight into the matching loop. Rejected for now because the whole implementation has to live in the header, and the sink type becomes part of the book's type, so `OrderBook<GuiSink>` and `OrderBook<TestSink>` are different types. Its advantage is performance, which waits until Phase 5. It's the first thing to benchmark against there if writing to the buffer shows up in profiles.
- *Virtual `EventSink` interface*: keeps the implementation in a `.cpp` and consumer types out of the book's type, but adds an indirect, non-inlinable call to every event. That goes against the "avoid virtual dispatch on the hot path" principle and gives nothing the buffer doesn't.
- *`submit()` returns a `std::vector<Event>`*: the same model, but every call allocates a fresh vector, and there's no way to reuse one.

### The book assigns order ids; `Accepted` carries them (2026-11-01)

**Decision:** `NewLimit` and `NewMarket` have no id. Each `OrderBook` assigns ids to the new orders it accepts, counting up from 1 in submission order, and reports the id in `Accepted{id, request}`. Rejected orders don't use an id. Cancels refer to the book's id, and a successful cancel emits only `Cancelled{id}`, not `Accepted`.

**Reasoning:** With client-chosen ids, two orders could share an id, and the book would need a rule for it. Assigning ids in the book makes a duplicate impossible, the same way `MarketTif` makes market + GTC impossible. Real exchanges work the same way: the exchange assigns the order id, and the client's own id (FIX's ClOrdID) is mapped to it per session, which here is the job of `tpz::net`.

Ids come from a per-book counter, so the same input sequence always produces the same ids, and tests can predict them. Starting at 1 keeps a default-constructed `OrderId{}` (0) from naming a real order.

The id goes in `Accepted` rather than a separate event. Every new order gets both an acceptance and an id at the same moment, so two events would describe one fact, and consumers would have to pair them up. Cancels no longer emit `Accepted`, because `Cancelled` already confirms them and `Accepted`'s id would mean something different for a cancel.

**Alternatives considered:**
- *Duplicate ids are a precondition violation* (`TPZ_ASSERT`): `TPZ_ASSERT` becomes `[[assume]]` in Release, so a duplicate from a client would be undefined behaviour. Unlike a GTC flag on a market order, a gateway can't check uniqueness without keeping its own set of every id in use.
- *Reject duplicates with a new `Rejected::Reason`*: checking `orders_` only catches ids that are still resting. Catching an id reused after its order filled or was cancelled would mean remembering every id forever.
- *Separate `IdAssigned` event*: see above. It would always come paired with `Accepted`, and a stream with one but not the other would be possible.
- *`submit()` returns the id*: only the direct caller would see it. Event consumers (the GUI, market data, Phase 2's recorded event logs) need the id to make sense of later `Filled` and `Cancelled` events, so it has to be in the event stream.
- *A counter shared by every book* (a `static` member): ids would depend on how many orders other books in the process had seen, which breaks determinism and makes tests depend on the order they run in.

### One shared sweep; time in force is handled around it (2026-11-03)

**Decision:** Every new order runs through the same few private helpers, defined in `src/match.cpp`:

- `dispatch(NewLimit)` / `dispatch(NewMarket)` validate the order, assign an id, and pick what happens based on time in force.
- `sweep(id, side, limit, qty, out)` walks the opposite side best price first, FIFO within each level, and returns the unfilled quantity.
- `can_fulfill(side, limit, qty)` checks, without changing the book, whether the opposite side has enough quantity at `limit` or better.
- `rest(id, side, price, rem)` adds a remainder to the book.

Time in force only decides what happens before and after the sweep:

| TIF | Before `sweep` | After `sweep` |
|---|---|---|
| GTC | none | `rest` the remainder |
| IOC | none | `Cancelled` if there's a remainder |
| FOK | `can_fulfill`; `Cancelled` with no fills if it fails | none (the order always fills completely) |

A market order is a limit order whose limit never stops the sweep: the highest possible `Price` for a buy, the lowest for a sell. The two sides share code through runtime `switch`es on `Side` inside the helpers, plus a `crosses()` helper so the comparison direction is written in one place.

Each helper has a fixed set of events it may emit: `dispatch` emits `Accepted`, `Rejected`, and the TIF `Cancelled`; `sweep` emits `Filled` and `Fulfilled`; `can_fulfill` and `rest` emit nothing. `submit`, `cancel`, and `gen_id` stay in `order_book.cpp`.

**Reasoning:** An order's behaviour depends on three choices: side, limit vs. market, and TIF. Each one changes a different part of the algorithm. Side picks which book is walked and which way prices compare. Limit vs. market changes only when the walk stops. TIF changes only what happens before and after the walk. The fill loop itself is the same for every combination, so it's written once. A matching rule (the trade happens at the resting order's price, empty levels are removed, FIFO within a level) then lives in one place and gets tested once.

New TIFs or order types in Phase 3 (post-only, modify) become another step around `sweep`, not another set of copies of the fill loop.

FOK checks first so that a failed FOK leaves the book exactly as it was. The alternative is to sweep and then undo the fills.

Expected cost: one `switch` on TIF per order, plus `switch`es on `Side`. Those cost one well-predicted branch per order or per price level, not per fill. This hasn't been measured. Phase 4's baseline benchmarks will show whether it matters.

**Alternatives considered:**
- *One function per combination* (`match_limit_sell_gtc`, `match_market_buy_fok`, ... — 10 in total): every function is self-contained and has no branches on side or TIF. But the fill loop would be copied 10 times, so a matching fix has to be made in 10 places. The number of copies would also grow as Phase 3 adds order types.
- *Template the helpers on `Side`* (or on the book's map type): removes the runtime `switch` on side, and the two sides still share source. Not done for now because the `switch` is simpler and its cost hasn't been measured. Worth trying in Phase 5 if profiles show the side branch.
- *A separate sweep for market orders* (no limit, or `std::optional<Price>`): makes "no limit" explicit rather than a sentinel value. But it's either a second copy of the loop or an extra check on every level, for a case the sentinel already handles.
- *FOK by sweeping and then rolling back*: avoids walking the book twice when the order fills. But undoing fills means restoring resting quantities and price levels, and taking back events already emitted, which is more complex and error-prone than a read-only check first.

### Limit orders with a price of 0 or less are rejected (2026-12-24)

**Decision:** `dispatch(NewLimit)` rejects a limit order whose price is 0 or less with a new reason, `Rejected::Reason::InvalidPrice`. The quantity is checked first, so an order with both a bad quantity and a bad price is rejected as `InvalidQty`. Market orders have no price, so they're unaffected.

**Reasoning:** Prices are signed 64-bit ticks, so 0 and negative prices could be represented, but nothing in Topaz is meant to trade at them. Before this check, such an order was accepted and could rest or match. Rejecting it at the door keeps those prices out of the book, so code and tests can assume every resting price is positive. For example, the invariant checker uses `Price(-1)` as a "no previous level" marker. It gets its own reason rather than reusing `InvalidQty`, so a client can tell which field was wrong.

Checking quantity first is arbitrary but fixed, so the output stays deterministic. `invalid_qty_is_reported_before_invalid_price.txt` pins it down.

**Alternatives considered:**
- *Allow prices of 0 or less*: some real markets do trade at zero or negative prices (oil futures in April 2020, electricity, spread contracts). Topaz doesn't model any of them. If it ever does, the minimum price should become a per-instrument setting rather than a fixed rule.
- *Reuse `InvalidQty`, or a single generic `InvalidOrder` reason*: one fewer enum value, but the rejection would no longer say what was wrong.
- *A precondition (`TPZ_ASSERT`)*: in Release builds a failed `TPZ_ASSERT` is undefined behaviour, and prices will come from clients over `tpz::net`. Same reasoning as for market + GTC above.

### Post-only is two `Tif` values, not a separate field (2026-12-29)

**Decision:** Post-only is expressed as two more `Tif` values: `Tif::PostOnly` (reject if it would trade) and `Tif::SmartPostOnly` (reprice so it rests). `NewLimit` has no separate post-only field, and there is no "post-only but not GTC" rejection reason.

**Reasoning:** Strictly speaking, post-only isn't a time in force. TIF answers how long the unfilled part may live, and post-only answers whether the order may trade on arrival. FIX treats it as an execution instruction (ExecInst = 6, "participate don't initiate"), not a TimeInForce value. But post-only orders are meant to rest, so they only make sense with GTC behaviour. With a separate field, the two choices form 9 combinations, of which only 5 are valid (GTC/IOC/FOK, GTC + post-only, GTC + smart post-only). The other 4 would need a runtime rejection. Putting post-only into `Tif` makes those 4 impossible to write, which is the same rule that gave market orders their own `MarketTif` with no GTC ("Market orders use `MarketTif`", above). It also fits how `dispatch` works: post-only is a check before the order is accepted, like FOK's `can_fulfill`, so it belongs among the TIF cases around `sweep`. Some venues do the same (Binance futures' `GTX`, "good till crossing"; Hyperliquid's `Alo`, "add liquidity only").

**Revisit if:** DAY or GTD time in force is added. Post-only DAY is a common real order, so post-only would then be valid with more than one TIF, and folding it into `Tif` would multiply values (`PostOnlyDay`, `SmartPostOnlyGtd`, ...). At that point a separate field grows by adding instead of multiplying, and should come back.

**Alternatives considered:**
- *A separate `PostOnly` field on `NewLimit`* (`Off` / `Reject` / `Reprice`), with non-GTC combinations rejected as `Rejected::Reason::InvalidTif`: the first implementation did this. It describes the concept more accurately and matches FIX, but needs a runtime check and a rejection reason for combinations that can never be valid.
- *A separate field that silently overrides the TIF to GTC*: hides the client's mistake and rests an order the client said shouldn't rest.
- *A separate `NewPostOnly` request*: the same fields as `NewLimit`, plus another `std::visit` case everywhere.

### Accepted post-only orders run as plain GTC limits (2026-12-29)

**Decision:** `dispatch(NewLimit)` first checks, without changing the book, whether the order would trade (`any_fill`: does the best opposite price cross the limit?).
- `Tif::PostOnly`: if it would trade, reject it with `Rejected::Reason::PostOnlyFills`.
- `Tif::SmartPostOnly`: if it would trade, move its price one tick inside the best opposite price (best ask − 1 for a bid, best bid + 1 for an ask).

In every other case, the order is dispatched again as a plain GTC limit at its final price. It then goes through the normal `Accepted` and rest path. `Accepted` carries that plain limit, at the repriced price for a smart post-only, not the original request. An id is assigned only on that second dispatch, so a rejected post-only order doesn't use one.

**Reasoning:** Once an order passes the post-only check, it can't trade, so it behaves exactly like a GTC limit at its final price. Running it through the same path means there's no second copy of the accept and rest code. `Accepted` describes the order as it now rests on the book. For a smart post-only, that's what the client needs to know: the price it actually got. Assigning the id only when the order is accepted keeps the existing rule that ids count accepted orders only ("The book assigns order ids", above). Checking before changing the book is the same approach as FOK's `can_fulfill`.

Expected cost: one read of the best opposite level per post-only order, plus one extra call to `dispatch`. Other limit orders pay nothing extra, since post-only is just two more cases in the existing TIF `switch`. Not measured. Phase 4's baseline will include it.

**Alternatives considered:**
- *`Accepted` echoes the original request* (still tagged `PO`/`SPO`, at the requested price): a smart post-only's `Accepted` would then show a price the order isn't resting at.
- *Emit `Modified` after `Accepted` for a repriced smart post-only*: the first version's comment described this. The order never rested at the requested price, so a "modified" event would describe a change that never happened.
- *Reprice to join the best price on its own side*: also rests without trading, but can land much further from the market than "one tick inside the best opposite price", which is the conventional smart post-only behaviour.

### A smart post-only that can't be repriced is rejected (2026-12-30)

**Decision:** If a smart post-only order would trade and one tick inside the best opposite price is not a valid price, it is rejected with a new reason, `Rejected::Reason::CannotReprice`. That happens for a bid when the best ask is 1 (the new price would be 0), and for an ask when the best bid is the maximum `Price` (the new price would overflow). The `Rejected` carries the original request, and no id is used.

**Reasoning:** Before this, a bid repriced to 0 went through the GTC re-dispatch and was rejected as `InvalidPrice`, carrying the internally built GTC request rather than what the client sent. An ask at the maximum price was signed overflow, which is undefined behaviour. A separate reason tells the client the order itself was valid but the book left no room to reprice it, and echoing the original request matches the plain post-only rejection.

**Alternatives considered:**
- *Reuse `InvalidPrice`*: the client's price was valid, so the reason would point at the wrong thing.
- *Reuse `PostOnlyFills`* (fall back to plain post-only behaviour): accurate about why it couldn't rest, but hides that a reprice was attempted.

### Modify priority rules (2026-12-29)

**Decision:** `Modify{id, new_price, new_qty}` changes a resting order in place and keeps its id. It emits `Modified{id, old_price, new_price, old_qty, new_qty}`, and never `Accepted`.
- A price change, or a quantity increase, **loses time priority**: the order leaves its level and joins the back of the level at the new price. Changing the price and then changing it back also puts the order at the back.
- A quantity decrease at the same price **keeps time priority**: the quantity is updated where the order already sits.
- The same price and quantity is rejected with `Rejected::Reason::ModifyNoChanges`. An unknown or already-gone id is rejected with `OrderIdNotFound`.
- "Old quantity" means the remaining quantity, so on a partially filled order an increase or decrease is measured from what's left.

**Reasoning:** These are the common exchange rules. Raising the quantity at the same place in the queue would let a trader claim more of the liquidity at that price ahead of everyone who arrived later. That's the same unfairness as cutting in line, so it costs the order its place. Lowering the quantity only gives up part of the order's claim, which harms nobody behind it, and makers shouldn't be penalised for reducing risk. A new price is a new queue, so the order goes to the back. Moving away and back again would otherwise be a way to jump the queue. Rejecting a modify that changes nothing tells the client nothing happened, instead of emitting a `Modified` event that describes no change.

**Alternatives considered:**
- *Every modify loses priority* (pure cancel/replace): simpler, but penalises traders for reducing size.
- *Cancel/replace with a new id*: matches some venues, but clients must track a new id, and the `Modified` event can't link the old and new orders without another field.
- *A no-change modify succeeds as a no-op*: the event stream would contain `Modified` events where old and new are the same.

### A modify that crosses trades immediately; invalid values are rejected (2026-12-29)

**Decision:** After a successful modify, the order sweeps the opposite side using its existing id, exactly like an incoming GTC limit order. `MODIFIED` comes first, followed by the `Filled`/`Fulfilled` events. Any remainder rests at the new price. An order that fills completely is removed from the book.

A new price of 0 or less is rejected as `InvalidPrice`, and a new quantity of 0 or less as `InvalidQty`. Both checks run before the id lookup, with the price checked first.

**Reasoning:** The book must never be crossed. The invariant checker requires best bid < best ask, and a crossed resting order would trade as soon as anything touched it anyway. Trading right away, at the resting orders' prices, is what an incoming order at the new price would do, so the existing `sweep` handles it with no new matching code. Invalid values are rejected for the same reasons as on `NewLimit` (see "Limit orders with a price of 0 or less are rejected"). Validating before the lookup means a malformed modify is reported as malformed whether or not the id exists.

The order of checks here (price before quantity) is the reverse of `NewLimit` (quantity before price). No scenario fixes which one wins when a modify has both a bad price and a bad quantity. If that order matters, it should get a scenario like `invalid_qty_is_reported_before_invalid_price.txt`.

Expected cost: every successful modify calls `sweep`. That returns after checking a single level when the new price doesn't cross. Not measured.

**Alternatives considered:**
- *Reject a modify that would cross* (post-only style): the book stays uncrossed, but a client who wants to trade has to cancel and resubmit, which loses the id.
- *Leave the crossed order resting*: breaks the book invariants.

## Namespaces

### The core engine lives directly in `tpz` and `include/topaz/`; `dsa` and `net` are sub-namespaces and subdirectories (2026-11-07)

**Decision:** Everything that was in `tpz::eng` (`OrderBook`, the event types) moves into `tpz`. `tpz::dsa` and `tpz::net` stay as sub-namespaces. Directory structure follows: engine headers move from `include/topaz/engine/` to `include/topaz/`, with sources and tests moving up from `src/engine/` and `tests/engine/` the same way. Side modules keep their subdirectories (`include/topaz/dsa/`).

**Reasoning:** The engine is what the library is for, and `dsa` and `net` are supporting modules around it. Giving all three their own sub-namespace treated them as equals, which doesn't match how they relate. The old split was also uneven: requests (`NewLimit`, `Cancel`, ...) were in `tpz` but the events they produce (`Accepted`, `Filled`, ...) were in `tpz::eng`, even though requests and events are the input and output of the same interface. With everything in `tpz`, users write `tpz::OrderBook` and `tpz::Event` next to `tpz::NewLimit`.

Files move to match because the include path then tells you the namespace, and the other way round: `<topaz/order_book.hpp>` declares `tpz::OrderBook`, `<topaz/dsa/list.hpp>` declares `tpz::dsa::List`. The old `engine/` directory vs `eng` namespace was the only place they didn't match.

Dependencies between modules come from which headers a file includes, not from namespaces. `types.hpp` stays a separate header from `order_book.hpp`, so the reason for keeping shared types out of the engine (`net` shouldn't have to depend on the engine) still holds.

**Alternatives considered:**
- *Keep `tpz::eng`*: every module gets its own namespace, so the layout is uniform. Rejected because it puts the engine on the same level as its helpers, and it splits requests and events across two namespaces.
- *Move the shared types into `tpz::eng` too*: also consistent, but then the core API is still one level down, and `net` code would name engine-namespace types everywhere.
- *Keep engine files in `engine/` directories*: keeps the engine's files grouped together. Rejected because then the directory structure no longer tells you the namespace. If the top level gets crowded later, that's a hint the engine should be split into real sub-namespaces, not just subdirectories.

## Tests

### Test helpers live in `tpz::test`, with internals in `<file>_detail` (2026-12-24)

**Decision:** Every helper in `tests/common/` that tests call directly lives in `tpz::test`, with no namespace per file: `bid`, `parse_request`, `repr`, `run_scenario`, `check_invariants`. Each header's internals go in a namespace named after the file, nested in `tpz::test`: `parse_detail`, `repr_detail`, `scenarios_detail`, `invariants_detail`, `order_flow_gen_detail`. Test `.cpp` files start with `using namespace tpz;` and `using namespace tpz::test;`. The GoogleTest printers in `print.hpp` are the exception and stay in `tpz`.

**Reasoning:** The helpers were previously split between global functions, anonymous namespaces, and `*_detail` namespaces, with no consistent rule. Each header also started with global `using tpz::...;` declarations, which leaked into every file that included it. Inside `tpz::test`, `tpz` names are visible without those declarations, and short helper names (`bid`, `submit`) aren't global anymore.

A single flat `tpz::test` fits how tests use the helpers: a test calls `bid(...)`, `repr(...)` and `parse_request(...)` side by side, so a namespace per file would only add qualifiers. Detail namespaces are per file so that internals of different headers can't collide. They're flat names (as in Abseil's `container_internal`) rather than `tpz::test::detail::parse`. In the nested form, an unqualified `parse::` inside `detail` would find `detail::parse` first and hide a public `tpz::test::parse`, if one were ever added.

`print.hpp` has to stay in `tpz`: GoogleTest finds `operator<<` and `PrintTo` by argument-dependent lookup, which only searches the namespaces of the types being printed.

The namespace doesn't follow the directory-mirrors-namespace rule (`tests/common/` isn't `tpz/test/`). That rule is for the library's public headers, and the test tree isn't part of the library.

**Alternatives considered:**
- *Global helpers*: the previous state. Works in a single test binary, but helper names and `using` declarations go into every file that includes the headers.
- *A namespace per file* (`tpz::test::builders::bid`): see above.
- *`tpz::testing`*: inside `tpz`, an unqualified `testing::` would find it instead of GoogleTest's `::testing`.
- *Anonymous namespaces for internals*: internals can't be named from another header, but `scenarios.hpp` needs to use the parser's internals (`Tokens`, `parse_book_side`).

### The invariant checker reads `OrderBook` internals through a friended accessor (2026-12-24)

**Decision:** `OrderBook` declares one friend, `tpz::test::OrderBookAccess`. `order_book.hpp` forward-declares it, and it's defined in `tests/common/invariants.hpp`. The accessor only has static functions that return const references to the book's private members. The individual invariant checks are free functions in `tpz::test::invariants_detail` that read the book through the accessor. A single public function in `tpz::test` runs all of them.

**Reasoning:** Some invariants can't be checked from outside the book. "Every order id in a level is in the id map, and every order in the map is in exactly one level" depends on cross-references between private containers. It's also the bug most likely to appear in Phase 5, when an order is removed from one structure but not the other. An empty level only shows up through `levels()` as a level with qty 0, which can't be told apart from a level whose total was computed wrong. Checking these needs the internals.

With an accessor, only one small struct touches private members. The library header gets one forward declaration and one `friend` line, and neither changes as checks are added or renamed. The checks stay free functions, which matches how the rest of `tests/common/` is laid out (a public entry point, with its pieces in a `<file>_detail` namespace).

Users of the library don't get access to the internals: `OrderBookAccess` is only defined in the test tree, and nothing in the library uses it. This isn't enforced, though. Anyone could define a struct with that name and read the internals. C++ access control guards against accidental use, not deliberate workarounds, and defining a struct in `tpz::test` is clearly outside the supported API.

**Trade-off:** the accessor is tied to `OrderBook`'s members. An optimized Phase 5 book with different members needs its own `friend` line and its own accessor, or a template accessor specialized per book type. Checks that only need the public API (`orders()`, `levels()`) will work for any book. The internal ones have to be written for each implementation.

**Alternatives considered:**
- *Public API only*: works for any book type with `orders()` and `levels()`, which suits Phase 5's differential tests. Rejected because it can't check the cross-references between the level lists and the id map, the invariant most worth checking.
- *A member `OrderBook::check_invariants()`*: sees everything without a `friend`, but puts test-only code in the shipped library, and every new book implementation has to write its own.
- *Friend each check function*: each check needs its own `friend` line, and a qualified friend function must already be declared, so `order_book.hpp` would also need forward declarations of every check. Adding or renaming a check would mean editing the library header.
- *Friend a class that contains the checks*: one `friend` line, but the checks have to become static members of that class rather than free functions in `invariants_detail`.

### The order-flow generator uses its own splitmix64 and no `<random>` distributions (2026-12-25)

**Decision:** The random order-flow generator uses a self-written splitmix64 as its PRNG. Every mapping from raw 64-bit output to a value (prices, quantities, request types, cancel targets) is written in the generator's own code. Nothing uses the `<random>` distributions.

Prices follow a binomial distribution with p = 0.5, computed by counting the set bits in n random bits. Each bit is a fair coin flip, so the count is exactly Binomial(n, 0.5). Prices are the configured mid plus that count minus n/2, so they fall in [mid − n/2, mid + n/2], are most likely near the mid, and have a standard deviation of √n / 2. n is a generator config option.

**Reasoning:** The golden snapshot test (Phase 2) compares output recorded once against output generated on every run, and the project has to build on GCC, Clang, and MSVC. So the same seed must produce the same request stream on all three. The standard specifies the generator engines' output exactly, but not the algorithms the distributions use. libstdc++, libc++, and the MSVC STL implement them differently, so a distribution would give different values per compiler even with an identical engine. Writing the mapping ourselves means the whole stream is defined by our code alone.

splitmix64 is small and fast: one 64-bit word of state and a few shifts, multiplies, and xors per output. Any 64-bit value is a valid seed. Its period is 2^64, and its output passes standard statistical test suites (e.g. TestU01's BigCrush), which is far more than test data needs.

The binomial shape suits prices. Values are whole numbers in a fixed range, so no rounding or clamping is needed, and they cluster around the mid, so new orders often cross the spread and levels are created and emptied often. The bit-count method gives the exact distribution, needs only integer operations, and is identical on every compiler.

**Alternatives considered:**
- *`std::binomial_distribution` on top of splitmix64*: same shape, but its output differs per standard library, so golden files would only be valid on the compiler that recorded them.
- *`std::mt19937_64`*: its output is also identical on every compiler, but it has about 2.5 KB of state and is slower to seed and step than splitmix64, with no benefit for test data. The distribution problem is the same either way.
- *Uniform prices over a range*: simplest, but every price is equally likely, so a wide range rarely crosses and a narrow one leaves little depth to the book.
- *A self-written normal distribution* (e.g. Box–Muller): also centre-weighted, but it uses floating point and `log`/`cos`, whose results can differ in the last bits between math libraries. It also needs rounding and clamping to produce whole prices in a fixed range.
- *Sum of two uniform draws* (triangular distribution): integer-only and portable too, but less concentrated near the mid than a binomial over the same range.

### Test helpers throw `std::invalid_argument` for invalid parameters (2026-12-25)

**Decision:** When a test helper is given invalid parameters, for example `BinomialHalf(70)` or a `UniformInt` with an empty range, it throws `std::invalid_argument`, and constructors check their arguments before the object is used. The parser already reported bad input the same way.

**Reasoning:** A violated precondition here is a bug in the test setup, and the test has to stop before using the bad values, which would often be undefined behaviour (e.g. shifting by a negative amount). A thrown exception does that in every build type. GoogleTest catches it, reports the message, and fails only that test. A constructor that throws also means an object with invalid parameters never exists.

The engine's "no exceptions" rule is about the hot path. It doesn't cover test setup code.

**Alternatives considered:**
- *`EXPECT_*`*: records the failure but carries on, so the bad object is still used.
- *`ASSERT_*`*: doesn't compile in a constructor, because it expands to `return` with a `void` expression. Even where it compiles, it only returns from the current function, so the caller still continues.
- *`assert`*: compiled out under `NDEBUG`, which is how tests are normally built (Release).
- *`TPZ_ASSERT`*: in Release it becomes `std::unreachable()`, so the compiler may assume the condition can't be false. That makes a violation undefined behaviour instead of a reported failure.

### Generator distributions use exactly one generator output per sample (2026-12-25)

**Decision:** The order-flow generator's distributions (`BinomialHalf` and `UniformInt`, now in `tests/common/random.hpp`) each call the generator exactly once per sample, whatever their parameters, and use only integer arithmetic.

- `BinomialHalf(n)` returns the number of set bits in the **high** n bits of one output (`std::popcount`). It requires n ≤ 64, so one output is always enough. It returns a count in [0, n], and converting that to a price is the caller's job.
- `UniformInt(lo, hi)` returns a value in the **half-open** range [lo, hi), and `max()` reports `hi - 1`. Bounds are signed (`i64`). The width and offset are computed in `u64` and converted back at the end, which is defined for any lo < hi since C++20 (two's complement, and conversions to signed wrap modulo 2^64). It reduces with `%`.

*Addendum (2026-12-27):* the order of draws within a request is fixed as well. Each request first draws its type, then its fields in this order: side, price, qty, TIF for a limit, side, qty, TIF for a market order, and the id for a cancel. Each field is drawn in its own statement before the request is constructed, never inside the constructor's argument list. In a function call the evaluation order of arguments is unspecified, and GCC, Clang and MSVC differ, so the same seed could assign the same outputs to different fields on different compilers. Parenthesized aggregate init is probably initialized in order like braces, but that holds only while `NewLimit` and `NewMarket` stay aggregates, and adding a constructor would change it silently. Like the choice of bits in `BinomialHalf`, the draw order is part of the stream's contract: changing it changes the golden files.

**Reasoning:** All draws (prices, quantities, request types, cancel targets) come from one shared generator stream. If a distribution used a variable number of outputs, changing one parameter would shift every later draw and change the whole recorded stream. With fixed use, changing the price spread changes prices and nothing else. Which bits `BinomialHalf` uses is part of the contract because it changes the values, and therefore the golden files. The high bits are the usual convention.

`UniformInt` excludes `hi` so the width always fits in a `u64`. With an inclusive upper bound, the range from the smallest to the largest value would have a width of 2^64, and the width would wrap to 0, making `%` divide by zero. Doing the arithmetic in `u64` avoids signed overflow, which `hi - lo` in `i64` would hit for bounds far apart.

Reducing with `%` slightly favours the lowest values whenever 2^64 isn't a multiple of the width. For the widths used here the effect is negligible: for a width of 50, the lowest 16 values are more likely by a factor of about 1 + 2.7 × 10^-18. It only becomes noticeable for widths that are a sizeable fraction of 2^64.

**Alternatives considered:**
- *Rejection sampling* (discard and redraw outputs that would cause the bias; Lemire's method is the fast version): unbiased, but it sometimes uses more than one output per sample, which breaks the fixed-use rule.
- *Inclusive upper bound*: matches `std::uniform_int_distribution`, but needs a special case for the full range.
- *Unsigned bounds only*: simpler arithmetic, but every call site would have to convert to the signed `Rep` of `Qty`/`Price`/`OrderId`, and negative ranges (e.g. invalid quantities for rejection tests) couldn't be generated.
- *`BinomialHalf` for n > 64 using several outputs*: possible, but the number of outputs used would then depend on n. n ≤ 64 already gives a standard deviation of up to 4 ticks.

### Generated cancels target any id seen so far, not mostly live orders (2026-12-27)

**Decision:** For the request at index i (counting from 0), a generated cancel picks its id uniformly from [1, i + 1]. The generator doesn't track which ids were handed out or which orders are still resting.

**Reasoning:** The generator stays independent of any book. Its output is a plain `std::vector<Request>` determined by the seed and config alone, which is what the golden snapshot and the differential harness need: both feed the same list to one or more books. A generator that knew which orders are live would have to either guess which requests got accepted, or read the book's events as it goes, which would tie the stream to one implementation.

The range covers every id the book could have assigned by request i, since at most one id is assigned per request. So cancels hit live orders, filled or canceled orders, and ids that were never assigned, which covers the success path and both rejection paths. That's enough for the snapshot and differential tests, which need coverage rather than realistic flow.

**Trade-off:** fewer cancels hit live orders as a run goes on. Requests don't all take an id, and older orders are more likely to be gone, so late in a long run most cancels are rejected. Cancels of live orders, the most interesting case, become rare.

**Alternatives considered:**
- *Assume every generated limit order gets the next id, and draw mostly from those*: keeps the generator book-independent and raises the live-hit rate. Rejected for now as extra state for a benefit the current tests don't need. It's the first thing to try if cancel coverage turns out to be too thin.
- *Draw from ids the book reports as resting*: the most realistic, but the generator then needs a book, so the stream is no longer a fixed list that can be fed to two implementations or saved to a file.
- *Bias toward recent ids*: recent orders are more likely to be live, but it still guesses, and it adds a second distribution to keep stable across compilers.

### The reference book is a frozen copy in the test tree (2026-12-28)

**Decision:** The Phase 1 naive book is kept as `tpz::test::ReferenceBook` in `tests/common/reference_book.hpp`. It is a header-only copy of `OrderBook` (`src/order_book.cpp` and `src/match.cpp` merged into one class) with the same public interface and the same data structures. It is never optimized or refactored: its only job is to keep behaving exactly like the Phase 1 book.

**Reasoning:** Phase 5 rewrites `OrderBook` in place. Without a separate copy, the only record of the Phase 1 behavior would be the golden file, which covers one recorded stream. With a copy, the differential test can compare the optimized book against it on any number of fresh streams. Keeping it in the test tree keeps it out of the shipped library, and header-only matches the rest of `tests/common/`, which has no `src/` layer.

**Alternatives considered:**
- *Keep it in the library under another name*: the GUI and benchmarks could use it too (e.g. to benchmark naive vs optimized), but it would ship test-only code with the library. Easy to move later if Phase 4/5 benchmarks want it.
- *Rely on the golden file alone*: no second copy to maintain, but only the recorded stream is ever checked.

*Update (2026-12-29):* through Phase 3 the reference book was kept in step with `OrderBook` by copying each new behaviour (post-only, modify, their fixes, and moving post-only into `Tif`) into it. It is frozen from the start of Phase 5, when `OrderBook` starts being rewritten. Because each change was copied rather than written independently, the differential test only checks that the two books agree. Whether the behaviour is correct is checked by the scenarios and the golden file.

### Tests use concrete book types; only the snapshot and differential helpers are generic (2026-12-28)

**Decision:** There is no project-wide "any book" concept. Each test uses the book it is about: scenario and order-flow tests use `OrderBook`, the snapshot test uses `ReferenceBook`, and the differential test uses both. Only `create_snapshot` and `run_differential` are templates, constrained by a small `Book` concept (`tests/common/book_concept.hpp`) that requires `submit(Request, std::vector<Event>&)`, `orders()` returning `const std::unordered_map<OrderId, RestingOrder>&`, and `levels(Side)` returning `std::vector<Level>`.

**Reasoning:** With exactly two implementations, each test touches a fixed set of types, so making every helper generic adds templates for no use. The invariant checker in particular reads `OrderBook`'s private members through `OrderBookAccess`, so it has to be rewritten for the Phase 5 internals whether or not it takes a concept. `run_differential` does need to be generic, because checking the harness itself means calling it with types other than `ReferenceBook` and `OrderBook` (a book against itself, a book against a deliberately broken copy).

**Alternatives considered:**
- *A `BookLike` concept everywhere, with typed tests (`TYPED_TEST`)*: every scenario and invariant check would run against every implementation for free. Rejected as unnecessary with two books whose roles are fixed. Worth revisiting if a third implementation appears.

### The snapshot test pins the reference book; update mode is an environment variable (2026-12-28)

**Decision:** The snapshot test runs a fixed stream (seed 0, 10,000 requests) through `ReferenceBook` only. Normally it writes `tests/snapshots/test.txt` and compares it line by line against `tests/snapshots/golden.txt`. With `TPZ_UPDATE_SNAPSHOT=1` set, it overwrites `golden.txt` instead and reports the test as skipped, so a run in update mode can't be mistaken for a pass. The optimized book is not compared against the golden file.

**Reasoning:** Each test has one job. The snapshot pins the reference to the behavior the scenarios approved, catching changes in shared code (`Request`, `Event`, `repr`) and differences between compilers. The differential test then checks the optimized book against the reference. If the reference matches the golden file and the optimized book matches the reference, the optimized book matches too, so comparing it to the golden file directly adds no guarantee.

Update mode is read at run time with `std::getenv`, so the same build can check or update, and the setting ends with the shell command or session. The test target defines `_CRT_SECURE_NO_WARNINGS` because the Microsoft CRT marks `getenv` deprecated. That warning is about thread safety, which doesn't matter for a single read in a test, and the definition has no effect on other platforms.

The comparison stops at the first mismatching line, since one diverging request shifts every line after it. It strips a trailing `\r` so CRLF checkouts compare equal.

**Alternatives considered:**
- *Compare both books against the golden file*: redundant given the differential test, though cheap, and a failure points straight at a golden line.
- *A CMake option compiled in as a definition*: each toggle needs a reconfigure and rebuild, and the value persists in `CMakeCache.txt`, so update mode is easy to leave on.
- *A command-line flag to `tpz_tests`*: run-time like an environment variable, but needs a custom `main()` instead of `gtest_main`.

### Random tests run fixed seeds plus one random seed per run (2026-12-28)

**Decision:** The order-flow test runs seeds 0, 1 and 2 and the differential test runs seeds 3, 4 and 5, each plus one seed from `std::random_device` per run (two 32-bit draws combined into a `u64`). The snapshot test uses seed 0. The differential seeds are kept apart from the snapshot's, since the snapshot already covers the reference book on seed 0.

**Reasoning:** The fixed seeds make regressions reproducible and keep CI results stable. The random seed explores new input over time. A random-seed failure is only useful if the seed is reported, so it has to appear in the failure output.

**Alternatives considered:**
- *Fixed seeds only*: fully reproducible, but never tests new input.
- *Random seeds only*: a bug may surface on an unrelated commit and not reproduce on the next run.

### The `Book` concept's `orders()` return type is deferred to Phase 5 (2026-12-28)

**Decision:** For now, the `Book` concept in `tests/common/book_concept.hpp` requires `orders()` to return exactly `const std::unordered_map<OrderId, RestingOrder>&`, which is what `OrderBook` and `ReferenceBook` return today. This is a known limitation, to be revisited when the Phase 5 book's order storage is designed.

**Reasoning:** The Phase 5 book will likely store orders in a pool and an open-addressing map, not a `std::unordered_map`, so it probably won't satisfy the concept as written. But the right fix depends on what it actually returns, which isn't designed yet. Choosing a common form now would mean guessing.

**Options for when it comes up:**
- *Loosen the constraint* (e.g. `std::convertible_to`): only helps if the new return type converts to `std::unordered_map`, and that conversion would copy every resting order on each comparison.
- *Compare a normalized form*: each book's orders are converted to one common, deterministic form, such as a `std::vector<RestingOrder>` sorted by id, by a free function overloaded per book type. The concept then requires only that this conversion exists, and the harness compares the results. This decouples the harness from either book's storage.
- *Change `OrderBook::orders()` itself* to return a type-independent view or range: affects the public API, so it should be decided with the Phase 5 design rather than for the tests' sake.

### The order-flow generator includes modify and post-only at small weights (2026-12-29)

**Decision:** The default weights add `modify = 2`, `limit_po = 2` and `limit_spo = 1`. Those 5 points come out of `limit_gtc`, which drops from 65 to 60, so the total stays 100.
- A modify draws its id the same way a cancel does (any id seen so far), and its price and quantity the same way a limit order does. So some modifies hit dead ids, and some have quantity 0.
- Post-only orders are limit orders whose TIF comes out as `PostOnly` or `SmartPostOnly`, because `limit_po` and `limit_spo` are TIF weights alongside `limit_gtc`, `limit_ioc` and `limit_fok`.

Changing the generator changes the seed-0 stream, so the golden snapshot has to be regenerated after any change to the weights or to how values are drawn.

**Reasoning:** The new paths need to show up in the differential and snapshot streams, but at low rates. Otherwise they would crowd out the matching and resting that most bugs involve. Reusing the existing id, price and quantity draws keeps the generator simple and keeps its known coverage: success and rejection paths both happen.

**Alternatives considered:**
- *Modifies aimed at live orders*: same trade-off as for cancels ("Generated cancels target any id seen so far"). It would need the generator to track book state.
