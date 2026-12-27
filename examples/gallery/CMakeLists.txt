# SPDX-License-Identifier: GPL-3.0-only
# Copyright (c) 2026 Peter Csaszar (Császár Péter)
# Created: 2026-12-27
# Builds and installs tuikit-gallery: every widget of the library, live, to try by hand.

# Built whether or not the tests are (the release build of the package makes
# it), and installed with the development package.  The file name carries the
# series, as every path of that package does, so that two series of the
# package can be installed side by side.
add_executable(tuikit-gallery
    gallery.c pages.c page_lists.c page_text.c page_edit.c page_dialogs.c page_bars.c)
target_compile_options(tuikit-gallery PRIVATE ${TUIKIT_WARNINGS})
target_link_libraries(tuikit-gallery PRIVATE tuikit::tuikit)
set_target_properties(tuikit-gallery PROPERTIES OUTPUT_NAME "tuikit-gallery-${TUIKIT_SERIES}")
install(TARGETS tuikit-gallery RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
        COMPONENT dev)
