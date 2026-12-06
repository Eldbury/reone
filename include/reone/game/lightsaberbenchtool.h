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

#include "reone/game/lightsaberassembly.h"
#include "reone/game/lightsaberwork.h"

namespace reone {

namespace graphics {

class Texture;

} // namespace graphics

namespace scene {

class ModelSceneNode;

} // namespace scene

namespace game {

class Game;
class Item;
class Object;

/**
 * DEVELOPMENT ONLY, and temporary: a window over the game (Dear ImGui) for
 * exercising lightsaber construction by hand, or by the developer console's
 * lightsaberbench command. It is no part of the game's own interface and no
 * model of the workbench to come; it holds no rule of its own, only a
 * LightsaberWork, which decides everything.
 *
 * It shows the work's form one structural part after another, the adapters
 * at each joint between them, and the crystal; the components of the table of
 * parts and the crystals the party carries to choose from, each told whether
 * it fits; why the work would be refused; and a preview of the lightsaber the
 * work would make, turned and zoomed with the mouse. Every component is to be
 * had: it uses UnlimitedLightsaberComponents, unless it is given a supply.
 *
 * Its layout of the work, the form's places, the joints between them and the
 * crystal, can also be driven and read without its window: the workbench
 * prototype (LightsaberWorkbench) does so, with a supply of its own.
 */
class LightsaberBenchTool {
public:
    explicit LightsaberBenchTool(Game &game);
    /** A tool whose components come from \p supply, which must outlive it. */
    LightsaberBenchTool(Game &game, LightsaberComponentSupply &supply);
    ~LightsaberBenchTool();

    bool isOpen() const { return _work.has_value(); }

    /** Opens on a new lightsaber of \p itemType; why not, when it cannot. */
    std::optional<std::string> openNew(int itemType);
    /** Opens on \p lightsaber, built from parts; why not, when it cannot. */
    std::optional<std::string> openBuilt(std::shared_ptr<Item> lightsaber);
    /** Drops the work, changing nothing, and closes. */
    void close();

    /** Puts \p component in structural place \p place of the form; why not, when it cannot. */
    std::optional<std::string> setPart(int place, const std::string &component);
    /** Takes the part out of structural place \p place, leaving it empty; why not, when it cannot. */
    std::optional<std::string> clearPart(int place);
    /**
     * An activator chosen, a fitting on the part in structural place \p place:
     * how far along that part (metres, in its model's frame) and which way
     * round (degrees). place is -1 while it has nowhere to go.
     */
    struct Fitting {
        std::string component;
        int place {-1};
        float along {0.0f};
        float turn {0.0f};
    };
    /**
     * Puts \p component, an activator, on the hilt where it first fits, the
     * chamber first, facing the player: a plate in place of the plate there;
     * a button besides the others, two at most. Why not, when it cannot.
     */
    std::optional<std::string> addFitting(const std::string &component);
    /**
     * Moves fitting \p index to the part in \p place, the spot nearest \p along
     * and \p turn where it fits (snapLightsaberFitting); why not, when none
     * there is free of the others.
     */
    std::optional<std::string> placeFitting(int index, int place, float along, float turn);
    /** Where fitting \p index would go on the part in \p place nearest along and turn, free of the others; none when nowhere there. */
    std::optional<LightsaberSpot> fittingSpot(int index, int place, float along, float turn) const { return freeSpot(index, place, along, turn); }
    /** Takes fitting \p index off, or every one with -1. */
    std::optional<std::string> removeFitting(int index);
    /**
     * Chooses \p component, a grip, for the body: a wrap, or strips, as many as were there or
     * kLightsaberDefaultStrips. Why not, when it cannot.
     */
    std::optional<std::string> setGrip(const std::string &component);
    /** Sets how many strips the grip has; why not, when it cannot. */
    std::optional<std::string> setGripCount(int count);
    /** Takes the grip off. */
    std::optional<std::string> clearGrip();
    /** The grip chosen, blank while none is; and how many strips it has. */
    const std::string &grip() const { return _grip; }
    int gripCount() const { return _gripCount; }
    /** The grip as it lies on the body: each strip (or the wrap) a fitting; none while it has nowhere to go. */
    const std::vector<Fitting> &gripPlaced() const { return _gripPlaced; }
    /** The activators chosen, as fittings. */
    const std::vector<Fitting> &fittings() const { return _fittings; }
    /** Where the activators among components() go, in their order. */
    const std::vector<LightsaberFittingPlace> &places() const { return _places; }
    /** Adds adapter \p component at the joint below place \p joint; why not, when it cannot. */
    std::optional<std::string> addAdapter(int joint, const std::string &component);
    /** Takes out adapter \p index of the joint below place \p joint; why not, when it cannot. */
    std::optional<std::string> removeAdapter(int joint, int index);
    /** Sets the crystal carried with tag \p tag to install; why not, when it cannot. */
    std::optional<std::string> setCrystal(const std::string &tag);
    /** Sets no crystal to install: a built lightsaber keeps the one it has. */
    void clearCrystal();
    /** Applies the work and opens on the lightsaber it made or changed; why not, when it was refused. */
    std::optional<std::string> assemble();

    /** The categories of the form's structural places, from the emitter down. */
    const std::vector<std::string> &structure() const { return _structure; }
    /** The component in each structural place; blank while none is. */
    const std::vector<std::string> &parts() const { return _parts; }
    /** The adapters chosen for the joint below each structural place but the last, from the emitter down. */
    const std::vector<std::vector<std::string>> &adapters() const { return _adapters; }
    /** How each joint is made: the adapters chosen, kept while they join, else directly, else one made to measure. */
    const std::vector<LightsaberJoint> &joints() const { return _joints.joints; }
    /**
     * The adapters chosen that a change left out, since they no longer joined,
     * each with its joint, since this was last asked: they are left out of the
     * layout, and whoever shows it puts them aside, never away.
     */
    std::vector<std::pair<int, std::string>> takeSetAside();
    /** The built lightsaber worked on; none for a new one. */
    const std::shared_ptr<Item> &lightsaber() const { return _lightsaber; }
    int itemType() const { return _itemType; }
    /** The crystal set to install; none while none is. */
    const std::shared_ptr<Item> &crystal() const { return _crystal; }
    /**
     * Whether the work would change anything: a new lightsaber always would;
     * a built one while its hilt differs from the one it has, or its crystal
     * is changed. A part put back as it was is no change.
     */
    bool hasChanges() const { return isOpen() && (!_lightsaber || (_partsChanged && _work->changesComponents()) || _crystal); }
    /** Why the work would be refused as it is laid out; none when it would be applied, or when closed. */
    std::optional<std::string> refusal() const;
    /** The lightsaber as the work would make it, for show only; none when closed or still unknown. */
    std::shared_ptr<Item> preview() const;
    /** The design as laid out, for show only, a new one shown in any colour until its crystal is chosen; none when closed. */
    std::shared_ptr<Item> designPreview() const;
    /** The components as laid out, from the emitter down, with the adapters each joint is made with. */
    const std::vector<std::string> &components() const { return _joints.components; }
    /** The components of \p category in the table of parts. */
    std::vector<std::string> componentsOf(const std::string &category) const;
    /** The crystals the party carries that colour a lightsaber of the work's kind. */
    std::vector<std::shared_ptr<Item>> crystalsCarried() const;
    /** The category the table of parts gives \p component; blank when it lists none. */
    std::string categoryOf(const std::string &component) const;

    /** Turns the preview by \p yaw about the blade and tilts it by \p pitch, in degrees. */
    void turn(float yaw, float pitch);
    /** Moves the preview's camera \p steps nearer, or further for negative steps. */
    void zoom(float steps);
    /** Shows the blade lit or not. */
    void setLit(bool lit);

    /** One line telling the work: the lightsaber, its parts, its crystal and why it would be refused. */
    std::string describe() const;

    /**
     * Runs the developer console's lightsaberbench command, \p args after
     * the command's name; returns what it did, to be told.
     */
    std::string runCommand(const std::vector<std::string> &args);

    /** Draws the window, when open, into the frame being built. */
    void update(float dt);
    /** Renders the preview, when open, for the window to show. */
    void renderPreview();

private:
    /** What the window has selected in the assembly. */
    struct Selection {
        enum class Kind {
            Place,
            Joint,
            Crystal
        };
        Kind kind {Kind::Place};
        int index {0};
    };

    Game &_game;
    /** DEVELOPMENT ONLY: every component without end. */
    UnlimitedLightsaberComponents _unlimited;
    /** Where the work's components come from: the unlimited supply, unless one was given. */
    LightsaberComponentSupply &_supply;
    std::shared_ptr<Object> _inventory;
    std::optional<LightsaberWork> _work;
    /** The built lightsaber worked on; none for a new one. */
    std::shared_ptr<Item> _lightsaber;
    int _itemType {0};
    /** The categories of the form's structural parts, from the emitter down. */
    std::vector<std::string> _structure;
    /** The component in each structural place; blank while none is. */
    std::vector<std::string> _parts;
    /** The adapters chosen for the joint below each structural place but the last. */
    std::vector<std::vector<std::string>> _adapters;
    /** The activators chosen, as fittings on the parts of the form; none of them is a place of it. */
    std::vector<Fitting> _fittings;
    std::string _grip;
    int _gripCount {kLightsaberDefaultStrips};
    std::vector<Fitting> _gripPlaced;
    /** Where the activators among the components go, made with them. */
    std::vector<LightsaberFittingPlace> _places;
    /** The joints made, and the components with them; made again whenever the layout changes. */
    LightsaberJoints _joints;
    std::vector<std::pair<int, std::string>> _setAside;
    /** Components of a built lightsaber that have no place in the form, kept as they are until a part is changed. */
    std::vector<std::string> _unplaced;
    /** Whether a part has been changed, so that the work gives the lightsaber another hilt. */
    bool _partsChanged {false};
    std::shared_ptr<Item> _crystal;
    Selection _selection;
    std::string _message;

    std::shared_ptr<scene::ModelSceneNode> _light;
    std::shared_ptr<scene::ModelSceneNode> _shown;
    std::shared_ptr<Item> _previewItem;
    graphics::Texture *_previewTexture {nullptr};
    bool _previewStale {true};
    float _yaw {0.0f};
    float _pitch {0.0f};
    float _zoom {0.0f};
    bool _lit {true};

    std::optional<std::string> open(std::shared_ptr<Item> lightsaber, int itemType);
    /** Makes the joints, leaving out of the layout the chosen adapters that no longer join; and puts the fittings in. */
    void resolve();
    /** Fitting \p index's spot on the part in \p place nearest along and turn, free of the other fittings; none when there is none. */
    std::optional<LightsaberSpot> freeSpot(int index, int place, float along, float turn) const;
    /** Lays the grip on the body: its longest plain stretch that holds it, the strips turned clear of the fittings there where they can be. */
    void placeGrip();
    /** The first spot on the hilt free for fitting \p index: the chamber, the body, the emitter, the pommel; the flats nearest the player's first. */
    bool findFirstSpot(int index);
    /** Hands the window's components and crystal to the work. */
    void apply();
    /** Why \p components, with \p component among them, would not hang from one another; none when they would. */
    std::optional<std::string> misfit(const std::vector<std::string> &components, const std::string &component) const;
    std::optional<std::string> partMisfit(int place, const std::string &component) const;

    std::optional<std::string> adapterMisfit(int joint, const std::string &component) const;

    void buildPreviewScene();
    void refreshPreview();
    void removeShown();
    void placeShown();
    void drawStatus();
    void drawAssembly();
    void drawPreview();
    void drawChoices();
};

} // namespace game

} // namespace reone
