cmake_minimum_required(VERSION 3.21)
project(illustration VERSION 0.1.0 LANGUAGES CXX)

# just a... ILLUSTRATION — the native desktop application.
#
# Qt 6 Widgets, C++17, no web runtime. The UI spec and the icon set are compiled
# into the binary as Qt resources, so the executable needs nothing from the
# source tree at run time.

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Widgets Svg Test)
qt_standard_project_setup()
enable_testing()

set(REPO_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)

set(SPEC_FILES
    ${REPO_ROOT}/spec/ui-spec.json
    ${REPO_ROOT}/spec/tokens.json
    ${REPO_ROOT}/data/control-icons.json)

foreach(f ${SPEC_FILES})
    if(NOT EXISTS ${f})
        message(FATAL_ERROR
            "${f} is missing. Run the spec build first:\n"
            "  node tools/build-ui-spec.mjs && node tools/build-tokens.mjs")
    endif()
endforeach()

file(GLOB ICON_FILES ${REPO_ROOT}/assets/icons/*.svg)
list(LENGTH ICON_FILES ICON_COUNT)
message(STATUS "embedding ${ICON_COUNT} icons")

# The window and everything it is built from. The application and the GUI
# smoke test compile the same list, so the test cannot drift onto a different
# copy of the code than the one that ships.
set(APP_SOURCES
    src/Tokens.h src/Tokens.cpp
    src/IconLoader.h src/IconLoader.cpp
    src/UiSpec.h src/UiSpec.cpp
    src/Controls.h src/Controls.cpp
    src/CanvasView.h src/CanvasView.cpp
    src/StudioDock.h src/StudioDock.cpp
    src/MainWindow.h src/MainWindow.cpp)

# The spec, the icons and the stylesheet are compiled in, so a target that has
# the sources but not the resources would fail at run time rather than at link.
function(illustration_add_resources target)
    qt_add_resources(${target} "spec"
        PREFIX "/"
        BASE ${REPO_ROOT}
        FILES ${SPEC_FILES})
    qt_add_resources(${target} "icons"
        PREFIX "/"
        BASE ${REPO_ROOT}
        FILES ${ICON_FILES})
    qt_add_resources(${target} "style"
        PREFIX "/app"
        BASE ${CMAKE_CURRENT_SOURCE_DIR}/resources
        FILES resources/app.qss)
    target_include_directories(${target} PRIVATE src)
endfunction()

qt_add_executable(illustration src/main.cpp ${APP_SOURCES})
illustration_add_resources(illustration)
target_link_libraries(illustration PRIVATE Qt6::Widgets Qt6::Svg)

qt_add_executable(tst_shell tests/tst_shell.cpp ${APP_SOURCES})
illustration_add_resources(tst_shell)
target_link_libraries(tst_shell PRIVATE Qt6::Widgets Qt6::Svg Qt6::Test)

# No display on a build machine, so the test renders offscreen.
add_test(NAME shell COMMAND tst_shell)
set_tests_properties(shell PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

install(TARGETS illustration RUNTIME DESTINATION bin)
