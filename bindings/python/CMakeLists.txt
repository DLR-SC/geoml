# To build this project, call pip install .

cmake_minimum_required(VERSION 3.5)
project(geoml-python VERSION 0.1)

set(CMAKE_INSTALL_RPATH $ORIGIN)

if (POLICY CMP0086)
  cmake_policy(SET CMP0086 OLD)
endif (POLICY CMP0086)

if (POLICY CMP0078)
  cmake_policy(SET CMP0078 OLD)
endif (POLICY CMP0078)

set(CMAKE_MODULE_PATH ${PROJECT_SOURCE_DIR}/cmake)

if (MSVC)
  set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} /bigobj")
endif()

# Prefer the Python interpreter of the active Conda/Pixi environment. Without
# this hint, FindPython (with the policies of cmake_minimum_required 3.5) picks
# the newest Python found anywhere on the system, e.g. a Python from the registry
# or a CI tool cache, and the bindings are built for the wrong interpreter.
if (DEFINED ENV{CONDA_PREFIX} AND NOT DEFINED Python3_EXECUTABLE)
  if (WIN32)
    set(Python3_EXECUTABLE "$ENV{CONDA_PREFIX}/python.exe")
  else()
    set(Python3_EXECUTABLE "$ENV{CONDA_PREFIX}/bin/python")
  endif()
endif()

find_package(Python3 COMPONENTS Interpreter Development REQUIRED)
message(STATUS "Python3 interpreter:" ${Python3_EXECUTABLE})
message(STATUS "Python include directory: ${Python3_INCLUDE_DIR}")
message(STATUS "Python library release: ${Python3_LIBRARY_RELEASE}")

# this requires setuptools to be installed
execute_process(
  COMMAND "${Python3_EXECUTABLE}" -c "if True:
  from distutils import sysconfig as sc
  print(sc.get_python_lib(prefix='', plat_specific=True))"
  OUTPUT_VARIABLE PYTHON_SITE_PACKAGES
  OUTPUT_STRIP_TRAILING_WHITESPACE
  ERROR_VARIABLE PYTHON_SITE_PACKAGES_ERROR
)

if (PYTHON_SITE_PACKAGES_ERROR)
  set(PYTHON_SITE_PACKAGES geoml)
  message(WARNING "Python site-packages directory could not be found (missing setuptools?). Falling back to: ${PYTHON_SITE_PACKAGES}")
else()
  cmake_path(SET PYTHON_SITE_PACKAGES NORMALIZE "${PYTHON_SITE_PACKAGES}")
  message(STATUS "Python site-packages: ${PYTHON_SITE_PACKAGES}")
endif()


find_package(SWIG 3.0.11 REQUIRED)
find_package(PythonOCC REQUIRED)
find_package(Doxygen 1.8.0)

if(NOT DOXYGEN_FOUND)
    add_custom_command(
        OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/doc.i
        COMMAND ${CMAKE_COMMAND}
        ARGS -E touch ${CMAKE_CURRENT_BINARY_DIR}/doc.i
    )
else()
    # we build the swig documentation as follows
    # 1) Run doxygen to create an xml output
    # 2) Run doxy2swig to create doc.i from the xml output
    # 3) Include doc.i in the swig wrapper files

    # create the Doxyfile
    configure_file(${CMAKE_CURRENT_SOURCE_DIR}/Doxyfile.in ${CMAKE_CURRENT_BINARY_DIR}/Doxyfile @ONLY)

    # create the xml output with doxygen
    add_custom_command(
        OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/doc/xml/index.xml
        DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/Doxyfile
        COMMAND ${DOXYGEN_EXECUTABLE}
        ARGS ${CMAKE_CURRENT_BINARY_DIR}/Doxyfile
    )

    # create the doc.i with doxy2swig
    add_custom_command(
        OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/doc.i
        DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/doc/xml/index.xml
        COMMAND ${Python3_EXECUTABLE}
        ARGS ${PROJECT_SOURCE_DIR}/thirdparty/doxy2swig/doxy2swig.py ${CMAKE_CURRENT_BINARY_DIR}/doc/xml/index.xml ${CMAKE_CURRENT_BINARY_DIR}/doc.i
    )
endif()


include(${SWIG_USE_FILE})

# we use the same definitions as pythonocc for their build to hide some of their warnings
option(SWIG_HIDE_WARNINGS "Check this option if you want a less verbose swig output." ON)
if(SWIG_HIDE_WARNINGS)
  message(STATUS "Disabled SWIG warnings")
  set(CMAKE_SWIG_FLAGS ${CMAKE_SWIG_FLAGS} -w302,401,402,412,314,509,512,504,325,503,520,350,351,383,389,394,395,404)
endif()


include_directories(${PYTHON_INCLUDE_PATH})

include_directories(${PythonOCC_INCLUDE_DIRS})
include_directories(${CMAKE_CURRENT_BINARY_DIR})

set(LIBRARY_OUTPUT_PATH ${CMAKE_CURRENT_BINARY_DIR})

include_directories($<TARGET_PROPERTY:geoml,INTERFACE_INCLUDE_DIRECTORIES>)

set_source_files_properties(pygeoml.i PROPERTIES CPLUSPLUS ON)
set(SWIG_MODULE_pygeoml_EXTRA_DEPS common.i ${CMAKE_CURRENT_BINARY_DIR}/doc.i)

swig_add_library(pygeoml LANGUAGE python SOURCES pygeoml.i TYPE MODULE)
swig_link_libraries(pygeoml geoml geoml_internal Python3::Module)

# geoml is a static library that is linked into the shared Python module, so it
# must be compiled as position independent code (required on Linux).
set_target_properties(geoml PROPERTIES POSITION_INDEPENDENT_CODE ON)

# Let the installed module find the OpenCASCADE libraries at runtime. CMake does
# not add link directories inside the project tree to the install RPATH, which
# excludes the Pixi environment in <geoml>/.pixi.
# $ORIGIN/../../.. is the lib directory of the environment when the module is in
# <env>/lib/pythonX.Y/site-packages/geoml, e.g. after copying the module from a
# geoml package into another environment.
if (NOT WIN32)
  set_property(TARGET ${SWIG_MODULE_pygeoml_REAL_NAME} APPEND PROPERTY
    INSTALL_RPATH "${OpenCASCADE_LIBRARY_DIR}" "$ORIGIN/../../..")
endif()

install(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/geoml
DESTINATION ${PYTHON_SITE_PACKAGES}
COMPONENT interfaces
PATTERN "__pycache__" EXCLUDE
)
install(TARGETS _pygeoml LIBRARY DESTINATION ${PYTHON_SITE_PACKAGES}/geoml)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/pygeoml.py
        DESTINATION ${PYTHON_SITE_PACKAGES}/geoml
)


