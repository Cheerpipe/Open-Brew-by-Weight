idf_component_register(
  SRCS "OpenBrewByWeightBleRuntime.cpp" "OpenBrewByWeightBleLease.cpp"
  INCLUDE_DIRS "."
  REQUIRES bt esp_timer heap)
