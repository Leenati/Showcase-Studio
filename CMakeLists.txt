cmake_minimum_required(VERSION 3.25)
project(ShowcaseStudio VERSION 0.5.0 LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
option(SHOWCASE_CORE_ONLY "Build portable tests instead of the Geode mod" OFF)
if(SHOWCASE_CORE_ONLY)
  enable_testing()
  add_executable(core-tests tests/core.cpp)
  add_executable(test-args tests/args.cpp)
  target_include_directories(test-args PRIVATE src)
  target_include_directories(core-tests PRIVATE src)
  add_test(NAME core COMMAND core-tests)
  if(WIN32)
    add_executable(process-tests tests/process.cpp src/Process.cpp)
    target_include_directories(process-tests PRIVATE src)
    target_compile_definitions(process-tests PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    add_test(NAME process-lifecycle COMMAND process-tests)
    set_tests_properties(process-lifecycle PROPERTIES TIMEOUT 90)
  endif()
  return()
endif()
if(NOT WIN32 OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
  message(FATAL_ERROR "Showcase Studio requires Windows x64; use SHOWCASE_CORE_ONLY for tests")
endif()
if(NOT DEFINED ENV{GEODE_SDK})
  message(FATAL_ERROR "Set GEODE_SDK to Geode SDK v5.10.1 (GD 2.2081) or v6.1.0 (GD 2.2091)")
endif()
add_subdirectory($ENV{GEODE_SDK} ${CMAKE_CURRENT_BINARY_DIR}/geode)
if(GEODE_GD_VERSION STREQUAL "2.2081")
  set(SHOWCASE_GEODE6 0)
elseif(GEODE_GD_VERSION STREQUAL "2.2091")
  set(SHOWCASE_GEODE6 1)
else()
  message(FATAL_ERROR "Unsupported GD version: ${GEODE_GD_VERSION}")
endif()
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/mod.json" SHOWCASE_MANIFEST)
string(JSON SHOWCASE_MANIFEST_GD GET "${SHOWCASE_MANIFEST}" gd win)
if(NOT SHOWCASE_MANIFEST_GD STREQUAL GEODE_GD_VERSION)
  message(FATAL_ERROR "Manifest targets ${SHOWCASE_MANIFEST_GD}; prepare mod.json for ${GEODE_GD_VERSION} first")
endif()
add_library(${PROJECT_NAME} SHARED
  src/main.cpp
  src/Process.cpp
  src/ui/StudioPopup.cpp
  src/hooks/PlayLayer.cpp
  src/hooks/Scheduler.cpp
  src/hooks/GameLayer.cpp
  src/hooks/RenderTexture.cpp
  src/hooks/Director.cpp
  src/hooks/PauseLayer.cpp
)
target_compile_definitions(${PROJECT_NAME} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN SHOWCASE_GEODE6=${SHOWCASE_GEODE6})
target_link_libraries(${PROJECT_NAME} opengl32)
setup_geode_mod(${PROJECT_NAME})
