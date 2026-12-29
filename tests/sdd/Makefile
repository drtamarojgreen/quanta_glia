CXX = g++
CXXFLAGS = -std=c++17 -I../../src -Icpp
BUILD_DIR = ../../build
BIN_DIR = bin

CORE_OBJS = $(shell find $(BUILD_DIR)/CMakeFiles/glia.dir/src -name "*.o" ! -name "glia_main.cpp.o")
CARDS = cardrunner.cpp cards/enhancements.cpp cards/glia_audit.cpp cards/qtl.cpp cards/workflow_commands.cpp
CARD_SOURCES = cards/EnhancementsClass.cpp cards/WorkflowClass.cpp cards/WasteClass.cpp cards/RobustnessClass.cpp cards/DynamicCommandClass.cpp cards/ScoringClass.cpp cards/QtlClass.cpp cards/TuiAdvancedClass.cpp cards/WorkflowCommandsClass.cpp

STANDALONE_CARDS = $(BIN_DIR)/sdd_agent_utils $(BIN_DIR)/sdd_evaluators $(BIN_DIR)/sdd_pruner $(BIN_DIR)/sdd_quanta_glia

all: $(BIN_DIR)/sorrel_test $(STANDALONE_CARDS)

$(BIN_DIR)/sorrel_test: $(CARDS) $(CARD_SOURCES)
	@mkdir -p $(BIN_DIR)
	$(CXX) $(CXXFLAGS) -Icards $^ $(CORE_OBJS) -o $@

$(BIN_DIR)/sdd_quanta_glia: cards/quanta_glia.cpp cards/QuantaGliaClass.cpp
	@mkdir -p $(BIN_DIR)
	$(CXX) $(CXXFLAGS) $^ -o $@

$(BIN_DIR)/sdd_%: cards/%.cpp
	@mkdir -p $(BIN_DIR)
	$(CXX) $(CXXFLAGS) $< -o $@

# The cards find their facts from the root of the repository.
test: all
	@cd ../.. && tests/sdd/$(BIN_DIR)/sorrel_test
	@cd ../.. && tests/sdd/$(BIN_DIR)/sdd_agent_utils
	@cd ../.. && tests/sdd/$(BIN_DIR)/sdd_evaluators
	@cd ../.. && tests/sdd/$(BIN_DIR)/sdd_pruner
	@cd ../.. && tests/sdd/$(BIN_DIR)/sdd_quanta_glia

clean:
	rm -rf $(BIN_DIR)

.PHONY: all test clean
