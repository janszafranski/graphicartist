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
# The same split, named, for the packaging section at the bottom of this file:
# `2.612-01` is upstream `2.612` with revision `01` in Debian's scheme. Captured
# here rather than there because CMAKE_MATCH_* is clobbered by the next regex
# anything in this file runs.
set(APP_VERSION_UPSTREAM "${CMAKE_MATCH_1}.${CMAKE_MATCH_2}${CMAKE_MATCH_3}")
set(APP_VERSION_RELEASE "${CMAKE_MATCH_4}")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/../VERSION)

project(graphicartist VERSION ${APP_VERSION_CMAKE} LANGUAGES CXX)
message(STATUS "version ${APP_VERSION}")

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# A configure that names no build type gets RelWithDebInfo, which is what
# `tools/run-app.sh:343` asks for explicitly. RelWithDebInfo and not Release,
# because that is the one the development entry point uses and so the one every
# figure in the suite was measured against; `tools/packaging/build.sh:32` asks
# for Release and keeps on asking for it, which is right for a shipped build and
# is not what an unspecified local configure should silently become.
#
# CMake's own default for an unset CMAKE_BUILD_TYPE is **no optimizer flag at
# all** — not Debug, which at least says so in the cache, but an empty string
# that compiles the whole application at -O0 while reporting nothing unusual.
# The suite then measures that build against budgets that were set on an
# optimized one, and the fastest way to find out is a timing case going red.
# `aTwentyNodeFlowchartStaysJoinedWhileItIsDragged`, measured in one worktree at
# one commit with one source file and nothing differing but this setting, reads
# **2385ms** against its 2000ms budget unset and **275ms** at RelWithDebInfo.
# That is 8.7x, and a figure 8.7x the real cost lands 2-3% over a budget with
# 7.3x of headroom and reads as a regression in connector re-routing (JAN-836).
# The same trap is under every other wall-clock budget in `tst_engine` and
# `tst_shell`; this one is simply the tightest and so the first to fall over.
#
# Not a FATAL_ERROR on the unset case, because `cmake -S app -B app/build` is a
# reasonable thing to type and refusing it would help nobody. A default that
# matches the development entry point is what makes the bare command correct
# instead of quietly wrong. An explicit -DCMAKE_BUILD_TYPE=Debug is still
# honoured; the budgets defend themselves against that one (see tst_engine).
#
# FORCE because a build dir that was already configured the bare way holds
# `CMAKE_BUILD_TYPE:STRING=` — an entry that exists and is empty — and a plain
# `set(... CACHE ...)` will not replace one that exists. Without FORCE the
# existing -O0 trees would stay -O0 through every reconfigure, which is the only
# kind of tree this is for. A -D on the command line is read before this runs,
# so the branch is not taken at all and FORCE never sees it.
get_property(_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(NOT _multi_config AND NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING
        "Build type; RelWithDebInfo unless you say otherwise" FORCE)
    message(STATUS "no build type given, defaulting to ${CMAKE_BUILD_TYPE}")
endif()

# 6.8 and not 6.5: QPdfWriter's colour model is what writes the CMYK PDF
# profiles (FORMATS §22.7), and it arrived in 6.8. Nothing else here needs it.
#
# Qt6::Pdf is the **placed** half of PDF import (FORMATS §39.3): it renders a
# page we cannot carry as geometry. Required and not optional, because an
# importer that is quietly absent on somebody's build is the "shortfall nobody
# can count" docs/FEATURE-PARITY.md was corrected for — a page that should have
# been placed would come in short with no way to tell that from a page that had
# nothing else on it.
find_package(Qt6 6.8 REQUIRED COMPONENTS Core Gui Widgets Network Svg Pdf PrintSupport Test)
qt_standard_project_setup()
enable_testing()

set(REPO_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)

set(SPEC_FILES
    ${REPO_ROOT}/spec/ui-spec.json
    ${REPO_ROOT}/spec/tokens.json
    ${REPO_ROOT}/spec/glass-tokens.json
    ${REPO_ROOT}/data/control-icons.json
    ${REPO_ROOT}/data/control-hints.json)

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

# How-To's pictures (JAN-1005): one per step that has one, light and dark,
# taken from the real window by tools/howto-shots.sh. Not fatal when missing —
# the script needs a built application to take them with — but tst_shell's
# everyHowToPictureIsThereAndNoneIsLeftOver fails on a missing or orphaned one.
file(GLOB HOWTO_FILES CONFIGURE_DEPENDS ${REPO_ROOT}/assets/howto/*.png)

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
    src/Shortcuts.h src/Shortcuts.cpp
    src/Templates.h src/Templates.cpp
    src/Fonts.h src/Fonts.cpp
    src/Help.h src/Help.cpp
    src/HowTo.h src/HowTo.cpp
    src/PaintCanvas.h src/PaintCanvas.cpp
    src/IconLoader.h src/IconLoader.cpp
    src/UiSpec.h src/UiSpec.cpp
    src/Controls.h src/Controls.cpp
    src/ToolFlyout.h src/ToolFlyout.cpp
    src/ColourWidgets.h src/ColourWidgets.cpp
    src/DocWidgets.h src/DocWidgets.cpp
    src/AnimWidgets.h src/AnimWidgets.cpp
    src/ContextBar.h src/ContextBar.cpp
    src/Studios.h src/Studios.cpp
    src/FxDialog.h src/FxDialog.cpp
    src/ContourDialog.h src/ContourDialog.cpp
    src/RoughenDialog.h src/RoughenDialog.cpp
    src/BrushDialog.h src/BrushDialog.cpp
    src/DrawingScaleDialog.h src/DrawingScaleDialog.cpp
    src/GridSpacingDialog.h src/GridSpacingDialog.cpp
    src/PageManagerDialog.h src/PageManagerDialog.cpp
    src/ShortcutsDialog.h src/ShortcutsDialog.cpp
    src/PrintUi.h src/PrintUi.cpp
    src/PrefsDialog.h src/PrefsDialog.cpp
    src/StartScreen.h src/StartScreen.cpp
    src/ExportUi.h src/ExportUi.cpp
    src/geom/Geom.h src/geom/Geom.cpp
    src/doc/Effects.h src/doc/Effects.cpp
    src/doc/Doc.h src/doc/Doc.cpp
    src/doc/Anim.h src/doc/Anim.cpp
    src/doc/Blend.h src/doc/Blend.cpp
    src/doc/Replicate.h src/doc/Replicate.cpp
    src/doc/Warp.h src/doc/Warp.cpp
    src/doc/Styles.h src/doc/Styles.cpp
    src/doc/Stencils.h src/doc/Stencils.cpp
    src/doc/Brushes.h src/doc/Brushes.cpp
    src/doc/Patterns.h src/doc/Patterns.cpp
    src/doc/Textures.h src/doc/Textures.cpp
    src/doc/Pressure.h src/doc/Pressure.cpp
    src/doc/Doubles.h src/doc/Doubles.cpp
    src/doc/Gallery.h src/doc/Gallery.cpp
    src/doc/Curve.h src/doc/Curve.cpp
    src/doc/ShapeBuild.h src/doc/ShapeBuild.cpp
    src/doc/Raster.h src/doc/Raster.cpp
    src/doc/Trace.h src/doc/Trace.cpp
    src/doc/OpenType.h src/doc/OpenType.cpp
    src/doc/TextLayout.h src/doc/TextLayout.cpp
    src/doc/Shapes.h src/doc/Shapes.cpp
    src/doc/Measure.h src/doc/Measure.cpp
    src/doc/Editor.h src/doc/Editor.cpp
    src/render/Viewport.h src/render/Viewport.cpp
    src/render/Scene.h src/render/Scene.cpp
    src/render/Composite.h src/render/Composite.cpp
    src/render/Arrows.h src/render/Arrows.cpp
    src/render/Handles.h src/render/Handles.cpp
    src/render/Snapping.h src/render/Snapping.cpp
    src/render/Flood.h src/render/Flood.cpp
    src/io/Zip.h src/io/Zip.cpp
    src/io/Jai.h src/io/Jai.cpp
    src/io/Recovery.h src/io/Recovery.cpp
    src/io/Gif.h src/io/Gif.cpp
    src/io/AnimExport.h src/io/AnimExport.cpp
    src/io/Svg.h src/io/Svg.cpp
    src/io/DrawPlus.h src/io/DrawPlus.cpp
    src/io/Print.h src/io/Print.cpp
    src/io/PageStream.h src/io/PageStream.cpp
    src/io/Pdf.h src/io/Pdf.cpp
    src/io/Eps.h src/io/Eps.cpp
    src/io/Picture.h src/io/Picture.cpp
    src/io/ExportCommand.h src/io/ExportCommand.cpp
    src/CanvasView.h src/CanvasView.cpp
    src/PanelHost.h
    src/Workspace.h src/Workspace.cpp
    src/UiState.h src/UiState.cpp
    src/StudioDock.h src/StudioDock.cpp
    src/BottomDock.h src/BottomDock.cpp
    src/Panels.h src/Panels.cpp
    src/MainWindow.h src/MainWindow.cpp
    src/HowToShots.cpp
    src/Glass.h src/Glass.cpp
    src/GlassWindows.h)

# Glass on Windows (JAN-1137, as PAGEdesigner's JAN-1136): Mica behind the
# window through DWM, and the Transparency effects setting through C++/WinRT,
# whose headers come with the Windows SDK and which links against
# WindowsApp.lib. The only glass source built on one system and not the other.
# C++/WinRT under C++17 includes <experimental/coroutine>, which MSVC refuses
# (STL1011); under C++20 it uses <coroutine>. This one file only.
if(WIN32)
    list(APPEND APP_SOURCES src/GlassWindows.cpp)
    set_source_files_properties(src/GlassWindows.cpp PROPERTIES COMPILE_OPTIONS /std:c++20)
endif()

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
    if(HOWTO_FILES)
        qt_add_resources(${target} "howto"
            PREFIX "/"
            BASE ${REPO_ROOT}
            FILES ${HOWTO_FILES})
    endif()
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
        FILES resources/app.qss resources/glass.qss resources/glass-popups.qss)
    target_include_directories(${target} PRIVATE src)
    target_compile_definitions(${target} PRIVATE APP_VERSION="${APP_VERSION}")
    # Windows only (JAN-978); nothing here reaches the Linux build. MSVC's
    # <cmath> hides M_PI unless asked, reads sources in the ANSI code page
    # unless told they are UTF-8 (the name's ellipsis is U+2026), and needs
    # /bigobj for the largest translation units.
    if(WIN32)
        target_link_libraries(${target} PRIVATE dwmapi windowsapp)
    endif()
    if(MSVC)
        target_compile_definitions(${target} PRIVATE _USE_MATH_DEFINES NOMINMAX)
        target_compile_options(${target} PRIVATE /utf-8 /bigobj)
    endif()
endfunction()

qt_add_executable(graphicartist src/main.cpp ${APP_SOURCES})
graphicartist_add_resources(graphicartist)
target_link_libraries(graphicartist PRIVATE Qt6::Widgets Qt6::Network Qt6::Svg Qt6::Pdf Qt6::PrintSupport)
if(WIN32)
    # A GUI-subsystem exe (no console window behind it) with the brand icon
    # and version in Explorer. .github/workflows/windows.yml builds it.
    set_target_properties(graphicartist PROPERTIES WIN32_EXECUTABLE TRUE)
    configure_file(packaging/windows/graphicartist.rc.in
                   ${CMAKE_CURRENT_BINARY_DIR}/graphicartist.rc @ONLY)
    target_sources(graphicartist PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/graphicartist.rc)
endif()

qt_add_executable(tst_shell tests/tst_shell.cpp ${APP_SOURCES})
graphicartist_add_resources(tst_shell)
target_link_libraries(tst_shell PRIVATE Qt6::Widgets Qt6::Network Qt6::Svg Qt6::Pdf Qt6::PrintSupport Qt6::Test)

# The engine — geometry, the document model, undo, hit-testing and the file
# formats — with no window involved.
qt_add_executable(tst_engine tests/tst_engine.cpp ${APP_SOURCES})
graphicartist_add_resources(tst_engine)
target_link_libraries(tst_engine PRIVATE Qt6::Widgets Qt6::Network Qt6::Svg Qt6::Pdf Qt6::PrintSupport Qt6::Test)

# No display on a build machine, so the tests render offscreen.
add_test(NAME engine COMMAND tst_engine)
add_test(NAME shell COMMAND tst_shell)
set_tests_properties(engine shell PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# What the install stamp's `state:` is asked about: the files the two
# installers copy, and not the whole repository. A shell case rather than one in
# tst_shell, because it needs neither a build nor an install — it asks the
# guard about throwaway repositories of its own, and reads the install script
# this configure generated. Seconds, and the failure it catches was live for
# every install off a repository with any work in flight in it (JAN-488).
add_test(NAME install-scope
         COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/tests/install-scope-test.sh
                 ${REPO_ROOT} ${CMAKE_BINARY_DIR})

# --- install ------------------------------------------------------------------
#
# This tree is the payload of BOTH redistributable builds — `cmake --install`
# into a staged prefix is what tools/package.sh hands to CPack for the `.deb`
# and to linuxdeploy for the AppImage. It is deliberately the same set of files
# install.sh puts under ~/.local, because the one way the two installs are
# allowed to differ is the prefix: same desktop-file stem, same icon names,
# same shared payload. A mismatch in the stem is a window with the wrong icon
# and its own taskbar group (see the note beside ID= in install.sh), and a
# per-user entry with the same stem as the packaged one *shadows* it, which is
# what makes "installed both ways" a single menu entry instead of two.

include(GNUInstallDirs)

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

install(TARGETS graphicartist RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# The menu entry. Written from a template rather than from a here-document the
# way install.sh writes its own, because the two differ in exactly two lines —
# Exec is the bare command here (a packaged build is on PATH; install.sh's is
# an absolute path under ~/.local/bin) and Name carries the label below — and
# everything else has to stay identical.
#
# The plain label, not "(Qt preview)": `node tools/check-rename-gate.mjs`
# reads the chapter of docs/FEATURE-PARITY.md that decides this and the gate is
# open. A package cannot do the other half of what --replace-draw does — hide
# the Python build's entry, which is another repository's file in somebody's
# home — and must not try.
set(APP_DESKTOP_NAME "just a... GRAPHICartist")
configure_file(packaging/graphicartist.desktop.in
               ${CMAKE_CURRENT_BINARY_DIR}/graphicartist.desktop @ONLY)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/graphicartist.desktop
        DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)

# The icon, under the names the entry above and StartupWMClass look up. Both
# the raster sizes and the scalable one, because a theme that prefers SVG and a
# panel that wants a fixed pixel size are different lookups.
foreach(size 32 48 64 128 256)
    install(FILES ${REPO_ROOT}/assets/brand/icon-${size}.png
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${size}x${size}/apps
            RENAME graphicartist.png)
endforeach()
install(FILES ${REPO_ROOT}/assets/brand/icon.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
        RENAME graphicartist.svg)

# The native .jai type, so a drawing has a name on the desktop and a
# double-click reaches the application that wrote it.
install(FILES ${REPO_ROOT}/data/graphicartist-mime.xml
        DESTINATION ${CMAKE_INSTALL_DATADIR}/mime/packages
        RENAME graphicartist.xml)

# The shared payload. The banner is the one piece of this install another
# program reads — just a... CREATORsuite draws this app's launcher row with it.
# The two guides are also compiled into the binary; the copies on disk are what
# a browser can be pointed at without one.
install(FILES ${REPO_ROOT}/assets/brand/banner.png
              ${REPO_ROOT}/assets/help/user-guide.html
              ${REPO_ROOT}/assets/help/quick-start.html
        DESTINATION ${CMAKE_INSTALL_DATADIR}/graphicartist)
# install.sh writes this beside the payload; the packaged install writes the
# same file so "what version is installed" has one answer in both trees.
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/VERSION "${APP_VERSION}\n")
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/VERSION
        DESTINATION ${CMAKE_INSTALL_DATADIR}/graphicartist)

# The fonts are inside the binary, but their licences have to be readable
# without one: OFL-1.1 §2 requires the notice to travel with the faces, and a
# notice that only exists in a resource nobody can open does not travel.
install(FILES ${REPO_ROOT}/assets/fonts/README.txt
        DESTINATION ${CMAKE_INSTALL_DOCDIR}
        RENAME bundled-fonts.txt)

# Qt is LGPL-3.0 and we ship it dynamically linked, which carries three
# obligations (docs/THIRD-PARTY.md): say that Qt is used and under which
# licence, ship its licence text beside the binary, and leave the libraries
# replaceable. The first two are files, and this is where they go. The AppImage
# is the build that makes the third one worth checking, because it is the one
# that vendors Qt — `tools/package.sh --appimage` leaves Qt as separate .so
# files under usr/lib precisely so an extracted AppDir can have them swapped.
install(FILES ${REPO_ROOT}/docs/THIRD-PARTY.md
              ${REPO_ROOT}/CHANGELOG.md
              packaging/copyright
        DESTINATION ${CMAKE_INSTALL_DOCDIR})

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
#
# INSTALL_SOURCE_SCOPE is the paths that reach an installed build, and it is
# what the stamp's `state:` is asked about: the whole repository is the wrong
# question, where the answer is no almost always and so says nothing — an edit
# to `README.md`, to `mockups/` or to a case in `app/tests` had `--check`
# report that the installed files "are not necessarily that commit's" about
# files that provably were (JAN-488). The list is packaging/installed-paths,
# shared with `install.sh` so the two install paths cannot drift apart. Read at
# configure time because `cmake --install` runs the install script with no
# CMake context of its own, and absent from a stripped source tree — in which
# case it stays empty and the guard asks the whole tree, which is what it did
# before this was here.
#
# Only on the --record call above the install rules and not on the --guard one:
# the scope is what `install_source_describe` asks `git status` about, and the
# guard's two questions are about ancestry and about the commit already in the
# payload. Setting it there would change nothing.
set(ISG_SCOPE "")
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/packaging/installed-paths)
    # ENCODING UTF-8 is not decoration. Without it `file(STRINGS)` reads the
    # file the way `strings(1)` does — runs of printable ASCII — and every
    # comment line in it broke at its em-dash, so the half after the dash
    # arrived here as a line of its own with no `#` on it and went into the
    # scope as a path.
    file(STRINGS ${CMAKE_CURRENT_SOURCE_DIR}/packaging/installed-paths ISG_SCOPE_LINES
         ENCODING UTF-8)
    foreach(isg_line IN LISTS ISG_SCOPE_LINES)
        if(NOT isg_line MATCHES "^[ \t]*(#|$)")
            string(APPEND ISG_SCOPE "${isg_line}\n")
        endif()
    endforeach()
endif()
install(CODE "
set(ENV{INSTALL_SOURCE_SCOPE} \"${ISG_SCOPE}\")
execute_process(
    COMMAND bash \"${REPO_ROOT}/tools/install-source-guard.sh\"
            --record \"${REPO_ROOT}\"
            \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/share/graphicartist\")
")

# --- CPack: the .deb ----------------------------------------------------------
#
# Only the DEB generator is configured. The AppImage is not a CPack format and
# is built from this same install tree by tools/package.sh.
#
# The version maps onto Debian's scheme without being bent: `2.612-01` is
# upstream `2.612` with revision `01`, which is what the hyphen already means
# in docs/VERSIONING.md, and because every field is fixed width dpkg's
# comparison orders our releases the same way plain string comparison does —
# 2.611-01 < 2.612-01 < 3.001-01. Nothing here invents a second version number.
set(CPACK_PACKAGE_NAME graphicartist)
set(CPACK_PACKAGE_VERSION "${APP_VERSION}")
set(CPACK_PACKAGE_VENDOR "just a... collection of apps")
set(CPACK_PACKAGE_CONTACT "Jan Szafranski <janszafranski@proton.me>")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Vector drawing application")
set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/janszafranski/graphicartist")
set(CPACK_PACKAGING_INSTALL_PREFIX /usr)
set(CPACK_STRIP_FILES TRUE)

set(CPACK_GENERATOR DEB)
set(CPACK_DEBIAN_PACKAGE_NAME graphicartist)
set(CPACK_DEBIAN_PACKAGE_VERSION "${APP_VERSION_UPSTREAM}")
set(CPACK_DEBIAN_PACKAGE_RELEASE "${APP_VERSION_RELEASE}")
set(CPACK_DEBIAN_FILE_NAME DEB-DEFAULT)
set(CPACK_DEBIAN_PACKAGE_SECTION graphics)
set(CPACK_DEBIAN_PACKAGE_PRIORITY optional)
# Qt comes from the distribution and is not vendored here, so the dependency
# list has to name the exact packages this binary links — which dpkg-shlibdeps
# reads off the ELF rather than being told. That is the whole point: a machine
# without the Qt 6 runtime must be refused by `apt`/`dpkg` at install time
# rather than discovered by a window that never opens.
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS ON)
# Four things shlibdeps cannot find, because none of them is linked:
#
#   * desktop-file-utils and shared-mime-info — not libraries at all. Their
#     dpkg triggers rebuild the desktop and MIME caches after the files above
#     land; without them the entry is on disk and not in the menu.
#   * qt6-image-formats-plugins — a plugin Qt loads at run time. TIFF export
#     and WebP import are QImage::save/load (app/src/io/Picture.cpp), so the
#     codec is found by scanning a plugin directory and never appears in this
#     binary's ELF. A missing one is not a package that will not install, it
#     is an Export dialog that offers TIFF and then writes nothing — so it is
#     a Depends and not a Recommends.
#   * qt6-svg-plugins — the same trap one layer in. Linking Qt6::Svg gets us
#     QSvgRenderer, which is what draws the 270 icons (src/IconLoader.cpp),
#     and shlibdeps does see that. What it cannot see is that
#     QApplication::setWindowIcon is handed a QIcon built from an .svg
#     (src/main.cpp), and QIcon reaches SVG through the icon-engine plugin,
#     not through the library. Without this package that QIcon is silently
#     null: the application runs, draws every toolbar icon correctly, and has
#     no icon of its own in the taskbar — the precise symptom install.sh's
#     comment about a mismatched desktop-file stem warns about, arrived at by
#     a different route. Measured, not assumed: with the package absent,
#     QIcon("x.svg").pixmap(64,64).isNull() is true and QImageReader does not
#     list svg at all.
set(CPACK_DEBIAN_PACKAGE_DEPENDS
    "desktop-file-utils, shared-mime-info, qt6-image-formats-plugins, qt6-svg-plugins")
set(CPACK_DEBIAN_PACKAGE_RECOMMENDS "fonts-dejavu-core")
# docs/FORMATS.md §32: a DrawPlus drawing is converted by DRAWcreator's
# `drawcreator` and imported as SVG. Suggests and not Depends — the entry
# claims the type either way, and without the command the failure is a named
# dialog saying what the file is and what reads it.
set(CPACK_DEBIAN_PACKAGE_SUGGESTS "serif-linux")
set(CPACK_DEBIAN_PACKAGE_DESCRIPTION
"Vector drawing application
 just a... GRAPHICartist is a native vector drawing application: shapes,
 curves, nodes, booleans, gradients, line styles, brushes, text on a path,
 stop-frame and keyframe animation, print with separations and bleed, and
 export to SVG, PDF, EPS and raster formats. It reads and writes its own
 .jai documents and imports SVG.
 .
 The 64 bundled typefaces and the whole icon set are compiled into the
 binary, so nothing outside this package is read at run time. Qt 6 comes
 from the distribution rather than being vendored.")

include(CPack)
