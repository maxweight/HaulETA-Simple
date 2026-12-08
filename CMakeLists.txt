cmake_minimum_required(VERSION 3.25)
project(HaulETA LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT HAULETA_PWSH)
  find_program(HAULETA_PWSH NAMES pwsh.exe pwsh)
  if(NOT HAULETA_PWSH)
    message(FATAL_ERROR "pwsh.exe was not found. Run the build through Build.ps1 so the DevShell is entered first.")
  endif()
endif()

if(NOT CMAKE_MAKE_PROGRAM)
  find_program(CMAKE_MAKE_PROGRAM NAMES ninja.exe ninja)
  if(NOT CMAKE_MAKE_PROGRAM)
    message(FATAL_ERROR "Ninja was not found. Run the build through Build.ps1 so the DevShell is entered first.")
  endif()
endif()

if(NOT HAULETA_RULESET)
  set(HAULETA_RULESET "${CMAKE_CURRENT_SOURCE_DIR}/rulesets/HaulETA.ruleset")
endif()

if(NOT HAULETA_TESTS_RULESET)
  set(HAULETA_TESTS_RULESET "${CMAKE_CURRENT_SOURCE_DIR}/rulesets/HaulETA.tests.ruleset")
endif()

cmake_path(NATIVE_PATH HAULETA_RULESET HAULETA_RULESET_NATIVE)
cmake_path(NATIVE_PATH HAULETA_TESTS_RULESET HAULETA_TESTS_RULESET_NATIVE)

if(NOT HAULETA_ANALYZE_FLAGS)
  set(HAULETA_ANALYZE_FLAGS "/analyze;/analyze:plugin;EspXEngine.dll")
endif()

if(NOT HAULETA_PLUGIN_LIBRARIES)
  set(HAULETA_PLUGIN_LIBRARIES user32.lib gdi32.lib shell32.lib ole32.lib)
endif()

if(NOT HAULETA_PLUGIN_INCLUDES)
  set(HAULETA_PLUGIN_INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/src" "${CMAKE_CURRENT_SOURCE_DIR}")
endif()

if(NOT HAULETA_EXTERNAL_INCLUDES)
  set(HAULETA_EXTERNAL_INCLUDES "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/scs_sdk_include")
endif()

if(NOT HAULETA_TEST_EXTERNAL_INCLUDES)
  set(HAULETA_TEST_EXTERNAL_INCLUDES
      "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty/scs_sdk_include"
      "${CMAKE_CURRENT_SOURCE_DIR}/thirdparty")
endif()

set(HAULETA_TEST_SOURCES
    tests/Telemetry.tests.cpp
    tests/MotionWindow.tests.cpp
    tests/Drawing.tests.cpp
    tests/PanelComposition.tests.cpp
    tests/Settings.tests.cpp
    tests/SettingsMenu.tests.cpp)

set(HAULETA_MODULE_SOURCES
    src/Telemetry.cpp
    src/Settings.cpp
    src/Overlay.cpp
    src/Drawing.cpp
    src/PanelCompositor.cpp
    src/SettingsMenu.cpp)

set(HAULETA_COMPILER_FLAGS
    /W4 /WX /permissive- /sdl /GR- /EHsc
    /DUNICODE /D_UNICODE
    /utf-8 /O2)

set(HAULETA_EXTERNAL_FLAGS /external:W0)

function(haul_eta_apply_compile_settings target external_includes)
  target_compile_options(${target} PRIVATE
      ${HAULETA_COMPILER_FLAGS}
      ${HAULETA_EXTERNAL_FLAGS})
  foreach(directory IN LISTS ${external_includes})
    target_compile_options(${target} PRIVATE "/external:I${directory}")
  endforeach()
endfunction()

function(haul_eta_apply_analysis_settings target ruleset external_includes)
  target_compile_options(${target} PRIVATE
      ${HAULETA_ANALYZE_FLAGS}
      /analyze:ruleset
      "${ruleset}"
      ${HAULETA_COMPILER_FLAGS}
      ${HAULETA_EXTERNAL_FLAGS}
      /analyze:external-)
  foreach(directory IN LISTS ${external_includes})
    target_compile_options(${target} PRIVATE "/external:I${directory}")
  endforeach()
endfunction()

add_custom_target(Gate.Comments
    COMMAND "${HAULETA_PWSH}" -ExecutionPolicy Bypass -File "${CMAKE_CURRENT_SOURCE_DIR}/Check-Comments.ps1"
    COMMENT "Scanning project sources for comments"
    COMMAND_EXPAND_LISTS
    USES_TERMINAL VERBATIM)

add_custom_target(Gate.CppRules
    COMMAND "${HAULETA_PWSH}" -ExecutionPolicy Bypass -File "${CMAKE_CURRENT_SOURCE_DIR}/Check-CppRules.ps1"
    COMMENT "Scanning project sources for banned constructs"
    COMMAND_EXPAND_LISTS
    USES_TERMINAL VERBATIM)

add_library(HaulETA.Modules OBJECT ${HAULETA_MODULE_SOURCES})
target_include_directories(HaulETA.Modules PRIVATE ${HAULETA_PLUGIN_INCLUDES})
haul_eta_apply_compile_settings(HaulETA.Modules HAULETA_EXTERNAL_INCLUDES)
add_dependencies(HaulETA.Modules Gate.Comments Gate.CppRules)

add_library(HaulETA SHARED
    HaulETA.cpp
    HaulETA.rc
    $<TARGET_OBJECTS:HaulETA.Modules>)
set_target_properties(HaulETA PROPERTIES
    OUTPUT_NAME HaulETA
    PREFIX ""
    SUFFIX ".dll"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
target_include_directories(HaulETA PRIVATE ${HAULETA_PLUGIN_INCLUDES})
haul_eta_apply_compile_settings(HaulETA HAULETA_EXTERNAL_INCLUDES)
target_link_libraries(HaulETA PRIVATE ${HAULETA_PLUGIN_LIBRARIES})
add_dependencies(HaulETA Gate.Comments Gate.CppRules)

enable_testing()

add_executable(HaulETA.Tests
    ${HAULETA_TEST_SOURCES}
    $<TARGET_OBJECTS:HaulETA.Modules>)
set_target_properties(HaulETA.Tests PROPERTIES
    OUTPUT_NAME "HaulETA.tests"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
target_include_directories(HaulETA.Tests PRIVATE
    ${HAULETA_PLUGIN_INCLUDES}
    "${CMAKE_CURRENT_SOURCE_DIR}/tests")
haul_eta_apply_compile_settings(HaulETA.Tests HAULETA_TEST_EXTERNAL_INCLUDES)
target_link_libraries(HaulETA.Tests PRIVATE ${HAULETA_PLUGIN_LIBRARIES})
add_dependencies(HaulETA.Tests Gate.Comments Gate.CppRules)

add_test(NAME HaulETA.Tests COMMAND HaulETA.Tests)
set_tests_properties(HaulETA.Tests PROPERTIES
    TIMEOUT 120
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

add_executable(Render-Docs
    tools/Render-Docs.cpp
    HaulETA.rc
    $<TARGET_OBJECTS:HaulETA.Modules>)
set_target_properties(Render-Docs PROPERTIES
    OUTPUT_NAME Render-Docs
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
target_include_directories(Render-Docs PRIVATE ${HAULETA_PLUGIN_INCLUDES})
haul_eta_apply_compile_settings(Render-Docs HAULETA_EXTERNAL_INCLUDES)
target_link_libraries(Render-Docs PRIVATE ${HAULETA_PLUGIN_LIBRARIES} windowscodecs.lib)
add_dependencies(Render-Docs Gate.Comments Gate.CppRules)

add_library(Analyze.Plugin OBJECT EXCLUDE_FROM_ALL
    HaulETA.cpp
    ${HAULETA_MODULE_SOURCES}
    tools/Render-Docs.cpp)
target_include_directories(Analyze.Plugin PRIVATE ${HAULETA_PLUGIN_INCLUDES})
haul_eta_apply_analysis_settings(Analyze.Plugin "${HAULETA_RULESET_NATIVE}" HAULETA_EXTERNAL_INCLUDES)
add_dependencies(Analyze.Plugin Gate.Comments Gate.CppRules)

add_library(Analyze.Tests OBJECT EXCLUDE_FROM_ALL ${HAULETA_TEST_SOURCES})
target_include_directories(Analyze.Tests PRIVATE
    ${HAULETA_PLUGIN_INCLUDES}
    "${CMAKE_CURRENT_SOURCE_DIR}/tests")
haul_eta_apply_analysis_settings(Analyze.Tests "${HAULETA_TESTS_RULESET_NATIVE}" HAULETA_TEST_EXTERNAL_INCLUDES)
add_dependencies(Analyze.Tests Gate.Comments Gate.CppRules)

add_custom_target(Analyze DEPENDS Analyze.Plugin Analyze.Tests)
