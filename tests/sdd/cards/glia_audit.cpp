#include "WorkflowClass.h"
#include "WasteClass.h"
#include "RobustnessClass.h"
#include "DynamicCommandClass.h"
#include "ScoringClass.h"
#include "TuiAdvancedClass.h"
#include "card_parts.h"

// The first measurement of a key is the one that is checked, so the repository is measured
// before the other parts print those of their fixtures.
std::vector<CardPart> glia_audit_parts() {
    const std::vector<CardPart> parts = {
        {"scoring", [] { scoring_verification(); }},
        {"workflow", [] { workflow_verification(); }},
        {"waste", [] { waste_verification(); }},
        {"robustness", [] { robustness_verification(); }},
        {"dynamic_command", [] { dynamic_command_verification(); }},
        {"tui", [] { tui_verification(); }},
        {"advanced_tui", [] { advanced_tui_verification(); }},
    };
    return parts;
}

void run_glia_audit_card() {
    for (const auto& part : glia_audit_parts()) part.run();
}
