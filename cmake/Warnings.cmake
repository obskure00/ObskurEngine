# Warning flags for engine-owned targets only. Dependencies keep their own flags.
function(obskur_set_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive- /utf-8)
        if(OBSKUR_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion)
        if(OBSKUR_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
endfunction()

# Floating-point settings for simulation code (ARCHITECTURE.md §3 invariant 5, §18.1): no
# fast-math, and no contraction of a * b + c into a fused multiply-add, which compilers do by
# default where the CPU has one (Apple Silicon, for example) and which changes the last bits.
# MSVC's default /fp:precise neither reassociates nor contracts.
function(obskur_set_deterministic_math target)
    if(MSVC)
        target_compile_options(${target} PRIVATE /fp:precise)
    else()
        target_compile_options(${target} PRIVATE -ffp-contract=off -fno-fast-math)
    endif()
endfunction()
