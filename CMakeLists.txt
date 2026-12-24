cmake_minimum_required(VERSION 3.14)
# Size-optimize Release builds by default (CUI recommends -Os for small apps).
# An explicit -DCMAKE_C_FLAGS_RELEASE on the command line still wins.
if(NOT DEFINED CMAKE_C_FLAGS_RELEASE)
    set(CMAKE_C_FLAGS_RELEASE "-Os -DNDEBUG" CACHE STRING "Flags used by the C compiler during Release builds.")
endif()
project(cuiviewer C)

include(CTest)
enable_testing()
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)
if(MSVC)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
endif()

if(NOT DEFINED CUI_PLATFORM OR CUI_PLATFORM STREQUAL "" OR CUI_PLATFORM STREQUAL "auto")
    if(APPLE)
        set(CUI_PLATFORM "cocoa" CACHE STRING "Window backend" FORCE)
    elseif(WIN32)
        set(CUI_PLATFORM "win32" CACHE STRING "Window backend" FORCE)
    else()
        set(CUI_PLATFORM "glfw" CACHE STRING "Window backend" FORCE)
    endif()
endif()
message(STATUS "CUI_PLATFORM: ${CUI_PLATFORM}")

if(CUI_PLATFORM STREQUAL "glfw")
    find_package(glfw3 QUIET)
    if(NOT glfw3_FOUND)
        message(FATAL_ERROR "glfw3 not found. Install it or use x11/sdl2.")
    endif()
endif()

add_subdirectory(vendor/CUI)

# Optional PDF support via MuPDF (on by default).
option(WITH_PDF "Enable PDF viewing support via MuPDF" ON)
set(HAVE_MUPDF 0)
if(WITH_PDF)
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(MUPDF QUIET mupdf)
    endif()
    if(MUPDF_FOUND)
        set(HAVE_MUPDF 1)
    else()
        message(WARNING "MuPDF not found; building without PDF support")
    endif()
endif()

add_executable(cuiviewer
    source-frontend/main.c
    src/cli.c
    src/settings.c
    src/thumbnails.c
    src/pdf_viewer.c
    src/i18n.c
    src/lang/en.c
    src/lang/de.c
    src/lang/es.c
    src/lang/fr.c
    src/lang/it.c
    src/lang/pt.c
)
target_include_directories(cuiviewer PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
    ${CMAKE_CURRENT_SOURCE_DIR}/vendor/CUI/third_party
    ${MUPDF_INCLUDE_DIRS}
)
target_compile_definitions(cuiviewer PRIVATE
    $<$<BOOL:${HAVE_MUPDF}>:HAVE_MUPDF=1>
)
target_link_libraries(cuiviewer PRIVATE cui::cui ${MUPDF_LIBRARIES})
if(MUPDF_LIBRARY_DIRS)
    target_link_directories(cuiviewer PRIVATE ${MUPDF_LIBRARY_DIRS})
endif()

if(UNIX AND NOT APPLE)
    target_link_libraries(cuiviewer PRIVATE m)
endif()

# Let the linker drop unused CUI components and strip symbols from release
# builds: -ffunction-sections/-fdata-sections on our sources match how the
# cui target is compiled, and cui_app_target() adds -Wl,--gc-sections
# (-Wl,-dead_strip on macOS, /OPT:REF /OPT:ICF with MSVC, -flto on MinGW).
if(MSVC)
    target_compile_options(cuiviewer PRIVATE /Gy /Gw)
elseif(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(cuiviewer PRIVATE -ffunction-sections -fdata-sections)
    target_link_options(cuiviewer PRIVATE $<$<CONFIG:Release,MinSizeRel>:-s>)
endif()
cui_app_target(cuiviewer)

install(TARGETS cuiviewer RUNTIME DESTINATION bin)

if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_settings.c)
    add_executable(cuiviewer_test_settings
        tests/test_settings.c
        src/settings.c
    )
    target_include_directories(cuiviewer_test_settings PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    if(UNIX AND NOT APPLE)
        target_link_libraries(cuiviewer_test_settings PRIVATE m)
    endif()
    add_test(NAME settings COMMAND cuiviewer_test_settings)
endif()

if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_i18n.c)
    add_executable(cuiviewer_test_i18n
        tests/test_i18n.c
        src/i18n.c
        src/lang/en.c
        src/lang/de.c
        src/lang/es.c
        src/lang/fr.c
        src/lang/it.c
        src/lang/pt.c
    )
    target_include_directories(cuiviewer_test_i18n PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    add_test(NAME i18n COMMAND cuiviewer_test_i18n)
endif()

if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_thumbnails.c)
    add_executable(cuiviewer_test_thumbnails
        tests/test_thumbnails.c
        src/thumbnails.c
    )
    target_include_directories(cuiviewer_test_thumbnails PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${CMAKE_CURRENT_SOURCE_DIR}/vendor/CUI/third_party
    )
    if(UNIX AND NOT APPLE)
        target_link_libraries(cuiviewer_test_thumbnails PRIVATE m)
    endif()
    add_test(NAME thumbnails COMMAND cuiviewer_test_thumbnails)
endif()

if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_cli.c)
    add_executable(cuiviewer_test_cli
        tests/test_cli.c
        src/cli.c
    )
    target_include_directories(cuiviewer_test_cli PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
    )
    if(UNIX AND NOT APPLE)
        target_link_libraries(cuiviewer_test_cli PRIVATE m)
    endif()
    add_test(NAME cli COMMAND cuiviewer_test_cli)
endif()

# Smoke tests for CLI
add_test(NAME cli_help COMMAND cuiviewer --help)
add_test(NAME cli_version COMMAND cuiviewer --version)