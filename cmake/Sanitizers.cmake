# Optional AddressSanitizer + UndefinedBehaviorSanitizer instrumentation.

option(ENABLE_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)

function(gstcv_enable_sanitizers target_name)
    if(ENABLE_SANITIZERS)
        target_compile_options(${target_name} PRIVATE
            -g
            -fsanitize=address,undefined
            -fno-omit-frame-pointer
        )
        target_link_options(${target_name} PRIVATE
            -fsanitize=address,undefined
            -fno-omit-frame-pointer
        )
    endif()
endfunction()
