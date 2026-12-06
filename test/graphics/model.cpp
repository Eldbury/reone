/*
 * Copyright (c) 2026 The reone project contributors
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include <gtest/gtest.h>

#include <cmath>
#include <map>

#include <glm/glm.hpp>

#include "reone/graphics/animation.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/system/exception/validation.h"

using namespace reone;
using namespace reone::graphics;

namespace {

const glm::quat kIdentity {1.0f, 0.0f, 0.0f, 0.0f};

std::shared_ptr<ModelNode> addNode(ModelNode &parent, uint16_t number, const std::string &name, glm::vec3 position, glm::quat orientation = kIdentity) {
    auto node = std::make_shared<ModelNode>(number, name, position, orientation, false, &parent);
    parent.addChild(node);
    return node;
}

// A base like a weapon: root, a holder node and a mesh beneath it, with one
// animation of its own.
std::shared_ptr<Model> makeBase() {
    auto root = std::make_shared<ModelNode>(0, "base", glm::vec3(0.0f), kIdentity, false, nullptr);
    auto holder = addNode(*root, 1, "holder", glm::vec3(0.0f, 0.0f, 1.0f), glm::angleAxis(glm::half_pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f)));
    auto mesh = addNode(*holder, 2, "holder_mesh", glm::vec3(0.0f));
    mesh->setMesh(std::make_shared<ModelNode::TriangleMesh>());
    auto animRoot = std::make_shared<ModelNode>(0, "base", glm::vec3(0.0f), kIdentity, true, nullptr);
    auto anim = std::make_shared<Animation>("wave", 1.0f, 0.0f, "base", animRoot, std::vector<Animation::Event>());
    auto model = std::make_shared<Model>("base", 0x10, root, std::vector<std::shared_ptr<Animation>> {anim}, "", 1.0f);
    model->init();
    return model;
}

// A part like a hilt section: geometry with a connector at each end.
std::shared_ptr<Model> makePart(const std::string &name, float length) {
    auto root = std::make_shared<ModelNode>(0, name, glm::vec3(0.0f), kIdentity, false, nullptr);
    addNode(*root, 1, "bottom", glm::vec3(0.0f));
    addNode(*root, 2, "top", glm::vec3(0.0f, 0.0f, length));
    auto geometry = addNode(*root, 3, "geometry", glm::vec3(0.0f));
    geometry->setMesh(std::make_shared<ModelNode::TriangleMesh>());
    auto model = std::make_shared<Model>(name, 0, root, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    model->init();
    return model;
}

void expectNear(const glm::vec3 &expected, const glm::vec3 &actual) {
    EXPECT_NEAR(expected.x, actual.x, 1e-5f);
    EXPECT_NEAR(expected.y, actual.y, 1e-5f);
    EXPECT_NEAR(expected.z, actual.z, 1e-5f);
}

} // namespace

TEST(ModelComposition, should_keep_the_bases_nodes_and_animations_and_number_the_parts_after_them) {
    // given
    auto base = makeBase();
    auto part = makePart("section", 0.1f);

    // when
    auto composed = Model::compose("composed", *base, {{"a", part, "holder", "top"}}, {});

    // then
    EXPECT_EQ(0x10, composed->classification());
    EXPECT_EQ(base->getAnimation("wave"), composed->getAnimation("wave"));
    EXPECT_EQ(1, composed->getNodeByName("holder")->number());
    EXPECT_EQ(2, composed->getNodeByName("holder_mesh")->number());
    EXPECT_EQ(3, composed->getNodeByName("a_section")->number());
    EXPECT_GT(composed->getNodeByName("a_top")->number(), 3);
    EXPECT_TRUE(composed->getNodeByName("a_geometry"));
}

TEST(ModelComposition, should_put_a_parts_mount_where_it_hangs) {
    // given
    auto base = makeBase();
    auto part = makePart("section", 0.1f);
    const glm::vec3 offset(0.0f, 0.0f, 0.18f);

    // when
    auto composed = Model::compose("composed", *base, {{"a", part, "holder", "top", offset}}, {});

    // then
    const glm::mat4 holder = composed->getNodeByName("holder")->absoluteTransform();
    const glm::vec3 expected(holder * glm::vec4(offset, 1.0f));
    expectNear(expected, glm::vec3(composed->getNodeByName("a_top")->absoluteTransform()[3]));
    // The part runs from its mount back along the holder's axis.
    const glm::vec3 below(holder * glm::vec4(offset - glm::vec3(0.0f, 0.0f, 0.1f), 1.0f));
    expectNear(below, glm::vec3(composed->getNodeByName("a_bottom")->absoluteTransform()[3]));
}

TEST(ModelComposition, should_hang_a_part_from_an_earlier_part) {
    // given
    auto base = makeBase();
    auto upper = makePart("upper", 0.1f);
    auto lower = makePart("lower", 0.2f);

    // when
    auto composed = Model::compose("composed", *base, {{"a", upper, "holder", "top"}, {"b", lower, "a_bottom", "top"}}, {});

    // then
    expectNear(glm::vec3(composed->getNodeByName("a_bottom")->absoluteTransform()[3]),
               glm::vec3(composed->getNodeByName("b_top")->absoluteTransform()[3]));
    const glm::vec3 holder(composed->getNodeByName("holder")->absoluteTransform()[3]);
    // The holder's +Z runs along the base's -Y.
    expectNear(holder + glm::vec3(0.0f, 0.3f, 0.0f), glm::vec3(composed->getNodeByName("b_bottom")->absoluteTransform()[3]));
}

TEST(ModelComposition, should_share_meshes_and_leave_the_source_models_as_they_are) {
    // given
    auto base = makeBase();
    auto part = makePart("section", 0.1f);
    const glm::mat4 partTop = part->getNodeByName("top")->absoluteTransform();

    // when
    auto composed = Model::compose("composed", *base, {{"a", part, "holder", "top"}}, {});

    // then
    EXPECT_EQ(part->getNodeByName("geometry")->mesh(), composed->getNodeByName("a_geometry")->mesh());
    EXPECT_EQ(base->getNodeByName("holder_mesh")->mesh(), composed->getNodeByName("holder_mesh")->mesh());
    EXPECT_EQ(1u, base->getNodeByName("holder")->children().size());
    EXPECT_EQ(3u, part->rootNode()->children().size());
    EXPECT_EQ(partTop, part->getNodeByName("top")->absoluteTransform());
    EXPECT_FALSE(base->getNodeByName("a_section"));
}

TEST(ModelComposition, should_leave_out_the_meshes_of_meshless_nodes_in_their_place) {
    // given
    auto base = makeBase();

    // when
    auto composed = Model::compose("composed", *base, {}, {"holder_mesh"});

    // then
    auto node = composed->getNodeByName("holder_mesh");
    ASSERT_TRUE(node);
    EXPECT_FALSE(node->isMesh());
    EXPECT_EQ(base->getNodeByName("holder_mesh")->absoluteTransform(), node->absoluteTransform());
    EXPECT_TRUE(base->getNodeByName("holder_mesh")->isMesh());
}

TEST(ModelComposition, should_refuse_parts_it_cannot_hang) {
    // given
    auto base = makeBase();
    auto part = makePart("section", 0.1f);
    auto skinned = makePart("skinned", 0.1f);
    auto skin = std::make_shared<ModelNode::TriangleMesh>();
    skin->skin = std::make_shared<ModelNode::Skin>();
    skinned->getNodeByName("geometry")->setMesh(skin);

    // when, then
    EXPECT_THROW(Model::compose("composed", *base, {{"a", part, "missing", "top"}}, {}), ValidationException);
    EXPECT_THROW(Model::compose("composed", *base, {{"a", part, "holder", "missing"}}, {}), ValidationException);
    EXPECT_THROW(Model::compose("composed", *base, {{"a", part, "holder", "top"}, {"a", part, "holder", "top"}}, {}), ValidationException);
    EXPECT_THROW(Model::compose("composed", *base, {{"a", skinned, "holder", "top"}}, {}), ValidationException);
}

TEST(Model, a_ring_between_two_diameters_has_its_corners_on_both_and_faces_outwards) {
    // given: a ring of twelve sides from 0.0469 across at the bottom to 0.0417 across, 0.0034 up
    auto ring = Model::ringTransition("ring", 12, 0.0417f, 0.0469f, 0.0034f, "tex");
    ASSERT_TRUE(ring);
    auto node = ring->getNodeByName("ring_g");
    ASSERT_TRUE(node && node->isMesh());
    const auto &mesh = *node->mesh()->mesh;

    // then: it has its connectors, and its texture
    EXPECT_FLOAT_EQ(0.0f, ring->getNodeByName("bottom")->absoluteTransform()[3].z);
    EXPECT_FLOAT_EQ(0.0034f, ring->getNodeByName("top")->absoluteTransform()[3].z);
    EXPECT_EQ("tex", node->mesh()->diffuseMap);
    // and every corner of its sides is on one of the two rings, thirty degrees apart, one on +X
    int onX = 0;
    for (const auto &vertex : mesh.vertices()) {
        const float radius = glm::length(glm::vec2(vertex.position));
        if (radius < 1e-6f) {
            continue; // the middle of an end
        }
        const bool top = vertex.position.z > 0.0017f;
        EXPECT_NEAR(top ? 0.02085f : 0.02345f, radius, 1e-6f);
        const float degrees = glm::degrees(std::atan2(vertex.position.y, vertex.position.x));
        EXPECT_NEAR(0.0f, std::remainder(degrees, 30.0f), 1e-3f);
        onX += std::abs(degrees) < 1e-3f ? 1 : 0;
    }
    EXPECT_GT(onX, 0);
    // and every face is wound anticlockwise seen from outside, its normals with it: sides away from
    // the axis, shaded round (each corner's normal within half a side of its face's), ends along it;
    // each vertex has a tangent frame, its normal out of its tangent and bitangent
    std::map<std::pair<int, int>, glm::vec3> cornerNormals;
    for (const auto &face : mesh.faces()) {
        const auto &a = mesh.vertices()[face.vertices[0]];
        const auto &b = mesh.vertices()[face.vertices[1]];
        const auto &c = mesh.vertices()[face.vertices[2]];
        const glm::vec3 wound = glm::normalize(glm::cross(b.position - a.position, c.position - a.position));
        EXPECT_GT(glm::dot(wound, *a.normal), std::cos(glm::radians(15.5f)));
        for (const auto *vertex : {&a, &b, &c}) {
            ASSERT_TRUE(vertex->tangent && vertex->bitangent && vertex->tanSpaceNormal);
            // in the face (an end's texture is laid as seen from above, so the bottom's frame is mirrored)
            EXPECT_NEAR(0.0f, glm::dot(*vertex->tangent, *vertex->normal), 1e-5f);
            EXPECT_NEAR(0.0f, glm::dot(*vertex->bitangent, *vertex->normal), 1e-5f);
            if (std::abs(vertex->normal->z) < 0.9f) {
                EXPECT_GT(glm::dot(glm::normalize(glm::cross(*vertex->tangent, *vertex->bitangent)), *vertex->normal), 0.999f);
                const auto key = std::make_pair(static_cast<int>(std::lround(glm::degrees(std::atan2(vertex->position.y, vertex->position.x)))),
                                                static_cast<int>(vertex->position.z > 0.0017f));
                if (const auto found = cornerNormals.find(key); found != cornerNormals.end()) {
                    EXPECT_GT(glm::dot(found->second, *vertex->normal), 0.9999f);
                } else {
                    cornerNormals.emplace(key, *vertex->normal);
                }
            }
        }
        const glm::vec3 middle = (a.position + b.position + c.position) / 3.0f;
        const bool end = std::abs(a.normal->z) > 0.999f;
        if (end) {
            EXPECT_GT(a.normal->z * (middle.z - 0.0017f), 0.0f);
        } else {
            EXPECT_GT(glm::dot(glm::vec2(*a.normal), glm::vec2(middle)), 0.0f);
        }
    }
    // and nothing is made of nothing
    EXPECT_FALSE(Model::ringTransition("none", 2, 0.04f, 0.04f, 0.01f, "tex"));
    EXPECT_FALSE(Model::ringTransition("none", 12, 0.0f, 0.04f, 0.01f, "tex"));
}

TEST(Model, a_tube_is_open_from_end_to_end_its_bore_facing_the_axis) {
    // V8B: a ring with a bore 0.032 across its corners
    auto tube = Model::ringTransition("tube", 12, 0.0365f, 0.0390f, 0.0034f, "tex", 0.032f);
    ASSERT_TRUE(tube);
    const auto &mesh = *tube->getNodeByName("tube_g")->mesh()->mesh;
    int inward = 0;
    for (const auto &vertex : mesh.vertices()) {
        const float radius = glm::length(glm::vec2(vertex.position));
        // nothing nearer the axis than the bore: the passage is clear
        EXPECT_GT(radius, 0.016f - 1e-6f);
        if (std::abs(vertex.normal->z) < 0.5f && glm::dot(glm::vec2(*vertex.normal), glm::vec2(vertex.position)) < 0.0f) {
            ++inward;
            EXPECT_NEAR(0.016f, radius, 1e-6f);
        }
    }
    EXPECT_EQ(12 * 4, inward);
    // a bore as wide as an end is no tube
    EXPECT_FALSE(Model::ringTransition("none", 12, 0.0365f, 0.0390f, 0.0034f, "tex", 0.0365f));
}
