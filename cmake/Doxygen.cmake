# Optional Doxygen API documentation target (`cmake --build ... --target docs`).

option(BUILD_DOCS "Enable Doxygen documentation target" ON)

if(BUILD_DOCS)
    find_package(Doxygen QUIET)
    if(DOXYGEN_FOUND)
        set(GSTCV_DOXYFILE_IN "${CMAKE_CURRENT_SOURCE_DIR}/Doxyfile.in")
        set(GSTCV_DOXYFILE_OUT "${CMAKE_CURRENT_BINARY_DIR}/Doxyfile")
        if(EXISTS "${GSTCV_DOXYFILE_IN}")
            configure_file("${GSTCV_DOXYFILE_IN}" "${GSTCV_DOXYFILE_OUT}" @ONLY)
            add_custom_target(docs
                COMMAND "${DOXYGEN_EXECUTABLE}" "${GSTCV_DOXYFILE_OUT}"
                WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
                COMMENT "Generating Doxygen HTML documentation"
                VERBATIM
            )
        endif()
    else()
        message(STATUS "Doxygen not found; skipping 'docs' target")
    endif()
endif()
