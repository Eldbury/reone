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

#include "reone/resource/provider/models.h"

#include "reone/graphics/format/mdlmdxreader.h"
#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/resources.h"
#include "reone/system/exception/validation.h"
#include "reone/system/logutil.h"
#include "reone/system/stream/memoryinput.h"

using namespace reone::graphics;

namespace reone {

namespace resource {

void Models::clear() {
    _prepared.cancel();
    _detached.reset();
    _cache.clear();
}

std::shared_ptr<Model> Models::get(const std::string &resRef) {
    if (resRef.empty()) {
        return nullptr;
    }
    releaseOutdated();
    return entry(resRef).value;
}

const Models::ModelCache::Entry &Models::entry(const std::string &resRef) {
    auto lcResRef = boost::to_lower_copy(resRef);
    return _cache.get(lcResRef, [this, &lcResRef](ResourceReads &reads) {
        return doGet(lcResRef, reads);
    });
}

// The textures a model's meshes name, each with the use it is drawn for.
static void collectTextures(const ModelNode &node, std::vector<std::pair<std::string, TextureUsage>> &textures) {
    if (auto mesh = node.mesh()) {
        if (!mesh->diffuseMap.empty()) {
            textures.emplace_back(mesh->diffuseMap, TextureUsage::MainTex);
        }
        if (!mesh->lightmap.empty()) {
            textures.emplace_back(mesh->lightmap, TextureUsage::Lightmap);
        }
        if (!mesh->bumpmap.empty()) {
            textures.emplace_back(mesh->bumpmap, TextureUsage::BumpMap);
        }
    }
    for (const auto &child : node.children()) {
        collectTextures(*child, textures);
    }
}

void Models::prefetchTextures(const Model &model) {
    if (auto root = model.rootNode()) {
        std::vector<std::pair<std::string, TextureUsage>> textures;
        collectTextures(*root, textures);
        _textures.prefetch(textures);
    }
}

// A model read and decoded: not yet built on its supermodel, and with
// nothing given to the device. It touches nothing but the list it reads
// through, so it runs on any thread. Decoded ahead, it says nothing of a
// model that cannot be read.
static std::shared_ptr<Model> decode(IResources &resources, const std::string &resRef, IStatistic &statistic,
                                     ResourceReads &reads, bool ahead) {
    auto mdlRes = reads.find(resources, ResourceId(resRef, ResType::Mdl));
    auto mdxRes = reads.find(resources, ResourceId(resRef, ResType::Mdx));
    if (!mdlRes || !mdxRes) {
        return nullptr;
    }
    auto mdl = MemoryInputStream(mdlRes->data);
    auto mdx = MemoryInputStream(mdxRes->data);
    auto reader = MdlMdxReader(mdl, mdx, statistic);
    try {
        reader.load();
    } catch (const ValidationException &e) {
        if (!ahead) {
            error(str(boost::format("Error loading model %s: %s") % resRef % std::string(e.what())), LogChannel::Graphics);
        }
        return nullptr;
    }
    return reader.model();
}

std::shared_ptr<Model> Models::doGet(const std::string &resRef, ResourceReads &reads) {
    debug(LogChannel::Graphics, "Load model %s", resRef);

    std::shared_ptr<Model> model;
    // One decoded ahead is used if what it was read from still answers;
    // otherwise it is decoded here, as it always was. So is one that gave
    // no model ahead, which is how the log comes to say why.
    auto prepared = _prepared.take(resRef);
    if (prepared && prepared->payload) {
        reads = std::move(prepared->reads);
        model = std::move(prepared->payload);
    } else {
        model = decode(_resources, resRef, _statistic, reads, false);
    }
    if (_detached && _prepared.held() == 0) {
        _detached.reset();
    }
    if (!model) {
        return nullptr;
    }
    try {
        if (!model->superModelName().empty()) {
            // A model is only as current as the supermodel it was built on.
            auto &superModel = entry(model->superModelName());
            reads.add(superModel.reads);
            model->setSuperModel(superModel.value);
        }
        model->init();
        // Whatever shows the model asks for its textures next.
        prefetchTextures(*model);
    } catch (const ValidationException &e) {
        error(str(boost::format("Error loading model %s: %s") % resRef % std::string(e.what())), LogChannel::Graphics);
    }

    return model;
}

// As for textures: once the sources have changed, the list the workers read
// through may hold one that was retired, so it is let go with whatever was
// read through it and not yet taken.
void Models::releaseOutdated() {
    if (_detached && _resources.generation() != _detachedGeneration) {
        discardUnclaimed();
    }
}

void Models::discardUnclaimed() {
    _prepared.discardUnclaimed();
    _detached.reset();
}

std::string Models::describePrefetch() const {
    if (!_prepared.enabled()) {
        return "";
    }
    const auto &stats = _prepared.stats();
    return str(boost::format("%d decoded ahead and used (%d waited for), %d asked for again, %d refused, %d out of date, %d failed, %d cancelled, %d not wanted") %
               stats.taken % stats.waited % stats.coalesced % stats.refused % stats.stale % stats.failed % stats.cancelled % stats.unclaimed);
}

void Models::prefetch(const std::vector<std::string> &resRefs) {
    if (!_prepared.enabled()) {
        return;
    }
    releaseOutdated();
    using PreparedModel = PreparedAssets<std::string, Model>::Prepared;
    for (const auto &resRef : resRefs) {
        if (resRef.empty()) {
            continue;
        }
        auto key = boost::to_lower_copy(resRef);
        if (_cache.holds(key) || _prepared.holds(key)) {
            continue;
        }
        if (!_detached) {
            _detached = _resources.detached({});
            _detachedGeneration = _resources.generation();
        }
        _prepared.request(key, JobPriority::Transition, 0,
                          [resources = _detached, key, &statistic = _statistic](const JobContext &) {
                              PreparedModel prepared;
                              prepared.payload = decode(*resources, key, statistic, prepared.reads, true);
                              return prepared;
                          });
    }
}

void Models::poll() {
    if (!_prepared.enabled() || _prepared.held() == 0) {
        return;
    }
    std::vector<std::string> superModels;
    _prepared.eachNewlyReady([this, &superModels](const std::string &, const Model &model) {
        prefetchTextures(model);
        if (!model.superModelName().empty()) {
            superModels.push_back(model.superModelName());
        }
    });
    prefetch(superModels);
}

} // namespace resource

} // namespace reone
