# Root Makefile for VisionLint and QuantaGlia.

CXX      := g++
CXXFLAGS := -Wall -std=c++17 -g -fexceptions -MMD -MP -Iinclude -Isrc -Itests/sdd/cpp -Itests/sdd/cards

OBJ_DIR := .objs

VISION_SOURCES := \
	src/vision/analyze_lines.cpp \
	src/vision/environment.cpp \
	src/vision/error_object.cpp \
	src/vision/log_reader.cpp \
	src/vision/produce_resolutions.cpp \
	src/vision/try_alternatives.cpp \
	src/vision/config.cpp \
	src/vision/create_reports.cpp

VISION_TEST_SOURCES := \
	test/test_analyze_lines.cpp \
	test/test_environment.cpp \
	test/test_log_reader.cpp \
	test/test_main.cpp \
	test/test_produce_resolutions.cpp \
	test/test_try_alternatives.cpp \
	test/test_integration.cpp \
	test/test_sample_logs.cpp \
	test/test_helpers.cpp

# Mirrors CMakeLists.txt's GLIA_SOURCES_NO_MAIN list.
GLIA_COMMON_SOURCES := \
	src/util/repo_archive.cpp \
	src/util/xml_parser.cpp \
	src/util/translator.cpp \
	src/util/unicode.cpp \
	src/util/i18n.cpp \
	src/util/user_files.cpp \
	src/core/state.cpp \
	src/app/command_loader.cpp \
	src/app/plugins.cpp \
	src/app/command_factory.cpp \
	src/app/glia_git_cmds.cpp \
	src/app/glia_workspace_cmds.cpp \
	src/app/glia_waste_cmds.cpp \
	src/app/glia_prune_cmd.cpp \
	src/app/glia_remove_binaries_cmd.cpp \
	src/app/glia_discovery_cmds.cpp \
	src/app/glia_score_cmds.cpp \
	src/app/glia_qtl_cmd.cpp \
	src/app/glia_workflow_cmds.cpp \
	src/app/glia_plan_cmd.cpp \
	src/app/glia_init_cmd.cpp \
	src/app/harvest_cmd.cpp \
	src/app/prune_cmd.cpp \
	src/app/report_cmd.cpp \
	src/app/help.cpp \
	src/app/status_cmd.cpp \
	src/app/tui/tui_core.cpp \
	src/app/tui/tui_widgets.cpp \
	src/app/tui/tui_input.cpp \
	src/app/tui/tui_container.cpp \
	src/app/tui/tui_diff.cpp \
	src/app/tui/tui_planning.cpp \
	src/app/tui/tui_screen.cpp \
	src/app/tui/tui_menu.cpp \
	src/app/tui/tui_panels.cpp \
	src/app/tui/tui_macro.cpp \
	src/app/tui/tui_configuration.cpp \
	src/app/tui/tui_browser.cpp \
	src/app/status_actions.cpp \
	src/app/audit_cmd.cpp \
	src/app/config_cmd.cpp \
	src/app/annotate_cmd.cpp \
	src/app/about.cpp \
	src/app/init.cpp \
	src/app/capabilities.cpp \
	src/app/genome_cmd.cpp \
	src/app/command.cpp \
	src/app/lifecycle.cpp \
	src/config/config.cpp \
	src/harvest/harvester.cpp \
	src/prune/pruner.cpp \
	src/report/reporter.cpp \
	src/audit/audit.cpp \
	src/cli/cli.cpp \
	src/storage/storage.cpp \
	src/annotate/annotator.cpp \
	src/curate/curator.cpp \
	src/trigger/trigger.cpp \
	src/safety/safety.cpp \
	src/platform/platform.cpp

# Mirrors CMakeLists.txt's SOURCES list for the sorrel executable.
SORREL_SOURCES := \
	src/app/main.cpp \
	src/app/command.cpp \
	src/app/lifecycle.cpp \
	src/app/about.cpp \
	src/app/init.cpp \
	src/app/capabilities.cpp \
	src/app/harvest_cmd.cpp \
	src/app/prune_cmd.cpp \
	src/app/report_cmd.cpp \
	src/app/help.cpp \
	src/app/status_cmd.cpp \
	src/app/tui/tui_core.cpp \
	src/app/tui/tui_widgets.cpp \
	src/app/tui/tui_input.cpp \
	src/app/tui/tui_container.cpp \
	src/app/tui/tui_diff.cpp \
	src/app/tui/tui_planning.cpp \
	src/app/tui/tui_screen.cpp \
	src/app/tui/tui_menu.cpp \
	src/app/tui/tui_panels.cpp \
	src/app/tui/tui_macro.cpp \
	src/app/tui/tui_configuration.cpp \
	src/app/tui/tui_browser.cpp \
	src/app/status_actions.cpp \
	src/app/annotate_cmd.cpp \
	src/app/audit_cmd.cpp \
	src/app/config_cmd.cpp \
	src/app/glia_workspace_cmds.cpp \
	src/app/glia_git_cmds.cpp \
	src/app/glia_waste_cmds.cpp \
	src/app/glia_discovery_cmds.cpp \
	src/app/glia_score_cmds.cpp \
	src/app/glia_qtl_cmd.cpp \
	src/app/glia_workflow_cmds.cpp \
	src/app/glia_plan_cmd.cpp \
	src/app/genome_cmd.cpp \
	src/app/command_loader.cpp \
	src/app/plugins.cpp \
	src/app/command_factory.cpp \
	src/core/state.cpp \
	src/util/repo_archive.cpp \
	src/util/xml_parser.cpp \
	src/util/translator.cpp \
	src/util/unicode.cpp \
	src/util/i18n.cpp \
	src/util/user_files.cpp \
	src/config/config.cpp \
	src/harvest/harvester.cpp \
	src/prune/pruner.cpp \
	src/report/reporter.cpp \
	src/audit/audit.cpp \
	src/cli/cli.cpp \
	src/storage/storage.cpp \
	src/annotate/annotator.cpp \
	src/curate/curator.cpp \
	src/trigger/trigger.cpp \
	src/safety/safety.cpp \
	src/platform/platform.cpp

SDD_TEST_SOURCES := \
	tests/sdd/cardrunner.cpp \
	tests/sdd/cards/enhancements.cpp \
	tests/sdd/cards/glia_audit.cpp \
	tests/sdd/cards/qtl.cpp \
	tests/sdd/cards/workflow_commands.cpp \
	tests/sdd/cards/EnhancementsClass.cpp \
	tests/sdd/cards/WorkflowClass.cpp \
	tests/sdd/cards/WasteClass.cpp \
	tests/sdd/cards/RobustnessClass.cpp \
	tests/sdd/cards/DynamicCommandClass.cpp \
	tests/sdd/cards/ScoringClass.cpp \
	tests/sdd/cards/QtlClass.cpp \
	tests/sdd/cards/TuiAdvancedClass.cpp \
	tests/sdd/cards/WorkflowCommandsClass.cpp \
	src/app/command.cpp \
	src/app/lifecycle.cpp \
	src/app/about.cpp \
	src/app/init.cpp \
	src/app/capabilities.cpp \
	src/app/harvest_cmd.cpp \
	src/app/prune_cmd.cpp \
	src/app/report_cmd.cpp \
	src/app/help.cpp \
	src/app/status_cmd.cpp \
	src/app/tui/tui_core.cpp \
	src/app/tui/tui_widgets.cpp \
	src/app/tui/tui_input.cpp \
	src/app/tui/tui_container.cpp \
	src/app/tui/tui_diff.cpp \
	src/app/tui/tui_planning.cpp \
	src/app/tui/tui_screen.cpp \
	src/app/tui/tui_menu.cpp \
	src/app/tui/tui_panels.cpp \
	src/app/tui/tui_macro.cpp \
	src/app/tui/tui_configuration.cpp \
	src/app/tui/tui_browser.cpp \
	src/app/status_actions.cpp \
	src/app/annotate_cmd.cpp \
	src/app/audit_cmd.cpp \
	src/app/config_cmd.cpp \
	src/app/glia_workspace_cmds.cpp \
	src/app/glia_git_cmds.cpp \
	src/app/glia_discovery_cmds.cpp \
	src/app/glia_score_cmds.cpp \
	src/app/glia_qtl_cmd.cpp \
	src/app/glia_workflow_cmds.cpp \
	src/app/glia_plan_cmd.cpp \
	src/util/repo_archive.cpp \
	src/util/xml_parser.cpp \
	src/util/translator.cpp \
	src/util/unicode.cpp \
	src/util/i18n.cpp \
	src/util/user_files.cpp \
	src/core/state.cpp \
	src/app/command_loader.cpp \
	src/app/plugins.cpp \
	src/app/command_factory.cpp \
	src/app/glia_waste_cmds.cpp \
	src/app/genome_cmd.cpp \
	src/config/config.cpp \
	src/harvest/harvester.cpp \
	src/prune/pruner.cpp \
	src/report/reporter.cpp \
	src/audit/audit.cpp \
	src/cli/cli.cpp \
	src/storage/storage.cpp \
	src/annotate/annotator.cpp \
	src/curate/curator.cpp \
	src/trigger/trigger.cpp \
	src/safety/safety.cpp \
	src/platform/platform.cpp

ALL_SOURCES := $(sort src/vision/main.cpp $(VISION_SOURCES) $(VISION_TEST_SOURCES) $(GLIA_COMMON_SOURCES) $(SORREL_SOURCES) $(SDD_TEST_SOURCES) \
	test/test_qtl.cpp test/test_rules.cpp test/test_workflow.cpp test/test_core_modules.cpp test/test_tui_core.cpp test/test_tui_utils.cpp test/test_remove_binaries.cpp src/app/glia_main.cpp)
ALL_OBJECTS := $(patsubst %.cpp,$(OBJ_DIR)/%.o,$(ALL_SOURCES))
DEP_FILES := $(ALL_OBJECTS:.o=.d)

.PHONY: all test run clean install-rules
all: visionlint VisionLintTest sorrel glia test_qtl test_rules test_workflow test_core_modules test_tui_core test_tui_utils test_remove_binaries sorrel_test

# Installs data/rules.xml to $GLIA_HOME (default ~/.glia), where glia reads it.
install-rules:
	@sh scripts/install_rules.sh data/rules.xml

visionlint: $(patsubst %.cpp,$(OBJ_DIR)/%.o,src/vision/main.cpp $(VISION_SOURCES))
	$(CXX) -o $@ $^

VisionLintTest: $(patsubst %.cpp,$(OBJ_DIR)/%.o,$(VISION_SOURCES) $(VISION_TEST_SOURCES))
	$(CXX) -o $@ $^

sorrel: $(patsubst %.cpp,$(OBJ_DIR)/%.o,$(SORREL_SOURCES))
	$(CXX) -o $@ $^

glia: $(patsubst %.cpp,$(OBJ_DIR)/%.o,src/app/glia_main.cpp $(GLIA_COMMON_SOURCES)) | install-rules
	$(CXX) -o $@ $^

test_qtl: $(patsubst %.cpp,$(OBJ_DIR)/%.o,test/test_qtl.cpp $(GLIA_COMMON_SOURCES)) | install-rules
	$(CXX) -o $@ $^

test_rules: $(patsubst %.cpp,$(OBJ_DIR)/%.o,test/test_rules.cpp $(GLIA_COMMON_SOURCES)) | install-rules
	$(CXX) -o $@ $^

test_workflow: $(patsubst %.cpp,$(OBJ_DIR)/%.o,test/test_workflow.cpp $(GLIA_COMMON_SOURCES))
	$(CXX) -o $@ $^

test_core_modules: $(patsubst %.cpp,$(OBJ_DIR)/%.o,test/test_core_modules.cpp $(GLIA_COMMON_SOURCES))
	$(CXX) -o $@ $^

test_tui_core: $(patsubst %.cpp,$(OBJ_DIR)/%.o,test/test_tui_core.cpp $(GLIA_COMMON_SOURCES))
	$(CXX) -o $@ $^

test_tui_utils: $(patsubst %.cpp,$(OBJ_DIR)/%.o,test/test_tui_utils.cpp $(GLIA_COMMON_SOURCES))
	$(CXX) -o $@ $^

test_remove_binaries: $(patsubst %.cpp,$(OBJ_DIR)/%.o,test/test_remove_binaries.cpp $(GLIA_COMMON_SOURCES)) | install-rules
	$(CXX) -o $@ $^

sorrel_test: $(patsubst %.cpp,$(OBJ_DIR)/%.o,$(SDD_TEST_SOURCES)) | install-rules
	$(CXX) -o $@ $^

test: VisionLintTest

run: VisionLintTest
	./VisionLintTest

$(OBJ_DIR)/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

clean:
	rm -rf $(OBJ_DIR) visionlint VisionLintTest sorrel glia test_qtl test_rules test_workflow test_core_modules test_tui_core test_tui_utils test_remove_binaries sorrel_test

-include $(DEP_FILES)
