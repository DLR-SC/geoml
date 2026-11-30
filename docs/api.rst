.. `toctree`

.. _geoml-api:

*************
API Reference
*************

The parametric library API consists of the following parts:

* :ref:`geoml/surface/modeling.h <surfacemodel-api>`: the core API everything required to build up compute graphs.
* :ref:`tagtrack-api`: ``ModelingContext`` and ``TagTrack`` for propagating tags across modeling operations.

All functions and types provided by the library reside in namespace ``geoml``.

.. _basic-api:
.. doxygenfunction:: geoml::init    
.. doxygenclass:: geoml::Error

.. _surfacemodel-api:

Surface Modeling
----------------

.. doxygenfile:: geoml/surface/modeling.h

.. _tagtrack-api:

Tag Tracking and Modeling Context
---------------------------------

See :ref:`tagtrack-usage` for a worked modeling example and lifetime semantics.

.. doxygenclass:: geoml::ModelingContext
   :members:

.. doxygenstruct:: geoml::TagTrack
   :members:
