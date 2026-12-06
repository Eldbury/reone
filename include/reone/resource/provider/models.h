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

#include "../decodedcache.h"
#include "../types.h"

namespace reone {

namespace graphics {

class IStatistic;
class Model;

} // namespace graphics

namespace resource {

class Textures;

/**
 * A model made of models named by their resrefs: a base with parts hung from
 * its nodes, as graphics::Model::compose makes it.
 */
struct ModelComposition {
    struct Part {
        std::string name;
        std::string model;
        std::string parentNode;
        std::string mount;
        glm::vec3 position {0.0f};
        glm::quat orientation {1.0f, 0.0f, 0.0f, 0.0f};
    };

    std::string base;
    std::vector<Part> parts;
    std::set<std::string> meshlessNodes;

    /** What the composition is made of: the name of the composed model. */
    std::string key() const;
};

/**
 * The prefix of the name of a ring model made, not read (see
 * graphics::Model::ringTransition): "ring" and its number of sides, then its
 * top diameter, bottom diameter and length in ten-thousandths of a unit, then
 * its texture, underscores between: ring12_0365_0390_0034_w_lghtsbr_001.
 */
constexpr char kRingModelPrefix[] = "ring";

class IModels {
public:
    virtual ~IModels() {
    }

    virtual std::shared_ptr<graphics::Model> get(const std::string &resRef) = 0;
    /**
     * The model of \p composition; none while a model it is made of is
     * missing, each missing one reported, until that model can be found.
     */
    virtual std::shared_ptr<graphics::Model> compose(const ModelComposition &composition) = 0;
};

class Models : public IModels, boost::noncopyable {
public:
    Models(Textures &textures,
           IResources &resources,
           graphics::IStatistic &statistic) :
        _textures(textures),
        _resources(resources),
        _statistic(statistic) {
    }

    void clear();

    std::shared_ptr<graphics::Model> get(const std::string &resRef) override;
    std::shared_ptr<graphics::Model> compose(const ModelComposition &composition) override;

private:
    using ModelCache = DecodedCache<std::string, graphics::Model>;

    Textures &_textures;
    IResources &_resources;
    graphics::IStatistic &_statistic;

    ModelCache _cache;
    /** Composed models by key, each as current as the models it is made of. */
    ModelCache _compositions;

    const ModelCache::Entry &entry(const std::string &resRef);
    std::shared_ptr<graphics::Model> doGet(const std::string &resRef, ResourceReads &reads);
    std::shared_ptr<graphics::Model> doCompose(const ModelComposition &composition, const std::string &key, ResourceReads &reads);
};

} // namespace resource

} // namespace reone
