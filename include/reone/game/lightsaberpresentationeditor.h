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

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include <glm/glm.hpp>

#include "reone/game/lightsaberworkbench.h"
#include "reone/graphics/aabb.h"

namespace reone {

namespace game {

/**
 * DEVELOPMENT ONLY (V7E, 2026-11-30): the workbench's presentation editor, "Rearrange". While it
 * is active the bench's crafting input is suspended: a click picks an object of the workspace and
 * a drag moves it (Shift lifts it, Ctrl turns it, Alt sizes it), right-drag turns the camera mode
 * being edited and the wheel zooms it. Its panels edit the objects, the cameras, the lights, the
 * fog and the shadows, and keep, load and export presets (LightsaberWorkbench::presentationDocument).
 * Done returns to the bench with the presentation as arranged.
 *
 * It is built only with REONE_LIGHTSABER_PRESENTATION_EDITOR and made only in developer mode; the
 * workbench does nothing of it otherwise.
 */
class LightsaberPresentationEditor {
public:
    explicit LightsaberPresentationEditor(LightsaberWorkbench &bench);

    bool active() const { return _active; }
    /** Into rearranging, and out: the presentation stays as arranged. */
    void enter();
    void leave();
    /** Its frame while active: input, the selection's outline, the panels. */
    void update(float dt);

    /** Whether its panels are hidden (H), for a clean picture. */
    bool hidden() const { return _hidden; }
    void setHidden(bool hidden) { _hidden = hidden; }

    int selected() const { return _selected; }
    void select(int object);

    /** A change about to be made: the state before it is kept for undo once the change is done. */
    void beginChange();
    /** The change is done: it goes onto the undo list (if anything was begun). */
    void endChange();
    bool undo();
    bool redo();

    /** Where presets are kept: beside the engine, in lightsaber_presentation. */
    static std::filesystem::path presetFolder();
    /** Writes the presentation as \p name to the preset folder (or its exported folder); where it went, or why not. */
    std::string savePreset(const std::string &name, bool exported = false);
    /** Loads a preset by name from the preset folder; why not, if not. */
    std::optional<std::string> loadPreset(const std::string &name);

private:
    struct Snapshot {
        LightsaberWorkbench::Tuning tuning;
        LightsaberWorkbench::Presentation presentation;
    };
    enum class Drag {
        None,
        Move,
        Lift,
        Turn,
        Scale,
        Orbit,
        Pan
    };

    LightsaberWorkbench &_bench;
    bool _active {false};
    bool _hidden {false};
    int _selected {-1};
    /** The camera mode being edited and looked through. */
    int _cameraMode {LightsaberWorkbench::kBench};

    Drag _drag {Drag::None};
    glm::vec2 _dragMouse {0.0f};
    float _dragPlane {0.0f};
    glm::vec3 _dragHit {0.0f};
    glm::vec3 _dragStart {0.0f};
    float _dragYaw {0.0f};
    glm::vec3 _dragScale {1.0f};
    bool _snap {false};
    float _snapStep {0.01f};
    float _snapAngle {15.0f};
    bool _fine {false};
    bool _refitAfterChange {false};

    std::vector<Snapshot> _undo;
    std::vector<Snapshot> _redo;
    std::optional<Snapshot> _pending;

    char _presetName[64] {"my-arrangement"};
    std::vector<std::string> _presets;
    std::string _message;
    std::vector<std::string> _notes;

    Snapshot snapshot() const;
    void restore(const Snapshot &state);
    /** Called after any change: the camera put where its view now rests, if asked. */
    void changed(bool camera);

    /** The object under a ray from the camera, or -1. */
    int pickObject(const glm::vec3 &origin, const glm::vec3 &direction) const;
    /** An object's box in the world, from its models (and for the fixture, its hilt); whether it has one. */
    bool objectBox(int object, graphics::AABB &box) const;
    /** Where a ray from the camera through \p mouse meets the plane at \p height. */
    std::optional<glm::vec3> onPlane(const glm::vec2 &mouse, float height) const;

    void handleMouse();
    void handleKeys();
    void drawOutline() const;
    void drawBanner() const;
    void drawPanel();
    void drawObjects();
    void drawCameras();
    void drawLighting();
    void drawVariants();
    void drawPresets();
    void lookThrough(int view);
    /** Pans the camera mode being edited by \p moved pixels. */
    void pan(const glm::vec2 &moved);
    void refreshPresets();
    void resetObject(int object);
};

} // namespace game

} // namespace reone
