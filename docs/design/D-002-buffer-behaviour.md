# D-002: Buffer behaviour

**Status:** decided. Five decisions made; no questions open.

## Context

`TimedBuffer` has a fixed capacity and keeps samples in non-decreasing stamp order. Its O(log N) queries rely on that order. It holds recent history for time queries, interpolation and synchronization.

`push` has two awkward cases to handle: a full buffer, and a sample older than the newest one already stored. Samples are stamped when they're measured (D-001.1), so a transport that reorders packets, such as a network or a bus, can deliver them late.

## Decisions

### D-002.1 Full buffer: overwrite the oldest sample

- **Why:** the buffer is recent history, so the newest N samples are the useful ones. `push` never fails because of capacity, and it stays O(1).
- **Rejected:** rejecting the new sample. That's queue behaviour, for data that must not be lost, and it isn't this component's job.

### D-002.2 Out-of-order sample: reject it

A sample with a stamp older than the newest one isn't stored, and `push` reports the rejection. Equal stamps are accepted and kept in insertion order.

- **Why:** `push` stays O(1), and the ordering invariant stays simple. Recorded datasets are already in order.
- **Rejected:** inserting in sorted position, which makes `push` O(N); and accepting samples within a lateness tolerance, which is O(N) when inserting and more to test. Either can be revisited if a real use case needs it.

### D-002.3 The behaviour is fixed in v0.1

Users can't configure it; the template is `TimedBuffer<T, N, Clock>`.

- **Why:** one behaviour to document and test, and a short signature.
- **Rejected:** compile-time policy types, and a runtime option.
- Policies can still be added later as template parameters with defaults, without breaking code that names `TimedBuffer<T, N, Clock>`.

### D-002.4 The element type must have nothing to clean up

`T` must be default-constructible, copy-constructible, copy-assignable and trivially destructible. A type that doesn't meet these is rejected at compile time.

- **Why:** `clear()` forgets samples without destroying them, so it's complete and constant-time only if destroying a sample would do nothing. The other three requirements are what the buffer's storage, queries and `push` already do with `T`. Plain numeric structs, fixed-size arrays and fixed-size Eigen vectors and quaternions all qualify. Types that own resources are excluded, which also keeps copies free of hidden allocation. The rule can be relaxed later without breaking users.
- **Rejected:** requiring trivially copyable types, which is stricter than the buffer needs and excludes types such as `std::pair` and fixed-size Eigen types that own nothing. Accepting owning types, which leaves resources held after `clear()` or makes it linear, and lets every query allocate through copies. Raw storage with manual construction and destruction, which is the most code and the easiest to get wrong.

### D-002.5 `push` reports only whether the sample was stored

Overwriting the oldest sample counts as success. The only failure `push` reports is the rejection of an out-of-order sample.

- **Why:** a full buffer overwrites on every push by design, so a separate status carries no signal and makes normal operation look like a failure to a caller checking for anything other than success. Callers who need to know whether a push will overwrite can compare the size with the capacity first. Since the result can now only signal a lost sample, ignoring it is a compiler warning.
- **Rejected:** keeping a separate overwrite status; and reporting overwrites another way, such as a counter on the buffer, which adds an API few callers would use.

## Consequences

- Queries only cover the most recent N samples. Users choose N for the time span they need to look back over.
- Late samples are lost. Callers see the rejection in `push`'s result, and must reorder upstream if their transport reorders.
- Shared and move-only handles, such as reference-counted camera frames, can't be stored directly. Users keep such data elsewhere and store an index to it. Supporting them is left for after v0.1.
- Every query copies the sample it returns, so large inline samples are costly to look up.

## Open

None.
