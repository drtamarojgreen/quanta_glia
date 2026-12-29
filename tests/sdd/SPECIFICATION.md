# SORREL SDD Technical Specification

This document provides the technical details for the SORREL Card Runner and its supporting artifacts.

## 1. Directory Structure

```text
sdd/
├── card_runner.cpp    # Source for the SORREL runner
├── sorrel_checkins.md   # Progress tracking
├── sorrel_checkouts.md  # Completion history
├── facts/             # Truth data
│   ├── *.fact        # Environment state and numeric evidence definitions
└── cards/             # SDD Classes (source code)
    └── *.cpp          # Logic implementations
```

## 2. Fact Files (.fact)

Fact files are structured by **Situations**. If no situation is specified, facts belong to the `Default` situation.

### Syntax
- **Situation Header:** `Situation: Name` (Plain text)
- **Fact Lines:** `[Level] [key] = [value]`; `Results` facts should be numeric evidence.
- **Levels:**
    - `Is`: Current system state.
    - `Needs`: Mandatory prerequisite for execution.
    - `Results`: Expected empirical measurement after execution. Do not use pass/fail, true/false, or success strings for result evidence.
- **Comments:** Start with `#`.

### Example
```text
Situation: Default
Is platform = linux
Is network_available_count = 1

Situation: LowResources
Is platform = linux
Is disk_space = low
```

## 3. Card Classes (.cpp)

A **Class** is a single C++ file containing one or more **Logical Cards**.

### Decorators
Logical cards are defined by specific comment decorators:
- `// @Card: name` - Marks the start of a logical card block.
- `// @Is key == value` - Validates system state before execution.
- `// @Needs key == value` - Checks prerequisites.
- `// @Results key == number` - Checks the expected numeric output measurement.
- `// @Situation name` - Targets a specific situation from fact files.

### Execution Model
The current `card_runner` does not compile source files. It discovers prebuilt executables whose filenames match `.cpp` sources and calls the selected executable with the logical card name:
`./[ClassExecutable] [CardName]`

The class implementation is responsible for reading `argv[1]` and dispatching to the correct logic.

### Example Card Block
```cpp
// @Card: check_integrity
// @Situation Default
// @Is platform == linux
// @Results system_integrity_score == 100


#include <iostream>
int main(int argc, char** argv) {
    if (std::string(argv[1]) == "check_integrity") {
        std::cout << "system_integrity_score = 100" << std::endl;
    }
    return 0;
}
```

## 4. Runner Workflow

1. **Parse Facts:** Loads situation-aware facts into memory.
2. **Discover Cards:** Scans `cards/` directory for `.cpp` files and parses decorators.
3. **Execute Loop:**
    - Selects the target `Situation` (defaults to `Default`).
    - Evaluates `@Is` and `@Needs` against the chosen situation.
    - Executes the card if conditions are met.
    - Parses stdout into `observed_results`.
    - Validates observed results against `@Results`.
    - Reports observed numbers and any mismatch against `@Results`; the report is evidence, not a pass/fail replacement.

## 5. SDD Checkins vs Checkouts

SORREL SDD uses two complementary logs to make iterative development auditable and reproducible:

- **`sorrel_checkins.md` (planned work):** Records pending or proposed sips/tasks that still need implementation.
- **`sorrel_checkouts.md` (completed work):** Records completed sips/tasks, what changed, and the resulting observation(s).

### Why checkouts matter
- They create a durable execution history for SDD evolution over time.
- They capture evidence-based outcomes (what was actually verified), not just intent.
- They provide fast onboarding context for new contributors by linking each increment to artifacts and observations.

### Expected checkout entry content
A checkout entry should minimally include:
1. **Sip/Capability name** (what was implemented).
2. **Artifacts touched** (files or directories created/modified).
3. **Observation(s)** (numeric empirical result, such as counts, byte sizes, durations, or exit codes).
4. **Notes** (optional: constraints, follow-ups, or corrections).

Together, checkins + checkouts provide a complete SDD loop: propose -> implement -> observe -> record.

## 6. The Timed Sip Procedure

`sorrel sip` keeps a task from running away. Each sip is one capability, one small targeted test and a recorded time.

```bash
sorrel sip start trim_tabs_sip "trim() removes tabs"      # opens it in sorrel_checkins.md. 10m unless --limit says
# write the least code for it
sorrel sip test --limit 20s -- ./build/test_trim tabs     # one targeted test, stopped at the limit
sorrel sip done --artifacts "src/trim.cpp"                # the checkout, with the completion time
sorrel sip                                                # the rules, and the time and tries that are left
sorrel sips                                               # the completed sips, with their times
```

Start the sip before writing its code, so that the time is that of the work.

| Limit | What happens at it |
|-------|--------------------|
| One sip at a time | `start` refuses while another is open |
| A test's time (30s unless given, never past the sip's) | The test and what it started are stopped, and it counts as a failure |
| The sip's time (10m unless given, at most 60m) | `test` refuses |
| 3 failed tests | `test` refuses |
| No passing test last | `done` refuses |

At a limit, don't retry: run `sorrel sip stop REASON` and start a smaller sip. A stopped sip is checked out with `= 0`, so it is counted as failed and keeps its time and its reason.

A test is chosen for the capability in hand. Random inputs and whole suites in search of unknown errors aren't sips. The whole suite is one last sip, before delivery.

`sorrel sip` only appends to both ledgers. Closing a checkin ticks its box in place, once there is evidence, and leaves its words as they are. A timed checkout is:

```text
- Artifacts: src/trim.cpp
- Started: 2026-12-28T13:00:00Z
- Completed: 2026-12-28T13:01:12Z
- Duration: 1m 12s
- Measurement: sip_duration_seconds = 72, test_exit_code = 0, test_runs = 2, test_failures = 1, test_total_ms = 840
- Notes: Targeted test: ./build/test_trim tabs
- Observation: trim_tabs_sip = 1
```

Checkouts from before sips were timed have no times, and none are made up for them.
