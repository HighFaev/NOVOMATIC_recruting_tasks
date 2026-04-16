from conan import ConanFile
from conan.tools.cmake import CMakeToolchain, CMakeDeps


class NovomaticTestConan(ConanFile):
    name = "novomatic_test"
    version = "0.1"
    package_type = "application"

    settings = "os", "compiler", "build_type", "arch"
    options = {
        "with_wx": [True, False],
    }
    default_options = {
        "with_wx": False,
    }

    def requirements(self):
        self.requires("gtest/1.14.0")
        self.requires("nlohmann_json/3.11.3")
        if self.options.with_wx:
            self.requires("wxwidgets/3.2.5")

    def generate(self):
        tc = CMakeToolchain(self)
        if self.options.with_wx:
            # The Conan wxwidgets package doesn't ship usable CMake config
            # files, and the auto-generated ones assume MSVC library naming.
            # Point CMake's built-in FindwxWidgets module at the package
            # folder instead - it copes with MinGW naming (libwxmsw32u_core.a
            # etc.). We need to pin LIB_DIR explicitly because the module
            # doesn't know about the _x64 suffix used by the Conan build.
            wx_root = self.dependencies["wxwidgets"].package_folder.replace("\\", "/")
            tc.variables["wxWidgets_ROOT_DIR"] = wx_root
            tc.variables["wxWidgets_LIB_DIR"] = f"{wx_root}/lib/gcc_x64_lib"
            tc.variables["wxWidgets_CONFIGURATION"] = "mswu"
        tc.generate()

        deps = CMakeDeps(self)
        if self.options.with_wx:
            deps.set_property("wxwidgets", "cmake_find_mode", "none")
        deps.generate()
