# SPDX-License-Identifier: GPL-3.0-only
# Copyright (c) 2026 Peter Csaszar (Császár Péter)
# Created: 2026-10-03
# The build, test, install and package definition of libtuikit.

cmake_minimum_required(VERSION 3.20)
project(libtuikit VERSION 0.3.9 LANGUAGES C)

# ---------------------------------------------------------------------------
# Version
#
# project(... VERSION ...) above is the single source: there is no VERSION
# file and no version written into any packaging metadata.  The version is
# project_version.<total commit count>; a tag takes no part in it, so
# successive builds always sort correctly for apt.  No "-" in the result: in a
# Debian version the last "-" separates the upstream version from the
# Debian revision.  See policies/packaging-and-release-model.md.
# ---------------------------------------------------------------------------
include(cmake/TuikitVersion.cmake)
tuikit_derive_version("${CMAKE_CURRENT_SOURCE_DIR}" "${PROJECT_VERSION}" TUIKIT_VERSION)
set(TUIKIT_GIT_COMMIT "unknown")

find_package(Git QUIET)
if(Git_FOUND AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.git")
    execute_process(
        COMMAND "${GIT_EXECUTABLE}" rev-parse --short HEAD
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        OUTPUT_VARIABLE _tuikit_sha
        OUTPUT_STRIP_TRAILING_WHITESPACE
        RESULT_VARIABLE _tuikit_sha_rc)
    if(_tuikit_sha_rc EQUAL 0 AND _tuikit_sha)
        set(TUIKIT_GIT_COMMIT "${_tuikit_sha}")
    endif()
endif()

string(TIMESTAMP TUIKIT_BUILD_DATE "%Y-%m-%dT%H:%M:%SZ" UTC)
string(TIMESTAMP TUIKIT_BUILD_STAMP "%Y%m%dT%H%M%S" UTC)
message(STATUS "libtuikit version ${TUIKIT_VERSION} (commit ${TUIKIT_GIT_COMMIT})")

# ---------------------------------------------------------------------------
# Build options
#
# Used by another project through add_subdirectory(), only the library is
# built; tests, documentation and packaging belong to this project's own
# build.
# ---------------------------------------------------------------------------
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    set(TUIKIT_TOP_LEVEL ON)
else()
    set(TUIKIT_TOP_LEVEL OFF)
endif()

option(TUIKIT_BUILD_TESTS "Build the unit and PTY tests"        ${TUIKIT_TOP_LEVEL})
option(TUIKIT_ENABLE_ASAN "Build with AddressSanitizer + UBSan" OFF)
option(ENABLE_COVERAGE    "Build with gcov instrumentation"     OFF)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE AND TUIKIT_TOP_LEVEL)
    set(CMAKE_BUILD_TYPE Release)
endif()

include(GNUInstallDirs)

# The series: while the major is 0 the second number carries a break, so the
# series is major.minor, else the major (policies/packaging-and-release-model.md).
# It is the SONAME and names the packages and every path of the -dev package,
# so that two series install side by side.
if(PROJECT_VERSION_MAJOR EQUAL 0)
    set(TUIKIT_SERIES "${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}")
else()
    set(TUIKIT_SERIES "${PROJECT_VERSION_MAJOR}")
endif()
string(REPLACE "." "" TUIKIT_MAN_SUFFIX "tuikit${TUIKIT_SERIES}")
set(TUIKIT_INSTALL_INCLUDEDIR "${CMAKE_INSTALL_INCLUDEDIR}/tuikit${TUIKIT_SERIES}")
set(TUIKIT_INSTALL_DEVLIBDIR  "${CMAKE_INSTALL_LIBDIR}/tuikit${TUIKIT_SERIES}")
set(TUIKIT_SCHEME_DIR "/usr/share/libtuikit${TUIKIT_SERIES}/schemes")

set(TUIKIT_WARNINGS -Wall -Wextra -Wshadow -Wstrict-prototypes -Wformat=2
                    -Wconversion -Wno-sign-conversion -Werror)

# Hardening for what is shipped; lintian checks for it.
set(TUIKIT_HARDENING
    $<$<CONFIG:Release>:-D_FORTIFY_SOURCE=2>
    -fstack-protector-strong)
set(TUIKIT_HARDENING_LINK "LINKER:-z,relro" "LINKER:-z,now")

if(TUIKIT_ENABLE_ASAN AND ENABLE_COVERAGE)
    message(FATAL_ERROR "ASAN and coverage are separate builds: gcov's "
                        "bookkeeping and the sanitiser's do not mix "
                        "(policies/testing-model.md)")
endif()

if(TUIKIT_ENABLE_ASAN)
    set(TUIKIT_SAN_FLAGS -fsanitize=address,undefined
                         -fno-sanitize-recover=undefined
                         -fno-omit-frame-pointer)
    add_compile_options(${TUIKIT_SAN_FLAGS})
    add_link_options(${TUIKIT_SAN_FLAGS})
endif()

if(ENABLE_COVERAGE)
    add_compile_options(--coverage -O0 -g)
    add_link_options(--coverage)
endif()

# ---------------------------------------------------------------------------
# The library: one set of sources, built shared (what the package ships and
# what consumers link) and static (what the unit tests link, so that they
# can reach the internal helpers the shared library does not export).
# ---------------------------------------------------------------------------
set(TUIKIT_SOURCES
    src/actions.c
    src/buf.c
    src/canvas.c
    src/decoder.c
    src/dialog.c
    src/fieldset.c
    src/formdialog.c
    src/settingdialog.c
    src/filechooser.c
    src/header.c
    src/cmdline.c
    src/histview.c
    src/lineedit.c
    src/listview.c
    src/scheme.c
    src/scrollbar.c
    src/screen.c
    src/selection.c
    src/statusline.c
    src/table.c
    src/mdview.c
    src/mddoc.c
    src/readfile.c
    src/env.c
    src/fcdisk.c
    src/htmlrender.c
    src/sgrview.c
    src/menu.c
    src/tabrow.c
    src/viewdoc.c
    src/yesno.c
    src/tree.c
    src/term.c
    src/text.c
    src/textedit.c
    src/textview.c
    src/tty.c
    src/timecheck.c
    src/version.c
    src/width_table.c)

file(GLOB TUIKIT_PUBLIC_HEADERS CONFIGURE_DEPENDS
     "${CMAKE_CURRENT_SOURCE_DIR}/include/tuikit/*.h")

function(tuikit_configure_target _tgt)
    target_include_directories(${_tgt}
        PUBLIC  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
                $<INSTALL_INTERFACE:${TUIKIT_INSTALL_INCLUDEDIR}>
        PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_compile_definitions(${_tgt} PRIVATE
        TUIKIT_VERSION_STRING="${TUIKIT_VERSION}"
        TUIKIT_SCHEME_DIR="${TUIKIT_SCHEME_DIR}")
    target_compile_options(${_tgt} PRIVATE ${TUIKIT_WARNINGS} ${TUIKIT_HARDENING})
endfunction()

add_library(tuikit SHARED ${TUIKIT_SOURCES})
tuikit_configure_target(tuikit)
set_target_properties(tuikit PROPERTIES
    OUTPUT_NAME tuikit
    VERSION     ${PROJECT_VERSION}
    SOVERSION   ${TUIKIT_SERIES}
    C_VISIBILITY_PRESET hidden)
target_link_options(tuikit PRIVATE ${TUIKIT_HARDENING_LINK} "LINKER:--as-needed")

add_library(tuikit_static STATIC ${TUIKIT_SOURCES})
tuikit_configure_target(tuikit_static)
set_target_properties(tuikit_static PROPERTIES
    OUTPUT_NAME tuikit
    POSITION_INDEPENDENT_CODE ON)

add_library(tuikit::tuikit ALIAS tuikit)
add_library(tuikit::tuikit_static ALIAS tuikit_static)

if(NOT TUIKIT_TOP_LEVEL)
    return()
endif()

# ---------------------------------------------------------------------------
# The width table is generated at development time and committed; see
# tools/gen-width.c.  "cmake --build <dir> --target regen-width" rewrites it.
# ---------------------------------------------------------------------------
# Built with the tests (functional.gen-width runs it), else only on demand.
add_executable(gen-width tools/gen-width.c)
if(NOT TUIKIT_BUILD_TESTS)
    set_target_properties(gen-width PROPERTIES EXCLUDE_FROM_ALL ON)
endif()
target_compile_options(gen-width PRIVATE ${TUIKIT_WARNINGS})
add_custom_target(regen-width
    COMMAND gen-width "${CMAKE_CURRENT_SOURCE_DIR}/src/width_table.c"
    DEPENDS gen-width
    COMMENT "Regenerating src/width_table.c from glibc's C.UTF-8 wcwidth")

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(TUIKIT_BUILD_TESTS)
    # The test instrument: a dependency of the tests only, never of the
    # library (docs/specification.md, section 2).  Found in one of the two
    # ways of policies/dependencies-model.md, chosen by WORKSPACE_LIBS:
    #   bundled  the submodule deps/libptytest, pinned to a release tag,
    #            built here and linked statically
    #   system   the installed libptytest0.1-dev package, linked dynamically
    #   auto     the package when it is installed, else the submodule
    set(WORKSPACE_LIBS "bundled" CACHE STRING
        "How libptytest is found for the tests: bundled, system or auto")
    set_property(CACHE WORKSPACE_LIBS PROPERTY STRINGS bundled system auto)
    if(NOT WORKSPACE_LIBS MATCHES "^(bundled|system|auto)$")
        message(FATAL_ERROR "WORKSPACE_LIBS is '${WORKSPACE_LIBS}'; it is "
                            "bundled, system or auto")
    endif()
    set(_ptytest_way "${WORKSPACE_LIBS}")
    if(_ptytest_way STREQUAL "auto")
        find_package(ptytest 0.1 QUIET)
        if(ptytest_FOUND)
            set(_ptytest_way system)
        elseif(EXISTS "${CMAKE_SOURCE_DIR}/deps/libptytest/CMakeLists.txt")
            set(_ptytest_way bundled)
        else()
            message(FATAL_ERROR
                "libptytest is needed for the tests and found in neither way:\n"
                "  bundled: the submodule deps/libptytest is missing; run "
                "./manage.sh deps (git submodule update --init --recursive)\n"
                "  system:  the libptytest0.1-dev package is not installed\n"
                "Choose with -DWORKSPACE_LIBS=bundled|system.")
        endif()
    endif()
    if(_ptytest_way STREQUAL "bundled")
        if(NOT EXISTS "${CMAKE_SOURCE_DIR}/deps/libptytest/CMakeLists.txt")
            message(FATAL_ERROR
                "WORKSPACE_LIBS=bundled, but the submodule deps/libptytest "
                "is missing: run ./manage.sh deps (git submodule update "
                "--init --recursive), or use -DWORKSPACE_LIBS=system with "
                "libptytest0.1-dev installed.")
        endif()
        # Only the library is built from the submodule: its CMake returns
        # early when it is not the top level.
        add_subdirectory(deps/libptytest EXCLUDE_FROM_ALL)
        set(TUIKIT_PTYTEST ptytest::ptytest_static)
        message(STATUS "libptytest: bundled, deps/libptytest, static")
    else()
        find_package(ptytest 0.1 REQUIRED)
        set(TUIKIT_PTYTEST ptytest::ptytest)
        message(STATUS "libptytest: system package ${ptytest_VERSION}, shared")
    endif()
    enable_testing()
    add_subdirectory(tests)
    add_subdirectory(examples)
endif()

# ---------------------------------------------------------------------------
# Manual pages, compressed: lintian rejects uncompressed ones.  Every page
# in man/ is installed; a function documented on another function's page
# gets an alias, a symlink to that page.  The unit test "man-pages" checks
# that every exported function has one or the other.
# ---------------------------------------------------------------------------
file(GLOB TUIKIT_MAN3_SRC CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/man/man3/*.3")
file(GLOB TUIKIT_MAN7_SRC CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/man/man7/*.7")
file(GLOB TUIKIT_MAN1_SRC CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/man/man1/*.1")

# alias page -> page it points to
set(TUIKIT_MAN3_ALIASES
    tui_buf_free:tui_buf_init tui_buf_reset:tui_buf_init
    tui_buf_append:tui_buf_init tui_buf_puts:tui_buf_init
    tui_buf_printf:tui_buf_init tui_buf_write_fd:tui_buf_init
    tui_term_opts_init:tui_term_open tui_term_close:tui_term_open
    tui_term_size:tui_term_open tui_term_write:tui_term_open
    tui_term_flush_buf:tui_term_open tui_term_suspend:tui_term_open
    tui_term_resume:tui_term_open tui_term_fd:tui_term_wait
    tui_tty_cols:tui_tty_is tui_tty_rows:tui_tty_is
    tui_tty_raw_enter:tui_tty_is tui_tty_raw_exit:tui_tty_is
    tui_tty_raw_restore:tui_tty_is
    tui_tty_read_key:tui_tty_is tui_tty_read_password:tui_tty_is
    tui_tty_read_password_masked:tui_tty_is
    tui_decoder_free:tui_decoder_init tui_decoder_feed:tui_decoder_init
    tui_decoder_next:tui_decoder_init tui_decoder_pending:tui_decoder_init
    tui_decoder_timeout:tui_decoder_init tui_event_name:tui_decoder_init
    tui_utf8_decode:tui_cp_width tui_utf8_encode:tui_cp_width
    tui_utf8_seq_len:tui_cp_width tui_cp_sanitize:tui_cp_width
    tui_str_width:tui_cp_width tui_strn_width:tui_cp_width
    tui_str_fit:tui_cp_width tui_str_fit_ellipsis:tui_cp_width
    tui_version:libtuikit
    tui_screen_free:tui_screen_new tui_screen_resize:tui_screen_new
    tui_screen_rows:tui_screen_new tui_screen_cols:tui_screen_new
    tui_screen_clear:tui_screen_new tui_screen_put:tui_screen_new
    tui_screen_fill:tui_screen_new tui_screen_set_cursor:tui_screen_new
    tui_screen_invalidate:tui_screen_new tui_screen_set_sync:tui_screen_new
    tui_screen_render:tui_screen_new
    tui_screen_set_colors:tui_screen_new tui_screen_colors:tui_screen_new
    tui_screen_set_no_color:tui_screen_new tui_screen_no_color:tui_screen_new
    tui_role_name:tui_scheme_load tui_role_from_name:tui_scheme_load
    tui_scheme_builtin:tui_scheme_load tui_scheme_defaults:tui_scheme_load
    tui_scheme_parse:tui_scheme_load tui_scheme_init:tui_scheme_load
    tui_scheme_style:tui_scheme_load tui_scheme_diagnostic:tui_scheme_load
    tui_color_reduce:tui_scheme_load tui_selection_style:tui_scheme_load
    tui_canvas_sub:tui_canvas_of tui_canvas_put:tui_canvas_of
    tui_canvas_put_aligned:tui_canvas_of tui_canvas_fill:tui_canvas_of
    tui_canvas_clear:tui_canvas_of tui_canvas_hline:tui_canvas_of
    tui_canvas_vline:tui_canvas_of tui_canvas_box:tui_canvas_of
    tui_canvas_set_cursor:tui_canvas_of tui_rect_split_h:tui_canvas_of
    tui_rect_split_v:tui_canvas_of tui_rect_inset:tui_canvas_of
    tui_rect_center:tui_canvas_of tui_rect_intersect:tui_canvas_of
    tui_listview_set_count:tui_listview_init tui_listview_set_viewport:tui_listview_init
    tui_listview_select:tui_listview_init tui_listview_move_up:tui_listview_init
    tui_listview_move_down:tui_listview_init tui_listview_page_up:tui_listview_init
    tui_listview_page_down:tui_listview_init tui_listview_home:tui_listview_init
    tui_listview_end:tui_listview_init tui_listview_reveal_selected:tui_listview_init
    tui_listview_is_visible:tui_listview_init tui_listview_handle:tui_listview_init
    tui_listview_render:tui_listview_init
    tui_histview_free:tui_histview_init tui_histview_set_rows:tui_histview_init
    tui_histview_set_failed:tui_histview_init tui_histview_selected:tui_histview_init
    tui_histview_notice:tui_histview_init tui_histview_modal:tui_histview_init
    tui_histview_handle:tui_histview_init tui_histview_render:tui_histview_init
    tui_tree_free:tui_tree_init tui_tree_set_rows:tui_tree_init
    tui_tree_row_at:tui_tree_init tui_tree_selected_row:tui_tree_init
    tui_tree_is_open:tui_tree_init tui_tree_set_open:tui_tree_init
    tui_tree_open_all:tui_tree_init tui_tree_close_all:tui_tree_init
    tui_tree_select_row:tui_tree_init tui_tree_show_matches:tui_tree_init
    tui_tree_show_counts:tui_tree_init tui_tree_marker:tui_tree_init
    tui_tree_set_flags:tui_tree_init tui_tree_text:tui_tree_init tui_tree_row_style:tui_tree_init
    tui_tree_handle:tui_tree_init tui_tree_render:tui_tree_init
    tui_table_row_kind:tui_table_init tui_table_row_style:tui_table_init
    tui_table_row_mark:tui_table_init tui_table_row_text:tui_table_init tui_table_row_span:tui_table_init
    tui_table_cell_prefix:tui_table_init tui_table_cell_put:tui_table_init
    tui_table_set_colors:tui_table_init tui_table_set_count:tui_table_init
    tui_table_set_total:tui_table_init tui_table_set_message:tui_table_init
    tui_table_select:tui_table_init tui_table_selected:tui_table_init
    tui_table_first_visible:tui_table_init tui_table_last_visible:tui_table_init
    tui_table_handle:tui_table_init tui_table_widths:tui_table_init
    tui_table_render:tui_table_init tui_table_render_header:tui_table_init
    tui_table_render_row:tui_table_init tui_table_format_row:tui_table_init
    tui_table_format_header:tui_table_init
    tui_table_set_footer:tui_table_init tui_table_render_footer:tui_table_init
    tui_table_format_footer:tui_table_init
    tui_table_set_row_id:tui_table_init tui_table_marked:tui_table_init
    tui_table_marked_count:tui_table_init tui_table_set_marked:tui_table_init
    tui_table_toggle_mark:tui_table_init tui_table_mark_all:tui_table_init
    tui_table_invert_marks:tui_table_init tui_table_clear_marks:tui_table_init
    tui_table_next_marked:tui_table_init tui_table_free:tui_table_init
    tui_statusline_begin_prompt:tui_statusline_init
    tui_statusline_clear_message:tui_statusline_init
    tui_statusline_clear_wait:tui_statusline_init
    tui_statusline_format:tui_statusline_init tui_statusline_free:tui_statusline_init
    tui_statusline_handle:tui_statusline_init tui_statusline_hint_at:tui_statusline_init
    tui_statusline_hint_count:tui_statusline_init
    tui_statusline_hints_fit:tui_statusline_init
    tui_statusline_message:tui_statusline_init
    tui_statusline_prompt_active:tui_statusline_init
    tui_statusline_prompt_text:tui_statusline_init
    tui_statusline_render:tui_statusline_init tui_statusline_set_help:tui_statusline_init
    tui_statusline_set_hints:tui_statusline_init
    tui_statusline_set_message:tui_statusline_init
    tui_statusline_set_position:tui_statusline_init
    tui_statusline_set_position_index:tui_statusline_init
    tui_statusline_set_wait:tui_statusline_init
    tui_tabrow_set:tui_tabrow_init tui_tabrow_set_active:tui_tabrow_init
    tui_tabrow_active:tui_tabrow_init tui_tabrow_count:tui_tabrow_init
    tui_tabrow_handle:tui_tabrow_init tui_tabrow_render:tui_tabrow_init
    tui_tabrow_format:tui_tabrow_init tui_tabrow_set_numbers:tui_tabrow_init
    tui_viewdoc_handle:tui_viewdoc_open tui_viewdoc_render:tui_viewdoc_open
    tui_viewdoc_free:tui_viewdoc_open tui_viewdoc_text:tui_viewdoc_open
    tui_viewdoc_check:tui_viewdoc_open tui_viewdoc_set_more:tui_viewdoc_open
    tui_viewdoc_markdown:tui_viewdoc_open tui_viewdoc_check_abbrev:tui_viewdoc_open
    tui_viewdoc_check_cell:tui_viewdoc_open
    tui_mddoc_open_file:tui_mddoc_open tui_mddoc_set_dialog:tui_mddoc_open
    tui_mddoc_handle:tui_mddoc_open tui_mddoc_render:tui_mddoc_open
    tui_mddoc_path:tui_mddoc_open tui_mddoc_view:tui_mddoc_open
    tui_mddoc_notice:tui_mddoc_open tui_mddoc_free:tui_mddoc_open
    tui_yesno_handle:tui_yesno_init tui_yesno_get:tui_yesno_init
    tui_yesno_render:tui_yesno_init tui_yesno_format:tui_yesno_init
    tui_menu_set:tui_menu_init tui_menu_select:tui_menu_init
    tui_menu_selected:tui_menu_init tui_menu_count:tui_menu_init
    tui_menu_handle:tui_menu_init tui_menu_render:tui_menu_init
    tui_menu_format:tui_menu_init tui_menu_set_log_counts:tui_menu_init
    tui_header_set_left:tui_header_init tui_header_set_right:tui_header_init
    tui_header_set_notice:tui_header_init tui_header_set_warning:tui_header_init
    tui_header_set_notice_role:tui_header_init
    tui_header_clear_warning:tui_header_init tui_header_notice:tui_header_init
    tui_header_warning_active:tui_header_init tui_header_handle:tui_header_init
    tui_header_render:tui_header_init tui_header_format:tui_header_init
    tui_textview_free:tui_textview_init tui_textview_set_text:tui_textview_init
    tui_textview_append:tui_textview_init tui_textview_wrap:tui_textview_init
    tui_textview_lines:tui_textview_init tui_textview_scroll:tui_textview_init
    tui_textview_scroll_to:tui_textview_init tui_textview_scroll_end:tui_textview_init
    tui_textview_at_end:tui_textview_init tui_textview_top:tui_textview_init
    tui_textview_handle:tui_textview_init tui_textview_render:tui_textview_init
    tui_lineedit_free:tui_lineedit_init tui_lineedit_set_text:tui_lineedit_init
    tui_lineedit_insert:tui_lineedit_init tui_lineedit_handle:tui_lineedit_init
    tui_lineedit_render:tui_lineedit_init tui_lineedit_cursor_col:tui_lineedit_init
    tui_lineedit_run:tui_lineedit_init tui_history_init:tui_lineedit_init
    tui_history_free:tui_lineedit_init tui_history_add:tui_lineedit_init
    tui_history_count:tui_lineedit_init tui_history_get:tui_lineedit_init
    tui_readline_opts_init:tui_readline
    tui_dialog_confirm:tui_dialog_message tui_dialog_prompt:tui_dialog_message
    tui_dialog_menu:tui_dialog_message tui_dialog_free:tui_dialog_message
    tui_dialog_handle:tui_dialog_message tui_dialog_render:tui_dialog_message
    tui_dialog_checklist:tui_dialog_message tui_dialog_is_checked:tui_dialog_message
    tui_dialog_help:tui_dialog_message tui_dialog_text:tui_dialog_message
    tui_dialog_text_styled:tui_dialog_message tui_dialog_set_text:tui_dialog_message
    tui_filechooser_set_hidden:tui_filechooser_open tui_filechooser_loading:tui_filechooser_open
    tui_filechooser_poll:tui_filechooser_open tui_filechooser_dir:tui_filechooser_open
    tui_filechooser_handle:tui_filechooser_open tui_filechooser_render:tui_filechooser_open
    tui_filechooser_free:tui_filechooser_open
    tui_actionmenu_open:tui_keytable_init tui_actionmenu_open_keys:tui_keytable_init
    tui_keytable_assign_quick:tui_keytable_init tui_keytable_find:tui_keytable_init tui_registry_verb:tui_keytable_init
    tui_key_reserved:tui_keytable_init tui_keycode_of:tui_keytable_init
    tui_keycode_name:tui_keytable_init tui_nav_key:tui_keytable_init
    tui_actionmenu_run:tui_keytable_init tui_actionmenu_handle:tui_keytable_init
    tui_actionmenu_render:tui_keytable_init tui_actionmenu_free:tui_keytable_init
    tui_keyhelp_open:tui_keytable_init tui_keyhelp_free:tui_keytable_init
    tui_fieldset_free:tui_fieldset_init tui_field_text:tui_fieldset_init
    tui_field_choice:tui_fieldset_init tui_fieldset_focus:tui_fieldset_init
    tui_fieldset_set_error:tui_fieldset_init tui_fieldset_update_completion:tui_fieldset_init
    tui_fieldset_handle:tui_fieldset_init tui_fieldset_render:tui_fieldset_init
    tui_dialog_form_free:tui_dialog_form_init tui_dialog_form_buttons:tui_dialog_form_init tui_dialog_form_handle:tui_dialog_form_init
    tui_dialog_form_render:tui_dialog_form_init tui_dialog_password:tui_dialog_message
    tui_settingdialog_free:tui_settingdialog_init tui_settingdialog_handle:tui_settingdialog_init
    tui_settingdialog_render:tui_settingdialog_init
    tui_tty_wait:tui_tty_is tui_lineedit_replace:tui_lineedit_init
    tui_textedit_set_text:tui_textedit_init tui_textedit_insert:tui_textedit_init
    tui_textedit_handle:tui_textedit_init tui_textedit_lines:tui_textedit_init
    tui_textedit_cursor:tui_textedit_init tui_textedit_render:tui_textedit_init
    tui_textedit_summary:tui_textedit_init
    tui_textedit_set_wrap:tui_textedit_init tui_textedit_wrapped:tui_textedit_init
    tui_textedit_wrap_rows:tui_textedit_init
    tui_cmdline_free:tui_cmdline_init tui_cmdline_register:tui_cmdline_init
    tui_cmdline_count:tui_cmdline_init tui_cmdline_help:tui_cmdline_init
    tui_cmdline_name:tui_cmdline_init tui_cmdline_handle:tui_cmdline_init
    tui_cmdline_is_open:tui_cmdline_init tui_cmdline_message:tui_cmdline_init
    tui_cmdline_render:tui_cmdline_init
    tui_md_render_marked:tui_mdview_init tui_md_strip_marks:tui_mdview_init
    tui_md_render:tui_mdview_init tui_mdview_free:tui_mdview_init
    tui_mdview_set_text:tui_mdview_init tui_mdview_set_plain:tui_mdview_init
    tui_mdview_lines:tui_mdview_init tui_mdview_top:tui_mdview_init
    tui_mdview_scroll:tui_mdview_init tui_mdview_scroll_to:tui_mdview_init
    tui_mdview_scroll_end:tui_mdview_init tui_mdview_handle:tui_mdview_init
    tui_mdview_render:tui_mdview_init
    tui_sgrview_free:tui_sgrview_init tui_sgrview_set_text:tui_sgrview_init tui_sgrview_lines:tui_sgrview_init tui_sgrview_top:tui_sgrview_init
    tui_sgrview_scroll:tui_sgrview_init tui_sgrview_scroll_to:tui_sgrview_init tui_sgrview_scroll_end:tui_sgrview_init tui_sgrview_handle:tui_sgrview_init tui_sgrview_render:tui_sgrview_init)
set(TUIKIT_MAN3_ALIASES ${TUIKIT_MAN3_ALIASES} CACHE INTERNAL "")

set(TUIKIT_MAN_OUT "${CMAKE_BINARY_DIR}/man")
# The installed pages: the same, with the series in the extension (3tuikit03),
# so that they do not collide with those of another series.
set(TUIKIT_MAN_STAGE "${CMAKE_BINARY_DIR}/man-install")
set(TUIKIT_MAN_GZ "")
foreach(_src IN LISTS TUIKIT_MAN3_SRC TUIKIT_MAN7_SRC TUIKIT_MAN1_SRC)
    get_filename_component(_name "${_src}" NAME)
    string(REGEX REPLACE ".*\\." "" _sec "${_name}")
    set(_dst "${TUIKIT_MAN_OUT}/man${_sec}/${_name}")
    # Copy, then compress in place; -n keeps the build reproducible.
    add_custom_command(
        OUTPUT  "${_dst}.gz"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${TUIKIT_MAN_OUT}/man${_sec}"
        COMMAND "${CMAKE_COMMAND}" -E copy "${_src}" "${_dst}"
        COMMAND gzip -9nf "${_dst}"
        DEPENDS "${_src}"
        COMMENT "Compressing man page ${_name}")
    list(APPEND TUIKIT_MAN_GZ "${_dst}.gz")

    set(_inst "${TUIKIT_MAN_STAGE}/man${_sec}/${_name}${TUIKIT_MAN_SUFFIX}.gz")
    add_custom_command(
        OUTPUT  "${_inst}"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${TUIKIT_MAN_STAGE}/man${_sec}"
        COMMAND "${CMAKE_COMMAND}" "-DSRC=${_src}"
                "-DDST=${TUIKIT_MAN_STAGE}/man${_sec}/${_name}${TUIKIT_MAN_SUFFIX}"
                "-DSUFFIX=${TUIKIT_MAN_SUFFIX}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/man-stage.cmake"
        DEPENDS "${_src}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/man-stage.cmake")
    list(APPEND TUIKIT_MAN_GZ "${_inst}")
endforeach()

set(TUIKIT_MAN_LINKS "")
foreach(_alias IN LISTS TUIKIT_MAN3_ALIASES)
    string(REPLACE ":" ";" _pair "${_alias}")
    list(GET _pair 0 _from)
    list(GET _pair 1 _to)
    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/man/man3/${_to}.3")
        message(FATAL_ERROR "man alias ${_from} points to a missing page ${_to}.3")
    endif()
    add_custom_command(
        OUTPUT  "${TUIKIT_MAN_OUT}/man3/${_from}.3.gz"
        COMMAND "${CMAKE_COMMAND}" -E create_symlink
                "${_to}.3.gz" "${TUIKIT_MAN_OUT}/man3/${_from}.3.gz"
        DEPENDS "${TUIKIT_MAN_OUT}/man3/${_to}.3.gz")
    list(APPEND TUIKIT_MAN_LINKS "${TUIKIT_MAN_OUT}/man3/${_from}.3.gz")

    set(_inst "${TUIKIT_MAN_STAGE}/man3/${_from}.3${TUIKIT_MAN_SUFFIX}.gz")
    add_custom_command(
        OUTPUT  "${_inst}"
        COMMAND "${CMAKE_COMMAND}" -E create_symlink
                "${_to}.3${TUIKIT_MAN_SUFFIX}.gz" "${_inst}"
        DEPENDS "${TUIKIT_MAN_STAGE}/man3/${_to}.3${TUIKIT_MAN_SUFFIX}.gz")
    list(APPEND TUIKIT_MAN_LINKS "${_inst}")
endforeach()
add_custom_target(tuikit_man ALL DEPENDS ${TUIKIT_MAN_GZ} ${TUIKIT_MAN_LINKS})

# ---------------------------------------------------------------------------
# Debian documentation: copyright and changelog, which lintian requires in
# every binary package.
# ---------------------------------------------------------------------------
set(TUIKIT_MAINTAINER "Péter Császár <csjpeter@gmail.com>")
set(TUIKIT_PKG_RUNTIME "libtuikit${TUIKIT_SERIES}")
set(TUIKIT_PKG_DEV     "libtuikit${TUIKIT_SERIES}-dev")

file(WRITE "${CMAKE_BINARY_DIR}/debian-doc/copyright"
"Format: https://www.debian.org/doc/packaging-manuals/copyright-format/1.0/
Upstream-Name: libtuikit
Source: https://github.com/csjpeter/libtuikit

Files: *
Copyright: 2026 Peter Csaszar (Császár Péter)
License: GPL-3

License: GPL-3
 This program is free software: you can redistribute it and/or modify it
 under the terms of the GNU General Public License as published by the Free
 Software Foundation, version 3 of the License.
 .
 This program is distributed in the hope that it will be useful, but WITHOUT
 ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
 more details.
 .
 On Debian systems, the complete text of the GNU General Public License
 version 3 can be found in /usr/share/common-licenses/GPL-3.
")

string(TIMESTAMP TUIKIT_CHANGELOG_DATE "%a, %d %b %Y %H:%M:%S +0000" UTC)

function(tuikit_write_changelog _pkg)
    set(_dir "${CMAKE_BINARY_DIR}/debian-doc/${_pkg}")
    file(WRITE "${_dir}/changelog"
"${_pkg} (${TUIKIT_VERSION}) stable; urgency=medium

  * Build from git commit ${TUIKIT_GIT_COMMIT}.
  * 0.3.9: tuikit-gallery (TUI-185): a program with a page for every widget
    header, each widget live with every feature, installed with the
    development package as tuikit-gallery-0.3 with its manual page.  No
    change of the interface.
  * 0.3.8: tui_tree_text, tui_tree_row_style, tui_tree_set_flags (TUI-184):
    the tree draws the depth before the marker, a branch bold in the accent
    colour and a leaf plain, and Enter opens a branch marked as having no
    view of its own.  Added to the interface of 0.3.7, nothing removed.
  * 0.3.7: tui_header_set_notice_role (TUI-183): the notice of the header
    takes the role, not a style that must equal the error role of the
    scheme as it is at the call; a scheme loaded again in between cannot
    refuse it.  Added to the interface of 0.3.6, nothing removed.
  * 0.3.6: the Markdown box and tui_md_render take time about linear in the
    document (TUI-181): the scans for a closing mark, a closing bracket and
    a link in the rendering no longer start again for each opener.  No
    interface change.
  * 0.3.5: the view description is Markdown in the document box, its
    definitions with a hanging indent (TUI-169): tui_mdview renders
    definition lists (a term, then ": " lines), wide with the term beside
    the definition, narrow with the term alone and the definition indented
    by 4, and aligns legend entries ("`N` new").  tui_viewdoc_more gives a
    column an expansion of its short title, a legend of coloured marks, a
    detail and a dim reference (tui_viewdoc_set_more,
    tui_viewdoc_markdown); tui_viewdoc_check_abbrev and tui_viewdoc_check_cell
    report a short form without its expansion.  A registered column without
    a title stands for a table column without one.  Added to the interface
    of 0.3.4, nothing removed.
  * 0.3.4: failures are no longer read as valid data (TUI-168):
    tui_tty_raw_restore reports a mode that was not put back, and
    tui_readline and the password reads return an error then; a read error
    of tui_readline on a non-terminal is TUI_READLINE_EOF, not half a line;
    the file chooser shows a directory that cannot be read through, an
    entry whose facts cannot be read, and a start path that is too long
    (ENAMETOOLONG).  Added to the interface of 0.3.3, nothing removed.
  * 0.3.3: the colour depth and NO_COLOR are properties of the screen
    (tui_screen_set_colors, tui_screen_colors, tui_screen_set_no_color,
    tui_screen_no_color), taken from the environment when it is made; the
    widgets no longer read $TERM, $COLORTERM or $NO_COLOR (TUI-166).  A link
    of tui_mddoc that cannot be opened names the cause.  Added to the
    interface of 0.3.2, nothing removed.
  * 0.3.2: tui_mddoc, a ready Markdown document box (TUI-165): a title, a
    footer of keys, search with / n N, a contents view, links between local
    .md files and back.  Added to the interface of 0.3.1, nothing removed.
  * 0.3.1: renumbered from 3.1.0 to the experimental numbering (TUI-159), no
    epoch.  SONAME libtuikit.so.0.3, packages libtuikit0.3 and
    libtuikit0.3-dev; headers in /usr/include/tuikit0.3/, libtuikit.so and .a
    in the tuikit0.3 library directory, pkg-config tuikit-0.3, CMake
    find_package(tuikit 0.3), man pages with the extension suffix tuikit03,
    schemes in /usr/share/libtuikit0.3/schemes.  The interface is that of
    3.1.0.  The older entries below keep their numbers.
  * 3.1.0: table columns have a data type (TUI-155): TUI_COL_IDENT,
    TUI_COL_DATE, TUI_COL_NUMBER or TUI_COL_TEXT in tui_table_col.flags.  An
    identifier, a date or a number is never cut: its column is as wide as its
    longest cell (width only a minimum; a fixed width, a weight or a FIT
    maximum on such a column is ignored).  Only text columns are cut, with an
    ellipsis, and take the free width.  When the typed columns do not fit, the
    table scrolls sideways (h/l and the arrows in tui_table_handle()) and says
    so on its last line.  Tables without a typed column are unchanged.
  * 3.0.0: not compatible; SOVERSION 3, package libtuikit3 (TUI-153).  The
    header shows only a severe error (owner, 2026-11-29):
    tui_header_set_notice() returns int and refuses (-1, EINVAL) a text in
    any style but TUI_STYLE_ERROR; an ok, progress, warning or plain notice
    is no longer drawn.  Warnings and information go to the program's log.
    New: tui_menu_set_log_counts(), the unacknowledged warnings (orange)
    and the errors and fatals (red) of the Log entry; a zero is not drawn.
    tui_menu grew (16 to 32 bytes).  The scheme directory is
    /usr/share/libtuikit3/schemes.  Rebuild dependants against libtuikit3
    and move their ok, progress and warning notices out of the header.
  * new: tui_html_render() (TUI-124): a bounded HTML subset (b, i, u, s, a,
    br, p, ul, ol, li, blockquote, pre, table, entities, style colour) as
    reflowed text, plain or with SGR; no script runs, nothing is loaded.
  * 2.0.0: SOVERSION 2, package libtuikit2 (TUI-135).  tui_scheme grew by
    the role warning (216 bytes), bold orange (index 208) by default, and the
    macro TUI_STYLE_WARNING; the menu's attention count draws with it.  The
    scheme directory is /usr/share/libtuikit2/schemes.  Rebuild dependants
    against libtuikit2.
  * new: tui_settingdialog (TUI-138): a description, one input with a hint
    and the buttons OK and Cancel; a validation callback refuses a value
    inside the dialog.
  * 1.4.0: new: tui_dialog_form, a tui_fieldset in a modal frame with the title
    and a key hint in the border (TUI-131), and tui_dialog_password(), a masked
    prompt that shows one star per character.
  * 1.3.0: new: tui_sgrview, a scrolling text view of text that carries ANSI SGR
    styles (TUI-122): bold, dim, italic, underline, strike, blink, reverse, 16,
    256 and 24-bit colour, kept across wrap and scroll.
  * 1.2.0: new: tui_mdview, the Markdown text view (TUI-117): headings, bold,
    italic, code, lists, quotes, tables and links, paragraphs reflowed to the
    width, scrolling, a plain fallback; tui_md_render(), tui_md_render_marked()
    and tui_md_strip_marks() give the same rendering as text.
  * 1.1.0: the action menu opens on '-' and ':' is left unbound (TUI-116):
    TUI_KC_MENU is '-', TUI_KC_UNREAD is gone ('+' toggles read and unread;
    TUI_VERB_UNREAD stays in the enum, unused, so the values do not move),
    the key help shows '-' for the menu-only actions.  New: tui_cmdline, the
    vim-like command line opened by ':' (tui_cmdline_init(), _register(),
    _handle(), _render(), ...).  Programs rebuild with TUI_KC_MENU and
    drop TUI_KC_UNREAD.
  * 1.0.0: SOVERSION 1, package libtuikit1 (TUI-110).  tui_scheme grew by
    the roles scrollbar.track and scrollbar.thumb (204 bytes); every
    scrolling widget, dialog and help overlay draws a scroll bar at its
    right edge when its content is longer than its area.  The scheme
    directory is /usr/share/libtuikit1/schemes, so that libtuikit0 and
    libtuikit1 install side by side.  Rebuild dependants against libtuikit1.
  * 0.14.0: the widgets draw with the roles of the active colour scheme
    (TUI-65).  The TUI_STYLE_HEADER, _SELECTION, _ACCENT, _OK, _ERROR, _HINT
    and _PROGRESS macros became run-time lookups (still values, no longer
    constants: not usable as static initialisers).  New:
    tui_selection_style().  The built-in input.focus role has no attribute.
  * 0.13.0: colour schemes (TUI-64): scheme files, the tuikit.conf selector
    and /usr/share/libtuikit/schemes/default.scheme.  New: tui_scheme_load(),
    tui_scheme_style(), tui_scheme_init(), tui_color_reduce() and the
    strike and blink attributes.
  * 0.12.0: every entry of the action menu has a quick key (TUI-62), shown
    in the accent colour at the left; the library assigns it, and the same
    verb gets the same letter in every program.  New:
    tui_keytable_assign_quick(), tui_actionmenu_open_keys().
  * The per-change history is the git history; this file exists because
    Debian policy requires a changelog in every binary package.

 -- ${TUIKIT_MAINTAINER}  ${TUIKIT_CHANGELOG_DATE}
")
    add_custom_command(
        OUTPUT  "${_dir}/changelog.gz"
        COMMAND "${CMAKE_COMMAND}" -E copy "${_dir}/changelog" "${_dir}/changelog.tmp"
        COMMAND gzip -9nf "${_dir}/changelog.tmp"
        COMMAND "${CMAKE_COMMAND}" -E rename "${_dir}/changelog.tmp.gz" "${_dir}/changelog.gz"
        DEPENDS "${_dir}/changelog"
        COMMENT "Compressing changelog for ${_pkg}")
    add_custom_target("tuikit_changelog_${_pkg}" ALL DEPENDS "${_dir}/changelog.gz")
endfunction()

tuikit_write_changelog("${TUIKIT_PKG_RUNTIME}")
tuikit_write_changelog("${TUIKIT_PKG_DEV}")

# ---------------------------------------------------------------------------
# Install rules: the list of what the software consists of.
#
#   runtime  libtuikit.so.S                     -> libtuikitS
#   dev      headers, libtuikit.so, .a, pkg-config, CMake package,
#            man pages (3 and 7)                -> libtuikitS-dev
# S is the series; every file of the dev package carries it in its path.
# ---------------------------------------------------------------------------
include(CMakePackageConfigHelpers)

install(TARGETS tuikit tuikit_static
        EXPORT tuikitTargets
        LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
                COMPONENT runtime
                NAMELINK_SKIP
        ARCHIVE DESTINATION "${TUIKIT_INSTALL_DEVLIBDIR}"
                COMPONENT dev)
# The linker name, in the series directory: -L of that directory finds it, and
# the program records the SONAME.
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/devlink")
file(CREATE_LINK "../libtuikit.so.${TUIKIT_SERIES}"
     "${CMAKE_BINARY_DIR}/devlink/libtuikit.so" SYMBOLIC)
install(FILES "${CMAKE_BINARY_DIR}/devlink/libtuikit.so"
        DESTINATION "${TUIKIT_INSTALL_DEVLIBDIR}"
        COMPONENT dev)
install(FILES ${TUIKIT_PUBLIC_HEADERS}
        DESTINATION "${TUIKIT_INSTALL_INCLUDEDIR}/tuikit"
        COMPONENT dev)

install(EXPORT tuikitTargets
        NAMESPACE tuikit::
        DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/tuikit-${TUIKIT_SERIES}"
        COMPONENT dev)

configure_package_config_file(
    "${CMAKE_SOURCE_DIR}/cmake/tuikitConfig.cmake.in"
    "${CMAKE_BINARY_DIR}/tuikitConfig.cmake"
    INSTALL_DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/tuikit-${TUIKIT_SERIES}")
write_basic_package_version_file(
    "${CMAKE_BINARY_DIR}/tuikitConfigVersion.cmake"
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMinorVersion)
install(FILES "${CMAKE_BINARY_DIR}/tuikitConfig.cmake"
              "${CMAKE_BINARY_DIR}/tuikitConfigVersion.cmake"
        DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/tuikit-${TUIKIT_SERIES}"
        COMPONENT dev)

configure_file("${CMAKE_SOURCE_DIR}/cmake/libtuikit.pc.in"
               "${CMAKE_BINARY_DIR}/tuikit-${TUIKIT_SERIES}.pc" @ONLY)
install(FILES "${CMAKE_BINARY_DIR}/tuikit-${TUIKIT_SERIES}.pc"
        DESTINATION "${CMAKE_INSTALL_LIBDIR}/pkgconfig"
        COMPONENT dev)

install(FILES "${CMAKE_SOURCE_DIR}/data/schemes/default.scheme"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/libtuikit${TUIKIT_SERIES}/schemes"
        COMPONENT runtime)

install(DIRECTORY "${TUIKIT_MAN_STAGE}/man1" "${TUIKIT_MAN_STAGE}/man3" "${TUIKIT_MAN_STAGE}/man7"
        DESTINATION "${CMAKE_INSTALL_MANDIR}"
        COMPONENT dev)

# tuikit-gallery, a program of the development package (TUI-185).
if(TUIKIT_TOP_LEVEL)
    add_subdirectory(examples/gallery)
endif()

install(FILES "${CMAKE_BINARY_DIR}/debian-doc/copyright"
              "${CMAKE_BINARY_DIR}/debian-doc/${TUIKIT_PKG_RUNTIME}/changelog.gz"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/${TUIKIT_PKG_RUNTIME}"
        COMPONENT runtime)
install(FILES "${CMAKE_BINARY_DIR}/debian-doc/copyright"
              "${CMAKE_BINARY_DIR}/debian-doc/${TUIKIT_PKG_DEV}/changelog.gz"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/doc/${TUIKIT_PKG_DEV}"
        COMPONENT dev)

# lintian overrides: the XB- build metadata fields (see the file).
foreach(_comp_pkg IN ITEMS "runtime:${TUIKIT_PKG_RUNTIME}" "dev:${TUIKIT_PKG_DEV}")
    string(REPLACE ":" ";" _cp "${_comp_pkg}")
    list(GET _cp 0 _comp)
    list(GET _cp 1 PACKAGE)
    configure_file("${CMAKE_SOURCE_DIR}/debian/lintian-overrides"
                   "${CMAKE_BINARY_DIR}/debian-doc/${PACKAGE}/lintian-overrides" @ONLY)
    install(FILES "${CMAKE_BINARY_DIR}/debian-doc/${PACKAGE}/lintian-overrides"
            DESTINATION "${CMAKE_INSTALL_DATADIR}/lintian/overrides"
            RENAME "${PACKAGE}"
            COMPONENT ${_comp})
endforeach()

# ===========================================================================
# Packaging (CPack)
#
# All package metadata lives here and nowhere else: no debian/control, no
# .spec file.  manage.sh only configures a Release build and calls CPack.
# See policies/packaging-and-release-model.md.
# ===========================================================================
set(CPACK_PACKAGE_NAME          "libtuikit")
set(CPACK_PACKAGE_VERSION       "${TUIKIT_VERSION}")
set(CPACK_PACKAGE_CONTACT       "${TUIKIT_MAINTAINER}")
set(CPACK_PACKAGE_VENDOR        "csjpeter")
set(CPACK_PACKAGE_HOMEPAGE_URL  "https://github.com/csjpeter/libtuikit")
# No CPACK_PACKAGE_DESCRIPTION_SUMMARY: CPackDeb would prepend it to each
# component's description, and the first line of each is its own synopsis.
set(CPACK_STRIP_FILES ON)
# Without this the directory modes come from the building user's umask.
set(CPACK_INSTALL_DEFAULT_DIRECTORY_PERMISSIONS
    OWNER_READ OWNER_WRITE OWNER_EXECUTE
    GROUP_READ GROUP_EXECUTE
    WORLD_READ WORLD_EXECUTE)

set(CPACK_GENERATOR "DEB;RPM")
set(CPACK_DEB_COMPONENT_INSTALL ON)
set(CPACK_RPM_COMPONENT_INSTALL ON)
set(CPACK_COMPONENTS_ALL runtime dev)
set(CPACK_COMPONENTS_GROUPING IGNORE)

# --- Debian ----------------------------------------------------------------
set(CPACK_DEBIAN_PACKAGE_MAINTAINER "${TUIKIT_MAINTAINER}")
set(CPACK_DEBIAN_PACKAGE_PRIORITY   "optional")
set(CPACK_DEBIAN_PACKAGE_HOMEPAGE   "${CPACK_PACKAGE_HOMEPAGE_URL}")
# Discovered from the binaries rather than guessed by hand.
set(CPACK_DEBIAN_PACKAGE_SHLIBDEPS  ON)

execute_process(COMMAND dpkg --print-architecture
                OUTPUT_VARIABLE TUIKIT_DEB_ARCH
                OUTPUT_STRIP_TRAILING_WHITESPACE
                RESULT_VARIABLE _tuikit_arch_rc)
if(NOT _tuikit_arch_rc EQUAL 0 OR NOT TUIKIT_DEB_ARCH)
    set(TUIKIT_DEB_ARCH "amd64")
endif()

# The finished packages, and nothing else, go to build/packages/: CPack's
# own staging tree (_CPack_Packages) stays in the build directory.
# manage.sh empties the directory before each run, so it holds exactly one
# run's packages (policies/packaging-and-release-model.md, "Where the
# output goes").
set(CPACK_OUTPUT_FILE_PREFIX "${CMAKE_BINARY_DIR}/packages")

set(CPACK_DEBIAN_RUNTIME_PACKAGE_NAME    "${TUIKIT_PKG_RUNTIME}")
set(CPACK_DEBIAN_RUNTIME_PACKAGE_SECTION "libs")
# shlibs file and the ldconfig trigger, so packages linking the library get
# a correct dependency on it.  (CPackDeb has no per-component switch for
# this; the dev package has no shared object, so the global one affects
# only the runtime package.)
set(CPACK_DEBIAN_PACKAGE_GENERATE_SHLIBS ON)
# ">=", not CPack's default "=": within one SOVERSION the ABI only grows, so
# a program built against this version runs on every later one.  With "="
# every dependant pins the exact version, and apt removes it to install an
# upgrade of the library (TUI-6).
set(CPACK_DEBIAN_PACKAGE_GENERATE_SHLIBS_POLICY ">=")
set(CPACK_DEBIAN_RUNTIME_FILE_NAME
    "${TUIKIT_PKG_RUNTIME}_${TUIKIT_VERSION}_${TUIKIT_BUILD_STAMP}_${TUIKIT_GIT_COMMIT}_${TUIKIT_DEB_ARCH}.deb")
set(CPACK_COMPONENT_RUNTIME_DESCRIPTION
"Terminal user interface toolkit for full-screen C programs
libtuikit gives a full-screen terminal program raw mode and its reliable
restoration, size and resize events, decoded keys, a diffed cell screen,
clipped drawing, and list, text, line-editing and dialog widgets, with no
dependency beyond the C library.

This package contains the shared library.")

set(CPACK_DEBIAN_DEV_PACKAGE_NAME    "${TUIKIT_PKG_DEV}")
set(CPACK_DEBIAN_DEV_PACKAGE_SECTION "libdevel")
set(CPACK_DEBIAN_DEV_PACKAGE_DEPENDS "${TUIKIT_PKG_RUNTIME} (= ${TUIKIT_VERSION})")
set(CPACK_DEBIAN_DEV_FILE_NAME
    "${TUIKIT_PKG_DEV}_${TUIKIT_VERSION}_${TUIKIT_BUILD_STAMP}_${TUIKIT_GIT_COMMIT}_${TUIKIT_DEB_ARCH}.deb")
set(CPACK_COMPONENT_DEV_DESCRIPTION
"Terminal user interface toolkit for full-screen C programs - development
libtuikit gives a full-screen terminal program raw mode and its reliable
restoration, size and resize events, decoded keys, a diffed cell screen,
clipped drawing, and list, text, line-editing and dialog widgets, with no
dependency beyond the C library.

This package contains the headers, the static library, the pkg-config
and CMake package files, and the manual pages.")

# Build date and commit as XB- control fields, and an ldconfig trigger in
# place of CPack's ldconfig calls.  See cmake/deb-post-build.cmake.
set(CPACK_POST_BUILD_SCRIPTS "${CMAKE_SOURCE_DIR}/cmake/deb-post-build.cmake")
# CPACK_-prefixed, because only those reach a post-build script.
set(CPACK_TUIKIT_GIT_COMMIT "${TUIKIT_GIT_COMMIT}")
set(CPACK_TUIKIT_BUILD_DATE "${TUIKIT_BUILD_DATE}")

# --- RPM -------------------------------------------------------------------
set(CPACK_RPM_PACKAGE_LICENSE "GPL-3.0-only")
set(CPACK_RPM_PACKAGE_GROUP   "Development/Libraries")
set(CPACK_RPM_RUNTIME_PACKAGE_SUMMARY
    "Terminal user interface toolkit for full-screen C programs")
set(CPACK_RPM_DEV_PACKAGE_SUMMARY
    "Terminal user interface toolkit for full-screen C programs - development")
set(CPACK_RPM_RUNTIME_PACKAGE_NAME "libtuikit")
set(CPACK_RPM_DEV_PACKAGE_NAME     "libtuikit-devel")
set(CPACK_RPM_DEV_PACKAGE_REQUIRES "libtuikit = ${TUIKIT_VERSION}")
set(CPACK_RPM_PACKAGE_AUTOREQPROV ON)
set(CPACK_RPM_RUNTIME_FILE_NAME RPM-DEFAULT)
set(CPACK_RPM_DEV_FILE_NAME RPM-DEFAULT)
# Directories the system already owns must not be claimed by this package.
set(CPACK_RPM_EXCLUDE_FROM_AUTO_FILELIST_ADDITION
    /usr/share/man /usr/share/man/man1 /usr/share/man/man3 /usr/share/man/man7
    /usr/share/doc /usr/lib64/pkgconfig /usr/lib64/cmake
    /usr/lib/pkgconfig /usr/lib/cmake /usr/share/lintian
    /usr/share/lintian/overrides)

include(CPack)
