# The C unit tests of tests/suite.d/01-unit-tests-a.sh and 26-unit-tests-b.sh (see ../meson.build).
libmock = shared_module('mock_hardware', 'mock_hardware/mock_hardware.c',
  name_prefix: 'lib',
  dependencies: dep_dl,
)
mock_run = find_program('mock_run.sh')

# The environment of tests/run_mock_suite.sh. meson test sets MALLOC_PERTURB_ to a random value
# and ASAN_OPTIONS to abort_on_error=1 when they are not set (mtest.py,
# SingleTestRunner). The values below are the defaults of glibc and ASan, so a result is
# the same as in the bash suite. A test env (for example detect_leaks=0) replaces them.
# Run `meson test --setup strict` for the Meson defaults.
add_test_setup('bash', is_default: true, env: {
  'MALLOC_PERTURB_': '0',
  'ASAN_OPTIONS': 'halt_on_error=1',
})
add_test_setup('strict')
python = find_program('python3')

sh = find_program('sh')
test('test_remote_migrate_sh', sh, args: [files('test_remote_migrate.sh')], suite: '01-unit-tests-a', workdir: repo_root, timeout: 120)
test('test_remote_supervisor_sh', sh, args: [files('test_remote_supervisor.sh')], suite: '01-unit-tests-a', workdir: repo_root, timeout: 120)
# The packed icon archives that tests/test_icon_pack.c and the registry read (test_icon_pack.py --fixture)
icon_pack_fixture = custom_target('icon_pack_fixture',
  output: ['icon_pack'],
  command: [python, files('test_icon_pack.py'), '--fixture', '@OUTPUT0@'],
  depend_files: files('../tools/icon_pack.py'),
)
icon_pack_dir = icon_pack_fixture.full_path()
icon_pack_define = '-DICON_PACK_ARCHIVES={"' + icon_pack_dir / 'icons.tar.gz' + '"}'

remote_extra_libs = [payload_lib['payload/source/remote_stock_icons.c'], payload_lib['payload/source/cJSON.c'], payload_lib['payload/source/sha256.c'], payload_lib['payload/source/timezone_db.c']]

# Files that several tests compile with the same test-only flags: one library for each flag set,
# so that each file compiles once. A test links one with 'link'.
rf_main_args = ['-include', 'sys/stat.h', '-include', 'time.h', '-Dmain=hub_rf_main']
hub_rf_lib = static_library('hub_rf_test', rf_srcs, files('../payload/source/cJSON.c'),
  include_directories: include_directories('../payload/source'),
  c_args: rf_main_args,
  dependencies: dep_pthread,  # -pthread, as the test executables compile with it
  build_by_default: false,
)
hub_rf_asan_lib = static_library('hub_rf_asan', rf_srcs, files('../payload/source/cJSON.c'),
  include_directories: include_directories('../payload/source'),
  c_args: ['-fsanitize=address'] + rf_main_args,
  dependencies: dep_pthread,  # -pthread, as the test executables compile with it
  build_by_default: false,
)
remote_asan_lib = static_library('remote_asan', files('../payload/source/remote/remote_config.c', '../payload/source/remote/remote_fb.c', '../payload/source/remote/remote_i18n.c', '../payload/source/remote/remote_input.c', '../payload/source/remote/remote_power.c', '../payload/source/remote/remote_battery.c', '../payload/source/remote/remote_flightlog.c', '../payload/source/remote/remote_present.c', '../payload/source/remote/remote_rf.c', '../payload/source/remote/remote_rf_ota.c', '../payload/source/remote/remote_rf_sync.c', '../payload/source/remote/remote_state.c', '../payload/source/remote/remote_ui.c', '../payload/source/remote/remote_ui_activities.c', '../payload/source/remote/remote_ui_devices.c', '../payload/source/remote/remote_ui_numpad.c', '../payload/source/remote/remote_ui_favorites.c', '../payload/source/remote/remote_ui_gestures.c', '../payload/source/remote/remote_ui_pairing.c', '../payload/source/remote/remote_ui_menu.c', '../payload/source/remote/remote_ui_help.c', '../payload/source/remote/remote_ui_sleep.c', '../payload/source/remote/remote_ui_activity.c', '../payload/source/remote/remote_link.c', '../payload/source/remote/remote_ui_settings.c', '../payload/source/remote/remote_ui_settings_actions.c', '../payload/source/remote/remote_theme.c', '../payload/source/remote/remote_ui_scroll.c', '../payload/source/remote/remote_transition.c', '../payload/source/remote/remote_nav.c', '../payload/source/remote_stock_icons.c', '../payload/source/cJSON.c', '../payload/source/sha256.c', '../payload/source/timezone_db.c'),
  include_directories: include_directories('../payload/source', '../payload/source/remote'),
  c_args: ['-fsanitize=address'],
  dependencies: dep_pthread,  # -pthread, as the test executables compile with it
  build_by_default: false,
)

# One dict for each C test. Keys:
#   name, suite   the test name and its bash group, tests/suite.d/SUITE.sh
#   exe           the program name, when it is not the test name
#   src           the files that this test compiles itself (the test, files with test-only flags)
#   lib           files of payload/source that the test links, compiled once (payload_lib)
#   remote        links the remote core: remote_core_libs and REMOTE_EXTRA
#   link          more static libraries to link whole (the flag-set libraries above)
#   inc           include folders (default: payload/source)
#   c_args, link_args, deps ('m', 'pthread', 'dl')
#   mock          '' no mock library, 'shared' the default /tmp/harmony_mock, 'private' a new
#                 HARMONY_MOCK_DIR for this test only (tests/mock_run.sh --mock-dir)
#   mock_opts     more mock_run.sh options (--role, --mkdir)
#   args, env, depends   as for test()
#   serial        the reason why the test cannot run with other tests. A 'shared' test is serial.
c_tests = [
  # tests/suite.d/01-unit-tests-a.sh
  {'name': 'test_mock_hardware', 'suite': '01-unit-tests-a', 'src': ['test_mock_hardware.c'], 'inc': [], 'mock': 'private'},
  {'name': 'test_remote_mock_ui', 'suite': '01-unit-tests-a', 'src': ['test_remote_mock_ui.c'], 'remote': true, 'inc': ['../payload/source', '../payload/source/remote'], 'deps': ['pthread', 'm'], 'mock': 'shared', 'serial': 'it writes /tmp/harmony_mock with system("mkdir -p ...")'},
  {'name': 'test_remote_key_release', 'suite': '01-unit-tests-a', 'src': ['test_remote_key_release.c'], 'remote': true, 'inc': ['../payload/source', '../payload/source/remote'], 'deps': ['pthread', 'm']},
  {'name': 'test_remote_key_counter', 'suite': '01-unit-tests-a', 'src': ['test_remote_key_counter.c'], 'remote': true, 'inc': ['../payload/source', '../payload/source/remote'], 'deps': ['pthread', 'm']},
  {'name': 'test_remote_numpad', 'suite': '01-unit-tests-a', 'src': ['test_remote_numpad.c'], 'remote': true, 'inc': ['../payload/source', '../payload/source/remote'], 'deps': ['pthread', 'm']},
  {'name': 'test_remote_gestures', 'suite': '01-unit-tests-a', 'src': ['test_remote_gestures.c'], 'remote': true, 'inc': ['../payload/source', '../payload/source/remote'], 'link_args': ['-Wl,--wrap=uname'], 'deps': ['pthread', 'm']},
  {'name': 'test_cjson_nesting', 'suite': '01-unit-tests-a', 'src': ['test_cjson_nesting.c'], 'lib': ['cJSON.c'], 'deps': ['m']},
  {'name': 'test_remote_key_wake', 'suite': '01-unit-tests-a', 'src': ['test_remote_key_wake.c'], 'remote': true, 'lib': ['mfg_id.c', 'remote/remote_migrate.c', 'remote/remote_platform.c'], 'inc': ['../payload/source', '../payload/source/remote'], 'link_args': ['-Wl,--wrap=system,--wrap=open,--wrap=settimeofday,--wrap=write,--wrap=ioctl,--wrap=render_screen'], 'deps': ['pthread', 'm'], 'mock': 'private', 'mock_opts': ['--role', 'remote']},
  {'name': 'test_activity_icons', 'suite': '01-unit-tests-a', 'src': ['test_activity_icons.c']},
  {'name': 'test_remote_i18n', 'suite': '01-unit-tests-a', 'src': ['test_remote_i18n.c'], 'lib': ['remote/remote_i18n.c']},
  {'name': 'test_remote_wdt_race', 'suite': '01-unit-tests-a', 'src': ['test_remote_wdt_race.c'], 'remote': true, 'inc': ['../payload/source', '../payload/source/remote'], 'deps': ['dl', 'pthread', 'm']},
  {'name': 'test_remote_help_clock', 'suite': '01-unit-tests-a', 'src': ['test_remote_help_clock.c'], 'remote': true, 'inc': ['../payload/source', '../payload/source/remote'], 'deps': ['pthread', 'm'], 'mock': 'private'},
  {'name': 'test_remote_migrate', 'suite': '01-unit-tests-a', 'src': ['test_remote_migrate.c'], 'lib': ['remote/remote_migrate.c'], 'inc': ['../payload/source/remote']},
  {'name': 'test_remote_platform', 'suite': '01-unit-tests-a', 'src': ['test_remote_platform.c'], 'lib': ['remote/remote_platform.c'], 'inc': ['../payload/source/remote'], 'c_args': ['-Wextra']},
  {'name': 'test_remote_battery', 'suite': '01-unit-tests-a', 'src': ['test_remote_battery.c'], 'lib': ['remote/remote_battery.c'], 'inc': ['../payload/source/remote']},
  {'name': 'test_remote_activity_sync', 'suite': '01-unit-tests-a', 'src': ['test_remote_activity_sync.c'], 'link': [remote_asan_lib], 'inc': ['../payload/source', '../payload/source/remote'], 'c_args': ['-fsanitize=address'], 'link_args': ['-fsanitize=address'], 'deps': ['pthread', 'm'], 'mock': 'private'},
  {'name': 'test_remote_flightlog', 'suite': '01-unit-tests-a', 'src': ['test_remote_flightlog.c', '../payload/source/remote/remote_flightlog.c'], 'inc': ['../payload/source/remote'], 'c_args': ['-pthread']},
  {'name': 'test_custom_icon_registry', 'suite': '01-unit-tests-a', 'src': ['test_custom_icon_registry.c'], 'lib': ['custom_icon_registry.c', 'icon_pack.c', 'cJSON.c', 'sha256.c'], 'deps': ['pthread', 'm'], 'mock': 'shared'},
  {'name': 'test_icon_pack_c', 'exe': 'test_icon_pack', 'suite': '01-unit-tests-a', 'src': ['test_icon_pack.c', '../payload/source/icon_pack.c'], 'c_args': ['-Wextra', icon_pack_define], 'deps': ['pthread'], 'args': [icon_pack_dir], 'depends': icon_pack_fixture},
  {'name': 'test_custom_icon_registry_pack', 'suite': '01-unit-tests-a', 'src': ['test_custom_icon_registry.c', '../payload/source/custom_icon_registry.c', '../payload/source/icon_pack.c', '../payload/source/cJSON.c', '../payload/source/sha256.c'], 'c_args': [icon_pack_define], 'deps': ['pthread', 'm'], 'mock': 'shared', 'args': [icon_pack_dir], 'depends': icon_pack_fixture},
  {'name': 'test_atomic_file', 'suite': '01-unit-tests-a', 'src': ['test_atomic_file.c'], 'c_args': ['-Wextra']},
  {'name': 'test_flash_image', 'suite': '01-unit-tests-a', 'src': ['test_flash_image.c'], 'lib': ['flash_image.c'], 'c_args': ['-Wextra']},
  {'name': 'test_remote_png_cache', 'suite': '01-unit-tests-a', 'src': ['test_remote_png_cache.c'], 'link': [remote_asan_lib], 'inc': ['../payload/source', '../payload/source/remote'], 'c_args': ['-fsanitize=address'], 'link_args': ['-fsanitize=address'], 'deps': ['pthread', 'm'], 'mock': 'private'},
  {'name': 'test_sanitize_activity_steps', 'suite': '01-unit-tests-a', 'src': ['test_sanitize_activity_steps.c'], 'lib': ['config_sanitize.c', 'cJSON.c'], 'deps': ['m']},
  {'name': 'test_sha256', 'suite': '01-unit-tests-a', 'src': ['test_sha256.c'], 'lib': ['sha256.c']},
  {'name': 'test_sntp_reply', 'suite': '01-unit-tests-a', 'src': ['test_sntp_reply.c', '../payload/source/hub_ntp.c'], 'c_args': ['-Wextra', '-pthread']},
  {'name': 'test_mqtt_connect_flags', 'suite': '01-unit-tests-a', 'src': ['test_mqtt_connect_flags.c', '../payload/source/mqtt_client.c'], 'c_args': ['-pthread']},
  {'name': 'test_ir_encoder', 'suite': '01-unit-tests-a', 'src': ['test_ir_encoder.c', '../payload/source/ir_encoder.c', '../payload/source/ir_i2s.c'], 'c_args': ['-pthread']},
  {'name': 'test_remote_png_pixel_limit', 'suite': '01-unit-tests-a', 'src': ['test_remote_png_pixel_limit.c'], 'remote': true, 'inc': ['../payload/source', '../payload/source/remote'], 'deps': ['pthread', 'm'], 'mock': 'private'},
  {'name': 'test_rf_button_list', 'suite': '01-unit-tests-a', 'src': ['test_rf_button_list.c'], 'lib': ['rf_button_list.c', 'cJSON.c'], 'deps': ['m']},
  {'name': 'test_rf_keymap_lock', 'suite': '01-unit-tests-a', 'src': ['test_rf_keymap_lock.c', '../payload/source/rf_keymap.c', '../payload/source/cJSON.c'], 'c_args': ['-fsanitize=address'], 'link_args': ['-fsanitize=address'], 'deps': ['pthread', 'm'], 'mock': 'shared'},
  {'name': 'test_remote_redraw_request', 'suite': '01-unit-tests-a', 'src': ['test_remote_redraw_request.c'], 'remote': true, 'inc': ['../payload/source', '../payload/source/remote'], 'link_args': ['-Wl,--wrap=fb_present'], 'deps': ['pthread', 'm'], 'mock': 'private'},
  # tests/suite.d/26-unit-tests-b.sh
  {'name': 'test_rf_companion_timeout', 'suite': '26-unit-tests-b', 'src': ['test_rf_companion_timeout.c'], 'lib': ['rf_keymap.c', 'cJSON.c'], 'deps': ['pthread', 'm']},
  {'name': 'test_rf_companion_race', 'suite': '26-unit-tests-b', 'src': ['test_rf_companion_race.c', '../payload/source/rf_keymap.c', '../payload/source/cJSON.c'], 'c_args': ['-fno-builtin-strncpy'], 'link_args': ['-Wl,--wrap=strncpy'], 'deps': ['pthread', 'm']},
  {'name': 'test_ir_capture', 'suite': '26-unit-tests-b', 'src': ['test_ir_capture.c'], 'lib': ['ir_encoder.c', 'ir_i2s.c'], 'deps': ['pthread'], 'args': ['tests/fixtures/ir/samsung36_volume_up.i2s']},
  {'name': 'test_remote_wake_catchup', 'suite': '26-unit-tests-b', 'src': ['test_remote_wake_catchup.c'], 'remote': true, 'inc': ['../payload/source', '../payload/source/remote'], 'deps': ['pthread', 'm'], 'mock': 'private'},
  {'name': 'test_action_lifecycle', 'suite': '26-unit-tests-b', 'src': ['test_action_lifecycle.c'], 'lib': ['hw_action.c', 'cJSON.c'], 'deps': ['m']},
  {'name': 'test_orch_current_activity', 'suite': '26-unit-tests-b', 'src': ['test_orch_current_activity.c'], 'lib': ['hw_hold.c', 'cJSON.c'], 'deps': ['pthread', 'm']},
  {'name': 'test_orch_holds', 'suite': '26-unit-tests-b', 'src': ['test_orch_holds.c'], 'lib': ['hw_hold.c', 'cJSON.c'], 'deps': ['pthread', 'm']},
  {'name': 'test_hw_hold', 'suite': '26-unit-tests-b', 'src': ['test_hw_hold.c'], 'lib': ['hw_hold.c'], 'c_args': ['-Wextra']},
  {'name': 'test_hub_log', 'suite': '26-unit-tests-b', 'src': ['test_hub_log.c'], 'c_args': ['-Wextra']},
  {'name': 'test_bt_state_migrate', 'suite': '26-unit-tests-b', 'src': ['test_bt_state_migrate.c'], 'lib': ['bt_migrate.c', 'cJSON.c'], 'c_args': ['-Wextra'], 'deps': ['m']},
  {'name': 'test_bt_hid_hex', 'suite': '26-unit-tests-b', 'src': ['test_bt_hid_hex.c'], 'inc': ['../payload/source/hub_btstack'], 'c_args': ['-Wextra']},
  {'name': 'test_mfg', 'suite': '26-unit-tests-b', 'src': ['test_mfg.c'], 'lib': ['mfg_id.c'], 'c_args': ['-Wextra']},
  {'name': 'test_ws_read_frame', 'suite': '26-unit-tests-b', 'src': ['test_ws_read_frame.c'], 'lib': ['ws_server.c'], 'c_args': ['-Wextra'], 'deps': ['pthread']},
  {'name': 'test_remote_stray_ota_data', 'suite': '26-unit-tests-b', 'src': ['test_remote_stray_ota_data.c'], 'remote': true, 'inc': ['../payload/source', '../payload/source/remote'], 'deps': ['pthread', 'm'], 'mock': 'private'},
  {'name': 'test_mdns_packet', 'suite': '26-unit-tests-b', 'src': ['test_mdns_packet.c'], 'lib': ['hub_mdns.c', 'cJSON.c'], 'c_args': ['-Wextra'], 'deps': ['m']},
  {'name': 'test_rf_push_targets', 'suite': '26-unit-tests-b', 'src': ['test_rf_push_targets.c'], 'link': [hub_rf_asan_lib], 'c_args': ['-fsanitize=address', '-include', 'sys/stat.h', '-include', 'time.h', '-Dmain=hub_rf_main'], 'link_args': ['-fsanitize=address'], 'deps': ['pthread', 'm'], 'mock': 'private'},
  {'name': 'test_rf_push_steps', 'suite': '26-unit-tests-b', 'src': ['test_rf_push_steps.c'], 'link': [hub_rf_asan_lib], 'c_args': ['-fsanitize=address', '-include', 'sys/stat.h', '-include', 'time.h', '-Dmain=hub_rf_main'], 'link_args': ['-fsanitize=address'], 'deps': ['pthread', 'm'], 'mock': 'private', 'mock_opts': ['--mkdir', 'data/harmony/config']},
  {'name': 'test_rf_push_button_icons', 'suite': '26-unit-tests-b', 'src': ['test_rf_push_button_icons.c'], 'link': [hub_rf_asan_lib], 'c_args': ['-fsanitize=address', '-include', 'sys/stat.h', '-include', 'time.h', '-Dmain=hub_rf_main'], 'link_args': ['-fsanitize=address'], 'deps': ['pthread', 'm'], 'mock': 'private', 'mock_opts': ['--mkdir', 'data/harmony/config']},
  {'name': 'test_rf_push_ui_opts', 'suite': '26-unit-tests-b', 'src': ['test_rf_push_ui_opts.c'], 'link': [hub_rf_asan_lib], 'c_args': ['-fsanitize=address', '-include', 'sys/stat.h', '-include', 'time.h', '-Dmain=hub_rf_main'], 'link_args': ['-fsanitize=address'], 'deps': ['pthread', 'm'], 'mock': 'private', 'mock_opts': ['--mkdir', 'data/harmony/config']},
  {'name': 'test_rf_switch_notice', 'suite': '26-unit-tests-b', 'src': ['test_rf_switch_notice.c'], 'link': [hub_rf_asan_lib], 'c_args': ['-fsanitize=address', '-include', 'sys/stat.h', '-include', 'time.h', '-Dmain=hub_rf_main'], 'link_args': ['-fsanitize=address'], 'deps': ['pthread', 'm'], 'mock': 'private', 'env': ['HARMONY_MOCK_ACTIVITY_FILES=1']},
  {'name': 'test_mqtt_client_io', 'suite': '26-unit-tests-b', 'src': ['test_mqtt_client_io.c', '../payload/source/mqtt_client.c'], 'c_args': ['-Wextra', '-pthread']},
  {'name': 'test_hbus_config', 'suite': '26-unit-tests-b', 'src': ['test_hbus_config.c'], 'lib': ['hbus_config.c', 'sha256.c', 'cJSON.c'], 'c_args': ['-Wextra'], 'deps': ['m'], 'args': ['tests/fixtures/ha/sample_config']},
  {'name': 'test_config_snap', 'suite': '26-unit-tests-b', 'src': ['test_config_snap.c', '../payload/source/cJSON.c'], 'c_args': ['-Wextra', '-O1', '-g', '-fsanitize=address', '-pthread'], 'link_args': ['-fsanitize=address'], 'deps': ['m']},
  {'name': 'test_config_keypath', 'suite': '26-unit-tests-b', 'src': ['test_config_keypath.c', '../payload/source/config_store.c', '../payload/source/resource_cache.c', '../payload/source/hw_action.c', '../payload/source/bt_migrate.c', '../payload/source/config_sanitize.c', '../payload/source/plugin_mgr.c', '../payload/source/http_util.c', '../payload/source/sha256.c', '../payload/source/cJSON.c', '../payload/source/net_action.c', '../payload/source/tls_client.c', '../payload/source/http_client.c'], 'c_args': ['-O1', '-g', '-fsanitize=address', '-pthread', '-DNET_NO_TLS'], 'link_args': ['-fsanitize=address'], 'deps': ['m'], 'mock': 'shared'},
  {'name': 'test_hub_events', 'suite': '26-unit-tests-b', 'src': ['test_hub_events.c'], 'lib': ['hub_events.c', 'cJSON.c'], 'c_args': ['-Wextra'], 'deps': ['pthread', 'm']},
  {'name': 'test_sleep_timer', 'suite': '26-unit-tests-b', 'src': ['test_sleep_timer.c'], 'lib': ['sleep_timer.c', 'hub_events.c', 'cJSON.c'], 'c_args': ['-Wextra'], 'deps': ['pthread', 'm']},
  {'name': 'test_rf_device_cmd_frame', 'suite': '26-unit-tests-b', 'src': ['test_rf_device_cmd_frame.c'], 'link': [hub_rf_asan_lib], 'c_args': ['-fsanitize=address', '-include', 'sys/stat.h', '-include', 'time.h', '-Dmain=hub_rf_main'], 'link_args': ['-fsanitize=address'], 'deps': ['pthread', 'm'], 'mock': 'private'},
  {'name': 'test_rf_status_json', 'suite': '26-unit-tests-b', 'src': ['test_rf_status_json.c'], 'lib': ['rf_state.c', 'rf_api.c', 'cJSON.c'], 'deps': ['pthread', 'm']},
  {'name': 'test_rf_key_counter', 'suite': '26-unit-tests-b', 'src': ['test_rf_key_counter.c'], 'link': [hub_rf_lib], 'c_args': ['-include', 'sys/stat.h', '-include', 'time.h', '-Dmain=hub_rf_main'], 'deps': ['pthread', 'm'], 'mock': 'private'},
  {'name': 'test_rf_model', 'suite': '26-unit-tests-b', 'src': ['test_rf_model.c'], 'lib': ['rf_state.c', 'rf_api.c', 'cJSON.c'], 'deps': ['pthread', 'm']},
  {'name': 'test_rf_battery', 'suite': '26-unit-tests-b', 'src': ['test_rf_battery.c'], 'lib': ['rf_state.c', 'rf_api.c', 'cJSON.c'], 'deps': ['pthread', 'm']},
  {'name': 'test_remote_selection_rebuild', 'suite': '26-unit-tests-b', 'src': ['test_remote_selection_rebuild.c'], 'remote': true, 'inc': ['../payload/source', '../payload/source/remote'], 'deps': ['pthread', 'm'], 'mock': 'private'},
  {'name': 'test_rf_ota_resume', 'suite': '26-unit-tests-b', 'src': ['test_rf_ota_resume.c'], 'lib': ['remote/remote_rf_ota.c', 'sha256.c'], 'inc': ['../payload/source', '../payload/source/remote'], 'serial': '/tmp/remote_ui.ota.gz, which test_rf_ota_lifecycle also writes'},
  {'name': 'test_rf_migrate', 'suite': '26-unit-tests-b', 'src': ['test_rf_migrate.c'], 'lib': ['rf_state.c', 'rf_api.c', 'cJSON.c'], 'deps': ['pthread', 'm']},
  {'name': 'test_rf_ota_lifecycle', 'suite': '26-unit-tests-b', 'src': ['test_rf_ota_lifecycle.c', '../payload/source/rf_state.c', '../payload/source/rf_sync.c', '../payload/source/rf_sleep.c', '../payload/source/rf_ota.c', '../payload/source/ota_verify.c', '../payload/source/tweetnacl.c', '../payload/source/sha256.c', '../payload/source/cJSON.c'], 'c_args': ['-DOTA_EXTRA_PUBKEY=' + ota_test_pubkey], 'deps': ['pthread', 'm'], 'mock': 'private'},
  {'name': 'test_ota_verify', 'suite': '26-unit-tests-b', 'src': ['test_ota_verify.c', '../payload/source/ota_verify.c', '../payload/source/tweetnacl.c', '../payload/source/sha256.c', '../payload/source/cJSON.c'], 'c_args': ['-DOTA_EXTRA_PUBKEY=' + ota_test_pubkey], 'deps': ['m']},
  {'name': 'test_rf_foreign_slot', 'suite': '26-unit-tests-b', 'src': ['test_rf_foreign_slot.c'], 'link': [hub_rf_lib], 'c_args': ['-include', 'sys/stat.h', '-include', 'time.h', '-Dmain=hub_rf_main'], 'deps': ['pthread', 'm'], 'mock': 'private'},
  {'name': 'test_ir_rx_decode', 'suite': '26-unit-tests-b', 'src': ['test_ir_rx_decode.c', '../payload/source/ir_i2s.c'], 'c_args': ['-pthread'], 'args': ['tests/fixtures/ir/samsung36_volume_up.i2s']},
  {'name': 'test_ir_blob', 'suite': '26-unit-tests-b', 'src': ['test_ir_blob.c', '../payload/source/ir_i2s.c'], 'c_args': ['-O1', '-g', '-fsanitize=address', '-pthread'], 'link_args': ['-fsanitize=address']},
  {'name': 'test_ir_tx_stall', 'suite': '26-unit-tests-b', 'src': ['test_ir_tx_stall.c', '../payload/source/ir_i2s.c'], 'c_args': ['-pthread'], 'mock': 'private'},
  {'name': 'test_ir_capture_mode_race', 'suite': '26-unit-tests-b', 'src': ['test_ir_capture_mode_race.c', '../payload/source/ir_i2s.c'], 'c_args': ['-pthread'], 'mock': 'private'},
  {'name': 'test_ir_learn_capture', 'suite': '26-unit-tests-b', 'src': ['test_ir_learn_capture.c', '../payload/source/ir_i2s.c'], 'c_args': ['-Wextra', '-pthread'], 'deps': ['m'], 'mock': 'private'},
  {'name': 'test_ir_learn_capture_race', 'suite': '26-unit-tests-b', 'src': ['test_ir_learn_capture.c', '../payload/source/ir_i2s.c'], 'c_args': ['-Wextra', '-O1', '-g', '-fsanitize=address', '-pthread', '-DIR_LEARN_GRACE_MS=0'], 'link_args': ['-fsanitize=address'], 'deps': ['m'], 'mock': 'private', 'args': ['race'], 'env': ['ASAN_OPTIONS=detect_leaks=0']},
  {'name': 'test_bt_release_timers', 'suite': '26-unit-tests-b', 'src': ['test_bt_release_timers.c'], 'inc': ['../payload/source/hub_btstack'], 'c_args': ['-Wextra']},
  {'name': 'test_bt_reconnect_queue', 'suite': '26-unit-tests-b', 'src': ['test_bt_reconnect_queue.c'], 'lib': ['hub_btstack/bt_reconnect_queue.c'], 'inc': ['../payload/source/hub_btstack'], 'c_args': ['-Wextra']},
  {'name': 'test_bt_le_pair_window', 'suite': '26-unit-tests-b', 'src': ['test_bt_le_pair_window.c'], 'lib': ['hub_btstack/bt_le_pair_window.c'], 'inc': ['../payload/source/hub_btstack'], 'c_args': ['-Wextra']},
  {'name': 'test_bt_hid_queue', 'suite': '26-unit-tests-b', 'src': ['test_bt_hid_queue.c'], 'lib': ['hub_btstack/bt_hid_queue.c'], 'inc': ['../payload/source/hub_btstack'], 'c_args': ['-Wextra']},
  {'name': 'test_bt_key_pipe', 'suite': '26-unit-tests-b', 'src': ['test_bt_key_pipe.c'], 'inc': ['../payload/source/hub_btstack'], 'c_args': ['-Wextra', '-Wno-format-truncation', '-Wno-stringop-truncation']},
  {'name': 'test_bt_key_handoff', 'suite': '26-unit-tests-b', 'src': ['test_bt_key_handoff.c'], 'lib': ['hw_action.c', 'cJSON.c'], 'link_args': ['-Wl,--wrap=open'], 'deps': ['m']},
  {'name': 'test_rf_key_queue', 'suite': '26-unit-tests-b', 'src': ['test_rf_key_queue.c'], 'lib': ['rf_keymap.c', 'cJSON.c'], 'deps': ['pthread', 'm']},
  {'name': 'test_bt_key_trace', 'suite': '26-unit-tests-b', 'src': ['test_bt_key_trace.c'], 'inc': ['../payload/source/hub_btstack'], 'c_args': ['-Wextra']},
]

deps_by_name = {'m': dep_m, 'pthread': dep_pthread, 'dl': dep_dl}
foreach t : c_tests
  libs = t.get('link', []) + (t.get('remote', false) ? remote_core_libs + remote_extra_libs : [])
  foreach l : t.get('lib', [])
    libs += payload_lib['payload/source/' + l]
  endforeach
  deps = []
  foreach d : t.get('deps', [])
    deps += deps_by_name[d]
  endforeach
  exe = executable(t.get('exe', t['name']), t['src'],
    include_directories: include_directories(t.get('inc', ['../payload/source'])),
    c_args: t.get('c_args', []),
    link_args: t.get('link_args', []),
    link_whole: libs,
    dependencies: deps,
  )
  mock = t.get('mock', '')
  if mock == ''
    cmd = exe
    args = t.get('args', [])
  else
    cmd = mock_run
    args = (mock == 'private' ? ['--mock-dir'] : []) + t.get('mock_opts', []) + [libmock, exe] + t.get('args', [])
  endif
  test(t['name'], cmd,
    args: args,
    env: t.get('env', []),
    depends: t.get('depends', []),
    suite: t['suite'],
    workdir: repo_root,
    timeout: 120,
    is_parallel: not (t.has_key('serial') or mock == 'shared'),
  )
endforeach

# Python tests. serial: the reason why the test cannot run with other tests.
py_tests = [
  # tests/suite.d/01-unit-tests-a.sh
  {'name': 'test_ui_escape_scan', 'suite': '01-unit-tests-a'},
  {'name': 'test_name_sanitize', 'suite': '01-unit-tests-a', 'serial': 'a fixed port'},
  {'name': 'test_icon_pack', 'suite': '01-unit-tests-a'},
  # tests/suite.d/26-unit-tests-b.sh
  {'name': 'test_init_log_cap', 'suite': '26-unit-tests-b'},
  {'name': 'test_log_levels_api', 'suite': '26-unit-tests-b', 'serial': 'a fixed port'},
  {'name': 'test_init_bt_reattach', 'suite': '26-unit-tests-b'},
  {'name': 'test_switched_marker', 'suite': '26-unit-tests-b', 'serial': 'a fixed port'},
  {'name': 'test_inventory_string_ids', 'suite': '26-unit-tests-b', 'serial': 'a fixed port'},
  {'name': 'test_live_key_gaps', 'suite': '26-unit-tests-b', 'serial': 'a fixed port'},
  {'name': 'test_key_trace', 'suite': '26-unit-tests-b', 'serial': 'a fixed port'},
  {'name': 'test_safe_reboot', 'suite': '26-unit-tests-b'},
  {'name': 'test_update_apply', 'suite': '26-unit-tests-b'},
  {'name': 'test_update_kernel6', 'suite': '26-unit-tests-b'},
  {'name': 'test_update_platform_guard', 'suite': '26-unit-tests-b'},
  {'name': 'test_update_time64_crossing', 'suite': '26-unit-tests-b'},
  {'name': 'test_bt_connect_commands', 'suite': '26-unit-tests-b', 'serial': 'a fixed port'},
  {'name': 'test_config_unreadable', 'suite': '26-unit-tests-b', 'serial': 'a fixed port'},
  {'name': 'test_co_simulation', 'suite': '26-unit-tests-b', 'env': {'HARMONY_MOCK_LIB': libmock.full_path()}, 'depends': libmock, 'serial': 'a fixed port'},
  {'name': 'test_activity_test_sequence', 'suite': '26-unit-tests-b', 'serial': 'a fixed port'},
  {'name': 'test_bt_power_link', 'suite': '26-unit-tests-b', 'serial': 'a fixed port'},
  {'name': 'test_step_hold', 'suite': '26-unit-tests-b', 'serial': 'a fixed port'},
  {'name': 'test_ui_imports', 'suite': '26-unit-tests-b'},
  {'name': 'test_activity_queue', 'suite': '26-unit-tests-b', 'serial': 'a fixed port'},
  {'name': 'test_activity_switches', 'suite': '26-unit-tests-b', 'serial': 'a fixed port'},
  {'name': 'test_activity_restore', 'suite': '26-unit-tests-b', 'serial': 'a fixed port'},
  {'name': 'test_activity_switch_timing', 'suite': '26-unit-tests-b', 'serial': 'a fixed port'},
  {'name': 'test_activity_save_match', 'suite': '26-unit-tests-b', 'serial': 'a fixed port'},
  {'name': 'test_config_cache_race', 'suite': '26-unit-tests-b', 'serial': 'a fixed port'},
  {'name': 'test_config_safe_writes', 'suite': '26-unit-tests-b', 'serial': 'a fixed port'},
  {'name': 'test_update_repo_setting', 'suite': '26-unit-tests-b', 'serial': 'a fixed port'},
  {'name': 'test_hub_boot_counter', 'suite': '26-unit-tests-b'},
  {'name': 'test_harmony_i2s_dma_uaf', 'suite': '26-unit-tests-b', 'serial': 'fixed paths (not checked)'},
]

foreach t : py_tests
  test(t['name'], python,
    args: files(t['name'] + '.py'),
    env: t.get('env', []),
    depends: t.get('depends', []),
    suite: t['suite'],
    workdir: repo_root,
    timeout: 300,
    is_parallel: not t.has_key('serial'),
  )
endforeach

node = find_program('node', required: false)
if node.found()
  test('test_test_live_client', node, args: [files('test_test_live_client.mjs')], suite: '26-unit-tests-b', workdir: repo_root, timeout: 120)
endif
# tests/meson.build must run the same tests as the bash groups that it converts.
test('check_meson_tests', python, args: [files('check_meson_tests.py'), repo_root], suite: 'meta', timeout: 30)
