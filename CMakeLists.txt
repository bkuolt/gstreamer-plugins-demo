cmake_minimum_required(VERSION 3.20)
project(gst-cv VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(BUILD_GUI "Build Qt6/QML Studio UI inside cvcam" ON)

include(CTest)
include(cmake/CompilerWarnings.cmake)
include(cmake/Sanitizers.cmake)
include(cmake/Doxygen.cmake)

find_package(PkgConfig REQUIRED)
pkg_check_modules(GSTREAMER REQUIRED IMPORTED_TARGET
    gstreamer-1.0>=1.16
    gstreamer-base-1.0>=1.16
    gstreamer-video-1.0>=1.16
    gstreamer-controller-1.0>=1.16
)
pkg_check_modules(GSTREAMER_APP REQUIRED IMPORTED_TARGET
    gstreamer-app-1.0>=1.16
)
find_package(OpenCV REQUIRED COMPONENTS core imgproc)

gstcv_mark_system_includes(PkgConfig::GSTREAMER)
gstcv_mark_system_includes(PkgConfig::GSTREAMER_APP)
gstcv_mark_system_includes(opencv::opencv)

if(BUILD_GUI)
    find_package(Qt6 REQUIRED COMPONENTS
        Core Gui Qml Quick QuickControls2 QuickLayouts QuickDialogs2
    )
    foreach(_qt_target IN ITEMS
        Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick
        Qt6::QuickControls2 Qt6::QuickLayouts Qt6::QuickDialogs2
    )
        gstcv_mark_system_includes(${_qt_target})
    endforeach()
endif()

# V4L2 helpers without OpenCV so the standalone cvcam app stays decoupled.
add_library(gstcv_v4l2 STATIC
    src/common/v4l2_controls.cpp
)
set_target_properties(gstcv_v4l2 PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(gstcv_v4l2 PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
gstcv_enable_warnings(gstcv_v4l2)
gstcv_enable_sanitizers(gstcv_v4l2)

# Shared plugin helpers (OpenCV + GstMeta + frame wrappers).
add_library(gstcv_common STATIC
    src/common/cv_frame.cpp
    src/common/cv_meta.cpp
    src/common/kernel_parser.cpp
)
set_target_properties(gstcv_common PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(gstcv_common PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(gstcv_common PUBLIC gstcv_v4l2 PkgConfig::GSTREAMER opencv::opencv)
gstcv_enable_warnings(gstcv_common)
gstcv_enable_sanitizers(gstcv_common)

# Unified 24-element GStreamer plugin bundle (`plugins/libgstcv.so`).
add_library(gstcv SHARED
    src/plugins/core/gstcvkernel.cpp
    src/plugins/core/gstcvfocus.cpp
    src/plugins/core/gstcvmotion.cpp
    src/plugins/core/gstcvoverlay.cpp
    src/plugins/studio/gstcvprivacy.cpp
    src/plugins/studio/gstcvrelight.cpp
    src/plugins/studio/gstcvbeauty.cpp
    src/plugins/studio/gstcvptz.cpp
    src/plugins/studio/gstcvchroma.cpp
    src/plugins/studio/gstcvcartoon.cpp
    src/plugins/studio/gstcvthermal.cpp
    src/plugins/studio/gstcvnight.cpp
    src/plugins/studio/gstcvglitch.cpp
    src/plugins/studio/gstcvhalftone.cpp
    src/plugins/studio/gstcvneon.cpp
    src/plugins/studio/gstcvsketch.cpp
    src/plugins/studio/gstcvkaleido.cpp
    src/plugins/studio/gstcvlens.cpp
    src/plugins/studio/gstcvtiltshift.cpp
    src/plugins/studio/gstcvlut.cpp
    src/plugins/studio/gstcvshake.cpp
    src/plugins/studio/gstcvtrails.cpp
    src/plugins/studio/gstcvscope.cpp
    src/plugins/studio/gstcvfeatures.cpp
    src/plugins/learning/gstcvintegral.cpp
    src/plugins/learning/gstcvperspective.cpp
    src/plugins/learning/gstcvpalette.cpp
    src/plugins/learning/gstcvmatch.cpp
    src/plugins/learning/gstcvfft.cpp
    src/plugins/learning/gstcvyuvluma.cpp
    src/plugins/learning/gstcvcrop.cpp
    src/plugins/learning/gstcvcropmeta.cpp
    src/plugins/learning/gstcvoverlaycomp.cpp
    src/plugins/learning/gstcvpool.cpp
    src/plugins/learning/gstcvscenecut.cpp
    src/plugins/learning/gstcvflow.cpp
    src/plugins/learning/gstcvnavroi.cpp
    src/plugins/learning/gstcvreplay.cpp
    src/plugins/learning/gstcvasync.cpp
    src/plugins/plugin.cpp
)
target_include_directories(gstcv PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_definitions(gstcv PRIVATE
    PACKAGE="gst-cv"
    PACKAGE_VERSION="${PROJECT_VERSION}"
    GST_PACKAGE_NAME="OpenCV Video Filter, Analysis and Studio GStreamer Plugin Suite"
    GST_PACKAGE_ORIGIN="https://example.com/gst-cv"
    GST_PACKAGE_AUTHOR="Bastian"
)
target_link_libraries(gstcv PRIVATE gstcv_common)
set_target_properties(gstcv PROPERTIES
    OUTPUT_NAME "gstcv"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugins"
)
gstcv_enable_warnings(gstcv)
gstcv_enable_sanitizers(gstcv)

# Advanced lab GStreamer plugin bundle (`plugins/libgstcv_lab.so`).
add_library(gstcv_lab SHARED
    src/plugins/lab/gstcvsynthsrc.cpp
    src/plugins/lab/gstcvstatsink.cpp
    src/plugins/lab/gstcvpip.cpp
    src/plugins/lab/gstcvsplit.cpp
    src/plugins/lab/gstcvautostudio.cpp
    src/plugins/lab/plugin_lab.cpp
)
target_include_directories(gstcv_lab PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_definitions(gstcv_lab PRIVATE
    PACKAGE="gst-cv"
    PACKAGE_VERSION="${PROJECT_VERSION}"
    GST_PACKAGE_NAME="OpenCV Video Filter, Analysis and Studio GStreamer Plugin Suite"
    GST_PACKAGE_ORIGIN="https://example.com/gst-cv"
    GST_PACKAGE_AUTHOR="Bastian"
)
target_link_libraries(gstcv_lab PRIVATE gstcv_common)
set_target_properties(gstcv_lab PROPERTIES
    OUTPUT_NAME "gstcv_lab"
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugins"
)
gstcv_enable_warnings(gstcv_lab)
gstcv_enable_sanitizers(gstcv_lab)

# Standalone virtual camera application (decoupled from OpenCV and libgstcv.so).
set(CVCAM_SOURCES
    src/app/cli.cpp
    src/app/gst_pipeline_helpers.cpp
    src/app/pipeline_builder.cpp
    src/app/main.cpp
)
if(BUILD_GUI)
    list(APPEND CVCAM_SOURCES
        src/app/video_surface.cpp
        src/app/cv_cam_controller.cpp
        src/app/qml/qml.qrc
    )
endif()

add_executable(cvcam ${CVCAM_SOURCES})
target_include_directories(cvcam PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(cvcam PRIVATE
    gstcv_v4l2
    PkgConfig::GSTREAMER
    PkgConfig::GSTREAMER_APP
)
if(BUILD_GUI)
    set_target_properties(cvcam PROPERTIES
        AUTOMOC ON
        AUTORCC ON
    )
    target_compile_definitions(cvcam PRIVATE CVCAM_WITH_GUI)
    target_link_libraries(cvcam PRIVATE
        Qt6::Core
        Qt6::Gui
        Qt6::Qml
        Qt6::Quick
        Qt6::QuickControls2
        Qt6::QuickLayouts
        Qt6::QuickDialogs2
    )
endif()
gstcv_enable_warnings(cvcam)
gstcv_enable_sanitizers(cvcam)

if(BUILD_TESTING)
    add_executable(test_common
        tests/unit/test_common.cpp
        src/app/cli.cpp
    )
    target_include_directories(test_common PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(test_common PRIVATE gstcv_common)
    gstcv_enable_warnings(test_common)
    gstcv_enable_sanitizers(test_common)
    add_test(NAME test_common COMMAND test_common)
    set_tests_properties(test_common PROPERTIES
        ENVIRONMENT "G_DEBUG=fatal-criticals"
    )

    add_executable(test_pipeline
        tests/integration/test_pipeline.cpp
    )
    target_include_directories(test_pipeline PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(test_pipeline PRIVATE gstcv_common)
    gstcv_enable_warnings(test_pipeline)
    gstcv_enable_sanitizers(test_pipeline)
    add_test(NAME test_pipeline COMMAND test_pipeline)
    set_tests_properties(test_pipeline PROPERTIES
        ENVIRONMENT "GST_PLUGIN_PATH=$<TARGET_FILE_DIR:gstcv>;G_DEBUG=fatal-criticals"
    )

    add_executable(test_lab
        tests/integration/test_lab.cpp
    )
    target_include_directories(test_lab PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(test_lab PRIVATE gstcv_common)
    gstcv_enable_warnings(test_lab)
    gstcv_enable_sanitizers(test_lab)
    add_test(NAME test_lab COMMAND test_lab)
    set_tests_properties(test_lab PROPERTIES
        ENVIRONMENT "GST_PLUGIN_PATH=$<TARGET_FILE_DIR:gstcv>;G_DEBUG=fatal-criticals"
    )

    add_test(
        NAME test_cvcam_headless
        COMMAND cvcam --headless --test-src ball --num-buffers 15 --fakesink --kernel sharpen --peaking --motion --hud --grid --histogram
    )
    set_tests_properties(test_cvcam_headless PROPERTIES
        ENVIRONMENT "GST_PLUGIN_PATH=$<TARGET_FILE_DIR:gstcv>;G_DEBUG=fatal-criticals"
    )

    if(BUILD_GUI)
        add_test(
            NAME test_cvcam_gui_smoke
            COMMAND cvcam --gui-smoke
        )
        set_tests_properties(test_cvcam_gui_smoke PROPERTIES
            ENVIRONMENT "GST_PLUGIN_PATH=$<TARGET_FILE_DIR:gstcv>;QT_QPA_PLATFORM=offscreen;G_DEBUG=fatal-criticals"
        )
    endif()
endif()
