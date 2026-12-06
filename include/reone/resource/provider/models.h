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
#include "../preparedassets.h"
#include "../types.h"

namespace reone {

namespace graphics {

class IStatistic;
class Model;

} // namespace graphics

class IJobService;

namespace resource {

class Textures;

class IModels {
public:
    virtual ~IModels() {
    }

    virtual std::shared_ptr<graphics::Model> get(const std::string &resRef) = 0;

    /**
     * Says these models are about to be asked for, so they can be read and
     * decoded ahead. Changes nothing get() returns.
     */
    virtual void prefetch(const std::vector<std::string> &resRefs) {
    }

    /**
     * Asks ahead for what the models decoded since the last call lead to:
     * their textures and the models they are built on. Cheap when there is
     * nothing new.
     */
    virtual void poll() {
    }

    /** Lets go of what was decoded ahead and never asked for. */
    virtual void discardUnclaimed() {
    }

    /** What decoding ahead has done so far, for the log; empty when it is off. */
    virtual std::string describePrefetch() const {
        return "";
    }
};

class Models : public IModels, boost::noncopyable {
public:
    /** Without a job service every model is read when it is asked for. */
    Models(Textures &textures,
           IResources &resources,
           graphics::IStatistic &statistic,
           IJobService *jobs = nullptr) :
        _textures(textures),
        _resources(resources),
        _statistic(statistic),
        _prepared(jobs, "model") {
    }

    void clear();

    std::shared_ptr<graphics::Model> get(const std::string &resRef) override;

    void prefetch(const std::vector<std::string> &resRefs) override;
    void poll() override;
    void discardUnclaimed() override;
    std::string describePrefetch() const override;

private:
    using ModelCache = DecodedCache<std::string, graphics::Model>;

    Textures &_textures;
    IResources &_resources;
    graphics::IStatistic &_statistic;

    ModelCache _cache;

    // Models read and decoded on workers, not yet given to the device, and
    // the list the workers read them through.
    PreparedAssets<std::string, graphics::Model> _prepared;
    std::shared_ptr<IResources> _detached;
    std::uint64_t _detachedGeneration {0};

    void releaseOutdated();
    void prefetchTextures(const graphics::Model &model);

    const ModelCache::Entry &entry(const std::string &resRef);
    std::shared_ptr<graphics::Model> doGet(const std::string &resRef, ResourceReads &reads);
};

} // namespace resource

} // namespace reone
