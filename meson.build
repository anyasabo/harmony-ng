# Host build of the test programs: `meson setup build/meson && meson test -C build/meson`.
# Each file of payload/source that tests share is compiled one time (payload_lib), and ninja
# rebuilds only what changed. tests/run_mock_suite.sh still runs the same tests the old way.
project('harmony-ng', 'c',
  meson_version: '>=1.4.0',
  # -Wall -O2, as in tests/run_mock_suite.sh
  default_options: ['warning_level=1', 'optimization=2', 'debug=false', 'b_staticpic=false'],
)

# A call without a prototype is an error on every gcc (gcc makes it an error only from 14 on).
# Meson defines _FILE_OFFSET_BITS=64 for every C file. The old gcc commands did not, and with it
# glibc declares open() as open64(): tests/mock_hardware.c defines both, so it no longer compiles.
add_project_arguments('-Werror=implicit-function-declaration', '-U_FILE_OFFSET_BITS', language: 'c')

cc = meson.get_compiler('c')
dep_m = cc.find_library('m', required: false)
dep_dl = cc.find_library('dl', required: false)
dep_pthread = dependency('threads')
repo_root = meson.project_source_root()
payload_inc = include_directories('payload/source', 'payload/source/remote')

# One static library for each shared file. A test links them with link_whole: the same objects
# that the old gcc command compiled into it.
payload_lib = {}
foreach f : [
  'payload/source/bt_migrate.c',
  'payload/source/cJSON.c',
  'payload/source/config_sanitize.c',
  'payload/source/custom_icon_registry.c',
  'payload/source/flash_image.c',
  'payload/source/hbus_config.c',
  'payload/source/hub_btstack/bt_hid_queue.c',
  'payload/source/hub_btstack/bt_le_pair_window.c',
  'payload/source/hub_btstack/bt_reconnect_queue.c',
  'payload/source/hub_events.c',
  'payload/source/hub_mdns.c',
  'payload/source/hw_action.c',
  'payload/source/hw_hold.c',
  'payload/source/icon_pack.c',
  'payload/source/ir_encoder.c',
  'payload/source/ir_i2s.c',
  'payload/source/mfg_id.c',
  'payload/source/remote/remote_battery.c',
  'payload/source/remote/remote_config.c',
  'payload/source/remote/remote_fb.c',
  'payload/source/remote/remote_flightlog.c',
  'payload/source/remote/remote_i18n.c',
  'payload/source/remote/remote_input.c',
  'payload/source/remote/remote_link.c',
  'payload/source/remote/remote_migrate.c',
  'payload/source/remote/remote_nav.c',
  'payload/source/remote/remote_platform.c',
  'payload/source/remote/remote_power.c',
  'payload/source/remote/remote_present.c',
  'payload/source/remote/remote_rf.c',
  'payload/source/remote/remote_rf_ota.c',
  'payload/source/remote/remote_rf_sync.c',
  'payload/source/remote/remote_state.c',
  'payload/source/remote/remote_theme.c',
  'payload/source/remote/remote_transition.c',
  'payload/source/remote/remote_ui.c',
  'payload/source/remote/remote_ui_activities.c',
  'payload/source/remote/remote_ui_activity.c',
  'payload/source/remote/remote_ui_devices.c',
  'payload/source/remote/remote_ui_favorites.c',
  'payload/source/remote/remote_ui_gestures.c',
  'payload/source/remote/remote_ui_help.c',
  'payload/source/remote/remote_ui_menu.c',
  'payload/source/remote/remote_ui_numpad.c',
  'payload/source/remote/remote_ui_pairing.c',
  'payload/source/remote/remote_ui_scroll.c',
  'payload/source/remote/remote_ui_settings.c',
  'payload/source/remote/remote_ui_settings_actions.c',
  'payload/source/remote/remote_ui_sleep.c',
  'payload/source/remote_stock_icons.c',
  'payload/source/rf_api.c',
  'payload/source/rf_button_list.c',
  'payload/source/rf_keymap.c',
  'payload/source/rf_state.c',
  'payload/source/sha256.c',
  'payload/source/sleep_timer.c',
  'payload/source/timezone_db.c',
  'payload/source/ws_server.c',
]
  payload_lib += {f: static_library(f.replace('/', '_').replace('.c', ''), f,
    include_directories: payload_inc,
  )}
endforeach

remote_core_libs = []
foreach n : ['remote_config', 'remote_fb', 'remote_i18n', 'remote_input', 'remote_power',
    'remote_battery', 'remote_flightlog', 'remote_present', 'remote_rf', 'remote_rf_ota',
    'remote_rf_sync', 'remote_state', 'remote_ui', 'remote_ui_activities', 'remote_ui_devices',
    'remote_ui_numpad', 'remote_ui_favorites', 'remote_ui_gestures', 'remote_ui_pairing',
    'remote_ui_menu', 'remote_ui_help', 'remote_ui_sleep', 'remote_ui_activity', 'remote_link',
    'remote_ui_settings', 'remote_ui_settings_actions', 'remote_theme', 'remote_ui_scroll',
    'remote_transition', 'remote_nav']
  remote_core_libs += payload_lib['payload/source/remote/' + n + '.c']
endforeach

fs = import('fs')
# hub_rf's source list is RF_SRCS in build/compile_all.sh. fs.read() makes a change there
# reconfigure the build.
rf_srcs = files(fs.read('build/compile_all.sh').split('\n    RF_SRCS="')[1].split('"')[0].split())
ota_test_pubkey = fs.read('tests/ota_test_pubkey.txt').strip()

subdir('tests')
