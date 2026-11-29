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

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Widgets Svg)
qt_standard_project_setup()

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

qt_add_executable(illustration
    src/main.cpp
    src/Tokens.h src/Tokens.cpp
    src/IconLoader.h src/IconLoader.cpp
    src/UiSpec.h src/UiSpec.cpp
    src/Controls.h src/Controls.cpp
    src/CanvasView.h src/CanvasView.cpp
    src/StudioDock.h src/StudioDock.cpp
    src/MainWindow.h src/MainWindow.cpp)

qt_add_resources(illustration "spec"
    PREFIX "/"
    BASE ${REPO_ROOT}
    FILES ${SPEC_FILES})

qt_add_resources(illustration "icons"
    PREFIX "/"
    BASE ${REPO_ROOT}
    FILES ${ICON_FILES})

qt_add_resources(illustration "style"
    PREFIX "/app"
    BASE ${CMAKE_CURRENT_SOURCE_DIR}/resources
    FILES resources/app.qss)

target_include_directories(illustration PRIVATE src)
target_link_libraries(illustration PRIVATE Qt6::Widgets Qt6::Svg)

install(TARGETS illustration RUNTIME DESTINATION bin)
