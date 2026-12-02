cmake_minimum_required(VERSION 3.20)
project(RuleIRMesh LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(RULEIR_TRANSLATE "" CACHE FILEPATH "Built ruleir-translate")
set(GFIR_TRANSLATE "" CACHE FILEPATH "Built gfir-translate")
get_filename_component(GFSIM_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(BUILD_TESTING OFF CACHE BOOL "Build core tests separately" FORCE)
add_subdirectory("${GFSIM_ROOT}" gfsim EXCLUDE_FROM_ALL)
execute_process(COMMAND "${RULEIR_TRANSLATE}" "${CMAKE_CURRENT_SOURCE_DIR}/mesh.mlir"
    -o "${CMAKE_CURRENT_BINARY_DIR}/mesh.gfir.mlir" COMMAND_ERROR_IS_FATAL ANY)
execute_process(COMMAND "${GFIR_TRANSLATE}" "${CMAKE_CURRENT_BINARY_DIR}/mesh.gfir.mlir"
    -o "${CMAKE_CURRENT_BINARY_DIR}/generated" COMMAND_ERROR_IS_FATAL ANY)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/mesh.mlir" "${RULEIR_TRANSLATE}" "${GFIR_TRANSLATE}")
include("${CMAKE_CURRENT_BINARY_DIR}/generated/model.cmake")
add_executable(ruleir-mesh main.cpp RuleMeshBench.cpp ../MeshBench.cpp ../MeshNode.cpp)
target_include_directories(ruleir-mesh PRIVATE ..)
target_link_libraries(ruleir-mesh PRIVATE gfir_generated_model)
enable_testing()
add_test(NAME ruleir_mesh COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/verify.py"
    "$<TARGET_FILE:ruleir-mesh>" "${CMAKE_CURRENT_BINARY_DIR}/validation")
