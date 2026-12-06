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

#include "reone/game/lightsaberassembly.h"

#include <algorithm>
#include <cstring>
#include <cstdio>
#include <cmath>
#include <cctype>
#include <limits>
#include <set>
#include <utility>

#include <boost/algorithm/string.hpp>
#include <boost/algorithm/string/case_conv.hpp>
#include <boost/algorithm/string/predicate.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/quaternion.hpp>

#include "reone/game/di/services.h"
#include "reone/game/game.h"
#include "reone/game/object/item.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/resource/2da.h"
#include "reone/resource/di/services.h"
#include "reone/resource/provider/2das.h"
#include "reone/resource/provider/gffs.h"
#include "reone/system/logutil.h"

using namespace reone::graphics;
using namespace reone::resource;

namespace reone {

namespace game {

namespace {

constexpr char kEmitter[] = "emitter";
constexpr char kBladeConnector[] = "blade";
constexpr char kTopConnector[] = "top";
constexpr char kBottomConnector[] = "bottom";
constexpr char kUnmatedSize[] = "X";
// An activator hangs by its mount from the side of a chamber.
constexpr char kSideConnector[] = "side";
constexpr char kActivatorMount[] = "mount";
constexpr char kChamber[] = "chamber";

// Blades that begin together are one blade, however many meshes draw it.
constexpr float kBladeRootTolerance = 1e-3f;
constexpr float kBladeAxisTolerance = 0.999f;

struct PartType {
    std::string category;
    std::string top;
    std::string bottom;
};

constexpr char kMadeAdapterPrefix[] = "lsa_";
constexpr char kMadeAdapterTexture[] = "lsp_fin_steel";
constexpr int kRingSides = 12;
// V8B: a made adapter's wall, from its narrower end's flats to its bore.
constexpr float kMadeAdapterWall = 0.0022f;

// The tokens of a made adapter's name after its prefix: top size, bottom size, and its length when it says.
std::vector<std::string> madeAdapterTokens(const std::string &component) {
    std::vector<std::string> tokens;
    if (!boost::starts_with(component, kMadeAdapterPrefix)) {
        return tokens;
    }
    boost::split(tokens, component.substr(std::strlen(kMadeAdapterPrefix)), boost::is_any_of("_"));
    if (tokens.size() < 2 || tokens.size() > 3 || tokens[0].empty() || tokens[1].empty()) {
        tokens.clear();
    }
    return tokens;
}

std::optional<PartType> partType(const TwoDA &catalogue, const std::string &component) {
    const auto made = madeAdapterTokens(component);
    if (!made.empty()) {
        return PartType {"adapter", boost::to_upper_copy(made[0]), boost::to_upper_copy(made[1])};
    }
    for (int row = 0; row < catalogue.getRowCount(); ++row) {
        if (boost::to_lower_copy(catalogue.getString(row, "model")) == component) {
            return PartType {
                boost::to_lower_copy(catalogue.getString(row, "category")),
                boost::to_upper_copy(catalogue.getString(row, "top")),
                boost::to_upper_copy(catalogue.getString(row, "bottom"))};
        }
    }
    return std::nullopt;
}

// Where the blade leaves the model's own hilt, pointing the way it goes, in
// the frame of the hilt every blade mesh hangs from.
struct BladeMount {
    std::string hilt;
    glm::vec3 position {0.0f};
    glm::quat orientation {1.0f, 0.0f, 0.0f, 0.0f};
};

void collectBlades(const ModelNode &node, std::vector<const ModelNode *> &blades) {
    if (node.isSaberMesh()) {
        blades.push_back(&node);
    }
    for (auto &child : node.children()) {
        collectBlades(*child, blades);
    }
}

std::optional<BladeMount> bladeMount(const Model &model, const std::string &modelResRef, std::string &problem) {
    std::vector<const ModelNode *> blades;
    collectBlades(*model.rootNode(), blades);
    if (blades.empty()) {
        problem = "model " + modelResRef + " has no blade";
        return std::nullopt;
    }
    const ModelNode *hilt = blades.front()->parent();
    const glm::vec3 root = blades.front()->restPosition();
    const glm::vec3 axis = blades.front()->restOrientation() * glm::vec3(0.0f, 0.0f, 1.0f);
    for (auto *blade : blades) {
        const glm::vec3 bladeAxis = blade->restOrientation() * glm::vec3(0.0f, 0.0f, 1.0f);
        if (blade->parent() != hilt ||
            glm::distance(blade->restPosition(), root) > kBladeRootTolerance ||
            glm::dot(bladeAxis, axis) < kBladeAxisTolerance) {
            problem = "model " + modelResRef + " has more than one blade";
            return std::nullopt;
        }
    }
    if (!hilt) {
        problem = "model " + modelResRef + " has no hilt";
        return std::nullopt;
    }
    // The blade meshes begin inside the hilt, deeper in some models than in
    // others: the blade shows from where the hilt's mesh ends along it.
    float exit = 0.0f;
    if (hilt->isMesh() && hilt->mesh()->mesh) {
        exit = -std::numeric_limits<float>::max();
        for (const auto &corner : hilt->mesh()->mesh->aabb().corners()) {
            exit = std::max(exit, glm::dot(corner - root, axis));
        }
    }
    return BladeMount {hilt->name(), root + axis * exit, glm::rotation(glm::vec3(0.0f, 0.0f, 1.0f), axis)};
}

std::string partName(int index) {
    return "part" + std::to_string(index);
}

bool mates(const std::string &upper, const std::string &lower) {
    return upper == lower && upper != kUnmatedSize;
}

// A part hung from a parent's bottom connector hangs by its own top one, and
// from the top by its bottom; no other connector takes a part.
std::optional<std::string> mountOf(const std::string &socket) {
    if (socket == kBottomConnector) {
        return kTopConnector;
    }
    if (socket == kTopConnector) {
        return kBottomConnector;
    }
    if (socket == kSideConnector || socket == kLightsaberSurfaceSocket) {
        return kActivatorMount;
    }
    return std::nullopt;
}

// A part's flats: twelve, 30 degrees apart, the first 15 degrees round from +X.
constexpr float kFlatHalf = 15.0f;
// A sleeve's band clears the corners of the part it goes round by this much: only just bigger
// than the part (2026-11-28, the user); and the texture it is drawn with.
constexpr float kSleeveClearance = 0.0002f;
constexpr char kSleeveTexture[] = "lsp_sleeve";
// Two fittings side by side keep this much apart.
constexpr float kFittingGap = 0.0005f;

std::vector<std::string> spaced(const std::string &cell) {
    std::vector<std::string> result;
    boost::split(result, cell, boost::is_any_of(" \t"), boost::token_compress_on);
    result.erase(std::remove(result.begin(), result.end(), std::string()), result.end());
    return result;
}

std::optional<float> number(const std::string &text) {
    try {
        size_t used = 0;
        const float value = std::stof(text, &used);
        return used == text.size() && std::isfinite(value) ? std::optional<float>(value) : std::nullopt;
    } catch (const std::exception &) {
        return std::nullopt;
    }
}

std::optional<int> rowOf(const TwoDA &catalogue, const std::string &component) {
    const auto lower = boost::to_lower_copy(component);
    for (int row = 0; row < catalogue.getRowCount(); ++row) {
        if (boost::to_lower_copy(catalogue.getString(row, "model")) == lower) {
            return row;
        }
    }
    return std::nullopt;
}

// The name of the twelve-sided ring made from code, as made adapters are drawn.
std::string madeRing(float topDiameter, float bottomDiameter, float length, const char *texture) {
    char name[96];
    std::snprintf(name, sizeof(name), "%s%d_%04d_%04d_%04d_%s", kRingModelPrefix, kRingSides, static_cast<int>(std::lround(topDiameter * 10000.0f)),
                  static_cast<int>(std::lround(bottomDiameter * 10000.0f)), static_cast<int>(std::lround(length * 10000.0f)), texture);
    return name;
}

// How far apart two turns are, degrees, 0 to 180.
float turnApart(float a, float b) {
    float apart = std::fmod(std::abs(a - b), 360.0f);
    return apart > 180.0f ? 360.0f - apart : apart;
}

} // namespace

std::vector<LightsaberLanding> lightsaberLandings(const std::string &component, const TwoDA *catalogue) {
    std::vector<LightsaberLanding> landings;
    const auto row = catalogue ? rowOf(*catalogue, component) : std::nullopt;
    if (!row) {
        return landings;
    }
    for (const auto &landing : spaced(catalogue->getString(*row, "landings"))) {
        std::vector<std::string> fields;
        boost::split(fields, landing, boost::is_any_of(":"));
        if (fields.size() != 3) {
            continue;
        }
        const auto z0 = number(fields[0]);
        const auto z1 = number(fields[1]);
        const auto radius = number(fields[2]);
        if (z0 && z1 && radius && *z1 > *z0 && *radius > 0.0f) {
            landings.push_back(LightsaberLanding {*z0, *z1, *radius});
        }
    }
    return landings;
}

std::optional<LightsaberFittingType> lightsaberFittingType(const std::string &component, const TwoDA *catalogue) {
    const auto row = catalogue ? rowOf(*catalogue, component) : std::nullopt;
    if (!row) {
        return std::nullopt;
    }
    const auto words = spaced(boost::to_lower_copy(catalogue->getString(*row, "fitting")));
    if (words.size() < 3 || (words[0] != "plate" && words[0] != "button" && words[0] != "sleeve" && words[0] != "collar" && words[0] != "strip" && words[0] != "wrap")) {
        return std::nullopt;
    }
    LightsaberFittingType type;
    type.kind = words[0];
    const auto length = number(words[1]);
    const auto width = number(words[2]);
    if (!length || !width || *length <= 0.0f || *width <= 0.0f) {
        return std::nullopt;
    }
    type.length = *length;
    type.width = *width;
    if (type.sleeve()) {
        const auto band = words.size() > 4 ? number(words[3]) : std::nullopt;
        const auto wall = words.size() > 4 ? number(words[4]) : std::nullopt;
        if (!band || !wall || *band <= 0.0f || *wall <= 0.0f) {
            return std::nullopt;
        }
        type.band = *band;
        type.wall = *wall;
    }
    return type;
}

float lightsaberFlatTurn(int flat) {
    return kFlatHalf + 2.0f * kFlatHalf * static_cast<float>(((flat % 12) + 12) % 12);
}

float lightsaberSeatTurn(int seat) {
    return kFlatHalf * static_cast<float>(((seat % 24) + 24) % 24);
}

static float nearestSeatTurn(const LightsaberFittingType &type, float turn) {
    if (type.collar()) {
        return lightsaberFlatTurn(lightsaberNearestFlat(turn));
    }
    float from = std::fmod(turn, 360.0f);
    if (from < 0.0f) {
        from += 360.0f;
    }
    return lightsaberSeatTurn(static_cast<int>(std::lround(from / kFlatHalf)));
}

int lightsaberNearestFlat(float turn) {
    float from = std::fmod(turn - kFlatHalf, 360.0f);
    if (from < 0.0f) {
        from += 360.0f;
    }
    return static_cast<int>(std::lround(from / (2.0f * kFlatHalf))) % 12;
}

std::optional<LightsaberLanding> lightsaberLandingAt(const LightsaberFittingType &type, const std::vector<LightsaberLanding> &landings, float along) {
    const float half = type.reach() * 0.5f;
    for (const auto &landing : landings) {
        if (along - half >= landing.z0 - 1e-5f && along + half <= landing.z1 + 1e-5f) {
            return landing;
        }
    }
    return std::nullopt;
}

std::optional<LightsaberSpot> snapLightsaberFitting(const LightsaberFittingType &type, const std::vector<LightsaberLanding> &landings, float along, float turn) {
    const float half = type.reach() * 0.5f;
    std::optional<LightsaberSpot> best;
    float nearest = std::numeric_limits<float>::max();
    for (const auto &landing : landings) {
        if (landing.z1 - landing.z0 < type.reach() - 1e-6f) {
            continue;
        }
        const float at = std::clamp(along, landing.z0 + half, landing.z1 - half);
        if (std::abs(at - along) < nearest) {
            nearest = std::abs(at - along);
            const float seat = nearestSeatTurn(type, turn);
            best = LightsaberSpot {at, lightsaberNearestFlat(seat), landing, seat};
        }
    }
    return best;
}

std::string lightsaberWrapModel(const std::string &component, float radius) {
    char size[16];
    std::snprintf(size, sizeof(size), "_%04d", static_cast<int>(std::lround(radius * 10000.0f)));
    return component + size;
}

LightsaberFittingPlacement lightsaberFittingPlacement(const LightsaberFittingType &type, const LightsaberLanding &landing, float along, float turn) {
    LightsaberFittingPlacement placement;
    if (type.wrap()) {
        // round the part's own axis, its middle at the spot
        placement.mount = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, along));
        return placement;
    }
    const float angle = glm::radians(turn);
    if (type.collar()) {
        // round the part's own axis, its middle at the spot, what stands on it over the flat
        placement.mount = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, along)) * glm::mat4_cast(glm::angleAxis(angle, glm::vec3(0.0f, 0.0f, 1.0f)));
        return placement;
    }
    const float flat = std::cos(glm::radians(kFlatHalf));
    float out = landing.radius * flat;
    if (type.sleeve()) {
        // The band made to go round this landing, clear of its corners, its flats over the part's.
        const float corner = landing.radius + kSleeveClearance + type.wall;
        placement.bandModel = madeRing(2.0f * corner, 2.0f * corner, type.band, kSleeveTexture);
        placement.band = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, along - type.band * 0.5f));
        out = corner * flat;
    }
    // Its +Z out of the flat, its +X along the part: as a chamber's side node was made.
    const glm::quat facing = glm::angleAxis(angle, glm::vec3(0.0f, 0.0f, 1.0f)) * glm::angleAxis(glm::half_pi<float>(), glm::vec3(0.0f, 1.0f, 0.0f));
    placement.mount = glm::translate(glm::mat4(1.0f), glm::vec3(out * std::cos(angle), out * std::sin(angle), along)) * glm::mat4_cast(facing);
    return placement;
}

bool lightsaberFittingsClash(const LightsaberFittingType &a, float alongA, float turnA, const LightsaberFittingType &b, float alongB, float turnB, float radius) {
    if (std::abs(alongA - alongB) >= (a.reach() + b.reach()) * 0.5f + kFittingGap) {
        return false;
    }
    if (a.sleeve() || b.sleeve() || a.sized() || b.sized()) {
        return true;
    }
    const float out = std::max(1e-4f, radius * std::cos(glm::radians(kFlatHalf)));
    const float reachA = glm::degrees(std::atan2(a.width * 0.5f + kFittingGap, out));
    const float reachB = glm::degrees(std::atan2(b.width * 0.5f + kFittingGap, out));
    return turnApart(turnA, turnB) < reachA + reachB;
}

std::optional<std::string> checkLightsaberFittings(const std::vector<LightsaberConstruction::Part> &parts, const TwoDA *catalogue) {
    int plates = 0;
    int buttons = 0;
    struct Placed {
        int index;
        LightsaberFittingType type;
        float radius;
    };
    std::vector<Placed> placed;
    std::vector<int> strips;
    int wraps = 0;
    for (int index = 0; index < static_cast<int>(parts.size()); ++index) {
        const auto &part = parts[index];
        const bool surface = part.socket == kLightsaberSurfaceSocket;
        if (!surface && part.socket != kSideConnector) {
            continue;
        }
        const auto type = lightsaberFittingType(part.component, catalogue);
        if (type && type->strip()) {
            strips.push_back(index);
        }
        wraps += type && type->wrap() ? 1 : 0;
        if (!type) {
            if (surface) {
                return "activator " + part.component + " is no fitting " + kLightsaberPartsTable + ".2da describes";
            }
            ++plates; // as first made: an activator on a chamber's side
        } else {
            plates += type->plate() ? 1 : 0;
            buttons += type->button() ? 1 : 0;
        }
        if (plates > kLightsaberMaxPlates) {
            return std::string("a lightsaber carries one activator plate, not more");
        }
        if (buttons > kLightsaberMaxButtons) {
            return std::string("a lightsaber carries two buttons at most");
        }
        if (!surface || !part.parent || *part.parent < 0 || *part.parent >= index) {
            continue;
        }
        const auto &host = parts[*part.parent].component;
        const auto landing = lightsaberLandingAt(*type, lightsaberLandings(host, catalogue), part.along);
        if (!landing) {
            char at[32];
            std::snprintf(at, sizeof(at), "%.1f mm", part.along * 1000.0f);
            return "activator " + part.component + " at " + at + " along " + host + " is on no plain stretch long enough for it";
        }
        for (const auto &other : placed) {
            const auto &before = parts[other.index];
            if (other.type.strip() && type->strip()) {
                continue; // strips of one grip stand evenly round (below)
            }
            if (before.parent == part.parent &&
                lightsaberFittingsClash(other.type, before.along, before.turn, *type, part.along, part.turn, std::min(other.radius, landing->radius))) {
                return "activators " + before.component + " and " + part.component + " are in each other's way on " + host;
            }
        }
        placed.push_back(Placed {index, *type, landing->radius});
    }
    // A grip: one wrap, or one set of strips, all the same, three to twelve, at one spot of one part.
    if (wraps > 1 || (wraps == 1 && !strips.empty())) {
        return std::string("a lightsaber has one grip, not more");
    }
    if (!strips.empty()) {
        const auto &first = parts[strips.front()];
        for (const int index : strips) {
            if (parts[index].component != first.component || parts[index].parent != first.parent || parts[index].along != first.along) {
                return std::string("a grip's strips are all of one kind, at one place");
            }
        }
        // (fewer than the three a grip is chosen with are what is left of one round an activator)
        const int count = static_cast<int>(strips.size());
        if (count > kLightsaberMaxStrips) {
            return "a grip has " + std::to_string(kLightsaberMaxStrips) + " strips at most, not " + std::to_string(count);
        }
    }
    return std::nullopt;
}

LightsaberPartsCheck checkLightsaberParts(const std::vector<LightsaberConstruction::Part> &parts, const TwoDA *catalogue) {
    LightsaberPartsCheck check;
    auto refuse = [&check](std::string refusal) {
        check.refusal = std::move(refusal);
        check.unmated.clear();
        return check;
    };
    if (!catalogue) {
        return refuse(std::string("there is no table of lightsaber parts, ") + kLightsaberPartsTable + ".2da");
    }
    if (parts.empty()) {
        return refuse("it has no parts");
    }
    std::vector<PartType> types;
    std::set<std::pair<int, std::string>> taken;
    for (int index = 0; index < static_cast<int>(parts.size()); ++index) {
        const auto &part = parts[index];
        auto type = partType(*catalogue, part.component);
        if (!type) {
            return refuse("part " + part.component + " is not in " + kLightsaberPartsTable + ".2da");
        }
        if (!part.parent) {
            if (type->category != kEmitter) {
                return refuse("its first part, " + part.component + ", is not an emitter");
            }
            types.push_back(std::move(*type));
            continue;
        }
        const int parent = *part.parent;
        if (parent < 0 || parent >= index) {
            return refuse("part " + part.component + " hangs from a part not before it");
        }
        const auto &parentPart = parts[parent];
        const auto &parentType = types[parent];
        const bool activator = isLightsaberFittingCategory(type->category);
        const bool surface = part.socket == kLightsaberSurfaceSocket;
        if (activator != (part.socket == kSideConnector || surface)) {
            return refuse(activator ? "activator " + part.component + " hangs from the " + part.socket + " connector of " + parentPart.component + ", not its side"
                                    : "part " + part.component + " hangs from the " + part.socket + " of " + parentPart.component + ", where only an activator goes");
        }
        if (activator && surface) {
            // Anywhere on any part but another fitting; the landings say where (checkLightsaberFittings).
            if (isLightsaberFittingCategory(parentType.category)) {
                return refuse("activator " + part.component + " hangs from activator " + parentPart.component);
            }
            types.push_back(std::move(*type));
            continue;
        }
        if (activator) {
            if (parentType.category != kChamber) {
                return refuse("activator " + part.component + " hangs from " + parentPart.component + ", which is no chamber");
            }
            if (!taken.emplace(parent, part.socket).second) {
                return refuse("two activators hang from the side of " + parentPart.component);
            }
            types.push_back(std::move(*type));
            continue;
        }
        const auto mount = mountOf(part.socket);
        if (!mount) {
            return refuse("part " + part.component + " hangs from connector " + part.socket + ", which takes no part");
        }
        const auto &parentSize = part.socket == kBottomConnector ? parentType.bottom : parentType.top;
        const auto &ownSize = part.socket == kBottomConnector ? type->top : type->bottom;
        if (parentSize.empty()) {
            return refuse("part " + parentPart.component + " has no " + part.socket + " connector to hang " + part.component + " from");
        }
        if (ownSize.empty()) {
            return refuse("part " + part.component + " has no " + *mount + " connector to hang by");
        }
        if (!taken.emplace(parent, part.socket).second) {
            return refuse("two parts hang from the " + part.socket + " connector of " + parentPart.component);
        }
        if (!mates(parentSize, ownSize)) {
            check.unmated.push_back(parentPart.component + " " + part.socket + " (" + parentSize + ") does not mate with " +
                                    part.component + " " + *mount + " (" + ownSize + ")");
        }
        types.push_back(std::move(*type));
    }
    return check;
}

std::string madeLightsaberAdapter(const std::string &topSize, const std::string &bottomSize, std::optional<float> length) {
    std::string name = kMadeAdapterPrefix + boost::to_lower_copy(topSize) + "_" + boost::to_lower_copy(bottomSize);
    if (length) {
        char text[16];
        std::snprintf(text, sizeof(text), "_%04d", static_cast<int>(std::lround(*length * 10000.0f)));
        name += text;
    }
    return name;
}

bool isMadeLightsaberAdapter(const std::string &component) {
    return !madeAdapterTokens(boost::to_lower_copy(component)).empty();
}

std::optional<std::string> lightsaberPartCategory(const std::string &component, const TwoDA *catalogue) {
    if (isMadeLightsaberAdapter(component)) {
        return std::string("adapter");
    }
    const auto type = catalogue ? partType(*catalogue, boost::to_lower_copy(component)) : std::nullopt;
    return type ? std::optional<std::string>(type->category) : std::nullopt;
}

std::optional<std::pair<std::string, std::string>> lightsaberJointSizes(const std::string &upper, const std::string &lower, const TwoDA *catalogue) {
    if (!catalogue) {
        return std::nullopt;
    }
    const auto upperType = partType(*catalogue, upper);
    const auto lowerType = partType(*catalogue, lower);
    if (!upperType || !lowerType || upperType->bottom.empty() || lowerType->top.empty()) {
        return std::nullopt;
    }
    return std::make_pair(upperType->bottom, lowerType->top);
}

std::optional<float> lightsaberSizeDiameter(const std::string &size, const TwoDA *sizes) {
    const auto upper = boost::to_upper_copy(size);
    for (int row = 0; sizes && row < sizes->getRowCount(); ++row) {
        if (boost::to_upper_copy(sizes->getString(row, "label")) == upper) {
            const int diameter = sizes->getInt(row, "diameter");
            return diameter > 0 ? std::optional<float>(diameter / 10000.0f) : std::nullopt;
        }
    }
    if (upper.size() == 5 && upper[0] == 'D' && std::all_of(upper.begin() + 1, upper.end(), [](unsigned char c) { return std::isdigit(c); })) {
        return std::stoi(upper.substr(1)) / 10000.0f;
    }
    return std::nullopt;
}

std::optional<std::string> lightsaberPartModel(const std::string &component, const TwoDA *sizes) {
    const auto made = madeAdapterTokens(boost::to_lower_copy(component));
    if (made.empty()) {
        return component;
    }
    const auto top = lightsaberSizeDiameter(made[0], sizes);
    const auto bottom = lightsaberSizeDiameter(made[1], sizes);
    if (!top || !bottom) {
        return std::nullopt;
    }
    int length = static_cast<int>(std::lround(kLightsaberAdapterLength * 10000.0f));
    if (made.size() > 2) {
        try {
            length = std::stoi(made[2]);
        } catch (const std::exception &) {
            return std::nullopt;
        }
    }
    // V8B (2026-11-30): a tube, not a solid ring: the mechanism inside passes through it. Its bore is
    // the narrower end's flats less a wall of kMadeAdapterWall, as a diameter across corners.
    const float flats = std::min(*top, *bottom) * 0.5f * std::cos(glm::pi<float>() / static_cast<float>(kRingSides));
    const float boreRadius = (flats - kMadeAdapterWall) / std::cos(glm::pi<float>() / static_cast<float>(kRingSides));
    char name[96];
    if (boreRadius > 0.002f) {
        std::snprintf(name, sizeof(name), "%s%d_%04d_%04d_%04d_b%04d_%s", kRingModelPrefix, kRingSides, static_cast<int>(std::lround(*top * 10000.0f)),
                      static_cast<int>(std::lround(*bottom * 10000.0f)), length, static_cast<int>(std::lround(boreRadius * 2.0f * 10000.0f)), kMadeAdapterTexture);
    } else {
        std::snprintf(name, sizeof(name), "%s%d_%04d_%04d_%04d_%s", kRingModelPrefix, kRingSides, static_cast<int>(std::lround(*top * 10000.0f)),
                      static_cast<int>(std::lround(*bottom * 10000.0f)), length, kMadeAdapterTexture);
    }
    return std::string(name);
}

LightsaberJoints resolveLightsaberJoints(
    const std::vector<std::string> &parts,
    const std::vector<std::vector<std::string>> &chosen,
    const TwoDA *catalogue,
    const TwoDA *sizes) {

    LightsaberJoints result;
    const int places = static_cast<int>(parts.size());
    result.joints.resize(places > 0 ? places - 1 : 0);
    auto joins = [catalogue](const std::string &upper, const std::string &lower) {
        return !lightsaberJointMisfit(upper, lower, catalogue);
    };
    for (int joint = 0; joint + 1 < places; ++joint) {
        auto &made = result.joints[joint];
        const auto &upper = parts[joint];
        const auto &lower = parts[joint + 1];
        const auto given = joint < static_cast<int>(chosen.size()) ? chosen[joint] : std::vector<std::string>();
        // Chosen adapters stay while they join one another and what is there either side of them.
        bool keep = !given.empty();
        for (size_t i = 0; keep && i + 1 < given.size(); ++i) {
            keep = joins(given[i], given[i + 1]);
        }
        if (keep && !upper.empty()) {
            keep = joins(upper, given.front());
        }
        if (keep && !lower.empty()) {
            keep = joins(given.back(), lower);
        }
        if (keep) {
            made.adapters = given;
            continue;
        }
        made.setAside = given;
        if (upper.empty() || lower.empty()) {
            continue;
        }
        const auto misfit = lightsaberJointMisfit(upper, lower, catalogue);
        if (!misfit) {
            continue;
        }
        if (const auto ends = lightsaberJointSizes(upper, lower, catalogue)) {
            auto adapter = madeLightsaberAdapter(ends->first, ends->second);
            if (lightsaberPartModel(adapter, sizes)) {
                made.adapters = {std::move(adapter)};
                made.made = true;
                continue;
            }
        }
        made.problem = misfit;
    }
    for (int place = 0; place < places; ++place) {
        if (!parts[place].empty()) {
            result.components.push_back(parts[place]);
        }
        if (place + 1 < places) {
            const auto &adapters = result.joints[place].adapters;
            result.components.insert(result.components.end(), adapters.begin(), adapters.end());
        }
    }
    return result;
}

std::optional<std::string> lightsaberJointMisfit(const std::string &upper, const std::string &lower, const TwoDA *catalogue) {
    if (!catalogue) {
        return std::string("there is no table of lightsaber parts, ") + kLightsaberPartsTable + ".2da";
    }
    const auto upperType = partType(*catalogue, upper);
    const auto lowerType = partType(*catalogue, lower);
    if (!upperType || !lowerType) {
        return "part " + (upperType ? lower : upper) + " is not in " + kLightsaberPartsTable + ".2da";
    }
    if (upperType->bottom.empty()) {
        return "part " + upper + " has no " + kBottomConnector + " connector to hang " + lower + " from";
    }
    if (lowerType->top.empty()) {
        return "part " + lower + " has no " + kTopConnector + " connector to hang by";
    }
    if (!mates(upperType->bottom, lowerType->top)) {
        return upper + " " + kBottomConnector + " (" + upperType->bottom + ") does not mate with " +
               lower + " " + kTopConnector + " (" + lowerType->top + ")";
    }
    return std::nullopt;
}

LightsaberAssembly assembleLightsaber(
    const LightsaberConstruction &construction,
    const std::string &modelResRef,
    const Model &model,
    const TwoDA *catalogue,
    const TwoDA *sizes) {

    LightsaberAssembly assembly;
    auto fail = [&assembly](std::string problem) {
        assembly.problems = {std::move(problem)};
        return assembly;
    };
    if (!catalogue) {
        return fail(std::string("there is no table of lightsaber parts, ") + kLightsaberPartsTable + ".2da");
    }
    std::string problem;
    auto mount = bladeMount(model, modelResRef, problem);
    if (!mount) {
        return fail(problem);
    }
    auto check = checkLightsaberParts(construction.parts, catalogue);
    if (check.refusal) {
        return fail(*check.refusal);
    }
    ModelComposition composition;
    composition.base = modelResRef;
    composition.meshlessNodes = {mount->hilt};
    std::vector<std::string> fittingProblems;
    for (int index = 0; index < static_cast<int>(construction.parts.size()); ++index) {
        const auto &part = construction.parts[index];
        ModelComposition::Part hung;
        hung.name = partName(index);
        const auto drawn = lightsaberPartModel(part.component, sizes);
        if (!drawn) {
            return fail("adapter " + part.component + " cannot be made: " + kLightsaberSizesTable + ".2da gives a size of its no diameter");
        }
        hung.model = *drawn;
        if (!part.parent) {
            hung.parentNode = mount->hilt;
            hung.mount = kBladeConnector;
            hung.position = mount->position;
            hung.orientation = mount->orientation;
        } else if (part.socket == kLightsaberSurfaceSocket) {
            // A fitting where it was put on its part, from the part's own frame; a sleeve on a
            // band made to go round the part there. One that cannot be placed is left off, and told.
            const auto &host = construction.parts[*part.parent].component;
            const auto type = lightsaberFittingType(part.component, catalogue);
            const auto landing = type ? lightsaberLandingAt(*type, lightsaberLandings(host, catalogue), part.along) : std::nullopt;
            if (!landing) {
                fittingProblems.push_back("activator " + part.component + " has no place on " + host + " where it was put");
                continue;
            }
            const auto placement = lightsaberFittingPlacement(*type, *landing, part.along, part.turn);
            const std::string surface = partName(*part.parent) + "_" + kLightsaberSurfaceNode;
            if (placement.bandModel) {
                ModelComposition::Part band;
                band.name = partName(index) + "band";
                band.model = *placement.bandModel;
                band.parentNode = surface;
                band.position = glm::vec3(placement.band[3]);
                composition.parts.push_back(std::move(band));
            }
            if (type->sized()) {
                hung.model = lightsaberWrapModel(part.component, landing->radius);
            }
            hung.parentNode = surface;
            hung.mount = kActivatorMount;
            hung.position = glm::vec3(placement.mount[3]);
            hung.orientation = glm::quat_cast(glm::mat3(placement.mount));
        } else {
            hung.parentNode = partName(*part.parent) + "_" + part.socket;
            hung.mount = *mountOf(part.socket);
        }
        composition.parts.push_back(std::move(hung));
    }
    assembly.composition = std::move(composition);
    assembly.problems = std::move(check.unmated);
    assembly.problems.insert(assembly.problems.end(), fittingProblems.begin(), fittingProblems.end());
    return assembly;
}

std::optional<std::string> colourTemplateColumn(int itemType) {
    switch (itemType) {
    case Item::kDoubleLightsaberItemType:
        return "DoubleMdlVar";
    case Item::kShortLightsaberItemType:
        return "ShortMdlVar";
    case Item::kLightsaberItemType:
        return "LongMdlVar";
    default:
        return std::nullopt;
    }
}

// A lightsaber is built only as the table of parts allows, every joint
// mating: what a table or a save already holds is drawn as well as it can be,
// but nothing new is made unfit.
std::shared_ptr<Item> newBuiltLightsaber(Game &game, const std::string &crystal, int itemType, std::vector<LightsaberConstruction::Part> parts) {
    auto catalogue = game.services().resource.twoDas.get(kLightsaberPartsTable);
    const auto check = checkLightsaberParts(parts, catalogue.get());
    if (check.refusal || !check.unmated.empty()) {
        warn("No lightsaber is built of these parts: " + (check.refusal ? *check.refusal : check.unmated.front()), LogChannel::Global);
        return nullptr;
    }
    auto upcrystals = game.services().resource.twoDas.get("upcrystals");
    const auto colour = upcrystals ? crystalColourTemplate(*upcrystals, crystal, itemType) : std::nullopt;
    if (!colour) {
        warn("No lightsaber is built around crystal " + crystal + ": upcrystals.2da gives it no colour", LogChannel::Global);
        return nullptr;
    }
    if (!game.services().resource.gffs.get(*colour, ResType::Uti)) {
        warn("No lightsaber is built around crystal " + crystal + ": its colour template " + *colour + " is missing", LogChannel::Global);
        return nullptr;
    }
    auto lightsaber = game.newItemFromBlueprint(*colour);
    lightsaber->constructLightsaberFromColour(std::move(parts), crystal, *colour);
    return lightsaber;
}

// A row with a blank cell for the item type lists no colour for it.
std::optional<std::string> crystalColourTemplate(const TwoDA &upcrystals, const std::string &crystal, int itemType) {
    const auto column = colourTemplateColumn(itemType);
    if (!column) {
        return std::nullopt;
    }
    for (int row = 0; row < upcrystals.getRowCount(); ++row) {
        if (boost::iequals(upcrystals.getString(row, "Template"), crystal)) {
            const auto colour = boost::to_lower_copy(upcrystals.getString(row, *column));
            return colour.empty() ? std::nullopt : std::optional<std::string>(colour);
        }
    }
    return std::nullopt;
}

} // namespace game

} // namespace reone
