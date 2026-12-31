# The toolchain both redistributable builds are made with. Used by
# tools/package.sh; not something to run by hand.
#
# Debian 13 (trixie) and not the machine this repository is checked out on,
# for two reasons that pull the same way:
#
#   * The `.deb` has to link the Qt that Debian ships, so that the dependency
#     list dpkg-shlibdeps writes names packages that exist on the machine the
#     package is installed on. A .deb built against Arch's Qt 6.12 would name
#     sonames nothing in any apt archive provides.
#   * The AppImage's floor is whatever glibc it was built against — an
#     AppImage runs on a newer glibc and not an older one. trixie is 2.41,
#     which is Debian 13 / Ubuntu 25.04 / Fedora 42 and later.
#
# trixie is also the oldest Debian whose Qt clears the 6.8 floor in
# app/CMakeLists.txt (QPdfWriter's colour model, which writes the CMYK PDF
# profiles). Bookworm is 6.4 and cannot build this at all, which is why the
# AppImage's glibc floor is 2.41 rather than something more generous.
FROM debian:trixie

ENV DEBIAN_FRONTEND=noninteractive

# qt6-base-dev brings Core, Gui, Widgets, Network, PrintSupport and Test; qt6-svg-dev
# is the icon renderer; qt6-pdf-dev is the PDF page renderer (see below).
# dpkg-dev is here for dpkg-shlibdeps alone — CPack's DEB generator calls it to
# read this binary's actual dependencies off the ELF instead of being handed a
# list somebody maintains by hand.
#
# The last three are not linked and so are invisible to that reading, and all
# of them are needed anyway:
#
#   * qt6-image-formats-plugins — TIFF export and WebP import go through
#     QImage::save/load, which finds its codec as a plugin at run time
#     (app/src/io/Picture.cpp). Without it those two formats fail at the
#     moment a drawing is exported, which is exactly the class of failure
#     this packaging is meant to stop. It is a Depends on the `.deb` as well
#     (app/CMakeLists.txt), and bundled into the AppImage by linuxdeploy.
#   * qt6-svg-plugins — the SVG icon engine and image-format plugin, which
#     Debian keeps out of libqt6svg6. Two things need it: the application's
#     own window icon is a QIcon built from an .svg and is silently null
#     without it (app/src/main.cpp), and linuxdeploy-plugin-qt's `svg` module
#     refuses to run at all when iconengines/libqsvgicon.so is not on disk —
#     so without this line the AppImage does not get built, which is how it
#     was found.
#   * qt6-wayland — the Wayland platform plugin, so the AppImage runs on a
#     Wayland session natively instead of through XWayland.
RUN apt-get update && apt-get install -y --no-install-recommends \
        build-essential \
        ca-certificates \
        cmake \
        curl \
        desktop-file-utils \
        dpkg-dev \
        file \
        libgl1-mesa-dev \
        ninja-build \
        qt6-base-dev \
        qt6-image-formats-plugins \
        qt6-pdf-dev \
        qt6-svg-dev \
        qt6-svg-plugins \
        qt6-wayland \
        xz-utils \
    && rm -rf /var/lib/apt/lists/*
# qt6-pdf-dev was put here ahead of the code that needs it, and that code has
# now landed: `Qt6::Pdf` is the placed half of PDF import (FORMATS §39.3), and
# `app/CMakeLists.txt` requires the component as of JAN-492. Debian 13 has it
# at the same 6.8.2 as the rest of Qt, so the build base did not have to move —
# which is why it was worth writing down in advance. Nothing else is owed by
# this change: `Qt6::Pdf` is **linked**, so `dpkg-shlibdeps` reads it off the
# ELF for the `.deb` and linuxdeploy follows the same ELF into the AppImage.
# That is the opposite of the three plugin packages below, which are invisible
# to both and have to be named by hand.

# The AppImage toolchain, which is not packaged anywhere: three AppImages from
# their own releases. Pinned to a continuous build rather than floating,
# because "the packaging toolchain changed under us" is a bad way to find out
# a release does not open.
#
# They are AppImages, and an AppImage normally mounts itself with FUSE, which
# a container has not got. APPIMAGE_EXTRACT_AND_RUN (set per-invocation in
# tools/package.sh) makes each one unpack to a temporary directory and run
# from there instead, so nothing here needs /dev/fuse or --privileged.
ARG LINUXDEPLOY_URL=https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-x86_64.AppImage
ARG LINUXDEPLOY_QT_URL=https://github.com/linuxdeploy/linuxdeploy-plugin-qt/releases/download/continuous/linuxdeploy-plugin-qt-x86_64.AppImage
ARG APPIMAGETOOL_URL=https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage
RUN set -eu; \
    for u in "$LINUXDEPLOY_URL" "$LINUXDEPLOY_QT_URL" "$APPIMAGETOOL_URL"; do \
        n="$(basename "$u" | sed 's/-x86_64\.AppImage$//')"; \
        curl -fsSL -o "/usr/local/bin/$n" "$u"; \
        chmod 755 "/usr/local/bin/$n"; \
    done; \
    ls -l /usr/local/bin/

# linuxdeploy-plugin-qt finds the Qt it is bundling by asking qmake, and
# Debian keeps qmake6 off the default PATH.
ENV QMAKE=/usr/lib/qt6/bin/qmake6
ENV PATH=/usr/lib/qt6/bin:$PATH
# A bare Debian image has no locale set, and every one of the 250-odd rcc and
# moc invocations in a build then prints four lines about it. Qt's own
# behaviour is to fall back to exactly this value, so setting it changes
# nothing except whether the build log is readable.
ENV LANG=C.UTF-8
