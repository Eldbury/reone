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

#include "reone/game/lightsaberbenchtool.h"

#include <algorithm>
#include <cstdio>
#include <sstream>
#include <utility>

#include <boost/algorithm/string/case_conv.hpp>
#include <boost/algorithm/string/predicate.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <imgui.h>

#include "reone/game/di/services.h"
#include "reone/game/game.h"
#include "reone/game/lightsaberassembly.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/item.h"
#include "reone/game/party.h"
#include "reone/game/types.h"
#include "reone/graphics/context.h"
#include "reone/graphics/di/services.h"
#include "reone/graphics/texture.h"
#include "reone/gui/sceneinitializer.h"
#include "reone/resource/2da.h"
#include "reone/resource/di/services.h"
#include "reone/resource/provider/2das.h"
#include "reone/resource/provider/models.h"
#include "reone/scene/di/services.h"
#include "reone/scene/graphs.h"
#include "reone/scene/node/camera.h"
#include "reone/scene/node/model.h"

using namespace reone::graphics;
using namespace reone::resource;
using namespace reone::scene;

namespace reone {

namespace game {

namespace {

// The preview: a scene of its own, lit by the workbench's light model in its
// room, seen through the light model's camera hook for the lightsaber's type.
constexpr char kPreviewScene[] = "lightsaberbenchtool";
constexpr char kLightModel[] = "upgitem_light";
constexpr char kRoomModel[] = "gui3d_room";
constexpr int kPreviewWidth = 300;
constexpr int kPreviewHeight = 400;
constexpr float kPreviewFieldOfView = 22.726f;
constexpr float kPreviewNear = 0.1f;
constexpr float kPreviewFar = 10000.0f;
// How far one zoom step moves the camera, and how far it may go each way.
constexpr float kZoomStep = 0.05f;
constexpr float kZoomLimit = 0.6f;
// Degrees the preview turns for each pixel the mouse drags it.
constexpr float kTurnPerPixel = 0.5f;

constexpr char kAdapter[] = "adapter";

const ImVec4 kDevelopmentColour {1.0f, 0.8f, 0.2f, 1.0f};
const ImVec4 kRefusalColour {1.0f, 0.4f, 0.4f, 1.0f};
const ImVec4 kReadyColour {0.4f, 1.0f, 0.4f, 1.0f};
const ImVec4 kMisfitColour {0.6f, 0.6f, 0.6f, 1.0f};

std::vector<std::string> words(const std::string &cell) {
    std::vector<std::string> result;
    std::istringstream stream(boost::to_lower_copy(cell));
    for (std::string word; stream >> word;) {
        result.push_back(word);
    }
    return result;
}

std::string joined(const std::vector<std::string> &items) {
    std::string result;
    for (const auto &item : items) {
        result += (result.empty() ? "" : ",") + item;
    }
    return result.empty() ? "-" : result;
}

std::string typeName(int itemType) {
    switch (itemType) {
    case Item::kLightsaberItemType:
        return "long";
    case Item::kShortLightsaberItemType:
        return "short";
    case Item::kDoubleLightsaberItemType:
        return "double";
    default:
        return std::to_string(itemType);
    }
}

} // namespace

LightsaberBenchTool::LightsaberBenchTool(Game &game) :
    _game(game),
    _supply(_unlimited) {
}

LightsaberBenchTool::LightsaberBenchTool(Game &game, LightsaberComponentSupply &supply) :
    _game(game),
    _supply(supply) {
}

LightsaberBenchTool::~LightsaberBenchTool() = default;

std::optional<std::string> LightsaberBenchTool::openNew(int itemType) {
    return open(nullptr, itemType);
}

std::optional<std::string> LightsaberBenchTool::openBuilt(std::shared_ptr<Item> lightsaber) {
    if (!lightsaber || !lightsaber->lightsaberConstruction()) {
        return std::string("no lightsaber built from parts");
    }
    const int itemType = lightsaber->itemType();
    return open(std::move(lightsaber), itemType);
}

// The form is the first of the table of forms for the item type: its
// structural places are what the window offers; a built lightsaber's
// components are laid into them in order, adapters at the joints between.
std::optional<std::string> LightsaberBenchTool::open(std::shared_ptr<Item> lightsaber, int itemType) {
    auto forms = _game.services().resource.twoDas.get(kLightsaberFormsTable);
    std::vector<std::string> structure;
    for (int row = 0; forms && row < forms->getRowCount() && structure.empty(); ++row) {
        const auto itemTypes = words(forms->getString(row, "itemtypes"));
        if (std::find(itemTypes.begin(), itemTypes.end(), std::to_string(itemType)) != itemTypes.end()) {
            structure = words(forms->getString(row, "structure"));
        }
    }
    if (structure.empty()) {
        return std::string(kLightsaberFormsTable) + ".2da has no form for a " + typeName(itemType) + " lightsaber";
    }
    auto leader = _game.party().getLeader();
    if (!leader) {
        return std::string("the party has no leader");
    }
    close();
    _inventory = _game.party().sharedInventoryReceiver(leader);
    _lightsaber = std::move(lightsaber);
    _itemType = itemType;
    _structure = std::move(structure);
    _parts.assign(_structure.size(), "");
    _adapters.assign(_structure.size() - 1, {});
    _fittings.clear();
    _places.clear();
    _grip.clear();
    _gripCount = kLightsaberDefaultStrips;
    _gripPlaced.clear();
    int strips = 0;
    std::vector<float> stripTurns;
    _unplaced.clear();
    _partsChanged = false;
    _crystal.reset();
    _selection = Selection();
    if (_lightsaber) {
        _work.emplace(_game, *_inventory, _supply, _lightsaber);
        int place = -1;
        const auto &components = _work->components();
        const auto &built = _lightsaber->lightsaberConstruction()->parts;
        std::vector<int> placeOf(components.size(), -1);
        for (int index = 0; index < static_cast<int>(components.size()); ++index) {
            const auto &component = components[index];
            const auto category = categoryOf(component);
            if (category == kLightsaberGripCategory) {
                _grip = component;
                ++strips;
                if (index < static_cast<int>(built.size())) {
                    stripTurns.push_back(built[index].turn);
                }
                continue;
            }
            if (category == kLightsaberActivatorCategory) {
                // A fitting on the part it hangs from; one first made on a chamber's side goes
                // where a fitting first fits on that part.
                Fitting fitting;
                fitting.component = component;
                const int host = index < static_cast<int>(built.size()) && built[index].parent ? *built[index].parent : -1;
                fitting.place = host >= 0 && host < index ? placeOf[host] : -1;
                if (index < static_cast<int>(built.size()) && built[index].socket == kLightsaberSurfaceSocket) {
                    fitting.along = built[index].along;
                    fitting.turn = built[index].turn;
                } else {
                    fitting.along = -1.0f;
                }
                _fittings.push_back(std::move(fitting));
                continue;
            }
            // An adapter made to measure is no choice: the joint is made again as it needs.
            if (category == kAdapter && isMadeLightsaberAdapter(component)) {
                continue;
            }
            if (category == kAdapter && place >= 0 && place < static_cast<int>(_adapters.size())) {
                _adapters[place].push_back(component);
                continue;
            }
            auto next = std::find(_structure.begin() + (place + 1), _structure.end(), category);
            if (category == kAdapter || next == _structure.end()) {
                _unplaced.push_back(component);
                continue;
            }
            place = static_cast<int>(next - _structure.begin());
            _parts[place] = component;
            placeOf[index] = place;
        }
        // How many the grip was chosen with, by how far apart its strips stand: some may have
        // been left out round an activator, so their number alone does not say (five left of six
        // were laid again as five, a fifth of a turn apart).
        if (strips > 0) {
            float gap = 360.0f;
            for (size_t a = 0; a < stripTurns.size(); ++a) {
                for (size_t b = a + 1; b < stripTurns.size(); ++b) {
                    float apart = std::fmod(std::abs(stripTurns[a] - stripTurns[b]), 360.0f);
                    apart = apart > 180.0f ? 360.0f - apart : apart;
                    if (apart > 1.0f) {
                        gap = std::min(gap, apart);
                    }
                }
            }
            int count = kLightsaberDefaultStrips;
            for (const int choice : {3, 4, 6, 12}) {
                if (std::abs(360.0f / static_cast<float>(choice) - gap) < 2.0f || (stripTurns.size() < 2 && choice == strips)) {
                    count = choice;
                }
            }
            _gripCount = count;
        }
    } else {
        _work.emplace(_game, *_inventory, _supply, _itemType);
    }
    _setAside.clear();
    resolve();
    _previewStale = true;
    _message.clear();
    return std::nullopt;
}

void LightsaberBenchTool::close() {
    removeShown();
    _previewItem.reset();
    _work.reset();
    _lightsaber.reset();
    _crystal.reset();
    _inventory.reset();
}

void LightsaberBenchTool::resolve() {
    auto &twoDas = _game.services().resource.twoDas;
    _joints = resolveLightsaberJoints(_parts, _adapters, twoDas.get(kLightsaberPartsTable).get(), twoDas.get(kLightsaberSizesTable).get());
    // Each fitting where it is, or, where its part changed under it, the spot nearest that still
    // holds it; failing that, where it first fits; failing that, it waits with nowhere to go.
    for (int index = 0; index < static_cast<int>(_fittings.size()); ++index) {
        auto &fitting = _fittings[index];
        const auto spot = fitting.place >= 0 && fitting.along >= 0.0f ? freeSpot(index, fitting.place, fitting.along, fitting.turn) : std::nullopt;
        if (spot) {
            fitting.along = spot->along;
            fitting.turn = spot->turn;
        } else if (!findFirstSpot(index)) {
            fitting.place = -1;
        }
    }
    placeGrip();
    // The fittings go in after the part each is on, each part's from its lower end up.
    std::vector<std::string> components;
    _places.clear();
    size_t place = 0;
    for (const auto &component : _joints.components) {
        components.push_back(component);
        while (place < _parts.size() && _parts[place].empty()) {
            ++place;
        }
        if (place < _parts.size() && component == _parts[place]) {
            std::vector<const Fitting *> on;
            for (const auto &fitting : _fittings) {
                if (fitting.place == static_cast<int>(place)) {
                    on.push_back(&fitting);
                }
            }
            std::stable_sort(on.begin(), on.end(), [](const Fitting *a, const Fitting *b) { return a->along < b->along; });
            const int host = static_cast<int>(components.size()) - 1;
            for (const auto *fitting : on) {
                components.push_back(fitting->component);
                _places.push_back(LightsaberFittingPlace {host, fitting->along, fitting->turn});
            }
            for (const auto &strip : _gripPlaced) {
                if (strip.place == static_cast<int>(place)) {
                    components.push_back(strip.component);
                    _places.push_back(LightsaberFittingPlace {host, strip.along, strip.turn});
                }
            }
            ++place;
        }
    }
    _joints.components = std::move(components);
    for (int joint = 0; joint < static_cast<int>(_joints.joints.size()); ++joint) {
        const auto &setAside = _joints.joints[joint].setAside;
        for (const auto &adapter : setAside) {
            _setAside.emplace_back(joint, adapter);
        }
        if (!setAside.empty()) {
            _adapters[joint].clear();
        }
    }
}

std::vector<std::pair<int, std::string>> LightsaberBenchTool::takeSetAside() {
    return std::exchange(_setAside, {});
}

void LightsaberBenchTool::apply() {
    resolve();
    if (_partsChanged) {
        _work->setComponents(_joints.components);
        _work->setPlaces(_places);
    }
    _work->setCrystal(_crystal);
    _previewStale = true;
}

std::optional<std::string> LightsaberBenchTool::setPart(int place, const std::string &component) {
    if (!isOpen() || place < 0 || place >= static_cast<int>(_parts.size())) {
        return std::string("no such place");
    }
    const auto lower = boost::to_lower_copy(component);
    if (categoryOf(lower) != _structure[place]) {
        return "component " + lower + " is no " + _structure[place];
    }
    _parts[place] = lower;
    _partsChanged = true;
    apply();
    return std::nullopt;
}

void LightsaberBenchTool::placeGrip() {
    _gripPlaced.clear();
    if (_grip.empty()) {
        return;
    }
    auto catalogue = _game.services().resource.twoDas.get(kLightsaberPartsTable);
    const auto type = lightsaberFittingType(_grip, catalogue.get());
    const auto body = std::find(_structure.begin(), _structure.end(), std::string("body"));
    if (!type || !type->grip() || body == _structure.end()) {
        return;
    }
    const int place = static_cast<int>(body - _structure.begin());
    if (_parts[place].empty()) {
        return;
    }
    // The longest plain stretch of the body that holds it; its middle.
    std::optional<LightsaberLanding> best;
    for (const auto &landing : lightsaberLandings(_parts[place], catalogue.get())) {
        if (landing.z1 - landing.z0 >= type->reach() - 1e-6f && (!best || landing.z1 - landing.z0 > best->z1 - best->z0)) {
            best = landing;
        }
    }
    if (!best) {
        return;
    }
    const float along = (best->z0 + best->z1) * 0.5f;
    if (type->wrap()) {
        _gripPlaced.push_back(Fitting {_grip, place, along, 0.0f});
        return;
    }
    // Strips evenly round, the first facing the player; turned on, a little at a time, to where
    // no fitting on the body is in a strip's way, if there is such a turn.
    const float step = 360.0f / static_cast<float>(_gripCount);
    auto clear = [&](float first) {
        for (const auto &fitting : _fittings) {
            const auto other = fitting.place == place ? lightsaberFittingType(fitting.component, catalogue.get()) : std::nullopt;
            for (int strip = 0; other && strip < _gripCount; ++strip) {
                if (lightsaberFittingsClash(*type, along, first + step * static_cast<float>(strip), *other, fitting.along, fitting.turn, best->radius)) {
                    return false;
                }
            }
        }
        return true;
    };
    float first = lightsaberFlatTurn(kLightsaberFacingFlat);
    for (float turned = 0.0f; turned < step; turned += 30.0f) {
        if (clear(lightsaberFlatTurn(kLightsaberFacingFlat) + turned)) {
            first = lightsaberFlatTurn(kLightsaberFacingFlat) + turned;
            break;
        }
    }
    // Where no turn clears the fittings, the strips under them are left out: the grip goes on
    // round an activator (2026-11-28: it went on whole, and the hilt could not be built).
    for (int strip = 0; strip < _gripCount; ++strip) {
        const float turn = std::fmod(first + step * static_cast<float>(strip), 360.0f);
        bool blocked = false;
        for (const auto &fitting : _fittings) {
            const auto other = fitting.place == place ? lightsaberFittingType(fitting.component, catalogue.get()) : std::nullopt;
            blocked = blocked || (other && lightsaberFittingsClash(*type, along, turn, *other, fitting.along, fitting.turn, best->radius));
        }
        if (!blocked) {
            _gripPlaced.push_back(Fitting {_grip, place, along, turn});
        }
    }
}

std::optional<std::string> LightsaberBenchTool::setGrip(const std::string &component) {
    if (!isOpen()) {
        return std::string("the bench is not open");
    }
    const auto lower = boost::to_lower_copy(component);
    auto catalogue = _game.services().resource.twoDas.get(kLightsaberPartsTable);
    const auto type = lightsaberFittingType(lower, catalogue.get());
    if (categoryOf(lower) != kLightsaberGripCategory || !type || !type->grip()) {
        return "component " + lower + " is no grip";
    }
    _grip = lower;
    _partsChanged = true;
    apply();
    return std::nullopt;
}

std::optional<std::string> LightsaberBenchTool::setGripCount(int count) {
    if (!isOpen()) {
        return std::string("the bench is not open");
    }
    // on the body's twelve flats, evenly: three, four, six or twelve
    if (count < kLightsaberMinStrips || count > kLightsaberMaxStrips || 12 % count != 0) {
        return std::string("a grip has 3, 4, 6 or 12 strips: they stand evenly on the body's twelve flats");
    }
    _gripCount = count;
    _partsChanged = true;
    apply();
    return std::nullopt;
}

std::optional<std::string> LightsaberBenchTool::clearGrip() {
    if (!isOpen()) {
        return std::string("the bench is not open");
    }
    _grip.clear();
    _partsChanged = true;
    apply();
    return std::nullopt;
}

std::optional<LightsaberSpot> LightsaberBenchTool::freeSpot(int index, int place, float along, float turn) const {
    if (index < 0 || index >= static_cast<int>(_fittings.size()) || place < 0 || place >= static_cast<int>(_parts.size()) || _parts[place].empty()) {
        return std::nullopt;
    }
    auto catalogue = _game.services().resource.twoDas.get(kLightsaberPartsTable);
    const auto type = lightsaberFittingType(_fittings[index].component, catalogue.get());
    if (!type) {
        return std::nullopt;
    }
    const auto spot = snapLightsaberFitting(*type, lightsaberLandings(_parts[place], catalogue.get()), along, turn);
    if (!spot) {
        return std::nullopt;
    }
    for (int other = 0; other < static_cast<int>(_fittings.size()); ++other) {
        const auto &fitting = _fittings[other];
        if (other == index || fitting.place != place) {
            continue;
        }
        const auto otherType = lightsaberFittingType(fitting.component, catalogue.get());
        if (otherType && lightsaberFittingsClash(*type, spot->along, spot->turn, *otherType, fitting.along, fitting.turn, spot->landing.radius)) {
            return std::nullopt;
        }
    }
    return spot;
}

bool LightsaberBenchTool::findFirstSpot(int index) {
    if (index < 0 || index >= static_cast<int>(_fittings.size())) {
        return false;
    }
    auto catalogue = _game.services().resource.twoDas.get(kLightsaberPartsTable);
    // The places: the chamber first, then the body, the emitter, the pommel, then any other.
    std::vector<int> places;
    for (const char *category : {"chamber", "body", "emitter", "pommel"}) {
        for (int place = 0; place < static_cast<int>(_structure.size()); ++place) {
            if (_structure[place] == category) {
                places.push_back(place);
            }
        }
    }
    for (int place = 0; place < static_cast<int>(_structure.size()); ++place) {
        if (std::find(places.begin(), places.end(), place) == places.end()) {
            places.push_back(place);
        }
    }
    // The seats from straight up round either way, towards the player first (2026-11-29, the user:
    // a plate "is always on an angle": it went on the flat facing the player, 45 degrees round).
    std::vector<float> turns {kLightsaberTopTurn};
    for (int step = 1; step <= 12; ++step) {
        turns.push_back(std::fmod(kLightsaberTopTurn + 15.0f * static_cast<float>(step), 360.0f));
        if (step < 12) {
            turns.push_back(std::fmod(kLightsaberTopTurn - 15.0f * static_cast<float>(step) + 360.0f, 360.0f));
        }
    }
    for (const int place : places) {
        if (_parts[place].empty()) {
            continue;
        }
        // Its landings from the middle of the part out; on each, from its middle.
        auto landings = lightsaberLandings(_parts[place], catalogue.get());
        if (landings.empty()) {
            continue;
        }
        float low = landings.front().z0;
        float high = landings.front().z1;
        for (const auto &landing : landings) {
            low = std::min(low, landing.z0);
            high = std::max(high, landing.z1);
        }
        const float middle = (low + high) * 0.5f;
        std::stable_sort(landings.begin(), landings.end(), [middle](const LightsaberLanding &a, const LightsaberLanding &b) {
            return std::abs((a.z0 + a.z1) * 0.5f - middle) < std::abs((b.z0 + b.z1) * 0.5f - middle);
        });
        for (const auto &landing : landings) {
            for (const float turn : turns) {
                const auto spot = freeSpot(index, place, (landing.z0 + landing.z1) * 0.5f, turn);
                if (spot && spot->landing.z0 == landing.z0) {
                    auto &fitting = _fittings[index];
                    fitting.place = place;
                    fitting.along = spot->along;
                    fitting.turn = spot->turn;
                    return true;
                }
            }
        }
    }
    return false;
}

std::optional<std::string> LightsaberBenchTool::addFitting(const std::string &component) {
    if (!isOpen()) {
        return std::string("the bench is not open");
    }
    const auto lower = boost::to_lower_copy(component);
    if (categoryOf(lower) != kLightsaberActivatorCategory) {
        return "component " + lower + " is no activator";
    }
    auto catalogue = _game.services().resource.twoDas.get(kLightsaberPartsTable);
    const auto type = lightsaberFittingType(lower, catalogue.get());
    if (!type) {
        return "activator " + lower + " is no fitting " + kLightsaberPartsTable + ".2da describes";
    }
    const auto before = _fittings;
    int index = -1;
    int buttons = 0;
    for (int other = 0; other < static_cast<int>(_fittings.size()); ++other) {
        const auto otherType = lightsaberFittingType(_fittings[other].component, catalogue.get());
        if (type->plate() && (!otherType || otherType->plate())) {
            index = other; // a plate in place of the plate there, where it was if it fits there
        }
        buttons += otherType && otherType->button() ? 1 : 0;
    }
    if (type->button() && buttons >= kLightsaberMaxButtons) {
        return std::string("the hilt has two buttons already: take one off first");
    }
    if (index < 0) {
        _fittings.push_back(Fitting {lower});
        index = static_cast<int>(_fittings.size()) - 1;
    } else {
        _fittings[index].component = lower;
    }
    auto &fitting = _fittings[index];
    const auto spot = fitting.place >= 0 && fitting.along >= 0.0f ? freeSpot(index, fitting.place, fitting.along, fitting.turn) : std::nullopt;
    if (spot) {
        fitting.along = spot->along;
        fitting.turn = spot->turn;
    } else if (!findFirstSpot(index)) {
        _fittings = before;
        return "there is no room on the hilt for " + lower;
    }
    _partsChanged = true;
    apply();
    return std::nullopt;
}

std::optional<std::string> LightsaberBenchTool::placeFitting(int index, int place, float along, float turn) {
    if (!isOpen() || index < 0 || index >= static_cast<int>(_fittings.size())) {
        return std::string("no such fitting");
    }
    if (place < 0 || place >= static_cast<int>(_parts.size()) || _parts[place].empty()) {
        return std::string("there is no part there");
    }
    auto &fitting = _fittings[index];
    const auto spot = freeSpot(index, place, along, turn);
    if (!spot) {
        auto catalogue = _game.services().resource.twoDas.get(kLightsaberPartsTable);
        const auto type = lightsaberFittingType(fitting.component, catalogue.get());
        if (!type || !snapLightsaberFitting(*type, lightsaberLandings(_parts[place], catalogue.get()), along, turn)) {
            return "there is no plain stretch of " + _parts[place] + " long enough for " + fitting.component;
        }
        return fitting.component + " would be in the way of another fitting there";
    }
    fitting.place = place;
    fitting.along = spot->along;
    fitting.turn = spot->turn;
    _partsChanged = true;
    apply();
    return std::nullopt;
}

std::optional<std::string> LightsaberBenchTool::removeFitting(int index) {
    if (!isOpen()) {
        return std::string("the bench is not open");
    }
    if (index < 0) {
        _fittings.clear();
    } else if (index < static_cast<int>(_fittings.size())) {
        _fittings.erase(_fittings.begin() + index);
    } else {
        return std::string("no such fitting");
    }
    _partsChanged = true;
    apply();
    return std::nullopt;
}

std::optional<std::string> LightsaberBenchTool::clearPart(int place) {
    if (!isOpen() || place < 0 || place >= static_cast<int>(_parts.size())) {
        return std::string("no such place");
    }
    _parts[place].clear();
    _partsChanged = true;
    apply();
    return std::nullopt;
}

std::optional<std::string> LightsaberBenchTool::addAdapter(int joint, const std::string &component) {
    if (!isOpen() || joint < 0 || joint >= static_cast<int>(_adapters.size())) {
        return std::string("no such joint");
    }
    const auto lower = boost::to_lower_copy(component);
    if (categoryOf(lower) != kAdapter) {
        return "component " + lower + " is no adapter";
    }
    _adapters[joint].push_back(lower);
    _partsChanged = true;
    apply();
    return std::nullopt;
}

std::optional<std::string> LightsaberBenchTool::removeAdapter(int joint, int index) {
    if (!isOpen() || joint < 0 || joint >= static_cast<int>(_adapters.size()) ||
        index < 0 || index >= static_cast<int>(_adapters[joint].size())) {
        return std::string("no such adapter");
    }
    _adapters[joint].erase(_adapters[joint].begin() + index);
    _partsChanged = true;
    apply();
    return std::nullopt;
}

std::optional<std::string> LightsaberBenchTool::setCrystal(const std::string &tag) {
    if (!isOpen()) {
        return std::string("not open");
    }
    for (const auto &crystal : crystalsCarried()) {
        if (boost::iequals(crystal->tag(), tag)) {
            _crystal = crystal;
            apply();
            return std::nullopt;
        }
    }
    return "the party carries no crystal " + tag + " that colours a " + typeName(_itemType) + " lightsaber";
}

void LightsaberBenchTool::clearCrystal() {
    if (isOpen()) {
        _crystal.reset();
        apply();
    }
}

std::optional<std::string> LightsaberBenchTool::refusal() const {
    return isOpen() ? _work->refusal() : std::nullopt;
}

std::shared_ptr<Item> LightsaberBenchTool::preview() const {
    return isOpen() ? _work->preview() : nullptr;
}

std::shared_ptr<Item> LightsaberBenchTool::designPreview() const {
    return isOpen() ? _work->designPreview() : nullptr;
}

std::optional<std::string> LightsaberBenchTool::assemble() {
    if (!isOpen()) {
        return std::string("not open");
    }
    if (auto refusal = _work->refusal()) {
        _message = "Refused: " + *refusal;
        return refusal;
    }
    auto lightsaber = _work->commit();
    if (!lightsaber) {
        _message = "Refused";
        return std::string("refused");
    }
    open(lightsaber, lightsaber->itemType());
    _message = "Assembled " + lightsaber->tag() + " " + lightsaber->lightsaberConstruction()->identity;
    return std::nullopt;
}

void LightsaberBenchTool::turn(float yaw, float pitch) {
    _yaw = std::fmod(_yaw + yaw, 360.0f);
    _pitch = std::clamp(_pitch + pitch, -90.0f, 90.0f);
    placeShown();
}

void LightsaberBenchTool::zoom(float steps) {
    _zoom = std::clamp(_zoom - steps * kZoomStep, -kZoomLimit, kZoomLimit);
    placeShown();
}

void LightsaberBenchTool::setLit(bool lit) {
    _lit = lit;
    _previewStale = true;
}

std::string LightsaberBenchTool::categoryOf(const std::string &component) const {
    auto catalogue = _game.services().resource.twoDas.get(kLightsaberPartsTable);
    if (isMadeLightsaberAdapter(component)) {
        return kAdapter;
    }
    for (int row = 0; catalogue && row < catalogue->getRowCount(); ++row) {
        if (boost::iequals(catalogue->getString(row, "model"), component)) {
            return boost::to_lower_copy(catalogue->getString(row, "category"));
        }
    }
    return "";
}

std::vector<std::string> LightsaberBenchTool::componentsOf(const std::string &category) const {
    std::vector<std::string> result;
    auto catalogue = _game.services().resource.twoDas.get(kLightsaberPartsTable);
    // A body that is itself a grip (the leather-wound one: its "fitting" cell says gripbody) is
    // kept with the grips, and chosen there takes the body's place.
    for (int row = 0; catalogue && row < catalogue->getRowCount(); ++row) {
        const bool gripBody = boost::iequals(catalogue->getString(row, "category"), "body") && boost::iequals(catalogue->getString(row, "fitting"), "gripbody");
        const bool listed = gripBody ? category == kLightsaberGripCategory : boost::iequals(catalogue->getString(row, "category"), category);
        if (listed) {
            result.push_back(boost::to_lower_copy(catalogue->getString(row, "model")));
        }
    }
    return result;
}

std::vector<std::shared_ptr<Item>> LightsaberBenchTool::crystalsCarried() const {
    std::vector<std::shared_ptr<Item>> result;
    auto upcrystals = _game.services().resource.twoDas.get("upcrystals");
    if (!_inventory || !upcrystals) {
        return result;
    }
    for (const auto &item : _inventory->items()) {
        if (crystalColourTemplate(*upcrystals, item->tag(), _itemType)) {
            result.push_back(item);
        }
    }
    return result;
}

// Only the joints touching the component count: the rest of the hilt may
// still be unfinished.
std::optional<std::string> LightsaberBenchTool::misfit(const std::vector<std::string> &components, const std::string &component) const {
    auto catalogue = _game.services().resource.twoDas.get(kLightsaberPartsTable);
    const auto check = checkLightsaberParts(lightsaberStack(components, catalogue.get()), catalogue.get());
    if (check.refusal) {
        return check.refusal;
    }
    for (const auto &unmated : check.unmated) {
        if (unmated.find(component) != std::string::npos) {
            return unmated;
        }
    }
    return std::nullopt;
}

// A part is told unfit only where no joint can be made with it: a joint that
// needs an adapter is made to measure.
std::optional<std::string> LightsaberBenchTool::partMisfit(int place, const std::string &component) const {
    auto parts = _parts;
    parts[place] = component;
    auto &twoDas = _game.services().resource.twoDas;
    const auto trial = resolveLightsaberJoints(parts, _adapters, twoDas.get(kLightsaberPartsTable).get(), twoDas.get(kLightsaberSizesTable).get());
    for (const int joint : {place - 1, place}) {
        if (joint >= 0 && joint < static_cast<int>(trial.joints.size()) && trial.joints[joint].problem) {
            return trial.joints[joint].problem;
        }
    }
    return std::nullopt;
}

std::optional<std::string> LightsaberBenchTool::adapterMisfit(int joint, const std::string &component) const {
    auto adapters = _adapters;
    adapters[joint].push_back(component);
    std::vector<std::string> stack;
    for (size_t i = 0; i < _parts.size(); ++i) {
        if (!_parts[i].empty()) {
            stack.push_back(_parts[i]);
        }
        if (i < adapters.size()) {
            stack.insert(stack.end(), adapters[i].begin(), adapters[i].end());
        }
    }
    return misfit(stack, component);
}

std::string LightsaberBenchTool::describe() const {
    if (!isOpen()) {
        return "closed";
    }
    std::string result = (_lightsaber ? "built " + _lightsaber->tag() + " " + _lightsaber->lightsaberConstruction()->identity : "new " + typeName(_itemType)) +
                         " | parts " + joined(_partsChanged ? components() : _work->components()) +
                         " | crystal " + (_crystal ? _crystal->tag() + " (to install)" : _lightsaber ? _lightsaber->lightsaberConstruction()->crystal + " (installed)" : "-");
    const auto refusal = _work->refusal();
    char view[96];
    std::snprintf(view, sizeof(view), " | view turn %.0f tilt %.0f zoom %.2f %s", _yaw, _pitch, _zoom, _lit ? "lit" : "unlit");
    return result + " | " + (refusal ? "refused: " + *refusal : "ready") + view;
}

std::string LightsaberBenchTool::runCommand(const std::vector<std::string> &args) {
    auto told = [this](const std::optional<std::string> &failure) {
        return (failure ? "failed: " + *failure : std::string("done")) + " | " + describe();
    };
    const std::string verb = args.empty() ? "" : args[0];
    auto number = [&args](size_t index) {
        return index < args.size() ? std::atoi(args[index].c_str()) : 0;
    };
    if (verb == "new") {
        const bool shortType = args.size() > 1 && args[1] == "short";
        return told(openNew(shortType ? Item::kShortLightsaberItemType : Item::kLightsaberItemType));
    }
    if (verb == "right" || verb == "left") {
        auto leader = _game.party().getLeader();
        auto item = leader ? leader->getEquippedItem(verb == "left" ? InventorySlots::leftWeapon : InventorySlots::rightWeapon) : nullptr;
        return told(openBuilt(item));
    }
    if (!isOpen() && verb != "status") {
        return "failed: not open; open it with new long|short, or right|left";
    }
    if (verb == "part" && args.size() > 2) {
        // A place is named by its number or by its category.
        int place = -1;
        for (size_t i = 0; i < _structure.size() && place < 0; ++i) {
            if (_structure[i] == args[1]) {
                place = static_cast<int>(i);
            }
        }
        return told(setPart(place >= 0 ? place : number(1), args[2]));
    }
    if (verb == "adapter" && args.size() > 2) {
        return told(addAdapter(number(1), args[2]));
    }
    if (verb == "unadapter" && args.size() > 2) {
        return told(removeAdapter(number(1), number(2)));
    }
    if (verb == "crystal" && args.size() > 1) {
        return told(setCrystal(args[1]));
    }
    if (verb == "assemble") {
        return told(assemble());
    }
    if (verb == "cancel") {
        close();
        return "cancelled, nothing changed";
    }
    if (verb == "turn" && args.size() > 2) {
        turn(static_cast<float>(std::atof(args[1].c_str())), static_cast<float>(std::atof(args[2].c_str())));
        return told(std::nullopt);
    }
    if (verb == "zoom" && args.size() > 1) {
        zoom(static_cast<float>(std::atof(args[1].c_str())));
        return told(std::nullopt);
    }
    if (verb == "lit" && args.size() > 1) {
        setLit(args[1] != "0");
        return told(std::nullopt);
    }
    if (verb == "status") {
        return describe();
    }
    return "usage: new long|short | right|left | part <category|place> <component> | adapter <joint> <component> | "
           "unadapter <joint> <index> | crystal <tag> | assemble | cancel | turn <yaw> <pitch> | zoom <steps> | lit 0|1 | status";
}

// PREVIEW

void LightsaberBenchTool::buildPreviewScene() {
    auto &services = _game.services();
    auto &graphs = services.scene.graphs;
    graphs.reset(kPreviewScene);
    auto &graph = graphs.get(kPreviewScene);
    auto lightModel = services.resource.models.get(kLightModel);
    auto roomModel = services.resource.models.get(kRoomModel);
    _light = lightModel ? graph.newModel(lightModel, ModelUsage::GUI) : nullptr;
    auto light = _light;
    gui::SceneInitializer initializer {graph};
    initializer.aspect(kPreviewWidth / static_cast<float>(kPreviewHeight))
        .depth(kPreviewNear, kPreviewFar)
        .perspective(glm::radians(kPreviewFieldOfView))
        .room(roomModel ? graph.newModel(roomModel, ModelUsage::Room) : nullptr);
    if (light) {
        initializer.modelSupplier([light](ISceneGraph &) { return light; });
    }
    initializer.invoke();
}

// The preview shows what the work would make. A new lightsaber with no
// crystal yet shows its hilt, unlit, on the model of the first colour for its
// type: its blade is still unknown.
void LightsaberBenchTool::refreshPreview() {
    if (!_light) {
        buildPreviewScene();
    }
    auto &graph = _game.services().scene.graphs.get(kPreviewScene);
    removeShown();
    _previewItem = _work->preview();
    bool lit = _lit;
    if (!_previewItem && !_lightsaber) {
        auto upcrystals = _game.services().resource.twoDas.get("upcrystals");
        for (int row = 0; upcrystals && row < upcrystals->getRowCount() && !_previewItem; ++row) {
            const auto crystal = boost::to_lower_copy(upcrystals->getString(row, "Template"));
            if (const auto colour = crystalColourTemplate(*upcrystals, crystal, _itemType)) {
                auto item = _game.newPresentationItem();
                if (item->loadFromBlueprint(*colour)) {
                    item->constructLightsaber(lightsaberStack(components(), _game.services().resource.twoDas.get(kLightsaberPartsTable).get(), _places), crystal);
                    _previewItem = item;
                }
            }
        }
        lit = false;
    }
    auto model = _previewItem ? _previewItem->model() : nullptr;
    if (!model) {
        return;
    }
    _shown = graph.newModel(model, ModelUsage::GUI);
    const auto suffix = std::to_string(_itemType);
    if (_light) {
        auto &camera = graph.camera()->get();
        _light->detach(camera);
        _light->attach(_light->getNodeByName("camerahook" + suffix) ? "camerahook" + suffix : "camerahook", camera);
    }
    if (_light && _light->getNodeByName("rotatehook" + suffix)) {
        _light->attach("rotatehook" + suffix, *_shown);
    } else {
        graph.addRoot(_shown);
    }
    _shown->playAnimation(lit ? "powered" : "off", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
    placeShown();
}

// The lightsaber shown hangs from the light model's rotate hook, or stands in
// the scene by itself; either way it goes.
void LightsaberBenchTool::removeShown() {
    if (!_shown) {
        return;
    }
    if (_light) {
        _light->detach(*_shown);
    }
    _game.services().scene.graphs.get(kPreviewScene).removeRoot(*_shown);
    _shown.reset();
}

// The lightsaber turns about its blade and tilts across it; the camera moves
// along its own line of sight.
void LightsaberBenchTool::placeShown() {
    if (_shown) {
        _shown->setLocalTransform(
            glm::rotate(glm::mat4(1.0f), glm::radians(_pitch), glm::vec3(1.0f, 0.0f, 0.0f)) *
            glm::rotate(glm::mat4(1.0f), glm::radians(_yaw), glm::vec3(0.0f, 0.0f, 1.0f)));
    }
    if (_light) {
        auto &graph = _game.services().scene.graphs.get(kPreviewScene);
        if (auto camera = graph.camera()) {
            camera->get().setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, _zoom)));
        }
    }
}

void LightsaberBenchTool::renderPreview() {
    if (!isOpen() || !_light) {
        return;
    }
    auto &graph = _game.services().scene.graphs.get(kPreviewScene);
    _game.services().graphics.context.withBlendMode(BlendMode::None, [this, &graph]() {
        _previewTexture = &graph.render({kPreviewWidth, kPreviewHeight});
    });
}

// WINDOW

void LightsaberBenchTool::update(float dt) {
    if (!isOpen()) {
        return;
    }
    if (_previewStale) {
        refreshPreview();
        _previewStale = false;
    }
    if (_light) {
        _game.services().scene.graphs.get(kPreviewScene).update(dt);
    }
    ImGui::SetNextWindowPos(ImVec2(20.0f, 20.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(1240.0f, 680.0f), ImGuiCond_FirstUseEver);
    bool open = true;
    if (ImGui::Begin("Lightsaber construction - development tool", &open)) {
        ImGui::TextColored(kDevelopmentColour, "DEVELOPMENT ONLY. Every component is available without limit; crystals come from the party.");
        ImGui::TextUnformatted((_lightsaber ? "Changing " + _lightsaber->tag() + " (" + _lightsaber->lightsaberConstruction()->identity + ")"
                                            : "New " + typeName(_itemType) + " lightsaber")
                                   .c_str());
        drawStatus();
        if (isOpen() && ImGui::BeginTable("bench", 3, ImGuiTableFlags_BordersInnerV)) {
            ImGui::TableSetupColumn("Assembly", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Preview", ImGuiTableColumnFlags_WidthFixed, static_cast<float>(kPreviewWidth));
            ImGui::TableSetupColumn("Choices", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableHeadersRow();
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            drawAssembly();
            ImGui::TableSetColumnIndex(1);
            drawPreview();
            ImGui::TableSetColumnIndex(2);
            drawChoices();
            ImGui::EndTable();
        }
    }
    ImGui::End();
    if (!open) {
        close();
    }
}

void LightsaberBenchTool::drawStatus() {
    if (!isOpen()) {
        return;
    }
    const auto refusal = _work->refusal();
    ImGui::BeginDisabled(refusal.has_value());
    if (ImGui::Button("Assemble")) {
        assemble();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) {
        close();
        return;
    }
    ImGui::SameLine();
    if (refusal) {
        ImGui::TextColored(kRefusalColour, "Cannot assemble: %s", refusal->c_str());
    } else {
        ImGui::TextColored(kReadyColour, "Ready to assemble.");
    }
    if (!_message.empty()) {
        ImGui::TextUnformatted(_message.c_str());
    }
}

void LightsaberBenchTool::drawAssembly() {
    if (!isOpen()) {
        return;
    }
    auto row = [this](const std::string &label, Selection::Kind kind, int index) {
        const bool selected = _selection.kind == kind && _selection.index == index;
        if (ImGui::Selectable((label + "##" + std::to_string(static_cast<int>(kind)) + "_" + std::to_string(index)).c_str(), selected)) {
            _selection = Selection {kind, index};
        }
    };
    for (size_t place = 0; place < _parts.size(); ++place) {
        row(_structure[place] + ": " + (_parts[place].empty() ? "(none)" : _parts[place]), Selection::Kind::Place, static_cast<int>(place));
        if (place < _adapters.size()) {
            for (size_t i = 0; i < _adapters[place].size(); ++i) {
                ImGui::TextUnformatted(("    adapter: " + _adapters[place][i]).c_str());
                ImGui::SameLine();
                if (ImGui::SmallButton(("remove##adapter_" + std::to_string(place) + "_" + std::to_string(i)).c_str())) {
                    removeAdapter(static_cast<int>(place), static_cast<int>(i));
                    return;
                }
            }
            if (place < _joints.joints.size() && _joints.joints[place].made) {
                ImGui::TextColored(kMisfitColour, "    made to measure: %s", _joints.joints[place].adapters.front().c_str());
            }
            row("    + adapter", Selection::Kind::Joint, static_cast<int>(place));
        }
    }
    row("crystal: " + (_crystal ? _crystal->tag() + " (to install)" : _lightsaber ? _lightsaber->lightsaberConstruction()->crystal + " (installed)" : "(none)"),
        Selection::Kind::Crystal, 0);
    if (!_unplaced.empty() && !_partsChanged) {
        ImGui::TextColored(kMisfitColour, "Kept as built, outside the form: %s", joined(_unplaced).c_str());
    }
}

void LightsaberBenchTool::drawPreview() {
    const ImVec2 size(static_cast<float>(kPreviewWidth), static_cast<float>(kPreviewHeight));
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("preview", size);
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
        const ImVec2 delta = ImGui::GetIO().MouseDelta;
        turn(delta.x * kTurnPerPixel, delta.y * kTurnPerPixel);
    }
    if (ImGui::IsItemHovered() && ImGui::GetIO().MouseWheel != 0.0f) {
        zoom(ImGui::GetIO().MouseWheel);
    }
    if (_previewTexture) {
        // The scene's texture is drawn bottom up.
        ImGui::GetWindowDrawList()->AddImage(ImTextureRef(static_cast<ImTextureID>(_previewTexture->nameGL())),
                                             origin, ImVec2(origin.x + size.x, origin.y + size.y),
                                             ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f));
    }
    ImGui::TextUnformatted("Drag to turn, wheel to zoom");
    bool lit = _lit;
    if (ImGui::Checkbox("Lit", &lit)) {
        setLit(lit);
    }
    ImGui::SameLine();
    if (ImGui::Button("Reset view")) {
        _yaw = _pitch = _zoom = 0.0f;
        placeShown();
    }
}

void LightsaberBenchTool::drawChoices() {
    if (!isOpen()) {
        return;
    }
    auto choice = [](const std::string &component, const std::optional<std::string> &misfit, int index) {
        const auto label = component + (misfit ? "  - does not fit" : "") + "##choice_" + std::to_string(index);
        if (misfit) {
            ImGui::PushStyleColor(ImGuiCol_Text, kMisfitColour);
        }
        const bool picked = ImGui::Selectable(label.c_str());
        if (misfit) {
            ImGui::PopStyleColor();
            ImGui::SetItemTooltip("%s", misfit->c_str());
        }
        return picked;
    };
    ImGui::TextColored(kMisfitColour, "Hover a part that does not fit to see why.");
    switch (_selection.kind) {
    case Selection::Kind::Place: {
        const int place = _selection.index;
        ImGui::TextUnformatted(("Choose the " + _structure[place] + ":").c_str());
        int index = 0;
        for (const auto &component : componentsOf(_structure[place])) {
            if (choice(component, partMisfit(place, component), index++)) {
                setPart(place, component);
            }
        }
        break;
    }
    case Selection::Kind::Joint: {
        const int joint = _selection.index;
        ImGui::TextUnformatted(("Add an adapter below the " + _structure[joint] + ":").c_str());
        int index = 0;
        for (const auto &component : componentsOf(kAdapter)) {
            if (choice(component, adapterMisfit(joint, component), index++)) {
                addAdapter(joint, component);
            }
        }
        break;
    }
    case Selection::Kind::Crystal: {
        ImGui::TextUnformatted("Choose the crystal, from the party's:");
        const auto crystals = crystalsCarried();
        if (crystals.empty()) {
            ImGui::TextColored(kMisfitColour, "The party carries no crystal that colours a %s lightsaber.", typeName(_itemType).c_str());
        }
        int index = 0;
        for (const auto &crystal : crystals) {
            const auto label = crystal->localizedName() + " (" + crystal->tag() + ") x" + std::to_string(crystal->stackSize()) +
                               "##crystal_" + std::to_string(index++);
            if (ImGui::Selectable(label.c_str(), crystal == _crystal)) {
                _crystal = crystal;
                apply();
            }
        }
        break;
    }
    }
}

} // namespace game

} // namespace reone
