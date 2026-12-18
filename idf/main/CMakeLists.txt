idf_component_register(
  SRCS "main.cpp"
  INCLUDE_DIRS "."
  PRIV_REQUIRES
    openBrewByWeight
)

# Keep g_probe / openBrewByWeightKeepBssProbe in the ELF for obbw_idf_verify_firmware.
target_link_libraries(${COMPONENT_LIB} INTERFACE "-u openBrewByWeightKeepBssProbe")
