# metronome_set_warnings(<target>)
# Strict warnings for this project's own targets only. Never applied to the
# INTERFACE library, so consumers don't inherit them, nor to third-party code.
function(metronome_set_warnings target)
    target_compile_options(${target} PRIVATE
        -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow
        -Wold-style-cast -Wnon-virtual-dtor -Woverloaded-virtual
        -Wnull-dereference -Wdouble-promotion -Wcast-align)
    set_target_properties(${target} PROPERTIES COMPILE_WARNING_AS_ERROR ON)
endfunction()
