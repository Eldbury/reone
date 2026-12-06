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

#include <utility>

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include <glm/mat4x4.hpp>

#include "reone/game/object/item.h"
#include "reone/resource/provider/models.h"

namespace reone {

namespace graphics {

class Model;

} // namespace graphics

namespace resource {

class TwoDA;

} // namespace resource

namespace game {

class Game;

/**
 * The table of lightsaber parts. Each row is a part: its model (the resref a
 * construction names it by), its category, and the sizes of its top and
 * bottom connectors, blank where it has none. Two connectors mate when their
 * sizes are the same; the size X is a connector that mates with none.
 */
constexpr char kLightsaberPartsTable[] = "lightsaberparts";

/**
 * The category of an activator: a fitting on the side of a chamber, not a
 * place of a lightsaber's form. It has no top or bottom connector; it hangs
 * by its mount node from the side node of the chamber it is on, and a chamber
 * holds one.
 */
constexpr char kLightsaberActivatorCategory[] = "activator";
/**
 * The category of a grip: what the hand holds, on a body's surface. Strips (plain, round, finned,
 * T-shaped) go on in a set of three to twelve, evenly round the body; a wrap goes round all of
 * it. A fitting as an activator is (socket "surface"), and no place of the form.
 */
constexpr char kLightsaberGripCategory[] = "grip";
/** Whether \p category is a fitting's: on a part's surface, no link of the hilt's chain. */
inline bool isLightsaberFittingCategory(const std::string &category) {
    return category == kLightsaberActivatorCategory || category == kLightsaberGripCategory;
}

/**
 * How a built lightsaber is drawn: on the model its blade comes from, with
 * that model's hilt mesh left out and the parts hung in its place. The first
 * part, an emitter, hangs by its blade connector, where the blade leaves it,
 * at the point the blade leaves the model's own hilt: as far along the blade
 * from where its meshes begin as that hilt's mesh reaches. A built hilt so
 * shows as much blade as the model's own, whatever the model, and sits where
 * its hilt did; a hilt with no geometry to measure leaves the blade where its
 * meshes begin. Each other part hangs by its top connector from the bottom
 * one of the part it hangs from, or by its bottom connector from that part's
 * top. The blades, their animations and every other node of the model stay
 * its own.
 */
struct LightsaberAssembly {
    /** The model to draw; none when the parts cannot be hung. */
    std::optional<resource::ModelComposition> composition;
    /**
     * Without a composition, why the parts cannot be hung. With one, each
     * joint whose connectors do not mate: the parts are drawn as built and
     * the joint is told, never altered to fit.
     */
    std::vector<std::string> problems;
};

/** What the table of parts says of a hilt. */
struct LightsaberPartsCheck {
    /** Why the parts cannot be hung; none when they can. */
    std::optional<std::string> refusal;
    /** When they can, each joint whose connectors do not mate. */
    std::vector<std::string> unmated;
};

/**
 * Checks \p parts against \p catalogue: that it lists each, that the first is
 * an emitter, and that each other part hangs from a connector of a part
 * before it, which has that connector and holds no other part, by a
 * connector of its own; and which of those joints do not mate. An activator
 * hangs from the side of a chamber (as first made: one there), or from the
 * surface of any part that is no activator (many may); nothing else hangs
 * from a side or a surface.
 */
LightsaberPartsCheck checkLightsaberParts(const std::vector<LightsaberConstruction::Part> &parts, const resource::TwoDA *catalogue);

/** The socket of a fitting hung anywhere on its part's surface (Part::along, Part::turn say where). */
constexpr char kLightsaberSurfaceSocket[] = "surface";
/** The node of a part every fitting on its surface is placed from: the part model's own frame. */
constexpr char kLightsaberSurfaceNode[] = "surface";

/**
 * A plain stretch of a part's outside, where a fitting may sit: from z0 to z1
 * along the part model's axis, metres, the part's twelve flats there reaching
 * \p radius from the axis at their corners. The table of parts lists them in
 * its column "landings", "z0:z1:radius" each, spaces between.
 */
struct LightsaberLanding {
    float z0 {0.0f};
    float z1 {0.0f};
    float radius {0.0f};
};

/**
 * What an activator is as a fitting, from the table of parts' column
 * "fitting", "kind length width" and for a sleeve "band wall": a plate (an
 * activator plate or box), a button, or a sleeve (a plate on a band made to
 * fit the part it goes round); how far it reaches along the hilt and across;
 * a sleeve's band, how long and how thick.
 */
struct LightsaberFittingType {
    std::string kind;
    float length {0.0f};
    float width {0.0f};
    float band {0.0f};
    float wall {0.0f};

    bool sleeve() const { return kind == "sleeve"; }
    /**
     * A collar: one piece that goes all the way round a part, its model made for each size of
     * part (lightsaberWrapModel), its bore along its own z, what stands on it towards its +x.
     */
    bool collar() const { return kind == "collar"; }
    /** A model for each size of part it goes round. */
    bool sized() const { return wrap() || collar(); }
    /** A plate, a sleeve or a collar: a hilt has one of these. */
    bool plate() const { return kind == "plate" || kind == "sleeve" || kind == "collar"; }
    /** A hilt has two of these at most. */
    bool button() const { return kind == "button"; }
    /** A grip's strip: one of a set of three to twelve, evenly round a body. */
    bool strip() const { return kind == "strip"; }
    /** A grip that goes round all of a body; its model is made for the body's size (lightsaberWrapModel). */
    bool wrap() const { return kind == "wrap"; }
    bool grip() const { return strip() || wrap(); }
    /** How far it reaches along the hilt, its band included. */
    float reach() const { return sleeve() ? std::max(length, band) : length; }
};

/** How many plates (a sleeve is one) and buttons a hilt may carry. */
constexpr int kLightsaberMaxPlates = 1;
constexpr int kLightsaberMaxButtons = 2;
/** How many strips a grip may have, and how many it has when first chosen. */
constexpr int kLightsaberMinStrips = 3;
constexpr int kLightsaberMaxStrips = 12;
constexpr int kLightsaberDefaultStrips = 6;

/** The model of wrap \p component for a body whose landing reaches \p radius: its name and that radius in tenths of a millimetre. */
std::string lightsaberWrapModel(const std::string &component, float radius);
/** The flat a grip's first strip faces: 225 degrees, up and towards the player as a hilt lies on the bench. */
constexpr int kLightsaberFacingFlat = 7;
/**
 * Straight up as a hilt lies on the bench: 180 degrees, a corner of each part (their corners are at
 * 30 k degrees, their flats between). A fitting is first put here. (A plate had gone on the flat
 * facing the player, 45 degrees round from the top, and could never sit straight up.)
 */
constexpr float kLightsaberTopTurn = 180.0f;

std::vector<LightsaberLanding> lightsaberLandings(const std::string &component, const resource::TwoDA *catalogue);
std::optional<LightsaberFittingType> lightsaberFittingType(const std::string &component, const resource::TwoDA *catalogue);

/** A part's twelve flats face 15 + 30 k degrees from its +X: the turn of flat \p flat, and the flat nearest a turn. */
float lightsaberFlatTurn(int flat);
int lightsaberNearestFlat(float turn);

/**
 * A fitting sits centred on a flat or centred over a corner: 24 seats round a part, 15 degrees
 * apart (seat 2k a corner, 2k + 1 flat k). A collar's bore is a part's own section, so a collar
 * turns by whole flats only.
 */
float lightsaberSeatTurn(int seat);

/** Where a fitting sits on its part: along it, its turn (its seat's), the flat nearest that, on which landing. */
struct LightsaberSpot {
    float along {0.0f};
    int flat {0};
    LightsaberLanding landing;
    float turn {0.0f};
};

/**
 * The landing of \p landings that holds a fitting of \p type at \p along, all
 * its reach on it; none when none does.
 */
std::optional<LightsaberLanding> lightsaberLandingAt(const LightsaberFittingType &type, const std::vector<LightsaberLanding> &landings, float along);

/**
 * Where a fitting of \p type goes nearest \p along and \p turn: on the seat
 * nearest the turn (a collar: the flat), and on the landing it can sit on nearest along the part,
 * as near \p along as that landing lets it; none when no landing is long
 * enough for it.
 */
std::optional<LightsaberSpot> snapLightsaberFitting(const LightsaberFittingType &type, const std::vector<LightsaberLanding> &landings, float along, float turn);

/**
 * How a fitting of \p type at \p along, turned \p turn, is placed on its part,
 * in the part model's frame: its mount's place (its +Z out from the surface,
 * its +X along the part); and for a sleeve, the band made for it, its model's
 * name and place: a twelve-sided ring round the landing, the plate on its
 * flat.
 */
struct LightsaberFittingPlacement {
    glm::mat4 mount {1.0f};
    std::optional<std::string> bandModel;
    glm::mat4 band {1.0f};
};
LightsaberFittingPlacement lightsaberFittingPlacement(const LightsaberFittingType &type, const LightsaberLanding &landing, float along, float turn);

/** Whether two fittings on one part are in each other's way, with \p radius the part's there. */
bool lightsaberFittingsClash(const LightsaberFittingType &a, float alongA, float turnA, const LightsaberFittingType &b, float alongB, float turnB, float radius);

/**
 * Why the fittings on \p parts' surfaces cannot be: more plates or buttons
 * than a hilt carries; one that is no fitting, or is on no landing that holds
 * it; two in each other's way. None when they can.
 */
std::optional<std::string> checkLightsaberFittings(const std::vector<LightsaberConstruction::Part> &parts, const resource::TwoDA *catalogue);

/**
 * Why \p lower would not hang from the bottom connector of \p upper by its
 * top one, as \p catalogue lists them, told as checkLightsaberParts tells an
 * unmated joint; none when the two mate. It is that check for one joint
 * alone, whatever else the hilt has: a bench may join parts in any order.
 */
std::optional<std::string> lightsaberJointMisfit(const std::string &upper, const std::string &lower, const resource::TwoDA *catalogue);

/**
 * The table of connector sizes: each row a size's label, as the table of
 * parts names it, and its diameter in ten-thousandths of a unit. A size not
 * listed, written D and four digits, is that many ten-thousandths across: a
 * ring of no standard size.
 */
constexpr char kLightsaberSizesTable[] = "lightsabersizes";

/** How long a made adapter is unless its name says: the length of the modelled ones. */
constexpr float kLightsaberAdapterLength = 0.0034f;

/**
 * The name of the adapter made, not modelled, between a connector of
 * \p topSize above it and one of \p bottomSize below: a component like any
 * other, an adapter with those two connectors, held in a construction by
 * this name and drawn as a ring between the two sizes. \p length, when
 * given, is how long it is; else it is kLightsaberAdapterLength.
 */
std::string madeLightsaberAdapter(const std::string &topSize, const std::string &bottomSize, std::optional<float> length = std::nullopt);

/** Whether \p component is an adapter made, not modelled. */
bool isMadeLightsaberAdapter(const std::string &component);

/** The category of \p component: the table of parts', or adapter for a made one; none when it is neither. */
std::optional<std::string> lightsaberPartCategory(const std::string &component, const resource::TwoDA *catalogue);

/** The sizes of the two connectors that meet where \p lower hangs from \p upper: its bottom, then the other's top. None when either has none. */
std::optional<std::pair<std::string, std::string>> lightsaberJointSizes(const std::string &upper, const std::string &lower, const resource::TwoDA *catalogue);

/** How far across a connector of \p size is, by \p sizes; none when it is neither listed nor written as a diameter. */
std::optional<float> lightsaberSizeDiameter(const std::string &size, const resource::TwoDA *sizes);

/**
 * The model \p component is drawn with: its own name for a modelled part; for
 * a made adapter, the ring between its two sizes as \p sizes gives their
 * diameters, none when one is unknown.
 */
std::optional<std::string> lightsaberPartModel(const std::string &component, const resource::TwoDA *sizes);

/** How one joint of a lightsaber's form, between two of its structural places, is made. */
struct LightsaberJoint {
    /**
     * Its adapters, from the upper place down: the ones chosen, while each
     * joins what is either side of it; else none where the two parts join
     * directly; else one made to measure between their two rings.
     */
    std::vector<std::string> adapters;
    /** Whether its adapter was made to measure rather than chosen. */
    bool made {false};
    /** Adapters chosen for it that it no longer uses: they no longer join what is either side. */
    std::vector<std::string> setAside;
    /** Why its two parts cannot be joined at all; none when they can, or while either is missing. */
    std::optional<std::string> problem;
};

/** A lightsaber's components as a player lays them out, its joints made. */
struct LightsaberJoints {
    /** The components from the emitter down, with each joint's adapters; places still empty left out. */
    std::vector<std::string> components;
    /** The joint below each structural place but the last. */
    std::vector<LightsaberJoint> joints;
};

/**
 * Makes the joints between \p parts, one per structural place of a form from
 * the emitter down, blank where none is yet, with \p chosen adapters at each
 * joint below a place, as LightsaberJoint says. Each joint is made from the
 * two parts either side of it and its own chosen adapters only, so a part
 * changed changes its two joints and no other. Ring diameters come from
 * \p sizes, connectors from \p catalogue.
 */
LightsaberJoints resolveLightsaberJoints(
    const std::vector<std::string> &parts,
    const std::vector<std::vector<std::string>> &chosen,
    const resource::TwoDA *catalogue,
    const resource::TwoDA *sizes);

/**
 * Assembles \p construction on \p model, a lightsaber with one blade, named
 * \p modelResRef, from the parts \p catalogue lists, made adapters sized by
 * \p sizes.
 */
LightsaberAssembly assembleLightsaber(
    const LightsaberConstruction &construction,
    const std::string &modelResRef,
    const graphics::Model &model,
    const resource::TwoDA *catalogue,
    const resource::TwoDA *sizes = nullptr);

/**
 * The upcrystals.2da column naming each colour's template for a lightsaber of
 * \p itemType (baseitems.2da ItemType); none for any other item type.
 */
std::optional<std::string> colourTemplateColumn(int itemType);

/**
 * The template the colour swap makes a lightsaber of \p itemType from when
 * \p crystal (a crystal's template) sets its colour: the cell, in the item
 * type's column, of the upcrystals.2da row whose Template is the crystal.
 * None when no row lists the crystal with a template for that type.
 */
std::optional<std::string> crystalColourTemplate(const resource::TwoDA &upcrystals, const std::string &crystal, int itemType);

/**
 * A new lightsaber of \p itemType built from \p parts around \p crystal: the
 * lightsaber the colour swap makes for that crystal, made from the template
 * crystalColourTemplate names, with each of its properties marked as that
 * template's (see Item::constructLightsaberFromColour). None, told, when the
 * table of parts refuses the parts or a joint of theirs does not mate, or
 * when the crystal gives no colour or its template doesn't load.
 */
std::shared_ptr<Item> newBuiltLightsaber(Game &game, const std::string &crystal, int itemType, std::vector<LightsaberConstruction::Part> parts);

} // namespace game

} // namespace reone
