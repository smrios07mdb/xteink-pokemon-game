add_executable(ReaderDrawerModelTest
  ReaderDrawerModelTest.cpp
)

target_include_directories(ReaderDrawerModelTest PRIVATE
  ${REPO_ROOT}/src
  ${REPO_ROOT}/src/activities/reader
  ${REPO_ROOT}/src/activities/util
)

target_link_libraries(ReaderDrawerModelTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(ReaderDrawerModelTest)

# Extras: the Pokemon button, which only exists with the fork's flags.
add_executable(PokemonDrawerButtonTest
  PokemonDrawerButtonTest.cpp
)
target_include_directories(PokemonDrawerButtonTest PRIVATE
  ${REPO_ROOT}/src
  ${REPO_ROOT}/src/activities/reader
  ${REPO_ROOT}/src/activities/util
)
target_compile_definitions(PokemonDrawerButtonTest PRIVATE CROSSINK_ENABLE_POKEMON=1 CROSSINK_POKEMON_EXTRAS=1)
target_link_libraries(PokemonDrawerButtonTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)
gtest_discover_tests(PokemonDrawerButtonTest)
