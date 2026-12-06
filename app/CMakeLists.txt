cmake_minimum_required(VERSION 3.21)

# just a... GRAPHICartist — the native desktop application.
#
# Qt 6 Widgets, C++17, no web runtime. The UI spec and the icon set are compiled
# into the binary as Qt resources, so the executable needs nothing from the
# source tree at run time.

# The version is decade.year+month-increment — see docs/VERSIONING.md. The file
# at the repo root is the only place it is written down; this reads it rather
# than keeping a second copy that can disagree. CMake's own `project(VERSION)`
# takes digits and dots only, so the increment becomes a third component there;
# APP_VERSION is the string a human ever sees.
file(READ ${CMAKE_CURRENT_SOURCE_DIR}/../VERSION APP_VERSION)
string(STRIP "${APP_VERSION}" APP_VERSION)
if(NOT APP_VERSION MATCHES "^([0-9])\\.([0-9])([0-9][0-9])-([0-9][0-9])$")
    message(FATAL_ERROR
        "VERSION is \"${APP_VERSION}\", which is not D.YMM-NN (e.g. 2.611-01).\n"
        "  node tools/version.mjs --check")
endif()
set(APP_VERSION_CMAKE "${CMAKE_MATCH_1}.${CMAKE_MATCH_2}${CMAKE_MATCH_3}.${CMAKE_MATCH_4}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/../VERSION)

project(graphicartist VERSION ${APP_VERSION_CMAKE} LANGUAGES CXX)
message(STATUS "version ${APP_VERSION}")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Widgets Svg PrintSupport Test)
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

file(GLOB ICON_FILES CONFIGURE_DEPENDS ${REPO_ROOT}/assets/icons/*.svg)
# sprite.svg is the whole set as one <symbol> sheet, for the HTML mockups. It
# lives beside the icons but is not one: embedded by the glob it became a
# ~40KB resource under the icon id "sprite", which Icons::exists() then
# answered yes to. tools/lint-icons.mjs has always skipped it by name.
list(FILTER ICON_FILES EXCLUDE REGEX "/sprite\\.svg$")
list(LENGTH ICON_FILES ICON_COUNT)
message(STATUS "embedding ${ICON_COUNT} icons")

# The bundled typefaces (assets/fonts/) and the product banner the Startup
# Assistant wears as its header. Both are compiled in for the same reason the
# icons are: the executable needs nothing from the source tree at run time, and
# a font picker that is 64 families shorter on an installed build would be a
# document that reflows depending on where it was opened.
#
# `node tools/check-fonts.mjs` reads each face's own licence out of its `name`
# table and fails the build on one we may not ship — this glob is the only
# place in the repository where dropping a binary file into a directory ships
# it, so the guard is on the glob rather than in a README.
file(GLOB FONT_FILES CONFIGURE_DEPENDS ${REPO_ROOT}/assets/fonts/*.ttf
                                       ${REPO_ROOT}/assets/fonts/*.otf)
if(NOT FONT_FILES)
    message(FATAL_ERROR "assets/fonts/ is empty — the bundled typefaces are missing.")
endif()
list(LENGTH FONT_FILES FONT_COUNT)
message(STATUS "embedding ${FONT_COUNT} fonts")

# The banner the Startup Assistant wears, and the application icon. The icon is
# compiled in as well as installed into hicolor because the two are read by
# different things: the menu entry and the taskbar look it up in hicolor by
# name, QApplication::setWindowIcon reads this copy, and a build that has not
# been through install.sh has only this one.
set(BRAND_FILES ${REPO_ROOT}/assets/brand/banner.png
                ${REPO_ROOT}/assets/brand/icon.svg)

# The guides Help ▸ opens, built from docs/guide/ by tools/build-guide.mjs.
# A missing one is fatal rather than a Help menu with two items that do
# nothing, which is the state this whole set of files exists to leave behind.
set(HELP_FILES
    ${REPO_ROOT}/assets/help/user-guide.html
    ${REPO_ROOT}/assets/help/quick-start.html)
foreach(f ${HELP_FILES})
    if(NOT EXISTS ${f})
        message(FATAL_ERROR
            "${f} is missing. Run:\n"
            "  node tools/build-guide.mjs")
    endif()
endforeach()
foreach(f ${BRAND_FILES})
    if(NOT EXISTS ${f})
        message(FATAL_ERROR
            "${f} is missing. The banner is a copy of artwork from\n"
            "  just-a-collection-of-apps (tools/check-brand.mjs says which\n"
            "  revision); the icon is rendered by tools/build-app-icon.sh.")
    endif()
endforeach()

# The stylesheet's own glyphs — the chevron a styled drop-down has to supply
# as an image because Qt stops asking the style for one. Generated per theme
# by tools/build-chrome-glyphs.mjs; see the note at the top of app.qss.
file(GLOB CHROME_FILES CONFIGURE_DEPENDS ${REPO_ROOT}/assets/chrome/*.svg)
if(NOT CHROME_FILES)
    message(FATAL_ERROR
        "assets/chrome/ is empty. Run:\n  node tools/build-chrome-glyphs.mjs")
endif()

# The window and everything it is built from. The application and the GUI
# smoke test compile the same list, so the test cannot drift onto a different
# copy of the code than the one that ships.
set(APP_SOURCES
    src/Version.h
    src/Tokens.h src/Tokens.cpp
    src/ModernStyle.h src/ModernStyle.cpp
    src/Migrate.h src/Migrate.cpp
    src/Prefs.h src/Prefs.cpp
    src/SuiteTheme.h src/SuiteTheme.cpp
    src/Recent.h src/Recent.cpp
    src/Session.h src/Session.cpp
    src/Templates.h src/Templates.cpp
    src/Fonts.h src/Fonts.cpp
    src/Help.h src/Help.cpp
    src/IconLoader.h src/IconLoader.cpp
    src/UiSpec.h src/UiSpec.cpp
    src/Controls.h src/Controls.cpp
    src/ColourWidgets.h src/ColourWidgets.cpp
    src/DocWidgets.h src/DocWidgets.cpp
    src/AnimWidgets.h src/AnimWidgets.cpp
    src/ContextBar.h src/ContextBar.cpp
    src/Studios.h src/Studios.cpp
    src/FxDialog.h src/FxDialog.cpp
    src/ContourDialog.h src/ContourDialog.cpp
    src/RoughenDialog.h src/RoughenDialog.cpp
    src/DrawingScaleDialog.h src/DrawingScaleDialog.cpp
    src/PrintUi.h src/PrintUi.cpp
    src/PrefsDialog.h src/PrefsDialog.cpp
    src/StartScreen.h src/StartScreen.cpp
    src/ExportUi.h src/ExportUi.cpp
    src/geom/Geom.h src/geom/Geom.cpp
    src/doc/Effects.h src/doc/Effects.cpp
    src/doc/Doc.h src/doc/Doc.cpp
    src/doc/Anim.h src/doc/Anim.cpp
    src/doc/Blend.h src/doc/Blend.cpp
    src/doc/Warp.h src/doc/Warp.cpp
    src/doc/Styles.h src/doc/Styles.cpp
    src/doc/Stencils.h src/doc/Stencils.cpp
    src/doc/Brushes.h src/doc/Brushes.cpp
    src/doc/Curve.h src/doc/Curve.cpp
    src/doc/Raster.h src/doc/Raster.cpp
    src/doc/Trace.h src/doc/Trace.cpp
    src/doc/TextLayout.h src/doc/TextLayout.cpp
    src/doc/Shapes.h src/doc/Shapes.cpp
    src/doc/Editor.h src/doc/Editor.cpp
    src/render/Viewport.h src/render/Viewport.cpp
    src/render/Scene.h src/render/Scene.cpp
    src/render/Arrows.h src/render/Arrows.cpp
    src/render/Handles.h src/render/Handles.cpp
    src/render/Snapping.h src/render/Snapping.cpp
    src/io/Zip.h src/io/Zip.cpp
    src/io/Jai.h src/io/Jai.cpp
    src/io/Recovery.h src/io/Recovery.cpp
    src/io/Gif.h src/io/Gif.cpp
    src/io/AnimExport.h src/io/AnimExport.cpp
    src/io/Svg.h src/io/Svg.cpp
    src/io/DrawPlus.h src/io/DrawPlus.cpp
    src/io/Print.h src/io/Print.cpp
    src/io/Eps.h src/io/Eps.cpp
    src/io/Picture.h src/io/Picture.cpp
    src/io/ExportCommand.h src/io/ExportCommand.cpp
    src/CanvasView.h src/CanvasView.cpp
    src/PanelHost.h
    src/Workspace.h src/Workspace.cpp
    src/StudioDock.h src/StudioDock.cpp
    src/BottomDock.h src/BottomDock.cpp
    src/Panels.h src/Panels.cpp
    src/MainWindow.h src/MainWindow.cpp)

# The spec, the icons and the stylesheet are compiled in, so a target that has
# the sources but not the resources would fail at run time rather than at link.
function(graphicartist_add_resources target)
    qt_add_resources(${target} "spec"
        PREFIX "/"
        BASE ${REPO_ROOT}
        FILES ${SPEC_FILES})
    qt_add_resources(${target} "icons"
        PREFIX "/"
        BASE ${REPO_ROOT}
        FILES ${ICON_FILES})
    qt_add_resources(${target} "chrome"
        PREFIX "/"
        BASE ${REPO_ROOT}
        FILES ${CHROME_FILES})
    qt_add_resources(${target} "brand"
        PREFIX "/"
        BASE ${REPO_ROOT}
        FILES ${BRAND_FILES})
    qt_add_resources(${target} "help"
        PREFIX "/"
        BASE ${REPO_ROOT}
        FILES ${HELP_FILES})
    # BIG_RESOURCES, unlike the four above: 11MB of font data compiled as a C++
    # array is minutes of compiler time per target, and rcc's binary payload
    # linked as an object is seconds. The fonts are the only resource here big
    # enough for the difference to matter.
    #
    # The name carries the target, which the others do not need to. A
    # BIG_RESOURCES pass writes `.qt/rcc/qrc_<name>.o` into the build directory
    # without the target in the path, so three targets sharing the name
    # "fonts" is three custom rules for one output file and CMake refuses to
    # generate at all.
    qt_add_resources(${target} "fonts-${target}"
        BIG_RESOURCES
        PREFIX "/"
        BASE ${REPO_ROOT}
        FILES ${FONT_FILES})
    # The pass-1 code rcc generates is compiled by an object library Qt makes
    # for us, and Qt makes it a plain one: no position-independent code, while
    # the executable it is linked into is a position-independent one. The
    # reference it holds to QtCore's `qt_resourceFeatureZstd` then has to be
    # resolved by copying that symbol into our .bss, which GNU ld cannot do
    # because QtCore declares it protected — the link fails outright. PIC
    # resolves the same reference through the GOT and the copy never arises.
    set_target_properties(${target}_fonts-${target}_obj
        PROPERTIES POSITION_INDEPENDENT_CODE TRUE)
    qt_add_resources(${target} "style"
        PREFIX "/app"
        BASE ${CMAKE_CURRENT_SOURCE_DIR}/resources
        FILES resources/app.qss)
    target_include_directories(${target} PRIVATE src)
    target_compile_definitions(${target} PRIVATE APP_VERSION="${APP_VERSION}")
endfunction()

qt_add_executable(graphicartist src/main.cpp ${APP_SOURCES})
graphicartist_add_resources(graphicartist)
target_link_libraries(graphicartist PRIVATE Qt6::Widgets Qt6::Svg Qt6::PrintSupport)

qt_add_executable(tst_shell tests/tst_shell.cpp ${APP_SOURCES})
graphicartist_add_resources(tst_shell)
target_link_libraries(tst_shell PRIVATE Qt6::Widgets Qt6::Svg Qt6::PrintSupport Qt6::Test)

# The engine — geometry, the document model, undo, hit-testing and the file
# formats — with no window involved.
qt_add_executable(tst_engine tests/tst_engine.cpp ${APP_SOURCES})
graphicartist_add_resources(tst_engine)
target_link_libraries(tst_engine PRIVATE Qt6::Widgets Qt6::Svg Qt6::PrintSupport Qt6::Test)

# No display on a build machine, so the tests render offscreen.
add_test(NAME engine COMMAND tst_engine)
add_test(NAME shell COMMAND tst_shell)
set_tests_properties(engine shell PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Is this tree one that carries `main`? FIRST, before a single file is copied.
# `install.sh` asks the same question, but `cmake --install` is the other way
# this binary reaches a prefix and it overwrites the same `bin/graphicartist`,
# so a guard on only one of the two is not a guard. On 6 December an install
# from a tree without 858d49c took JAN-337's centred page off Jan's machine
# with no error anywhere (JAN-368).
#
# The guard is a shell script rather than CMake because it is one file shared
# by the three code bases that install here, byte for byte, and `install.sh`
# sources that same one. `INSTALL_SOURCE_GUARD_FORCE=1 cmake --install ...` is
# the escape, because there is no `--force` to pass through this path.
#
# Status 1 is a refusal and must stop the install. Anything else — no bash, the
# script missing from a stripped source tree — is a warning: a guard that
# cannot run is not grounds for refusing to install software.
# The payload directory is handed over as well, so the guard can ask the
# question `main` cannot: does this tree carry the commit already installed
# there? Two sibling branches each a single commit ahead of `main` both satisfy
# the ancestry check and neither carries the other, so only the stamp beside
# the installed files can tell them apart (JAN-412).
#
# Empty for a DESTDIR build, deliberately: that path stages a package, the
# staging directory is not what is installed on this machine, and guarding
# against it would be guarding against nothing. The guard drops an empty
# payload argument and asks the `main` question alone.
install(CODE "
if(DEFINED ENV{DESTDIR})
    set(isg_payload \"\")
else()
    set(isg_payload \"\${CMAKE_INSTALL_PREFIX}/share/graphicartist\")
endif()
execute_process(
    COMMAND bash \"${REPO_ROOT}/tools/install-source-guard.sh\"
            --guard \"${REPO_ROOT}\" \"\${isg_payload}\"
    RESULT_VARIABLE guard_status)
if(guard_status EQUAL 1)
    message(FATAL_ERROR \"refusing to install: see above, or set INSTALL_SOURCE_GUARD_FORCE=1 to install this tree deliberately\")
elseif(NOT guard_status EQUAL 0)
    message(WARNING \"could not run tools/install-source-guard.sh (\${guard_status}); installing without checking this tree against main\")
endif()
")

install(TARGETS graphicartist RUNTIME DESTINATION bin)

# The fonts are inside the binary, but their licences have to be readable
# without one: OFL-1.1 §2 requires the notice to travel with the faces, and a
# notice that only exists in a resource nobody can open does not travel.
install(FILES ${REPO_ROOT}/assets/fonts/README.txt
        DESTINATION share/doc/graphicartist
        RENAME bundled-fonts.txt)

# The stamp goes in `share/graphicartist` because that is the DATA directory
# `install.sh` writes ($XDG_DATA_HOME/graphicartist) and therefore the one
# `install.sh --check` reads it back from. Nothing else on this path puts a
# file there — the binary goes to `bin` and the font notice to
# `share/doc/graphicartist` — and `install_source_record` is a deliberate
# no-op when the payload directory does not exist, because an application
# directory copied out on its own is a real way to install this software. So
# the directory is created here, or the stamp below would succeed and write
# nothing.
install(DIRECTORY DESTINATION share/graphicartist)

# Last: the commit these files came from, written into the payload so that
# "which of the six worktrees is this?" has an answer on the machine rather
# than only in the checkout that produced it.
#
# A DESTDIR build is stamped too, deliberately: the package then carries the
# commit it was built from, which is the same question one step removed.
install(CODE "
execute_process(
    COMMAND bash \"${REPO_ROOT}/tools/install-source-guard.sh\"
            --record \"${REPO_ROOT}\"
            \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/share/graphicartist\")
")
