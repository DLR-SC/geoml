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
For the render view: `--render` shows it, `--samples N` is how many samples a screenshot waits for
(default 64), `--render-options mode=studio|clay|xray|field,cut=x|y|z|off[:position[:flip]],material=0..3,sun=azimuth:elevation,offset=d,lines=step`
and `--render-dir x,y,z` set it up. For checking examples: `--model-view` stays in the 3D view,
`--show "name;name"` shows only these objects, `--print-errors` lists failed objects. The environment
variable `GEOML_GUI_SHADER_DUMP=FILE` writes the generated ray marching shader.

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
  three node graphs (below) and a cooled turbine blade (BRep + SDF, below).
* **Render** tab (next to the 3D view): the ray marching renderer, below.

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

## SDF modelling (mixed BRep and SDF)

Signed distance fields (SDFs) describe a solid by the distance to its surface: negative inside,
positive outside. Booleans with fillets, shells, lattices and patterns are cheap and never fail, which
is what BRep modelling finds hard, while BRep keeps exact, fair surfaces. The two are mixed:

* **SDF primitives:** sphere, box (rounded), cylinder, capsule, cone, torus, half-space, and the
  triply periodic minimal surface lattices gyroid, Schwarz P and diamond (sheet or network).
* **SDF operations:** union, intersection and difference with a smoothness (a fillet or rounding
  of that size), offset, shell (inward, centered, outward).
* **SDF transformations & patterns:** translate, rotate, scale, mirror copy, linear array, polar
  array, twist.
* **SDF conversions:** *from shape* turns any BRep shape into a distance grid: it is triangulated,
  the unsigned distance comes from a BVH, the sign from the generalized winding number, so slightly
  open or self-touching shells work too. Open surfaces (faces, open shells such as a blend surface)
  have no inside; the *mode* says what they become: *auto* makes closed shapes solids and open ones
  walls (of the given thickness, or 1 % of the size), *solid*, *wall*, or *side*: the side behind the
  surface (against its normals), to trim solids with a freeform surface. Every SDF operation also
  accepts a shape directly. *to mesh* turns an SDF into a triangulated shape (surface nets) for the
  BRep world; the 3D view shows SDF objects this way. *to B-rep (faces by origin)* gives an SDF solid
  a boundary representation with history (see below).
* **Utilities/make_solid (cap planar ends)** closes a loft with planar faces into a solid.

## Render view (ray marching, BRep + SDF)

The *Render* tab draws the visible objects with a physically based ray marcher on the GPU
(OpenGL 3.3): SDF trees are compiled to GLSL (numbers are uniforms, so dragging a slider does not
recompile), BRep shapes are rasterized and shadowed through a coarse distance grid. Progressive
path tracing gives soft sun shadows, sky light with occlusion and glossy reflections in a studio
with soft boxes; while the camera moves a fast preview is shown. Modes: *Studio* (materials: polished
or brushed metal, ceramic, plastic), *Clay*, *X-ray* (material thickness, shows the inside) and
*Distance field*. *Section* cuts the scene along x, y or z, with capped solids.

**Seeing the distance field.** *Distance field* colors the section plane by the signed distance to
the visible solids (warm inside, cool outside) with iso-lines (*Lines*: their spacing, every fifth
line stronger, auto: about 25 across the scene); the surface is the black line. *Offset* draws the
solids at a distance d instead of 0, in every mode: the equidistant surfaces (d > 0 outside, d < 0
inside); in the distance field mode the offset surface is the white line. Far from a converted BRep
shape (outside its grid) the field is a smooth estimate.

![The distance field of the mould insert with conformal cooling, at the height of a cooling ring](distance_field.png) Left mouse orbits, right or middle
mouse pans, the wheel zooms, a double click fits; *Match 3D view* takes the camera of the 3D view,
*Save image...* (or File > Save view as image...) saves the render.

## Cooled turbine blade example

![The cooled turbine blade, cut open: serpentine passages with trip strips, gyroid and pin fins](turbine_blade.png)

![A section through the cooled turbine blade at mid-span](turbine_blade_section.png)

A high-pressure turbine blade (in mm), modelled with both kernels:

* **BRep (geoml):** the airfoil is a fair loft (`interpolate_curves`) through twisted, cambered
  sections with a thick leading edge and a rounded trailing edge, capped into a solid
  (*make_solid*); the platform is a box.
* **SDF:** both are converted to distance grids and joined with a smooth union (the fillet), together
  with a fir-tree root. The cooling structure is designed in the untwisted chord frame and then
  follows the airfoil with *rotate* and *twist* at the blade's twist rate:
  * a cavity (the airfoil offset inward by the wall thickness) with a three-pass serpentine between
    a leading edge passage and a trailing edge passage, separated by ribs,
  * a gyroid lattice in the leading edge passage,
  * angled trip strips (turbulators) on the walls of the serpentine, limited to a band along the
    walls by an offset of the cavity,
  * a staggered pin fin bank in the trailing edge passage, trailing edge slots,
  * a showerhead of three hole rows at the leading edge and film cooling rows on both sides,
  * coolant feeds from the bottom of the root, dust holes and a squealer pocket in the tip.

Sliders: wall thickness, pin fin radius, film hole radius and the platform fillet; the distance
grids are cached, so the blade updates at once and the renderer only uploads new numbers.

## Lightweight bracket example (BRep and SDF mixed)

![The lightweight bracket, cut open: freeform top, skin and gyroid infill](mixed_bracket.png)

Each kernel does what it is good at:

* **BRep (geoml):** the block, a freeform top surface (a loft through three B-spline sections; the
  middle one is raised by the *crest height* slider), the bolt bosses and holes (cylinders) and a
  slot (a box).
* **BRep to SDF:** the block becomes a solid; the open top surface becomes *the side below it*
  (mode 3), so an intersection trims the block with the freeform surface, with a rounded edge.
* **SDF:** a skin of constant thickness with a gyroid infill, the bosses joined to the lattice with
  a fillet, the bolt holes and the slot subtracted. The BRep cylinders and the box go into the SDF
  operations directly.

Sliders: wall thickness, gyroid cell size, crest height of the top surface, boss fillet.

## Mould insert example (parametric BRep + SDF with history predicates)

![The mould insert cut through the cooling rings](mould_insert.png)

A mould insert for a plastic cup needs cooling channels at a constant distance c from the cavity
(*conformal cooling*, made possible by additive manufacturing):

1. **BRep:** the part is a box with all edges rounded (*make_fillet*; the edges chosen by the
   predicate *is_edge*); the insert is a steel block minus the part.
2. **History predicate:** the cavity faces are the faces of the insert that descend from the part
   (`is_face && is_descendent_of_subshape_in(part)`), not the faces of the block. The selection is
   by origin, not by index or position: it holds when the fillet radius or the size of the part
   changes and the boolean numbers the faces differently.
3. **SDF:** the cavity faces, an open surface, become a wall of thickness 2c: its distance is
   |distance to the cavity| − c, zero where the channels run. A centered shell of thickness 2r is
   the band at distance c; horizontal slabs cut it into rings; two feeds drilled from the bottom at
   distance c from the cavity end (x = 28 + c, computed from the slider) reach the rings; the
   channels are subtracted from the insert.

4. **Back to BRep, with history:** *to B-rep* turns the SDF insert into a B-rep whose faces descend
   from the faces of the shapes the grids were made from. `is_descendent_of_subshape_in(part)` now
   selects SDF faces: the moulding surface (tagged as coming from the insert) and the walls of the
   cooling channels (made from the distance to the cavity, so they descend from the part too).

![The B-rep of the SDF insert: the moulding surface and the channel walls, selected by history](sdf_brep.png)

Sliders: part fillet radius, cooling distance c, channel radius. The self-test checks that the
rings stay at distance c from the cavity wall when the fillet and c change, and that the history
predicates find the moulding surface (as many faces as the BRep cavity) and the channel walls among
the faces of the SDF B-rep.

## A B-rep for SDF solids

SDF solids have no faces or edges, so the naming and history of geoml would not reach inside them.
*SDF conversions/to B-rep (faces by origin)* gives them a boundary representation:

* **Faces by origin.** Every node can say where the surface at a point comes from (`Node::evalTag`):
  the leaf (primitive, lattice, distance grid), which surface of it (the six sides of a box, the
  side and caps of a cylinder or cone, the face of a converted shape nearest to the point), the
  inner or outer wall of a shell, the copy of a pattern, and in a smooth boolean the fillet between
  two of them. The surface nets mesh splits into faces by this origin (cleaned up, small pieces
  merged).
* **Topology.** Where faces meet there are edges (polylines, shared by both faces, with their
  polygons on both triangulations), where edges meet vertices; faces have wires, the faces form a
  closed shell and a solid. A box gives 6 faces, 12 edges and 8 vertices. Edges are faired: surface
  nets cut sharp edges into a zigzag, so every edge is smoothed along itself and put back on the
  surface.
* **History and names.** The result is a geoml operation: a face of a converted shape descends from
  the face of that shape it lies on (which has its own history), a fillet face from both sides. Faces
  are tagged with the object they come from: `sdf: <object>`, fillets `sdf fillet` and
  `sdf fillet of: <object>`. So history predicates and `has_tag` select SDF faces like BRep faces.

The faces and edges are triangulations and polylines without exact geometry, good for selecting,
display and export; fitting B-spline patches to the faces would be the next step.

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
* `operations/`: wrappers that expose the geoml API (and the SDF kernel) as operations.
* `sdf/`: a small SDF kernel without Qt: node trees, GLSL code generation, BRep/mesh to distance
  grid, SDF to mesh.
* `render/`: the ray marching render engine (OpenGL 3.3 core).
* `view/`: Qt widgets (3D viewer, object list, operation browser, parameter editor, properties,
  node editor, render view).
* `controller/`: wires views and model (creating, editing, picking, presentation in the 3D view and
  the render view).
