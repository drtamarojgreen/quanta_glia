CXX = g++
CXXFLAGS = -std=c++17 -I../../src -Icpp
BUILD_DIR = ../../build
BIN_DIR = bin

CORE_OBJS = $(shell find $(BUILD_DIR)/src -name "*.o" ! -name "main.cpp.o" ! -name "glia_main.cpp.o")
CARDS = cardrunner.cpp cards/enhancements.cpp cards/glia_audit.cpp cards/qtl.cpp cards/workflow_commands.cpp
CARD_SOURCES = support/cards/EnhancementsClass.cpp support/cards/WorkflowClass.cpp support/cards/WasteClass.cpp support/cards/RobustnessClass.cpp support/cards/DynamicCommandClass.cpp support/cards/ScoringClass.cpp support/cards/QtlClass.cpp support/cards/TuiAdvancedClass.cpp support/cards/WorkflowCommandsClass.cpp

STANDALONE_CARDS = $(BIN_DIR)/sdd_agent_utils $(BIN_DIR)/sdd_evaluators $(BIN_DIR)/sdd_pruner $(BIN_DIR)/sdd_quanta_glia

all: $(BIN_DIR)/sorrel_test $(STANDALONE_CARDS)

$(BIN_DIR)/sorrel_test: $(CARDS) $(CARD_SOURCES)
	@mkdir -p $(BIN_DIR)
	$(CXX) $(CXXFLAGS) -Icards -Isupport/cards $^ $(CORE_OBJS) -o $@

$(BIN_DIR)/sdd_%: cards/%.cpp
	@mkdir -p $(BIN_DIR)
	$(CXX) $(CXXFLAGS) $< -o $@

test: all
	@./$(BIN_DIR)/sorrel_test
	@./$(BIN_DIR)/sdd_agent_utils
	@./$(BIN_DIR)/sdd_evaluators
	@./$(BIN_DIR)/sdd_pruner
	@./$(BIN_DIR)/sdd_quanta_glia

clean:
	rm -rf $(BIN_DIR)

.PHONY: all test clean
