set(MAP_DIR "${REPO_ROOT}/src/activities/map")

add_executable(OfflineMapsTest
  MapPlacesTest.cpp
  OfflineMapsTest.cpp
  ${MAP_DIR}/MapAreaFill.cpp
  ${MAP_DIR}/MapHatch.cpp
  ${MAP_DIR}/MapLabels.cpp
  ${MAP_DIR}/MapModeMask.cpp
  ${MAP_DIR}/MapPlaceSource.cpp
  ${MAP_DIR}/MapPointMarks.cpp
  ${MAP_DIR}/MapProjection.cpp
  ${MAP_DIR}/MapRegionParse.cpp
  ${MAP_DIR}/MapRenderer.cpp
  ${MAP_DIR}/MapTileGrid.cpp
  ${MAP_DIR}/MapTileReader.cpp
  ${MAP_DIR}/MapTileSource.cpp
  ${MAP_DIR}/MapViewport.cpp
)

target_include_directories(OfflineMapsTest PRIVATE
  ${MAP_DIR}
  ${REPO_ROOT}/src/components/icons
  ${REPO_ROOT}/freeink-sdk/libs/assets/Icons/include
)

target_compile_definitions(OfflineMapsTest PRIVATE
  OFFLINE_MAPS_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
)

target_link_libraries(OfflineMapsTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

add_dependencies(OfflineMapsTest map_generated_headers)

gtest_discover_tests(OfflineMapsTest)
