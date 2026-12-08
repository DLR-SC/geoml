# Changelog

## Changes since last release

  * General changes:
    * Add Sphinx/Doxygen documentation for the C++ API and usage examples (#3)
    * Extend the documentation: installation and build guide for Pixi and Conda on Windows and Linux, API reference per module, C++ and Python examples, robust referencing of subshapes and a developer guide (#92)
    * Deploy the documentation to GitHub Pages (#92)
    * Add a Pixi environment (pyproject.toml, pixi.lock) for building geoml (#92)
    * Build Windows and Linux packages with the C++ library, the Python bindings and the documentation in CI, and draft a GitHub release with them for version tags (#92)

  * Fixes:
    * Install the public *.hpp headers of the primitives and boolean_ops modules and export the Boolean operations (#92)
    * Python bindings: use the interpreter of the active Conda/Pixi environment, build geoml as position independent code (Linux link error) and find OpenCASCADE at runtime (RPATH) (#92)
    * Pin python 3.11, pythonocc-core 7.6.2 and swig 4.0.2 in environment.yml; unpinned, Windows resolved incompatible versions (#92)

## Version 0.1.0

Initial geoml development version.

  * General changes:
    * Extract C++ geometry functions from TiGL
    * Provide Python bindings for selected geoml functionality.
    * Add CMake support for building the library, tests, bindings and documentation.
    * Add history tracking framework, allowing persistent tracking and meta data (tags) annotation
    * Add blending curves
    * Add geometric functionality, 2d-data type and conversion functions

