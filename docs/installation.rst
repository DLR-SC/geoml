.. _installation:

Installation and Building
=========================

There are three ways to obtain geoml:

1. **Conda package from the DLR-SC Conda channel.**

   This package is planned, but still work in progress.

2. **Build from source.**

   This is the recommended path for developers and for users who need the
   current repository state, Python bindings, tests, or documentation.

3. **GitHub package.**

   GitHub CI builds packages for Windows and Linux with the C++ library, the
   Python bindings and the documentation. Packages of released versions are
   attached to the GitHub Releases, packages of the current ``main`` branch can
   be downloaded from GitHub Actions. This is the quickest way to use geoml
   without building it yourself.


Conda Package
-------------
TODO

Building from Source
--------------------

This section describes how to build geoml from source with Pixi or Conda on
Windows and Linux, and how to install it, build the Python bindings, run the
tests and build the documentation.

Build Dependencies
^^^^^^^^^^^^^^^^^^

Before giving a detailed step by step building/installation instructions, we mention the minimal requirement for a C++ build:

* Git
* CMake 3.15 or newer
* Ninja (used as CMake generator in all commands below)
* a C++17 compiler: on Windows MSVC (Visual Studio or the Build Tools for
  Visual Studio), on Linux GCC or Clang
* OpenCASCADE 7.6.2

The C++ compiler is not part of the Pixi or Conda environment and must be
installed on the system. On Debian/Ubuntu, for example, install GCC with:

.. code-block:: bash

   sudo apt update
   sudo apt install build-essential

For Python bindings you additionally (to the minimal requirement) need:

* Python 3.11 (pinned in ``pyproject.toml`` and ``environment.yml``)
* pythonocc-core 7.6.2 (must match the OpenCASCADE version)
* SWIG 4.0.2 (must match the SWIG version used to build pythonocc-core)
* setuptools (used by CMake to find the Python ``site-packages`` directory)

For documentation you additionally (to the minimal requirement) need:

* Doxygen
* Sphinx
* Breathe
* sphinx-rtd-theme
* m2r
* docutils < 0.21

Install Pixi or Conda 
^^^^^^^^^^^^^^^^^^^^^

We recommend using either Pixi or Conda.

Pixi can be installed from the official
`Pixi installation page <https://pixi.prefix.dev/latest/installation/>`_.

On Windows, download the Windows installer from that page, run it, restart the
terminal and check the installation with:

.. code-block:: batch

   pixi --version

On Linux, use the official installation script:

.. code-block:: bash

   curl -fsSL https://pixi.sh/install.sh | sh

After installation, restart the terminal and check:

.. code-block:: bash

   pixi --version

For Conda, this documentation recommends Miniforge, because it provides Conda
with the conda-forge ecosystem. Download it from the official
`Miniforge releases page <https://github.com/conda-forge/miniforge/releases/latest>`_.
The general Conda installation documentation is available in the
`Conda install guide <https://docs.conda.io/projects/conda/en/latest/user-guide/install/index.html>`_.

On Windows, download ``Miniforge3-Windows-x86_64.exe``, run the installer,
open the Miniforge Prompt and check:

.. code-block:: batch

   conda --version

On Linux, download and run the matching Miniforge installer:

.. code-block:: bash

   curl -L -O "https://github.com/conda-forge/miniforge/releases/latest/download/Miniforge3-$(uname)-$(uname -m).sh"
   bash Miniforge3-$(uname)-$(uname -m).sh

Follow the installer prompts and allow it to initialise Conda for your shell.
Then restart the terminal and check:

.. code-block:: bash

   conda --version

Clone the Repository
^^^^^^^^^^^^^^^^^^^^

.. code-block:: bash

   git clone https://github.com/DLR-SC/geoml.git
   cd geoml

On Windows, use a terminal with the x64 compiler available, for example
**x64 Native Tools Command Prompt for VS**. On Linux, a normal terminal is
enough, as long as ``g++`` (or another C++17 compiler) is installed.

Build with Pixi
^^^^^^^^^^^^^^^

Pixi uses the dependencies from ``pyproject.toml``.
Run the following commands from the geoml repository root, i.e. the directory
that contains ``CMakeLists.txt`` and ``pyproject.toml``.

Windows:

.. code-block:: batch

   pixi install
   pixi run cmake -S . -B build-release -G Ninja ^
     -DCMAKE_BUILD_TYPE=Release ^
     -DGEOML_BUILD_PYTHON_BINDINGS=OFF ^
     -DGEOML_BUILD_TESTS=OFF
   pixi run cmake --build build-release --parallel

Linux:

.. code-block:: bash

   pixi install
   pixi run cmake -S . -B build-release -G Ninja \
     -DCMAKE_BUILD_TYPE=Release \
     -DGEOML_BUILD_PYTHON_BINDINGS=OFF \
     -DGEOML_BUILD_TESTS=OFF
   pixi run cmake --build build-release --parallel

Build with Conda
^^^^^^^^^^^^^^^^

From the geoml repository root, create and activate the Conda environment:

.. code-block:: bash

   conda env create -f environment.yml
   conda activate geoml-bld

All build commands in this documentation use Ninja as CMake generator. Ninja is
not part of ``environment.yml``, so install it into the environment:

.. code-block:: bash

   conda install -c conda-forge ninja

``environment.yml`` already contains SWIG 4.0.2 for the Python bindings. Do not
install another SWIG version: the bindings must be generated with the same SWIG
version as ``pythonocc-core``, otherwise passing OpenCASCADE objects such as
``gp_Pnt`` from Python to geoml fails with ``TypeError: in method ...``.

If you want to build the documentation, also install:

.. code-block:: bash

   conda install -c dlr-sc -c conda-forge doxygen=1.8.15 "sphinx<9" "breathe>=4.36" sphinx-rtd-theme m2r "docutils<0.21"

Doxygen 1.8.15 is the version used by the Pixi environment and for the published
documentation. Newer Doxygen versions name some C++ operators differently, so
parts of the API reference are missing and Sphinx warns with
``doxygenfunction: Cannot find function "geoml::operator &&"``.

Keep the versions of Sphinx and Breathe as given. Without them, Conda installs
the newest Sphinx together with a very old Breathe, and the documentation build
fails with ``AttributeError: module 'sphinx.domains.python' has no attribute
'PyModulelevel'``.

Run the following build commands from the geoml repository root, i.e. the
directory that contains ``CMakeLists.txt``.

Windows:

.. code-block:: batch

   cmake -S . -B build-release -G Ninja ^
     -DCMAKE_BUILD_TYPE=Release ^
     -DGEOML_BUILD_PYTHON_BINDINGS=OFF ^
     -DGEOML_BUILD_TESTS=OFF
   cmake --build build-release --parallel

Linux:

.. code-block:: bash

   cmake -S . -B build-release -G Ninja \
     -DCMAKE_BUILD_TYPE=Release \
     -DGEOML_BUILD_PYTHON_BINDINGS=OFF \
     -DGEOML_BUILD_TESTS=OFF
   cmake --build build-release --parallel

Install After Building
^^^^^^^^^^^^^^^^^^^^^^

Building compiles geoml in the build directory. Installing copies the built
files to a clean install prefix. Enter the install command in the geoml
repository root, for example ``C:\data\code\geoml`` or ``~/geoml``. Do not
enter it from inside ``build-release`` or another build directory.

Windows with Pixi:

.. code-block:: batch

   pixi run cmake --install build-release --prefix C:/data/code/geoml/install

Linux with Pixi:

.. code-block:: bash

   pixi run cmake --install build-release --prefix "$PWD/install"

With Conda, run the same commands without ``pixi run`` in the activated
environment.

The install prefix contains the headers in ``include/geoml``, the library in
``lib`` and the CMake package files in ``lib/cmake/geoml``.

Build Python Bindings
^^^^^^^^^^^^^^^^^^^^^

Enable Python bindings with ``GEOML_BUILD_PYTHON_BINDINGS=ON``. Run the
configure, build and install commands from the geoml repository root.

The bindings are built for the Python interpreter of the active Pixi or Conda
environment (CMake finds it through ``CONDA_PREFIX``), so run CMake inside that
environment. To use another interpreter, pass ``-DPython3_EXECUTABLE=<path>``.

Windows with Pixi:

.. code-block:: batch

   pixi run cmake -S . -B build-python -G Ninja ^
     -DCMAKE_BUILD_TYPE=Release ^
     -DGEOML_BUILD_PYTHON_BINDINGS=ON ^
     -DGEOML_BUILD_TESTS=OFF
   pixi run cmake --build build-python --parallel
   pixi run cmake --install build-python --prefix .pixi/envs/default
   pixi run python -c "from geoml import pygeoml; print('OK')"

Linux with Pixi:

.. code-block:: bash

   pixi run cmake -S . -B build-python -G Ninja \
     -DCMAKE_BUILD_TYPE=Release \
     -DGEOML_BUILD_PYTHON_BINDINGS=ON \
     -DGEOML_BUILD_TESTS=OFF
   pixi run cmake --build build-python --parallel
   pixi run cmake --install build-python --prefix .pixi/envs/default
   pixi run python -c "from geoml import pygeoml; print('OK')"

With Conda, use the same CMake options without ``pixi run`` and install into
the active Conda environment.

Windows with Conda:

.. code-block:: batch

   cmake -S . -B build-python -G Ninja ^
     -DCMAKE_BUILD_TYPE=Release ^
     -DGEOML_BUILD_PYTHON_BINDINGS=ON ^
     -DGEOML_BUILD_TESTS=OFF
   cmake --build build-python --parallel
   cmake --install build-python --prefix %CONDA_PREFIX%
   python -c "from geoml import pygeoml; print('OK')"

Linux with Conda:

.. code-block:: bash

   cmake -S . -B build-python -G Ninja \
     -DCMAKE_BUILD_TYPE=Release \
     -DGEOML_BUILD_PYTHON_BINDINGS=ON \
     -DGEOML_BUILD_TESTS=OFF
   cmake --build build-python --parallel
   cmake --install build-python --prefix "$CONDA_PREFIX"
   python -c "from geoml import pygeoml; print('OK')"

To run the Python examples from this documentation, save an example to a file
and run it inside the environment, for example with
``pixi run python example.py`` or, with Conda, ``python example.py``. The Python
tests can be run from the repository root with
``pixi run python -m pytest tests/python`` or, with Conda,
``python -m pytest tests/python``.

Build and Run Tests
^^^^^^^^^^^^^^^^^^^

Enable tests with ``GEOML_BUILD_TESTS=ON``. Run the following commands from the
geoml repository root.

Windows with Pixi:

.. code-block:: batch

   pixi run cmake -S . -B build-tests -G Ninja ^
     -DCMAKE_BUILD_TYPE=Release ^
     -DGEOML_BUILD_TESTS=ON
   pixi run cmake --build build-tests --parallel
   pixi run ctest --test-dir build-tests --output-on-failure

Linux with Pixi:

.. code-block:: bash

   pixi run cmake -S . -B build-tests -G Ninja \
     -DCMAKE_BUILD_TYPE=Release \
     -DGEOML_BUILD_TESTS=ON
   pixi run cmake --build build-tests --parallel
   pixi run ctest --test-dir build-tests --output-on-failure

``ctest --test-dir`` must point to the build directory in which the tests were
configured with ``GEOML_BUILD_TESTS=ON``. If you enabled the tests in another
build directory, for example ``build-release``, use that name instead of
``build-tests``, here and in the commands below. Otherwise ctest fails with
``Failed to change working directory ... No such file or directory``.

With Conda, activate the environment (``conda activate geoml-bld``) and use the
same commands without ``pixi run``.

Windows with Conda:

.. code-block:: batch

   cmake -S . -B build-tests -G Ninja ^
     -DCMAKE_BUILD_TYPE=Release ^
     -DGEOML_BUILD_TESTS=ON
   cmake --build build-tests --parallel
   ctest --test-dir build-tests --output-on-failure

Linux with Conda:

.. code-block:: bash

   cmake -S . -B build-tests -G Ninja \
     -DCMAKE_BUILD_TYPE=Release \
     -DGEOML_BUILD_TESTS=ON
   cmake --build build-tests --parallel
   ctest --test-dir build-tests --output-on-failure

The test build contains two test executables:

* ``geoml-unittests`` for unit tests, in ``build-tests/tests/unittests``
* ``geoml-apitest`` for API tests, in ``build-tests/tests/apitests``

If you are already inside the build directory, you can omit ``--test-dir``:

.. code-block:: batch

   cd build-tests
   pixi run ctest --output-on-failure

Run the Test Executables Directly
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

You can also run a test executable directly, for example to see the full
GoogleTest output or to run only some of the tests with ``--gtest_filter``.
Keep two things in mind:

* **Run the executables inside the Pixi or Conda environment.** They need the
  OpenCASCADE shared libraries at runtime, and these libraries are in the
  environment. If you start ``geoml-apitest.exe`` from a plain terminal on
  Windows, a system error dialogue says that ``TKBool.dll``, ``TKFillet.dll``,
  ``TKIGES.dll``, ``TKSTEP.dll`` or another ``TK*.dll`` was not found.
* **Start each executable from its own build directory.** The tests read input
  files from ``TestData/`` relative to the current directory. Started from
  anywhere else, they fail with errors such as
  ``BRepTools::Read(guides, "TestData/...", b)``. ctest changes to the right
  directory automatically.

To run the API tests, change into their build directory and start the executable
through ``pixi run``:

.. code-block:: batch

   cd build-tests\tests\apitests
   pixi run ./geoml-apitest.exe

To run the unit tests afterwards, change into their build directory:

.. code-block:: batch

   cd ..\unittests
   pixi run ./geoml-unittests.exe

To run only some of the tests, add a GoogleTest filter, for example:

.. code-block:: batch

   pixi run ./geoml-unittests.exe --gtest_filter=*Curve*

On Linux, use the same commands with forward slashes and without ``.exe``:

.. code-block:: bash

   cd build-tests/tests/apitests
   pixi run ./geoml-apitest
   cd ../unittests
   pixi run ./geoml-unittests

``pixi run`` finds the geoml environment from these subdirectories as well.

Use ``./`` and forward slashes in paths after ``pixi run``, also on Windows. Pixi
runs the command in its own cross-platform shell, which can treat a backslash as
an escape character. A command such as
``pixi run build-tests\tests\apitests\geoml-apitest.exe`` can then fail with
``build-teststestsapitestsgeoml-apitest.exe: command not found``.

Instead of prefixing every command with ``pixi run``, you can activate the
environment once. Then you can start the executables without ``./``:

.. code-block:: batch

   pixi shell
   cd build-tests\tests\apitests
   geoml-apitest.exe
   cd ..\unittests
   geoml-unittests.exe

With Conda, run ``conda activate geoml-bld`` instead of ``pixi shell``.

Build Documentation
^^^^^^^^^^^^^^^^^^^

Enable the documentation with ``GEOML_BUILD_DOCS=ON``. The documentation build
configures the whole project, so it needs OpenCASCADE as well as Doxygen and
Sphinx from the environment. Run the following commands from the geoml
repository root.

Windows with Pixi:

.. code-block:: batch

   pixi run cmake -S . -B build-docs -G Ninja ^
     -DCMAKE_BUILD_TYPE=Release ^
     -DGEOML_BUILD_DOCS=ON
   pixi run cmake --build build-docs --target Sphinx --parallel

Linux with Pixi:

.. code-block:: bash

   pixi run cmake -S . -B build-docs -G Ninja \
     -DCMAKE_BUILD_TYPE=Release \
     -DGEOML_BUILD_DOCS=ON
   pixi run cmake --build build-docs --target Sphinx --parallel

With Conda, install the documentation tools first (see `Build with Conda`_) and
run the same commands without ``pixi run`` in the activated environment.

The generated HTML pages are written to:

.. code-block:: text

   build-docs/docs/html/index.html

Build Configurations
^^^^^^^^^^^^^^^^^^^^

Common CMake configurations are:

.. list-table::
   :header-rows: 1

   * - Configuration
     - Use
   * - ``Release``
     - Optimised build for normal use.
   * - ``Debug``
     - Debug build with less optimisation.

The commands above use ``Release`` as an example configuration. Use another
configuration, such as ``Debug``, if that better matches your use case.

With Ninja, choose the configuration during configuration:

.. code-block:: bash

   pixi run cmake -S . -B build-debug -G Ninja -DCMAKE_BUILD_TYPE=Debug

On Windows, a program that links against geoml must use the same configuration
as geoml itself. A ``Debug`` program cannot link against a ``Release`` build of
geoml and fails with linker errors such as ``LNK2038: mismatch detected for
'RuntimeLibrary'``.

CMake Options
^^^^^^^^^^^^^

.. list-table::
   :header-rows: 1

   * - Option
     - Description
     - Default
   * - ``GEOML_BUILD_PYTHON_BINDINGS``
     - Build Python bindings.
     - ``OFF``
   * - ``GEOML_BUILD_TESTS``
     - Build unit and API tests.
     - ``OFF``
   * - ``GEOML_BUILD_DOCS``
     - Build Doxygen/Sphinx documentation.
     - ``OFF``
   * - ``GEOML_INSTALL_INTERNAL_API``
     - Additionally install the internal C++ headers and the
       ``geoml_internal`` CMake package. The public headers and the ``geoml``
       CMake package are always installed.
     - ``OFF``

``GEOML_BUILD_EXAMPLES`` also exists, but the repository currently contains no
``examples`` directory, so setting it to ``ON`` makes the CMake configuration
fail. Leave it ``OFF``.

GitHub Package
--------------

GitHub CI builds a Windows package (``geoml-<version>-win64.zip``) and a Linux
package (``geoml-<version>-Linux.tar.gz``, built on Ubuntu 22.04). With a
package you can use geoml from C++ and Python without building it yourself.
This section shows how, using version ``0.1.0`` as an example. Replace it with
the version you downloaded.

Download a Package
^^^^^^^^^^^^^^^^^^

The packages are available in two places:

* **Releases.** For every version tag ``v<version>``, CI drafts a GitHub
  release with both packages and the HTML documentation
  (``geoml-<version>-docs.zip``). Once it is published, the files are listed
  under *Assets* on the `releases page
  <https://github.com/DLR-SC/geoml/releases>`_.
* **Development builds.** Every push to ``main`` and the nightly build store
  the packages as artifacts ``win-package`` and ``linux-package``, and the
  documentation as artifact ``html-documentation``. Open the `CI workflow for
  main branch <https://github.com/DLR-SC/geoml/actions/workflows/main.yml>`_,
  select a successful run and download the artifact from its *Artifacts*
  section. GitHub wraps every artifact in a zip file, so ``win-package.zip``
  contains ``geoml-0.1.0-win64.zip``: unzip the artifact first. Downloading
  artifacts requires a GitHub login, and GitHub deletes them after the
  retention period of the repository.

A package contains:

.. list-table::
   :header-rows: 1
   :widths: 45 55

   * - Path in the package
     - Content
   * - ``include/geoml``
     - C++ headers
   * - ``lib/geoml.lib`` (Windows), ``lib/libgeoml.a`` (Linux)
     - static geoml library
   * - ``lib/cmake/geoml``
     - CMake package files for ``find_package(geoml)``
   * - ``lib/site-packages/geoml`` (Windows),
       ``lib/python3.11/site-packages/geoml`` (Linux)
     - Python module ``geoml``
   * - ``share/doc/geoml/html/index.html``
     - this documentation

Set Up an Environment
^^^^^^^^^^^^^^^^^^^^^

The package contains neither OpenCASCADE nor Python. It is built against
OpenCASCADE 7.6.2, pythonocc-core 7.6.2 and Python 3.11 from the DLR-SC Conda
channel, so you need an environment with exactly these versions. Create it with
Pixi or Conda (see `Install Pixi or Conda`_). For C++ you additionally need a
compiler that is not part of the environment: on Windows Visual Studio 2022 or
the Build Tools for Visual Studio 2022, in an up-to-date version, because an
older compiler cannot link the static library; on Linux GCC (see
`Build Dependencies`_).

The example uses a directory ``geoml-app`` with this layout:

.. code-block:: text

   geoml-app/
     geoml-0.1.0-win64/       extracted package (Linux: geoml-0.1.0-Linux/)
     geoml-cpp-example/
       CMakeLists.txt
       main.cpp
     example.py

**With Pixi**, on Windows and Linux, create the directory and the environment:

.. code-block:: bash

   mkdir geoml-app
   cd geoml-app
   pixi init -c dlr-sc -c dlr-sc/label/tigl-dev -c conda-forge
   pixi add "opencascade==7.6.2" "pythonocc-core==7.6.2" "python=3.11" cmake ninja

The environment is created in ``geoml-app/.pixi/envs/default``. Run all
following commands from ``geoml-app`` or one of its subdirectories, then
``pixi run`` uses this environment.

**With Conda**, create and activate the environment:

.. code-block:: bash

   conda create -n geoml-app --strict-channel-priority -c dlr-sc -c dlr-sc/label/tigl-dev -c conda-forge opencascade=7.6.2 pythonocc-core=7.6.2 python=3.11 cmake ninja
   conda activate geoml-app

With Conda, run the commands below without ``pixi run``, and replace
``.pixi\envs\default`` with ``%CONDA_PREFIX%`` (Windows) or
``.pixi/envs/default`` with ``$CONDA_PREFIX`` (Linux).

Then move the downloaded package to ``geoml-app`` and extract it there.

Windows (``tar`` is part of Windows 10 and newer):

.. code-block:: batch

   tar -xf geoml-0.1.0-win64.zip

Linux:

.. code-block:: bash

   tar -xzf geoml-0.1.0-Linux.tar.gz

Use the Package from C++
^^^^^^^^^^^^^^^^^^^^^^^^

Create the directory ``geoml-cpp-example`` with the following two files. They
are the same as in `Use geoml from C++`_, which explains them in more detail.

``CMakeLists.txt``:

.. literalinclude:: examples/getting_started/CMakeLists.txt
   :language: cmake

``main.cpp``:

.. literalinclude:: examples/getting_started/main.cpp
   :language: cpp

Configure, build and run the example. ``CMAKE_PREFIX_PATH`` points to the
extracted package, so that ``find_package(geoml)`` finds it. OpenCASCADE is
taken from the environment. Use ``CMAKE_BUILD_TYPE=Release``, because the
package contains a Release build. On Windows, a Debug build of your project
fails with ``LNK2038`` linker errors (see `Build Configurations`_).

Windows, in a terminal with the x64 compiler available, for example the
**x64 Native Tools Command Prompt for VS 2022**:

.. code-block:: batch

   cd geoml-cpp-example
   pixi run cmake -S . -B build -G Ninja ^
     -DCMAKE_BUILD_TYPE=Release ^
     -DCMAKE_PREFIX_PATH=../geoml-0.1.0-win64
   pixi run cmake --build build
   pixi run ./build/example.exe

Linux:

.. code-block:: bash

   cd geoml-cpp-example
   pixi run cmake -S . -B build -G Ninja \
     -DCMAKE_BUILD_TYPE=Release \
     -DCMAKE_PREFIX_PATH=../geoml-0.1.0-Linux
   pixi run cmake --build build
   pixi run ./build/example

The example program returns exit code ``0`` if the curve was created. Run it
with ``pixi run`` (or in the activated Conda environment), because it needs the
OpenCASCADE shared libraries of the environment at runtime.

To use geoml in your own CMake project, add the extracted package to
``CMAKE_PREFIX_PATH`` in the same way and use ``find_package(OpenCASCADE)``,
``find_package(geoml)`` and ``target_link_libraries(... geoml)`` as in
``CMakeLists.txt`` above.

Use the Package from Python
^^^^^^^^^^^^^^^^^^^^^^^^^^^

Copy the Python module ``geoml`` from the package into the ``site-packages``
directory of the environment. Run the commands from ``geoml-app``.

Windows:

.. code-block:: batch

   xcopy /E /I geoml-0.1.0-win64\lib\site-packages\geoml .pixi\envs\default\Lib\site-packages\geoml

Linux:

.. code-block:: bash

   cp -r geoml-0.1.0-Linux/lib/python3.11/site-packages/geoml .pixi/envs/default/lib/python3.11/site-packages/

Copy the module, do not only add the package directory to ``PYTHONPATH``. On
Linux, the module finds the OpenCASCADE libraries relative to its own location
in the environment.

Create ``example.py`` in ``geoml-app``. It is the same as in
`Use geoml from Python`_:

.. literalinclude:: examples/getting_started/example.py
   :language: python

Run it on Windows and Linux with:

.. code-block:: bash

   pixi run python example.py

The example prints ``Created a B-spline curve with 3 poles``. More Python
examples are on the :doc:`python_examples` page.

Read the Documentation
^^^^^^^^^^^^^^^^^^^^^^

The package contains this documentation as HTML. Open
``share/doc/geoml/html/index.html`` of the extracted package in a browser. For
a release, the documentation is also attached separately as
``geoml-<version>-docs.zip``, and for a development build as artifact
``html-documentation``.

Use geoml from C++
------------------

To use geoml in your own C++ project, geoml must first be installed (see
`Install After Building`_ or `Build Python Bindings`_, which installs into the
Pixi or Conda environment). Configure, build and run your project in the same
environment that contains OpenCASCADE, because geoml links against it.

Create a small project directory outside the geoml source tree, for example
``geoml-cpp-example``:

.. code-block:: text

   geoml-cpp-example/
     CMakeLists.txt
     main.cpp

Minimal ``CMakeLists.txt``:

.. literalinclude:: examples/getting_started/CMakeLists.txt
   :language: cmake

Minimal ``main.cpp``:

.. literalinclude:: examples/getting_started/main.cpp
   :language: cpp

OpenCASCADE headers usually use the ``.hxx`` extension. For example, include
``Geom_BSplineCurve.hxx`` and not ``Geom_BSplineCurve.h``.

Configure, build and run the example from the ``geoml-cpp-example`` directory.
Use the same ``CMAKE_BUILD_TYPE`` as for geoml, ``Release`` in the commands
below. On Windows, a mismatch fails with ``LNK2038`` linker errors (see
`Build Configurations`_).

**With Pixi.** The example directory is outside the geoml repository, so
``pixi run`` cannot find the geoml Pixi environment on its own. Pass the geoml
``pyproject.toml`` with ``--manifest-path``. The examples below assume geoml is
cloned to ``C:\data\code\geoml`` or ``~/geoml``. Use forward slashes in the paths
after ``pixi run``, also on Windows.

Windows, geoml installed into the Pixi environment:

.. code-block:: batch

   pixi run --manifest-path C:/data/code/geoml/pyproject.toml cmake -S . -B build -G Ninja ^
     -DCMAKE_BUILD_TYPE=Release ^
     "-DCMAKE_PREFIX_PATH=C:/data/code/geoml/.pixi/envs/default;C:/data/code/geoml/.pixi/envs/default/Library"
   pixi run --manifest-path C:/data/code/geoml/pyproject.toml cmake --build build
   pixi run --manifest-path C:/data/code/geoml/pyproject.toml ./build/example.exe

Linux, geoml installed into the Pixi environment:

.. code-block:: bash

   pixi run --manifest-path ~/geoml/pyproject.toml cmake -S . -B build -G Ninja \
     -DCMAKE_BUILD_TYPE=Release \
     -DCMAKE_PREFIX_PATH="$HOME/geoml/.pixi/envs/default"
   pixi run --manifest-path ~/geoml/pyproject.toml cmake --build build
   pixi run --manifest-path ~/geoml/pyproject.toml ./build/example

If geoml was installed into a separate prefix such as ``C:/data/code/geoml/install``
or ``~/geoml/install``, add that prefix to ``CMAKE_PREFIX_PATH``, for example
``"-DCMAKE_PREFIX_PATH=C:/data/code/geoml/install;C:/data/code/geoml/.pixi/envs/default/Library"``
on Windows or ``-DCMAKE_PREFIX_PATH="$HOME/geoml/install;$HOME/geoml/.pixi/envs/default"``
on Linux. OpenCASCADE is still taken from the Pixi environment.

**With Conda.** Activate the environment first. Then ``CONDA_PREFIX`` points to
it.

Windows, geoml installed into the Conda environment:

.. code-block:: batch

   conda activate geoml-bld
   cmake -S . -B build -G Ninja ^
     -DCMAKE_BUILD_TYPE=Release ^
     "-DCMAKE_PREFIX_PATH=%CONDA_PREFIX%;%CONDA_PREFIX%\Library"
   cmake --build build
   build\example.exe

Windows, geoml installed into ``C:\data\code\geoml\install``:

.. code-block:: batch

   conda activate geoml-bld
   cmake -S . -B build -G Ninja ^
     -DCMAKE_BUILD_TYPE=Release ^
     "-DCMAKE_PREFIX_PATH=C:\data\code\geoml\install;%CONDA_PREFIX%\Library"
   cmake --build build
   build\example.exe

Linux, geoml installed into the Conda environment or into ``~/geoml/install``:

.. code-block:: bash

   conda activate geoml-bld
   cmake -S . -B build -G Ninja \
     -DCMAKE_BUILD_TYPE=Release \
     -DCMAKE_PREFIX_PATH="$HOME/geoml/install;$CONDA_PREFIX"
   cmake --build build
   ./build/example

The example program returns exit code ``0`` if the curve was created.

Use geoml from Python
---------------------

To use geoml from Python, the Python bindings must first be installed into the
Pixi or Conda environment (see `Build Python Bindings`_). Run your scripts with
the Python interpreter of that environment. It also contains
``pythonocc-core``, which provides the OpenCASCADE classes such as ``gp_Pnt``.

Create a small project directory outside the geoml source tree, for example
``geoml-python-example``, with one file:

.. code-block:: text

   geoml-python-example/
     example.py

Minimal ``example.py``:

.. literalinclude:: examples/getting_started/example.py
   :language: python

geoml functions that take several points expect a geoml point container, not a
Python list. ``containers.point_vector`` converts the list.

Run the example from the ``geoml-python-example`` directory.

**With Pixi.** As for C++, pass the geoml ``pyproject.toml`` with
``--manifest-path``, because the example directory is outside the geoml
repository.

Windows:

.. code-block:: batch

   pixi run --manifest-path C:/data/code/geoml/pyproject.toml python example.py

Linux:

.. code-block:: bash

   pixi run --manifest-path ~/geoml/pyproject.toml python example.py

**With Conda.** Activate the environment first, on Windows and Linux:

.. code-block:: bash

   conda activate geoml-bld
   python example.py

The example prints ``Created a B-spline curve with 3 poles``. More Python
examples are on the :doc:`python_examples` page.

Troubleshooting
---------------

If ``conda env create -f environment.yml`` fails after a partial or outdated
environment was already created, remove the environment and recreate it from the
current ``environment.yml``:

.. code-block:: batch

   conda deactivate
   conda env remove -n geoml-bld
   conda env create -f environment.yml
   conda activate geoml-bld

Both ``environment.yml`` and the Pixi environment pin OpenCASCADE 7.6.2,
``pythonocc-core`` 7.6.2 and Python 3.11. ``pythonocc-core`` must match the
OpenCASCADE version: a newer ``pythonocc-core`` from conda-forge pulls in a
second OpenCASCADE (package ``occt``) with incompatible headers, and the geoml
build fails with errors such as ``C2143: syntax error: missing ';' before '&'``.
Do not install or update ``pythonocc-core``, ``opencascade``, ``occt`` or
``python`` separately in an already-created environment.

If CMake cannot find OpenCASCADE, make sure that you run CMake inside the
environment: prefix the command with ``pixi run`` or activate the Conda
environment first.

If CMake cannot find a C++ compiler on Windows, start the build from an
**x64 Native Tools Command Prompt for VS**. You can check that the compiler is
available with:

.. code-block:: batch

   where cl

On Linux, check that ``g++ --version`` works, otherwise install a compiler (see
`Build Dependencies`_).

If ``pixi run`` fails with ``could not find pixi.toml or pyproject.toml with
tool.pixi``, the current directory is not inside the geoml repository. Either
change into the repository or pass ``--manifest-path`` with the path to the geoml
``pyproject.toml`` (see `Use geoml from C++`_).

If dependency paths look wrong, delete the build directory and configure again.

If running a geoml executable on Windows (for example ``geoml-apitest.exe``)
fails with a system error saying that ``TKBool.dll``, ``TKFillet.dll``,
``TKIGES.dll``, ``TKSTEP.dll`` or another ``TK*.dll`` was not found, the
OpenCASCADE libraries are not on ``PATH``. This happens when the executable is
started from a terminal where the Pixi or Conda environment is not active. Run it
through ``pixi run``, from a ``pixi shell``, or after ``conda activate
geoml-bld``. For a single terminal session, you can also add the library
directory to ``PATH`` manually:

.. code-block:: batch

   set PATH=C:\data\code\geoml\.pixi\envs\default\Library\bin;%PATH%

On Linux, the equivalent error is ``error while loading shared libraries:
libTKBool.so...``. Fix it in the same way, by running the executable inside the
activated environment.

If compilation fails with an error such as ``C1083`` and
``Geom_BSplineCurve.h`` cannot be opened, check the include name in
``main.cpp``. The OpenCASCADE header is named ``Geom_BSplineCurve.hxx``.
