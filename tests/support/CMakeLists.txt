# obskur_golden: golden-image comparison shared by obskur_render_tests (which renders) and
# obskur_tests (which tests the comparison itself, headless). CPU only: links obskur_sim.
add_library(obskur_golden STATIC golden.cpp)
target_include_directories(obskur_golden PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/..")
target_link_libraries(obskur_golden PUBLIC obskur_sim)
target_compile_definitions(obskur_golden PRIVATE
    OBSKUR_GOLDEN_DIR="${PROJECT_SOURCE_DIR}/tests/render/goldens"
    OBSKUR_RENDER_OUT_DIR="${PROJECT_BINARY_DIR}/render_out"
    # std::getenv is fine here (read once, single-threaded); MSVC deprecates it by default.
    $<$<CXX_COMPILER_ID:MSVC>:_CRT_SECURE_NO_WARNINGS>)
obskur_set_warnings(obskur_golden)
