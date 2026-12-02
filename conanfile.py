from conan import ConanFile


class InfluxdbCxxConan(ConanFile):
    settings = "os", "compiler", "build_type", "arch"
    generators = "CMakeDeps", "CMakeToolchain"

    options = {"tests": [True, False]}
    default_options = {
        "tests": True,
    }

    def requirements(self):
        self.requires("cpr/1.15.1")
        self.requires("nlohmann_json/3.12.0")
        self.requires("asio/1.38.2")
        if self.options.tests:
            self.requires("catch2/3.16.1")
            self.requires("trompeloeil/49")
