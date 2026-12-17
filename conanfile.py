#!/usr/bin/python
#
# Copyright 2024 - 2026 Khalil Estell and the libhal contributors
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#      http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

from conan import ConanFile
from conan.errors import ConanException
from conan.tools.cmake import CMake, CMakeDeps, CMakeToolchain, cmake_layout
from conan.tools.scm import Git
from pathlib import Path

required_conan_version = ">=2.33.0"


class can_opener(ConanFile):
    settings = "compiler", "build_type", "os", "arch"
    # `micromod_board` is only used when `platform` is "micromod"
    options = {"platform": ["ANY"], "micromod_board": ["ANY"]}
    default_options = {
        "platform": "stm32f103c8",
        "micromod_board": "unspecified",
    }

    def set_version(self):
        # `--version` wins. Otherwise the latest tag is the version, and a
        # copy without git history is 0.0.0.
        if self.version:
            return
        try:
            git = Git(self, self.recipe_folder)
            self.version = git.run("describe --tags --abbrev=0")
        except ConanException:
            self.version = "0.0.0"

    def layout(self):
        # Each MicroMod board gets its own build folder
        target = str(self.options.platform)
        if target == "micromod":
            target = str(self.options.micromod_board)
        build_path = Path("build") / (
            target + "-" +
            str(self.settings.compiler) + "-" +
            str(self.settings.compiler.version)
        )
        cmake_layout(self, build_folder=str(build_path))

    def build_requirements(self):
        self.tool_requires("cmake/[^4.5.0]")
        self.tool_requires("ninja/[^1.13.1]")
        self.tool_requires("libhal-cmake-util/[^5.0.16]")

    def requirements(self):
        # The libhal 5 line ships only prereleases until every device library
        # is ported.
        if self.options.platform == "micromod":
            self.requires(
                "libhal-micromod/[>=2.0.0-alpha.1 <3, include_prerelease]")
        else:
            self.requires(
                "libhal-arm-mcu/[>=2.0.0-alpha.11 <3, include_prerelease]")
        self.requires("libhal/[>=5.0.0-alpha.35 <6, include_prerelease]")
        self.requires("libhal-util/[>=6.0.0-alpha.26 <7, include_prerelease]")
        # For hal::expander::slcan::host
        self.requires(
            "libhal-expander/[>=2.0.0-alpha.9 <3, include_prerelease]")
        self.requires("libexcept/[>=0.1.18 <0.2]")

    def generate(self):
        tc = CMakeToolchain(self)
        tc.generator = "Ninja"
        tc.variables["LIBHAL_PLATFORM"] = str(self.options.platform)
        # A cache variable, so that a new version replaces the one an existing
        # build folder cached
        tc.cache_variables["CAN_OPENER_VERSION"] = str(self.version)
        tc.generate()

        deps = CMakeDeps(self)
        deps.generate()

    def build(self):
        cmake = CMake(self)
        cmake.configure()
        cmake.build()
