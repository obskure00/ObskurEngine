# Lua 5.4.9 (ARCHITECTURE.md §14, D13), fetched in cmake/Dependencies.cmake from the official
# GitHub mirror, whose sources sit at the top of the repository. Built as C, without the engine's
# warning flags. The interpreter, the compiler, the test library and the one-file build are left
# out. sol2 (header-only) comes with it as obskur_sol2.
file(GLOB OBSKUR_LUA_SOURCES "${lua_SOURCE_DIR}/l*.c")
list(FILTER OBSKUR_LUA_SOURCES EXCLUDE REGEX "/(lua|luac|ltests|onelua)\\.c$")
add_library(obskur_lua STATIC ${OBSKUR_LUA_SOURCES})
set_target_properties(obskur_lua PROPERTIES LINKER_LANGUAGE C)
target_include_directories(obskur_lua SYSTEM PUBLIC "${lua_SOURCE_DIR}")
if(UNIX)
    # POSIX functions (mkstemp instead of tmpnam); no dynamic C modules (package is not opened).
    target_compile_definitions(obskur_lua PRIVATE LUA_USE_POSIX)
    target_link_libraries(obskur_lua PUBLIC m)
endif()

add_library(obskur_sol2 INTERFACE)
target_include_directories(obskur_sol2 SYSTEM INTERFACE "${sol2_SOURCE_DIR}/include")
# Lua is compiled as C: sol2 wraps its headers in extern "C". Safety checks on (type errors
# become Lua errors instead of undefined behaviour); no exceptions thrown through Lua's C frames.
target_compile_definitions(obskur_sol2 INTERFACE SOL_ALL_SAFETIES_ON=1 SOL_USING_CXX_LUA=0)
target_link_libraries(obskur_sol2 INTERFACE obskur_lua)
# sol2's templates make many sections in one object file: COFF needs big objects.
if(MSVC)
    target_compile_options(obskur_sol2 INTERFACE /bigobj)
elseif(MINGW)
    target_compile_options(obskur_sol2 INTERFACE -Wa,-mbig-obj)
endif()
