# geoml-gui

An interactive Qt application to experiment with the geoml API, in particular with
`blend_surface`. It links the geoml library directly and shows results in an
OpenCASCADE 3D view.

![geoml-gui with the blend surface playground](screenshot.png)

## Build

Qt 5 is part of the build environment (`environment.yml`). Configure geoml with the GUI enabled:

```
cmake -S . -B build-gui -G Ninja -DCMAKE_BUILD_TYPE=Release -DGEOML_BUILD_GUI=ON
cmake --build build-gui --target geoml-gui
```

## Run

The OpenCASCADE and Qt libraries must be on `PATH`, e.g. by running from the activated
environment. The build writes a `qt.conf` next to the executable so the Qt plugins are found;
otherwise set `QT_PLUGIN_PATH` to the environment's `Library/plugins` folder.

```
build-gui/gui/geoml-gui
```

### Stand-alone folder (double-click to run)

`gui/deploy.ps1` copies `geoml-gui.exe` together with every DLL it needs (Qt, OpenCASCADE,
their dependencies, the MSVC runtime) into `dist/geoml-gui`. That folder runs on Windows without
the build environment: double-click `geoml-gui.exe`, or copy/zip the whole folder.

```
powershell -ExecutionPolicy Bypass -File gui\deploy.ps1
```

Command line options: `--example N` loads example N (default 0), `--empty` starts with an
empty document, `--control-nets` shows control nets, `--view-dir x,y,z` looks from a direction, `--screenshot FILE` saves the window and
quits, `--self-test REPORT` evaluates all operations and examples without a window.

## Usage

* **Operations** (left): the geoml API by category. Choose one and press *Create...*.
* **Parameters** (right): the arguments of the new or selected object. Object references are
  chosen from a list or picked in the 3D view (*Pick*, Esc cancels); a reference can address
  a sub-shape (edge, face, ... by index). With *Live update* every change recomputes the object
  and everything that depends on it.
* **Objects**: everything in the document; inputs consumed by an operation are hidden.
  Double-click to rename, the check box toggles visibility, Del deletes (with dependents).
* **View** menu: fit, projections, control nets (C) and face edges.
* **Examples** menu: blend surface playground, `BlendSurfaceConnection`/`BlendSurface` with
  control points, blend curve playground, modeling with history and predicates, Gordon surface,
  and a fan with three swept blades whose trailing edges are serrated by boolean cuts.

## Architecture (MVC)

* `model/`: `Document` of `ModelObject`s; each object stores the operation and arguments it
  was created with (its recipe) so edits recompute its dependents. `Operation` holds the
  operation registry and typed argument access.
* `operations/`: wrappers that expose the geoml API as operations.
* `view/`: Qt widgets (3D viewer, object list, operation browser, parameter editor, properties).
* `controller/`: wires views and model (creating, editing, picking, presentation in the 3D view).
