# D-000: Naming and formatting conventions

**Status:** accepted

## Context

Every header, test and example follows these rules, so they have to be fixed before the first line of library code. Renaming later produces noisy, review-hostile diffs.

## Decision

| Kind | Style | Example |
|---|---|---|
| Functions, variables, parameters, members | `snake_case` | `at_or_before`, `max_skew` |
| Types, concepts, template parameters | `PascalCase` | `TimedBuffer`, `Interpolatable`, `Clock` |
| Constants (`constexpr` / `const` at namespace or class scope) | `kCamelCase` | `kDefaultCapacity` |
| Macros | `UPPER_CASE` with `METRONOME_` prefix | `METRONOME_ASSERT` |
| Namespaces | `snake_case` | `metronome`, `metronome::detail` |

Formatting follows `.clang-format` in the repo root (LLVM base, 4-space indent, 100 columns). Naming is enforced by `readability-identifier-naming` in `.clang-tidy`.

## Options considered for constants

- **`kCamelCase`** (chosen): used by Google, Chromium, LLVM-adjacent code. Keeps constants visually distinct from macros.
- **`UPPER_CASE`**: C tradition. In C++ it collides with the convention for macros, so a reader can't tell a scoped, typed constant from an unscoped preprocessor token.

## Consequences

- `UPPER_CASE` names are reserved for macros, and the library should have very few of them.
- clang-tidy flags violations. Fix the name; don't suppress the check.
