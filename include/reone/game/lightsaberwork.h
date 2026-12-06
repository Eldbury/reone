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

#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "reone/game/object/item.h"

namespace reone {

namespace resource {

class TwoDA;

} // namespace resource

namespace game {

class Game;
class Item;
class Object;

/**
 * The table of lightsaber forms: each row a form a lightsaber may be built
 * in. Its itemtypes are the baseitems.2da ItemTypes the form is for, and its
 * structure the categories of the parts it needs, from the emitter down, one
 * part of each; adapters may join any two of them. Every form also needs its
 * principal crystal. A lightsaber of parts no row allows is not built.
 */
constexpr char kLightsaberFormsTable[] = "lightsaberforms";

/** What the table of forms says of components, from the emitter down. */
struct LightsaberFormCheck {
    /** The label of the form they make; none when they make none. */
    std::optional<std::string> form;
    /** When they make none, why. */
    std::string refusal;
};

/**
 * Which form of \p forms the \p components (resrefs, from the emitter down)
 * make for a lightsaber of \p itemType, their categories read from
 * \p catalogue: one part of each category of the form's structure in its
 * order, with adapters only between them.
 */
LightsaberFormCheck checkLightsaberForm(
    const std::vector<std::string> &components,
    int itemType,
    const resource::TwoDA *catalogue,
    const resource::TwoDA *forms);

/**
 * Where an activator goes on its part: the part, by its place among the
 * components; how far along it and which way round (LightsaberConstruction::Part).
 */
struct LightsaberFittingPlace {
    int host {0};
    float along {0.0f};
    float turn {0.0f};

    bool operator==(const LightsaberFittingPlace &other) const {
        return host == other.host && along == other.along && turn == other.turn;
    }
};

/**
 * Components from the emitter down as parts, each hung from the bottom of the
 * one above. With \p catalogue, an activator is a fitting, no link of the
 * chain: the part after it hangs from the bottom of the part above it. The
 * activators take \p places in their order, each on the surface of its host
 * where its place says; one without a place hangs from the side of the
 * nearest chamber above it, as first made.
 */
std::vector<LightsaberConstruction::Part> lightsaberStack(
    const std::vector<std::string> &components,
    const resource::TwoDA *catalogue = nullptr,
    const std::vector<LightsaberFittingPlace> &places = {});

/**
 * Records \p crystal, an item taken out of an inventory, as the crystal
 * installed in \p lightsaber, built from parts: the very item, all its
 * state, goes into the lightsaber's record (LightsaberConstruction::crystalItem).
 */
void recordInstalledCrystal(Game &game, Item &lightsaber, const Item &crystal);

/**
 * The crystal installed in \p lightsaber, built from parts, made again from
 * its record as the very item it went in as; none when its record holds none.
 */
std::shared_ptr<Item> installedCrystalItem(Game &game, const Item &lightsaber);

/**
 * Where a lightsaber's components come from and go back to. A component goes
 * into a lightsaber only as it is taken from here, and one a lightsaber no
 * longer has comes back here; gameplay will supply components the party has
 * acquired.
 */
class LightsaberComponentSupply {
public:
    virtual ~LightsaberComponentSupply() = default;

    /** Whether \p count more of \p component can be taken. */
    virtual bool canSupply(const std::string &component, int count) const = 0;
    /** Takes one \p component into a lightsaber. */
    virtual void take(const std::string &component) = 0;
    /** Takes back one \p component a lightsaber no longer has. */
    virtual void giveBack(const std::string &component) = 0;
};

/**
 * DEVELOPMENT ONLY, and temporary: every component, without end. It stands
 * in until components are things the party acquires; no rule may rely on it.
 */
class UnlimitedLightsaberComponents : public LightsaberComponentSupply {
public:
    bool canSupply(const std::string &, int) const override { return true; }
    void take(const std::string &) override {}
    void giveBack(const std::string &) override {}
};

/**
 * Work on one lightsaber at a bench: building a new one, or changing the
 * components or the crystal of one built already. What it will be is set
 * first, and nothing changes until commit: dropping the work cancels it, and
 * a refused commit changes nothing either.
 *
 * Crystals are items of an inventory. The crystal installed leaves it and goes
 * into the lightsaber's record as the very item it was (see
 * LightsaberConstruction::crystalItem); the crystal it replaces comes back to
 * it as that item. Components come from a supply and go back to it.
 */
class LightsaberWork {
public:
    /** Work on a new lightsaber of \p itemType (baseitems.2da ItemType), its crystal from \p inventory. */
    LightsaberWork(Game &game, Object &inventory, LightsaberComponentSupply &supply, int itemType);
    /** Work on \p lightsaber, built already, a new crystal from \p inventory and the old one back there. */
    LightsaberWork(Game &game, Object &inventory, LightsaberComponentSupply &supply, std::shared_ptr<Item> lightsaber);

    /** The components the lightsaber is to have, from the emitter down. */
    const std::vector<std::string> &components() const { return _components; }
    /** Sets the components, from the emitter down, each hung from the bottom of the one above. */
    void setComponents(std::vector<std::string> components);
    /** Where the activators among the components go, in their order (see lightsaberStack). */
    const std::vector<LightsaberFittingPlace> &places() const { return _places; }
    void setPlaces(std::vector<LightsaberFittingPlace> places);

    /** The crystal to install, an item of the inventory; none keeps the installed one. */
    const std::shared_ptr<Item> &crystal() const { return _crystal; }
    /** Sets the crystal to install, an item of the inventory; one of a stack is taken. */
    void setCrystal(std::shared_ptr<Item> crystal);

    /** Why commit would refuse the work as it is set; none when it would apply it. */
    std::optional<std::string> refusal() const;

    /**
     * The lightsaber as the work would make it, for show only: an item in no
     * inventory, worn by no one. None for a new lightsaber with no crystal
     * set, whose blade is still unknown.
     */
    std::shared_ptr<Item> preview() const;
    /**
     * The design as laid out, for show only: as preview, but a new lightsaber
     * with no crystal chosen yet is shown in the first colour its kind can
     * have, so that a hilt can be looked at before its crystal is chosen.
     */
    std::shared_ptr<Item> designPreview() const;
    /** Whether the work gives the lightsaber another hilt: always, for a new one. */
    bool changesComponents() const;

    /**
     * Applies the work: a new lightsaber goes into the inventory; one built
     * already keeps its place, its identity, upgrades and every property its
     * colour didn't give, and in a hand is drawn anew. Refused, nothing
     * changes and none is returned.
     *
     * @return the lightsaber worked on
     */
    std::shared_ptr<Item> commit();

private:
    Game &_game;
    Object &_inventory;
    LightsaberComponentSupply &_supply;
    int _itemType;
    /** The built lightsaber worked on; none for a new one. */
    std::shared_ptr<Item> _lightsaber;
    std::vector<std::string> _components;
    std::vector<LightsaberFittingPlace> _places;
    std::shared_ptr<Item> _crystal;

    /** The components of the lightsaber worked on, from the emitter down; none for a new one. */
    std::vector<std::string> installedComponents() const;
    /** Where the lightsaber worked on has its activators; none for a new one. */
    std::vector<LightsaberFittingPlace> installedPlaces() const;
    /** The parts the work gives the lightsaber. */
    std::vector<LightsaberConstruction::Part> stack() const;
    /** The crystal the work leaves in the lightsaber, by the resref of its template: the new one, else the installed one. */
    std::string crystalResRef() const;
    /** The template of the colour \p crystal gives a lightsaber of the work's type; none when it gives none. */
    std::optional<std::string> colourOf(const std::string &crystal) const;
    /** An item made from a template, for show only; none when the template doesn't load. */
    std::shared_ptr<Item> presentationFrom(const std::string &resRef) const;
    /** Takes the work's crystal out of the inventory, one of a stack. */
    std::shared_ptr<Item> takeCrystal();
};

} // namespace game

} // namespace reone
