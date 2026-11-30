# user.cmake -- project-specific additions to the MPLAB-generated build.
# Included at the end of the generated CMakeLists.txt.

# The generated link rule passes -mthumb but no -mcpu, so GCC links the
# generic ARMv4T Thumb-1 multilib (newlib, libgcc) instead of the Cortex-M4
# one (thumb/v7e-m). Add -mcpu to every executable's link step.
# Do NOT add -mfpu here: the compile rule uses the default soft-float ABI,
# and -mfpu without -mfloat-abi matches no multilib, so GCC falls back to
# the ARM-mode default "." libraries. -mthumb -mcpu=cortex-m4 -> thumb/v7e-m.
# The target name has a generated suffix, so find it instead of hard-coding.
get_property(_user_targets DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(_t IN LISTS _user_targets)
    get_target_property(_type ${_t} TYPE)
    if(_type STREQUAL "EXECUTABLE")
        target_link_options(${_t} PRIVATE "-mcpu=cortex-m4")
    endif()
endforeach()
