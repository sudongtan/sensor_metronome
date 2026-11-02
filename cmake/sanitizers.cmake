# ASan + UBSan for the whole build tree (including fetched GoogleTest, which
# avoids false "container-overflow" reports from mixing instrumented and
# uninstrumented code). LeakSanitizer is deliberately not requested: it's
# unsupported with Apple Clang on Apple Silicon, and the library doesn't allocate.
if(METRONOME_SANITIZE)
    if(CMAKE_CROSSCOMPILING)
        message(FATAL_ERROR "METRONOME_SANITIZE is not supported when cross-compiling")
    endif()
    set(_metronome_san -fsanitize=address,undefined -fno-sanitize-recover=undefined
                       -fno-omit-frame-pointer)
    add_compile_options(${_metronome_san})
    add_link_options(${_metronome_san})
endif()
