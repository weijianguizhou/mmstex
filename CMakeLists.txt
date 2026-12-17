cmake_minimum_required(VERSION 3.16)

project(MMSTex VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)

if(NOT WIN32)
    message(FATAL_ERROR "MMSTex is currently a Windows-only application.")
endif()

find_package(Qt5 5.15.2 REQUIRED COMPONENTS Core Gui Widgets)

set(MMSTEX_COMPAT_HEADER "${CMAKE_CURRENT_SOURCE_DIR}/compat/msvc_stdext.h")

function(mmstex_configure_msvc target)
    if(MSVC)
        # /utf-8 is required for the UTF-8 source files and Chinese UI strings.
        target_compile_options(${target} PRIVATE
            /W4
            /permissive-
            /utf-8
            /Zc:__cplusplus
        )
        # Qt 5.15.2 + MSVC 14.52 compatibility. Applies only to this project.
        if(MSVC_VERSION GREATER_EQUAL 1950)
            target_compile_options(${target} PRIVATE "/FI${MMSTEX_COMPAT_HEADER}")
        endif()
    endif()
    target_compile_definitions(${target} PRIVATE
        NOMINMAX
        WIN32_LEAN_AND_MEAN
        UNICODE
        _UNICODE
    )
endfunction()

set(MMSTEX_SOURCES
    src/main.cpp
    src/app/MainWindow.h
    src/app/MainWindow.cpp
    src/editor/TexEditor.h
    src/editor/TexEditor.cpp
    src/editor/TexHighlighter.h
    src/editor/TexHighlighter.cpp
    src/build/BuildService.h
    src/build/BuildService.cpp
    src/build/LogParser.h
    src/build/LogParser.cpp
)

add_executable(MMSTex WIN32 ${MMSTEX_SOURCES})
target_include_directories(MMSTex PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(MMSTex PRIVATE Qt5::Widgets)
target_compile_definitions(MMSTex PRIVATE MMSTEX_VERSION="${PROJECT_VERSION}")
mmstex_configure_msvc(MMSTex)

include(CTest)
if(BUILD_TESTING)
    find_package(Qt5 5.15.2 REQUIRED COMPONENTS Test)

    add_executable(logparser_tests
        tests/LogParserTests.cpp
        src/build/LogParser.h
        src/build/LogParser.cpp
    )
    target_include_directories(logparser_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(logparser_tests PRIVATE Qt5::Core Qt5::Test)
    mmstex_configure_msvc(logparser_tests)
    add_test(NAME logparser COMMAND logparser_tests)

    add_executable(buildservice_tests
        tests/BuildServiceTests.cpp
        src/build/BuildService.h
        src/build/BuildService.cpp
        src/build/LogParser.h
        src/build/LogParser.cpp
    )
    target_include_directories(buildservice_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(buildservice_tests PRIVATE Qt5::Core Qt5::Test)
    mmstex_configure_msvc(buildservice_tests)
    add_test(NAME buildservice COMMAND buildservice_tests)
endif()

