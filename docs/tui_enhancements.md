# GLIA TUI Enhancement Ideas (200)

Below is a curated list of 200 potential enhancements for the GLIA TUI. After it comes the [completion plan](#completion-plan-placeholders-and-hard-coded-values) for the parts of the dashboard that are still placeholders or fixed values.

1. Add global command palette with fuzzy actions
2. Support Vim-style modal keybindings
3. Provide fully remappable keybinding profiles
4. Add interactive onboarding tutorial in TUI
5. Show contextual help pane per focused widget
6. Implement dynamic split-pane layout presets
7. Allow draggable pane resizing via keyboard
8. Persist custom layout across sessions
9. Add quick workspace switching tabs
10. Support multiple concurrent dashboards
11. Add breadcrumb navigation for deep views
12. Implement per-view refresh interval controls
13. Add always-visible status bar with mode indicators
14. Display connection health and latency indicators
15. Add background task progress center
16. Implement toast notifications with severity levels
17. Provide notifications history panel
18. Add in-app changelog and release notes viewer
19. Enable theme switching without restart
20. Ship high-contrast accessibility theme
21. Add colorblind-safe palette options
22. Support custom user-defined themes
23. Add typography controls for dense/comfortable modes
24. Improve Unicode and wide-character rendering
25. Add optional ASCII-only fallback rendering
26. Implement responsive layout for tiny terminals
27. Add zoom/scaling shortcuts for all panes
28. Support mouse interactions with graceful fallback
29. Enable touchpad-friendly scroll acceleration settings
30. Add smooth inertial scrolling option
31. Implement synchronized scrolling across related panes
32. Add jump-to-top and jump-to-bottom actions
33. Provide bookmarks for frequently visited screens
34. Add recent screens quick-jump menu
35. Implement rich searchable command history
36. Add persistent clipboard ring inside TUI
37. Support copy-as-JSON and copy-as-table
38. Add export current view to Markdown
39. Add export current view to CSV
40. Add export current view to JSON
41. Implement live filter chips for table views
42. Add multi-column sorting in data grids
43. Support column pinning and reordering
44. Persist hidden/visible column preferences
45. Add per-column width auto-fit and manual width
46. Implement row grouping and aggregate summaries
47. Support inline row expansion for details
48. Add keyboard-first multi-select interactions
49. Enable bulk actions for selected rows
50. Implement incremental search with highlighted matches
51. Add regex search mode with validation
52. Provide case sensitivity and whole-word toggles
53. Implement saved search queries library
54. Add advanced query builder for non-technical users
55. Support natural language query input
56. Add query explain/debug panel
57. Implement retry and cancel controls for long queries
58. Show estimated completion time for operations
59. Add operation queue prioritization controls
60. Implement optimistic UI updates where safe
61. Add undo/redo stack for user actions
62. Provide confirm dialogs with diff previews
63. Add dry-run mode for destructive commands
64. Implement role-aware command visibility
65. Add in-session privilege escalation prompt flow
66. Display audit trail of user actions
67. Provide immutable action logs export
68. Implement session lock/unlock with PIN
69. Add configurable idle timeout warnings
70. Support secure secret input fields
71. Implement masked value reveal-on-hold
72. Add per-environment safety rails and banners
73. Display prominent production environment indicator
74. Require double-confirm for production write actions
75. Add command allowlist/denylist configuration
76. Implement plugin system for custom panels
77. Add plugin marketplace browser in TUI
78. Support hot-reloading local plugins
79. Provide plugin permission management UI
80. Add extension health diagnostics dashboard
81. Implement robust error boundary per widget
82. Add crash recovery and restore workflow
83. Auto-save unsent drafts in input forms
84. Provide form validation with inline guidance
85. Implement autocomplete for commands and flags
86. Add contextual argument hints as you type
87. Support shell-like aliases and snippets
88. Add snippet variables and tab stops
89. Implement macro recording and replay
90. Support scheduled macro execution
91. Add keyboard shortcut cheat sheet overlay
92. Provide command discoverability score hints
93. Add power-user tips rotation in footer
94. Implement telemetry opt-in controls in settings
95. Show privacy notice and data collection summary
96. Add offline mode with cached data browsing
97. Implement graceful degraded mode on network loss
98. Show reconnect attempts and backoff state
99. Add proxy and custom CA configuration UI
100. Support multiple account profiles
101. Add fast profile switching with safeguards
102. Implement SSO login flow in terminal
103. Support device code authentication fallback
104. Add credential expiration countdown
105. Provide token rotation prompts
106. Implement background auto-refresh token handling
107. Add tenant/organization context switcher
108. Display scoped permissions for current context
109. Add cross-tenant comparison dashboard
110. Implement saved dashboard templates
111. Provide import/export dashboard configs
112. Add templated startup screens by role
113. Implement startup performance profiler overlay
114. Show frame render time and dropped frames
115. Add memory and CPU usage meter
116. Implement adaptive rendering to reduce flicker
117. Support alternate screen toggle preference
118. Add terminal capability diagnostics tool
119. Provide fallback for limited TERM support
120. Implement per-platform key translation settings
121. Add Windows terminal compatibility improvements
122. Improve tmux and screen integration
123. Add remote SSH latency-aware optimizations
124. Implement batched rendering for large tables
125. Add virtualized list rendering for huge datasets
126. Support lazy loading with loading skeletons
127. Implement pagination with keyboard shortcuts
128. Add infinite scroll mode toggle
129. Provide side-by-side diff viewer
130. Implement syntax-highlighted JSON/YAML viewer
131. Add collapsible tree explorer for nested data
132. Support pinning favorite resources
133. Add tagging system for resources
134. Implement global tag-based filtering
135. Provide watchlist for critical entities
136. Add threshold-based alerting in TUI
137. Implement alert acknowledgment workflow
138. Support snoozing and muting noisy alerts
139. Add incident timeline reconstruction view
140. Provide runbook links in alert details
141. Implement guided remediation wizards
142. Add preflight checks before running actions
143. Support what-if simulation panel
144. Implement dependency impact preview
145. Add maintenance window scheduling UI
146. Support calendar-aware quiet hours
147. Implement timezone-aware timestamp rendering
148. Add absolute/relative time display toggle
149. Support customizable date/time formats
150. Add localization/i18n support framework
151. Provide per-locale keyboard hints
152. Implement screen-reader friendly output mode
153. Add ARIA-like semantic annotations for TUI
154. Support audible bell alternatives for alerts
155. Add haptic terminal integration hooks
156. Implement focus ring and focus history
157. Add keyboard focus trap diagnostics
158. Provide deterministic tab order settings
159. Implement reversible destructive workflows
160. Add staged apply for bulk modifications
161. Support transactional action bundles
162. Implement rollback assistant for failed actions
163. Add conflict resolution UI for concurrent edits
164. Support optimistic locking conflict prompts
165. Implement diff-before-save in editors
166. Add embedded text editor with syntax modes
167. Support external editor round-trip editing
168. Implement draft review and approval workflow
169. Add peer confirmation mode for risky tasks
170. Support multi-user collaborative presence indicators
171. Implement shared session read-only shadowing
172. Add pair-operations co-pilot mode
173. Provide activity feed with actor attribution
174. Implement custom home dashboard widgets
175. Add KPI sparkline mini-charts
176. Support histogram and heatmap visualizations
177. Implement trend comparison overlays
178. Add anomaly highlighting in metrics tables
179. Support threshold bands in charts
180. Implement custom formula metrics
181. Add unit conversion and normalization controls
182. Support data quality flags and confidence markers
183. Implement stale data detection warnings
184. Add source-of-truth provenance display
185. Support drill-through from summary to raw events
186. Implement deep links to specific TUI states
187. Add shareable reproducible command transcripts
188. Support redaction mode in shared transcripts
189. Implement transcript replay for debugging
190. Add scenario presets for training
191. Provide sandbox mode for experimentation
192. Implement mock data generator for demos
193. Add built-in benchmark suite for UI performance
194. Support config linting and best-practice checks
195. Implement self-diagnostic command with fix suggestions
196. Add startup integrity checks for config files
197. Support automatic backup of user settings
198. Implement settings diff and restore points
199. Add migration assistant for breaking changes
200. Provide deprecation warnings with remediation links

## Completion plan: placeholders and hard-coded values

This plan covers everything in the dashboard that looks real but isn't: fixed text, invented numbers, keys that do nothing, and settings that can't be set. Each item says what is there now, what should replace it, and how to tell that it is finished. The list comes from reading `src/app/status_cmd.cpp` and `src/app/tui/`, and from running the dashboard.

**Already real, and not part of this plan:** Workspace, Notifications, Explorer, Diff, Container, Benchmarks, themes, the palette, export, undo and redo of views, and the health score.

### Rules for every item

1. **Real or gone.** A page shows a measured value, or says that there is none. It never shows an invented one.
2. **Tested from the outside.** Each item gets BDD scenarios that use the dashboard, with and without a terminal.
3. **Enforced.** Each item gets an SDD fact that the TUI card measures by using the dashboard, not by searching the source. `sorrel_test` then fails if it stops working.
4. **No exemptions.** `data/bypass.xml` doesn't grow.
5. **Both front ends.** Anything that works with the mouse also works with typed lines, since that is all Windows has for now.

Sizes are rough: **S** is under half a day, **M** is one or two days, **L** is more.

### Phase 1: stop showing what isn't true

Small changes that remove misleading text right away. Later phases bring the real features back.

| # | Where | Now | Replace with | Size |
|---|---|---|---|---|
| 1.1 | Dashboard, System | "System Core", "Knowledge Base", "Audit Ledger" and "TUI Interface" always say Operational | Checks: rules were loaded, the knowledge base directory from `config.yaml` exists, and `audit.ledger` can be read. Each shows OK, missing or not set up. Drop "TUI Interface", which can't be seen unless it works | S |
| 1.2 | `glia status ANYTHING` | A table that always says KB and Audit are OK | The same checks as 1.1, from one shared function. The exit code isn't 0 if one fails | S |
| 1.3 | Running a command | "CPU +0.1s, MEM +5MB, DISK +0KB", chosen from the command's name | No estimate. 3.1 can bring back the usual time of a command, once it has been measured. Nothing measures memory or disk | S |
| 1.4 | Plugins | `[I]` Install and `[R]` Remove, which answer "Unknown command" | Remove the line until phase 4 | S |
| 1.5 | Plugins | CloudSync, EthosAudit and VulnerabilityScan, which don't exist | Remove the rows until phase 4 | S |
| 1.6 | Settings | "Timezone: UTC" while times are local, and "Screen Reader Semantic: ENABLED", which nothing implements | Show the time zone in use. Remove the screen reader line | S |
| 1.7 | Plain status bar | "Session Progress" is 0% or 100%. Vim mode is called COMMAND | Remove the bar, and name the mode | S |
| 1.8 | Tips | One tip says `j` and `k` move through lists in Vim mode. They do nothing | Remove the tip until 3.5 | S |

**Finished when** a BDD scenario goes through every page and finds none of the fixed texts above.

### Phase 2: settings that can be set and are kept

Only the theme and the pane width survive a restart today. `state.json` is also written without escaping quotes, so that has to be fixed before other text is kept in it.

| # | Where | Now | Replace with | Size |
|---|---|---|---|---|
| 2.1 | `State::save` and `load` | Values aren't escaped, and an empty value is lost | Escape and unescape JSON strings, and keep empty values | S |
| 2.2 | Settings `[1]`-`[5]` | Look like keys, but `1` to `5` open other views | Links with keys of their own, such as `set:time`, which also work when clicked | M |
| 2.3 | Time format | Always "ABSOLUTE" | A toggle between `2026-12-14 12:34` and "5 min ago", used by the Audit Trail and Notifications. Notifications need to record their time first | M |
| 2.4 | Time zone | Local time, labelled UTC | A choice of local time or UTC, used everywhere times are shown and in exports | S |
| 2.5 | Dense mode | Works, but is forgotten on exit | Keep it | S |
| 2.6 | Session PIN | `1234` for everyone, and Settings shows it | Ask for a PIN at the first lock, keep it in memory only, and never show it. Document that the lock hides the screen and doesn't protect files | M |

**Finished when** each setting is changed, glia is restarted, and the setting still applies. For 2.6, a new session has no PIN, and no page or export contains one.

### Phase 3: numbers, history and keys that do something

| # | Where | Now | Replace with | Size |
|---|---|---|---|---|
| 3.1 | Command history | `TriggerEngine` writes `command.history`, but only for `sorrel` | Record each command's name, exit code, duration and time from `glia` and from the dashboard as well. This is the source for 3.2 to 3.4, and for the usual time of a command in the dialog that runs it | M |
| 3.2 | Analytics | The health line and average get a point for each redraw, so they show how often the page was drawn. "OPTIMAL", "SHALLOW" and "N/A" stand in for trends | One point for each time health is measured, kept across sessions. Trends compare with the previous measurement. Add success rate and duration by command | M |
| 3.3 | Alerts | Two built-in rules with fixed limits (50 actions, 90% health), fixed IDs, and no way to close one | Limits in `config.yaml`, with alerts for failed health checks (1.1) and repeated command failures (3.1). Alerts have the time they opened, and can be acknowledged | M |
| 3.4 | Audit Trail and History | Only this session. Both list what was typed, and History has no search despite its title | Audit Trail shows the real ledger from `glia audit`, with a search field. History shows 3.1, with a search field, and can run an entry again | M |
| 3.5 | Vim mode `j` `k` | Empty branches | Move the highlight or scroll, and `g` `G` go to the ends. `g`, `G` and `x` outside Vim mode only write a notification today, so give them the same meaning | M |
| 3.6 | `x`, select a row | Stores "Item_0", which nothing reads | Multi-select in lists, with actions on the selection: run several commands, or acknowledge several alerts. Remove it if no list needs that | M |
| 3.7 | `B`, bookmarks | Counted, but can't be opened. Lost on exit | A bookmarks list in the palette that opens and removes them. Keep them | S |
| 3.8 | `M`, macro | Prints "REPLAY" and runs nothing | Record between two presses, and replay through the normal input path. Confirmations are still asked, so a macro can't push or delete unattended | L |
| 3.9 | Changelog | The first 20 lines of `docs/glia_enhancements.md`, which isn't a changelog. Empty outside this repository | A `CHANGELOG.md` built into the binary, so it works anywhere | S |

**Finished when** the analytics figures match a history file made by the test, an alert opens and closes at the limit in `config.yaml`, and no key listed in `H` only writes a notification.

### Phase 4: plugins

The User, Tenant and Privacy pages had nothing behind them either, and were removed. Plugins is the last such page, and needs a decision first, because building it is new functionality.

| # | Page | Now | Option A: build it | Option B: reduce it | Suggestion |
|---|---|---|---|---|---|
| 4.1 | Plugins | Built-in commands listed as plugins | Load commands from `~/.glia/plugins/*.xml` with `type="external"`, which `CommandLoader` supports already. Install copies a file after showing what it runs. A build replaces `rules.xml`, so plugins can't live there, and `RESTRICTIONS.md` would have to allow commands from elsewhere (L) | Rename the page to Commands, and leave out the marketplace (S) | **B** now, and A when someone has a plugin to add |

**Decision:** Option **B** adopted — renamed the page to **Commands** and removed the marketplace mocks. A marketplace that downloads code isn't planned: it would need signing and review first.

### Phase 5: clean up

| # | What | Size |
|---|---|---|
| 5.1 | `sorrel` doesn't load the interface text, so its dashboard shows names such as `app_name` and `tui_header`. Load it as `glia` does | S |
| 5.2 | Remove what nothing uses by then: `historyIndex`, `savedQueries`, `caseSensitive`, `TuiMode::Command`, and `Widget` with `WindowManager` | S |
| 5.3 | `KeyMapper::remap` has no caller. Read key bindings from `config.yaml`, or remove it | M |
| 5.4 | Replace the SDD checks that search the source for names (`tui_*_logic_marker`) with measurements of the running dashboard, one for one | M |
| 5.5 | Give Windows the mouse, the pop-ups and typing in place, through the console's virtual terminal mode | L |

### Order

Phase 1 comes first, because it is quick and removes everything misleading. 2.1 comes before the rest of phase 2, 3.1 before 3.2 to 3.4, and the decision in phase 4 before 5.2. Each item can be merged by itself.

| Phase | Items | Rough effort |
|---|---:|---|
| 1. Stop showing what isn't true | 8 | 2 to 3 days |
| 2. Settings | 6 | 4 to 6 days |
| 3. Numbers, history and keys | 9 | 10 to 14 days |
| 4. Plugins | 1 | Half a day as suggested, or 3 days and more to build it |
| 5. Clean up | 5 | 5 to 8 days |

### Effects on the tests

Some facts and scenarios describe the current placeholders, so they change with the item, to something at least as strict:

- `tui_whatif_implemented` expects "CPU: +0.1s" (1.3).
- `tui_alerts_implemented` expects the alert "AL-00" (3.3).
- `test_dashboard_bdd.py` checks the fixed notifications for `g`, `G` and `x`, the `REPLAY` text, the PIN `1234` and the changelog file.
