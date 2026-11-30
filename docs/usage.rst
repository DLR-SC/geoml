.. `toctree`

Usage
=====

.. _tagtrack-usage:

Tracking tags across modeling operations
----------------------------------------

``geoml::TagTrack`` rules are owned by an explicit ``geoml::ModelingContext``
rather than stored on ``geoml::Shape``. Register a track on an input shape,
optionally apply it explicitly, and pass the context to modeling operations so
matching subshapes on the result receive the tag.

.. code-block:: cpp

   #include <geoml/boolean_ops/modeling.hpp>
   #include <geoml/modeling/ModelingContext.h>
   #include <geoml/predicates/predicate_functions.h>

   geoml::ModelingContext context;

   auto criterion = geoml::is_edge && geoml::is_descendent_of(edge);
   context.add_tag_track(wing, geoml::TagTrack("wing-edge", criterion, 2));

   // Registration does not apply the track immediately.
   // Call apply_tag_tracks() if tags are also needed on the source shape itself:
   context.apply_tag_tracks(wing);

   // Pass the context explicitly to modeling operations with history mapping:
   auto aircraft = geoml::boolean_union(wing, fuselage, context);
   auto wing_edges = aircraft.select_subshapes(
       geoml::is_edge && geoml::has_tag("wing-edge"));

Behavior and lifetime
~~~~~~~~~~~~~~~~~~~~~

* **Explicit application and step count:** ``add_tag_track()`` stores the track
  without applying it immediately. ``apply_tag_tracks(shape)`` evaluates all
  tracks with ``m_remainingSteps > 0`` registered on ``shape`` in registration
  order without decrementing ``m_remainingSteps``.
* **Operation propagation:** Modeling operations with history mapping—such as
  ``boolean_union()``, ``boolean_subtract()``, and ``make_fillet()``—accept a
  ``ModelingContext&`` overload. They collect tracks registered on the
  top-level input shapes in input order, apply active tracks to the result, and
  keep tracks with ``m_remainingSteps > 1`` on the result with their step count
  decremented by one. Operations called without a context remain usable and do
  not propagate tracks.
* **Ownership and cycles:** ``Shape`` never holds an owning reference to a
  ``ModelingContext`` or to any ``TagTrack``. Internally, ``ModelingContext``
  associates tracks with shapes through non-owning weak references to
  ``Shape::Data``:

  * If a track predicate does **not** capture the target ``Shape``, the lookup
    key does not extend the shape's lifetime and expired entries are lazily
    pruned on subsequent context operations.
  * If a track predicate **does** capture a ``Shape`` (including the shape used
    as the lookup key), no ownership cycle is created. However, because the
    stored predicate holds a strong ``Shape`` reference, lazy pruning alone
    will not release that entry while the ``ModelingContext`` stays alive.
    Destroying (or move-assigning over) the ``ModelingContext`` releases all
    tracks and every ``Shape`` reference captured by their predicates.
