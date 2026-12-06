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

// V7E (2026-11-30): the workbench's presentation. Where the objects of the workspace stand and how
// they look, its lights, and the presentation kept as a versioned document. The construction never
// depends on any of it.

#include "reone/game/lightsaberworkbench.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>
#include <stack>

#include <boost/json.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/scene/node/light.h"
#include "reone/scene/node/model.h"

using namespace reone::graphics;
using namespace reone::scene;

namespace reone {

namespace game {

namespace {

constexpr char kPresentationFormat[] = "reone-lightsaber-presentation";
constexpr int kPresentationVersion = 1;

// The views a presentation keeps a lens shift for, by name.
const std::array<int, 5> kPresentedViews {
    LightsaberWorkbench::kBench, LightsaberWorkbench::kDrawer, LightsaberWorkbench::kInternals,
    LightsaberWorkbench::kInspect, LightsaberWorkbench::kConstruct};

std::vector<std::string> point(const std::string &name) {
    return {name + ".x", name + ".y", name + ".z"};
}

boost::json::array toArray(const glm::vec2 &v) {
    return boost::json::array {v.x, v.y};
}

boost::json::array toArray(const glm::vec3 &v) {
    return boost::json::array {v.x, v.y, v.z};
}

boost::json::array toArray(const glm::vec4 &v) {
    return boost::json::array {v.x, v.y, v.z, v.w};
}

std::optional<float> numberOf(const boost::json::value &value) {
    if (value.is_double()) {
        return static_cast<float>(value.as_double());
    }
    if (value.is_int64()) {
        return static_cast<float>(value.as_int64());
    }
    if (value.is_uint64()) {
        return static_cast<float>(value.as_uint64());
    }
    return std::nullopt;
}

// An array of N finite numbers into \p out; whether it was one.
template <int N, typename V>
bool readVector(const boost::json::value &value, V &out) {
    if (!value.is_array() || value.as_array().size() != N) {
        return false;
    }
    V read = out;
    for (int i = 0; i < N; ++i) {
        const auto number = numberOf(value.as_array()[i]);
        if (!number || !std::isfinite(*number)) {
            return false;
        }
        read[i] = *number;
    }
    out = read;
    return true;
}

// A value as a person reads it: numbers to six significant figures, no exponents for the sizes here.
void write(std::ostream &out, const boost::json::value &value) {
    if (value.is_double()) {
        char text[32];
        std::snprintf(text, sizeof(text), "%.6g", value.as_double());
        std::string number(text);
        if (number.find_first_of(".en") == std::string::npos) {
            number += ".0";
        }
        out << number;
    } else if (value.is_array()) {
        out << "[";
        bool first = true;
        for (const auto &item : value.as_array()) {
            out << (first ? "" : ", ");
            first = false;
            write(out, item);
        }
        out << "]";
    } else if (value.is_object()) {
        out << "{";
        bool first = true;
        for (const auto &[key, item] : value.as_object()) {
            out << (first ? "" : ", ") << boost::json::serialize(boost::json::value(key)) << ": ";
            first = false;
            write(out, item);
        }
        out << "}";
    } else {
        out << boost::json::serialize(value);
    }
}

} // namespace

const char *LightsaberWorkbench::presentedName(int object) {
    static const std::array<const char *, kPresentedCount> names {
        "manuscript", "holocron", "cloth", "instruments", "taskLight", "station", "channel", "fixture", "table", "mechanics", "toolA", "toolB", "toolC", "toolD"};
    return object >= 0 && object < kPresentedCount ? names[object] : "";
}

const std::vector<std::pair<std::string, std::vector<std::string>>> &LightsaberWorkbench::presentationSections() {
    static const std::vector<std::pair<std::string, std::vector<std::string>>> sections = [] {
        std::vector<std::pair<std::string, std::vector<std::string>>> result;
        std::vector<std::string> anchors;
        for (const char *name : {"fixture.origin", "internals.crystalPad", "chest.position", "build.coverAt", "env.lampAt", "env.bookAt",
                                 "env.holocronAt", "env.toolsAt", "env.mechanicsAt", "env.toolAAt", "env.toolBAt", "env.toolCAt", "env.toolDAt"}) {
            const auto axes = point(name);
            anchors.insert(anchors.end(), axes.begin(), axes.end());
        }
        anchors.push_back("build.trayScaleX");
        anchors.push_back("build.trayScaleY");
        anchors.push_back("build.coverDrop");
        anchors.push_back("internals.separate");
        anchors.push_back("fixture.hoverClearance");
        anchors.push_back("internals.frameMechanics");
        result.emplace_back("anchors", anchors);
        std::vector<std::string> cameras;
        for (const int view : kPresentedViews) {
            const std::string name = std::string("view.") + viewName(view);
            const auto focus = point(name + ".focus");
            cameras.insert(cameras.end(), focus.begin(), focus.end());
            for (const char *part : {".yaw", ".pitch", ".distance"}) {
                cameras.push_back(name + part);
            }
        }
        for (const char *name : {"camera.fieldOfView", "bench.fit", "bench.fieldOfView", "bench.fitMargin", "bench.headroom", "build.fit",
                                 "build.fieldOfView", "build.fitMargin", "build.turn", "build.tilt", "build.zoom", "internals.fit",
                                 "internals.fieldOfView", "internals.fitMargin", "inspect.margin", "inspect.fieldOfView",
                                 "construct.fieldOfView", "assembly.cameraWide"}) {
            cameras.push_back(name);
        }
        result.emplace_back("cameras", cameras);
        result.emplace_back("lighting", std::vector<std::string> {"light.ambient", "light.hostLights"});
        std::vector<std::string> fog {"light.roomDim", "light.roomDimNear", "light.roomDimFar"};
        const auto colour = point("light.roomDimColor");
        fog.insert(fog.end(), colour.begin(), colour.end());
        result.emplace_back("fog", fog);
        result.emplace_back("shadows", std::vector<std::string> {"env.contactShadows", "env.hiltShadowZ"});
        return result;
    }();
    return sections;
}

// OBJECTS

glm::vec3 LightsaberWorkbench::objectPosition(int object) const {
    const auto &dress = _presentation.dress;
    switch (object) {
    case kPresentManuscript:
        return glm::vec3(_tuning.bookAt.x, _tuning.bookAt.y, dress[object].lift);
    case kPresentHolocron:
        return glm::vec3(_tuning.holocronAt.x, _tuning.holocronAt.y, dress[object].lift);
    case kPresentInstruments:
        return glm::vec3(_tuning.toolsAt.x, _tuning.toolsAt.y, dress[object].lift);
    case kPresentCloth:
        return glm::vec3(_tuning.crystalPad.x, _tuning.crystalPad.y, 0.0f);
    case kPresentTaskLight:
        return _tuning.lampAt;
    case kPresentStation:
        return glm::vec3(_tuning.fixtureOrigin.x, _tuning.fixtureOrigin.y, 0.0f);
    case kPresentChannel:
        return glm::vec3(_tuning.chestPosition.x, _tuning.chestPosition.y, 0.0f);
    case kPresentFixture:
        return _tuning.fixtureOrigin;
    case kPresentMechanics:
        return glm::vec3(_tuning.mechanicsAt.x, _tuning.mechanicsAt.y, 0.0f);
    case kPresentToolA:
    case kPresentToolB:
    case kPresentToolC:
    case kPresentToolD:
        return glm::vec3(_tuning.toolAt[object - kPresentToolA].x, _tuning.toolAt[object - kPresentToolA].y, dress[object].lift);
    default:
        return glm::vec3(0.0f);
    }
}

float LightsaberWorkbench::objectYaw(int object) const {
    switch (object) {
    case kPresentManuscript:
        return _tuning.bookAt.z;
    case kPresentHolocron:
        return _tuning.holocronAt.z;
    case kPresentInstruments:
        return _tuning.toolsAt.z;
    case kPresentTaskLight:
    case kPresentCloth:
        return _presentation.dress[object].yaw;
    case kPresentMechanics:
        return _tuning.mechanicsAt.z;
    case kPresentToolA:
    case kPresentToolB:
    case kPresentToolC:
    case kPresentToolD:
        return _tuning.toolAt[object - kPresentToolA].z;
    default:
        return 0.0f;
    }
}

bool LightsaberWorkbench::objectLifts(int object) {
    return object == kPresentManuscript || object == kPresentHolocron || object == kPresentInstruments || object == kPresentTaskLight ||
           object == kPresentFixture || (object >= kPresentToolA && object <= kPresentToolD);
}

bool LightsaberWorkbench::objectTurns(int object) {
    return object == kPresentManuscript || object == kPresentHolocron || object == kPresentInstruments || object == kPresentTaskLight ||
           object == kPresentCloth || object == kPresentMechanics || (object >= kPresentToolA && object <= kPresentToolD);
}

bool LightsaberWorkbench::objectScales(int object) {
    return object == kPresentManuscript || object == kPresentHolocron || object == kPresentInstruments || object == kPresentTaskLight ||
           (object >= kPresentToolA && object <= kPresentToolD);
}

void LightsaberWorkbench::placeObject(int object, const glm::vec3 &position) {
    auto &dress = _presentation.dress;
    const float lift = std::clamp(position.z, -0.05f, 0.5f);
    switch (object) {
    case kPresentManuscript:
        _tuning.bookAt.x = position.x;
        _tuning.bookAt.y = position.y;
        dress[object].lift = lift;
        break;
    case kPresentHolocron:
        _tuning.holocronAt.x = position.x;
        _tuning.holocronAt.y = position.y;
        dress[object].lift = lift;
        break;
    case kPresentInstruments:
        _tuning.toolsAt.x = position.x;
        _tuning.toolsAt.y = position.y;
        dress[object].lift = lift;
        break;
    case kPresentCloth:
        // the internals, the crystals, their picking and shadows all lie about this anchor
        _tuning.crystalPad.x = position.x;
        _tuning.crystalPad.y = position.y;
        break;
    case kPresentTaskLight:
        _tuning.lampAt = glm::vec3(position.x, position.y, lift);
        break;
    case kPresentStation: {
        // the whole station: the fixture (so the hilt, its supports and the construction's anchors)
        // and the channel (so its parts and their picking); the cover lies about the fixture
        const glm::vec2 by(position.x - _tuning.fixtureOrigin.x, position.y - _tuning.fixtureOrigin.y);
        _tuning.fixtureOrigin += glm::vec3(by, 0.0f);
        _tuning.chestPosition += glm::vec3(by, 0.0f);
        break;
    }
    case kPresentChannel: {
        // the channel's tray and its cover together
        const glm::vec2 by(position.x - _tuning.chestPosition.x, position.y - _tuning.chestPosition.y);
        _tuning.chestPosition += glm::vec3(by, 0.0f);
        _tuning.coverAt += glm::vec3(by, 0.0f);
        break;
    }
    case kPresentMechanics:
        // the mechanism, its picking and where construction gathers it
        _tuning.mechanicsAt.x = position.x;
        _tuning.mechanicsAt.y = position.y;
        break;
    case kPresentToolA:
    case kPresentToolB:
    case kPresentToolC:
    case kPresentToolD:
        _tuning.toolAt[object - kPresentToolA].x = position.x;
        _tuning.toolAt[object - kPresentToolA].y = position.y;
        dress[object].lift = lift;
        break;
    case kPresentFixture: {
        // the fixture about the station: the station's model and the channel's cover stay where they are
        const glm::vec3 by = glm::vec3(position.x, position.y, std::clamp(position.z, 0.02f, 0.4f)) - _tuning.fixtureOrigin;
        _tuning.fixtureOrigin += by;
        _presentation.stationOffset -= glm::vec3(by.x, by.y, 0.0f);
        _tuning.coverAt -= glm::vec3(by.x, by.y, 0.0f);
        break;
    }
    default:
        break;
    }
}

void LightsaberWorkbench::turnObject(int object, float yaw) {
    const float turned = std::remainder(yaw, 360.0f);
    switch (object) {
    case kPresentManuscript:
        _tuning.bookAt.z = turned;
        break;
    case kPresentHolocron:
        _tuning.holocronAt.z = turned;
        break;
    case kPresentInstruments:
        _tuning.toolsAt.z = turned;
        break;
    case kPresentTaskLight:
    case kPresentCloth:
        // the cloth turns the crystals on it with it
        _presentation.dress[object].yaw = turned;
        break;
    case kPresentMechanics:
        _tuning.mechanicsAt.z = turned;
        break;
    case kPresentToolA:
    case kPresentToolB:
    case kPresentToolC:
    case kPresentToolD:
        _tuning.toolAt[object - kPresentToolA].z = turned;
        break;
    default:
        break;
    }
}

int LightsaberWorkbench::setFor(int object) const {
    const int current = envSet();
    const int variant = object >= 0 && object < kPresentedCount ? _presentation.dress[object].variant : -1;
    if (variant < 0 || variant >= static_cast<int>(_envSets.size()) || current < 0) {
        return current;
    }
    const auto &set = _envSets[variant];
    const bool has = object == kPresentTable       ? static_cast<bool>(set.table)
                     : object == kPresentStation   ? static_cast<bool>(set.station)
                     : object == kPresentTaskLight ? static_cast<bool>(set.lamp)
                     : object == kPresentCloth     ? static_cast<bool>(set.cloth)
                     : object == kPresentChannel   ? static_cast<bool>(set.cover)
                     : object == kPresentFixture   ? static_cast<bool>(set.clamps[0])
                                                   : false;
    return has ? variant : current;
}

// LIGHTS

void LightsaberWorkbench::gatherLights() {
    _presentedLights.clear();
    for (int index = 0; index < static_cast<int>(_envSets.size()); ++index) {
        const auto &set = _envSets[index];
        for (const auto &model : {set.room, set.table, set.lamp, set.station, set.cloth, set.cover, set.book, set.holocron, set.tools, set.props}) {
            gatherLightsOf(model, index, false);
        }
    }
    gatherLightsOf(_hostRoom, -1, true);
}

void LightsaberWorkbench::gatherLightsOf(const std::shared_ptr<ModelSceneNode> &model, int set, bool host) {
    {
        if (!model) {
            return;
        }
        std::stack<std::reference_wrapper<const ModelNode>> nodes;
        nodes.push(*model->model().rootNode());
        while (!nodes.empty()) {
            const ModelNode &modelNode = nodes.top();
            nodes.pop();
            if (modelNode.isLight()) {
                if (auto *sceneNode = model->getNodeByName(modelNode.name())) {
                    auto *light = static_cast<LightSceneNode *>(sceneNode);
                    PresentedLight entry;
                    entry.key = model->model().name() + "/" + modelNode.name();
                    entry.node = light;
                    entry.host = host;
                    entry.static_ = modelNode.light()->dynamicType == 1;
                    entry.color = light->color();
                    entry.multiplier = light->multiplier();
                    entry.radius = light->radius();
                    entry.local = light->localTransform();
                    entry.set = set;
                    entry.model = model.get();
                    // each node once (a shared model's lights have one key in two sets: both are applied)
                    if (std::none_of(_presentedLights.begin(), _presentedLights.end(), [light](const auto &other) { return other.node == light; })) {
                        _presentedLights.push_back(entry);
                    }
                }
            }
            for (const auto &child : modelNode.children()) {
                nodes.push(*child);
            }
        }
    }
}

void LightsaberWorkbench::applyLights() {
    for (const auto &entry : _presentedLights) {
        const auto found = _presentation.lights.find(entry.key);
        const LightSetting *setting = found != _presentation.lights.end() ? &found->second : nullptr;
        float multiplier = setting ? (setting->enabled ? setting->multiplier : 0.0f) : entry.multiplier;
        if (entry.host) {
            // K1's own room's lights, made for a room, not for a bench top
            multiplier *= _tuning.hostLights;
        }
        entry.node->setColor(setting ? setting->color : entry.color);
        entry.node->setRadius(setting ? setting->radius : entry.radius);
        entry.node->setMultiplier(multiplier);
        glm::mat4 local = entry.local;
        if (setting) {
            local = glm::translate(glm::mat4(1.0f), setting->offset) * local;
        }
        const bool taskLight = entry.set >= 0 && _envSets[entry.set].lamp.get() == entry.model;
        if (taskLight && !_presentation.taskLightFollows) {
            // the light stays where it was when it was let go of the housing
            const glm::vec4 &at = _presentation.taskLightAt;
            const glm::mat4 stays = glm::translate(glm::mat4(1.0f), glm::vec3(at)) *
                                    glm::rotate(glm::mat4(1.0f), glm::radians(at.w), glm::vec3(0.0f, 0.0f, 1.0f));
            local = glm::inverse(entry.model->localTransform()) * stays * local;
        }
        entry.node->setLocalTransform(local);
    }
}

// PRESETS

LightsaberWorkbench::Tuning LightsaberWorkbench::presentationBaseline(const std::string &layout) {
    const std::string name = layout.empty() ? presentationLayout() : layout;
    const Tuning kept = _tuning;
    const std::string keptName = _layoutName;
    const Presentation keptPresentation = _presentation;
    _tuning = Tuning();
    applyLayout(name);
    Tuning baseline = _tuning;
    _tuning = kept;
    _layoutName = keptName;
    _presentation = keptPresentation;
    return baseline;
}

void LightsaberWorkbench::resetPresentation(const std::string &layout) {
    const std::string name = layout.empty() ? presentationLayout() : layout;
    Tuning baseline = presentationBaseline(name);
    applyLayout(name);
    auto from = tuningFields(baseline);
    auto to = tuningFields(_tuning);
    for (const auto &[section, names] : presentationSections()) {
        for (const auto &name : names) {
            const auto source = std::find_if(from.begin(), from.end(), [&name](const auto &field) { return field.name == name; });
            const auto target = std::find_if(to.begin(), to.end(), [&name](const auto &field) { return field.name == name; });
            if (source == from.end() || target == to.end()) {
                continue;
            }
            if (source->number) {
                *target->number = *source->number;
            } else if (source->count) {
                *target->count = *source->count;
            } else if (source->flag) {
                *target->flag = *source->flag;
            }
        }
    }
    _presentation = layoutPresentation(name);
}

LightsaberWorkbench::Presentation LightsaberWorkbench::layoutPresentation(const std::string &layout) {
    Presentation presentation;
    if (layout == "c3g" || layout == "c3h") {
        // the user's picture shift for the hub (2026-11-30), less across: the workspace is gathered in
        presentation.lensShift[kBench] = glm::vec2(0.03f, -0.0222f);
    }
    if (layout == "c3h") {
        // V7H: the cloth laid a little askew
        presentation.dress[kPresentCloth].yaw = -9.0f;
    }
    return presentation;
}

std::vector<LightsaberWorkbench::ProductionChange> LightsaberWorkbench::productionChanges() {
    std::vector<ProductionChange> changes;
    const Tuning base = presentationBaseline();
    const auto &dress = _presentation.dress;
    const Dress plain;
    auto differs = [](const glm::vec3 &a, const glm::vec3 &b) { return glm::any(glm::greaterThan(glm::abs(a - b), glm::vec3(1e-4f))); };
    auto add = [&changes](std::string what, Production how, std::string detail) {
        changes.push_back(ProductionChange {std::move(what), how, std::move(detail)});
    };
    // V7F (c3w): the integrated worktable's builder names; V7D (c3k): the station set into the table
    const bool worktop = presentationLayout() == "c3w" || presentationLayout() == "c3g" || presentationLayout() == "c3h";
    // V7G's set is make_artificer.py's, with the same names for the plate, channel and strips as V7F's
    const std::string script = presentationLayout() == "c3h"   ? "make_workshop.py (its table is make_artificer.py's)"
                               : presentationLayout() == "c3g" ? "make_artificer.py"
                                                               : "make_worktop.py";
    const std::string table = worktop ? "v7/scripts/" + script + " --v2 table" : "v7/scripts/make_enclave.py --v2 table";
    // where the station's model stands: the fixture's line and the station's offset from it
    if (differs(glm::vec3(base.fixtureOrigin.x, base.fixtureOrigin.y, 0.0f),
                glm::vec3(_tuning.fixtureOrigin.x, _tuning.fixtureOrigin.y, 0.0f) + _presentation.stationOffset)) {
        add("construction station moved", Production::Geometry,
            worktop ? script + " FIX and CHAN: the channel's recess in the plate, the rail's occluder in the bake; then " + table
                    : "the table's cut for the station (make_enclave.py CUT) and its occluder in the bake; then " + table);
        add("construction station moved", Production::LightMap, table);
    }
    if (dress[kPresentStation].scale.x != 1.0f || dress[kPresentStation].scale.y != 1.0f) {
        add("station footprint", Production::Geometry,
            worktop ? script + " build_station or build_clamp: the rail housing's length, or the suspension units' size"
                    : "build_station_v2 (the module's size), the table's CUT to match, its rail and channel recess");
        add("station footprint", Production::LightMap, table);
    }
    // the fixture about the station, the channel about the station
    if (differs(_presentation.stationOffset, glm::vec3(0.0f))) {
        add("hilt fixture moved on the station", Production::Geometry,
            worktop ? script + " FIX: the rail housing's line (and its occluder in the bake)"
                    : "build_station_v2: the rail groove and graduations under the fixture's new line");
    }
    if (differs(base.chestPosition - base.fixtureOrigin, _tuning.chestPosition - _tuning.fixtureOrigin) ||
        differs(base.coverAt + glm::vec3(base.fixtureOrigin.x, base.fixtureOrigin.y, 0.0f) - base.chestPosition,
                _tuning.coverAt + glm::vec3(_tuning.fixtureOrigin.x, _tuning.fixtureOrigin.y, 0.0f) - _tuning.chestPosition)) {
        add("component channel moved", Production::Geometry,
            worktop ? script + " CHAN: the recess in the plate, then " + table
                    : "build_station_v2: the channel's recess (chancut) under its new place");
        if (worktop) {
            add("component channel moved", Production::LightMap, table);
        }
    }
    if (dress[kPresentChannel].scale.x != 1.0f || dress[kPresentChannel].scale.y != 1.0f || base.trayScaleX != _tuning.trayScaleX ||
        base.trayScaleY != _tuning.trayScaleY) {
        add("channel cover or tray size", Production::Geometry,
            worktop ? script + " CHAN_SIZE: the recess and the flush cover (build_cover), then " + table
                    : "build_cover_v2 (the plate and ribs), the station's channel recess to match");
    }
    // the task light: V7D's sits on the table's kerb with its housing in the bake; V7F's strips are let into the plate
    if (differs(base.lampAt, _tuning.lampAt) || dress[kPresentTaskLight].yaw != 0.0f || dress[kPresentTaskLight].scale != glm::vec3(1.0f)) {
        add("task light moved, turned or resized", Production::Geometry,
            worktop ? script + " build_lamp: the strips' place and length in the plate, or the key light rig"
                    : "build_table_v3: the kerb (LAMP_Y, its length); build_lamp_v3: the housing's length L");
        add("task light moved, turned or resized", Production::LightMap, table);
    }
    // what lies on the table carries its own soft shadow: no asset changes
    const std::array<std::pair<int, std::pair<glm::vec3, glm::vec3>>, 4> lying {{
        {kPresentManuscript, {base.bookAt, _tuning.bookAt}},
        {kPresentHolocron, {base.holocronAt, _tuning.holocronAt}},
        {kPresentInstruments, {base.toolsAt, _tuning.toolsAt}},
        {kPresentCloth, {base.crystalPad, _tuning.crystalPad}},
    }};
    for (const auto &[object, places] : lying) {
        if (differs(places.first, places.second) || dress[object].lift != plain.lift || dress[object].scale != plain.scale) {
            add(std::string(presentedName(object)) + " placed", Production::Configuration, "the anchor and dressing in this document");
        }
    }
    if (base.fixtureOrigin.z != _tuning.fixtureOrigin.z) {
        add("hilt axis height", Production::Configuration, "fixture.origin.z; check the clamps' stretch and the construction's clearances");
    }
    for (int object = 0; object < kPresentedCount; ++object) {
        if (dress[object].visible != plain.visible) {
            add(std::string(presentedName(object)) + " hidden", Production::Configuration, "objects." + std::string(presentedName(object)) + ".visible");
        }
        if (dress[object].variant != plain.variant) {
            add(std::string(presentedName(object)) + " variant", Production::Configuration,
                "objects." + std::string(presentedName(object)) + ".variant (both sets are installed models)");
        }
    }
    // cameras, lights, fog, shadows: the document
    auto sectionChanged = [&](const std::string &section) {
        Tuning baseCopy = base;
        auto from = tuningFields(baseCopy);
        auto now = tuningFields(_tuning);
        for (const auto &[name, names] : presentationSections()) {
            if (name != section) {
                continue;
            }
            for (size_t i = 0; i < from.size(); ++i) {
                if (std::find(names.begin(), names.end(), from[i].name) == names.end()) {
                    continue;
                }
                const bool same = from[i].number ? *from[i].number == *now[i].number : from[i].count ? *from[i].count == *now[i].count : *from[i].flag == *now[i].flag;
                if (!same) {
                    return true;
                }
            }
        }
        return false;
    };
    const auto baseShifts = layoutPresentation(presentationLayout()).lensShift;
    bool shifted = false;
    for (size_t view = 0; view < baseShifts.size(); ++view) {
        shifted = shifted || glm::any(glm::greaterThan(glm::abs(_presentation.lensShift[view] - baseShifts[view]), glm::vec2(1e-5f)));
    }
    if (sectionChanged("cameras") || shifted) {
        add("cameras", Production::Configuration, "the cameras section and lensShift");
    }
    if (sectionChanged("fog")) {
        add("room fog", Production::Configuration, "the fog section");
    }
    if (sectionChanged("lighting") || !_presentation.lights.empty() || !_presentation.taskLightFollows) {
        add("lights", Production::Configuration, "the lighting section, lights and taskLight");
        bool staticLight = false;
        for (const auto &[key, light] : _presentation.lights) {
            for (const auto &entry : _presentedLights) {
                staticLight = staticLight || (entry.key == key && entry.static_);
            }
        }
        if (staticLight) {
            add("a light reaching the table changed", Production::LightMap,
                std::string("the table's baked light was made without it: ") + table + " (its lamps in build_table_v3)");
        }
    }
    if (sectionChanged("shadows") || _presentation.shadowIntensity != 1.0f || _presentation.shadowFootprint != 1.0f) {
        add("contact shadows", Production::Configuration, "the shadows and contactShadows sections");
    }
    return changes;
}

std::string LightsaberWorkbench::presentationDocument(const std::string &name) {
    boost::json::array production;
    for (const auto &change : productionChanges()) {
        const char *how = change.how == Production::Configuration ? "configuration" : change.how == Production::Geometry ? "geometry" : "light map";
        production.push_back(boost::json::object {{"what", change.what}, {"needs", how}, {"detail", change.detail}});
    }
    boost::json::object document;
    document["format"] = kPresentationFormat;
    document["version"] = kPresentationVersion;
    document["name"] = name;
    const std::string layout = presentationLayout();
    document["baseline"] = std::string(baselineName(layout)) + " (layout " + layout + ")";
    document["layout"] = layout;
    document["units"] = "metres; angles in degrees; bench frame: +X right, +Y away from the player, +Z up";
    auto tuning = _tuning;
    auto fields = tuningFields(tuning);
    for (const auto &[section, names] : presentationSections()) {
        boost::json::object values;
        for (const auto &field : fields) {
            if (std::find(names.begin(), names.end(), field.name) == names.end()) {
                continue;
            }
            if (field.number) {
                values[field.name] = *field.number;
            } else if (field.count) {
                values[field.name] = *field.count;
            } else if (field.flag) {
                values[field.name] = *field.flag;
            }
        }
        document[section] = std::move(values);
    }
    boost::json::object objects;
    for (int object = 0; object < kPresentedCount; ++object) {
        const auto &dress = _presentation.dress[object];
        objects[presentedName(object)] = boost::json::object {
            {"lift", dress.lift}, {"yaw", dress.yaw}, {"scale", toArray(dress.scale)}, {"visible", dress.visible}, {"variant", dress.variant}};
    }
    document["objects"] = std::move(objects);
    document["station"] = boost::json::object {{"offset", toArray(_presentation.stationOffset)}};
    document["taskLight"] = boost::json::object {{"follows", _presentation.taskLightFollows}, {"at", toArray(_presentation.taskLightAt)}};
    document["contactShadows"] = boost::json::object {{"intensity", _presentation.shadowIntensity}, {"footprint", _presentation.shadowFootprint}};
    boost::json::object shifts;
    for (const int view : kPresentedViews) {
        shifts[viewName(view)] = toArray(_presentation.lensShift[view]);
    }
    document["lensShift"] = std::move(shifts);
    boost::json::object lights;
    for (const auto &[key, light] : _presentation.lights) {
        lights[key] = boost::json::object {
            {"enabled", light.enabled}, {"multiplier", light.multiplier}, {"color", toArray(light.color)}, {"radius", light.radius}, {"offset", toArray(light.offset)}};
    }
    document["lights"] = std::move(lights);
    // read only, never applied: what each change needs to be made permanent
    document["production"] = std::move(production);
    std::ostringstream text;
    // one value to a line, as a person reads it
    text << "{\n";
    bool first = true;
    for (const auto &[key, value] : document) {
        if (!first) {
            text << ",\n";
        }
        first = false;
        text << "  " << boost::json::serialize(boost::json::value(key)) << ": ";
        if (value.is_object() && !value.as_object().empty()) {
            text << "{\n";
            bool firstInner = true;
            for (const auto &[innerKey, innerValue] : value.as_object()) {
                if (!firstInner) {
                    text << ",\n";
                }
                firstInner = false;
                text << "    " << boost::json::serialize(boost::json::value(innerKey)) << ": ";
                write(text, innerValue);
            }
            text << "\n  }";
        } else if (value.is_array() && !value.as_array().empty() && value.as_array().front().is_object()) {
            // a list of records, one to a line
            text << "[\n";
            bool firstInner = true;
            for (const auto &item : value.as_array()) {
                text << (firstInner ? "    " : ",\n    ");
                firstInner = false;
                write(text, item);
            }
            text << "\n  ]";
        } else {
            write(text, value);
        }
    }
    text << "\n}\n";
    return text.str();
}

std::optional<std::string> LightsaberWorkbench::applyPresentationDocument(const std::string &text, std::vector<std::string> &notes) {
    boost::json::value parsed;
    try {
        parsed = boost::json::parse(text);
    } catch (const std::exception &e) {
        return std::string("not a JSON document: ") + e.what();
    }
    if (!parsed.is_object()) {
        return std::string("not a presentation: the document is not an object");
    }
    const auto &document = parsed.as_object();
    const auto format = document.if_contains("format");
    if (!format || !format->is_string() || format->as_string() != kPresentationFormat) {
        return std::string("not a presentation: its format is not ") + kPresentationFormat;
    }
    const auto version = document.if_contains("version");
    const auto versionNumber = version ? numberOf(*version) : std::nullopt;
    if (!versionNumber || *versionNumber < 1.0f || *versionNumber > static_cast<float>(kPresentationVersion)) {
        return std::string("a presentation of a version this build does not read (it reads 1 to ") + std::to_string(kPresentationVersion) + ")";
    }

    // over its baseline (its layout's; V7D's if it names none): what it does not say is as that has it
    std::string layout = "c3k";
    if (const auto named = document.if_contains("layout")) {
        if (named->is_string() && (named->as_string() == "c3k" || named->as_string() == "c3w" || named->as_string() == "c3g" || named->as_string() == "c3h")) {
            layout = std::string(named->as_string());
        } else {
            notes.push_back("layout is not c3k, c3w or c3g: over V7D (c3k)");
        }
    }
    resetPresentation(layout);
    auto fields = tuningFields(_tuning);
    for (const auto &[section, names] : presentationSections()) {
        const auto values = document.if_contains(section);
        if (!values) {
            continue;
        }
        if (!values->is_object()) {
            notes.push_back("section " + section + " is not an object: left as V7D");
            continue;
        }
        for (const auto &[key, value] : values->as_object()) {
            const std::string name(key);
            const auto field = std::find_if(fields.begin(), fields.end(), [&name](const auto &f) { return f.name == name; });
            if (field == fields.end() || std::find(names.begin(), names.end(), name) == names.end()) {
                notes.push_back("unknown " + section + " field " + name + ": skipped");
                continue;
            }
            if (field->flag) {
                if (!value.is_bool()) {
                    notes.push_back(name + " is not true or false: left as V7D");
                    continue;
                }
                *field->flag = value.as_bool();
                continue;
            }
            const auto number = numberOf(value);
            if (!number || !std::isfinite(*number)) {
                notes.push_back(name + " is not a number: left as V7D");
                continue;
            }
            const float clamped = std::clamp(*number, field->low, field->high);
            if (clamped != *number) {
                notes.push_back(name + " out of range, held at " + std::to_string(clamped));
            }
            if (field->count) {
                *field->count = static_cast<int>(std::lround(clamped));
            } else {
                *field->number = clamped;
            }
        }
    }
    if (const auto objects = document.if_contains("objects"); objects && objects->is_object()) {
        for (const auto &[key, value] : objects->as_object()) {
            int object = -1;
            for (int index = 0; index < kPresentedCount; ++index) {
                if (key == presentedName(index)) {
                    object = index;
                }
            }
            if (object < 0 || !value.is_object()) {
                notes.push_back("unknown object " + std::string(key) + ": skipped");
                continue;
            }
            auto &dress = _presentation.dress[object];
            const auto &fieldsOfObject = value.as_object();
            if (const auto lift = fieldsOfObject.if_contains("lift"); lift && numberOf(*lift)) {
                dress.lift = std::clamp(*numberOf(*lift), -0.05f, 0.5f);
            }
            if (const auto yaw = fieldsOfObject.if_contains("yaw"); yaw && numberOf(*yaw)) {
                dress.yaw = std::remainder(*numberOf(*yaw), 360.0f);
            }
            if (const auto scale = fieldsOfObject.if_contains("scale"); scale && !readVector<3>(*scale, dress.scale)) {
                notes.push_back(std::string(key) + ".scale is not three numbers: left as V7D");
            }
            dress.scale = glm::clamp(dress.scale, glm::vec3(0.1f), glm::vec3(4.0f));
            if (const auto visible = fieldsOfObject.if_contains("visible"); visible && visible->is_bool()) {
                dress.visible = visible->as_bool();
            }
            if (const auto variant = fieldsOfObject.if_contains("variant"); variant && numberOf(*variant)) {
                dress.variant = std::clamp(static_cast<int>(std::lround(*numberOf(*variant))), -1, 1);
            }
        }
    }
    if (const auto station = document.if_contains("station"); station && station->is_object()) {
        if (const auto offset = station->as_object().if_contains("offset"); offset && !readVector<3>(*offset, _presentation.stationOffset)) {
            notes.push_back("station.offset is not three numbers: left as V7D");
        }
    }
    if (const auto taskLight = document.if_contains("taskLight"); taskLight && taskLight->is_object()) {
        const auto &object = taskLight->as_object();
        if (const auto follows = object.if_contains("follows"); follows && follows->is_bool()) {
            _presentation.taskLightFollows = follows->as_bool();
        }
        if (const auto at = object.if_contains("at"); at && !readVector<4>(*at, _presentation.taskLightAt)) {
            notes.push_back("taskLight.at is not four numbers: left as V7D");
        }
    }
    if (const auto shadows = document.if_contains("contactShadows"); shadows && shadows->is_object()) {
        const auto &object = shadows->as_object();
        if (const auto intensity = object.if_contains("intensity"); intensity && numberOf(*intensity)) {
            _presentation.shadowIntensity = std::clamp(*numberOf(*intensity), 0.0f, 1.0f);
        }
        if (const auto footprint = object.if_contains("footprint"); footprint && numberOf(*footprint)) {
            _presentation.shadowFootprint = std::clamp(*numberOf(*footprint), 0.25f, 3.0f);
        }
    }
    if (const auto shifts = document.if_contains("lensShift"); shifts && shifts->is_object()) {
        for (const auto &[key, value] : shifts->as_object()) {
            const auto view = std::find_if(kPresentedViews.begin(), kPresentedViews.end(), [&key](int v) { return key == viewName(v); });
            if (view == kPresentedViews.end() || !readVector<2>(value, _presentation.lensShift[*view])) {
                notes.push_back("lensShift." + std::string(key) + " skipped");
            }
        }
    }
    if (const auto lights = document.if_contains("lights"); lights && lights->is_object()) {
        for (const auto &[key, value] : lights->as_object()) {
            if (!value.is_object()) {
                notes.push_back("light " + std::string(key) + " skipped");
                continue;
            }
            LightSetting light;
            const auto &object = value.as_object();
            if (const auto enabled = object.if_contains("enabled"); enabled && enabled->is_bool()) {
                light.enabled = enabled->as_bool();
            }
            if (const auto multiplier = object.if_contains("multiplier"); multiplier && numberOf(*multiplier)) {
                light.multiplier = std::clamp(*numberOf(*multiplier), 0.0f, 8.0f);
            }
            if (const auto radius = object.if_contains("radius"); radius && numberOf(*radius)) {
                light.radius = std::clamp(*numberOf(*radius), 0.01f, 100.0f);
            }
            if (const auto color = object.if_contains("color")) {
                readVector<3>(*color, light.color);
            }
            if (const auto offset = object.if_contains("offset")) {
                readVector<3>(*offset, light.offset);
            }
            if (!_presentedLights.empty() &&
                std::none_of(_presentedLights.begin(), _presentedLights.end(), [&key](const auto &entry) { return entry.key == key; })) {
                notes.push_back("light " + std::string(key) + " is not in this scene: kept, has no effect here");
            }
            _presentation.lights[std::string(key)] = light;
        }
    }
    return std::nullopt;
}

void LightsaberWorkbench::settleView() {
    _viewTo = homeView(_viewName, _shiftTo);
    _view = _viewTo;
    _shiftFrom = _shiftTo;
    _shift = _shiftTo;
    _viewTravelled = 1.0f;
    _fovFrom = 0.0f;
    _fittedSize = _size;
}

} // namespace game

} // namespace reone
