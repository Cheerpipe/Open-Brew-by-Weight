# Coverage-guided fuzz targets for the parsers of input the firmware does not
# control. With OPENBREWBYWEIGHT_FUZZ each target links libFuzzer; otherwise
# it links the replay driver and runs its saved corpus as an ordinary test.

find_path(CJSON_INCLUDE_DIR cJSON.h PATH_SUFFIXES cjson)
find_library(CJSON_LIBRARY cjson)
if(NOT CJSON_INCLUDE_DIR OR NOT CJSON_LIBRARY)
  message(FATAL_ERROR "libcjson is required for the fuzz targets")
endif()
set(fuzz_ble_dir "${CMAKE_SOURCE_DIR}/libraries/EspressoScaleBLE")
file(GLOB fuzz_scale_protocol_sources CONFIGURE_DEPENDS "${fuzz_ble_dir}/src/protocols/*.cpp")

function(fuzz_target name)
  cmake_parse_arguments(ARG "" "" "SOURCES;INCLUDES" ${ARGN})
  if(OPENBREWBYWEIGHT_FUZZ)
    add_executable(${name} ${name}.cpp ${ARG_SOURCES})
    set(sanitizers -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=all
        -fno-omit-frame-pointer)
    target_compile_options(${name} PRIVATE ${sanitizers})
    target_link_options(${name} PRIVATE ${sanitizers})
  else()
    add_executable(${name} ${name}.cpp replay_main.cpp ${ARG_SOURCES})
    add_test(NAME ${name}_replay
      COMMAND ${name} "${CMAKE_CURRENT_SOURCE_DIR}/corpus/${name}")
    set_tests_properties(${name}_replay PROPERTIES LABELS "host;fuzz-replay")
  endif()
  target_compile_features(${name} PRIVATE cxx_std_20)
  target_compile_options(${name} PRIVATE ${common_options})
  target_compile_definitions(${name} PRIVATE OPEN_BREW_BY_WEIGHT_HOST_TEST)
  target_include_directories(${name} PRIVATE "${CMAKE_SOURCE_DIR}/src"
    "${CJSON_INCLUDE_DIR}" ${ARG_INCLUDES})
  target_link_libraries(${name} PRIVATE "${CJSON_LIBRARY}")
endfunction()

fuzz_target(fuzz_json)
fuzz_target(fuzz_requests)
fuzz_target(fuzz_ble
  SOURCES "${fuzz_ble_dir}/src/ScaleProtocolCommon.cpp"
    "${fuzz_ble_dir}/src/nimble/NimbleAdvertisement.cpp" ${fuzz_scale_protocol_sources}
  INCLUDES "${fuzz_ble_dir}/src")
fuzz_target(fuzz_la_marzocco
  SOURCES "${CMAKE_SOURCE_DIR}/src/machine/OpenBrewByWeightLaMarzoccoObservation.cpp")
fuzz_target(fuzz_records)
fuzz_target(fuzz_text)
fuzz_target(fuzz_mahlkonig)
fuzz_target(fuzz_routes)
fuzz_target(fuzz_dns)
# Clang has no optimize("Os") attribute, which the firmware's GCC honours.
target_compile_options(fuzz_routes PRIVATE $<$<CXX_COMPILER_ID:Clang,AppleClang>:-Wno-unknown-attributes>)
