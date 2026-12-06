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

#include "reone/game/lightsaberwork.h"

#include <algorithm>
#include <map>
#include <sstream>
#include <utility>

#include <boost/algorithm/string/case_conv.hpp>

#include "reone/game/di/services.h"
#include "reone/game/equipmentrules.h"
#include "reone/game/game.h"
#include "reone/game/lightsaberassembly.h"
#include "reone/game/modulesnapshot.h"
#include "reone/game/object/item.h"
#include "reone/game/saveprovenance.h"
#include "reone/resource/2da.h"
#include "reone/resource/di/services.h"
#include "reone/resource/provider/2das.h"
#include "reone/resource/provider/gffs.h"
#include "reone/system/logutil.h"

using namespace reone::resource;

namespace reone {

namespace game {

namespace {

constexpr char kAdapter[] = "adapter";
constexpr char kBottomConnector[] = "bottom";
constexpr char kSideConnector[] = "side";
constexpr char kChamber[] = "chamber";
// The identity namespace of a crystal item made again from a lightsaber's record.
constexpr char kInstalledCrystal[] = "lightsaber-crystal";

// The words of a cell, lower-cased.
std::vector<std::string> words(const std::string &cell) {
    std::vector<std::string> result;
    std::istringstream stream(boost::to_lower_copy(cell));
    for (std::string word; stream >> word;) {
        result.push_back(word);
    }
    return result;
}

std::string joined(const std::vector<std::string> &items, const std::string &separator) {
    std::string result;
    for (const auto &item : items) {
        result += (result.empty() ? "" : separator) + item;
    }
    return result;
}

std::optional<std::string> categoryOf(const TwoDA &catalogue, const std::string &component) {
    if (isMadeLightsaberAdapter(component)) {
        return lightsaberPartCategory(component, &catalogue);
    }
    for (int row = 0; row < catalogue.getRowCount(); ++row) {
        if (boost::to_lower_copy(catalogue.getString(row, "model")) == component) {
            return boost::to_lower_copy(catalogue.getString(row, "category"));
        }
    }
    return std::nullopt;
}

std::vector<std::string> componentsOf(const LightsaberConstruction &construction) {
    std::vector<std::string> components;
    for (const auto &part : construction.parts) {
        components.push_back(part.component);
    }
    return components;
}

// The components of one list beyond those of another, as many times over as
// they are beyond them.
std::vector<std::string> beyond(const std::vector<std::string> &components, const std::vector<std::string> &others) {
    std::map<std::string, int> spare;
    for (const auto &other : others) {
        ++spare[other];
    }
    std::vector<std::string> result;
    for (const auto &component : components) {
        if (spare[component] > 0) {
            --spare[component];
        } else {
            result.push_back(component);
        }
    }
    return result;
}

bool holds(const Object &inventory, const std::shared_ptr<Item> &item) {
    const auto &items = inventory.items();
    return std::find(items.begin(), items.end(), item) != items.end();
}

} // namespace

std::vector<LightsaberConstruction::Part> lightsaberStack(const std::vector<std::string> &components, const TwoDA *catalogue, const std::vector<LightsaberFittingPlace> &places) {
    std::vector<LightsaberConstruction::Part> parts;
    int above = -1;   // the last part of the chain
    int chamber = -1; // the last chamber of the chain
    size_t fitting = 0;
    for (int index = 0; index < static_cast<int>(components.size()); ++index) {
        const auto category = catalogue ? categoryOf(*catalogue, components[index]) : std::nullopt;
        if (category && isLightsaberFittingCategory(*category)) {
            // A fitting where its place says, on a part of the chain before it; else, as first
            // made, on the side of the nearest chamber above.
            const auto *place = fitting < places.size() ? &places[fitting] : nullptr;
            ++fitting;
            if (place && place->host >= 0 && place->host < index && !isLightsaberFittingCategory(categoryOf(*catalogue, components[place->host]).value_or(""))) {
                LightsaberConstruction::Part part {components[index], place->host, kLightsaberSurfaceSocket};
                part.along = place->along;
                part.turn = place->turn;
                parts.push_back(std::move(part));
                continue;
            }
            if (chamber >= 0) {
                parts.push_back({components[index], chamber, kSideConnector});
                continue;
            }
        }
        parts.push_back({components[index], above < 0 ? std::nullopt : std::optional<int>(above), above < 0 ? "" : kBottomConnector});
        above = index;
        if (category && *category == kChamber) {
            chamber = index;
        }
    }
    return parts;
}

LightsaberFormCheck checkLightsaberForm(
    const std::vector<std::string> &components,
    int itemType,
    const TwoDA *catalogue,
    const TwoDA *forms) {

    auto refuse = [](std::string refusal) {
        return LightsaberFormCheck {std::nullopt, std::move(refusal)};
    };
    if (!forms) {
        return refuse(std::string("there is no table of lightsaber forms, ") + kLightsaberFormsTable + ".2da");
    }
    if (!catalogue) {
        return refuse(std::string("there is no table of lightsaber parts, ") + kLightsaberPartsTable + ".2da");
    }
    if (components.empty()) {
        return refuse("it has no parts");
    }
    std::vector<std::string> structure;
    for (size_t index = 0; index < components.size(); ++index) {
        const auto category = categoryOf(*catalogue, components[index]);
        if (!category) {
            return refuse("part " + components[index] + " is not in " + kLightsaberPartsTable + ".2da");
        }
        if (*category == kAdapter) {
            if (index == 0 || index + 1 == components.size()) {
                return refuse("adapter " + components[index] + " joins no two parts");
            }
            continue;
        }
        // An activator is a fitting on a part, not a place of the form: how many, and where, are
        // checkLightsaberFittings' to say.
        if (isLightsaberFittingCategory(*category)) {
            continue;
        }
        structure.push_back(*category);
    }
    std::vector<std::string> formsForType;
    for (int row = 0; row < forms->getRowCount(); ++row) {
        const auto itemTypes = words(forms->getString(row, "itemtypes"));
        const auto formStructure = words(forms->getString(row, "structure"));
        if (formStructure.empty() || std::find(itemTypes.begin(), itemTypes.end(), std::to_string(itemType)) == itemTypes.end()) {
            continue;
        }
        const auto label = forms->getString(row, "label");
        if (structure == formStructure) {
            return LightsaberFormCheck {label, ""};
        }
        formsForType.push_back(label + " (" + joined(formStructure, ", ") + ")");
    }
    if (formsForType.empty()) {
        return refuse(std::string(kLightsaberFormsTable) + ".2da has no form for item type " + std::to_string(itemType));
    }
    return refuse("its parts (" + joined(structure, ", ") + ") make no form: " + joined(formsForType, "; "));
}

void recordInstalledCrystal(Game &game, Item &lightsaber, const Item &crystal) {
    lightsaber.setLightsaberCrystalItem(ModuleSnapshotBuilder(game, {}).writeDetachedItem(crystal));
}

std::shared_ptr<Item> installedCrystalItem(Game &game, const Item &lightsaber) {
    const auto &construction = lightsaber.lightsaberConstruction();
    if (!construction || !construction->crystalItem) {
        return nullptr;
    }
    return game.newOwnedItem(*construction->crystalItem, SerializedIdentityContext::detachedRecord(kInstalledCrystal));
}

LightsaberWork::LightsaberWork(Game &game, Object &inventory, LightsaberComponentSupply &supply, int itemType) :
    _game(game),
    _inventory(inventory),
    _supply(supply),
    _itemType(itemType) {
}

LightsaberWork::LightsaberWork(Game &game, Object &inventory, LightsaberComponentSupply &supply, std::shared_ptr<Item> lightsaber) :
    _game(game),
    _inventory(inventory),
    _supply(supply),
    _itemType(lightsaber->itemType()),
    _lightsaber(std::move(lightsaber)) {
    if (const auto &construction = _lightsaber->lightsaberConstruction()) {
        _components = componentsOf(*construction);
        _places = installedPlaces();
    }
}

void LightsaberWork::setPlaces(std::vector<LightsaberFittingPlace> places) {
    _places = std::move(places);
}

std::vector<LightsaberFittingPlace> LightsaberWork::installedPlaces() const {
    std::vector<LightsaberFittingPlace> places;
    if (!_lightsaber || !_lightsaber->lightsaberConstruction()) {
        return places;
    }
    for (const auto &part : _lightsaber->lightsaberConstruction()->parts) {
        if (part.socket == kLightsaberSurfaceSocket && part.parent) {
            places.push_back(LightsaberFittingPlace {*part.parent, part.along, part.turn});
        }
    }
    return places;
}

std::vector<LightsaberConstruction::Part> LightsaberWork::stack() const {
    return lightsaberStack(_components, _game.services().resource.twoDas.get(kLightsaberPartsTable).get(), _places);
}

void LightsaberWork::setComponents(std::vector<std::string> components) {
    for (auto &component : components) {
        boost::to_lower(component);
    }
    _components = std::move(components);
}

void LightsaberWork::setCrystal(std::shared_ptr<Item> crystal) {
    _crystal = std::move(crystal);
}

std::vector<std::string> LightsaberWork::installedComponents() const {
    return _lightsaber && _lightsaber->lightsaberConstruction() ? componentsOf(*_lightsaber->lightsaberConstruction()) : std::vector<std::string>();
}

bool LightsaberWork::changesComponents() const {
    return !_lightsaber || _components != installedComponents() || _places != installedPlaces();
}

std::string LightsaberWork::crystalResRef() const {
    if (_crystal) {
        return boost::to_lower_copy(_crystal->tag());
    }
    return _lightsaber && _lightsaber->lightsaberConstruction() ? _lightsaber->lightsaberConstruction()->crystal : "";
}

std::optional<std::string> LightsaberWork::colourOf(const std::string &crystal) const {
    auto upcrystals = _game.services().resource.twoDas.get("upcrystals");
    return upcrystals ? crystalColourTemplate(*upcrystals, crystal, _itemType) : std::nullopt;
}

std::shared_ptr<Item> LightsaberWork::presentationFrom(const std::string &resRef) const {
    auto item = _game.newPresentationItem();
    return item->loadFromBlueprint(resRef) ? item : nullptr;
}

// The work is checked whole before anything changes: the hilt it gives, when
// it gives another, against the tables of forms and parts and the supply;
// the crystal it installs, against the inventory and the colours.
std::optional<std::string> LightsaberWork::refusal() const {
    if (_lightsaber && !_lightsaber->lightsaberConstruction()) {
        return "lightsaber " + _lightsaber->tag() + " is not built from parts";
    }
    if (changesComponents()) {
        auto &twoDas = _game.services().resource.twoDas;
        auto catalogue = twoDas.get(kLightsaberPartsTable);
        const auto form = checkLightsaberForm(_components, _itemType, catalogue.get(), twoDas.get(kLightsaberFormsTable).get());
        if (!form.form) {
            return form.refusal;
        }
        const auto stacked = stack();
        const auto parts = checkLightsaberParts(stacked, catalogue.get());
        if (parts.refusal) {
            return parts.refusal;
        }
        if (!parts.unmated.empty()) {
            return parts.unmated.front();
        }
        if (auto fittings = checkLightsaberFittings(stacked, catalogue.get())) {
            return fittings;
        }
        std::map<std::string, int> needed;
        for (const auto &component : beyond(_components, installedComponents())) {
            ++needed[component];
        }
        for (const auto &[component, count] : needed) {
            if (!_supply.canSupply(component, count)) {
                return "component " + component + " cannot be had";
            }
        }
    }
    if (!_crystal) {
        if (!_lightsaber) {
            return std::string("it has no crystal");
        }
        return std::nullopt;
    }
    if (!holds(_inventory, _crystal)) {
        return "crystal " + _crystal->tag() + " is not in the inventory";
    }
    const auto colour = colourOf(crystalResRef());
    if (!colour) {
        return "crystal " + _crystal->tag() + " gives a lightsaber of this kind no colour";
    }
    if (!_game.services().resource.gffs.get(*colour, ResType::Uti)) {
        return "the template of crystal " + _crystal->tag() + "'s colour, " + *colour + ", is missing";
    }
    if (_lightsaber) {
        const auto installed = colourOf(_lightsaber->lightsaberConstruction()->crystal);
        const auto previous = installed ? presentationFrom(*installed) : nullptr;
        if (!_lightsaber->knowsColourContribution(previous.get())) {
            return "its properties don't show what its colour contributed";
        }
    }
    return std::nullopt;
}

std::shared_ptr<Item> LightsaberWork::preview() const {
    if (!_lightsaber) {
        const auto colour = _crystal ? colourOf(crystalResRef()) : std::nullopt;
        auto item = colour ? presentationFrom(*colour) : nullptr;
        if (item) {
            item->constructLightsaber(stack(), crystalResRef());
        }
        return item;
    }
    auto item = _game.newPresentationItem();
    item->clone(*_lightsaber, ItemCopy::SameItem);
    item->setEquipped(false);
    if (changesComponents()) {
        item->setLightsaberParts(stack());
    }
    if (_crystal) {
        item->setLightsaberCrystal(crystalResRef());
    }
    return item;
}

std::shared_ptr<Item> LightsaberWork::designPreview() const {
    if (_lightsaber || _crystal) {
        return preview();
    }
    auto upcrystals = _game.services().resource.twoDas.get("upcrystals");
    for (int row = 0; upcrystals && row < upcrystals->getRowCount(); ++row) {
        const auto crystal = boost::to_lower_copy(upcrystals->getString(row, "Template"));
        const auto colour = crystalColourTemplate(*upcrystals, crystal, _itemType);
        auto item = colour ? presentationFrom(*colour) : nullptr;
        if (item) {
            item->constructLightsaber(stack(), crystal);
            return item;
        }
    }
    return nullptr;
}

std::shared_ptr<Item> LightsaberWork::takeCrystal() {
    return takeEquipmentCandidate(_game, _inventory, _crystal);
}

// Nothing is changed until the work is known to apply whole, and nothing
// after that can fail: no crystal or component is lost or made twice.
std::shared_ptr<Item> LightsaberWork::commit() {
    if (const auto refused = refusal()) {
        warn("Lightsaber work refused: " + *refused, LogChannel::Global);
        return nullptr;
    }
    if (!_lightsaber) {
        const auto crystal = crystalResRef();
        auto lightsaber = newBuiltLightsaber(_game, crystal, _itemType, stack());
        if (!lightsaber) {
            return nullptr;
        }
        auto taken = takeCrystal();
        recordInstalledCrystal(_game, *lightsaber, *taken);
        lightsaber->setIdentified(true);
        _game.destroyRuntimeObjectGraph(taken);
        for (const auto &component : _components) {
            _supply.take(component);
        }
        _crystal.reset();
        return _inventory.addItem(lightsaber);
    }
    if (changesComponents()) {
        for (const auto &component : beyond(installedComponents(), _components)) {
            _supply.giveBack(component);
        }
        for (const auto &component : beyond(_components, installedComponents())) {
            _supply.take(component);
        }
        _lightsaber->setLightsaberParts(stack());
    }
    if (_crystal) {
        const auto installed = *_lightsaber->lightsaberConstruction();
        // The crystal taken out comes back as the item it went in as; one
        // never an item, as one authored in a template, as the colour swap
        // gives one back, made from its template.
        auto removed = installedCrystalItem(_game, *_lightsaber);
        if (!removed && _game.services().resource.gffs.get(installed.crystal, ResType::Uti)) {
            removed = _game.newItemFromBlueprint(installed.crystal);
        }
        const auto colourResRef = *colourOf(crystalResRef());
        const auto previousResRef = colourOf(installed.crystal);
        const auto colour = presentationFrom(colourResRef);
        const auto previous = previousResRef ? presentationFrom(*previousResRef) : nullptr;
        const auto crystal = crystalResRef();
        auto taken = takeCrystal();
        _lightsaber->recolourLightsaber(crystal, *colour, colourResRef, previous.get());
        recordInstalledCrystal(_game, *_lightsaber, *taken);
        _game.destroyRuntimeObjectGraph(taken);
        if (removed) {
            _inventory.addItem(removed);
        } else {
            warn("Crystal " + installed.crystal + " taken out of lightsaber " + _lightsaber->tag() + " cannot be made: its template is missing",
                 LogChannel::Global);
        }
        _crystal.reset();
    }
    return _lightsaber;
}

} // namespace game

} // namespace reone
