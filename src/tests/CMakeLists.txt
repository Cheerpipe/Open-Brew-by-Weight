find_package(Threads REQUIRED)

execute_process(
  COMMAND "${CMAKE_SOURCE_DIR}/scripts/gen_version.sh"
  WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
  COMMAND_ERROR_IS_FATAL ANY)

# The firmware error-prose table is generated from the Web UI locale catalog
# (en.json err.*) — the single editable copy of the reason-coded API error
# sentences. The same generator runs in the ESP-IDF component build; it fails
# on any catalog/map/reason disagreement.
find_program(NODE_EXECUTABLE node REQUIRED)
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/generated")
set(ERROR_REASON_TEXTS_HEADER
  "${CMAKE_BINARY_DIR}/generated/OpenBrewByWeightErrorReasonTexts.h")
file(GLOB CONFIGURE_DEPENDS ERROR_REASON_TEXT_SOURCES
  "${CMAKE_SOURCE_DIR}/src/network/*.inc"
  "${CMAKE_SOURCE_DIR}/src/diagnostics/*.inc")
add_custom_command(
  OUTPUT "${ERROR_REASON_TEXTS_HEADER}"
  COMMAND "${NODE_EXECUTABLE}"
          "${CMAKE_SOURCE_DIR}/scripts/generate_error_reason_texts.js"
          --output "${ERROR_REASON_TEXTS_HEADER}"
  DEPENDS "${CMAKE_SOURCE_DIR}/scripts/generate_error_reason_texts.js"
          "${CMAKE_SOURCE_DIR}/src/web/locales/en.json"
          "${CMAKE_SOURCE_DIR}/src/web/js/runtime.js"
          "${CMAKE_SOURCE_DIR}/src/OpenBrewByWeightNetwork.h"
          "${CMAKE_SOURCE_DIR}/src/OpenBrewByWeightValidationFailure.h"
          ${ERROR_REASON_TEXT_SOURCES}
  VERBATIM)
add_custom_target(generate_error_reason_texts
  DEPENDS "${ERROR_REASON_TEXTS_HEADER}")

set(OPENBREWBYWEIGHT_SANITIZER "" CACHE STRING "Host sanitizer")
# Host tests rely on assert(); keep it active in every build type. The
# standard library also checks bounds and preconditions (libstdc++ and libc++).
set(common_options -Wall -Wextra -Werror -pedantic -UNDEBUG -D_GLIBCXX_ASSERTIONS
  -D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_EXTENSIVE)
if(OPENBREWBYWEIGHT_SANITIZER)
  list(APPEND common_options -fno-omit-frame-pointer -fsanitize=${OPENBREWBYWEIGHT_SANITIZER})
  add_link_options(-fno-omit-frame-pointer -fsanitize=${OPENBREWBYWEIGHT_SANITIZER})
endif()
# The fuzz preset builds only the libFuzzer targets; every other preset also
# replays their saved corpora (below).
option(OPENBREWBYWEIGHT_FUZZ "Build only the libFuzzer targets" OFF)
if(OPENBREWBYWEIGHT_FUZZ)
  add_subdirectory(fuzz)
  return()
endif()

function(host_test name)
  cmake_parse_arguments(ARG "" "SOURCE" "LABEL;SOURCES;DEFINITIONS;ARGS;CASES" ${ARGN})
  if(NOT ARG_SOURCE)
    set(ARG_SOURCE ${name}.cpp)
  endif()
  add_executable(${name} ${ARG_SOURCE} ${ARG_SOURCES})
  target_compile_features(${name} PRIVATE cxx_std_26)
  target_compile_options(${name} PRIVATE ${common_options})
  target_compile_definitions(${name} PRIVATE ${ARG_DEFINITIONS})
  target_include_directories(${name} PRIVATE "${CMAKE_SOURCE_DIR}/src")
  target_link_libraries(${name} PRIVATE Threads::Threads)
  # CASES runs one binary once per named case, as test <name>_<case>.
  if(NOT ARG_CASES)
    add_test(NAME ${name} COMMAND ${name} ${ARG_ARGS})
    set_tests_properties(${name} PROPERTIES LABELS "${ARG_LABEL}")
  endif()
  foreach(case IN LISTS ARG_CASES)
    add_test(NAME ${name}_${case} COMMAND ${name} ${case})
    set_tests_properties(${name}_${case} PROPERTIES LABELS "${ARG_LABEL}")
  endforeach()
endfunction()

host_test(power_policy_host_test DEFINITIONS OPEN_BREW_BY_WEIGHT_HOST_TEST
  LABEL "host;control;concurrency")
host_test(timezone_host_test LABEL "host;time")
host_test(scheduled_restart_host_test LABEL "host;control;time")
host_test(ble_runtime_host_test DEFINITIONS OPEN_BREW_BY_WEIGHT_BLE_RUNTIME_HOST_TEST
  LABEL "host;ble;concurrency")
target_include_directories(ble_runtime_host_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")

host_test(ble_advertisement_host_test DEFINITIONS OPEN_BREW_BY_WEIGHT_BLE_RUNTIME_HOST_TEST)
target_include_directories(ble_advertisement_host_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
set_tests_properties(ble_advertisement_host_test PROPERTIES LABELS "host;ble;concurrency")
host_test(ble_lease_host_test)
set_tests_properties(ble_lease_host_test PROPERTIES LABELS "host;ble;concurrency")

# Exercise actual Micra method bodies with deterministic task/HTTP shims.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
set(la_marzocco_source "${CMAKE_SOURCE_DIR}/src/machine/OpenBrewByWeightLaMarzoccoService.cpp")
set(la_marzocco_extract "${CMAKE_CURRENT_SOURCE_DIR}/extract_la_marzocco_cancellation.py")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
  "${la_marzocco_source}" "${la_marzocco_extract}"
  "${CMAKE_SOURCE_DIR}/src/machine/OpenBrewByWeightLaMarzoccoWebSocket.inc"
  "${CMAKE_SOURCE_DIR}/src/machine/OpenBrewByWeightLaMarzoccoBleRoute.inc")
execute_process(COMMAND "${Python3_EXECUTABLE}" "${la_marzocco_extract}"
  "${la_marzocco_source}" "${CMAKE_CURRENT_BINARY_DIR}"
  COMMAND_ERROR_IS_FATAL ANY)
host_test(la_marzocco_cancellation_host_test DEFINITIONS OPEN_BREW_BY_WEIGHT_HOST_TEST
  LABEL "host;network;control;concurrency")
target_include_directories(la_marzocco_cancellation_host_test PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/la_marzocco_stubs" "${CMAKE_CURRENT_BINARY_DIR}")
# Admission and cancellation over every input combination, against a recording.
host_test(la_marzocco_admission_host_test DEFINITIONS OPEN_BREW_BY_WEIGHT_HOST_TEST
  "LA_MARZOCCO_ADMISSION=\"${CMAKE_CURRENT_SOURCE_DIR}/fixtures/la_marzocco_admission_v1.txt\""
  LABEL "host;network;control")
target_include_directories(la_marzocco_admission_host_test PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/la_marzocco_stubs" "${CMAKE_CURRENT_BINARY_DIR}")
host_test(la_marzocco_stomp_host_test LABEL "host;network;concurrency")
host_test(boot_heap_host_test LABEL "host;resources;network;concurrency")
host_test(ui_stream_transport_host_test LABEL "host;network")
host_test(http_batch_host_test LABEL "host;network")

if(OPENBREWBYWEIGHT_SANITIZER STREQUAL "thread")
  host_test(open_brew_by_weight_tsan SOURCE open_brew_by_weight_host_test.cpp
    CASES M09 R25c F03 F04 F17 IT10 IT28 SH01 RACE06 TRC10 LABEL "host;concurrency")
  host_test(ota_state_concurrency_host_test LABEL "host;ota;concurrency")
  host_test(shot_trace_pool_tsan SOURCE shot_trace_pool_host_test.cpp CASES TSP15 TSP26
    LABEL "host;persistence;concurrency")
else()
  host_test(open_brew_by_weight_host_test LABEL "host;control")
  host_test(open_brew_by_weight_buzzer_high SOURCE open_brew_by_weight_host_test.cpp
    DEFINITIONS OPEN_BREW_BY_WEIGHT_BUZZER_ACTIVE_LEVEL=1 CASES W99b LABEL "host;control")
  # A machine with its own rinse: its MR cases, and every other one unchanged.
  host_test(open_brew_by_weight_native_rinse SOURCE open_brew_by_weight_host_test.cpp
    DEFINITIONS OPEN_BREW_BY_WEIGHT_NATIVE_RINSE_GESTURE_MS=1000 LABEL "host;control")
  host_test(persistence_host_test LABEL "host;persistence")
  host_test(persistence_native_rinse SOURCE persistence_host_test.cpp
    DEFINITIONS OPEN_BREW_BY_WEIGHT_NATIVE_RINSE_GESTURE_MS=1000 LABEL "host;persistence")
  host_test(flash_store_host_test DEFINITIONS OPEN_BREW_BY_WEIGHT_PERSISTENCE_HOST_TEST
    LABEL "host;persistence")
  host_test(crash_archive_host_test
    DEFINITIONS OPEN_BREW_BY_WEIGHT_CRASH_HOST_TEST LABEL "host;persistence;safety")
  host_test(crash_archive_routes_host_test
    DEFINITIONS OPEN_BREW_BY_WEIGHT_HOST_TEST LABEL "host;network;web")
  add_dependencies(crash_archive_routes_host_test generate_error_reason_texts)
  target_include_directories(crash_archive_routes_host_test PRIVATE
    "${CMAKE_BINARY_DIR}/generated")
  host_test(shot_trace_routes_host_test
    DEFINITIONS OPEN_BREW_BY_WEIGHT_HOST_TEST LABEL "host;network;web")
  add_dependencies(shot_trace_routes_host_test generate_error_reason_texts)
  target_include_directories(shot_trace_routes_host_test PRIVATE
    "${CMAKE_BINARY_DIR}/generated")
  host_test(bbw_cutoff_host_test LABEL "host;control;persistence")
  host_test(safety_external_host_test LABEL "host;safety")
  host_test(remote_policy_host_test LABEL "host;safety")
  host_test(remote_lockdown_host_test LABEL "host;safety;web")
  host_test(ota_image_host_test LABEL "host;ota")
  host_test(ota_transfer_host_test LABEL "host;ota")
  host_test(ota_state_concurrency_host_test LABEL "host;ota;concurrency")
  host_test(webhook_error_host_test
    DEFINITIONS OPEN_BREW_BY_WEIGHT_HOST_TEST LABEL "host;network")
  host_test(webhook_worker_host_test LABEL "host;network")
  host_test(web_access_host_test LABEL "host;network")
  host_test(wifi_driver_host_test LABEL "host;network")
  host_test(wifi_join_host_test LABEL "host;network")
  host_test(wifi_choice_host_test LABEL "host;network")
  host_test(heap_telemetry_host_test LABEL "host;resources")
host_test(audit_log_host_test LABEL "host;diagnostics")
host_test(audit_store_host_test DEFINITIONS OPEN_BREW_BY_WEIGHT_AUDIT_HOST_TEST
  LABEL "host;diagnostics;persistence")
  host_test(scale_profiler_host_test LABEL "host;scale;persistence")
  host_test(shot_trace_pool_host_test LABEL "host;persistence")
  host_test(resource_owner_host_test LABEL "host;resources")
  host_test(machine_integration_host_test
    SOURCES "${CMAKE_SOURCE_DIR}/src/machine/OpenBrewByWeightMachineIntegration.cpp"
    LABEL "host;control")
  host_test(la_marzocco_contract_host_test LABEL "host;network;control")
  host_test(reset_guard_instance_host_test
    SOURCES reset_guard_instance_a.cpp reset_guard_instance_b.cpp
    LABEL "host;safety")
  foreach(machine_type 1 2)
    set(target momentary_machine_type_${machine_type})
    add_executable(${target} momentary_machine_host_test.cpp)
    target_compile_features(${target} PRIVATE cxx_std_26)
    target_compile_options(${target} PRIVATE ${common_options})
    target_compile_definitions(${target} PRIVATE OPEN_BREW_BY_WEIGHT_MACHINE_TYPE=${machine_type})
    target_include_directories(${target} PRIVATE "${CMAKE_SOURCE_DIR}/src")
    target_link_libraries(${target} PRIVATE Threads::Threads)
    add_test(NAME ${target} COMMAND ${target})
    set_tests_properties(${target} PROPERTIES LABELS "host;control;safety")
  endforeach()

  set(ble_dir "${CMAKE_SOURCE_DIR}/libraries/EspressoScaleBLE")
  function(ble_test name)
    add_executable(${name} "${ble_dir}/tests/${name}.cpp" ${ARGN})
    target_compile_features(${name} PRIVATE cxx_std_26)
    target_compile_options(${name} PRIVATE ${common_options})
    target_include_directories(${name} PRIVATE "${ble_dir}/tests/stubs" "${ble_dir}/src")
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES LABELS "host;ble")
  endfunction()
  ble_test(scale_ble_portable_test "${ble_dir}/tests/ScaleBleStateMachine.cpp")
  ble_test(nimble_advertisement_test
    "${ble_dir}/src/ScaleProtocolCommon.cpp"
    "${ble_dir}/src/protocols/Registry.cpp"
    "${ble_dir}/src/protocols/Acaia.cpp"
    "${ble_dir}/src/protocols/GenericFf11.cpp"
    "${ble_dir}/src/protocols/Felicita.cpp"
    "${ble_dir}/src/protocols/Eclair.cpp"
    "${ble_dir}/src/protocols/Decent.cpp"
    "${ble_dir}/src/protocols/Difluid.cpp"
    "${ble_dir}/src/protocols/Lmz.cpp"
    "${ble_dir}/src/protocols/Myscale.cpp"
    "${ble_dir}/src/protocols/WeighMyBru.cpp"
    "${ble_dir}/src/protocols/Varia.cpp"
    "${ble_dir}/src/protocols/Eureka.cpp"
    "${ble_dir}/src/nimble/NimbleAdvertisement.cpp")
  ble_test(nimble_resilience_test "${ble_dir}/src/nimble/NimbleResilience.cpp")
endif()

set(ble_dir "${CMAKE_SOURCE_DIR}/libraries/EspressoScaleBLE")
file(GLOB scale_protocol_sources CONFIGURE_DEPENDS "${ble_dir}/src/protocols/*.cpp")
host_test(nimble_client_test
  SOURCE "${ble_dir}/tests/nimble_client_test.cpp"
  SOURCES "${ble_dir}/src/ScaleProtocolCommon.cpp"
    "${ble_dir}/src/nimble/NimbleAdvertisement.cpp"
    "${ble_dir}/src/nimble/NimbleResilience.cpp" ${scale_protocol_sources}
  DEFINITIONS ESPRESSO_SCALE_BLE_HOST_TEST LABEL "host;ble;concurrency")
target_include_directories(nimble_client_test PRIVATE "${ble_dir}/tests/stubs" "${ble_dir}/src")
# The scale client's radio calls, in order, against a recording.
host_test(nimble_call_sequence_test
  SOURCE "${ble_dir}/tests/nimble_call_sequence_test.cpp"
  SOURCES "${ble_dir}/src/ScaleProtocolCommon.cpp"
    "${ble_dir}/src/nimble/NimbleAdvertisement.cpp"
    "${ble_dir}/src/nimble/NimbleResilience.cpp" ${scale_protocol_sources}
  DEFINITIONS ESPRESSO_SCALE_BLE_HOST_TEST
    "NIMBLE_CALL_SEQUENCE=\"${ble_dir}/tests/nimble_call_sequence.txt\"")
target_include_directories(nimble_call_sequence_test PRIVATE "${ble_dir}/tests/stubs" "${ble_dir}/src")
set_tests_properties(nimble_call_sequence_test PROPERTIES LABELS "host;ble")
# The scale client sharing the radio with another client.
host_test(nimble_radio_turn_test
  SOURCE "${ble_dir}/tests/nimble_radio_turn_test.cpp"
  SOURCES "${ble_dir}/src/ScaleProtocolCommon.cpp"
    "${ble_dir}/src/nimble/NimbleAdvertisement.cpp"
    "${ble_dir}/src/nimble/NimbleResilience.cpp" ${scale_protocol_sources}
  DEFINITIONS ESPRESSO_SCALE_BLE_HOST_TEST)
target_include_directories(nimble_radio_turn_test PRIVATE "${ble_dir}/tests/stubs" "${ble_dir}/src")
set_tests_properties(nimble_radio_turn_test PROPERTIES LABELS "host;ble")

# The buzzer host cases parse every protocol's real stock tones. Only the
# protocol files see the library include path, so the stubs stay in charge.
set_source_files_properties(${scale_protocol_sources} PROPERTIES
  INCLUDE_DIRECTORIES "${ble_dir}/src")
foreach(target open_brew_by_weight_host_test open_brew_by_weight_buzzer_high
        open_brew_by_weight_native_rinse open_brew_by_weight_tsan)
  if(TARGET ${target})
    target_sources(${target} PRIVATE
      "${ble_dir}/src/ScaleProtocolCommon.cpp" ${scale_protocol_sources})
  endif()
endforeach()

# The BBW λ sanity pin reads the real per-protocol sensor-lag table.
if(TARGET bbw_cutoff_host_test)
  target_sources(bbw_cutoff_host_test PRIVATE
    "${ble_dir}/src/ScaleProtocolCommon.cpp" ${scale_protocol_sources})
  target_include_directories(bbw_cutoff_host_test PRIVATE "${ble_dir}/src")
endif()

find_path(CJSON_INCLUDE_DIR cJSON.h PATH_SUFFIXES cjson)
find_library(CJSON_LIBRARY cjson)
if(NOT CJSON_INCLUDE_DIR OR NOT CJSON_LIBRARY)
  message(FATAL_ERROR "libcjson is required for host tests")
endif()
if(TARGET persistence_host_test)
  foreach(target persistence_host_test persistence_native_rinse)
    # The durable stores erase the companion pairing, whose header declares cJSON.
    target_include_directories(${target} PRIVATE "${CJSON_INCLUDE_DIR}")
    target_link_libraries(${target} PRIVATE "${CJSON_LIBRARY}")
    # P11 checks every INVALID_CONFIG failure against the locale catalog and
    # the generated rule formats.
    add_dependencies(${target} generate_error_reason_texts)
    target_include_directories(${target} PRIVATE
      "${CMAKE_BINARY_DIR}/generated")
    target_compile_definitions(${target} PRIVATE
      "ERROR_REASON_CATALOG_PATH=\"${CMAKE_SOURCE_DIR}/src/web/locales/en.json\"")
  endforeach()
endif()
host_test(json_arena_host_test LABEL "host;concurrency")
# Online updates: the real OTA service against a fake GitHub.
host_test(online_update_host_test LABEL "host;ota;network")
target_include_directories(online_update_host_test PRIVATE "${CJSON_INCLUDE_DIR}")
target_link_libraries(online_update_host_test PRIVATE "${CJSON_LIBRARY}")
host_test(la_marzocco_observation_host_test
  SOURCES "${CMAKE_SOURCE_DIR}/src/machine/OpenBrewByWeightLaMarzoccoObservation.cpp"
  LABEL "host;network;control;concurrency")
target_include_directories(la_marzocco_observation_host_test PRIVATE "${CJSON_INCLUDE_DIR}")
target_link_libraries(la_marzocco_observation_host_test PRIVATE "${CJSON_LIBRARY}")
host_test(la_marzocco_local_state_host_test LABEL "host;network;control")
# The whole machine service against a simulated machine, cloud and flash.
foreach(test la_marzocco_ble_client_host_test la_marzocco_ble_record_host_test
    la_marzocco_ble_token_host_test la_marzocco_ble_test_host_test
    la_marzocco_ble_route_host_test la_marzocco_ble_rules_host_test la_marzocco_rinse_host_test)
  host_test(${test} LABEL "host;network;control")
  target_include_directories(${test} PRIVATE "${CJSON_INCLUDE_DIR}"
    "${CMAKE_CURRENT_SOURCE_DIR}/la_marzocco_service_stubs")
  target_link_libraries(${test} PRIVATE "${CJSON_LIBRARY}")
endforeach()
host_test(la_marzocco_route_host_test LABEL "host;ble;network;control")
host_test(la_marzocco_ble_protocol_host_test LABEL "host;ble")
target_include_directories(la_marzocco_ble_protocol_host_test PRIVATE "${CJSON_INCLUDE_DIR}")
target_link_libraries(la_marzocco_ble_protocol_host_test PRIVATE "${CJSON_LIBRARY}")
host_test(la_marzocco_websocket_host_test DEFINITIONS OPEN_BREW_BY_WEIGHT_HOST_TEST
  SOURCES "${CMAKE_SOURCE_DIR}/src/machine/OpenBrewByWeightLaMarzoccoObservation.cpp"
  LABEL "host;network;control;concurrency")
target_include_directories(la_marzocco_websocket_host_test PRIVATE "${CJSON_INCLUDE_DIR}"
  "${CMAKE_CURRENT_SOURCE_DIR}/la_marzocco_stubs" "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(la_marzocco_websocket_host_test PRIVATE "${CJSON_LIBRARY}")
# Every published status field, against the recording of cloud dashboards.
host_test(la_marzocco_status_replay_host_test DEFINITIONS OPEN_BREW_BY_WEIGHT_HOST_TEST
  "LA_MARZOCCO_STATUS_REPLAY=\"${CMAKE_CURRENT_SOURCE_DIR}/fixtures/la_marzocco_status_replay_v1.txt\""
  SOURCES "${CMAKE_SOURCE_DIR}/src/machine/OpenBrewByWeightLaMarzoccoObservation.cpp"
  LABEL "host;network;control")
target_include_directories(la_marzocco_status_replay_host_test PRIVATE "${CJSON_INCLUDE_DIR}"
  "${CMAKE_CURRENT_SOURCE_DIR}/la_marzocco_stubs" "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(la_marzocco_status_replay_host_test PRIVATE "${CJSON_LIBRARY}")
target_include_directories(json_arena_host_test PRIVATE "${CJSON_INCLUDE_DIR}")
target_link_libraries(json_arena_host_test PRIVATE "${CJSON_LIBRARY}")
host_test(integration_request_host_test LABEL "host;network;safety")
host_test(companion_link_host_test LABEL "host;network" DEFINITIONS
  "COMPANION_VECTORS=\"${CMAKE_SOURCE_DIR}/docs/schemas/companion-link-v1.vectors.json\"")
target_include_directories(companion_link_host_test PRIVATE "${CJSON_INCLUDE_DIR}")
target_link_libraries(companion_link_host_test PRIVATE "${CJSON_LIBRARY}")
# The Beanconqueror machine endpoints over the vectors the companion reproduces.
host_test(beanconqueror_host_test LABEL "host;network" DEFINITIONS
  "BEANCONQUEROR_VECTORS=\"${CMAKE_SOURCE_DIR}/docs/schemas/beanconqueror-v1.vectors.json\"")
target_include_directories(beanconqueror_host_test PRIVATE "${CJSON_INCLUDE_DIR}")
target_link_libraries(beanconqueror_host_test PRIVATE "${CJSON_LIBRARY}")
# Mahlkönig Grind-by-Sync over the vectors the companion reproduces.
host_test(mahlkonig_host_test LABEL "host;network;concurrency" DEFINITIONS OPEN_BREW_BY_WEIGHT_HOST_TEST
  "GBS_VECTORS=\"${CMAKE_SOURCE_DIR}/docs/schemas/mahlkonig-gbs-v1.vectors.json\""
  "COMPANION_VECTORS=\"${CMAKE_SOURCE_DIR}/docs/schemas/companion-link-v1.vectors.json\""
  "GBS_HEADER=\"${CMAKE_SOURCE_DIR}/src/OpenBrewByWeightMahlkonig.h\""
  "GBS_SERVICE=\"${CMAKE_SOURCE_DIR}/src/network/OpenBrewByWeightMahlkonig.inc\""
  "GBS_HTTP=\"${CMAKE_SOURCE_DIR}/src/network/OpenBrewByWeightMahlkonigHttp.inc\"")
target_include_directories(mahlkonig_host_test PRIVATE "${CJSON_INCLUDE_DIR}")
target_link_libraries(mahlkonig_host_test PRIVATE "${CJSON_LIBRARY}")
# The Stats header over the golden vectors the companion's port reproduces.
host_test(stats_header_host_test LABEL "host;network;web" DEFINITIONS OPEN_BREW_BY_WEIGHT_HOST_TEST
  "STATS_HEADER_VECTORS=\"${CMAKE_SOURCE_DIR}/docs/schemas/stats-header-v1.vectors.json\"")
target_include_directories(stats_header_host_test PRIVATE "${CJSON_INCLUDE_DIR}")
# Clang has no optimize("Os") attribute, which the firmware's GCC honours.
target_compile_options(stats_header_host_test PRIVATE
  $<$<CXX_COMPILER_ID:Clang,AppleClang>:-Wno-unknown-attributes>)
target_link_libraries(stats_header_host_test PRIVATE "${CJSON_LIBRARY}")
host_test(companion_log_host_test DEFINITIONS OPEN_BREW_BY_WEIGHT_HOST_TEST LABEL "host;network")
target_include_directories(companion_log_host_test PRIVATE "${CJSON_INCLUDE_DIR}")
target_link_libraries(companion_log_host_test PRIVATE "${CJSON_LIBRARY}")
target_include_directories(integration_request_host_test PRIVATE "${CJSON_INCLUDE_DIR}")
target_link_libraries(integration_request_host_test PRIVATE "${CJSON_LIBRARY}")
# The corridor kernel and its tests use no threads, atomics, or locks, so TSAN
# cannot report anything in them, and it costs 50 s; return them to the TSAN
# preset if that ever changes.
if(NOT OPENBREWBYWEIGHT_SANITIZER STREQUAL "thread")
  host_test(corridor_host_test LABEL "host;control"
    DEFINITIONS "CORRIDOR_FIXTURE_DIR=\"${CMAKE_CURRENT_SOURCE_DIR}/fixtures\"")
  target_include_directories(corridor_host_test PRIVATE "${CJSON_INCLUDE_DIR}")
  target_link_libraries(corridor_host_test PRIVATE "${CJSON_LIBRARY}")
  host_test(corridor_replay_host_test LABEL "host;control")
  host_test(corridor_hint_loop_host_test LABEL "host;control")
endif()
host_test(eta_smoother_host_test LABEL "host;control")
host_test(flow_shape_host_test LABEL "host;control")
host_test(cleaning_program_host_test LABEL "host;control")
# Saved fuzz corpora as regression tests; TSAN has no threads to watch there.
if(NOT OPENBREWBYWEIGHT_SANITIZER STREQUAL "thread")
  add_subdirectory(fuzz)
endif()
