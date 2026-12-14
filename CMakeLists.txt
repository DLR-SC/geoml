# Set a default build type if none was specified
if(NOT DEFINED CMAKE_BUILD_TYPE)
  message(STATUS "Setting build type to 'Release' as none was specified.")
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Choose the type of build." FORCE)
  # Set the possible values of build type for cmake-gui
  set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS "Debug" "Release"
    "MinSizeRel" "RelWithDebInfo")
endif()

cmake_minimum_required (VERSION 3.15.0)

project (geoml VERSION 0.1.0)

# enable C++17 support
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(CMAKE_MODULE_PATH ${PROJECT_SOURCE_DIR}/cmake)

if(NOT DEFINED CMAKE_INSTALL_LIBDIR)
    set(CMAKE_INSTALL_LIBDIR "lib")
endif(NOT DEFINED CMAKE_INSTALL_LIBDIR)


if(NOT DEFINED CMAKE_INSTALL_BINDIR)
    set(CMAKE_INSTALL_BINDIR "bin")
endif(NOT DEFINED CMAKE_INSTALL_BINDIR)

# these settings are required in order to create fully relocatable
# libraries on osx
set(CMAKE_MACOSX_RPATH ON)
set(CMAKE_SKIP_BUILD_RPATH FALSE)
set(CMAKE_BUILD_WITH_INSTALL_RPATH FALSE)
set(CMAKE_INSTALL_RPATH "${CMAKE_INSTALL_PREFIX}/lib")
set(CMAKE_INSTALL_RPATH_USE_LINK_PATH TRUE)

# convert path to absolute (required for some scripts)
if (NOT IS_ABSOLUTE ${CMAKE_INSTALL_PREFIX})
   set (CMAKE_INSTALL_PREFIX ${PROJECT_BINARY_DIR}/${CMAKE_INSTALL_PREFIX})
endif()

# check, whether geoml is built as a standalone project, i.e. is a top level project
# cmake version >= 3.21 has support for top level check, but our minimum version is still 3.15
set(GEOML_STANDALONE_BUILD OFF)
if(CMAKE_SOURCE_DIR STREQUAL PROJECT_SOURCE_DIR)
    set(GEOML_STANDALONE_BUILD ON)
endif()


option(GEOML_INSTALL_INTERNAL_API "Install geoml's CPP bindings" OFF)

OPTION(GEOML_NIGHTLY "Creates a nightly build of geoml (includes git sha into geoml version)" OFF)

set(LIBRARY_OUTPUT_PATH ${PROJECT_BINARY_DIR}/${CMAKE_INSTALL_LIBDIR})

include(UseOpenCASCADE)

# enable parallel builds in Visual Studio
if (MSVC)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /MP")
endif()

# code coverage analysis
IF (CMAKE_BUILD_TYPE STREQUAL "Debug")
        # enable extensive debug output
        OPTION(DEBUG_EXTENSIVE "Switch on extensive debug output" OFF)
        OPTION(GEOML_ENABLE_COVERAGE "Enable GCov coverage analysis (defines a 'coverage' target and enforces static build of geoml)" OFF)
        IF(GEOML_ENABLE_COVERAGE)
                MESSAGE(STATUS "Coverage enabled")
                INCLUDE(CodeCoverage)
                SETUP_TARGET_FOR_COVERAGE(coverage-unittests geoml-unittests tests/unittests coverageReport-unit $ENV{COVERAGE_ARGS})
                SETUP_TARGET_FOR_COVERAGE(coverage-apitests geoml-apitest tests/apitests coverageReport-api $ENV{COVERAGE_ARGS})
                SETUP_TARGET_FOR_COVERAGE_COBERTURA(coverage-cobertura geoml-unittests coverage $ENV{COVERAGE_ARGS})
                SETUP_TARGET_FOR_COVERAGE_COBERTURA(coverage-cobertura-api geoml-apitest coverage $ENV{COVERAGE_ARGS})
        ELSE()
                MESSAGE(STATUS "Coverage disabled")
        ENDIF()
ENDIF()

# style checks, on by default, but only if not a subproject of another build
option(GEOML_ENABLE_STYLE_CHECKS "Enable style check targets" ${GEOML_STANDALONE_BUILD})

if(GEOML_ENABLE_STYLE_CHECKS)
    add_custom_target(checkstyle)
    add_custom_target(checkstylexml)
endif()

add_subdirectory(src)

option(GEOML_BUILD_PYTHON_BINDINGS "Build geoml python bindings" OFF)

if(GEOML_BUILD_PYTHON_BINDINGS)

    # Ensure the correct Python version is picked up by specifying the Python_EXECUTABLE
    if (DEFINED ENV{CONDA_PREFIX})
        if (WIN32)
            set(CMAKE_PREFIX_PATH ${CMAKE_PREFIX_PATH} "$ENV{CONDA_PREFIX}/Library")
            # Helps to find PythonOCC automatically
            set(CMAKE_PREFIX_PATH ${CMAKE_PREFIX_PATH} "$ENV{CONDA_PREFIX}/Library/src/pythonocc-core")
        else()
            set(CMAKE_PREFIX_PATH ${CMAKE_PREFIX_PATH} "$ENV{CONDA_PREFIX}")
            # Helps to find PythonOCC automatically
            set(CMAKE_PREFIX_PATH ${CMAKE_PREFIX_PATH} "$ENV{CONDA_PREFIX}/src/pythonocc-core")
        endif()
    
    endif()

    add_subdirectory(bindings)

endif(GEOML_BUILD_PYTHON_BINDINGS)

#create gtests, override gtest standard setting
option(GEOML_BUILD_TESTS "Build geoml Testsuite" OFF)

if(GEOML_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif(GEOML_BUILD_TESTS)

add_subdirectory(docs)

option(GEOML_BUILD_EXAMPLES "Build geoml examples" OFF)
if (GEOML_BUILD_EXAMPLES)
  add_subdirectory(examples)
endif(GEOML_BUILD_EXAMPLES)

set(CPACK_DEBIAN_PACKAGE_MAINTAINER "Martin Siggel") #required for debian/ubuntu
set(CPACK_PACKAGE_VENDOR "www.dlr.de/sc")
set(CPACK_RESOURCE_FILE_LICENSE ${PROJECT_SOURCE_DIR}/LICENSE.txt)

# set generators
if(CPACK_GENERATOR)    
    #already set
elseif(APPLE)
    set(CPACK_GENERATOR DragNDrop)
elseif(WIN32)
    set(CPACK_GENERATOR "ZIP")
else()
    set(CPACK_GENERATOR TGZ)
endif()


include(CPack)
cpack_add_component(headers DISPLAY_NAME "Headers")
cpack_add_component(cpp_bindings DISPLAY_NAME "Internal C++ Bindings")
cpack_add_component(interfaces DISPLAY_NAME "Interfaces/Bindings")
cpack_add_component(docu DISPLAY_NAME "Documentation")
