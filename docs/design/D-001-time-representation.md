# D-001: Time representation

**Status:** partly decided. Three decisions made; two questions open.

## Context

Every sample carries a timestamp, and every query compares timestamps. A raw integer stamp has no unit and no clock, so stamps in different units (microseconds and nanoseconds) or from different clocks compare without any error. This matters most for `Synchronizer`, which compares stamps across streams.

Constraints: header-only, no dynamic allocation, builds for `arm-none-eabi`, and the library never reads a clock itself. Results depend only on the stamps passed in.

## Decisions

### D-001.1 Stamps are `std::chrono` time points

Stamps are `Clock::time_point` values of a user-supplied clock type; durations are `std::chrono::duration` values.

- **Why:** units convert automatically, and comparing stamps from different clocks is a compile error. It has no runtime cost (a time point is stored as its count) and needs no allocation. It's standard, and it compiles for `arm-none-eabi`.
- **Rejected:** raw integer ticks with a documented convention, which offers no protection; and a custom clock abstraction, which would reimplement a standard facility.

### D-001.2 The count is an integer

The clock's `rep` (the type that stores the count) must be an integer type. A floating-point `rep` is rejected at compile time.

- **Why:** every comparison with NaN is false, so a NaN stamp passes the ordering check, gets stored, and breaks the sorted order without any error. Integers also keep comparisons exact and need only one implementation of stamp arithmetic.
- **Rejected:** allowing floating point with "no NaN" as a documented precondition; and allowing it while rejecting NaN in `push`, which costs an extra check and a second arithmetic path.

### D-001.3 The clock must be a full standard clock

`Clock` must meet the standard's definition of a clock: the type members `rep`, `period`, `duration` and `time_point`, plus `is_steady` and `now()`. A type that lacks any of them is rejected at compile time.

- **Why:** `std::chrono::time_point` is specified to take a standard clock, so every accepted clock is valid by the standard's own definition. A stricter rule can be relaxed later without breaking users, whereas tightening a looser one would break them.
- **Rejected:** requiring only the type members. It saves a clock with no time source one line, but it accepts types the standard doesn't define `time_point` for.

## Consequences

- Aligning streams from different clocks requires an explicit conversion from the user (the offset between the clocks).
- Users with floating-point times convert them on input with `std::chrono::duration_cast`.
- Tests use a fake clock type, which keeps them deterministic.
- The library never calls `now()` (see Context). A clock with no time source, such as a replay or test clock, only has to declare it, not implement it.
- `std::chrono` doesn't prevent overflow: subtracting two time points with a 64-bit count overflows like raw integers, so stamp arithmetic such as `nearest()` must compute distances safely.

## Open

- **D-001.4 Counter rollover:** a 32-bit microsecond counter wraps after about 71 minutes. Either the library compares wrap-aware, or users extend such counters to 64 bits before pushing.
- **D-001.5 Sample time and arrival time:** whether samples also carry the time they were received, as well as the time they were measured. Needed for `StreamHealth`.
