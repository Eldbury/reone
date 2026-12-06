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

#include <boost/algorithm/string.hpp>

#include "reone/graphics/format/mdlmdxreader.h"
#include "reone/graphics/model.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/resources.h"
#include "reone/system/exception/validation.h"
#include "reone/system/logutil.h"
#include "reone/system/stream/memoryinput.h"

using namespace reone::graphics;

namespace reone {

namespace resource {

// The key spells out everything a composition is made of, resrefs in lower
// case and placements to full float precision, so that equal compositions
// share one model and different ones never do.
std::string ModelComposition::key() const {
    std::ostringstream key;
    key << std::setprecision(9) << boost::to_lower_copy(base);
    for (auto &part : parts) {
        key << '+' << part.name << '=' << boost::to_lower_copy(part.model)
            << '@' << part.parentNode << ':' << part.mount
            << '(' << part.position.x << ' ' << part.position.y << ' ' << part.position.z
            << '/' << part.orientation.w << ' ' << part.orientation.x << ' ' << part.orientation.y << ' ' << part.orientation.z << ')';
    }
    for (auto &node : meshlessNodes) {
        key << '-' << node;
    }
    return key.str();
}

void Models::clear() {
    _cache.clear();
    _compositions.clear();
}

std::shared_ptr<Model> Models::compose(const ModelComposition &composition) {
    const auto key = composition.key();
    const auto &composed = _compositions.get(key, [this, &composition, &key](ResourceReads &reads) {
        return doCompose(composition, key, reads);
    });
    return composed.value;
}

// A composition is only as current as each model it is made of: it takes on
// their lookups, including the ones that found nothing, so a model that turns
// up later brings the composition back.
std::shared_ptr<Model> Models::doCompose(const ModelComposition &composition, const std::string &key, ResourceReads &reads) {
    bool complete = true;
    auto source = [this, &reads, &complete](const std::string &resRef) {
        const auto &found = entry(resRef);
        reads.add(found.reads);
        if (!found.value) {
            warn("Model composition is missing model " + resRef, LogChannel::Graphics);
            complete = false;
        }
        return found.value;
    };
    auto base = source(composition.base);
    std::vector<ModelPart> parts;
    parts.reserve(composition.parts.size());
    for (auto &part : composition.parts) {
        parts.push_back(ModelPart {part.name, source(part.model), part.parentNode, part.mount, part.position, part.orientation});
    }
    if (!complete) {
        return nullptr;
    }
    try {
        auto model = Model::compose(key, *base, parts, composition.meshlessNodes);
        model->init();
        return model;
    } catch (const ValidationException &e) {
        error(str(boost::format("Error composing model %s: %s") % key % std::string(e.what())), LogChannel::Graphics);
        return nullptr;
    }
}

std::shared_ptr<Model> Models::get(const std::string &resRef) {
    if (resRef.empty()) {
        return nullptr;
    }
    return entry(resRef).value;
}

const Models::ModelCache::Entry &Models::entry(const std::string &resRef) {
    auto lcResRef = boost::to_lower_copy(resRef);
    return _cache.get(lcResRef, [this, &lcResRef](ResourceReads &reads) {
        return doGet(lcResRef, reads);
    });
}

// A ring's name is its whole description: nothing is read for it.
static std::shared_ptr<Model> ringByName(const std::string &resRef) {
    std::vector<std::string> tokens;
    boost::split(tokens, resRef, boost::is_any_of("_"));
    if (tokens.size() < 5 || tokens[0].size() <= 4) {
        return nullptr;
    }
    try {
        const int sides = std::stoi(tokens[0].substr(4));
        const float top = std::stoi(tokens[1]) / 10000.0f;
        const float bottom = std::stoi(tokens[2]) / 10000.0f;
        const float length = std::stoi(tokens[3]) / 10000.0f;
        // a tube: "b" and its bore's diameter across corners, before the texture
        size_t first = 4;
        float bore = 0.0f;
        if (tokens.size() > 5 && tokens[4].size() == 5 && tokens[4][0] == 'b' && std::all_of(tokens[4].begin() + 1, tokens[4].end(), ::isdigit)) {
            bore = std::stoi(tokens[4].substr(1)) / 10000.0f;
            first = 5;
        }
        std::string texture = tokens[first];
        for (size_t i = first + 1; i < tokens.size(); ++i) {
            texture += "_" + tokens[i];
        }
        auto model = Model::ringTransition(resRef, sides, top, bottom, length, std::move(texture), bore);
        if (model) {
            model->init();
        }
        return model;
    } catch (const std::exception &) {
        return nullptr;
    }
}

std::shared_ptr<Model> Models::doGet(const std::string &resRef, ResourceReads &reads) {
    debug("Load model " + resRef, LogChannel::Graphics);
    if (boost::starts_with(resRef, kRingModelPrefix) && resRef.find('_') != std::string::npos) {
        if (auto ring = ringByName(resRef)) {
            return ring;
        }
    }

    auto mdlRes = reads.find(_resources, ResourceId(resRef, ResType::Mdl));
    auto mdxRes = reads.find(_resources, ResourceId(resRef, ResType::Mdx));
    std::shared_ptr<Model> model;

    if (mdlRes && mdxRes) {
        auto mdl = MemoryInputStream(mdlRes->data);
        auto mdx = MemoryInputStream(mdxRes->data);
        auto reader = MdlMdxReader(mdl, mdx, _statistic);
        try {
            reader.load();
            model = reader.model();
            if (!model->superModelName().empty()) {
                // A model is only as current as the supermodel it was built on.
                auto &superModel = entry(model->superModelName());
                reads.add(superModel.reads);
                model->setSuperModel(superModel.value);
            }
            model->init();
        } catch (const ValidationException &e) {
            error(str(boost::format("Error loading model %s: %s") % resRef % std::string(e.what())), LogChannel::Graphics);
        }
    }

    return model;
}

} // namespace resource

} // namespace reone
