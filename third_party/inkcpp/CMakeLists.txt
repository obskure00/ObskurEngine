# inkcpp v0.1.12 (ARCHITECTURE.md §15.8, D18), fetched in cmake/Dependencies.cmake. Its own CMake
# project also builds a command-line player, Unreal and Python glue and packaging, so the runtime
# and the JSON-to-binary compiler are built here as one library, without the engine's warning
# flags. The compiler brings its own copy of nlohmann/json (in a versioned inline namespace) and
# is used through its stream interface only, so the engine's copy never meets it.
file(GLOB OBSKUR_INKCPP_SOURCES
    "${inkcpp_SOURCE_DIR}/inkcpp/*.cpp"
    "${inkcpp_SOURCE_DIR}/inkcpp/collections/*.cpp"
    "${inkcpp_SOURCE_DIR}/inkcpp_compiler/*.cpp")
add_library(obskur_inkcpp STATIC ${OBSKUR_INKCPP_SOURCES})
target_include_directories(obskur_inkcpp SYSTEM PUBLIC
    "${inkcpp_SOURCE_DIR}/inkcpp/include"
    "${inkcpp_SOURCE_DIR}/inkcpp_compiler/include"
    "${inkcpp_SOURCE_DIR}/shared/public")
target_include_directories(obskur_inkcpp PRIVATE
    "${inkcpp_SOURCE_DIR}/shared/private"
    "${inkcpp_SOURCE_DIR}/inkcpp"
    "${inkcpp_SOURCE_DIR}/inkcpp_compiler")
set_target_properties(obskur_inkcpp PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
if(MSVC)
    target_compile_definitions(obskur_inkcpp PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
# inkcpp reads its bytecode with unaligned loads by design (runner_impl::read), which x86-64 and
# ARM64 handle; UBSan's alignment check would abort on every story, so only that check is off.
if(OBSKUR_SANITIZERS)
    target_compile_options(obskur_inkcpp PRIVATE -fno-sanitize=alignment)
endif()
