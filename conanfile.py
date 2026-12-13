from conan import ConanFile
from conan.tools.cmake import CMake, CMakeDeps, CMakeToolchain, cmake_layout


class GstCvConan(ConanFile):
    name = "gst-cv"
    version = "0.1.0"
    description = "OpenCV GStreamer video filter, analysis, and studio plugin suite with Qt6/QML virtual camera app"
    license = "LGPL-2.1-or-later"
    topics = ("gstreamer", "opencv", "video", "v4l2", "qt6", "qml")
    settings = "os", "compiler", "build_type", "arch"
    exports_sources = (
        "CMakeLists.txt",
        "Doxyfile.in",
        "cmake/*",
        "docs/*",
        "src/*",
        "tests/*",
        "README.md",
    )

    options = {
        "with_gui": [True, False],
        "with_tests": [True, False],
        "with_sanitizers": [True, False],
    }

    # System GStreamer is used via pkg-config so the plugin matches the host
    # gst-launch-1.0 / libgstreamer-1.0 ABI. OpenCV is fetched via Conan and
    # linked statically into the plugin so only GST_PLUGIN_PATH is needed.
    requires = ("opencv/4.12.0",)

    default_options = {
        "with_gui": True,
        "with_tests": True,
        "with_sanitizers": False,
        "opencv/*:shared": False,
        "opencv/*:fPIC": True,
        "opencv/*:with_eigen": False,
        "opencv/*:imgproc": True,
        "opencv/*:calib3d": False,
        "opencv/*:dnn": False,
        "opencv/*:features2d": False,
        "opencv/*:flann": False,
        "opencv/*:gapi": False,
        "opencv/*:highgui": False,
        "opencv/*:imgcodecs": False,
        "opencv/*:ml": False,
        "opencv/*:objdetect": False,
        "opencv/*:photo": False,
        "opencv/*:stitching": False,
        "opencv/*:video": False,
        "opencv/*:videoio": False,
    }

    def layout(self):
        cmake_layout(self)

    def generate(self):
        deps = CMakeDeps(self)
        deps.generate()

        tc = CMakeToolchain(self)
        tc.cache_variables["BUILD_GUI"] = bool(self.options.with_gui)
        tc.cache_variables["BUILD_TESTING"] = bool(self.options.with_tests)
        tc.cache_variables["ENABLE_SANITIZERS"] = bool(self.options.with_sanitizers)
        tc.generate()

    def build(self):
        cmake = CMake(self)
        cmake.configure()
        cmake.build()
