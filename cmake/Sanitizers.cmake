# AddressSanitizer + UndefinedBehaviorSanitizer (ARCHITECTURE.md §18.1).
#
# Enabled with -DOBSKUR_SANITIZERS=ON, which the `*-asan` presets set. The flags are
# added globally, before any dependency is fetched, so SDL, Box2D and every engine
# target are instrumented alike: mixing instrumented and plain code hides bugs.
# Supported with GCC and Clang (Linux and macOS). MSVC is rejected.

if(NOT OBSKUR_SANITIZERS)
    return()
endif()

if(MSVC)
    message(FATAL_ERROR "OBSKUR_SANITIZERS needs GCC or Clang; the asan presets exist for Linux and macOS only.")
endif()

set(OBSKUR_SANITIZER_FLAGS
    -fsanitize=address,undefined
    # Every UBSan finding aborts, so CI fails instead of printing a warning.
    -fno-sanitize-recover=all
    -fno-omit-frame-pointer
    -fno-optimize-sibling-calls)

add_compile_options(${OBSKUR_SANITIZER_FLAGS})
add_link_options(-fsanitize=address,undefined)
add_compile_definitions(OBSKUR_SANITIZERS=1)

message(STATUS "ObskurEngine: AddressSanitizer + UndefinedBehaviorSanitizer enabled")
