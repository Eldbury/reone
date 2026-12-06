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

#pragma once

#include "aabb.h"

namespace reone {

namespace graphics {

class Animation;
class Model;
class ModelNode;

/**
 * A model hung from a node of a composed model (see Model::compose). Its node
 * \p mount, or its root when no mount is named, takes the place given by
 * \p position and \p orientation in the frame of the node it hangs from.
 */
struct ModelPart {
    /** The part's name, unique among the parts: its nodes are named after it. */
    std::string name;
    std::shared_ptr<Model> model;
    /** The node it hangs from: one of the base's, or an earlier part's by its composed name. */
    std::string parentNode;
    std::string mount;
    glm::vec3 position {0.0f};
    glm::quat orientation {1.0f, 0.0f, 0.0f, 0.0f};
};

class Model : boost::noncopyable {
public:
    Model(
        std::string name,
        int classification,
        std::shared_ptr<ModelNode> rootNode,
        std::vector<std::shared_ptr<Animation>> animations,
        std::string superModelName,
        float animationScale);

    /**
     * A new model of \p base with \p parts hung from its nodes, in order, and
     * the meshes of \p meshlessNodes left out, those nodes keeping their place.
     *
     * The base's nodes keep their names and numbers, so its animations play on
     * the composition as they play on the base and move none of the parts. A
     * part's nodes are numbered after the base's, and each is named after its
     * part: the part's name, an underscore and the node's own name. Meshes,
     * lights and emitters are shared with the source models, which are left as
     * they are. The composition takes the base's classification, supermodel and
     * animation scale.
     *
     * Nodes are found by name, so a composition whose node names would repeat
     * is refused, as is a part hung from or mounted by a node that does not
     * exist. A part whose meshes are skinned is not hung: its bones are
     * numbered in its own model.
     */
    static std::shared_ptr<Model> compose(
        std::string name,
        const Model &base,
        const std::vector<ModelPart> &parts,
        const std::set<std::string> &meshlessNodes);

    /**
     * A new model of one closed ring about +Z, \p sides flat sides round,
     * from a regular polygon \p bottomDiameter across its corners at the
     * origin to one \p topDiameter across at \p length up, each with a
     * corner on +X, so that its corners meet those of any ring made or
     * modelled alike. Its ends are closed; with a \p boreDiameter (across
     * the corners of a bore of as many sides, corner on +X) it is a tube
     * instead, open from end to end, its ends annular. It has a "bottom"
     * node at the origin and a "top" node at its upper end, and is drawn
     * with texture \p texture. None when it has fewer than three sides or no
     * size, or a bore as wide as either end.
     */
    static std::shared_ptr<Model> ringTransition(
        std::string name,
        int sides,
        float topDiameter,
        float bottomDiameter,
        float length,
        std::string texture,
        float boreDiameter = 0.0f);

    void init();

    bool isAffectedByFog() const { return _affectedByFog; }

    const std::string &name() const { return _name; }
    int classification() const { return _classification; }
    /** The model header's subclassification flags. */
    int subclassification() const { return _subclassification; }
    std::shared_ptr<ModelNode> rootNode() const { return _rootNode; }
    std::shared_ptr<Model> superModel() const { return _superModel; }
    const std::string &superModelName() const { return _superModelName; }
    float animationScale() const { return _animationScale; }
    const AABB &aabb() const { return _aabb; }
    /** The box of the meshes except saber blades, by which an object is placed in a room. */
    const AABB &meshBox() const { return _meshBox; }

    void setAffectedByFog(bool affected) { _affectedByFog = affected; }
    void setSubclassification(int subclassification) { _subclassification = subclassification; }

    void setSuperModel(std::shared_ptr<Model> superModel) {
        _superModel = std::move(superModel);
    }

    // Nodes

    std::shared_ptr<ModelNode> getNodeByNumber(uint16_t number) const;
    std::shared_ptr<ModelNode> getNodeByName(const std::string &name) const;
    std::shared_ptr<ModelNode> getNodeByNameRecursive(const std::string &name) const;
    /** The model's AABB mesh node, found once when the model is made; none without one. */
    std::shared_ptr<ModelNode> getAABBNode() const { return _aabbNode; }

    // END Nodes

    // Animations

    std::vector<std::string> getAnimationNames() const;
    std::shared_ptr<Animation> getAnimation(const std::string &name) const;

    /**
     * The scale of the positions of \p animation, played by this model: the
     * product of the animation scales of each model of the supermodel chain
     * that comes before the model that owns it. An animation of this model
     * plays unscaled. \p animation must belong to a model of the chain.
     */
    float animationScaleFor(const Animation &animation) const;

    const std::unordered_map<std::string, std::shared_ptr<Animation>> &animations() const {
        return _animations;
    }

    // END Animations

private:
    std::string _name;
    int _classification;
    int _subclassification {0};
    std::shared_ptr<ModelNode> _rootNode;
    std::unordered_map<std::string, std::shared_ptr<Animation>> _animations;
    std::string _superModelName;
    float _animationScale;

    AABB _aabb;
    AABB _meshBox;
    bool _affectedByFog;
    std::shared_ptr<Model> _superModel;

    std::unordered_map<uint16_t, std::shared_ptr<ModelNode>> _nodeByNumber;
    std::unordered_map<std::string, std::shared_ptr<ModelNode>> _nodeByName;
    std::shared_ptr<ModelNode> _aabbNode;

    void fillLookups(const std::shared_ptr<ModelNode> &node);
    void computeAABB();
};

} // namespace graphics

} // namespace reone
