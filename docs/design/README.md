# Design decisions

One record per design area, named `D-NNN-short-title.md` (for example `D-001-time-representation.md`). A record collects the decisions made in that area and the questions still open in it. A record is created when its area's first decision is made.

Each question has a number within its area, such as `D-001.3`. A question keeps its number for life: when an open question is decided, it moves from **Open** to **Decisions** under the same number.

Each record has these sections:

- **Context**: the problem and the constraints that apply (no allocation, no exceptions, embedded targets, ...).
- **Decisions**: each decision, with why it was chosen and which alternatives were rejected.
- **Consequences**: what the decisions make easier or harder, and what follows from them.
- **Open**: questions in this area not decided yet.

Decisions are added as they're made. A decision that is later changed is marked as superseded and kept, with the new decision added after it, so the history stays readable.
