add_library(tutorial_model STATIC
    Accumulator.cpp ScalarBench.cpp Forwarder.cpp PacketBench.cpp
    StateBank.cpp TableCaller.cpp TableBench.cpp)
target_link_libraries(tutorial_model PUBLIC gfsim)
target_include_directories(tutorial_model PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

foreach(lesson 01_pipeline 02_backpressure 03_methods)
    add_executable(tutorial_${lesson} ${lesson}.cpp)
    target_link_libraries(tutorial_${lesson} PRIVATE tutorial_model)
    # 教学命令统一使用 ./build/tutorial_...。
    set_target_properties(tutorial_${lesson} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
endforeach()

if(BUILD_TESTING)
    add_executable(tutorial_test test_tutorial.cpp)
    target_link_libraries(tutorial_test PRIVATE tutorial_model)
    add_test(NAME tutorial_contract COMMAND tutorial_test)
    add_test(NAME tutorial_01 COMMAND tutorial_01_pipeline ${CMAKE_CURRENT_BINARY_DIR}/01.dot)
    add_test(NAME tutorial_02 COMMAND tutorial_02_backpressure
        ${CMAKE_CURRENT_BINARY_DIR}/02.dot ${CMAKE_CURRENT_BINARY_DIR}/02.json)
    add_test(NAME tutorial_03 COMMAND tutorial_03_methods 4 ${CMAKE_CURRENT_BINARY_DIR}/03.dot)
    set_tests_properties(tutorial_contract tutorial_01 tutorial_02 tutorial_03 PROPERTIES TIMEOUT 60)
    find_program(TUTORIAL_PYTHON python3)
    if(TUTORIAL_PYTHON)
        add_test(NAME tutorial_trace COMMAND ${TUTORIAL_PYTHON}
            ${CMAKE_CURRENT_SOURCE_DIR}/check_trace.py ${CMAKE_CURRENT_BINARY_DIR}/02.json)
        set_tests_properties(tutorial_trace PROPERTIES DEPENDS tutorial_02)
    endif()
    find_program(TUTORIAL_DOT dot)
    if(TUTORIAL_DOT)
        foreach(lesson 01 02 03)
            add_test(NAME tutorial_graph_${lesson} COMMAND ${TUTORIAL_DOT}
                -Tsvg ${CMAKE_CURRENT_BINARY_DIR}/${lesson}.dot
                -o ${CMAKE_CURRENT_BINARY_DIR}/${lesson}.svg)
            set_tests_properties(tutorial_graph_${lesson} PROPERTIES DEPENDS tutorial_${lesson})
        endforeach()
    endif()
endif()
