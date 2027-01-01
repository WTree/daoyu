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
find_package(Threads REQUIRED)
add_library(daoyu_runtime STATIC
    src/runtime/interpreter.cpp
    src/runtime/integer_program.cpp
    src/runtime/module.cpp
    src/runtime/module_v2.cpp
    src/runtime/tasks.cpp
    src/runtime/value.cpp
)
add_library(daoyu::runtime ALIAS daoyu_runtime)
target_link_libraries(daoyu_runtime PUBLIC daoyu::syntax Boost::headers PRIVATE Threads::Threads ${CMAKE_DL_LIBS})

add_subdirectory(src/plugin)

if(BUILD_TESTING)
    add_executable(runtime_tests tests/runtime.cpp)
    target_link_libraries(runtime_tests PRIVATE daoyu::runtime)
    add_test(NAME runtime COMMAND runtime_tests)
    if(UNIX)
        add_library(test_plugin SHARED tests/modules/plugin.cpp)
        target_include_directories(test_plugin PRIVATE include)
        set_target_properties(test_plugin PROPERTIES PREFIX "" OUTPUT_NAME "示例")
        add_executable(module_tests tests/modules.cpp)
        target_link_libraries(module_tests PRIVATE daoyu::runtime)
        add_dependencies(module_tests test_plugin)
        add_test(NAME modules COMMAND module_tests
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/modules" "$<TARGET_FILE_DIR:test_plugin>")
    endif()
endif()

if(NOT DAOYU_BUILD_STDLIB)
    return()
endif()

find_package(CURL 7.62 REQUIRED)
find_path(PCRE2_INCLUDE_DIR pcre2.h)
find_library(PCRE2_LIBRARY NAMES pcre2-8)
if(NOT PCRE2_INCLUDE_DIR OR NOT PCRE2_LIBRARY)
    message(FATAL_ERROR "道语标准库需要 PCRE2 8 位开发库（macOS: brew install pcre2，Debian/Ubuntu: libpcre2-dev）")
endif()
add_library(daoyu_stdlib STATIC
    src/stdlib/math.cpp
    src/stdlib/json.cpp
    src/stdlib/regex.cpp
    src/stdlib/builtins.cpp
    src/stdlib/command.cpp
    src/stdlib/data.cpp
    src/stdlib/read_content.cpp
    src/stdlib/store.cpp
)
add_library(daoyu::stdlib ALIAS daoyu_stdlib)
target_include_directories(daoyu_stdlib PRIVATE ${PCRE2_INCLUDE_DIR})
target_link_libraries(daoyu_stdlib PUBLIC daoyu::runtime PRIVATE CURL::libcurl ${PCRE2_LIBRARY})

add_executable(daoyu src/cli/main.cpp)
target_link_libraries(daoyu PRIVATE daoyu::stdlib)
if(UNIX)
    target_sources(daoyu PRIVATE src/cli/http_server.cpp src/cli/http_files.cpp)
    target_link_libraries(daoyu PRIVATE Threads::Threads)
    target_compile_definitions(daoyu PRIVATE DAOYU_HTTP_SERVER)
endif()

if(BUILD_TESTING)
    add_executable(stdlib_tests tests/stdlib.cpp)
    target_link_libraries(stdlib_tests PRIVATE daoyu::stdlib)
    add_test(NAME stdlib COMMAND stdlib_tests)
    add_test(NAME score_report COMMAND ${CMAKE_COMMAND}
        "-DINTERPRETER=$<TARGET_FILE:daoyu>" "-DSCRIPT=${CMAKE_CURRENT_SOURCE_DIR}/demo/成绩.法"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/scores.cmake")
    set_tests_properties(stdlib PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME cli_run COMMAND daoyu "${CMAKE_CURRENT_SOURCE_DIR}/最大公约数.法")
    set_tests_properties(cli_run PROPERTIES PASS_REGULAR_EXPRESSION "最大公约数 6")
    add_test(NAME cli_ast COMMAND daoyu --ast "${CMAKE_CURRENT_SOURCE_DIR}/最大公约数.道")
    set_tests_properties(cli_ast PROPERTIES PASS_REGULAR_EXPRESSION "18:3 调用 主")
    add_test(NAME factorial_default COMMAND daoyu "${CMAKE_CURRENT_SOURCE_DIR}/demo/jiechen.法")
    set_tests_properties(factorial_default PROPERTIES PASS_REGULAR_EXPRESSION "3628800")
    add_test(NAME factorial_argument COMMAND daoyu "${CMAKE_CURRENT_SOURCE_DIR}/demo/jiechen.法" 08)
    set_tests_properties(factorial_argument PROPERTIES PASS_REGULAR_EXPRESSION "40320")
    if(UNIX)
        add_test(NAME cli_modules COMMAND daoyu "${CMAKE_CURRENT_SOURCE_DIR}/demo/模块.法")
        set_tests_properties(cli_modules PROPERTIES PASS_REGULAR_EXPRESSION "结果 5\n命令已执行\n捕获的文本")
    endif()
endif()
