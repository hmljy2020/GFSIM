cmake_minimum_required(VERSION 3.20)
project(GFIR LANGUAGES C CXX)
# The compiler uses MLIR's C++ standard. Generated models remain C++11.
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(MLIR REQUIRED CONFIG)
list(APPEND CMAKE_MODULE_PATH "${MLIR_CMAKE_DIR}")
include(AddLLVM)
include(AddMLIR)
add_library(GFIRDialect lib/Dialect.cpp)
target_include_directories(GFIRDialect PUBLIC include ${MLIR_INCLUDE_DIRS} ${LLVM_INCLUDE_DIRS})
target_compile_definitions(GFIRDialect PUBLIC ${LLVM_DEFINITIONS})
if(NOT LLVM_ENABLE_RTTI)
  target_compile_options(GFIRDialect PUBLIC -fno-rtti)
endif()
target_link_libraries(GFIRDialect PUBLIC MLIRIR MLIRParser MLIRArithDialect MLIRSCFDialect)
add_executable(gfir-translate lib/Main.cpp lib/Emitter.cpp)
target_link_libraries(gfir-translate PRIVATE GFIRDialect)
target_compile_definitions(gfir-translate PRIVATE GFIR_TEMPLATE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/templates")
add_library(RuleIRDialect lib/RuleDialect.cpp lib/RuleLowering.cpp)
target_link_libraries(RuleIRDialect PUBLIC GFIRDialect)
add_executable(ruleir-translate lib/RuleMain.cpp)
target_link_libraries(ruleir-translate PRIVATE RuleIRDialect)
include(CTest)
if(BUILD_TESTING)
  find_package(Python3 REQUIRED COMPONENTS Interpreter)
  add_test(NAME gfir_end_to_end COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/run.py $<TARGET_FILE:gfir-translate>
    ${CMAKE_CURRENT_BINARY_DIR}/e2e ${CMAKE_CURRENT_SOURCE_DIR}/../..)
  add_test(NAME ruleir_end_to_end COMMAND ${Python3_EXECUTABLE}
    ${CMAKE_CURRENT_SOURCE_DIR}/tests/ruleir/run.py
    $<TARGET_FILE:ruleir-translate> $<TARGET_FILE:gfir-translate>
    ${CMAKE_CURRENT_BINARY_DIR}/ruleir-e2e ${CMAKE_CURRENT_SOURCE_DIR}/../..)
endif()
