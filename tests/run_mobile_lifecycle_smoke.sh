#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Fast host-Qt smoke tests for native lifecycle, save rollback and cache retention.
# Called from the existing WSL Android build watcher, not GitHub Actions.
set -euo pipefail
repo="$(cd "$(dirname "$0")/.." && pwd)"
state_dir="${1:-$repo/.build-watcher}"
mkdir -p "$state_dir"

if ! command -v c++ >/dev/null || ! command -v pkg-config >/dev/null ||
   ! pkg-config --exists Qt5Widgets; then
    if [[ -n "${KRITA_QT_TEST_CONTAINER:-}" ]] && command -v docker >/dev/null &&
       docker exec "$KRITA_QT_TEST_CONTAINER" pkg-config --exists Qt5Widgets 2>/dev/null; then
        fixture=/home/appimage/persistent/remote-lifecycle-checks
        docker exec "$KRITA_QT_TEST_CONTAINER" mkdir -p "$fixture"
        tar -C "$repo" -cf - mobile_core tests apply_mobile_shell.py | docker exec -i "$KRITA_QT_TEST_CONTAINER" tar -xf - -C "$fixture"
        exec docker exec "$KRITA_QT_TEST_CONTAINER" bash "$fixture/tests/run_mobile_lifecycle_smoke.sh" "$fixture/state"
    fi
    echo "Native Qt lifecycle tests: NOT RUN (Qt5Widgets host development libraries unavailable)"
    echo "Native Qt lifecycle tests: Android build result does not validate these tests"
    exit 0
fi

# Cache only verified passes. Source/header changes force another run,
# while docs-only watcher ticks do not recompile unchanged desktop tests.
inputs=(
    "$repo/tests/run_mobile_lifecycle_smoke.sh"
    "$repo/apply_mobile_shell.py"
    "$repo/tests/run_liquify_snapshot_regression.py"
    "$repo/tests/qt_liquify_snapshot_fixture.cpp"
    "$repo/tests/qt_toolbar_startup.cpp"
    "$repo"/mobile_core/*.h
    "$repo/tests/qt_native_view_stack.cpp"
    "$repo/tests/qt_native_document_rollback.cpp"
    "$repo/tests/qt_canvas_resume_observer.cpp"
    "$repo/tests/qt_snap_reflow.cpp"
    "$repo/tests/qt_canvas_menu_dismiss.cpp"
    "$repo/tests/qt_menu_pages.cpp"
    "$repo/tests/qt_document_close_prompt.cpp"
    "$repo/tests/qt_phone_portrait.cpp"
    "$repo/tests/qt_mobile_toolbar_drag.cpp"
    "$repo/tests/qt_active_tool_parameters.cpp"
    "$repo/tests/qt_precise_drawing_controls.cpp"
    "$repo/tests/qt_project_library.cpp"
    "$repo/tests/qt_project_file_operations.cpp"
    "$repo/tests/qt_native_document_path_policy.cpp"
    "$repo/tests/qt_perspective_placement.cpp"
    "$repo/tests/mobile_layer_identity_regression.cpp"
    "$repo/tests/qt_android_document_intents.cpp"
    "$repo/tests/qt_studio_text_input.cpp"
    "$repo/tests/qt_keyboard_form.cpp"
    "$repo/mobile_core/android_document_intents.cpp"
    "$repo/tests/qt_scroll_input_focus.cpp"
    "$repo/tests/qt_project_preview_cache.cpp"
    "$repo/tests/qt_saved_version_archive.cpp"
    "$repo/tests/run_color_picker_regression.py"
    "$repo/tests/run_layer_options_regression.py"
    "$repo/tests/run_layer_refresh_regression.py"
    "$repo/tests/run_home_file_menu_regression.py"
    "$repo/mobile_core/color_workspace.h"
    "$repo/mobile_core/hue_wheel.h"
    "$repo/mobile_core/lighting_sphere.h"
    "$repo/mobile_core/menu_content.h"
    "$repo/mobile_core/file_format_picker.h"
    "$repo/mobile_core/export_options_menu.h"
    "$repo/mobile_core/document_close_prompt.h"
    "$repo/mobile_core/search_control.h"
    "$repo/mobile_core/layout_snap.h"
    "$repo/mobile_core/recent_colors.h"
    "$repo/mobile_core/touch_scroll.h"
    "$repo/mobile_core/native_view_stack.h"
    "$repo/mobile_core/lightweight_canvas_host.h"
    "$repo/mobile_core/native_document_rollback.h"
    "$repo/mobile_core/canvas_resume_observer.h"
    "$repo/mobile_core/view_identity_guard.h"
    "$repo/mobile_core/view_host_port.h"
    "$repo/mobile_core/host_services.h"
    "$repo/mobile_core/native_canvas_chrome.h"
    "$repo/mobile_core/project_preview_cache.h"
    "$repo/mobile_core/saved_version_archive.h"
    "$repo/mobile_core/mobile_draft_recovery.h"
)
# These headers are included transitively by the tested native host.
# Include the host Qt version too: a previously passing binary is not
# evidence of compatibility after WSL upgrades its Qt development kit.
fingerprint="$(
    { sha256sum "${inputs[@]}"; pkg-config --modversion Qt5Core Qt5Widgets; } |
        sha256sum | cut -d ' ' -f 1
)"
stamp="$state_dir/.native-qt-lifecycle-pass"
if [[ -s "$stamp" && "$(cat "$stamp")" == "$fingerprint" ]]; then
    echo "Native Qt lifecycle tests: PASS (cached identical sources)"
    exit 0
fi

out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT
for name in qt_toolbar_startup qt_native_view_stack qt_native_document_rollback qt_canvas_resume_observer qt_snap_reflow qt_canvas_menu_dismiss qt_menu_pages qt_document_close_prompt qt_phone_portrait qt_mobile_toolbar_drag qt_active_tool_parameters qt_precise_drawing_controls qt_project_library qt_project_file_operations qt_native_document_path_policy qt_scroll_input_focus qt_project_preview_cache qt_saved_version_archive qt_perspective_placement mobile_layer_identity_regression qt_android_document_intents qt_studio_text_input qt_keyboard_form; do
    echo "Native Qt lifecycle tests: compiling $name"
    extra_flags=()
    if [[ "$name" == qt_toolbar_startup ]]; then
        extra_flags=(-fsanitize=address -fsanitize-address-use-after-scope -fno-omit-frame-pointer)
    fi
    modules=(Qt5Widgets)
    if [[ "$name" == qt_canvas_menu_dismiss || "$name" == qt_scroll_input_focus || "$name" == qt_menu_pages || "$name" == qt_document_close_prompt || "$name" == qt_phone_portrait || "$name" == qt_mobile_toolbar_drag || "$name" == qt_active_tool_parameters || "$name" == qt_precise_drawing_controls || "$name" == qt_keyboard_form ]]; then modules+=(Qt5Test); fi
    c++ -std=c++17 -fPIC -O1 -g "${extra_flags[@]}" -DKRITA_MOBILE_QT_TEST -I"$repo" \
        "$repo/tests/$name.cpp" -o "$out/$name" \
        $(pkg-config --cflags --libs "${modules[@]}")
    echo "Native Qt lifecycle tests: running $name"
    ASAN_OPTIONS=detect_leaks=0:detect_stack_use_after_return=1 QT_QPA_PLATFORM=offscreen "$out/$name"
done
python3 "$repo/tests/run_color_picker_regression.py"
python3 "$repo/tests/run_layer_options_regression.py"
python3 "$repo/tests/run_layer_refresh_regression.py"
python3 "$repo/tests/run_home_file_menu_regression.py"
native_count=27
if python3 "$repo/tests/run_liquify_snapshot_regression.py"; then
    native_count=28
else
    native_result=$?
    if [[ "$native_result" != 77 ]]; then exit "$native_result"; fi
fi
printf '%s\n' "$fingerprint" > "$stamp.tmp"
mv "$stamp.tmp" "$stamp"
echo "Native Qt lifecycle tests: PASS ($native_count executables; exact source fingerprint $fingerprint)"
