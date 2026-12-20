#include "WorkflowClass.h"
#include "WasteClass.h"
#include "RobustnessClass.h"
#include "DynamicCommandClass.h"
#include "ScoringClass.h"
#include "TuiAdvancedClass.h"

void run_glia_audit_card() {
    workflow_verification();
    waste_verification();
    robustness_verification();
    dynamic_command_verification();
    scoring_verification();
    tui_verification();
    advanced_tui_verification();
}
