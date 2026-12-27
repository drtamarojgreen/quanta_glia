#include "WorkflowClass.h"
#include "WasteClass.h"
#include "RobustnessClass.h"
#include "DynamicCommandClass.h"
#include "ScoringClass.h"
#include "TuiAdvancedClass.h"

void run_glia_audit_card() {
    // The first measurement of a key is the one that is checked, so the repository is
    // measured before the other cards print those of their fixtures.
    scoring_verification();
    workflow_verification();
    waste_verification();
    robustness_verification();
    dynamic_command_verification();
    tui_verification();
    advanced_tui_verification();
}
