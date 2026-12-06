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

#include <utility>

#include "reone/graphics/types.h"

#include "../decodedcache.h"
#include "../preparedassets.h"

namespace reone {

namespace graphics {

class GraphicsOptions;
class Texture;

} // namespace graphics

namespace resource {

class ITextures {
public:
    virtual ~ITextures() {
    }

    virtual void clear() = 0;

    virtual std::shared_ptr<graphics::Texture> get(const std::string &resRef, graphics::TextureUsage usage = graphics::TextureUsage::Default) = 0;

    /**
     * Says these textures are about to be asked for, so that they may be
     * read and decoded ahead on other threads. What get returns for them
     * does not depend on it.
     */
    virtual void prefetch(const std::vector<std::pair<std::string, graphics::TextureUsage>> &textures) {
    }

    /** Lets go of textures decoded ahead that nothing asked for. */
    virtual void discardUnclaimed() {
    }

    /** How decoding ahead has gone so far, for the log; nothing when it is off. */
    virtual std::string describePrefetch() const {
        return "";
    }
};

class Textures : public ITextures, boost::noncopyable {
public:
    /** With a job service, textures asked for ahead are decoded on its workers. */
    Textures(graphics::GraphicsOptions &options, IResources &resources, IJobService *jobs = nullptr);

    void init();

    void clear() override;

    std::shared_ptr<graphics::Texture> get(const std::string &resRef, graphics::TextureUsage usage = graphics::TextureUsage::Default) override;
    void prefetch(const std::vector<std::pair<std::string, graphics::TextureUsage>> &textures) override;

    void discardUnclaimed() override;

    std::string describePrefetch() const override;

    const PreparedAssetStats &preparedStats() const { return _prepared.stats(); }

private:
    int _activeUnit {0};

    graphics::GraphicsOptions &_options;
    IResources &_resources;

    // Filtering and wrapping depend on the usage, so the usage is part of the key.
    using Key = std::pair<std::string, graphics::TextureUsage>;

    DecodedCache<Key, graphics::Texture, boost::hash<Key>> _cache;

    // Textures read and decoded on workers, waiting to be given to the
    // device here. They are read through a list detached from _resources,
    // taken anew whenever _resources has changed.
    PreparedAssets<Key, graphics::Texture, boost::hash<Key>> _prepared;
    std::shared_ptr<IResources> _detached;
    std::uint64_t _detachedGeneration {0};

    std::shared_ptr<graphics::Texture> doGet(const std::string &resRef, graphics::TextureUsage usage, ResourceReads &reads);
    void releaseOutdated();
};

} // namespace resource

} // namespace reone
