# SORREL Checkins - Glia Architectural Governance

- glia_modular_xml_sip: Transition glia command registry to data-driven rules/rules.xml.
- glia_numeric_evidence_sip: Refactor all SDD cards and facts to use 100% numeric empirical measurements.
- glia_discovery_rule_sip: Implement `discover sdd` and `discover facts` in glia CLI.
- glia_reasoning_gates_sip: Implement `gate-check` to validate Reasoning Gates.
- glia_structural_audit_sip: Implement `restrictions` to enforce structural construction rules.
- glia_health_scoring_sip: Implement `score` to calculate structural health index.
- glia_shell_consolidation_sip: Consolidate shell execution into shell_utils.h to reduce repetition.
- glia_tui_advancement_sip: Advance the TUI to integrate all glia commands and provide descriptive help.
- glia_scoring_refinement_sip: Resolve rules discovery and fix false positives in structural auditing.
- glia_tui_command_palette_sip: Implement global command palette with fuzzy matching in status TUI.
- glia_tui_status_bar_sip: Implement always-visible status bar with mode and health indicators.
- glia_tui_tabs_sip: Implement tab-based navigation for Dashboard and Workspace views.
- glia_tui_theme_system_sip: Implement theme switching system (Default, High-Contrast) with state persistence.
- glia_tui_help_breadcrumbs_sip: Implement contextual help pane and breadcrumb navigation.
- glia_fact_enforcement_sip: Check every SDD measurement against its fact, and fail the suite when one does not hold.
- [x] Use the ODT-required `.fact` extension for SDD specification files and update cardrunner references.
- [ ] Run the migrated SDD suite and confirm every paired card reports Results that meet its same-named fact.
