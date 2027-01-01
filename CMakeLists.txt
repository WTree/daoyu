cmake_minimum_required(VERSION 3.16)
project(daoyu LANGUAGES CXX)
set(CMAKE_CXX_EXTENSIONS OFF)

include(CTest)
option(DAOYU_SYNTAX_ONLY "Build only the parser without Boost or libcurl" OFF)
option(DAOYU_BUILD_STDLIB "Build the standard library and command line tool" ON)

add_library(daoyu_syntax STATIC
    src/syntax/diagnostic.cpp
    src/syntax/lexer.cpp
    src/syntax/parser.cpp
)
add_library(daoyu::syntax ALIAS daoyu_syntax)
target_include_directories(daoyu_syntax PUBLIC include)
target_compile_features(daoyu_syntax PUBLIC cxx_std_17)

if(BUILD_TESTING)
    add_executable(syntax_tests tests/syntax.cpp)
    target_link_libraries(syntax_tests PRIVATE daoyu::syntax)
    add_test(NAME syntax COMMAND syntax_tests)
endif()

if(DAOYU_SYNTAX_ONLY)
    return()
endif()

find_package(Boost REQUIRED)
add_library(daoyu_runtime STATIC
    src/runtime/interpreter.cpp
    src/runtime/value.cpp
)
add_library(daoyu::runtime ALIAS daoyu_runtime)
target_link_libraries(daoyu_runtime PUBLIC daoyu::syntax Boost::headers)

if(BUILD_TESTING)
    add_executable(runtime_tests tests/runtime.cpp)
    target_link_libraries(runtime_tests PRIVATE daoyu::runtime)
    add_test(NAME runtime COMMAND runtime_tests)
endif()

if(NOT DAOYU_BUILD_STDLIB)
    return()
endif()

find_package(CURL 7.62 REQUIRED)
add_library(daoyu_stdlib STATIC
    src/stdlib/builtins.cpp
    src/stdlib/read_content.cpp
)
add_library(daoyu::stdlib ALIAS daoyu_stdlib)
target_link_libraries(daoyu_stdlib PUBLIC daoyu::runtime PRIVATE CURL::libcurl)

add_executable(daoyu src/cli/main.cpp)
target_link_libraries(daoyu PRIVATE daoyu::stdlib)

if(BUILD_TESTING)
    add_executable(stdlib_tests tests/stdlib.cpp)
    target_link_libraries(stdlib_tests PRIVATE daoyu::stdlib)
    add_test(NAME stdlib COMMAND stdlib_tests)
    set_tests_properties(stdlib PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME cli_run COMMAND daoyu "${CMAKE_CURRENT_SOURCE_DIR}/最大公约数.法")
    set_tests_properties(cli_run PROPERTIES PASS_REGULAR_EXPRESSION "最大公约数 6")
    add_test(NAME cli_ast COMMAND daoyu --ast "${CMAKE_CURRENT_SOURCE_DIR}/最大公约数.道")
    set_tests_properties(cli_ast PROPERTIES PASS_REGULAR_EXPRESSION "18:3 调用 主")
    add_test(NAME factorial_default COMMAND daoyu "${CMAKE_CURRENT_SOURCE_DIR}/demo/jiechen.法")
    set_tests_properties(factorial_default PROPERTIES PASS_REGULAR_EXPRESSION "3628800")
    add_test(NAME factorial_argument COMMAND daoyu "${CMAKE_CURRENT_SOURCE_DIR}/demo/jiechen.法" 08)
    set_tests_properties(factorial_argument PROPERTIES PASS_REGULAR_EXPRESSION "40320")
endif()
