# The reader's own Wi-Fi updater (src/network/OtaUpdater.cpp, device path) against a release as GitHub
# describes it. The name starts with Pokemon so that scripts/extras/check.sh and CI run it.
add_executable(PokemonOtaUpdateTest
  PokemonOtaUpdateTest.cpp
  ${REPO_ROOT}/src/network/OtaUpdater.cpp
  ${REPO_ROOT}/lib/JsonParser/ReleaseJsonParser.cpp
  ${REPO_ROOT}/freeink-sdk/libs/network/JsonSax/src/StreamingJsonParser.cpp
)
target_include_directories(PokemonOtaUpdateTest PRIVATE
  stubs
  ${REPO_ROOT}/src
  ${REPO_ROOT}/src/network
  ${REPO_ROOT}/lib/AppVersion
  ${REPO_ROOT}/lib/JsonParser
  ${REPO_ROOT}/freeink-sdk/libs/network/JsonSax/include
)
target_compile_definitions(PokemonOtaUpdateTest PRIVATE CROSSINK_FIRMWARE_DEVICE_TYPE="x4-pro")
target_link_libraries(PokemonOtaUpdateTest PRIVATE crosspoint_test_common GTest::gtest_main)
add_test(NAME PokemonOtaUpdateTest COMMAND PokemonOtaUpdateTest)

find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(NAME PokemonReleaseNotesTest
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_release_notes.py)
