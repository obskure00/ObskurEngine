# Test suites (ARCHITECTURE.md §18.2). Run them with `ctest --preset <preset>`.
include("${doctest_SOURCE_DIR}/scripts/cmake/doctest.cmake")

add_subdirectory(support)
add_subdirectory(unit)
add_subdirectory(render)
