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

#include "reone/game/lightsaberpresentationeditor.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <fstream>
#include <limits>
#include <sstream>

#include <glm/gtc/matrix_transform.hpp>
#include <imgui.h>

#include "reone/graphics/aabb.h"
#include "reone/scene/node/light.h"
#include "reone/scene/node/model.h"

using namespace reone::graphics;
using namespace reone::scene;

namespace reone {

namespace game {

namespace {

using Bench = LightsaberWorkbench;

constexpr size_t kUndoDepth = 64;
constexpr char kPresetFolder[] = "lightsaber_presentation";
const ImU32 kOutline = IM_COL32(255, 196, 64, 255);

struct CameraMode {
    int view;
    const char *label;
};
const std::array<CameraMode, 5> kCameraModes {{
    {Bench::kBench, "Default (crafting hub)"},
    {Bench::kDrawer, "Component browsing"},
    {Bench::kInternals, "Internal configuration"},
    {Bench::kInspect, "Close inspection"},
    {Bench::kConstruct, "Construction"},
}};

const char *objectLabel(int object) {
    static const std::array<const char *, Bench::kPresentedCount> labels {
        "Manuscript", "Holocron", "Internals cloth", "Precision instruments", "Task-light housing", "Construction station",
        "Component channel", "Hilt fixture (supports)", "Stone table", "Mechanical internals", "Tool A (scanner)", "Tool B (driver)",
        "Tool C (tweezers)", "Tool D (spanner)"};
    return object >= 0 && object < Bench::kPresentedCount ? labels[object] : "(none)";
}

std::string cleanName(const std::string &name) {
    std::string clean;
    for (const char c : name) {
        clean += std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' ? c : '-';
    }
    return clean.empty() ? std::string("preset") : clean;
}

} // namespace

LightsaberPresentationEditor::LightsaberPresentationEditor(LightsaberWorkbench &bench) :
    _bench(bench) {
}

std::filesystem::path LightsaberPresentationEditor::presetFolder() {
    return std::filesystem::current_path() / kPresetFolder;
}

// MODE

void LightsaberPresentationEditor::enter() {
    if (_active || _bench._assembly) {
        return;
    }
    _active = true;
    _hidden = false;
    _drag = Drag::None;
    // nothing of the crafting stays pointed at or half done
    _bench._hovered = 0;
    _bench._hoveredHilt = false;
    _bench._hoveredCloth = false;
    _bench._hoveredChest = false;
    _bench._hoveredDrawerItem = -1;
    _bench._hoveredPlace = -1;
    _bench._hoveredFitting = -1;
    _bench._placing = -1;
    _bench._placingSpot.reset();
    _cameraMode = Bench::kBench;
    for (const auto &mode : kCameraModes) {
        if (mode.view == _bench._viewName) {
            _cameraMode = mode.view;
        }
    }
    refreshPresets();
    _message = "Rearranging: nothing is crafted until Done.";
}

void LightsaberPresentationEditor::leave() {
    if (!_active) {
        return;
    }
    _drag = Drag::None;
    endChange();
    _active = false;
    _hidden = false;
    if (_bench.inspecting()) {
        _bench.leaveInspection();
    }
    if (_bench._chestOpen) {
        _bench.closeChest();
    }
    if (_bench._viewName == Bench::kInternals) {
        _bench.closeInternals();
    }
    _bench.setView(Bench::kBench);
    ImGui::GetIO().MouseDrawCursor = true;
}

void LightsaberPresentationEditor::select(int object) {
    _selected = object >= 0 && object < Bench::kPresentedCount ? object : -1;
}

// UNDO

LightsaberPresentationEditor::Snapshot LightsaberPresentationEditor::snapshot() const {
    return Snapshot {_bench._tuning, _bench._presentation};
}

void LightsaberPresentationEditor::restore(const Snapshot &state) {
    _bench._tuning = state.tuning;
    _bench._presentation = state.presentation;
    _bench.settleView();
}

void LightsaberPresentationEditor::beginChange() {
    if (!_pending) {
        _pending = snapshot();
    }
}

void LightsaberPresentationEditor::endChange() {
    if (!_pending) {
        return;
    }
    _undo.push_back(*_pending);
    if (_undo.size() > kUndoDepth) {
        _undo.erase(_undo.begin());
    }
    _redo.clear();
    _pending.reset();
}

bool LightsaberPresentationEditor::undo() {
    endChange();
    if (_undo.empty()) {
        return false;
    }
    _redo.push_back(snapshot());
    restore(_undo.back());
    _undo.pop_back();
    return true;
}

bool LightsaberPresentationEditor::redo() {
    endChange();
    if (_redo.empty()) {
        return false;
    }
    _undo.push_back(snapshot());
    restore(_redo.back());
    _redo.pop_back();
    return true;
}

void LightsaberPresentationEditor::changed(bool camera) {
    if (camera || _refitAfterChange) {
        _bench.settleView();
    }
}

// PRESETS

void LightsaberPresentationEditor::refreshPresets() {
    _presets.clear();
    std::error_code error;
    for (const auto &entry : std::filesystem::directory_iterator(presetFolder(), error)) {
        if (entry.is_regular_file() && entry.path().extension() == ".json") {
            _presets.push_back(entry.path().stem().string());
        }
    }
    // exported layouts load as presets do
    for (const auto &entry : std::filesystem::directory_iterator(presetFolder() / "exported", error)) {
        if (entry.is_regular_file() && entry.path().extension() == ".json") {
            _presets.push_back("exported/" + entry.path().stem().string());
        }
    }
    std::sort(_presets.begin(), _presets.end());
}

std::string LightsaberPresentationEditor::savePreset(const std::string &name, bool exported) {
    const std::string clean = cleanName(name);
    std::filesystem::path folder = presetFolder();
    std::string file = clean;
    if (exported) {
        folder /= "exported";
        const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
        char stamp[32];
        std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", std::localtime(&now));
        file += std::string("-") + stamp;
    }
    std::error_code error;
    std::filesystem::create_directories(folder, error);
    const auto path = folder / (file + ".json");
    std::ofstream out(path, std::ios::binary);
    if (!out) {
        return "Could not write " + path.string();
    }
    out << _bench.presentationDocument(clean);
    refreshPresets();
    return (exported ? "Exported to " : "Saved ") + path.string();
}

std::optional<std::string> LightsaberPresentationEditor::loadPreset(const std::string &name) {
    const bool exported = name.rfind("exported/", 0) == 0;
    const auto path = exported ? presetFolder() / "exported" / (cleanName(name.substr(9)) + ".json") : presetFolder() / (cleanName(name) + ".json");
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return "No preset " + path.string();
    }
    std::stringstream text;
    text << in.rdbuf();
    const Snapshot before = snapshot();
    _notes.clear();
    if (auto refused = _bench.applyPresentationDocument(text.str(), _notes)) {
        return refused;
    }
    _undo.push_back(before);
    _redo.clear();
    _bench.settleView();
    return std::nullopt;
}

// PICKING

bool LightsaberPresentationEditor::objectBox(int object, AABB &box) const {
    box = AABB();
    const int current = _bench.envSet();
    if (current < 0) {
        return false;
    }
    bool any = false;
    auto add = [&box, &any](const std::shared_ptr<ModelSceneNode> &node) {
        if (node && node->isEnabled()) {
            box.expand(node->aabb() * node->absoluteTransform());
            any = true;
        }
    };
    auto setOf = [this](int which) -> const Bench::EnvSet * {
        const int index = _bench.setFor(which);
        return index >= 0 ? &_bench._envSets[index] : nullptr;
    };
    const auto &set = _bench._envSets[current];
    switch (object) {
    case Bench::kPresentManuscript:
        add(set.book);
        break;
    case Bench::kPresentHolocron:
        add(set.holocron);
        break;
    case Bench::kPresentInstruments:
        add(set.tools);
        break;
    case Bench::kPresentCloth:
        if (const auto *chosen = setOf(object)) {
            add(chosen->cloth);
        }
        break;
    case Bench::kPresentTaskLight:
        if (const auto *chosen = setOf(object)) {
            add(chosen->lamp);
        }
        break;
    case Bench::kPresentStation:
        if (const auto *chosen = setOf(object)) {
            add(chosen->station);
        }
        break;
    case Bench::kPresentChannel:
        if (const auto *chosen = setOf(object)) {
            add(chosen->cover);
        }
        add(_bench._channel);
        break;
    case Bench::kPresentFixture: {
        if (const auto *chosen = setOf(object)) {
            add(chosen->clamps[0]);
            add(chosen->clamps[1]);
        }
        // the hilt on it
        const glm::vec3 start = _bench.fixtureStart();
        const float length = std::max(0.1f, _bench.hiltLength());
        box.expand(start + glm::vec3(0.0f, -0.03f, -0.03f));
        box.expand(start + glm::vec3(length, 0.03f, 0.03f));
        any = true;
        break;
    }
    case Bench::kPresentTable:
        if (const auto *chosen = setOf(object)) {
            add(chosen->table);
        }
        break;
    case Bench::kPresentMechanics: {
        AABB mechanics;
        if (_bench.mechanicsBox(mechanics)) {
            box.expand(mechanics);
            any = true;
        }
        break;
    }
    case Bench::kPresentToolA:
    case Bench::kPresentToolB:
    case Bench::kPresentToolC:
    case Bench::kPresentToolD:
        add(set.toolset[object - Bench::kPresentToolA]);
        break;
    default:
        break;
    }
    return any;
}

int LightsaberPresentationEditor::pickObject(const glm::vec3 &origin, const glm::vec3 &direction) const {
    const glm::vec3 inverse(1.0f / direction.x, 1.0f / direction.y, 1.0f / direction.z);
    int picked = -1;
    float nearest = std::numeric_limits<float>::max();
    // the table last: anything on it comes first
    for (int object = 0; object < Bench::kPresentedCount; ++object) {
        if (object == Bench::kPresentTable) {
            continue;
        }
        AABB box;
        float distance = 0.0f;
        // the station's box holds the fixture and the channel: they win where they are
        const float bias = object == Bench::kPresentStation ? 0.02f : 0.0f;
        if (objectBox(object, box) && box.raycast(origin, inverse, 100.0f, distance) && distance + bias < nearest) {
            nearest = distance + bias;
            picked = object;
        }
    }
    if (picked < 0) {
        AABB box;
        float distance = 0.0f;
        if (objectBox(Bench::kPresentTable, box) && box.raycast(origin, inverse, 100.0f, distance)) {
            picked = Bench::kPresentTable;
        }
    }
    return picked;
}

std::optional<glm::vec3> LightsaberPresentationEditor::onPlane(const glm::vec2 &mouse, float height) const {
    _bench.pick(mouse, nullptr);
    const glm::vec3 origin = _bench._rayOrigin;
    const glm::vec3 direction = _bench._rayDirection;
    if (std::abs(direction.z) < 1e-5f) {
        return std::nullopt;
    }
    const float along = (height - origin.z) / direction.z;
    if (along <= 0.0f) {
        return std::nullopt;
    }
    return origin + direction * along;
}

// INPUT

void LightsaberPresentationEditor::handleKeys() {
    const ImGuiIO &io = ImGui::GetIO();
    if (io.WantTextInput) {
        return;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_H, false)) {
        _hidden = !_hidden;
    }
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Z, false)) {
        if (io.KeyShift ? redo() : undo()) {
            _message = io.KeyShift ? "Redone" : "Undone";
        }
    }
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Y, false) && redo()) {
        _message = "Redone";
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        select(-1);
    }
    // the arrow keys nudge the selected object over the table: a centimetre, a couple of millimetres fine
    if (_selected >= 0 && _selected != Bench::kPresentTable && !io.KeyCtrl) {
        glm::vec2 by(0.0f);
        by.x = ImGui::IsKeyPressed(ImGuiKey_RightArrow) ? 1.0f : ImGui::IsKeyPressed(ImGuiKey_LeftArrow) ? -1.0f : 0.0f;
        by.y = ImGui::IsKeyPressed(ImGuiKey_UpArrow) ? 1.0f : ImGui::IsKeyPressed(ImGuiKey_DownArrow) ? -1.0f : 0.0f;
        if (by != glm::vec2(0.0f)) {
            beginChange();
            const float step = _fine || io.KeyShift ? 0.002f : 0.01f;
            _bench.placeObject(_selected, _bench.objectPosition(_selected) + glm::vec3(by * step, 0.0f));
            endChange();
            changed(false);
        }
    }
}

void LightsaberPresentationEditor::handleMouse() {
    ImGuiIO &io = ImGui::GetIO();
    const glm::vec2 mouse(io.MousePos.x, io.MousePos.y);
    const bool overPanels = io.WantCaptureMouse && _drag == Drag::None;
    if (!overPanels && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        _bench.pick(mouse, nullptr);
        const int object = pickObject(_bench._rayOrigin, _bench._rayDirection);
        select(object);
        if (object >= 0 && object != Bench::kPresentTable) {
            _drag = io.KeyShift && Bench::objectLifts(object)   ? Drag::Lift
                    : io.KeyCtrl && Bench::objectTurns(object)  ? Drag::Turn
                    : io.KeyAlt && Bench::objectScales(object)  ? Drag::Scale
                                                                : Drag::Move;
            _dragMouse = mouse;
            _dragStart = _bench.objectPosition(object);
            _dragYaw = _bench.objectYaw(object);
            _dragScale = _bench._presentation.dress[object].scale;
            // the plane the object lies in: dragging follows the table however the camera looks
            _dragPlane = _dragStart.z;
            const auto hit = onPlane(mouse, _dragPlane);
            if (hit) {
                _dragHit = *hit;
            } else if (_drag == Drag::Move) {
                _drag = Drag::None;
            }
        }
    }
    if (!overPanels && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        // Shift: pan, as Blender's Shift and the middle button
        _drag = io.KeyShift ? Drag::Pan : Drag::Orbit;
        _dragMouse = mouse;
    }
    if (!overPanels && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) {
        _drag = Drag::Pan;
        _dragMouse = mouse;
    }
    if (_drag == Drag::Pan && (ImGui::IsMouseDown(ImGuiMouseButton_Middle) || ImGui::IsMouseDown(ImGuiMouseButton_Right))) {
        const glm::vec2 moved(io.MouseDelta.x, io.MouseDelta.y);
        if (glm::length(moved) > 0.0f) {
            beginChange();
            pan(moved);
        }
    }
    const float slow = _fine ? 0.25f : 1.0f;
    if (_drag != Drag::None && _drag != Drag::Orbit && _selected >= 0 && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        const glm::vec2 moved = mouse - _dragMouse;
        if (glm::length(moved) > 0.0f) {
            beginChange();
        }
        if (_drag == Drag::Move) {
            if (const auto hit = onPlane(mouse, _dragPlane)) {
                glm::vec3 position = _dragStart + glm::vec3(glm::vec2(*hit - _dragHit) * slow, 0.0f);
                if (_snap && _snapStep > 0.0f) {
                    position.x = std::round(position.x / _snapStep) * _snapStep;
                    position.y = std::round(position.y / _snapStep) * _snapStep;
                }
                _bench.placeObject(_selected, position);
            }
        } else if (_drag == Drag::Lift) {
            float lift = -moved.y * 0.0015f * _bench._view.distance * slow;
            if (_snap && _snapStep > 0.0f) {
                lift = std::round(lift / _snapStep) * _snapStep;
            }
            _bench.placeObject(_selected, _dragStart + glm::vec3(0.0f, 0.0f, lift));
        } else if (_drag == Drag::Turn) {
            float yaw = _dragYaw - moved.x * 0.5f * slow;
            if (_snap && _snapAngle > 0.0f) {
                yaw = std::round(yaw / _snapAngle) * _snapAngle;
            }
            _bench.turnObject(_selected, yaw);
        } else if (_drag == Drag::Scale) {
            const float factor = std::clamp(1.0f + moved.x * 0.004f * slow, 0.1f, 4.0f);
            _bench._presentation.dress[_selected].scale = glm::clamp(_dragScale * factor, glm::vec3(0.1f), glm::vec3(4.0f));
        }
        changed(false);
    }
    if (_drag == Drag::Orbit && ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
        const glm::vec2 moved(io.MouseDelta.x, io.MouseDelta.y);
        if (glm::length(moved) > 0.0f) {
            beginChange();
            auto &view = _bench._tuning.views[_cameraMode];
            view.yaw = std::remainder(view.yaw - moved.x * _bench._tuning.orbitPerPixel * slow, 360.0f);
            view.pitch = std::clamp(view.pitch + moved.y * _bench._tuning.orbitPerPixel * slow, -10.0f, 89.0f);
            changed(true);
        }
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::IsMouseDown(ImGuiMouseButton_Right) && !ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
        _drag = Drag::None;
    }
    if (!io.WantCaptureMouse && io.MouseWheel != 0.0f) {
        beginChange();
        const float wheel = io.MouseWheel;
        if (io.KeyAlt && _selected >= 0 && Bench::objectScales(_selected)) {
            auto &scale = _bench._presentation.dress[_selected].scale;
            scale = glm::clamp(scale * (1.0f + 0.05f * wheel * slow), glm::vec3(0.1f), glm::vec3(4.0f));
            changed(false);
        } else {
            // nearer or further: a fitted view keeps less or more room about what it fits
            auto &tuning = _bench._tuning;
            const float step = 0.01f * wheel * slow;
            if (_cameraMode == Bench::kBench && tuning.benchFit) {
                tuning.benchFitMargin = std::clamp(tuning.benchFitMargin - step, -0.2f, 0.2f);
            } else if (_cameraMode == Bench::kDrawer && tuning.buildFit) {
                tuning.buildFitMargin = std::clamp(tuning.buildFitMargin - step, -0.2f, 0.2f);
            } else if (_cameraMode == Bench::kInternals && tuning.internalsFit) {
                tuning.internalsFitMargin = std::clamp(tuning.internalsFitMargin - step, -0.2f, 0.3f);
            } else if (_cameraMode == Bench::kInspect) {
                tuning.inspectMargin = std::clamp(tuning.inspectMargin * (1.0f - 0.06f * wheel * slow), 1.0f, 3.0f);
            } else if (_cameraMode == Bench::kConstruct) {
                tuning.assemblyCameraWide = std::clamp(tuning.assemblyCameraWide * (1.0f - 0.06f * wheel * slow), 1.0f, 4.0f);
            } else {
                auto &distance = tuning.views[_cameraMode].distance;
                distance = std::clamp(distance * (1.0f - 0.08f * wheel * slow), 0.15f, 6.0f);
            }
            changed(true);
        }
    }
}

// FRAME

void LightsaberPresentationEditor::update(float dt) {
    ImGuiIO &io = ImGui::GetIO();
    io.MouseDrawCursor = !_hidden;
    handleKeys();
    handleMouse();
    if (!_hidden) {
        drawOutline();
        drawBanner();
        drawPanel();
    }
    // a change is done once nothing is held
    if (_pending && _drag == Drag::None && !ImGui::IsAnyItemActive() && !io.MouseDown[0] && !io.MouseDown[1] && !io.MouseDown[2]) {
        endChange();
    }
}

void LightsaberPresentationEditor::drawOutline() const {
    if (_selected < 0) {
        return;
    }
    AABB box;
    if (!objectBox(_selected, box)) {
        return;
    }
    // the box's edges on the screen: the selection is told without touching its materials
    const glm::vec3 low = box.min();
    const glm::vec3 high = box.max();
    std::array<std::optional<glm::vec2>, 8> corners;
    for (int i = 0; i < 8; ++i) {
        corners[i] = _bench.toScreen(glm::vec3(i & 1 ? high.x : low.x, i & 2 ? high.y : low.y, i & 4 ? high.z : low.z));
    }
    auto *draw = ImGui::GetForegroundDrawList();
    static const int edges[12][2] {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {0, 2}, {1, 3}, {4, 6}, {5, 7}, {0, 4}, {1, 5}, {2, 6}, {3, 7}};
    for (const auto &edge : edges) {
        if (corners[edge[0]] && corners[edge[1]]) {
            draw->AddLine(ImVec2(corners[edge[0]]->x, corners[edge[0]]->y), ImVec2(corners[edge[1]]->x, corners[edge[1]]->y), kOutline, 2.0f);
        }
    }
    if (const auto top = _bench.toScreen(glm::vec3((low.x + high.x) * 0.5f, (low.y + high.y) * 0.5f, high.z))) {
        draw->AddText(ImVec2(top->x, top->y - 24.0f), kOutline, objectLabel(_selected));
    }
}

void LightsaberPresentationEditor::drawBanner() const {
    auto *draw = ImGui::GetForegroundDrawList();
    const char *text = "REARRANGE - crafting suspended\ndrag: move  Shift: lift  Ctrl: turn  Alt: size  right-drag: turn  middle-drag: pan  H: hide";
    const ImVec2 size = ImGui::CalcTextSize(text);
    const ImVec2 at(ImGui::GetIO().DisplaySize.x - size.x - 16.0f, 6.0f);
    draw->AddRectFilled(ImVec2(at.x - 10.0f, at.y - 4.0f), ImVec2(at.x + size.x + 10.0f, at.y + size.y + 4.0f), IM_COL32(120, 60, 0, 220), 4.0f);
    draw->AddText(at, IM_COL32(255, 230, 160, 255), text);
}

// Pans the camera mode being edited: the picture follows the pointer. A mode fitted to the screen
// moves its lens shift (the fit finds its distance and middle again on any screen); any other moves
// its target offset, the camera and its target together in the viewing plane, the turn and distance
// kept. Both are the mode's saved parameters.
void LightsaberPresentationEditor::pan(const glm::vec2 &moved) {
    const int mode = _cameraMode;
    const glm::vec2 size(_bench._size);
    if (size.x <= 0.0f || size.y <= 0.0f) {
        return;
    }
    const float slow = _fine ? 0.25f : 1.0f;
    if (_bench.fitsScreen(mode)) {
        auto &shift = _bench._presentation.lensShift[mode];
        shift += glm::vec2(2.0f * moved.x / size.x, -2.0f * moved.y / size.y) * slow;
        shift = glm::clamp(shift, glm::vec2(-0.8f), glm::vec2(0.8f));
    } else {
        auto &view = _bench._tuning.views[mode];
        glm::vec2 unused;
        const auto home = _bench.homeView(mode, unused);
        const float yaw = glm::radians(home.yaw);
        const float pitch = glm::radians(home.pitch);
        const glm::vec3 back(std::sin(yaw) * std::cos(pitch), -std::cos(yaw) * std::cos(pitch), std::sin(pitch));
        const glm::vec3 right = glm::normalize(glm::cross(-back, glm::vec3(0.0f, 0.0f, 1.0f)));
        const glm::vec3 up = glm::cross(right, -back);
        // a pixel at the target's distance, so the target stays under the pointer
        const float perPixel = 2.0f * home.distance * std::tan(glm::radians(_bench.fieldOfViewOf(mode)) * 0.5f) / size.y;
        view.focus += (-moved.x * right + moved.y * up) * perPixel * slow;
    }
    changed(true);
}

void LightsaberPresentationEditor::lookThrough(int view) {
    _cameraMode = view;
    if (view != Bench::kInspect && _bench.inspecting()) {
        _bench.leaveInspection();
    }
    if (view != Bench::kDrawer && _bench._chestOpen) {
        _bench.closeChest();
    }
    if (view != Bench::kInternals && _bench._viewName == Bench::kInternals) {
        _bench.closeInternals();
    }
    if (view == Bench::kDrawer) {
        _bench.openChest();
    } else if (view == Bench::kInternals) {
        _bench.openInternals();
    } else if (view == Bench::kInspect) {
        _bench.enterInspection();
    } else {
        _bench.setView(view);
    }
    _bench.settleView();
}

void LightsaberPresentationEditor::resetObject(int object) {
    beginChange();
    Bench::Tuning baseline = _bench.presentationBaseline();
    const Bench::Tuning kept = _bench._tuning;
    // where the baseline has it, the object moved there with what depends on it
    _bench._tuning = baseline;
    const glm::vec3 position = _bench.objectPosition(object);
    const float yaw = _bench.objectYaw(object);
    _bench._tuning = kept;
    _bench._presentation.dress[object] = Bench::Dress();
    if (object == Bench::kPresentStation) {
        _bench._presentation.stationOffset = glm::vec3(0.0f);
    }
    _bench.placeObject(object, Bench::objectLifts(object) || object == Bench::kPresentFixture ? position : glm::vec3(position.x, position.y, 0.0f));
    _bench.turnObject(object, yaw);
    endChange();
    changed(false);
}

// PANELS

void LightsaberPresentationEditor::drawPanel() {
    ImGuiIO &io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(10.0f, 40.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(std::min(io.DisplaySize.x * 0.5f, ImGui::GetFontSize() * 25.0f), io.DisplaySize.y * 0.86f), ImGuiCond_FirstUseEver);
    ImGui::Begin("Rearrange (developer)", nullptr, ImGuiWindowFlags_NoCollapse);
    if (ImGui::Button("Done")) {
        ImGui::End();
        leave();
        return;
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(_undo.empty() && !_pending);
    if (ImGui::Button("Undo")) {
        undo();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(_redo.empty());
    if (ImGui::Button("Redo")) {
        redo();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Hide UI (H)")) {
        _hidden = true;
    }
    // V7I: the baseline of the layout in use first (V7H's on c3h); the others beside it
    const std::string current = _bench.presentationLayout();
    auto reset = [this](const std::string &layout) {
        beginChange();
        _bench.resetPresentation(layout);
        endChange();
        _bench.settleView();
        _message = std::string("Back to the ") + LightsaberWorkbench::baselineName(layout) + " baseline, layout " + layout + " (Undo to return)";
    };
    if (ImGui::Button((std::string("Reset to ") + LightsaberWorkbench::baselineName(current)).c_str())) {
        reset(current);
    }
    ImGui::SameLine();
    ImGui::TextDisabled("or");
    for (const char *layout : {"c3k", "c3w", "c3g", "c3h"}) {
        if (current == layout) {
            continue;
        }
        ImGui::SameLine();
        if (ImGui::SmallButton((std::string(LightsaberWorkbench::baselineName(layout)) + "##reset").c_str())) {
            reset(layout);
        }
    }
    if (!_message.empty()) {
        ImGui::TextWrapped("%s", _message.c_str());
    }
    for (const auto &note : _notes) {
        ImGui::TextDisabled("  %s", note.c_str());
    }
    drawPresets();
    ImGui::Separator();
    if (ImGui::BeginTabBar("rearrange")) {
        if (ImGui::BeginTabItem("Objects")) {
            drawObjects();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Cameras")) {
            drawCameras();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Lighting")) {
            drawLighting();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Variants")) {
            drawVariants();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::End();
}

void LightsaberPresentationEditor::drawPresets() {
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 10.0f);
    ImGui::InputText("##name", _presetName, sizeof(_presetName));
    if (ImGui::Button("Save preset")) {
        _notes.clear();
        _message = savePreset(_presetName);
    }
    ImGui::SameLine();
    if (ImGui::Button("Export layout")) {
        _notes.clear();
        _message = savePreset(_presetName, true);
    }
    ImGui::SameLine();
    if (ImGui::Button("Load preset...")) {
        refreshPresets();
        ImGui::OpenPopup("presets");
    }
    if (ImGui::BeginPopup("presets")) {
        if (_presets.empty()) {
            ImGui::TextDisabled("No presets in %s", presetFolder().string().c_str());
        }
        for (const auto &preset : _presets) {
            if (ImGui::Selectable(preset.c_str())) {
                const auto refused = loadPreset(preset);
                _message = refused ? "Not loaded: " + *refused : "Loaded " + preset + (_notes.empty() ? std::string() : " (with notes)");
                if (!refused) {
                    std::snprintf(_presetName, sizeof(_presetName), "%s", preset.c_str());
                }
            }
        }
        ImGui::EndPopup();
    }
    ImGui::TextDisabled("Presets: %s (Export layout: its exported folder)", presetFolder().string().c_str());
    // what this arrangement needs to be made permanent, as an export records it
    if (ImGui::CollapsingHeader("For production: what this arrangement needs")) {
        const auto changes = _bench.productionChanges();
        if (changes.empty()) {
            ImGui::TextDisabled("Nothing: this is the V7D baseline.");
        }
        for (const auto &change : changes) {
            const bool configuration = change.how == LightsaberWorkbench::Production::Configuration;
            const ImVec4 colour = configuration ? ImVec4(0.6f, 0.9f, 0.6f, 1.0f)
                                  : change.how == LightsaberWorkbench::Production::Geometry ? ImVec4(1.0f, 0.75f, 0.4f, 1.0f)
                                                                                           : ImVec4(1.0f, 0.55f, 0.45f, 1.0f);
            ImGui::TextColored(colour, "%s: %s", configuration ? "configuration" : change.how == LightsaberWorkbench::Production::Geometry ? "geometry" : "light map",
                               change.what.c_str());
            ImGui::TextDisabled("    %s", change.detail.c_str());
        }
    }
}

void LightsaberPresentationEditor::drawObjects() {
    auto &bench = _bench;
    auto &dress = bench._presentation.dress;
    ImGui::Checkbox("Snap", &_snap);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 4.0f);
    float stepCm = _snapStep * 100.0f;
    if (ImGui::DragFloat("cm", &stepCm, 0.1f, 0.1f, 10.0f, "%.1f")) {
        _snapStep = stepCm * 0.01f;
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 4.0f);
    ImGui::DragFloat("deg", &_snapAngle, 0.5f, 1.0f, 90.0f, "%.0f");
    ImGui::SameLine();
    ImGui::Checkbox("Fine", &_fine);
    ImGui::Checkbox("Refit the camera after each change", &_refitAfterChange);
    ImGui::SameLine();
    if (ImGui::SmallButton("Refit now")) {
        _bench.settleView();
    }
    ImGui::Separator();
    for (int object = 0; object < Bench::kPresentedCount; ++object) {
        ImGui::PushID(object);
        bool visible = dress[object].visible;
        if (ImGui::Checkbox("##visible", &visible)) {
            beginChange();
            dress[object].visible = visible;
            endChange();
        }
        ImGui::SameLine();
        if (ImGui::Selectable(objectLabel(object), _selected == object)) {
            select(object);
        }
        ImGui::PopID();
    }
    ImGui::Separator();
    if (_selected < 0) {
        ImGui::TextDisabled("Click an object in the scene, or in the list.");
        return;
    }
    const int object = _selected;
    ImGui::Text("%s", objectLabel(object));
    if (object != Bench::kPresentTable) {
        glm::vec3 position = bench.objectPosition(object);
        const glm::vec3 before = position;
        ImGui::DragFloat2("position x, y (m)", &position.x, 0.002f, -3.0f, 3.0f, "%.3f");
        if (Bench::objectLifts(object)) {
            ImGui::DragFloat(object == Bench::kPresentFixture ? "hilt axis height (m)" : "height (m)", &position.z, 0.001f, -0.05f, 0.5f, "%.3f");
        }
        if (position != before) {
            beginChange();
            bench.placeObject(object, position);
            changed(false);
        }
        if (Bench::objectTurns(object)) {
            float yaw = bench.objectYaw(object);
            if (ImGui::DragFloat("turn (deg)", &yaw, 0.5f, -180.0f, 180.0f, "%.1f")) {
                beginChange();
                bench.turnObject(object, yaw);
                changed(false);
            }
        }
        if (Bench::objectScales(object)) {
            float size = dress[object].scale.y;
            if (ImGui::DragFloat("size", &size, 0.005f, 0.1f, 4.0f, "%.3f")) {
                beginChange();
                const float length = object == Bench::kPresentTaskLight ? dress[object].scale.x / std::max(0.1f, dress[object].scale.y) : 1.0f;
                dress[object].scale = glm::vec3(size * length, size, size);
                changed(false);
            }
        }
    }
    switch (object) {
    case Bench::kPresentCloth:
        ImGui::TextWrapped("The internals, crystals, their picking and their shadows lie about the cloth and move with it.");
        break;
    case Bench::kPresentTaskLight: {
        float length = dress[object].scale.x;
        if (ImGui::DragFloat("housing length", &length, 0.005f, 0.2f, 3.0f, "%.3f")) {
            beginChange();
            dress[object].scale.x = length;
        }
        bool follows = bench._presentation.taskLightFollows;
        if (ImGui::Checkbox("its light moves with the housing", &follows)) {
            beginChange();
            bench._presentation.taskLightFollows = follows;
            if (!follows) {
                // the light stays where the housing is now
                bench._presentation.taskLightAt = glm::vec4(bench._tuning.lampAt, dress[object].yaw);
            }
        }
        break;
    }
    case Bench::kPresentStation: {
        float footprint[2] {dress[object].scale.x, dress[object].scale.y};
        if (ImGui::DragFloat2("platform footprint (x, y)", footprint, 0.005f, 0.4f, 2.0f, "%.3f")) {
            beginChange();
            dress[object].scale.x = footprint[0];
            dress[object].scale.y = footprint[1];
        }
        ImGui::TextWrapped("Moving the station moves the fixture, the hilt, the channel and their picking with it. The footprint "
                           "scales the platform model only, a preview: the lightsaber keeps its size, the table's cut and light map "
                           "are not remade (make_enclave.py --v2: CUT, build_station_v2, then the table).");
        break;
    }
    case Bench::kPresentChannel: {
        float cover[2] {dress[object].scale.x, dress[object].scale.y};
        if (ImGui::DragFloat2("cover width, depth", cover, 0.005f, 0.3f, 2.5f, "%.3f")) {
            beginChange();
            dress[object].scale.x = cover[0];
            dress[object].scale.y = cover[1];
        }
        float tray[2] {bench._tuning.trayScaleX, bench._tuning.trayScaleY};
        if (ImGui::DragFloat2("tray width, depth", tray, 0.005f, 0.2f, 3.0f, "%.3f")) {
            beginChange();
            bench._tuning.trayScaleX = tray[0];
            bench._tuning.trayScaleY = tray[1];
        }
        ImGui::TextWrapped("The channel's tray, its parts and their picking move with it; the cover too.");
        break;
    }
    case Bench::kPresentFixture: {
        float supportAt = bench._tuning.supportAt;
        if (ImGui::DragFloat("supports along the hilt", &supportAt, 0.002f, 0.05f, 0.45f, "%.3f")) {
            beginChange();
            bench._tuning.supportAt = supportAt;
        }
        ImGui::TextWrapped("The fixture moves about on the station: the hilt and the construction's anchors go with it, the "
                           "station and the channel's cover stay. Its height is the hilt's axis: the clamps stretch to it "
                           "within their limits.");
        break;
    }
    case Bench::kPresentTable:
        ImGui::TextWrapped("The table is architecture: its visibility and its variant only (Variants).");
        break;
    default:
        break;
    }
    if (ImGui::Button("Reset this object to V7D")) {
        resetObject(object);
    }
}

void LightsaberPresentationEditor::drawCameras() {
    auto &tuning = _bench._tuning;
    for (const auto &mode : kCameraModes) {
        if (ImGui::RadioButton(mode.label, _cameraMode == mode.view)) {
            lookThrough(mode.view);
        }
    }
    const int view = _cameraMode;
    auto &home = tuning.views[view];
    const bool looking = _bench._viewName == view;
    if (!looking) {
        ImGui::TextDisabled("(not looking through it: choose it above)");
    }
    bool camera = false;
    auto drag = [this, &camera](const char *label, float &value, float speed, float low, float high, const char *format) {
        float edited = value;
        if (ImGui::DragFloat(label, &edited, speed, low, high, format)) {
            beginChange();
            value = std::clamp(edited, low, high);
            camera = true;
        }
    };
    auto check = [this, &camera](const char *label, bool &value) {
        bool edited = value;
        if (ImGui::Checkbox(label, &edited)) {
            beginChange();
            value = edited;
            camera = true;
        }
    };
    drag("azimuth (deg)", home.yaw, 0.25f, -180.0f, 180.0f, "%.1f");
    drag("elevation (deg)", home.pitch, 0.25f, -10.0f, 89.0f, "%.1f");
    bool fitted = false;
    if (view == Bench::kBench) {
        check("fitted to the screen", tuning.benchFit);
        fitted = tuning.benchFit;
    } else if (view == Bench::kDrawer) {
        check("fitted to the screen", tuning.buildFit);
        fitted = tuning.buildFit;
    } else if (view == Bench::kInternals) {
        check("fitted to the screen", tuning.internalsFit);
        fitted = tuning.internalsFit;
    }
    if (view == Bench::kInspect) {
        drag("room about the hilt", tuning.inspectMargin, 0.01f, 1.0f, 3.0f, "%.2f");
        ImGui::TextDisabled("Its distance is found from the hilt's length.");
    } else if (view == Bench::kConstruct) {
        drag("room about the hilt", tuning.assemblyCameraWide, 0.01f, 1.0f, 4.0f, "%.2f");
        ImGui::TextDisabled("Its distance is found from the hilt; the choreography's own moves add to these.");
    } else if (fitted) {
        float *margin = view == Bench::kBench ? &tuning.benchFitMargin : view == Bench::kDrawer ? &tuning.buildFitMargin : &tuning.internalsFitMargin;
        drag("margin (share of screen)", *margin, 0.001f, -0.2f, 0.3f, "%.3f");
        if (view == Bench::kBench) {
            drag("headroom at the top", tuning.benchHeadroom, 0.001f, 0.0f, 0.4f, "%.3f");
        }
        ImGui::TextDisabled("Fitted: its distance and shift are found for this screen's shape (now %.2f m).", _bench._view.distance);
    } else {
        drag("distance (m)", home.distance, 0.005f, 0.15f, 6.0f, "%.3f");
    }
    const char *target = view == Bench::kInternals ? "the cloth" : view == Bench::kInspect || view == Bench::kConstruct ? "the hilt's middle" : "the fixture";
    ImGui::Text("target: %s", target);
    float offset[3] {home.focus.x, home.focus.y, home.focus.z};
    if (ImGui::DragFloat3("target offset (m)", offset, 0.002f, -1.0f, 1.0f, "%.3f")) {
        beginChange();
        home.focus = glm::vec3(offset[0], offset[1], offset[2]);
        camera = true;
    }
    float *fieldOfView = view == Bench::kBench       ? &tuning.benchFieldOfView
                         : view == Bench::kDrawer    ? &tuning.buildFieldOfView
                         : view == Bench::kInternals ? &tuning.internalsFieldOfView
                         : view == Bench::kInspect   ? &tuning.inspectFieldOfView
                                                     : &tuning.constructFieldOfView;
    drag("field of view (deg; 0 = the bench's own)", *fieldOfView, 0.1f, 0.0f, 90.0f, "%.1f");
    auto &shift = _bench._presentation.lensShift[view];
    float lens[2] {shift.x, shift.y};
    if (ImGui::DragFloat2("lens shift", lens, 0.002f, -0.8f, 0.8f, "%.3f")) {
        beginChange();
        shift = glm::vec2(lens[0], lens[1]);
        camera = true;
    }
    if (ImGui::Button("Recentre (no pan)")) {
        beginChange();
        home.focus = glm::vec3(0.0f);
        _bench._presentation.lensShift[view] = glm::vec2(0.0f);
        camera = true;
    }
    ImGui::TextWrapped("Middle-drag (or Shift + right-drag) pans: an unfitted mode moves its target offset, a fitted one its lens shift, "
                       "so the fit still holds on any screen. ");
    ImGui::TextWrapped("Right-drag in the scene turns this mode's camera, the wheel brings it nearer (a fitted view: keeps less room). "
                       "Turn fitting off to set its distance and shift by hand; back on to check the arrangement on any screen.");
    if (camera) {
        changed(looking);
    }
}

void LightsaberPresentationEditor::drawLighting() {
    auto &tuning = _bench._tuning;
    auto &presentation = _bench._presentation;
    auto drag = [this](const char *label, float &value, float speed, float low, float high, const char *format) {
        float edited = value;
        if (ImGui::DragFloat(label, &edited, speed, low, high, format)) {
            beginChange();
            value = std::clamp(edited, low, high);
        }
    };
    ImGui::SeparatorText("Live: the weapon and the equipment (dynamic models)");
    drag("ambient", tuning.ambient, 0.005f, 0.0f, 1.5f, "%.3f");
    ImGui::TextDisabled("Ambient reaches dynamic models only; the lightmapped table ignores it.");
    ImGui::SeparatorText("Live: the room");
    drag("K1 room's own lights", tuning.hostLights, 0.01f, 0.0f, 2.0f, "%.2f");
    bool fog = tuning.roomDim > 0.0f;
    if (ImGui::Checkbox("distance fog on the room", &fog)) {
        beginChange();
        tuning.roomDim = fog ? (tuning.roomDim > 0.0f ? tuning.roomDim : 0.55f) : 0.0f;
    }
    ImGui::BeginDisabled(!fog);
    drag("fog density (at most)", tuning.roomDim, 0.005f, 0.01f, 1.0f, "%.3f");
    drag("fog start (m)", tuning.roomDimNear, 0.05f, 0.0f, 20.0f, "%.2f");
    drag("fog end (m)", tuning.roomDimFar, 0.05f, 0.1f, 60.0f, "%.2f");
    float colour[3] {tuning.roomDimColor.x, tuning.roomDimColor.y, tuning.roomDimColor.z};
    if (ImGui::ColorEdit3("fog colour", colour)) {
        beginChange();
        tuning.roomDimColor = glm::vec3(colour[0], colour[1], colour[2]);
    }
    ImGui::EndDisabled();
    ImGui::TextDisabled("The fog reaches the room models only (K1's room, the authored room), never the bench.");
    ImGui::SeparatorText("Live: contact shadows (the movable ones)");
    bool shadows = tuning.contactShadows;
    if (ImGui::Checkbox("contact shadows", &shadows)) {
        beginChange();
        tuning.contactShadows = shadows;
    }
    drag("intensity", presentation.shadowIntensity, 0.005f, 0.0f, 1.0f, "%.3f");
    drag("footprint", presentation.shadowFootprint, 0.005f, 0.25f, 3.0f, "%.3f");
    drag("under the hilt, height (m)", tuning.hiltShadowZ, 0.0002f, -0.1f, 0.2f, "%.4f");
    ImGui::TextDisabled("The manuscript's, holocron's and instruments' own shadows are in their models.");
    ImGui::SeparatorText("Lights");
    for (const int group : {0, 1, 2}) {
        const char *title = group == 0 ? "Reach everything, the lightmapped table too" : group == 1 ? "Reach dynamic models only" : "K1 room's own (scaled by the room's lights)";
        if (!ImGui::TreeNode(title)) {
            continue;
        }
        for (const auto &light : _bench.presentedLights()) {
            const int its = light.host ? 2 : light.static_ ? 0 : 1;
            if (its != group) {
                continue;
            }
            ImGui::PushID(light.key.c_str());
            const auto found = presentation.lights.find(light.key);
            // first as its model has it
            LightsaberWorkbench::LightSetting setting;
            setting.color = light.color;
            setting.multiplier = light.multiplier;
            setting.radius = light.radius;
            if (found != presentation.lights.end()) {
                setting = found->second;
            }
            const bool shown = light.model && light.model->isEnabled();
            ImGui::Text("%s%s", light.key.c_str(), shown ? "" : "  (its model is not shown)");
            LightsaberWorkbench::LightSetting edited = setting;
            bool change = ImGui::Checkbox("on", &edited.enabled);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6.0f);
            change |= ImGui::DragFloat("intensity", &edited.multiplier, 0.01f, 0.0f, 8.0f, "%.2f");
            ImGui::SameLine();
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6.0f);
            change |= ImGui::DragFloat("radius (m)", &edited.radius, 0.01f, 0.01f, 100.0f, "%.2f");
            change |= ImGui::ColorEdit3("colour", &edited.color.x);
            change |= ImGui::DragFloat3("moved by (m)", &edited.offset.x, 0.002f, -3.0f, 3.0f, "%.3f");
            if (edited.radius < 1.0f) {
                ImGui::TextDisabled("  under 1 m the shaders cut it off at radius x radius: a visible ring");
            }
            if (change) {
                beginChange();
                presentation.lights[light.key] = edited;
            }
            if (found != presentation.lights.end() && ImGui::SmallButton("as its model has it")) {
                beginChange();
                presentation.lights.erase(light.key);
            }
            ImGui::PopID();
        }
        ImGui::TreePop();
    }
    ImGui::SeparatorText("Baked: not adjustable here");
    ImGui::TextWrapped("The stone table's light map (its pool of light, exposure and occlusion) is baked. Remake it with: blender -b "
                       "--factory-startup --python v7/scripts/make_enclave.py -- <asset root> --v2 table (build_table_v3: the pool, "
                       "exposure). The lights above do not change it. To see the table without baked light, Variants: Stone table: "
                       "V7 (lit live, no light map).");
}

void LightsaberPresentationEditor::drawVariants() {
    // every set's models, to choose from: loaded now, not with the bench
    for (int set = 0; set < static_cast<int>(_bench._envSets.size()); ++set) {
        _bench.ensureSet(set);
    }
    struct Choice {
        int object;
        const char *note;
    };
    const std::array<Choice, 6> choices {{
        {Bench::kPresentTable, "V7: terracotta, lit live; V7D: stone composite, light-mapped"},
        {Bench::kPresentStation, "the channel's lining is part of the station's model"},
        {Bench::kPresentChannel, "the cover"},
        {Bench::kPresentTaskLight, "V7: cylinder lamp; V7D: strip light"},
        {Bench::kPresentCloth, ""},
        {Bench::kPresentFixture, "the clamps"},
    }};
    for (const auto &choice : choices) {
        ImGui::PushID(choice.object);
        ImGui::Text("%s", objectLabel(choice.object));
        auto &variant = _bench._presentation.dress[choice.object].variant;
        int edited = variant;
        ImGui::RadioButton("the environment's", &edited, -1);
        for (int set = 0; set < static_cast<int>(_bench._envSets.size()); ++set) {
            const auto &models = _bench._envSets[set];
            const bool has = choice.object == Bench::kPresentTable       ? static_cast<bool>(models.table)
                             : choice.object == Bench::kPresentStation   ? static_cast<bool>(models.station)
                             : choice.object == Bench::kPresentChannel   ? static_cast<bool>(models.cover)
                             : choice.object == Bench::kPresentTaskLight ? static_cast<bool>(models.lamp)
                             : choice.object == Bench::kPresentCloth     ? static_cast<bool>(models.cloth)
                                                                         : static_cast<bool>(models.clamps[0]);
            if (!has) {
                continue;
            }
            ImGui::SameLine();
            ImGui::RadioButton(set == 0 ? "V7" : set == 1 ? "V7D" : set == 2 ? "V7F" : set == 3 ? "V7G" : "V7H", &edited, set);
        }
        if (edited != variant) {
            beginChange();
            variant = edited;
        }
        if (*choice.note) {
            ImGui::TextDisabled("  %s", choice.note);
        }
        ImGui::PopID();
    }
}

} // namespace game

} // namespace reone
