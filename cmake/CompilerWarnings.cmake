# Strict compiler warnings for project targets and SYSTEM marking for third-party headers.

function(gstcv_mark_system_includes target_name)
    if(NOT TARGET ${target_name})
        return()
    endif()
    get_target_property(_inc_dirs ${target_name} INTERFACE_INCLUDE_DIRECTORIES)
    if(_inc_dirs AND NOT _inc_dirs STREQUAL "_inc_dirs-NOTFOUND")
        set_target_properties(${target_name} PROPERTIES
            INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "${_inc_dirs}"
        )
    endif()
endfunction()

function(gstcv_enable_warnings target_name)
    target_compile_options(${target_name} PRIVATE
        -Wall
        -Wextra
        -Wshadow
        -Wnon-virtual-dtor
        -Woverloaded-virtual
        -Wnull-dereference
    )
endfunction()
