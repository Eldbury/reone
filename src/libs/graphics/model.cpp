/*
 * Copyright (c) 2020-2023 The reone project contributors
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

#include "reone/graphics/model.h"

#include <cmath>

#include <glm/gtc/constants.hpp>

#include "reone/graphics/animation.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/modelnode.h"
#include "reone/graphics/types.h"
#include "reone/system/exception/validation.h"
#include "reone/system/logutil.h"

namespace reone {

namespace graphics {

namespace {

// Builds the node tree of a composition, parents before children, so that each
// node's absolute transform is its new parent's.
class Composition {
public:
    std::shared_ptr<ModelNode> copyBase(const ModelNode &node, ModelNode *parent, const std::set<std::string> &meshlessNodes) {
        auto copy = newNode(node, node.number(), node.name(), node.restPosition(), node.restOrientation(), parent);
        if (meshlessNodes.count(node.name()) == 0) {
            copy->setMesh(node.mesh());
        }
        _nextNumber = std::max<int>(_nextNumber, node.number() + 1);
        for (auto &child : node.children()) {
            copy->addChild(copyBase(*child, copy.get(), meshlessNodes));
        }
        return copy;
    }

    void hang(const ModelPart &part) {
        auto parent = _nodes.find(part.parentNode);
        if (parent == _nodes.end()) {
            throw ValidationException("Model part " + part.name + " hangs from missing node " + part.parentNode);
        }
        const ModelNode &root = *part.model->rootNode();
        glm::mat4 mount(1.0f);
        if (!part.mount.empty()) {
            auto mountNode = part.model->getNodeByName(part.mount);
            if (!mountNode) {
                throw ValidationException("Model part " + part.name + " has no mount node " + part.mount);
            }
            mount = mountNode->absoluteTransform();
        }
        // The part's root takes the place that puts its mount where the part
        // goes: placement * inverse(mount) * root's own transform.
        const glm::mat4 placement = glm::translate(part.position) * glm::mat4_cast(part.orientation);
        // Node transforms are rotations and translations only.
        const glm::mat4 rootTransform = placement * glm::inverse(mount) * root.localTransform();
        const glm::vec3 position(rootTransform[3]);
        const glm::quat orientation(glm::quat_cast(glm::mat3(rootTransform)));
        parent->second->addChild(copyPart(part.name, root, position, orientation, parent->second));
    }

    std::shared_ptr<ModelNode> root() const { return _root; }
    void setRoot(std::shared_ptr<ModelNode> root) { _root = std::move(root); }

private:
    std::shared_ptr<ModelNode> _root;
    std::unordered_map<std::string, ModelNode *> _nodes;
    int _nextNumber {0};

    std::shared_ptr<ModelNode> copyPart(const std::string &partName,
                                        const ModelNode &node,
                                        const glm::vec3 &position,
                                        const glm::quat &orientation,
                                        ModelNode *parent) {
        if (node.isSkinMesh()) {
            throw ValidationException("Model part " + partName + " has a skinned mesh, " + node.name());
        }
        auto copy = newNode(node, static_cast<uint16_t>(_nextNumber++), partName + "_" + node.name(), position, orientation, parent);
        copy->setMesh(node.mesh());
        for (auto &child : node.children()) {
            copy->addChild(copyPart(partName, *child, child->restPosition(), child->restOrientation(), copy.get()));
        }
        return copy;
    }

    std::shared_ptr<ModelNode> newNode(const ModelNode &node,
                                       uint16_t number,
                                       std::string name,
                                       const glm::vec3 &position,
                                       const glm::quat &orientation,
                                       ModelNode *parent) {
        if (_nodes.count(name) > 0) {
            throw ValidationException("Composed model has two nodes named " + name);
        }
        auto copy = std::make_shared<ModelNode>(number, name, position, orientation, node.isAnimated(), parent);
        copy->setFlags(node.flags());
        copy->setLight(node.light());
        copy->setEmitter(node.emitter());
        copy->setReference(node.reference());
        copy->floatTracks() = node.floatTracks();
        copy->vectorTracks() = node.vectorTracks();
        copy->quaternionTracks() = node.quaternionTracks();
        _nodes[std::move(name)] = copy.get();
        return copy;
    }
};

} // namespace

std::shared_ptr<Model> Model::compose(
    std::string name,
    const Model &base,
    const std::vector<ModelPart> &parts,
    const std::set<std::string> &meshlessNodes) {

    Composition composition;
    composition.setRoot(composition.copyBase(*base.rootNode(), nullptr, meshlessNodes));
    for (auto &part : parts) {
        composition.hang(part);
    }
    std::vector<std::shared_ptr<Animation>> animations;
    animations.reserve(base._animations.size());
    for (auto &anim : base._animations) {
        animations.push_back(anim.second);
    }
    auto model = std::make_shared<Model>(
        std::move(name),
        base._classification,
        composition.root(),
        std::move(animations),
        base._superModelName,
        base._animationScale);
    model->setSuperModel(base._superModel);
    model->setAffectedByFog(base._affectedByFog);
    model->setSubclassification(base._subclassification);
    return model;
}

Model::Model(
    std::string name,
    int classification,
    std::shared_ptr<ModelNode> rootNode,
    std::vector<std::shared_ptr<Animation>> animations,
    std::string superModelName,
    float animationScale) :
    _name(std::move(name)),
    _classification(classification),
    _rootNode(rootNode),
    _superModelName(std::move(superModelName)),
    _animationScale(animationScale) {

    if (_rootNode) {
        fillLookups(_rootNode);
    }
    computeAABB();
    for (auto &node : _nodeByNumber) {
        if (node.second->isAABBMesh()) {
            _aabbNode = node.second;
            break;
        }
    }

    for (auto &anim : animations) {
        _animations[anim->name()] = anim;
    }
}

void Model::fillLookups(const std::shared_ptr<ModelNode> &node) {
    _nodeByNumber[node->number()] = node;
    _nodeByName[node->name()] = node;

    for (auto &child : node->children()) {
        fillLookups(child);
    }
}

void Model::computeAABB() {
    _aabb.reset();
    _meshBox.reset();

    for (auto &node : _nodeByNumber) {
        auto mesh = node.second->mesh();
        if (mesh && mesh->mesh) {
            const AABB box {mesh->mesh->aabb() * node.second->absoluteTransform()};
            _aabb.expand(box);
            if (!mesh->saber) {
                _meshBox.expand(box);
            }
        }
    }
}

void Model::init() {
    _rootNode->init();
}

std::shared_ptr<ModelNode> Model::getNodeByNumber(uint16_t number) const {
    auto it = _nodeByNumber.find(number);
    return it != _nodeByNumber.end() ? it->second : nullptr;
}

std::shared_ptr<ModelNode> Model::getNodeByName(const std::string &name) const {
    auto it = _nodeByName.find(name);
    return it != _nodeByName.end() ? it->second : nullptr;
}

std::shared_ptr<ModelNode> Model::getNodeByNameRecursive(const std::string &name) const {
    auto it = _nodeByName.find(name);
    if (it != _nodeByName.end()) {
        return it->second;
    }
    if (_superModel) {
        return _superModel->getNodeByNameRecursive(name);
    } else {
        return nullptr;
    }
}

std::vector<std::string> Model::getAnimationNames() const {
    std::vector<std::string> result;

    if (_superModel) {
        std::vector<std::string> superAnims(_superModel->getAnimationNames());
        for (auto &anim : superAnims) {
            result.push_back(anim);
        }
    }
    for (auto &anim : _animations) {
        result.push_back(anim.first);
    }

    return result;
}

// Animation names are read in lower case and looked up without regard to case.
std::shared_ptr<Animation> Model::getAnimation(const std::string &name) const {
    auto maybeAnim = _animations.find(boost::to_lower_copy(name));
    if (maybeAnim != _animations.end())
        return maybeAnim->second;

    std::shared_ptr<Animation> anim;
    if (_superModel) {
        anim = _superModel->getAnimation(name);
    }

    return anim;
}

float Model::animationScaleFor(const Animation &animation) const {
    float scale = 1.0f;
    const Model *model = this;
    for (;;) {
        auto owned = model->_animations.find(animation.name());
        if (owned != model->_animations.end() && owned->second.get() == &animation) {
            return scale;
        }
        scale *= model->_animationScale;
        model = model->_superModel.get();
    }
}

std::shared_ptr<Model> Model::ringTransition(
    std::string name,
    int sides,
    float topDiameter,
    float bottomDiameter,
    float length,
    std::string texture,
    float boreDiameter) {

    if (sides < 3 || topDiameter <= 0.0f || bottomDiameter <= 0.0f || length <= 0.0f || boreDiameter < 0.0f ||
        boreDiameter >= std::min(topDiameter, bottomDiameter)) {
        return nullptr;
    }
    const float bottomRadius = bottomDiameter * 0.5f;
    const float topRadius = topDiameter * 0.5f;
    const float boreRadius = boreDiameter * 0.5f;
    auto corner = [sides](float radius, int index, float height) {
        const float angle = glm::two_pi<float>() * static_cast<float>(index % sides) / static_cast<float>(sides);
        return glm::vec3(radius * std::cos(angle), radius * std::sin(angle), height);
    };
    std::vector<Mesh::Vertex> vertices;
    std::vector<Mesh::Face> faces;
    // Each vertex with its tangent frame: tangent along u, bitangent along v, normal out.
    auto add = [&vertices](glm::vec3 position, glm::vec3 normal, glm::vec2 uv, glm::vec3 tangent, glm::vec3 bitangent) {
        Mesh::Vertex vertex;
        vertex.position = position;
        vertex.normal = normal;
        vertex.uv1 = uv;
        vertex.tangent = tangent;
        vertex.bitangent = bitangent;
        vertex.tanSpaceNormal = normal;
        vertices.push_back(std::move(vertex));
        return static_cast<uint16_t>(vertices.size() - 1);
    };
    // The sides are shaded round, as the parts they join are: each corner's normal points
    // straight out from the axis there (leaning with the slope of a cone), so that light and
    // reflection run on across the sides; u goes round, v from the bottom to the top.
    const glm::vec3 slope(0.0f, 0.0f, length);
    // Its texture is laid at the parts' own texel density whatever the ring's size, so that
    // nothing on it is stretched: a whole number of repeats round it, and along it as much of
    // the picture as its length covers, the picture's middle row on the ring's middle.
    constexpr float kTexelsPerMetre = 2000.0f;
    constexpr float kTextureWidth = 256.0f;
    constexpr float kTextureHeight = 128.0f;
    const float round = glm::pi<float>() * (topRadius + bottomRadius);
    const float repeats = std::max(1.0f, std::round(round * kTexelsPerMetre / kTextureWidth));
    const float half = 0.5f * length * kTexelsPerMetre / kTextureHeight;
    for (int side = 0; side < sides; ++side) {
        const float u0 = repeats * static_cast<float>(side) / static_cast<float>(sides);
        const float u1 = repeats * static_cast<float>(side + 1) / static_cast<float>(sides);
        auto at = [&](int index, bool top, float u) {
            const float angle = glm::two_pi<float>() * static_cast<float>(index % sides) / static_cast<float>(sides);
            const glm::vec3 out(std::cos(angle), std::sin(angle), 0.0f);
            const glm::vec3 around(-std::sin(angle), std::cos(angle), 0.0f);
            const glm::vec3 up = glm::normalize(out * (topRadius - bottomRadius) + slope);
            const glm::vec3 normal = glm::normalize(glm::cross(around, up));
            return add(corner(top ? topRadius : bottomRadius, index, top ? length : 0.0f), normal, glm::vec2(u, top ? 0.5f + half : 0.5f - half), around, up);
        };
        const auto i0 = at(side, false, u0);
        const auto i1 = at(side + 1, false, u1);
        const auto i2 = at(side + 1, true, u1);
        const auto i3 = at(side, true, u0);
        faces.push_back(Mesh::Face({i0, i1, i2}));
        faces.push_back(Mesh::Face({i0, i2, i3}));
    }
    // A tube's bore: its sides face in towards the axis, straight (the bore is one width).
    if (boreRadius > 0.0f) {
        for (int side = 0; side < sides; ++side) {
            const float u0 = repeats * static_cast<float>(side) / static_cast<float>(sides);
            const float u1 = repeats * static_cast<float>(side + 1) / static_cast<float>(sides);
            auto at = [&](int index, bool top, float u) {
                const float angle = glm::two_pi<float>() * static_cast<float>(index % sides) / static_cast<float>(sides);
                const glm::vec3 in(-std::cos(angle), -std::sin(angle), 0.0f);
                const glm::vec3 around(std::sin(angle), -std::cos(angle), 0.0f);
                const glm::vec3 up(0.0f, 0.0f, 1.0f);
                return add(corner(boreRadius, index, top ? length : 0.0f), in, glm::vec2(u, top ? 0.5f + half : 0.5f - half), around, up);
            };
            const auto i0 = at(side, false, u0);
            const auto i1 = at(side + 1, false, u1);
            const auto i2 = at(side + 1, true, u1);
            const auto i3 = at(side, true, u0);
            faces.push_back(Mesh::Face({i0, i2, i1}));
            faces.push_back(Mesh::Face({i0, i3, i2}));
        }
    }
    // The ends are closed, each facing out along the axis; a tube's are rings round its bore.
    for (const bool top : {false, true}) {
        const float height = top ? length : 0.0f;
        const float radius = top ? topRadius : bottomRadius;
        const glm::vec3 normal(0.0f, 0.0f, top ? 1.0f : -1.0f);
        const glm::vec3 alongU(1.0f, 0.0f, 0.0f);
        const glm::vec3 alongV(0.0f, 1.0f, 0.0f);
        std::vector<uint16_t> rim;
        for (int side = 0; side < sides; ++side) {
            const glm::vec3 position = corner(radius, side, height);
            rim.push_back(add(position, normal, glm::vec2(0.5f + 0.5f * position.x / radius, 0.5f + 0.5f * position.y / radius), alongU, alongV));
        }
        if (boreRadius > 0.0f) {
            std::vector<uint16_t> inner;
            for (int side = 0; side < sides; ++side) {
                const glm::vec3 position = corner(boreRadius, side, height);
                inner.push_back(add(position, normal, glm::vec2(0.5f + 0.5f * position.x / radius, 0.5f + 0.5f * position.y / radius), alongU, alongV));
            }
            for (int side = 0; side < sides; ++side) {
                const auto a = rim[side];
                const auto b = rim[(side + 1) % sides];
                const auto c = inner[(side + 1) % sides];
                const auto d = inner[side];
                if (top) {
                    faces.push_back(Mesh::Face({d, a, b}));
                    faces.push_back(Mesh::Face({d, b, c}));
                } else {
                    faces.push_back(Mesh::Face({d, b, a}));
                    faces.push_back(Mesh::Face({d, c, b}));
                }
            }
            continue;
        }
        const auto centre = add(glm::vec3(0.0f, 0.0f, height), normal, glm::vec2(0.5f, 0.5f), alongU, alongV);
        for (int side = 0; side < sides; ++side) {
            const auto a = rim[side];
            const auto b = rim[(side + 1) % sides];
            faces.push_back(top ? Mesh::Face({centre, a, b}) : Mesh::Face({centre, b, a}));
        }
    }
    Mesh::VertexLayout layout;
    layout.stride = 17 * sizeof(float);
    layout.offPosition = 0;
    layout.offNormals = 3 * sizeof(float);
    layout.offUV1 = 6 * sizeof(float);
    layout.offTanSpace = 8 * sizeof(float);

    auto root = std::make_shared<ModelNode>(0, name, glm::vec3(0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, nullptr);
    root->setFlags(MdlNodeFlags::dummy);
    auto node = [&root](uint16_t number, std::string nodeName, glm::vec3 position, int flags) {
        auto child = std::make_shared<ModelNode>(number, std::move(nodeName), position, glm::quat(1.0f, 0.0f, 0.0f, 0.0f), false, root.get());
        child->setFlags(static_cast<uint16_t>(flags));
        root->addChild(child);
        return child;
    };
    node(1, "bottom", glm::vec3(0.0f), MdlNodeFlags::dummy);
    node(2, "top", glm::vec3(0.0f, 0.0f, length), MdlNodeFlags::dummy);
    auto ring = std::make_shared<ModelNode::TriangleMesh>();
    ring->mesh = std::make_shared<Mesh>(std::move(vertices), std::move(layout), std::move(faces));
    ring->render = true;
    // lit as the parts it joins are: their models carry these (a mesh's own defaults are 1 and 1,
    // and a ring made with them stood out lighter than every part beside it)
    ring->diffuse = glm::vec3(0.8f);
    ring->ambient = glm::vec3(0.2f);
    ring->shadow = true;
    ring->diffuseMap = std::move(texture);
    node(3, name + "_g", glm::vec3(0.0f), MdlNodeFlags::dummy | MdlNodeFlags::mesh)->setMesh(std::move(ring));
    return std::make_shared<Model>(std::move(name), 0, std::move(root), std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
}

} // namespace graphics

} // namespace reone
