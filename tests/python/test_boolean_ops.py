from geoml import pygeoml
from OCC.Core.BRepPrimAPI import BRepPrimAPI_MakeBox, BRepPrimAPI_MakeSphere

import pytest 


###########################################################################
##################### test geoml/boolean_ops/modeling.hpp #################
###########################################################################


def test_boolean_ops():

    box = BRepPrimAPI_MakeBox(10.0, 10.0, 10.0).Shape()
    sphere = BRepPrimAPI_MakeSphere(5.0).Shape()

    box_shape = pygeoml.Shape(box)
    sphere_shape = pygeoml.Shape(sphere)

    # test: Shape boolean_subtract(Shape const& shape, Shape const& cutting_tool);
    subtracted_shape = pygeoml.boolean_subtract(box_shape, sphere_shape)
    assert type(subtracted_shape) is pygeoml.Shape

    # test: Shape operator-(Shape const& shape, Shape const& cutting_tool);
    subtracted_shape_1 = sphere_shape - box_shape
    assert type(subtracted_shape) is pygeoml.Shape

    # test: Shape boolean_union(Shape const& shape_1, Shape const& shape_2);
    united_shape = pygeoml.boolean_union(box_shape, sphere_shape)
    assert type(subtracted_shape) is pygeoml.Shape

    # test: Shape operator+(Shape const& shape_1, Shape const& shape_2);
    united_shape_1 = box_shape + sphere_shape
    assert type(united_shape_1) is pygeoml.Shape

    # test: boolean_subtract / boolean_union with ModelingContext
    context = pygeoml.ModelingContext()
    tag_track = pygeoml.TagTrack(
        "tracked_box_edge",
        pygeoml.is_edge & pygeoml.is_descendent_of_subshape_in(box_shape),
        2,
    )
    context.add_tag_track(box_shape, tag_track)

    untracked_subtract = pygeoml.boolean_subtract(box_shape, sphere_shape)
    assert untracked_subtract.select_subshapes(pygeoml.has_tag("tracked_box_edge")).is_empty()

    tracked_subtract = pygeoml.boolean_subtract(box_shape, sphere_shape, context)
    assert not tracked_subtract.select_subshapes(pygeoml.has_tag("tracked_box_edge")).is_empty()

    tracked_union = pygeoml.boolean_union(box_shape, sphere_shape, context)
    assert not tracked_union.select_subshapes(pygeoml.has_tag("tracked_box_edge")).is_empty()
