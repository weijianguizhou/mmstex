cmake_minimum_required(VERSION 3.16)

project(MMSTex VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

if(NOT WIN32)
    message(FATAL_ERROR "MMSTex is currently a Windows-only application.")
endif()

enable_language(RC)

find_package(Qt5 5.15.2 REQUIRED COMPONENTS Core Gui Widgets Network)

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

set(MMSTEX_APP_SOURCES
    src/app/MainWindow.h
    src/app/MainWindow.cpp
    src/app/Theme.h
    src/app/Theme.cpp
    src/app/SideBar.h
    src/app/SideBar.cpp
    src/editor/TexEditor.h
    src/editor/TexEditor.cpp
    src/editor/TexHighlighter.h
    src/editor/TexHighlighter.cpp
    src/editor/TextFile.h
    src/editor/TextFile.cpp
    src/build/BuildService.h
    src/build/BuildService.cpp
    src/build/LogParser.h
    src/build/LogParser.cpp
    src/build/ProjectSupport.h
    src/build/ProjectSupport.cpp
    src/build/TexEnvironment.h
    src/build/TexEnvironment.cpp
    src/preview/PreviewProtocol.h
    src/preview/PreviewProtocol.cpp
    src/preview/PreviewClient.h
    src/preview/PreviewClient.cpp
    src/preview/PreviewPanel.h
    src/preview/PreviewPanel.cpp
    src/preview/PdfLayout.h
    src/preview/PdfLayout.cpp
    src/preview/PdfPageCache.h
    src/preview/PdfPageCache.cpp
    src/preview/PdfView.h
    src/preview/PdfView.cpp
    src/preview/SyncTex.h
    src/preview/SyncTex.cpp
)

set(MMSTEX_SOURCES
    src/main.cpp
    ${MMSTEX_APP_SOURCES}
    resources/resources.qrc
    resources/app.rc
)

add_executable(MMSTex WIN32 ${MMSTEX_SOURCES})
target_include_directories(MMSTex PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources"
)
target_link_libraries(MMSTex PRIVATE Qt5::Widgets Qt5::Network)
target_compile_definitions(MMSTex PRIVATE MMSTEX_VERSION="${PROJECT_VERSION}")
mmstex_configure_msvc(MMSTex)

if(DEFINED ENV{MMSTEX_POPPLER_PREFIX} AND NOT "$ENV{MMSTEX_POPPLER_PREFIX}" STREQUAL "")
    set(MMSTEX_POPPLER_PREFIX "$ENV{MMSTEX_POPPLER_PREFIX}" CACHE PATH "Poppler prefix (conda-forge Library layout)")
else()
    set(MMSTEX_POPPLER_PREFIX "D:/libs/poppler" CACHE PATH "Poppler prefix (conda-forge Library layout)")
endif()
set(MMSTEX_POPPLER_INCLUDE_DIR "${MMSTEX_POPPLER_PREFIX}/Library/include")
set(MMSTEX_POPPLER_LIBRARY "${MMSTEX_POPPLER_PREFIX}/Library/lib/poppler-cpp.lib")
if(NOT EXISTS "${MMSTEX_POPPLER_INCLUDE_DIR}/poppler/cpp/poppler-document.h")
    message(FATAL_ERROR "Poppler C++ headers not found under ${MMSTEX_POPPLER_INCLUDE_DIR}. Set MMSTEX_POPPLER_PREFIX.")
endif()
if(NOT EXISTS "${MMSTEX_POPPLER_LIBRARY}")
    message(FATAL_ERROR "Poppler C++ import library not found: ${MMSTEX_POPPLER_LIBRARY}. Set MMSTEX_POPPLER_PREFIX.")
endif()

add_library(poppler_cpp STATIC IMPORTED)
set_target_properties(poppler_cpp PROPERTIES
    IMPORTED_LOCATION "${MMSTEX_POPPLER_LIBRARY}"
    INTERFACE_INCLUDE_DIRECTORIES "${MMSTEX_POPPLER_INCLUDE_DIR}"
)

add_executable(MMSTexPreview WIN32
    src/preview/PreviewHelperMain.cpp
    src/preview/PreviewProtocol.h
    src/preview/PreviewProtocol.cpp
)
target_include_directories(MMSTexPreview PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
target_link_libraries(MMSTexPreview PRIVATE Qt5::Core Qt5::Network poppler_cpp)
mmstex_configure_msvc(MMSTexPreview)
add_custom_command(TARGET MMSTexPreview POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_BINARY_DIR}/preview"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_FILE:MMSTexPreview>"
            "${CMAKE_BINARY_DIR}/preview/MMSTexPreview.exe"
)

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

    add_executable(projectsupport_tests
        tests/ProjectSupportTests.cpp
        src/build/ProjectSupport.h
        src/build/ProjectSupport.cpp
    )
    target_include_directories(projectsupport_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(projectsupport_tests PRIVATE Qt5::Core Qt5::Test)
    mmstex_configure_msvc(projectsupport_tests)
    add_test(NAME projectsupport COMMAND projectsupport_tests)

    add_executable(texenvironment_tests
        tests/TexEnvironmentTests.cpp
        src/build/TexEnvironment.h
        src/build/TexEnvironment.cpp
    )
    target_include_directories(texenvironment_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(texenvironment_tests PRIVATE Qt5::Core Qt5::Test)
    mmstex_configure_msvc(texenvironment_tests)
    add_test(NAME texenvironment COMMAND texenvironment_tests)

    add_executable(editor_tests
        tests/EditorTests.cpp
        src/editor/TexEditor.h
        src/editor/TexEditor.cpp
        src/editor/TexHighlighter.h
        src/editor/TexHighlighter.cpp
        src/editor/TextFile.h
        src/editor/TextFile.cpp
    )
    target_include_directories(editor_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(editor_tests PRIVATE Qt5::Widgets Qt5::Test)
    mmstex_configure_msvc(editor_tests)
    add_test(NAME editor COMMAND editor_tests)

    add_executable(preview_tests
        tests/PreviewTests.cpp
        src/preview/PreviewProtocol.h
        src/preview/PreviewProtocol.cpp
        src/preview/PreviewClient.h
        src/preview/PreviewClient.cpp
        src/preview/PdfLayout.h
        src/preview/PdfLayout.cpp
        src/preview/PdfPageCache.h
        src/preview/PdfPageCache.cpp
        src/preview/SyncTex.h
        src/preview/SyncTex.cpp
    )
    target_include_directories(preview_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(preview_tests PRIVATE Qt5::Core Qt5::Gui Qt5::Network Qt5::Test)
    mmstex_configure_msvc(preview_tests)
    add_test(NAME preview COMMAND preview_tests)
    set_tests_properties(preview PROPERTIES
        ENVIRONMENT "MMSTEX_PREVIEW_HELPER=${CMAKE_BINARY_DIR}/preview/MMSTexPreview.exe"
    )

    add_executable(window_tests
        tests/MainWindowTests.cpp
        ${MMSTEX_APP_SOURCES}
        resources/resources.qrc
    )
    target_include_directories(window_tests PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")
    target_link_libraries(window_tests PRIVATE Qt5::Widgets Qt5::Network Qt5::Test)
    mmstex_configure_msvc(window_tests)
    add_test(NAME window COMMAND window_tests)
    set_tests_properties(window PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
    )
endif()

