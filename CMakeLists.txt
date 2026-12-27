cmake_minimum_required(VERSION 3.16)

project(glia_app VERSION 1.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# The sources and the catalogs in data/locales are UTF-8.
if(MSVC)
    add_compile_options(/utf-8)
endif()

set(VISION_SOURCES
    src/vision/analyze_lines.cpp
    src/vision/environment.cpp
    src/vision/error_object.cpp
    src/vision/log_reader.cpp
    src/vision/produce_resolutions.cpp
    src/vision/try_alternatives.cpp
    src/vision/config.cpp
    src/vision/create_reports.cpp
)

add_executable(visionlint src/vision/main.cpp ${VISION_SOURCES})
target_include_directories(visionlint PRIVATE include)

add_executable(VisionLintTest
    ${VISION_SOURCES}
    test/test_analyze_lines.cpp
    test/test_environment.cpp
    test/test_log_reader.cpp
    test/test_main.cpp
    test/test_produce_resolutions.cpp
    test/test_try_alternatives.cpp
    test/test_integration.cpp
    test/test_sample_logs.cpp
    test/test_helpers.cpp
)
target_include_directories(VisionLintTest PRIVATE include)

set(SOURCES
    src/app/main.cpp
    src/app/command.cpp
    src/app/lifecycle.cpp
    src/app/about.cpp
    src/app/init.cpp
    src/app/capabilities.cpp
    src/app/harvest_cmd.cpp
    src/app/prune_cmd.cpp
    src/app/report_cmd.cpp
    src/app/help.cpp
    src/app/status_cmd.cpp
    src/app/tui/tui_core.cpp
    src/app/tui/tui_widgets.cpp
    src/app/tui/tui_input.cpp
    src/app/tui/tui_container.cpp
    src/app/tui/tui_diff.cpp
    src/app/tui/tui_planning.cpp
    src/app/tui/tui_screen.cpp
    src/app/tui/tui_menu.cpp
    src/app/tui/tui_panels.cpp
    src/app/tui/tui_macro.cpp
    src/app/tui/tui_configuration.cpp
    src/app/tui/tui_browser.cpp
    src/app/status_actions.cpp
    src/app/annotate_cmd.cpp
    src/app/audit_cmd.cpp
    src/app/config_cmd.cpp
    src/app/glia_workspace_cmds.cpp
    src/app/glia_git_cmds.cpp
    src/app/glia_waste_cmds.cpp
    src/app/glia_discovery_cmds.cpp
    src/app/glia_score_cmds.cpp
    src/app/glia_qtl_cmd.cpp
    src/app/glia_workflow_cmds.cpp
    src/app/glia_plan_cmd.cpp
    src/app/genome_cmd.cpp
    src/app/command_loader.cpp
    src/app/plugins.cpp
    src/app/command_factory.cpp
    src/core/state.cpp
    src/util/repo_archive.cpp
    src/util/xml_parser.cpp
    src/util/translator.cpp
    src/util/unicode.cpp
    src/util/i18n.cpp
    src/util/user_files.cpp
    src/config/config.cpp
    src/harvest/harvester.cpp
    src/prune/pruner.cpp
    src/report/reporter.cpp
    src/audit/audit.cpp
    src/cli/cli.cpp
    src/storage/storage.cpp
    src/annotate/annotator.cpp
    src/curate/curator.cpp
    src/trigger/trigger.cpp
    src/safety/safety.cpp
    src/platform/platform.cpp
)

set(GLIA_SOURCES_NO_MAIN
    src/util/repo_archive.cpp
    src/util/xml_parser.cpp
    src/util/translator.cpp
    src/util/unicode.cpp
    src/util/i18n.cpp
    src/util/user_files.cpp
    src/core/state.cpp
    src/app/command_loader.cpp
    src/app/plugins.cpp
    src/app/command_factory.cpp
    src/app/glia_git_cmds.cpp
    src/app/glia_workspace_cmds.cpp
    src/app/glia_waste_cmds.cpp
    src/app/glia_prune_cmd.cpp
    src/app/glia_remove_binaries_cmd.cpp
    src/app/glia_discovery_cmds.cpp
    src/app/glia_score_cmds.cpp
    src/app/glia_qtl_cmd.cpp
    src/app/glia_workflow_cmds.cpp
    src/app/glia_plan_cmd.cpp
    src/app/glia_init_cmd.cpp
    src/app/harvest_cmd.cpp
    src/app/prune_cmd.cpp
    src/app/report_cmd.cpp
    src/app/help.cpp
    src/app/status_cmd.cpp
    src/app/tui/tui_core.cpp
    src/app/tui/tui_widgets.cpp
    src/app/tui/tui_input.cpp
    src/app/tui/tui_container.cpp
    src/app/tui/tui_diff.cpp
    src/app/tui/tui_planning.cpp
    src/app/tui/tui_screen.cpp
    src/app/tui/tui_menu.cpp
    src/app/tui/tui_panels.cpp
    src/app/tui/tui_macro.cpp
    src/app/tui/tui_configuration.cpp
    src/app/tui/tui_browser.cpp
    src/app/status_actions.cpp
    src/app/audit_cmd.cpp
    src/app/config_cmd.cpp
    src/app/annotate_cmd.cpp
    src/app/about.cpp
    src/app/init.cpp
    src/app/capabilities.cpp
    src/app/genome_cmd.cpp
    src/app/command.cpp
    src/app/lifecycle.cpp
    src/config/config.cpp
    src/harvest/harvester.cpp
    src/prune/pruner.cpp
    src/report/reporter.cpp
    src/audit/audit.cpp
    src/cli/cli.cpp
    src/storage/storage.cpp
    src/annotate/annotator.cpp
    src/curate/curator.cpp
    src/trigger/trigger.cpp
    src/safety/safety.cpp
    src/platform/platform.cpp
)

set(GLIA_SOURCES
    src/app/glia_main.cpp
    ${GLIA_SOURCES_NO_MAIN}
)

add_executable(sorrel ${SOURCES})
target_include_directories(sorrel PRIVATE src)

add_executable(test_qtl test/test_qtl.cpp ${GLIA_SOURCES_NO_MAIN})
target_include_directories(test_qtl PRIVATE src)

add_executable(test_rules test/test_rules.cpp ${GLIA_SOURCES_NO_MAIN})
target_include_directories(test_rules PRIVATE src)

# Installs data/rules.xml to $GLIA_HOME (default ~/.glia), where glia reads it.
add_custom_target(install_rules ALL
    COMMAND ${CMAKE_COMMAND} -DSOURCE=${CMAKE_SOURCE_DIR}/data/rules.xml -P ${CMAKE_SOURCE_DIR}/cmake/InstallRules.cmake
    VERBATIM)

add_executable(glia ${GLIA_SOURCES})
add_dependencies(glia install_rules)
add_dependencies(test_qtl install_rules)
add_dependencies(test_rules install_rules)
target_include_directories(glia PRIVATE src)
# Windows then takes paths, arguments and the environment as UTF-8.
if(MSVC)
    target_sources(glia PRIVATE cmake/glia.manifest)
elseif(MINGW)
    enable_language(RC)
    target_sources(glia PRIVATE cmake/glia.rc)
endif()
if(MINGW)
    target_link_options(glia PRIVATE -static -static-libgcc -static-libstdc++ -Wl,--stack,16777216)
endif()
install(TARGETS glia RUNTIME DESTINATION bin)

add_executable(test_workflow test/test_workflow.cpp ${GLIA_SOURCES_NO_MAIN})
target_include_directories(test_workflow PRIVATE src)

add_executable(test_core_modules test/test_core_modules.cpp ${GLIA_SOURCES_NO_MAIN})
target_include_directories(test_core_modules PRIVATE src)

add_executable(test_tui_core test/test_tui_core.cpp ${GLIA_SOURCES_NO_MAIN})
target_include_directories(test_tui_core PRIVATE src)

add_executable(test_tui_utils test/test_tui_utils.cpp ${GLIA_SOURCES_NO_MAIN})
target_include_directories(test_tui_utils PRIVATE src)

add_executable(test_remove_binaries test/test_remove_binaries.cpp ${GLIA_SOURCES_NO_MAIN})
add_dependencies(test_remove_binaries install_rules)
target_include_directories(test_remove_binaries PRIVATE src)

# SDD Test binary
add_executable(sorrel_test
    tests/sdd/cardrunner.cpp
    tests/sdd/cards/enhancements.cpp
    tests/sdd/cards/glia_audit.cpp
    tests/sdd/cards/qtl.cpp
    tests/sdd/cards/workflow_commands.cpp
    tests/sdd/cards/EnhancementsClass.cpp
    tests/sdd/cards/WorkflowClass.cpp
    tests/sdd/cards/WasteClass.cpp
    tests/sdd/cards/RobustnessClass.cpp
    tests/sdd/cards/DynamicCommandClass.cpp
    tests/sdd/cards/ScoringClass.cpp
    tests/sdd/cards/QtlClass.cpp
    tests/sdd/cards/TuiAdvancedClass.cpp
    tests/sdd/cards/WorkflowCommandsClass.cpp
    src/app/command.cpp
    src/app/lifecycle.cpp
    src/app/about.cpp
    src/app/init.cpp
    src/app/capabilities.cpp
    src/app/harvest_cmd.cpp
    src/app/prune_cmd.cpp
    src/app/report_cmd.cpp
    src/app/help.cpp
    src/app/status_cmd.cpp
    src/app/tui/tui_core.cpp
    src/app/tui/tui_widgets.cpp
    src/app/tui/tui_input.cpp
    src/app/tui/tui_container.cpp
    src/app/tui/tui_diff.cpp
    src/app/tui/tui_planning.cpp
    src/app/tui/tui_screen.cpp
    src/app/tui/tui_menu.cpp
    src/app/tui/tui_panels.cpp
    src/app/tui/tui_macro.cpp
    src/app/tui/tui_configuration.cpp
    src/app/tui/tui_browser.cpp
    src/app/status_actions.cpp
    src/app/annotate_cmd.cpp
    src/app/audit_cmd.cpp
    src/app/config_cmd.cpp
    src/app/glia_workspace_cmds.cpp
    src/app/glia_git_cmds.cpp
    src/app/glia_discovery_cmds.cpp
    src/app/glia_score_cmds.cpp
    src/app/glia_qtl_cmd.cpp
    src/app/glia_workflow_cmds.cpp
    src/app/glia_plan_cmd.cpp
    src/util/repo_archive.cpp
    src/util/xml_parser.cpp
    src/util/translator.cpp
    src/util/unicode.cpp
    src/util/i18n.cpp
    src/util/user_files.cpp
    src/core/state.cpp
    src/app/command_loader.cpp
    src/app/plugins.cpp
    src/app/command_factory.cpp
    src/app/glia_waste_cmds.cpp
    src/app/genome_cmd.cpp
    src/config/config.cpp
    src/harvest/harvester.cpp
    src/prune/pruner.cpp
    src/report/reporter.cpp
    src/audit/audit.cpp
    src/cli/cli.cpp
    src/storage/storage.cpp
    src/annotate/annotator.cpp
    src/curate/curator.cpp
    src/trigger/trigger.cpp
    src/safety/safety.cpp
    src/platform/platform.cpp
)
add_dependencies(sorrel_test install_rules)
target_include_directories(sorrel_test PRIVATE src tests/sdd/cpp tests/sdd/cards)

# Standalone cards each match a same-named fact file and validate their Results.
foreach(card agent_utils evaluators pruner quanta_glia)
    add_executable(sdd_${card} tests/sdd/cards/${card}.cpp)
    target_include_directories(sdd_${card} PRIVATE tests/sdd/cpp)
endforeach()
target_sources(sdd_quanta_glia PRIVATE tests/sdd/cards/QuantaGliaClass.cpp)

enable_testing()
add_test(NAME sdd_glia_cards COMMAND sorrel_test)
foreach(card agent_utils evaluators pruner quanta_glia)
    add_test(NAME sdd_${card} COMMAND sdd_${card})
endforeach()
set_tests_properties(sdd_glia_cards sdd_agent_utils sdd_evaluators sdd_pruner sdd_quanta_glia
    PROPERTIES WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
if(MINGW)
    target_link_options(sorrel_test PRIVATE -Wl,--stack,16777216)
endif()

# Custom clean target
set(CLEAN_FILES
    "${CMAKE_SOURCE_DIR}/test_out.txt"
    "${CMAKE_SOURCE_DIR}/test_output_1.txt"
    "${CMAKE_SOURCE_DIR}/test_output_2.txt"
    "${CMAKE_SOURCE_DIR}/test_out_final.txt"
    "${CMAKE_SOURCE_DIR}/build_output.txt"
)

add_custom_target(clean_artifacts
    COMMAND ${CMAKE_COMMAND} -E remove -f ${CLEAN_FILES}
    COMMAND ${CMAKE_COMMAND} -E remove_directory "${CMAKE_SOURCE_DIR}/__pycache__"
    COMMAND ${CMAKE_COMMAND} -E remove_directory "${CMAKE_SOURCE_DIR}/scripts/__pycache__"
    COMMAND ${CMAKE_COMMAND} -E remove_directory "${CMAKE_SOURCE_DIR}/tests/__pycache__"
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    COMMENT "Removing temporary logs and Python caches"
)
