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
empty document, `--control-nets` shows control nets, `--view-dir x,y,z` looks from a direction, `--hide-docks` shows only the 3D view, `--screenshot FILE` saves the window and
quits, `--self-test REPORT` evaluates all operations and examples without a window.

## Usage

* **Operations** (left): the geoml API by category. Choose one and press *Create...*.
* **Parameters** (right): the arguments of the new or selected object. Object references are
  chosen from a list or picked in the 3D view (*Pick*, Esc cancels); a reference can address
  a sub-shape (edge, face, ... by index). With *Live update* every change recomputes the object
  and everything that depends on it.
* **Objects**: everything in the document; inputs consumed by an operation are hidden.
  Double-click to rename, the check box toggles visibility, Del deletes (with dependents).
* **Node editor** (bottom): visual programming in the style of Grasshopper, see below.
* **View** menu: fit, projections, control nets (C) and face edges.
* **Examples** menu: blend surface playground, `BlendSurfaceConnection`/`BlendSurface` with
  control points, blend curve playground, modeling with history and predicates, Gordon surface,
  a fan with three swept blades whose trailing edges are serrated by boolean cuts, an airliner,
  and three node graphs (below).

## Airliner example

![The airliner example](airliner.png)

An airliner of about A320 size (in metres), built only from fair lofts (`interpolate_curves`) through
smooth families of section curves and from revolved profiles (`revolving_shape`):

* fuselage: superelliptic sections with a drooping, blunt nose and an upswept tail cone,
* wing: NACA-like sections with decreasing thickness and camber, washout, an unswept inner
  trailing edge (Yehudi) blended smoothly into the outer wing, and a winglet that bends up on an arc
  with increasing sweep,
* horizontal tail with dihedral, a fin with a dorsal fillet,
* nacelles with spinner and exhaust cone, and pylons; the left side is a mirror of the right.

The sliders *wing position (x)* and *fin size* move the wing group along the fuselage and scale
the fin.

## Node editor (visual programming)

![The selection cases example of the documentation as a node graph](node_editor.png)

Every object of the document is a node: its parameters are inputs on the left, its result is the
output on the right. The node editor and the other views show the same document, so a node created
here appears in the object list and the 3D view, and the other way round.

* **Connect:** drag from an output to an input. While dragging, the inputs that accept the wire are
  highlighted. Dropping on the empty canvas opens the operation search and wires the new node.
* **Disconnect:** drag a connected input away (or onto another input), or right-click the wire.
* **Add nodes:** double-click the canvas (or *+ Add node*) and type a few letters of the operation.
* **Wired values:** besides object references, number, true/false, point, vector and point list
  parameters take wires. The *Params* nodes provide *Number slider*, *Integer slider*,
  *Boolean toggle*, *Point XYZ*, *Vector XYZ* and *Merge points*; *Math* has `a + b`, `a - b`,
  `a * b`, `a / b`, `a < b`, `sin` and `cos`. True/false queries such as `has_subshape_that`
  can drive true/false parameters. Dragging a slider recomputes everything downstream.
* The document keeps every object after its inputs: wiring a new node into an older one reorders
  the objects. Wires that would create a cycle are refused.
* Dashed wires reference a sub-shape (an edge, a face, ...) of the source. The eye in a node's
  header shows or hides it in the 3D view. *Arrange* lays the graph out from inputs to results.

Node-graph examples:

* **Selection cases with history predicates** (`docs/examples/selection_cases_example.cpp`):
  a box B moves along the front upper edge X of a box (slider `d`) and is subtracted from it.
  `has_subshape_that(is_modified_descendent_of(X))` decides the case: if B cuts X, the edges of
  the notch on the front face are filleted (selection 1), otherwise X itself (selection 2).
  `select_case (two cases)` combines them into the selection criterion
  L = (case 1 && selection 1) || (case 2 && selection 2).
* **Shape history** (`docs/examples/shape_history_example.cpp`): drill a hole through a box and
  cut away a corner. History predicates find the faces from the top face, from the tools and
  from the box only; sliders change the drill radius and the corner size.
* **Parametric tree:** a trunk and two rings of branches, all dimensions on sliders.

## Architecture (MVC)

* `model/`: `Document` of `ModelObject`s; each object stores the operation and arguments it
  was created with (its recipe) so edits recompute its dependents. `Operation` holds the
  operation registry and typed argument access.
* `operations/`: wrappers that expose the geoml API as operations.
* `view/`: Qt widgets (3D viewer, object list, operation browser, parameter editor, properties,
  node editor).
* `controller/`: wires views and model (creating, editing, picking, presentation in the 3D view).
