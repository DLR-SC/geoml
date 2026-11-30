#include <geoml/boolean_ops/modeling.hpp>
#include <geoml/modeling/ModelingContext.h>
#include <geoml/naming_choosing/Shape.h>
#include <geoml/predicates/predicate_functions.h>
#include <geoml/primitives/modeling.hpp>
#include <geoml/utilities/utilities.h>
#include <topology/Operation.h>

#include <gtest/gtest.h>

#include <BRepBuilderAPI_MakeVertex.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <TopoDS_TShape.hxx>
#include <gp_Pnt.hxx>

#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

class CopyOperation : public geoml::Operation<CopyOperation>
{
public:
    explicit CopyOperation(std::vector<geoml::Shape> const& inputs)
        : geoml::Operation<CopyOperation>(inputs)
    {}

    geoml::Shape perform() const
    {
        return geoml::Shape(m_inputs.front().shape());
    }

    void map_subshapes(geoml::Shape&) const {}
};

} // namespace

TEST(ModelingContext, self_referencing_predicate_releases_shape_on_context_destruction)
{
    using namespace geoml;

    Handle(TopoDS_TShape) box_tshape;
    int base_refs = 0;
    std::weak_ptr<int> predicate_sentinel;

    {
        ModelingContext context;
        {
            TopoDS_Shape raw_box = BRepPrimAPI_MakeBox(1.0, 1.0, 1.0).Shape();
            box_tshape = raw_box.TShape();
            Shape box{raw_box};
            raw_box.Nullify();
            base_refs = box_tshape->GetRefCount() - 1;
            ASSERT_EQ(box_tshape->GetRefCount(), base_refs + 1);

            auto pred_token = std::make_shared<int>(42);
            predicate_sentinel = pred_token;

            // Direct issue #94 reproducer plus additional Shape-capturing predicates.
            context.add_tag_track(box, TagTrack("Box", is_descendent_of(box), 10));
            context.add_tag_track(box, TagTrack("Unmodified", is_unmodified_descendent_of(box), 2));
            context.add_tag_track(box, TagTrack("HasSelf", has_subshape(box), 2));
            context.add_tag_track(
                box,
                TagTrack(
                    "CapturedLambda",
                    [box, pred_token = std::move(pred_token)](Shape const& candidate) {
                        return candidate.is_descendent_of(box);
                    },
                    2));

            // Registration must not apply tracks immediately.
            EXPECT_FALSE(box.has_tag("Box"));
            EXPECT_FALSE(box.has_tag("CapturedLambda"));

            context.apply_tag_tracks(box);
            EXPECT_TRUE(box.has_tag("Box"));
            EXPECT_TRUE(box.has_tag("CapturedLambda"));
        }

        // Because the predicates themselves hold strong Shape references to the
        // map-key shape, lazy pruning alone cannot drop the entry while context lives.
        Shape other = create_box(1.0, 1.0, 1.0);
        context.add_tag_track(other, TagTrack("other", is_edge, 1));
        EXPECT_FALSE(predicate_sentinel.expired());
        EXPECT_GT(box_tshape->GetRefCount(), base_refs);
    }

    // Destroying the ModelingContext releases all tracks and captured Shape references.
    EXPECT_TRUE(predicate_sentinel.expired());
    EXPECT_EQ(box_tshape->GetRefCount(), base_refs);
}

TEST(ModelingContext, destroying_context_releases_captured_references_while_shape_survives)
{
    using namespace geoml;

    TopoDS_Shape raw_box = BRepPrimAPI_MakeBox(1.0, 1.0, 1.0).Shape();
    Handle(TopoDS_TShape) box_tshape = raw_box.TShape();
    Shape surviving_box{raw_box};
    raw_box.Nullify();
    int const surviving_refs = box_tshape->GetRefCount();

    std::weak_ptr<int> context_owned_token;
    {
        ModelingContext context;
        auto token = std::make_shared<int>(7);
        context_owned_token = token;
        context.add_tag_track(
            surviving_box,
            TagTrack(
                "ScopedRule",
                [surviving_box, token = std::move(token)](Shape const& candidate) {
                    return candidate.is_same(surviving_box);
                },
                3));
        context.apply_tag_tracks(surviving_box);
        EXPECT_FALSE(context_owned_token.expired());
    }

    EXPECT_TRUE(context_owned_token.expired());
    EXPECT_EQ(box_tshape->GetRefCount(), surviving_refs);
    EXPECT_TRUE(surviving_box.has_tag("ScopedRule"));
}

TEST(ModelingContext, non_capturing_lookup_keys_do_not_extend_shape_lifetime)
{
    using namespace geoml;

    ModelingContext long_lived_context;
    Handle(TopoDS_TShape) ephemeral_tshape;
    int base_refs = 0;
    std::weak_ptr<int> predicate_sentinel;

    {
        TopoDS_Shape raw_box = BRepPrimAPI_MakeBox(1.0, 1.0, 1.0).Shape();
        ephemeral_tshape = raw_box.TShape();
        Shape ephemeral{raw_box};
        raw_box.Nullify();
        base_refs = ephemeral_tshape->GetRefCount() - 1;
        ASSERT_EQ(ephemeral_tshape->GetRefCount(), base_refs + 1);

        auto pred_token = std::make_shared<int>(99);
        predicate_sentinel = pred_token;
        long_lived_context.add_tag_track(
            ephemeral,
            TagTrack(
                "Face",
                [pred_token = std::move(pred_token)](Shape const& candidate) {
                    return candidate.is_type(TopAbs_FACE);
                },
                2));
        EXPECT_FALSE(predicate_sentinel.expired());
    }

    // Weak lookup keys never keep Shape::Data alive once user handles are gone.
    EXPECT_EQ(ephemeral_tshape->GetRefCount(), base_refs);

    // Subsequent context activity lazily prunes expired map entries and their predicates.
    Shape trigger = create_box(1.0, 1.0, 1.0);
    long_lived_context.add_tag_track(trigger, TagTrack("trigger", is_edge, 1));
    EXPECT_TRUE(predicate_sentinel.expired());
}

TEST(ModelingContext, lazy_pruning_reclaims_transitive_expired_chains)
{
    using namespace geoml;

    ModelingContext context;
    Handle(TopoDS_TShape) shape_a_tshape;
    Handle(TopoDS_TShape) shape_b_tshape;
    int base_refs_a = 0;
    int base_refs_b = 0;
    std::weak_ptr<int> sentinel_a;
    std::weak_ptr<int> sentinel_b;

    {
        TopoDS_Shape raw_a = BRepPrimAPI_MakeBox(1.0, 1.0, 1.0).Shape();
        TopoDS_Shape raw_b = BRepPrimAPI_MakeBox(2.0, 1.0, 1.0).Shape();
        shape_a_tshape = raw_a.TShape();
        shape_b_tshape = raw_b.TShape();
        Shape shape_a{raw_a};
        Shape shape_b{raw_b};
        raw_a.Nullify();
        raw_b.Nullify();
        base_refs_a = shape_a_tshape->GetRefCount() - 1;
        base_refs_b = shape_b_tshape->GetRefCount() - 1;

        auto tok_a = std::make_shared<int>(1);
        auto tok_b = std::make_shared<int>(2);
        sentinel_a = tok_a;
        sentinel_b = tok_b;

        // Track on A captures B; track on B captures no Shape.
        context.add_tag_track(
            shape_a,
            TagTrack(
                "from_a",
                [shape_b, tok_a = std::move(tok_a)](Shape const& s) { return s.is_same(shape_b); },
                1));
        context.add_tag_track(
            shape_b,
            TagTrack(
                "from_b",
                [tok_b = std::move(tok_b)](Shape const& s) { return s.is_type(TopAbs_FACE); },
                1));
    }

    // A expired immediately (nothing captures A); B is kept alive only by A's expired entry.
    EXPECT_EQ(shape_a_tshape->GetRefCount(), base_refs_a);

    // One prune pass triggered by a context operation must reclaim A and transitively B.
    Shape unrelated = create_box(1.0, 1.0, 1.0);
    context.apply_tag_tracks(unrelated);
    EXPECT_TRUE(sentinel_a.expired());
    EXPECT_TRUE(sentinel_b.expired());
    EXPECT_EQ(shape_b_tshape->GetRefCount(), base_refs_b);
}

TEST(ModelingContext, move_transfers_tracks_and_move_assign_releases_previous_tracks)
{
    using namespace geoml;

    Handle(TopoDS_TShape) box_tshape;
    int base_refs = 0;
    std::weak_ptr<int> sentinel;

    ModelingContext target;
    {
        TopoDS_Shape raw_box = BRepPrimAPI_MakeBox(2.0, 2.0, 2.0).Shape();
        box_tshape = raw_box.TShape();
        Shape box{raw_box};
        raw_box.Nullify();
        base_refs = box_tshape->GetRefCount() - 1;

        auto tok = std::make_shared<int>(5);
        sentinel = tok;

        ModelingContext original;
        original.add_tag_track(
            box,
            TagTrack(
                "moved_edge",
                [box, tok = std::move(tok)](Shape const& s) {
                    return s.is_type(TopAbs_EDGE) && s.is_descendent_of_subshape_in(box);
                },
                2));

        ModelingContext moved(std::move(original));
        EXPECT_TRUE(original.get_tag_tracks(box).empty());

        Shape cutter = create_box(1.0, 1.0, 1.0);
        Shape result = boolean_subtract(box, cutter, moved);
        EXPECT_FALSE(result.select_subshapes(is_edge && has_tag("moved_edge")).is_empty());

        // Moved-from context remains safe to query and reuse.
        Shape untracked = boolean_subtract(box, cutter, original);
        EXPECT_TRUE(untracked.select_subshapes(has_tag("moved_edge")).is_empty());
        original.add_tag_track(box, TagTrack("reused", is_edge, 1));
        EXPECT_EQ(original.get_tag_tracks(box).size(), 1u);

        target = std::move(moved);
    }

    EXPECT_FALSE(sentinel.expired());
    EXPECT_GT(box_tshape->GetRefCount(), base_refs);

    // Move-assigning an empty context releases previously owned tracks immediately.
    target = ModelingContext{};
    EXPECT_TRUE(sentinel.expired());
    EXPECT_EQ(box_tshape->GetRefCount(), base_refs);
}

TEST(ModelingContext, contexts_are_isolated_and_untracked_operations_do_not_propagate)
{
    using namespace geoml;

    ModelingContext context_a;
    ModelingContext context_b;

    Shape left{BRepPrimAPI_MakeBox(1.0, 1.0, 1.0).Shape()};
    Shape right{BRepPrimAPI_MakeBox(gp_Pnt(2.0, 0.0, 0.0), 1.0, 1.0, 1.0).Shape()};

    context_a.add_tag_track(left, TagTrack("ctx_a_only", is_face, 2));
    context_b.add_tag_track(left, TagTrack("ctx_b_only", is_face, 2));

    Shape result_a = boolean_union(left, right, context_a);
    EXPECT_FALSE(result_a.select_subshapes(has_tag("ctx_a_only")).is_empty());
    EXPECT_TRUE(result_a.select_subshapes(has_tag("ctx_b_only")).is_empty());

    Shape result_b = boolean_union(left, right, context_b);
    EXPECT_TRUE(result_b.select_subshapes(has_tag("ctx_a_only")).is_empty());
    EXPECT_FALSE(result_b.select_subshapes(has_tag("ctx_b_only")).is_empty());

    Shape result_untracked = boolean_union(left, right);
    EXPECT_TRUE(result_untracked.select_subshapes(has_tag("ctx_a_only")).is_empty());
    EXPECT_TRUE(result_untracked.select_subshapes(has_tag("ctx_b_only")).is_empty());
}

TEST(ModelingContext, all_modeling_operations_propagate_tag_tracks)
{
    using namespace geoml;

    // 1. boolean_union
    {
        ModelingContext context;
        Shape box1 = create_box(1.0, 1.0, 1.0);
        Shape box2{BRepPrimAPI_MakeBox(gp_Pnt(0.5, 0.0, 0.0), 1.0, 1.0, 1.0).Shape()};
        context.add_tag_track(box1, TagTrack("union_face", is_face, 1));

        Shape untracked = boolean_union(box1, box2);
        EXPECT_TRUE(untracked.select_subshapes(has_tag("union_face")).is_empty());

        Shape tracked = boolean_union(box1, box2, context);
        EXPECT_FALSE(tracked.select_subshapes(is_face && has_tag("union_face")).is_empty());
    }

    // 2. boolean_subtract
    {
        ModelingContext context;
        Shape box = create_box(2.0, 2.0, 2.0);
        Shape cutter = create_box(1.0, 1.0, 1.0);
        context.add_tag_track(box, TagTrack("cut_face", is_face, 1));

        Shape untracked = boolean_subtract(box, cutter);
        EXPECT_TRUE(untracked.select_subshapes(has_tag("cut_face")).is_empty());

        Shape tracked = boolean_subtract(box, cutter, context);
        EXPECT_FALSE(tracked.select_subshapes(is_face && has_tag("cut_face")).is_empty());
    }

    // 3. make_fillet
    {
        ModelingContext context;
        Shape box = create_box(2.0, 2.0, 2.0);
        Shape edges = box.select_subshapes(is_edge);
        ASSERT_GE(edges.size(), 1u);
        Shape fillet_edge = edges[0];
        Shape tracked_face = box.select_subshapes(is_face)[0];

        context.add_tag_track(box, TagTrack("fillet_face", is_face && is_descendent_of(tracked_face), 1));

        Shape untracked = make_fillet(box, fillet_edge, 0.2);
        EXPECT_TRUE(untracked.select_subshapes(has_tag("fillet_face")).is_empty());

        Shape tracked = make_fillet(box, fillet_edge, 0.2, context);
        EXPECT_FALSE(tracked.select_subshapes(is_face && has_tag("fillet_face")).is_empty());
    }

    // 4. Operation::value() / value(nullptr) / value(context) / value(&context)
    {
        ModelingContext context;
        Shape vertex{BRepBuilderAPI_MakeVertex(gp_Pnt(0.0, 0.0, 0.0)).Shape()};
        context.add_tag_track(vertex, TagTrack("op_tag", is_vertex, 1));

        CopyOperation op({vertex});
        EXPECT_FALSE(op.value().has_tag("op_tag"));
        EXPECT_FALSE(op.value(nullptr).has_tag("op_tag"));
        EXPECT_TRUE(op.value(context).has_tag("op_tag"));
        EXPECT_TRUE(op.value(&context).has_tag("op_tag"));
    }
}

TEST(ModelingContext, step_lifetime_branching_and_non_positive_steps)
{
    using namespace geoml;

    ModelingContext context;
    Shape box = create_box(3.0, 3.0, 3.0);
    Shape cutter1 = create_box(0.5, 0.5, 0.5);
    Shape cutter2{BRepPrimAPI_MakeBox(gp_Pnt(2.5, 0.0, 0.0), 0.5, 0.5, 0.5).Shape()};
    Shape cutter3{BRepPrimAPI_MakeBox(gp_Pnt(0.0, 2.5, 0.0), 0.5, 0.5, 0.5).Shape()};

    context.add_tag_track(box, TagTrack("two_steps", is_face, 2));
    context.add_tag_track(box, TagTrack("zero_steps", is_face, 0));
    context.add_tag_track(box, TagTrack("neg_steps", is_face, -1));

    // Registration does not apply.
    EXPECT_TRUE(box.select_subshapes(has_tag("two_steps")).is_empty());

    // Explicit apply_tag_tracks applies active tracks without decrementing remainingSteps.
    context.apply_tag_tracks(box);
    EXPECT_FALSE(box.select_subshapes(has_tag("two_steps")).is_empty());
    EXPECT_TRUE(box.select_subshapes(has_tag("zero_steps")).is_empty());
    EXPECT_TRUE(box.select_subshapes(has_tag("neg_steps")).is_empty());
    ASSERT_EQ(context.get_tag_tracks(box).size(), 3u);
    EXPECT_EQ(context.get_tag_tracks(box)[0].m_remainingSteps, 2);

    // Step 1: applies "two_steps", drops <= 0 tracks, decrements remainingSteps to 1.
    Shape step1 = boolean_subtract(box, cutter1, context);
    EXPECT_FALSE(step1.select_subshapes(has_tag("two_steps")).is_empty());
    EXPECT_TRUE(step1.select_subshapes(has_tag("zero_steps")).is_empty());
    EXPECT_TRUE(step1.select_subshapes(has_tag("neg_steps")).is_empty());
    ASSERT_EQ(context.get_tag_tracks(step1).size(), 1u);
    EXPECT_EQ(context.get_tag_tracks(step1)[0].m_remainingSteps, 1);

    // Original shape keeps its original remainingSteps for independent branches.
    ASSERT_EQ(context.get_tag_tracks(box).size(), 3u);
    EXPECT_EQ(context.get_tag_tracks(box)[0].m_remainingSteps, 2);

    // Step 2: applies "two_steps" one final time, then expires it.
    Shape step2 = boolean_subtract(step1, cutter2, context);
    EXPECT_FALSE(step2.select_subshapes(has_tag("two_steps")).is_empty());
    EXPECT_TRUE(context.get_tag_tracks(step2).empty());

    // Step 3: track is expired and no longer applies.
    Shape step3 = boolean_subtract(step2, cutter3, context);
    EXPECT_TRUE(step3.select_subshapes(has_tag("two_steps")).is_empty());
}

TEST(ModelingContext, collects_tracks_from_top_level_inputs_only)
{
    using namespace geoml;

    ModelingContext context;
    Shape box = create_box(2.0, 2.0, 2.0);
    Shape cutter = create_box(1.0, 1.0, 1.0);
    Shape sub_edge = box.select_subshapes(is_edge)[0];

    // Register a track on a subshape of box, not on box itself.
    context.add_tag_track(sub_edge, TagTrack("subshape_only", is_edge, 2));

    Shape result = boolean_subtract(box, cutter, context);
    EXPECT_TRUE(result.select_subshapes(has_tag("subshape_only")).is_empty());
    EXPECT_TRUE(context.get_tag_tracks(result).empty());
}

TEST(ModelingContext, shared_subshape_multistep_and_repeated_handles)
{
    using namespace geoml;

    // 1. Multi-step shared edge tracking across adjacent faces.
    Shape box = create_box(2.0, 2.0, 2.0);
    Shape cutter1 = create_box(1.0, 1.0, 1.0);
    Shape cutter2{BRepPrimAPI_MakeBox(gp_Pnt(1.5, 1.5, 1.5), 1.0, 1.0, 1.0).Shape()};

    Shape probe = boolean_subtract(box, cutter1);
    Shape orig_edge;
    for (auto const& candidate : box.select_subshapes(is_edge)) {
        if (probe.select_subshapes(is_edge && is_modified_descendent_of(candidate)).size() == 1u) {
            orig_edge = candidate;
            break;
        }
    }
    ASSERT_FALSE(orig_edge.is_null());

    ModelingContext context;
    context.add_tag_track(box, TagTrack("tracked_shared", is_edge && is_descendent_of(orig_edge), 2));

    Shape step1 = boolean_subtract(box, cutter1, context);
    Shape step1_edge = step1.select_subshapes(is_edge && is_modified_descendent_of(orig_edge)).unique_element();
    Shape step1_faces = step1.select_subshapes(is_face && has_subshape(step1_edge));
    ASSERT_EQ(step1_faces.size(), 2u);
    EXPECT_TRUE(step1_faces[0].select_subshapes(is_edge && is_same(step1_edge)).unique_element().has_tag("tracked_shared"));
    EXPECT_TRUE(step1_faces[1].select_subshapes(is_edge && is_same(step1_edge)).unique_element().has_tag("tracked_shared"));

    Shape step2 = boolean_subtract(step1, cutter2, context);
    Shape step2_edge = step2.select_subshapes(is_edge && is_same(step1_edge)).unique_element();
    Shape step2_faces = step2.select_subshapes(is_face && has_subshape(step2_edge));
    ASSERT_EQ(step2_faces.size(), 2u);
    EXPECT_TRUE(step2_faces[0].select_subshapes(is_edge && is_same(step2_edge)).unique_element().has_tag("tracked_shared"));
    EXPECT_TRUE(step2_faces[1].select_subshapes(is_edge && is_same(step2_edge)).unique_element().has_tag("tracked_shared"));
    EXPECT_TRUE(context.get_tag_tracks(step2).empty());

    // 2. Repeatedly reachable Shape::Data handles in a compound selection are visited once each.
    Shape selection = box.select_subshapes(is_face || is_edge);
    int edge_visits = 0;
    context.add_tag_track(
        selection,
        TagTrack(
            "visited_once",
            [&](Shape const& s) {
                if (s.is_type(TopAbs_EDGE)) {
                    ++edge_visits;
                    return true;
                }
                return false;
            },
            1));
    context.apply_tag_tracks(selection);
    EXPECT_EQ(edge_visits, 24);
    for (auto const& edge : box.select_subshapes(is_edge)) {
        Shape adjacent_faces = box.select_subshapes(is_face && has_subshape(edge));
        ASSERT_EQ(adjacent_faces.size(), 2u);
        EXPECT_TRUE(adjacent_faces[0].select_subshapes(is_edge && is_same(edge)).unique_element().has_tag("visited_once"));
        EXPECT_TRUE(adjacent_faces[1].select_subshapes(is_edge && is_same(edge)).unique_element().has_tag("visited_once"));
    }
}
