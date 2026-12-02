cmake_minimum_required(VERSION 3.20)
project(HandwrittenCalendarMesh LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CALENDAR_QUEUE_DEPTH 4 CACHE STRING "Fixed queue capacity (1..512)")
if(NOT CALENDAR_QUEUE_DEPTH MATCHES "^[0-9]+$" OR CALENDAR_QUEUE_DEPTH LESS 1 OR CALENDAR_QUEUE_DEPTH GREATER 512)
    message(FATAL_ERROR "CALENDAR_QUEUE_DEPTH must be 1..512")
endif()
get_filename_component(GFSIM_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../.." ABSOLUTE)
set(BUILD_TESTING OFF CACHE BOOL "Build core tests separately" FORCE)
add_subdirectory("${GFSIM_ROOT}" gfsim EXCLUDE_FROM_ALL)
add_executable(calendar-mesh-handwritten ../main.cpp ../CalendarBench.cpp
    CalendarMesh.cpp Calendar.cpp Router.cpp)
target_include_directories(calendar-mesh-handwritten PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_compile_definitions(calendar-mesh-handwritten PRIVATE CALENDAR_HANDWRITTEN=1
    CALENDAR_QUEUE_DEPTH=${CALENDAR_QUEUE_DEPTH})
target_link_libraries(calendar-mesh-handwritten PRIVATE gfsim)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
enable_testing()
if(CALENDAR_QUEUE_DEPTH EQUAL 4)
    add_test(NAME calendar_mesh_handwritten COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/../verify.py" "$<TARGET_FILE:calendar-mesh-handwritten>"
        "${CMAKE_CURRENT_BINARY_DIR}")
elseif(CALENDAR_QUEUE_DEPTH EQUAL 1)
    add_test(NAME calendar_mesh_handwritten_blocked COMMAND "${Python3_EXECUTABLE}"
        "${CMAKE_CURRENT_SOURCE_DIR}/verify_blocked.py" "$<TARGET_FILE:calendar-mesh-handwritten>"
        "${CMAKE_CURRENT_BINARY_DIR}")
endif()
