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

#include "reone/game/lightsaberworkbench.h"

#include "reone/game/equipmentoperation.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <stack>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <sstream>

#include <boost/algorithm/string/case_conv.hpp>
#include <boost/algorithm/string/predicate.hpp>
#include <boost/algorithm/string/trim.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/quaternion.hpp>
#include <imgui.h>

#include "reone/game/di/services.h"
#include "reone/game/equipmentrules.h"
#include "reone/game/game.h"
#include "reone/game/lightsaberassembly.h"
#include "reone/game/lightsaberpresentationeditor.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/item.h"
#include "reone/game/party.h"
#include "reone/game/types.h"
#include "reone/graphics/aabb.h"
#include "reone/graphics/camera.h"
#include "reone/graphics/context.h"
#include "reone/graphics/di/services.h"
#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/graphics/texture.h"
#include "reone/resource/2da.h"
#include "reone/resource/di/services.h"
#include "reone/resource/provider/2das.h"
#include "reone/resource/provider/models.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/strings.h"
#include "reone/scene/di/services.h"
#include "reone/scene/graphs.h"
#include "reone/scene/node/camera.h"
#include "reone/scene/node/light.h"
#include "reone/scene/node/model.h"

using namespace reone::graphics;
using namespace reone::resource;
using namespace reone::scene;

namespace reone {

namespace game {

namespace {

// PLACEHOLDER models, made by reone-lightsaber-assets/scripts/make_bench.py.
constexpr char kScene[] = "lightsaberworkbench";
constexpr char kBenchModel[] = "lsp_bch_bench";
constexpr char kStorageModel[] = "lsp_bch_store";
constexpr char kRingModel[] = "lsp_bch_ring";
constexpr char kCrystalModel[] = "lsp_bch_crys";
// EXPERIMENT (V2), PLACEHOLDER models: a wide drawer (origin at the middle of its floor, its front
// towards -Y), the liner of one of its compartments (a unit square, scaled to the compartment) and
// the work mat the chosen components lie on.
constexpr char kLinerModel[] = "lsp_bch_liner";
constexpr char kMatModel[] = "lsp_bch_mat";
// 2026-11-29: the parts chest (origin at the middle of its bottom, its front towards -Y) and its
// drawer (origin at the middle of its floor); the cradle and its supports, the internals cloth.
constexpr char kChestModel[] = "lsp_bch_chest";
constexpr char kChestDrawerModel[] = "lsp_bch_chestdrawer";
// V6 prototypes: the long shallow tray (0.6 by 0.1, origin at the middle of its floor) and the low platform.
constexpr char kStripModel[] = "lsp_bch_strip";
constexpr char kStationModel[] = "lsp_bch_station";
// C1-C3: the integrated platform with its own cradle bed, and the continuous channel tray.
constexpr char kStation2Model[] = "lsp_bch_station2";
constexpr char kChannelModel[] = "lsp_bch_channel";
constexpr char kRackModel[] = "lsp_bch_rack";
constexpr char kSupport2Model[] = "lsp_bch_support2";
// C3 refined: the construction station, its channel's cover, its compact clamps.
constexpr char kStation3Model[] = "lsp_bch_station3";
constexpr char kBenchDimModel[] = "lsp_bch_bench_dim";
// V7: the Dantooine Enclave set (reone-lightsaber-assets/v7/scripts/make_enclave.py).
constexpr char kEncPropsModel[] = "lsp_enc_props";
constexpr char kEncShadowModel[] = "lsp_enc_shadow";
// The contact shadows the scene keeps: the hilt's, and one per part the tray can show at once.
constexpr int kShadowCount = 24;
// The largest contact shadow under something lying on the internals' cloth, metres.
constexpr float kClothShadowMax = 0.12f;
// K1's workshop room m13aa_06a as the original ships it: its size, metres, to know it from a replacement.
const glm::vec3 kHostRoomSize {13.0f, 17.6f, 6.2f};
constexpr char kCoverModel[] = "lsp_bch_cover";
constexpr char kClampModel[] = "lsp_bch_clamp";
constexpr char kCradleModel[] = "lsp_bch_cradle";
constexpr char kSupportModel[] = "lsp_bch_support";
constexpr char kClothModel[] = "lsp_bch_cloth";
// The case's front edge, from the middle of its tray's floor; a support's seat above its foot, the cradle's top.
const glm::vec3 kChestHandle {0.0f, -0.135f, 0.03f};
// A candidate is dimmed a little, so that the chosen parts stand out.
const glm::vec3 kCandidateTint {0.62f, 0.62f, 0.7f};
// PLACEHOLDER: how each crystal looks on the bench, by its tag: a model (its shape) and a texture
// (its colour); a crystal not listed is the plain stand-in. Its look is its own, not its blade's.
constexpr char kCrystalLooksTable[] = "lightsabercrystals";
// Stand-ins for the internals other than the crystal, and the structural part each lies in. They
// are shown, never chosen or built: the arrangement they keep to is the asset source's, from the
// pommel end up, a power cell whose cradle holds the crystal, focusing rails either side of the
// crystal, and an internal emitter. Other designs may arrange theirs otherwise.
struct InternalStandIn {
    const char *model;
    const char *within;
    /** How long the model is. */
    float length;
    /** How much of its part's length it fills once fitted, and where in it: 0 at the part's lower end, 1 at its upper. */
    float fill;
    float along;
    /** How far past its part's upper end it reaches into the next, as a share of that part's length. */
    float reach;
};
constexpr InternalStandIn kStandIns[] = {
    {"lsp_int_cell", "body", 0.111f, 0.95f, 0.0f, 0.35f},
    {"lsp_int_focus", "chamber", 0.03f, 0.6f, 0.5f, 0.0f},
    {"lsp_int_emit", "emitter", 0.05f, 0.7f, 0.0f, 0.0f},
};

constexpr char kTuningFile[] = "lightsaberbench.cfg";
constexpr char kAdapter[] = "adapter";
constexpr char kCrystal[] = "crystal";
constexpr float kNear = 0.05f;
// Close inspection: nearer, so that the hilt is never cut by the near plane.
constexpr float kInspectNear = 0.005f;
// V7I: the room the workspace and crystal views leave for the bar at the bottom, pixels: fixed, as when
// the bench first opens (V7H), so that they are framed alike whatever panel was measured last.
constexpr float kFittedPanelReserve = 130.0f;
constexpr float kFar = 200.0f;
// A component whose model gives no length, and the crystal stand-in.
constexpr float kUnknownLength = 0.08f;
constexpr float kCrystalLength = 0.034f;
// V4B internals (make_bench.py): each its own length, its mount at its bottom.
constexpr float kCellLength = 0.111f;
constexpr float kMountLength = 0.08f;
constexpr float kFocusLength = 0.03f;
constexpr float kInternalEmitterLength = 0.05f;
constexpr float kLensLength = 0.01f;
// V5: where the crystal support (make_v5.py) cradles its crystals, from its bottom; a power crystal's length.
constexpr float kCrystalSeatMain = 0.004f;
constexpr float kCrystalSeatAuxOne = 0.041f;
// The power crystals are 0.026 long: the second has no room left in the support (0.08) and stands in
// its top ring, reaching up between the conduit's two rods.
constexpr float kCrystalSeatAuxTwo = 0.070f;
constexpr float kAuxCrystalLength = 0.026f;
// V4D: the internals on their cloth, by role, each in a place of its own whatever the others are:
// in front, in the order they have in the hilt from the pommel end, the structural mechanism; behind
// it the crystals. A role an upgrade slot of the game fills shows the upgrade chosen for it; while
// none is, a new lightsaber shows its generic component, which is no item and no one's choice.
// From the cloth's middle, metres; degrees about the vertical. TEMPORARY models (make_bench.py).
struct InternalRole {
    const char *name;
    /** The game's upgrade slot that fills it; -1 for structure no upgrade replaces. */
    int slot;
    /** What a new lightsaber has there while no upgrade is chosen; none for a place left empty. */
    const char *generic;
    float x;
    float y;
    float yaw;
};
enum {
    kRoleCell,
    kRoleSupport,
    kRoleConduit,
    kRoleLens,
    kRoleEmitter,
    kRoleCrystalOne,
    kRoleCrystalTwo,
    kRoleCount
};
constexpr InternalRole kInternalRoles[kRoleCount] = {
    // The cloth is right of the cradle and clear of it. Rows from the front, where the view is
    // narrowest, to the back: the crystals; the conduit, lens and internal emitter; the cell and
    // the support, the longest.
    {"energy cell", 5, "lsp_int_cell", -0.112f, 0.03f, 3.0f},
    {"crystal support", -1, "lsp_int_mount", 0.018f, 0.025f, -4.0f},
    {"focusing conduit", -1, "lsp_int_focus", -0.095f, -0.045f, 5.0f},
    {"lens", 3, "lsp_int_lens", -0.035f, -0.05f, -3.0f},
    {"internal emitter", 4, "lsp_int_emit", 0.005f, -0.045f, 4.0f},
    {"crystal", 0, nullptr, -0.1f, -0.115f, -12.0f},
    {"crystal", 2, nullptr, 0.045f, -0.12f, 14.0f},
};
// V7G: where each role lies when the mechanism and the crystals are apart (separateInternals): the
// mechanism from its anchor (x, y, turn), loose, each its own way; the crystals from the cloth's middle.
constexpr glm::vec3 kSeparateSpots[kRoleCount] = {
    {0.0f, 0.035f, 14.0f},    // energy cell
    {0.08f, -0.012f, -32.0f}, // crystal support
    {-0.07f, -0.022f, 48.0f}, // focusing conduit
    {0.012f, -0.052f, 0.0f},  // lens, on its back
    {0.1f, 0.045f, 72.0f},    // internal emitter
    {-0.048f, 0.018f, -16.0f},
    {0.046f, -0.02f, 26.0f},
};
// ... and the colour crystal, in the cloth's flat middle
const glm::vec3 kSeparateColourSpot {0.0f, -0.005f, 0.0f};
// Where the colour crystal lies on the cloth, from its middle, and how it is turned.
const glm::vec3 kColourCrystalSpot {-0.032f, -0.115f, 0.0f};
constexpr float kColourCrystalYaw = 8.0f;
// How high the axis of a thing lying on the cloth is: an internal, a crystal.
constexpr float kInternalLying = 0.011f;
constexpr float kCrystalLying = 0.009f;
// V8D: the user's mechanism lies on the plate on its widest piece (the power cell, 16.8 mm)
constexpr float kV8dLying = 0.0175f;
// How long a refused component shakes, and how far.
constexpr float kRefusedTime = 0.45f;
constexpr float kRefusedShake = 0.006f;
// How far the selected component rises, and how far a crystal taken out waits from the chosen one.
constexpr float kSelectedRise = 0.014f;
constexpr float kOwnCrystalAside = 0.07f;
// EXPERIMENT (V2C): a lightsaber's upgrade slots other than its colour crystal's, as the upgrade
// screen has them (ItemUpgradePanel::slotInfos): the slot, its upgrade.2da UpgradeType, its name's
// string, its name when the string is missing, and how a chosen upgrade lies by the pad.
struct InternalSlotInfo {
    int slot;
    int upgradeType;
    int nameStrRef;
    const char *name;
    const char *model;
    // From the crystal pad's middle; degrees about the vertical; lying along the bench or standing.
    float x;
    float y;
    float yaw;
    bool lying;
};
constexpr InternalSlotInfo kK1InternalSlots[] = {
    {0, 0, 36977, "Crystal", nullptr, -0.07f, 0.045f, 0.0f, false},
    {2, 0, 36977, "Crystal", nullptr, 0.07f, 0.04f, 0.0f, false},
};
constexpr InternalSlotInfo kTSLInternalSlots[] = {
    {0, 0, 48473, "Crystal", nullptr, -0.07f, 0.045f, 0.0f, false},
    {2, 0, 48473, "Crystal", nullptr, 0.07f, 0.04f, 0.0f, false},
    {3, 1, 48464, "Lens", "lsp_int_lens", -0.08f, -0.045f, 20.0f, true},
    {4, 2, 48465, "Emitter", "lsp_int_emit", -0.005f, -0.06f, -10.0f, true},
    {5, 3, 48466, "Energy cell", "lsp_int_cell", 0.06f, -0.07f, 6.0f, true},
};
constexpr char kUpgradeTable[] = "upgrade";

// The storage cabinet under a point of the screen.
constexpr int kStoragePick = -1;
// The parts chest (EXPERIMENT (V2): a drawer's front); a component in its open drawer, -1000 for the first and down.
constexpr int kDrawerPick = -100;
constexpr int kDrawerItemPick = -1000;
// V4D: the hilt on the fixture, drawn whole: a click on it goes to inspect it.
constexpr int kHiltPick = -50;
// Composition pass: the internals' cloth: a click on it goes to the internals.
constexpr int kClothPick = -60;
// V8: a crystal laid on the cloth to be chosen: this less its index; an internal role: this less its role.
constexpr int kCandidatePick = -300;
constexpr int kCandidatePickLast = -399;
constexpr int kRolePick = -200;
constexpr int kRolePickLast = -219;
constexpr int kCandidatesPerPage = 6;
// A fitting on the hilt (an activator, a grip's strip): this less its place among those shown.
constexpr int kFittingPick = -70;
constexpr int kFittingPickLast = -99;
// How far about the hilt's axis a click still finds it, and how far its supports may be drawn out or in.
constexpr float kHiltReach = 0.03f;
constexpr float kSupportStretchMin = 0.6f;
constexpr float kSupportStretchMax = 1.5f;
// How much room two rows of parts on the mat keep between their thickest parts.
constexpr float kMatRowClear = 0.014f;
// An upgrade chosen for a role of the internals is a little warmer than the generic component it stands in for.
const glm::vec3 kChosenUpgradeTint {1.3f, 1.05f, 0.6f};
// A hilt of which nothing is known yet: how far it reaches from its axis.
constexpr float kUnknownRadius = 0.018f;
// A part of the hilt under the mouse while inspecting shows through it more faintly than the one selected.
constexpr float kHoveredThroughAlpha = 0.3f;
// How a component of the lightsaber as built shows through it while selected.
constexpr float kSelectedThroughAlpha = 0.55f;
constexpr float kSelectedThroughScale = 1.06f;
const glm::vec3 kSelectedThroughTint {1.0f, 0.8f, 0.3f};

const std::array<const char *, LightsaberWorkbench::kViewCount> kViewNames {"overview", "assembly", "staging", "storage", "internals", "hilt", "drawer", "bench", "construct"};

const ImVec4 kPrototypeColour {1.0f, 0.8f, 0.2f, 1.0f};
const ImVec4 kRefusalColour {1.0f, 0.45f, 0.45f, 1.0f};
const ImVec4 kReadyColour {0.45f, 1.0f, 0.45f, 1.0f};
const ImVec4 kAdaptedColour {0.5f, 0.9f, 1.0f, 1.0f};
const ImU32 kLabelText = IM_COL32(235, 235, 235, 255);
const ImU32 kLabelBack = IM_COL32(10, 12, 18, 190);
const ImU32 kLabelMisfit = IM_COL32(255, 110, 110, 255);
const ImU32 kLabelEmpty = IM_COL32(240, 200, 60, 255);
// V7I: the name of a kind over its first part, under every kind
const ImU32 kLabelKind = IM_COL32(150, 200, 255, 255);

std::string typeName(int itemType) {
    switch (itemType) {
    case Item::kLightsaberItemType:
        return "long";
    case Item::kShortLightsaberItemType:
        return "short";
    default:
        return std::to_string(itemType);
    }
}

// What the chest's tabs call a kind: emitters, bodies.
std::string kindsOf(const std::string &category) {
    return category == "body" ? std::string("bodies") : category + "s";
}

bool shiftHeld() {
    return ImGui::GetCurrentContext() && ImGui::GetIO().KeyShift;
}

glm::quat alongFixture() {
    // A component's +Z, towards its emitter end, lies along the fixture's +X.
    return glm::angleAxis(glm::half_pi<float>(), glm::vec3(0.0f, 1.0f, 0.0f));
}

// A component in a bin, about the middle of its place: along the bin, or across it, its upper end away from the viewer.
glm::mat4 laidInBin(const glm::vec3 &middle, float length, float rise, bool across) {
    if (across) {
        return glm::translate(glm::mat4(1.0f), middle + glm::vec3(0.0f, -length * 0.5f, rise)) *
               glm::toMat4(glm::angleAxis(glm::half_pi<float>(), glm::vec3(0.0f, 0.0f, 1.0f)) * alongFixture());
    }
    return glm::translate(glm::mat4(1.0f), middle + glm::vec3(-length * 0.5f, 0.0f, rise)) * glm::toMat4(alongFixture());
}

float eased(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

LightsaberWorkbench::View mixed(const LightsaberWorkbench::View &from, const LightsaberWorkbench::View &to, float t) {
    LightsaberWorkbench::View view;
    view.focus = glm::mix(from.focus, to.focus, t);
    view.yaw = glm::mix(from.yaw, to.yaw, t);
    view.pitch = glm::mix(from.pitch, to.pitch, t);
    view.distance = glm::mix(from.distance, to.distance, t);
    return view;
}

// One value of the tuning, by its name in the tuning file.
struct Field {
    std::string name;
    float *number {nullptr};
    int *count {nullptr};
    bool *flag {nullptr};
    float low {0.0f};
    float high {1.0f};
};

std::vector<Field> fieldsOf(LightsaberWorkbench::Tuning &tuning) {
    std::vector<Field> fields;
    auto number = [&fields](std::string name, float &value, float low, float high) {
        fields.push_back(Field {std::move(name), &value, nullptr, nullptr, low, high});
    };
    auto count = [&fields](std::string name, int &value, int low, int high) {
        fields.push_back(Field {std::move(name), nullptr, &value, nullptr, static_cast<float>(low), static_cast<float>(high)});
    };
    auto flag = [&fields](std::string name, bool &value) {
        fields.push_back(Field {std::move(name), nullptr, nullptr, &value});
    };
    auto point = [&number](const std::string &name, glm::vec3 &value) {
        number(name + ".x", value.x, -1.5f, 1.5f);
        number(name + ".y", value.y, -1.5f, 1.5f);
        number(name + ".z", value.z, -0.5f, 1.5f);
    };
    count("staging.maxStaged", tuning.maxStaged, 1, 12);
    point("staging.trayOrigin", tuning.trayOrigin);
    count("staging.trayColumns", tuning.trayColumns, 1, 8);
    number("staging.traySpacingX", tuning.traySpacingX, 0.04f, 0.4f);
    number("staging.traySpacingY", tuning.traySpacingY, 0.04f, 0.4f);
    point("fixture.origin", tuning.fixtureOrigin);
    number("fixture.explodeGap", tuning.explodeGap, 0.0f, 0.15f);
    number("fixture.emptyPlaceLength", tuning.emptyPlaceLength, 0.02f, 0.2f);
    point("internals.crystalPad", tuning.crystalPad);
    number("internals.crystalMountHeight", tuning.crystalMountHeight, 0.0f, 0.2f);
    number("internals.rowOffset", tuning.internalsRowOffset, 0.0f, 0.4f);
    number("internals.rowHeight", tuning.internalsRowHeight, 0.0f, 0.1f);
    number("inspect.margin", tuning.inspectMargin, 1.0f, 3.0f);
    number("inspect.minDistance", tuning.inspectMinDistance, 0.05f, 1.0f);
    number("inspect.maxDistance", tuning.inspectMaxDistance, 0.2f, 6.0f);
    number("inspect.eyeAbove", tuning.inspectEyeAbove, 0.0f, 0.2f);
    flag("inspect.unlit", tuning.inspectUnlit);
    flag("internals.showInternals", tuning.showInternals);
    point("storage.position", tuning.storagePosition);
    number("motion.moveTime", tuning.moveTime, 0.0f, 1.5f);
    number("motion.liftHeight", tuning.liftHeight, 0.0f, 0.3f);
    number("motion.cameraTime", tuning.cameraTime, 0.0f, 2.0f);
    number("camera.fieldOfView", tuning.fieldOfView, 15.0f, 90.0f);
    number("camera.orbitPerPixel", tuning.orbitPerPixel, 0.05f, 1.0f);
    number("camera.zoomPerStep", tuning.zoomPerStep, 0.02f, 0.5f);
    number("camera.screenShift", tuning.screenShift, -0.6f, 0.6f);
    for (int view = 0; view < LightsaberWorkbench::kViewCount; ++view) {
        const std::string name = std::string("view.") + kViewNames[view];
        point(name + ".focus", tuning.views[view].focus);
        number(name + ".yaw", tuning.views[view].yaw, -180.0f, 180.0f);
        number(name + ".pitch", tuning.views[view].pitch, -10.0f, 89.0f);
        number(name + ".distance", tuning.views[view].distance, 0.15f, 6.0f);
    }
    number("light.ambient", tuning.ambient, 0.0f, 1.5f);
    flag("behaviour.rejectMisfits", tuning.rejectMisfits);
    flag("behaviour.replacedToTray", tuning.replacedToTray);
    flag("behaviour.doubleClickActs", tuning.doubleClickActs);
    flag("behaviour.storageInstallsDirectly", tuning.storageInstallsDirectly);
    flag("behaviour.cameraFollows", tuning.cameraFollows);
    count("storage.ledgerSeed", tuning.ledgerSeed, 0, 9);
    flag("prepare.loose", tuning.loosePreparation);
    point("prepare.matOrigin", tuning.matOrigin);
    number("prepare.matSpread", tuning.matSpread, 0.5f, 2.0f);
    number("prepare.matLift", tuning.matLift, 0.0f, 0.05f);
    point("prepare.holoOffset", tuning.holoOffset);
    point("prepare.holoBeside", tuning.holoBeside);
    number("prepare.matFront", tuning.matFront, -0.5f, 0.5f);
    count("prepare.matRows", tuning.matRows, 1, 16);
    number("prepare.matLeftFront", tuning.matLeftFront, -0.8f, 0.5f);
    number("prepare.matLeftSlope", tuning.matLeftSlope, -2.0f, 2.0f);
    number("prepare.matRight", tuning.matRight, -0.5f, 0.5f);
    number("prepare.matRightBack", tuning.matRightBack, -0.5f, 0.5f);
    number("prepare.matNarrowFrom", tuning.matNarrowFrom, -0.5f, 0.8f);
    number("prepare.matWideTo", tuning.matWideTo, -0.5f, 0.8f);
    number("prepare.matRightWide", tuning.matRightWide, -0.5f, 0.8f);
    point("chest.position", tuning.chestPosition);
    number("chest.drawerOut", tuning.chestDrawerOut, 0.0f, 0.4f);
    number("chest.drawerFloor", tuning.chestDrawerFloor, 0.0f, 0.2f);
    point("chest.lidHinge", tuning.chestLidHinge);
    number("chest.lidOpen", tuning.chestLidOpen, 0.0f, 200.0f);
    number("build.turn", tuning.buildTurn, 0.0f, 90.0f);
    number("build.tilt", tuning.buildTilt, 0.0f, 60.0f);
    number("build.zoom", tuning.buildZoom, 0.0f, 0.8f);
    number("build.fieldOfView", tuning.buildFieldOfView, 0.0f, 90.0f);
    count("build.trayStyle", tuning.trayStyle, 0, 4);
    flag("build.scroll", tuning.drawerScroll);
    number("build.itemYaw", tuning.drawerItemYaw, -90.0f, 90.0f);
    number("build.trayScaleX", tuning.trayScaleX, 0.2f, 3.0f);
    number("build.trayScaleY", tuning.trayScaleY, 0.2f, 3.0f);
    flag("build.station", tuning.showStation);
    count("build.stationStyle", tuning.stationStyle, 0, 4);
    flag("build.fit", tuning.buildFit);
    number("build.fitLength", tuning.buildFitLength, 0.1f, 0.6f);
    number("build.fitMargin", tuning.buildFitMargin, -0.2f, 0.2f);
    number("build.trayRise", tuning.trayRise, -0.1f, 0.4f);
    number("build.trayTilt", tuning.trayTilt, -90.0f, 90.0f);
    number("build.trayYaw", tuning.trayYaw, -180.0f, 180.0f);
    flag("build.liners", tuning.showLiners);
    number("fixture.cradleTop", tuning.cradleTop, 0.0f, 0.1f);
    number("fixture.supportSeat", tuning.supportSeat, 0.01f, 0.1f);
    count("fixture.supportStyle", tuning.supportStyle, 0, 4);
    point("build.coverAt", tuning.coverAt);
    number("build.coverTravel", tuning.coverTravel, 0.0f, 0.3f);
    number("build.trayDim", tuning.trayDim, 0.3f, 1.0f);
    flag("light.dimRoom", tuning.dimRoom);
    count("env.environment", tuning.environment, 0, 6);
    flag("internals.frameMechanics", tuning.internalsFrameMechanics);
    count("internals.set", tuning.internalsSet, 0, 5);
    count("internals.cellType", tuning.internalsCellType, -1, 6);
    number("internals.spread", tuning.mechanismSpread, -1.0f, 0.1f);
    number("build.coverDrop", tuning.coverDrop, 0.0f, 0.05f);
    point("env.hostAt", tuning.hostAt);
    number("env.hostYaw", tuning.hostYaw, -180.0f, 180.0f);
    point("env.lampAt", tuning.lampAt);
    number("env.bookAt.x", tuning.bookAt.x, -1.5f, 1.5f);
    number("env.bookAt.y", tuning.bookAt.y, -1.5f, 1.5f);
    // its z is its turn about the vertical, degrees
    number("env.bookAt.z", tuning.bookAt.z, -180.0f, 180.0f);
    number("env.holocronAt.x", tuning.holocronAt.x, -1.5f, 1.5f);
    number("env.holocronAt.y", tuning.holocronAt.y, -1.5f, 1.5f);
    number("env.holocronAt.z", tuning.holocronAt.z, -180.0f, 180.0f);
    number("env.toolsAt.x", tuning.toolsAt.x, -1.5f, 1.5f);
    number("env.toolsAt.y", tuning.toolsAt.y, -1.5f, 1.5f);
    number("env.toolsAt.z", tuning.toolsAt.z, -180.0f, 180.0f);
    flag("internals.separate", tuning.separateInternals);
    number("env.mechanicsAt.x", tuning.mechanicsAt.x, -1.5f, 1.5f);
    number("env.mechanicsAt.y", tuning.mechanicsAt.y, -1.5f, 1.5f);
    number("env.mechanicsAt.z", tuning.mechanicsAt.z, -180.0f, 180.0f);
    for (int tool = 0; tool < 4; ++tool) {
        const std::string name = std::string("env.tool") + static_cast<char>('A' + tool) + "At";
        number(name + ".x", tuning.toolAt[tool].x, -1.5f, 1.5f);
        number(name + ".y", tuning.toolAt[tool].y, -1.5f, 1.5f);
        number(name + ".z", tuning.toolAt[tool].z, -180.0f, 180.0f);
    }
    point("env.mechanicsSize", tuning.mechanicsSize);
    point("env.bookSize", tuning.bookSize);
    point("env.holocronSize", tuning.holocronSize);
    point("env.clothSize", tuning.clothSize);
    point("env.coverSize", tuning.coverSize);
    flag("bench.fit", tuning.benchFit);
    number("bench.fieldOfView", tuning.benchFieldOfView, 0.0f, 90.0f);
    number("bench.fitMargin", tuning.benchFitMargin, -0.2f, 0.2f);
    number("bench.fitLength", tuning.benchFitLength, 0.0f, 0.8f);
    number("bench.headroom", tuning.benchHeadroom, 0.0f, 0.4f);
    number("inspect.fieldOfView", tuning.inspectFieldOfView, 0.0f, 90.0f);
    number("construct.fieldOfView", tuning.constructFieldOfView, 0.0f, 90.0f);
    number("ui.scale", tuning.uiScale, 0.5f, 2.0f);
    flag("internals.fit", tuning.internalsFit);
    number("internals.fieldOfView", tuning.internalsFieldOfView, 0.0f, 90.0f);
    number("internals.fitMargin", tuning.internalsFitMargin, -0.2f, 0.3f);
    flag("env.contactShadows", tuning.contactShadows);
    number("light.hostLights", tuning.hostLights, 0.0f, 2.0f);
    number("light.roomDim", tuning.roomDim, 0.0f, 1.0f);
    number("light.roomDimNear", tuning.roomDimNear, 0.0f, 20.0f);
    number("light.roomDimFar", tuning.roomDimFar, 0.1f, 60.0f);
    point("light.roomDimColor", tuning.roomDimColor);
    number("env.hiltShadowZ", tuning.hiltShadowZ, -0.1f, 0.2f);
    flag("view.free", tuning.freeView);
    number("prepare.matRowPitch", tuning.matRowPitch, 0.03f, 0.2f);
    number("prepare.matPartGap", tuning.matPartGap, 0.0f, 0.2f);
    number("prepare.holoAlpha", tuning.holoAlpha, 0.05f, 1.0f);
    number("prepare.holoTint.r", tuning.holoTint.r, 0.0f, 1.0f);
    number("prepare.holoTint.g", tuning.holoTint.g, 0.0f, 1.0f);
    number("prepare.holoTint.b", tuning.holoTint.b, 0.0f, 1.0f);
    number("fixture.supportAt", tuning.supportAt, 0.05f, 0.45f);
    number("fixture.hoverClearance", tuning.hoverClearance, 0.0f, 0.05f);
    number("drawer.time", tuning.drawerTime, 0.0f, 1.5f);
    count("drawer.columns", tuning.drawerColumns, 1, 6);
    count("drawer.rows", tuning.drawerRows, 1, 4);
    number("drawer.spacingX", tuning.drawerSpacingX, 0.04f, 0.4f);
    number("drawer.spacingY", tuning.drawerSpacingY, 0.05f, 0.3f);
    number("drawer.hoverLift", tuning.drawerHoverLift, 0.0f, 0.1f);
    flag("drawer.closesOnChoice", tuning.drawerClosesOnChoice);
    number("camera.prepareScreenShift", tuning.prepareScreenShift, -0.6f, 0.6f);
    count("assembly.newMode", tuning.assemblyNewMode, 0, 3);
    count("assembly.modifyMode", tuning.assemblyModifyMode, 0, 2);
    number("assembly.shortScale", tuning.assemblyShortScale, 0.05f, 1.0f);
    number("assembly.lift", tuning.assemblyLift, 0.0f, 0.5f);
    number("assembly.modifyLift", tuning.assemblyModifyLift, 0.0f, 0.5f);
    number("assembly.yaw", tuning.assemblyYaw, -45.0f, 45.0f);
    number("assembly.tilt", tuning.assemblyTilt, -30.0f, 30.0f);
    number("assembly.side", tuning.assemblySide, 0.03f, 0.3f);
    number("assembly.drop", tuning.assemblyDrop, -0.1f, 0.2f);
    number("assembly.clear", tuning.assemblyClear, 0.0f, 0.1f);
    number("assembly.frontGap", tuning.assemblyFrontGap, 0.0f, 0.3f);
    number("assembly.crystalOver", tuning.assemblyCrystalOver, 0.0f, 0.2f);
    number("assembly.mouth", tuning.assemblyMouth, 0.0f, 0.3f);
    number("assembly.emitterYaw", tuning.assemblyEmitterYaw, -180.0f, 180.0f);
    number("assembly.emitterPitch", tuning.assemblyEmitterPitch, -30.0f, 60.0f);
    number("assembly.cameraMargin", tuning.assemblyCameraMargin, 1.0f, 3.0f);
    number("assembly.cameraWide", tuning.assemblyCameraWide, 1.0f, 4.0f);
    number("assembly.cameraNear", tuning.assemblyCameraNear, 0.15f, 2.0f);
    number("assembly.cameraPitch", tuning.assemblyCameraPitch, 0.0f, 80.0f);
    number("assembly.cameraTurn", tuning.assemblyCameraTurn, 0.0f, 3.0f);
    point("internals.crystalBowl", tuning.crystalBowl);
    number("assembly.heldTurn", tuning.assemblyHeldTurn, -60.0f, 60.0f);
    number("assembly.crystalTurn", tuning.assemblyCrystalTurn, -360.0f, 360.0f);
    number("assembly.near", tuning.assemblyNear, 0.0f, 0.05f);
    for (int which = 0; which < 2; ++which) {
        auto &profile = which == 0 ? tuning.ordinary : tuning.ceremonial;
        const std::string prefix = which == 0 ? "ordinary." : "ceremony.";
        number(prefix + "still", profile.still, 0.0f, 5.0f);
        number(prefix + "rise", profile.rise, 0.0f, 8.0f);
        number(prefix + "poise", profile.poise, 0.0f, 5.0f);
        number(prefix + "open", profile.open, 0.0f, 8.0f);
        number(prefix + "opened", profile.opened, 0.0f, 5.0f);
        number(prefix + "mechanism", profile.mechanism, 0.0f, 8.0f);
        number(prefix + "aligned", profile.aligned, 0.0f, 5.0f);
        number(prefix + "crystal", profile.crystal, 0.0f, 8.0f);
        number(prefix + "crystalStill", profile.crystalStill, 0.0f, 5.0f);
        number(prefix + "auxCrystal", profile.auxCrystal, 0.0f, 8.0f);
        number(prefix + "insert", profile.insert, 0.0f, 8.0f);
        number(prefix + "axisStill", profile.axisStill, 0.0f, 5.0f);
        number(prefix + "close", profile.close, 0.0f, 8.0f);
        number(prefix + "closed", profile.closed, 0.0f, 5.0f);
        number(prefix + "emitter", profile.emitter, 0.0f, 8.0f);
        number(prefix + "hold", profile.hold, 0.0f, 5.0f);
        number(prefix + "settle", profile.settle, 0.0f, 8.0f);
    }
    number("modify.rise", tuning.modifyRise, 0.0f, 3.0f);
    number("modify.open", tuning.modifyOpen, 0.0f, 3.0f);
    number("modify.exchange", tuning.modifyExchange, 0.0f, 3.0f);
    number("modify.close", tuning.modifyClose, 0.0f, 3.0f);
    number("modify.settle", tuning.modifySettle, 0.0f, 3.0f);
    number("modify.gap", tuning.modifyGap, 0.0f, 0.2f);
    number("modify.cameraPitch", tuning.modifyCameraPitch, 0.0f, 80.0f);
    return fields;
}

bool setField(Field &field, const std::string &value) {
    try {
        if (field.number) {
            *field.number = std::stof(value);
        } else if (field.count) {
            *field.count = std::stoi(value);
        } else {
            *field.flag = value == "1" || boost::iequals(value, "true");
        }
        return true;
    } catch (const std::exception &) {
        return false;
    }
}

std::string valueOf(const Field &field) {
    if (field.number) {
        char text[32];
        std::snprintf(text, sizeof(text), "%.4f", *field.number);
        return text;
    }
    return field.count ? std::to_string(*field.count) : std::string(*field.flag ? "1" : "0");
}

} // namespace

std::vector<LightsaberWorkbench::TuningField> LightsaberWorkbench::tuningFields(Tuning &tuning) {
    std::vector<TuningField> result;
    for (const auto &field : fieldsOf(tuning)) {
        result.push_back(TuningField {field.name, field.number, field.count, field.flag, field.low, field.high});
    }
    return result;
}

const char *LightsaberWorkbench::viewName(int view) {
    return view >= 0 && view < kViewCount ? kViewNames[view] : "";
}

// LEDGER

int LightsaberPartLedger::count(const std::string &component) const {
    const auto found = _counts.find(component);
    return found != _counts.end() ? found->second : 0;
}

void LightsaberPartLedger::set(const std::string &component, int count) {
    _counts[component] = std::max(0, count);
}

bool LightsaberPartLedger::canSupply(const std::string &component, int count) const {
    return _unlimited || isMadeLightsaberAdapter(component) || this->count(component) >= count;
}

void LightsaberPartLedger::take(const std::string &component) {
    if (!_unlimited && !isMadeLightsaberAdapter(component)) {
        set(component, count(component) - 1);
    }
}

void LightsaberPartLedger::giveBack(const std::string &component) {
    if (!_unlimited && !isMadeLightsaberAdapter(component)) {
        set(component, count(component) + 1);
    }
}

// BENCH

LightsaberWorkbench::LightsaberWorkbench(Game &game) :
    _game(game),
    _layout(game, _ledger) {
    loadTuning(kTuningFile);
    _view = _viewFrom = _viewTo = _tuning.views[kOverview];
#ifdef REONE_LIGHTSABER_PRESENTATION_EDITOR
    // V7E: the presentation editor, for developers only; a build without it has none
    if (game.options().game.developer) {
        _editor = std::make_unique<LightsaberPresentationEditor>(*this);
    }
#endif
}

LightsaberWorkbench::~LightsaberWorkbench() {
    dropScene();
}

void LightsaberWorkbench::seedLedger() {
    if (_ledgerSeeded) {
        return;
    }
    auto catalogue = _game.services().resource.twoDas.get(kLightsaberPartsTable);
    for (int row = 0; catalogue && row < catalogue->getRowCount(); ++row) {
        // a grip's strips go on by the dozen
        const bool grip = boost::to_lower_copy(catalogue->getString(row, "category")) == kLightsaberGripCategory;
        _ledger.set(boost::to_lower_copy(catalogue->getString(row, "model")), grip ? std::max(_tuning.ledgerSeed, kLightsaberMaxStrips * 2) : _tuning.ledgerSeed);
    }
    _ledgerSeeded = true;
}

std::optional<std::string> LightsaberWorkbench::openNew(int itemType) {
    seedLedger();
    _internalChoices.clear();
    // V2 chooses from the drawers and the internals list; the storage list stays for comparison.
    _showStorage = !_tuning.loosePreparation;
    _showInternals = false;
    if (auto failure = _layout.openNew(itemType)) {
        return failure;
    }
    return opened();
}

std::optional<std::string> LightsaberWorkbench::openBuilt(std::shared_ptr<Item> lightsaber) {
    seedLedger();
    _internalChoices.clear();
    _showStorage = !_tuning.loosePreparation;
    _showInternals = false;
    if (auto failure = _layout.openBuilt(std::move(lightsaber))) {
        return failure;
    }
    return opened();
}

// The bench shows what the layout holds: a built lightsaber's components in
// their places, as its own, and its crystal in it; a new one's bench is empty.
std::optional<std::string> LightsaberWorkbench::opened() {
    for (auto &piece : _pieces) {
        if (piece.node && _sceneBuilt) {
            _game.services().scene.graphs.get(kScene).removeRoot(*piece.node);
        }
    }
    _pieces.clear();
    _selected = 0;
    _hovered = 0;
    _preview = false;
    const auto &parts = _layout.parts();
    const auto &adapters = _layout.adapters();
    for (int place = 0; place < static_cast<int>(parts.size()); ++place) {
        if (!parts[place].empty()) {
            add(parts[place], _layout.structure()[place], true, Piece::Where::Place, place);
        }
        if (place < static_cast<int>(adapters.size())) {
            for (int order = 0; order < static_cast<int>(adapters[place].size()); ++order) {
                add(adapters[place][order], kAdapter, true, Piece::Where::Joint, place, order);
            }
        }
    }
    if (const auto &lightsaber = _layout.lightsaber()) {
        add(lightsaber->lightsaberConstruction()->crystal, kCrystal, true, Piece::Where::Mount, 0);
    }
    syncJoints();
    // A lightsaber built already begins assembled; a new one's places begin apart.
    _exploded = !_layout.lightsaber();
    _chestOpen = false;
    _chestFits = -1;
    _chestOut = 0.0f;
    _hoveredDrawerItem = -1;
    _takenFrom.reset();
    setView(_layout.lightsaber() ? kAssembly : _tuning.loosePreparation ? kBench : kOverview);
    return std::nullopt;
}

void LightsaberWorkbench::setHiltRoll(float degrees, bool atOnce) {
    _hiltRoll = degrees;
    if (atOnce) {
        _hiltRollShown = degrees;
    }
}

glm::quat LightsaberWorkbench::hiltRollTurn() const {
    return glm::angleAxis(glm::radians(_hiltRollShown), glm::vec3(1.0f, 0.0f, 0.0f));
}

float LightsaberWorkbench::envelopeAt(float along, float half) const {
    const float length = hiltLength();
    float reach = 0.0f;
    for (float at = along - half; at <= along + half + 1e-5f; at += 0.004f) {
        reach = std::max(reach, hiltRadiusAt(std::clamp(at, 0.0f, length)));
    }
    // the fittings, by the corners of their own boxes: unchanged by the hilt's turn
    const glm::vec3 start = fixtureStart();
    for (const auto &shown : _fittingsShown) {
        if (!shown.node || !shown.node->isEnabled()) {
            continue;
        }
        const glm::vec3 low = shown.node->aabb().min();
        const glm::vec3 high = shown.node->aabb().max();
        const glm::mat4 world = shown.node->absoluteTransform();
        for (int i = 0; i < 8; ++i) {
            const glm::vec3 corner(world * glm::vec4(i & 1 ? high.x : low.x, i & 2 ? high.y : low.y, i & 4 ? high.z : low.z, 1.0f));
            const float x = corner.x - start.x;
            if (x >= along - half && x <= along + half) {
                reach = std::max(reach, std::hypot(corner.y - start.y, corner.z - start.z));
            }
        }
    }
    return reach;
}

void LightsaberWorkbench::close() {
    _hiltRoll = 0.0f;
    _hiltRollShown = 0.0f;
    _beginPending = false;
    _rolling = false;
    if (_fontScaleBefore) {
        ImGui::GetStyle().FontScaleMain = *_fontScaleBefore;
        _fontScaleBefore.reset();
    }
    // Closing while it is assembled stops it: nothing was built.
    if (_assembly) {
        endAssembly(false);
    }
    _complete = false;
    _internalChoices.clear();
    _chestOpen = false;
    _chestFits = -1;
    _hoveredDrawerItem = -1;
    _takenFrom.reset();
    _layout.close();
    dropScene();
    if (ImGui::GetCurrentContext()) {
        ImGui::GetIO().MouseDrawCursor = false;
    }
    _pieces.clear();
    _selected = 0;
    _hovered = 0;
    _preview = false;
    _message.clear();
}

// PIECES

LightsaberWorkbench::Piece *LightsaberWorkbench::find(int id) {
    for (auto &piece : _pieces) {
        if (piece.id == id) {
            return &piece;
        }
    }
    return nullptr;
}

const LightsaberWorkbench::Piece *LightsaberWorkbench::piece(int id) const {
    for (const auto &piece : _pieces) {
        if (piece.id == id) {
            return &piece;
        }
    }
    return nullptr;
}

LightsaberWorkbench::Piece *LightsaberWorkbench::resolve(const std::string &reference) {
    if (!reference.empty() && std::all_of(reference.begin(), reference.end(), [](unsigned char c) { return std::isdigit(c); })) {
        return find(std::atoi(reference.c_str()));
    }
    Piece *installed = nullptr;
    for (auto &piece : _pieces) {
        if (!boost::iequals(piece.component, reference)) {
            continue;
        }
        if (piece.where == Piece::Where::Tray || piece.where == Piece::Where::Pad) {
            return &piece;
        }
        if (!installed) {
            installed = &piece;
        }
    }
    return installed;
}

LightsaberWorkbench::Piece &LightsaberWorkbench::add(std::string component, std::string category, bool fromLightsaber, Piece::Where where, int index, int order) {
    Piece piece;
    piece.id = _nextPiece++;
    piece.component = std::move(component);
    piece.category = std::move(category);
    piece.fromLightsaber = fromLightsaber;
    piece.where = where;
    piece.index = index;
    piece.order = order;
    _pieces.push_back(std::move(piece));
    return _pieces.back();
}

void LightsaberWorkbench::remove(int id) {
    for (auto it = _pieces.begin(); it != _pieces.end(); ++it) {
        if (it->id != id) {
            continue;
        }
        if (it->node && _sceneBuilt) {
            _game.services().scene.graphs.get(kScene).removeRoot(*it->node);
        }
        _pieces.erase(it);
        break;
    }
    if (_selected == id) {
        _selected = 0;
    }
    if (_hovered == id) {
        _hovered = 0;
    }
}

int LightsaberWorkbench::freeTraySlot() const {
    for (int slot = 0;; ++slot) {
        const bool used = std::any_of(_pieces.begin(), _pieces.end(), [slot](const Piece &piece) {
            return piece.where == Piece::Where::Tray && piece.index == slot;
        });
        if (!used) {
            return slot;
        }
    }
}

int LightsaberWorkbench::stagedFromStorage() const {
    return static_cast<int>(std::count_if(_pieces.begin(), _pieces.end(), [](const Piece &piece) {
        return piece.where == Piece::Where::Tray && !piece.fromLightsaber;
    }));
}

int LightsaberWorkbench::takenFromStorage(const std::string &component) const {
    return static_cast<int>(std::count_if(_pieces.begin(), _pieces.end(), [&component](const Piece &piece) {
        return !piece.fromLightsaber && piece.category != kCrystal && piece.component == component;
    }));
}

int LightsaberWorkbench::available(const std::string &component) const {
    if (_ledger.isUnlimited() || isMadeLightsaberAdapter(component)) {
        return -1;
    }
    return std::max(0, _ledger.count(component) - takenFromStorage(component));
}

void LightsaberWorkbench::sendToTray(Piece &piece) {
    piece.where = Piece::Where::Tray;
    piece.index = freeTraySlot();
    piece.order = 0;
    piece.lifted = true;
}

void LightsaberWorkbench::refuse(Piece &piece, const std::string &why) {
    piece.refused = kRefusedTime;
    _message = "Refused: " + why;
}

// STAGING

// Staging takes nothing from storage: the ledger changes only when the work
// is confirmed. What is staged or installed from storage only counts against
// what more may be staged.
std::optional<std::string> LightsaberWorkbench::stage(const std::string &component) {
    if (!isOpen()) {
        return std::string("the bench is not open");
    }
    const auto lower = boost::to_lower_copy(component);
    const auto category = _layout.categoryOf(lower);
    if (category.empty()) {
        return "component " + lower + " is not in " + kLightsaberPartsTable + ".2da";
    }
    if (isMadeLightsaberAdapter(lower) &&
        !lightsaberPartModel(lower, _game.services().resource.twoDas.get(kLightsaberSizesTable).get())) {
        return "adapter " + lower + " cannot be made: one of its sizes has no diameter";
    }
    if (stagedFromStorage() >= _tuning.maxStaged) {
        return "the tray is full: " + std::to_string(_tuning.maxStaged) + " components are staged";
    }
    if (!_ledger.canSupply(lower, takenFromStorage(lower) + 1)) {
        return "storage has no more " + lower;
    }
    auto &staged = add(lower, category, false, Piece::Where::Tray, freeTraySlot());
    staged.lifted = true;
    const int id = staged.id;
    _selected = id;
    _message = "Staged " + lower;
    if (_tuning.storageInstallsDirectly) {
        install(id);
    }
    return std::nullopt;
}

std::optional<std::string> LightsaberWorkbench::putBack(int id) {
    auto *piece = find(id);
    if (!piece) {
        return std::string("no such component on the bench");
    }
    if (piece->where != Piece::Where::Tray && piece->where != Piece::Where::Pad) {
        return piece->component + " is in the lightsaber: take it out first";
    }
    if (piece->fromLightsaber) {
        return piece->component + " is the lightsaber's own: it goes back to " +
               (piece->category == kCrystal ? "the inventory" : "storage") + " when the construction is confirmed";
    }
    _message = "Put " + piece->component + " back";
    remove(id);
    return std::nullopt;
}

// INSTALLING

std::string LightsaberWorkbench::above(int place) const {
    if (place <= 0) {
        return "";
    }
    const auto &joint = _layout.adapters()[place - 1];
    return joint.empty() ? _layout.parts()[place - 1] : joint.back();
}

std::string LightsaberWorkbench::below(int place) const {
    const auto &parts = _layout.parts();
    if (place < 0 || place + 1 >= static_cast<int>(parts.size())) {
        return "";
    }
    const auto &joint = _layout.adapters()[place];
    return joint.empty() ? parts[place + 1] : joint.front();
}

std::vector<std::string> LightsaberWorkbench::misfits() const {
    std::vector<std::string> result;
    if (!isOpen()) {
        return result;
    }
    for (const auto &joint : _layout.joints()) {
        if (joint.problem) {
            result.push_back(*joint.problem);
        }
    }
    return result;
}

// A part is judged at each joint it would make with a component already in:
// joined directly, or by one adapter of the table that storage can still
// give, or not at all. An adapter is judged by whether any joint has use of it.
LightsaberWorkbench::Fit LightsaberWorkbench::fitOf(const std::string &component) const {
    Fit fit;
    if (!isOpen()) {
        return fit;
    }
    auto catalogue = _game.services().resource.twoDas.get(kLightsaberPartsTable);
    const auto category = _layout.categoryOf(component);
    const auto &structure = _layout.structure();
    const auto &parts = _layout.parts();
    const auto &adapters = _layout.adapters();
    // A fitting sits on the outside and joins nothing.
    if (isLightsaberFittingCategory(category)) {
        return fit;
    }
    if (category == kAdapter) {
        bool anything = false;
        for (int joint = 0; joint < static_cast<int>(adapters.size()); ++joint) {
            const auto upper = adapters[joint].empty() ? parts[joint] : adapters[joint].back();
            const auto &lower = parts[joint + 1];
            anything = anything || !upper.empty() || !lower.empty();
            const bool joinsUpper = upper.empty() || !lightsaberJointMisfit(upper, component, catalogue.get());
            const bool joinsLower = lower.empty() || !lightsaberJointMisfit(component, lower, catalogue.get());
            if (joinsUpper && joinsLower && (!upper.empty() || !lower.empty())) {
                return fit;
            }
        }
        if (anything) {
            fit.kind = Fit::Kind::Cannot;
            fit.detail = "it joins nothing on the fixture";
        }
        return fit;
    }
    const auto found = std::find(structure.begin(), structure.end(), category);
    if (found == structure.end()) {
        fit.kind = Fit::Kind::Cannot;
        fit.detail = "this lightsaber has no place for a " + category;
        return fit;
    }
    const int place = static_cast<int>(found - structure.begin());
    // As it would be: its two joints made with it in its place.
    auto trialParts = parts;
    trialParts[place] = component;
    const auto trial = resolveLightsaberJoints(trialParts, _layout.adapters(), catalogue.get(),
                                               _game.services().resource.twoDas.get(kLightsaberSizesTable).get());
    for (const int joint : {place - 1, place}) {
        if (joint < 0 || joint >= static_cast<int>(trial.joints.size())) {
            continue;
        }
        const auto &made = trial.joints[joint];
        if (made.problem) {
            fit.kind = Fit::Kind::Cannot;
            fit.detail = *made.problem + ", and no transition can be made between them";
            fit.adapters.clear();
            return fit;
        }
        if (made.made) {
            fit.kind = Fit::Kind::Adapted;
            fit.detail += (fit.detail.empty() ? "joined by a transition made to measure: " : ", ") + made.adapters.front();
            fit.adapters.push_back(made.adapters.front());
        }
    }
    return fit;
}

std::optional<std::string> LightsaberWorkbench::install(int id, std::optional<int> joint) {
    if (!isOpen()) {
        return std::string("the bench is not open");
    }
    _complete = false;
    auto *piece = find(id);
    if (!piece) {
        return std::string("no such component on the bench");
    }
    if (piece->where != Piece::Where::Tray && piece->where != Piece::Where::Pad) {
        return piece->component + " is in the lightsaber already";
    }
    std::optional<std::string> failure;
    if (piece->category == kCrystal) {
        failure = installCrystal(*piece);
    } else if (piece->category == kAdapter) {
        failure = installAdapter(*piece, joint);
    } else {
        failure = installPart(*piece);
    }
    if (!failure) {
        _preview = false;
    }
    return failure;
}

// A part goes into the place of its category, in any order: only the
// components it would touch are asked whether they join it.
std::optional<std::string> LightsaberWorkbench::installPart(Piece &piece) {
    const auto &structure = _layout.structure();
    const auto found = std::find(structure.begin(), structure.end(), piece.category);
    if (found == structure.end()) {
        const auto why = "this lightsaber has no place for a " + piece.category;
        refuse(piece, why);
        return why;
    }
    const int place = static_cast<int>(found - structure.begin());
    // Its joints are made as they need: refused only where none can be.
    auto &twoDas = _game.services().resource.twoDas;
    auto trialParts = _layout.parts();
    trialParts[place] = piece.component;
    const auto trial = resolveLightsaberJoints(trialParts, _layout.adapters(), twoDas.get(kLightsaberPartsTable).get(),
                                               twoDas.get(kLightsaberSizesTable).get());
    std::optional<std::string> misfit;
    for (const int joint : {place - 1, place}) {
        if (!misfit && joint >= 0 && joint < static_cast<int>(trial.joints.size())) {
            misfit = trial.joints[joint].problem;
        }
    }
    if (misfit && _tuning.rejectMisfits) {
        refuse(piece, *misfit);
        return misfit;
    }
    const int id = piece.id;
    const int slot = piece.index;
    for (auto &other : _pieces) {
        if (other.where == Piece::Where::Place && other.index == place) {
            if (_tuning.replacedToTray || other.fromLightsaber) {
                other.where = Piece::Where::Tray;
                other.index = slot;
                other.lifted = true;
            } else {
                remove(other.id);
            }
            break;
        }
    }
    auto *moved = find(id);
    if (auto failure = _layout.setPart(place, moved->component)) {
        return failure;
    }
    moved->where = Piece::Where::Place;
    moved->index = place;
    moved->order = 0;
    moved->lifted = true;
    std::string told = "Installed " + moved->component + (misfit ? " (it does not join: " + *misfit + ")" : "");
    const auto &joints = _layout.joints();
    for (const int joint : {place - 1, place}) {
        if (joint >= 0 && joint < static_cast<int>(joints.size()) && joints[joint].made) {
            told += "; joined by " + joints[joint].adapters.front() + ", made to measure";
        }
    }
    _message = told + syncJoints();
    return std::nullopt;
}

// An adapter goes to the joint asked for, at its lower end. With none asked
// for it goes to the first joint it mends, joining both the components there
// that don't join one another; else the first where it joins what is there.
std::optional<std::string> LightsaberWorkbench::installAdapter(Piece &piece, std::optional<int> joint) {
    const auto &parts = _layout.parts();
    const auto &adapters = _layout.adapters();
    auto catalogue = _game.services().resource.twoDas.get(kLightsaberPartsTable);
    const int joints = static_cast<int>(adapters.size());
    auto misfitAt = [&](int at) -> std::optional<std::string> {
        const auto upper = adapters[at].empty() ? parts[at] : adapters[at].back();
        const auto &lower = parts[at + 1];
        auto misfit = upper.empty() ? std::nullopt : lightsaberJointMisfit(upper, piece.component, catalogue.get());
        if (!misfit && !lower.empty()) {
            misfit = lightsaberJointMisfit(piece.component, lower, catalogue.get());
        }
        return misfit;
    };
    if (joint && (*joint < 0 || *joint >= joints)) {
        return std::string("no such joint");
    }
    int chosen = joint.value_or(-1);
    if (chosen < 0) {
        int joins = -1;
        for (int at = 0; at < joints && chosen < 0; ++at) {
            if (misfitAt(at)) {
                continue;
            }
            const auto upper = adapters[at].empty() ? parts[at] : adapters[at].back();
            const auto &lower = parts[at + 1];
            if (!upper.empty() && !lower.empty() && lightsaberJointMisfit(upper, lower, catalogue.get())) {
                chosen = at;
            } else if (joins < 0 && (!upper.empty() || !lower.empty())) {
                joins = at;
            }
        }
        if (chosen < 0) {
            chosen = joins;
        }
        if (chosen < 0) {
            const std::string why = joints > 0 ? misfitAt(0).value_or(piece.component + " has nothing to join yet: put a part in first")
                                               : "this lightsaber has no joints";
            if (_tuning.rejectMisfits || joints == 0) {
                refuse(piece, why);
                return why;
            }
            chosen = 0;
        }
    }
    const auto misfit = misfitAt(chosen);
    if (misfit && _tuning.rejectMisfits) {
        refuse(piece, *misfit);
        return misfit;
    }
    if (auto failure = _layout.addAdapter(chosen, piece.component)) {
        return failure;
    }
    piece.where = Piece::Where::Joint;
    piece.index = chosen;
    piece.order = static_cast<int>(adapters[chosen].size()) - 1;
    piece.lifted = true;
    const std::string told = "Installed " + piece.component + " at joint " + std::to_string(chosen + 1) + (misfit ? " (it does not join: " + *misfit + ")" : "");
    _message = told + syncJoints();
    return std::nullopt;
}

// The crystal chosen goes into the lightsaber; the one it had comes out to
// wait beside the pad, its own still until the work is confirmed.
std::optional<std::string> LightsaberWorkbench::installCrystal(Piece &piece) {
    if (piece.fromLightsaber) {
        // The lightsaber's own crystal goes back in: no other is installed.
        for (auto &other : _pieces) {
            if (other.category == kCrystal && other.where == Piece::Where::Mount) {
                other.where = Piece::Where::Pad;
                other.lifted = true;
            }
        }
        _layout.clearCrystal();
    } else if (auto failure = _layout.setCrystal(piece.component)) {
        refuse(piece, *failure);
        return failure;
    } else {
        for (auto &other : _pieces) {
            if (other.category == kCrystal && other.where == Piece::Where::Mount) {
                other.where = Piece::Where::Pad;
                other.lifted = true;
            }
        }
    }
    piece.where = Piece::Where::Mount;
    piece.lifted = true;
    _message = "Installed crystal " + piece.component;
    return std::nullopt;
}

std::optional<std::string> LightsaberWorkbench::takeOut(int id) {
    if (!isOpen()) {
        return std::string("the bench is not open");
    }
    _complete = false;
    auto *piece = find(id);
    if (!piece) {
        return std::string("no such component on the bench");
    }
    if (piece->made) {
        return piece->component + " is made to measure for its joint: it stays while the parts either side need it (install an adapter there to replace it)";
    }
    std::string told;
    switch (piece->where) {
    case Piece::Where::Place:
        if (auto failure = _layout.clearPart(piece->index)) {
            return failure;
        }
        sendToTray(*piece);
        told = syncJoints();
        break;
    case Piece::Where::Joint: {
        const int joint = piece->index;
        const int order = piece->order;
        if (auto failure = _layout.removeAdapter(joint, order)) {
            return failure;
        }
        for (auto &other : _pieces) {
            if (!other.made && other.where == Piece::Where::Joint && other.index == joint && other.order > order) {
                --other.order;
            }
        }
        sendToTray(*piece);
        told = syncJoints();
        break;
    }
    case Piece::Where::Mount:
        if (piece->fromLightsaber) {
            return std::string("the lightsaber keeps its crystal until another is installed in its place");
        }
        _layout.clearCrystal();
        piece->where = Piece::Where::Pad;
        piece->lifted = true;
        // The lightsaber's own crystal, taken out for this one, goes back in.
        for (auto &other : _pieces) {
            if (other.category == kCrystal && other.fromLightsaber) {
                other.where = Piece::Where::Mount;
                other.lifted = true;
            }
        }
        break;
    default:
        return piece->component + " is not in the lightsaber";
    }
    _preview = false;
    _message = "Took out " + piece->component + told;
    return std::nullopt;
}

std::optional<std::string> LightsaberWorkbench::use(const std::string &component) {
    // Past the tray: its limit is for what waits on it.
    const int limit = _tuning.maxStaged;
    const bool direct = _tuning.storageInstallsDirectly;
    _tuning.maxStaged = std::numeric_limits<int>::max() / 2;
    _tuning.storageInstallsDirectly = false;
    const auto failure = stage(component);
    _tuning.maxStaged = limit;
    _tuning.storageInstallsDirectly = direct;
    if (failure) {
        return failure;
    }
    const int id = _pieces.back().id;
    if (auto refused = install(id)) {
        remove(id);
        _message = "Refused: " + *refused;
        return refused;
    }
    return std::nullopt;
}

// EXPERIMENT (V2): the choice is the player's; putting it in is the bench's.
// What was chosen before in that place goes back to storage, never to the
// tray; a built lightsaber's own component goes aside, as it would come out
// of it, and back in when chosen again.
std::optional<std::string> LightsaberWorkbench::choose(const std::string &component) {
    if (!isOpen()) {
        return std::string("the bench is not open");
    }
    const auto lower = boost::to_lower_copy(component);
    const auto category = _layout.categoryOf(lower);
    if (category.empty()) {
        return "component " + lower + " is not in " + kLightsaberPartsTable + ".2da";
    }
    if (category == kAdapter) {
        // Adapters are made as joints need them; one is chosen only by hand, as before.
        return use(lower);
    }
    if (category == kLightsaberGripCategory) {
        _takenFrom.reset();
        if (auto failure = _layout.setGrip(lower)) {
            return failure;
        }
        _message = "Put grip " + lower + " on the body";
        return std::nullopt;
    }
    if (category == kLightsaberActivatorCategory) {
        // An activator is a fitting on the hilt, no piece of the mat and no place of the form: it
        // goes where it first fits; a click from its bin then has it follow the pointer (click).
        _takenFrom.reset();
        for (const auto &fitting : _layout.fittings()) {
            if (fitting.component == lower) {
                _message = lower + " is on the hilt already";
                return std::nullopt;
            }
        }
        if (auto failure = _layout.addFitting(lower)) {
            return failure;
        }
        _message = "Put " + lower + " on the hilt";
        return std::nullopt;
    }
    const auto &structure = _layout.structure();
    const auto found = std::find(structure.begin(), structure.end(), category);
    if (found == structure.end()) {
        return "this lightsaber has no place for a " + category;
    }
    const int place = static_cast<int>(found - structure.begin());
    const auto current = std::find_if(_pieces.begin(), _pieces.end(), [place](const Piece &piece) {
        return piece.where == Piece::Where::Place && piece.index == place;
    });
    if (current != _pieces.end() && current->component == lower) {
        _message = lower + " is chosen already";
        return std::nullopt;
    }
    // V4C: a candidate of it on the mat is the one used; what it replaces stays on the mat to compare.
    const auto candidate = std::find_if(_pieces.begin(), _pieces.end(), [this, &lower](const Piece &piece) {
        return isCandidate(piece) && !piece.fromLightsaber && piece.component == lower;
    });
    if (candidate != _pieces.end()) {
        _preview = false;
        return install(candidate->id);
    }
    std::string previous;
    if (current != _pieces.end() && !current->fromLightsaber) {
        previous = current->component;
        if (auto failure = _layout.clearPart(place)) {
            return failure;
        }
        remove(current->id);
        syncJoints();
    }
    const auto own = std::find_if(_pieces.begin(), _pieces.end(), [&lower](const Piece &piece) {
        return piece.fromLightsaber && piece.where == Piece::Where::Tray && piece.component == lower;
    });
    auto failure = own != _pieces.end() ? install(own->id) : use(lower);
    if (failure && !previous.empty()) {
        // Refused: what was chosen before stays chosen.
        use(previous);
        _message = "Refused: " + *failure;
    }
    _preview = false;
    return failure;
}

std::optional<std::string> LightsaberWorkbench::release(int id) {
    auto *piece = find(id);
    if (!piece) {
        return std::string("no such component on the bench");
    }
    if (piece->fromLightsaber) {
        return piece->component + " is the lightsaber's own: choose another to replace it";
    }
    if (piece->made) {
        return piece->component + " is made to measure for its joint";
    }
    const std::string component = piece->component;
    const std::string category = piece->category;
    _complete = false;
    _preview = false;
    switch (piece->where) {
    case Piece::Where::Place: {
        if (auto failure = _layout.clearPart(piece->index)) {
            return failure;
        }
        remove(id);
        // A built lightsaber's own component, set aside for it, goes back in.
        const auto own = std::find_if(_pieces.begin(), _pieces.end(), [&category](const Piece &other) {
            return other.fromLightsaber && other.where == Piece::Where::Tray && other.category == category;
        });
        const int ownId = own != _pieces.end() ? own->id : 0;
        std::string told = syncJoints();
        if (ownId) {
            install(ownId);
        }
        _message = "Put " + component + " back" + told;
        return std::nullopt;
    }
    case Piece::Where::Mount:
        if (auto failure = takeOut(id)) {
            return failure;
        }
        remove(id);
        _message = "Put " + component + " away";
        return std::nullopt;
    case Piece::Where::Joint:
        if (auto failure = takeOut(id)) {
            return failure;
        }
        return putBack(id);
    default:
        return putBack(id);
    }
}

std::vector<std::pair<std::string, int>> LightsaberWorkbench::chainComponents() const {
    std::vector<std::pair<std::string, int>> chain;
    const auto &components = _layout.components();
    for (int index = 0; index < static_cast<int>(components.size()); ++index) {
        std::string component = components[index];
        if (!component.empty() && component.front() == '~') {
            component = component.substr(1);
        }
        if (!isLightsaberFittingCategory(_layout.categoryOf(component))) {
            chain.emplace_back(components[index], index);
        }
    }
    return chain;
}

std::vector<std::string> LightsaberWorkbench::drawerCategories() const {
    if (!isOpen()) {
        return {};
    }
    auto categories = _layout.structure();
    if (!_layout.componentsOf(kLightsaberActivatorCategory).empty()) {
        categories.push_back(kLightsaberActivatorCategory);
    }
    if (!_layout.componentsOf(kLightsaberGripCategory).empty()) {
        categories.push_back(kLightsaberGripCategory);
    }
    return categories;
}

glm::mat4 LightsaberWorkbench::lieInBin(const std::string &category, const glm::vec3 &at, float length, float rise) const {
    if (isLightsaberFittingCategory(category)) {
        // a body kept with the grips (longer than any strip) is laid down as a part is
        if (category == kLightsaberGripCategory && length > 0.09f) {
            return laidInBin(at, length, rise, false);
        }
        // as its model lies: an activator standing as on a hilt, a grip's strip along its compartment
        return glm::translate(glm::mat4(1.0f), at + glm::vec3(0.0f, 0.0f, rise + (category == kLightsaberGripCategory ? 0.01f : 0.0f)));
    }
    // every part along its compartment, seen from the side, not end on; V6 prototypes: turned in it
    if (_tuning.drawerItemYaw != 0.0f) {
        return glm::translate(glm::mat4(1.0f), at) * glm::toMat4(glm::angleAxis(glm::radians(_tuning.drawerItemYaw), glm::vec3(0.0f, 0.0f, 1.0f))) *
               laidInBin(glm::vec3(0.0f), length, rise, false);
    }
    return laidInBin(at, length, rise, false);
}

void LightsaberWorkbench::openChest(const std::string &category, int fits) {
    _hoveredDrawerItem = -1;
    const auto categories = drawerCategories();
    std::string shown = category.empty() ? _chestLastCategory : category;
    if (shown != kChestEveryKind && std::find(categories.begin(), categories.end(), shown) == categories.end()) {
        shown = categories.empty() ? std::string() : categories.front();
    }
    _chestOpen = true;
    _chestCategory = shown;
    _chestLastCategory = shown;
    _chestFits = fits;
    _drawerPage = 0;
    _rowTarget = 0.0f;
    if (_viewName != kDrawer) {
        setView(kDrawer);
    }
}

void LightsaberWorkbench::closeChest() {
    _hoveredDrawerItem = -1;
    const bool wasOpen = _chestOpen;
    _chestOpen = false;
    _chestFits = -1;
    if (wasOpen && _viewName == kDrawer) {
        setView(_layout.lightsaber() && !preparing() ? kAssembly : kBench);
    }
}

std::vector<std::string> LightsaberWorkbench::chestContents() const {
    if (!_chestOpen) {
        return {};
    }
    // Kept while nothing it depends on changed: what fits is asked of the joints, part by part.
    std::string key = _chestCategory + "|" + std::to_string(_chestFits) + "|";
    for (const auto &component : _layout.components()) {
        key += component + ",";
    }
    for (const auto &part : _layout.parts()) {
        key += part + ";";
    }
    if (key == _chestContentsKey) {
        return _chestContentsKept;
    }
    std::vector<std::string> result;
    const auto &structure = _layout.structure();
    if (_chestFits >= 0 && _chestFits < static_cast<int>(structure.size())) {
        // Opened from an empty place: the parts of its kind that join what is either side as it is.
        for (const auto &component : _layout.componentsOf(structure[_chestFits])) {
            if (fitOf(component).kind == Fit::Kind::Fits) {
                result.push_back(component);
            }
        }
    } else {
        for (const auto &category : drawerCategories()) {
            if (_chestCategory == kChestEveryKind || category == _chestCategory) {
                const auto of = _layout.componentsOf(category);
                result.insert(result.end(), of.begin(), of.end());
            }
        }
    }
    _chestContentsKey = key;
    _chestContentsKept = result;
    return result;
}

LightsaberWorkbench::DrawerGrid LightsaberWorkbench::drawerGrid() const {
    DrawerGrid grid;
    grid.columns = std::max(1, _tuning.drawerColumns);
    grid.rows = std::max(1, _tuning.drawerRows);
    grid.spacingX = _tuning.drawerSpacingX;
    grid.spacingY = _tuning.drawerSpacingY;
    return grid;
}

std::optional<std::string> LightsaberWorkbench::stepPart(int steps) {
    if (!_chestOpen || steps == 0) {
        return std::string("the drawer is not open");
    }
    const auto &structure = _layout.structure();
    const bool fitting = _chestFits >= 0 && _chestFits < static_cast<int>(structure.size());
    std::string kind = fitting ? structure[_chestFits] : _chestCategory;
    if (kind == kChestEveryKind) {
        // under every kind, the kind of the page shown
        const auto page = drawerPage();
        kind = page.empty() ? std::string() : _layout.categoryOf(page.front());
    }
    if (kind.empty() || kind == kLightsaberActivatorCategory) {
        return std::string("activators are put on one by one: click one");
    }
    std::string current;
    if (kind == kLightsaberGripCategory) {
        current = _layout.grip();
    } else {
        const auto found = std::find(structure.begin(), structure.end(), kind);
        if (found == structure.end()) {
            return "this lightsaber has no place for a " + kind;
        }
        current = _layout.parts()[found - structure.begin()];
    }
    const auto list = fitting || _chestCategory != kChestEveryKind ? chestContents() : _layout.componentsOf(kind);
    if (list.empty()) {
        return "the drawer has no " + kind;
    }
    const int count = static_cast<int>(list.size());
    const auto at = std::find(list.begin(), list.end(), current);
    int index = at != list.end() ? static_cast<int>(at - list.begin()) : (steps > 0 ? -1 : count);
    const int step = steps > 0 ? 1 : -1;
    for (int tries = 0; tries < count; ++tries) {
        index = ((index + step) % count + count) % count;
        if (list[index] != current && available(list[index]) != 0) {
            break;
        }
    }
    const std::string next = list[index];
    if (next == current) {
        return "storage has no other " + kind;
    }
    // Its page shown (scrolling: it brought over the tray), and it taken from where it lies there.
    if (_tuning.drawerScroll) {
        const auto all = chestContents();
        const int at = static_cast<int>(std::find(all.begin(), all.end(), next) - all.begin());
        const int columns = trayWindow();
        if (at < _rowTarget) {
            scrollTray(at - static_cast<int>(_rowTarget));
        } else if (at > _rowTarget + columns - 1) {
            scrollTray(at - static_cast<int>(_rowTarget) - columns + 1);
        }
    }
    const auto pages = chestPages();
    for (int page = 0; page < static_cast<int>(pages.size()); ++page) {
        const auto found = std::find(pages[page].begin(), pages[page].end(), next);
        if (found != pages[page].end()) {
            _drawerPage = page;
            const DrawerGrid grid = drawerGrid();
            const int item = static_cast<int>(found - pages[page].begin());
            const int rows = std::max(1, std::min(grid.rows, (static_cast<int>(pages[page].size()) + grid.columns - 1) / grid.columns));
            const glm::vec3 position((item % grid.columns - (grid.columns - 1) * 0.5f) * grid.spacingX, ((rows - 1) * 0.5f - item / grid.columns) * grid.spacingY, 0.0f);
            _takenFrom = std::make_pair(next, glm::vec3(drawerTransform() * lieInBin(kind, position, lengthOf(next), _tuning.matLift)[3]));
        }
    }
    auto failure = choose(next);
    if (failure) {
        _takenFrom.reset();
    }
    return failure;
}

std::vector<std::vector<std::string>> LightsaberWorkbench::chestPages() const {
    std::vector<std::vector<std::string>> pages;
    const int perPage = drawerGrid().perPage();
    std::string kind;
    for (const auto &component : chestContents()) {
        // a new page when this one is full, or the kind changes
        const auto category = _layout.categoryOf(component);
        if (pages.empty() || static_cast<int>(pages.back().size()) >= perPage || category != kind) {
            pages.emplace_back();
            kind = category;
        }
        pages.back().push_back(component);
    }
    return pages;
}

std::optional<std::string> LightsaberWorkbench::stepPartByKey(int steps) {
    if (inspecting()) {
        return std::string("parts are changed at the bench, not under inspection");
    }
    if (!_chestOpen) {
        openChest(_chestCategory, _chestFits);
        return _chestOpen ? std::nullopt : std::optional<std::string>("the parts case cannot open here");
    }
    return stepPart(steps);
}

void LightsaberWorkbench::stepKind(int steps) {
    if (steps == 0 || inspecting()) {
        return;
    }
    const auto categories = drawerCategories();
    const int count = static_cast<int>(categories.size());
    if (count == 0) {
        return;
    }
    const auto at = std::find(categories.begin(), categories.end(), _chestFits >= 0 ? std::string() : _chestCategory);
    int index = at == categories.end() ? -1 : static_cast<int>(at - categories.begin());
    if (!_chestOpen && index >= 0) {
        openChest(categories[index]);          // shut: opened on the kind it last showed
        return;
    }
    index = steps < 0 ? (index <= 0 ? count - 1 : index - 1) : (index + 1) % count;
    openChest(categories[index]);
}

void LightsaberWorkbench::scrollTray(int items) {
    if (!_chestOpen) {
        return;
    }
    if (!_tuning.drawerScroll) {
        turnDrawerPage(items > 0 ? 1 : -1);
        return;
    }
    const int count = static_cast<int>(chestContents().size());
    _rowTarget = std::clamp(_rowTarget + static_cast<float>(items), 0.0f, static_cast<float>(std::max(0, count - trayWindow())));
}

std::string LightsaberWorkbench::activeKind() const {
    if (!_chestOpen) {
        return std::string();
    }
    const auto &structure = _layout.structure();
    if (_chestFits >= 0 && _chestFits < static_cast<int>(structure.size())) {
        return structure[_chestFits];
    }
    if (_chestCategory == kChestEveryKind) {
        const auto page = drawerPage();
        return page.empty() ? std::string() : _layout.categoryOf(page.front());
    }
    return _chestCategory;
}

bool LightsaberWorkbench::inDesign(const std::string &component) const {
    const auto &parts = _layout.parts();
    if (std::find(parts.begin(), parts.end(), component) != parts.end() || _layout.grip() == component) {
        return true;
    }
    const auto &fittings = _layout.fittings();
    return std::any_of(fittings.begin(), fittings.end(), [&component](const auto &fitting) { return fitting.component == component; });
}

int LightsaberWorkbench::envSet() const {
    switch (_tuning.environment) {
    case 1:
        return _envSets[0].table ? 0 : -1;
    case 2:
    case 3:
        return _envSets[1].table ? 1 : -1;
    case 4:
        return _envSets[2].table ? 2 : -1;
    case 5:
        return _envSets[3].table ? 3 : -1;
    case 6:
        return _envSets[4].table ? 4 : -1;
    default:
        return -1;
    }
}

std::optional<std::string> LightsaberWorkbench::applyLayout(const std::string &name) {
    auto &tuning = _tuning;
    const auto common = [&tuning]() {
        tuning.roomDim = 0.0f;
        tuning.coverDrop = Tuning().coverDrop;
        tuning.separateInternals = false;
        tuning.internalsFrameMechanics = true;
        tuning.internalsSet = 0;
        tuning.clothSize = Tuning().clothSize;
        tuning.benchFit = false;
        tuning.benchFitMargin = Tuning().benchFitMargin;
        tuning.benchFitLength = Tuning().benchFitLength;
        // V7I: where what is brought out to compare lies (c3h has its own)
        tuning.matOrigin = Tuning().matOrigin;
        tuning.matFront = Tuning().matFront;
        tuning.matRows = Tuning().matRows;
        tuning.matLeftFront = Tuning().matLeftFront;
        tuning.matLeftSlope = Tuning().matLeftSlope;
        tuning.matRight = Tuning().matRight;
        tuning.matNarrowFrom = Tuning().matNarrowFrom;
        tuning.matWideTo = Tuning().matWideTo;
        tuning.matRowPitch = Tuning().matRowPitch;
        tuning.benchFieldOfView = 0.0f;
        tuning.benchHeadroom = 0.0f;
        tuning.internalsFit = false;
        tuning.internalsFieldOfView = 0.0f;
        tuning.internalsFitMargin = Tuning().internalsFitMargin;
        tuning.views[kBench] = Tuning().views[kBench];
        tuning.bookAt = Tuning().bookAt;
        tuning.holocronAt = Tuning().holocronAt;
        tuning.toolsAt = Tuning().toolsAt;
        tuning.buildFieldOfView = 0.0f;
        tuning.trayStyle = 0;
        tuning.drawerScroll = false;
        tuning.drawerItemYaw = 0.0f;
        tuning.trayScaleX = 1.0f;
        tuning.trayScaleY = 1.0f;
        tuning.showStation = false;
        tuning.chestPosition = glm::vec3(0.0f, -0.29f, 0.0f);
        tuning.chestDrawerOut = 0.0f;
        tuning.chestDrawerFloor = 0.012f;
        tuning.drawerColumns = 3;
        tuning.drawerRows = 3;
        tuning.drawerSpacingX = 0.14f;
        tuning.drawerSpacingY = 0.078f;
        tuning.stationStyle = 0;
        tuning.buildFit = false;
        tuning.trayRise = 0.0f;
        tuning.trayTilt = 0.0f;
        tuning.trayYaw = 0.0f;
        tuning.showLiners = true;
        tuning.cradleTop = 0.024f;
        tuning.supportSeat = 0.058f;
        tuning.supportStyle = 0;
        tuning.coverTravel = 0.0f;
        tuning.trayDim = 1.0f;
        tuning.fixtureOrigin = Tuning().fixtureOrigin;
        tuning.ambient = Tuning().ambient;
        tuning.dimRoom = false;
        tuning.environment = 0;
        tuning.contactShadows = false;
        tuning.crystalPad = Tuning().crystalPad;
        tuning.views[kInternals] = Tuning().views[kInternals];
    };
    // Each view's focus is from the open tray's middle; solved for a 0.30 m hilt at 1280 by 720
    // with the whole tray above the case panel (2026-11-29).
    if (name == "v6") {
        common();
        tuning.views[kDrawer] = View {{0.0f, 0.04f, 0.008f}, 0.0f, 41.0f, 0.62f};
    } else if (name == "a") {
        // A: the case and its 3 by 3 tray as V6, the camera nearer and lower on the hilt
        common();
        tuning.views[kDrawer] = View {{0.0f, -0.05f, 0.038f}, 0.0f, 34.0f, 0.43f};
    } else if (name == "b") {
        // B: one row of four, side on, in a long tray that slides out behind the cradle; the hilt large in front
        common();
        tuning.trayStyle = 1;
        tuning.drawerScroll = true;
        tuning.chestPosition = glm::vec3(0.0f, -0.09f, 0.0f);
        tuning.chestDrawerOut = -0.135f;
        tuning.chestDrawerFloor = 0.02f;
        tuning.drawerColumns = 4;
        tuning.drawerRows = 1;
        tuning.drawerSpacingX = 0.145f;
        tuning.drawerSpacingY = 0.08f;
        tuning.trayScaleX = 0.98f;
        tuning.trayScaleY = 0.95f;
        tuning.views[kDrawer] = View {{0.0f, -0.025f, 0.03f}, 0.0f, 54.0f, 0.51f};
    } else if (name == "c") {
        // C: a shallow, slightly turned view; a compact row of four, turned in it, sliding out in
        // front of the cradle from a low platform under both
        common();
        tuning.trayStyle = 1;
        tuning.drawerScroll = true;
        tuning.showStation = true;
        tuning.chestPosition = glm::vec3(0.0f, -0.12f, 0.0f);
        tuning.chestDrawerOut = 0.14f;
        tuning.chestDrawerFloor = 0.012f;
        tuning.drawerColumns = 4;
        tuning.drawerRows = 1;
        tuning.drawerSpacingX = 0.105f;
        tuning.drawerSpacingY = 0.11f;
        tuning.drawerItemYaw = 35.0f;
        tuning.trayScaleX = 0.72f;
        tuning.trayScaleY = 1.2f;
        tuning.buildFieldOfView = 28.0f;
        tuning.views[kDrawer] = View {{0.02f, -0.06f, 0.038f}, 12.0f, 20.0f, 0.48f};
    } else if (name == "c1" || name == "c2" || name == "c3" || name == "c3p" || name == "c3s" || name == "c3k" || name == "c3w" || name == "c3g" || name == "c3h") {
        // C1-C3 (2026-11-29): C's shallow view kept, the tray where it does not loom: the integrated
        // platform, a continuous channel tray without pads, the view fitted to the screen and turned
        // about the hilt
        common();
        tuning.trayStyle = 2;
        tuning.drawerScroll = true;
        tuning.stationStyle = 2;
        tuning.buildFit = true;
        tuning.showLiners = false;
        tuning.supportStyle = 1;
        if (name == "c1") {
            // C1: behind the hilt, risen and tilted towards the player: a rack of four, side on
            tuning.trayStyle = 3;
            tuning.chestPosition = glm::vec3(0.0f, -0.02f, 0.0f);
            tuning.chestDrawerOut = -0.13f;
            tuning.chestDrawerFloor = 0.01f;
            tuning.trayRise = 0.15f;
            tuning.trayTilt = 32.0f;
            tuning.drawerColumns = 4;
            tuning.drawerRows = 1;
            tuning.drawerSpacingX = 0.14f;
            tuning.drawerSpacingY = 0.08f;
            tuning.trayScaleX = 0.96f;
            tuning.trayScaleY = 0.9f;
            tuning.buildFieldOfView = 30.0f;
            tuning.views[kDrawer] = View {{0.0f, 0.0f, 0.0f}, 10.0f, 18.0f, 0.6f};
        } else if (name == "c2") {
            // C2: beside the hilt, at the emitter's end: a standing board of four, one above
            // another, turned to the player; the hilt the larger part of the picture
            tuning.chestPosition = glm::vec3(0.3f, 0.17f, 0.0f);
            tuning.chestDrawerOut = 0.0f;
            tuning.chestDrawerFloor = 0.12f;
            tuning.trayRise = 0.0f;
            tuning.trayTilt = 62.0f;
            tuning.trayYaw = -18.0f;
            tuning.drawerColumns = 1;
            tuning.drawerRows = 4;
            tuning.drawerSpacingX = 0.15f;
            tuning.drawerSpacingY = 0.065f;
            tuning.trayScaleX = 0.27f;
            tuning.trayScaleY = 2.7f;
            tuning.buildFieldOfView = 30.0f;
            tuning.views[kDrawer] = View {{0.0f, 0.0f, 0.0f}, -8.0f, 16.0f, 0.6f};
        } else {
            // C3 refined (2026-11-29): the construction station. The hilt lower, on two compact
            // clamps riding the station's rail; in front, close, the recessed channel (its cover
            // sliding back into the plate), four parts turned in it, a little subdued; a long lens
            // from further back; a darker room, the station's warm light on the hilt.
            tuning.stationStyle = 3;
            tuning.trayStyle = 4;
            tuning.supportStyle = 2;
            tuning.cradleTop = 0.012f;
            tuning.supportSeat = 0.022f;
            tuning.fixtureOrigin = glm::vec3(0.0f, -0.09f, 0.057f);
            tuning.chestPosition = glm::vec3(0.0f, -0.2f, 0.0f);
            tuning.chestDrawerOut = 0.0f;
            tuning.chestDrawerFloor = 0.002f;
            tuning.coverAt = glm::vec3(0.0f, -0.11f, 0.008f);
            tuning.coverTravel = 0.09f;
            // three side on, nearly along the channel: turned further, their wide open ends faced
            // the camera and looked larger than the hilt (2026-11-29 trial: 4 at 58, 3 at 22, 3 at 10)
            tuning.drawerColumns = 3;
            tuning.drawerRows = 1;
            tuning.drawerSpacingX = 0.13f;
            tuning.drawerSpacingY = 0.08f;
            tuning.drawerItemYaw = 10.0f;
            tuning.trayDim = 0.65f;
            tuning.dimRoom = true;
            tuning.buildFieldOfView = 13.0f;
            tuning.ambient = 0.48f;
            tuning.views[kDrawer] = View {{0.0f, 0.0f, 0.0f}, 10.0f, 21.0f, 1.2f};
            if (name == "c3" || name == "c3s" || name == "c3k" || name == "c3w" || name == "c3g" || name == "c3h") {
                // V7: the same construction, presented in the Dantooine Enclave: the K1 worktable
                // with the authored station set into it, its clamps and cover, the room behind
                tuning.environment = 1;
                tuning.stationStyle = 4;
                tuning.supportStyle = 3;
                tuning.dimRoom = false;
                // contact shadows off: blended quads write depth in this renderer and cut holes in what lies behind them (2026-11-29)
                tuning.contactShadows = false;
                tuning.ambient = 0.42f;
                if (name == "c3s" || name == "c3k" || name == "c3w" || name == "c3g" || name == "c3h") {
                    // V7C: the production Enclave (c3k), and its authored-room fallback (c3s): contact
                    // shadows on; K1's sloped task-light housing behind the station
                    tuning.environment = name == "c3k" ? 3 : 2;
                    tuning.contactShadows = true;
                    // V7D: one compact workspace. Behind the station its strip light on the table's
                    // kerb; behind that, where the table was empty, the manuscript, the holocron and
                    // the internals' cloth; the instruments beside the station's controls. The
                    // default view is fitted to all of it, from a little to the right, so that the
                    // hilt lies a little aslant; the internals view is fitted to the cloth.
                    tuning.lampAt = glm::vec3(0.0f, 0.137f, 0.0f);
                    tuning.bookAt = glm::vec3(-0.215f, 0.305f, 5.0f);
                    tuning.holocronAt = glm::vec3(0.035f, 0.34f, 25.0f);
                    tuning.crystalPad = glm::vec3(0.26f, 0.345f, 0.006f);
                    tuning.toolsAt = glm::vec3(0.47f, -0.1f, 82.0f);
                    tuning.benchFit = true;
                    tuning.benchFieldOfView = 24.0f;
                    tuning.benchHeadroom = 0.03f;
                    tuning.views[kBench] = View {{0.0f, 0.0f, 0.0f}, 22.0f, 34.0f, 1.6f};
                    tuning.internalsFit = true;
                    tuning.internalsFieldOfView = 24.0f;
                    tuning.views[kInternals] = View {{0.0f, 0.0f, 0.0f}, 12.0f, 62.0f, 0.9f};
                    tuning.internalsFitMargin = 0.04f;
                    // the room dim behind the work; the weapon lit by the bench's own lights
                    tuning.ambient = 0.3f;
                    tuning.roomDim = 0.55f;
                }
                if (name == "c3w" || name == "c3g" || name == "c3h") {
                    // V7F (2026-11-30): the integrated worktable. The table is the construction
                    // station: a flush metal working plate in the stone, the channel a recess in it
                    // under a flush cover that drops under the plate as it slides back, the rail a low
                    // housing on the plate, the task light two strips in the plate's back edge. The
                    // workspace as the user arranged it with Rearrange, the objects on the plate.
                    tuning.environment = 4;
                    tuning.fixtureOrigin = glm::vec3(-0.005f, -0.112f, 0.057f);
                    tuning.chestPosition = glm::vec3(-0.005f, -0.222f, -0.01f);
                    tuning.coverAt = glm::vec3(0.0f, -0.11f, -0.002f);
                    tuning.coverDrop = 0.008f;
                    tuning.lampAt = glm::vec3(-0.005f, 0.215f, 0.0f);
                    tuning.bookAt = glm::vec3(-0.376f, -0.097f, 32.5f);
                    tuning.holocronAt = glm::vec3(-0.227f, 0.053f, 12.5f);
                    tuning.crystalPad = glm::vec3(0.321f, 0.043f, 0.006f);
                    tuning.toolsAt = glm::vec3(0.372f, -0.218f, 74.0f);
                    tuning.hiltShadowZ = 0.0045f;
                    // a little shallower and turned, the hilt aslant and about 45 % of the
                    // screen's width: the manuscript and the cloth framing it from the edges
                    tuning.views[kBench] = View {{0.0f, 0.0f, 0.0f}, 18.0f, 38.0f, 1.6f};
                    tuning.benchFitMargin = -0.06f;
                }
                if (name == "c3g" || name == "c3h") {
                    // V7G (2026-11-30): the artificer's workspace on V7F's worktable, from the user's
                    // Rearrange arrangement (exported 2026-11-30 13:01): the manuscript and holocron
                    // at the back left, the hilt in the middle, the channel in front; a shallower view
                    tuning.environment = 5;
                    tuning.lampAt = glm::vec3(tuning.fixtureOrigin.x, tuning.fixtureOrigin.y, 0.0f);
                    tuning.bookAt = glm::vec3(-0.3236f, 0.0219f, 32.5f);
                    tuning.holocronAt = glm::vec3(-0.1382f, 0.0989f, 12.5f);
                    tuning.crystalPad = glm::vec3(0.268f, 0.0993f, 0.006f);
                    tuning.toolsAt = glm::vec3(0.2563f, -0.2181f, 74.0f);
                    tuning.views[kBench] = View {{0.0f, 0.0f, 0.0f}, 18.0f, 28.8f, 1.6f};
                    tuning.benchFitMargin = -0.05f;
                    // the mechanism at the back right, loose on the plate; the crystals on a small cloth
                    // at the front right; four instruments about the front and the edges
                    tuning.separateInternals = true;
                    tuning.mechanicsAt = glm::vec3(0.25f, 0.085f, -8.0f);
                    tuning.crystalPad = glm::vec3(0.335f, -0.245f, 0.0025f);
                    tuning.clothSize = glm::vec3(0.2f, 0.15f, 0.01f);
                    tuning.toolAt = {{{-0.35f, -0.165f, 95.0f}, {-0.27f, -0.3f, 68.0f}, {0.03f, -0.316f, -4.0f}, {0.4f, -0.075f, 22.0f}}};
                    // the internals view takes in the mechanism and the cloth together, from lower: closer
                    tuning.views[kInternals] = View {{0.0f, 0.0f, 0.0f}, -6.0f, 50.0f, 0.9f};
                    tuning.internalsFitMargin = 0.01f;
                    // the hilt hovers over two suspension units on the plate's mounting row
                    tuning.supportStyle = 4;
                    tuning.cradleTop = 0.0f;
                    tuning.supportSeat = 0.030f;
                    if (name == "c3h") {
                        // V7H (2026-11-30): V7G's arrangement with its equipment's artwork (lsp_en5_,
                        // make_workshop.py); the crystals' camera on the cloth alone, closer; the room a
                        // little less dim, the bench's own light a little stronger
                        tuning.environment = 6;
                        tuning.crystalPad = glm::vec3(0.3f, -0.21f, 0.0018f);
                        tuning.clothSize = glm::vec3(0.22f, 0.17f, 0.01f);
                        tuning.internalsFrameMechanics = false;
                        tuning.internalsFitMargin = -0.02f;
                        tuning.views[kInternals] = View {{0.0f, 0.0f, 0.0f}, -4.0f, 56.0f, 0.9f};
                        tuning.ambient = 0.28f;
                        tuning.roomDim = 0.45f;
                        // V7I: the workspace view fitted to the longest hilt the fixture takes, whatever is on it now
                        tuning.benchFitLength = 0.36f;
                        // V8E (2026-12-02): the approved mechanism (set 5: the user's internals with the V8E
                        // artwork) is c3h's own. It was architecture D's (set 1) since V8; the automated
                        // captures always chose set 5 after the layout, so the manual playtest kept showing set 1.
                        // The earlier sets stay selectable: tune internals.set 0..4
                        tuning.internalsSet = 5;
                        // V7I: what is brought out to compare, or set aside by a change, lies on the plate
                        // behind the hilt, between the holocron and the mechanism, in two rows (the left
                        // mat it once had is gone: since V7D it lay under the manuscript and the holocron)
                        tuning.matOrigin = glm::vec3(0.04f, 0.0f, 0.0f);
                        tuning.matFront = 0.02f;
                        tuning.matRows = 2;
                        tuning.matRowPitch = 0.062f;
                        tuning.matLeftFront = -0.1f;
                        tuning.matLeftSlope = 0.0f;
                        tuning.matRight = 0.115f;
                        tuning.matNarrowFrom = 0.8f;
                        tuning.matWideTo = -0.5f;
                        // V7I: the channel's parts rise from it as its cover slides back, and sink into it as the cover
                        // closes, where they lie when it is open as before: they once stood proud of the plate until
                        // the cover was shut and then were gone at once
                        tuning.chestDrawerFloor -= 0.03f;
                        tuning.trayRise += 0.03f;
                    }
                }
            }
        }
    } else {
        return "no layout " + name + ": v6, a, b, c, c1, c2, c3, c3p, c3s, c3k, c3w, c3g or c3h";
    }
    if (name != _layoutName) {
        // V7G: a layout brings its own presentation (c3g its picture shift); arranged further, it is kept
        _presentation = layoutPresentation(name);
    }
    _layoutName = name;
    _rowTarget = 0.0f;
    _rowScroll = 0.0f;
    _drawerKey.clear();
    if (_chestOpen || _viewName == kBench || _viewName == kInternals) {
        // the view the layout gives, at once
        _viewTo = homeView(_viewName, _shiftTo);
        _view = _viewTo;
        _viewTravelled = 1.0f;
        _shiftFrom = _shiftTo;
        _fovFrom = 0.0f;
        _fittedSize = _size;
        _fittedEnv = envSet();
        _fittedCandidates = _crystalCandidates.size();
        _fittedMechanics = mechanicsExtent();
    }
    return std::nullopt;
}

void LightsaberWorkbench::turnDrawerPage(int pages) {
    if (!_chestOpen) {
        return;
    }
    if (_tuning.drawerScroll) {
        scrollTray(pages * trayWindow());
        return;
    }
    const int count = static_cast<int>(chestPages().size());
    _drawerPage = std::clamp(_drawerPage + pages, 0, std::max(0, count - 1));
}

std::vector<std::string> LightsaberWorkbench::drawerPage() const {
    std::vector<std::string> result;
    if (!_chestOpen) {
        return result;
    }
    if (_tuning.drawerScroll) {
        // what is over the scrolling tray
        const auto all = chestContents();
        const int first = static_cast<int>(_rowTarget);
        for (int index = first; index < static_cast<int>(all.size()) && index < first + trayWindow(); ++index) {
            result.push_back(all[index]);
        }
        return result;
    }
    const auto pages = chestPages();
    if (_drawerPage >= 0 && _drawerPage < static_cast<int>(pages.size())) {
        result = pages[_drawerPage];
    }
    return result;
}

// INTERNALS (V2C)

std::vector<LightsaberWorkbench::InternalSlot> LightsaberWorkbench::internalSlots() const {
    std::vector<InternalSlot> result;
    auto &strings = _game.services().resource.strings;
    auto add = [&](const InternalSlotInfo &info) {
        auto name = strings.getText(info.nameStrRef);
        result.push_back(InternalSlot {info.slot, info.upgradeType, name.empty() ? std::string(info.name) : name});
    };
    if (_game.isTSL()) {
        for (const auto &info : kTSLInternalSlots) {
            add(info);
        }
    } else {
        for (const auto &info : kK1InternalSlots) {
            add(info);
        }
    }
    return result;
}

// TSL keeps each slot's upgrade.2da row; KotOR keeps the rows installed, and
// a lightsaber's two crystal slots are its crystal rows in order.
std::optional<std::string> LightsaberWorkbench::builtInternal(int slot) const {
    const auto &lightsaber = _layout.lightsaber();
    auto table = _game.services().resource.twoDas.get(kUpgradeTable);
    if (!lightsaber || !table) {
        return std::nullopt;
    }
    if (_game.isTSL()) {
        const auto &row = lightsaber->upgradeSlots()[slot];
        if (!row || *row >= table->getRowCount()) {
            return std::nullopt;
        }
        return boost::to_lower_copy(table->getString(*row, "Template"));
    }
    const auto slots = internalSlots();
    const auto info = std::find_if(slots.begin(), slots.end(), [slot](const InternalSlot &other) { return other.slot == slot; });
    if (info == slots.end()) {
        return std::nullopt;
    }
    int order = 0;
    for (const auto &other : slots) {
        if (other.slot == slot) {
            break;
        }
        order += other.upgradeType == info->upgradeType ? 1 : 0;
    }
    for (int row = 0; row < table->getRowCount(); ++row) {
        if (table->getInt(row, "UpgradeType", 0) == info->upgradeType && lightsaber->isUpgradeInstalled(row) && order-- == 0) {
            return boost::to_lower_copy(table->getString(row, "Template"));
        }
    }
    return std::nullopt;
}

std::optional<std::string> LightsaberWorkbench::chosenInternal(int slot) const {
    const auto chosen = _internalChoices.find(slot);
    return chosen != _internalChoices.end() ? chosen->second : builtInternal(slot);
}

std::vector<std::shared_ptr<Item>> LightsaberWorkbench::internalCandidates(int slot) const {
    std::vector<std::shared_ptr<Item>> result;
    auto table = _game.services().resource.twoDas.get(kUpgradeTable);
    auto leader = _game.party().getLeader();
    auto inventory = leader ? _game.party().sharedInventoryReceiver(leader) : nullptr;
    const auto slots = internalSlots();
    const auto info = std::find_if(slots.begin(), slots.end(), [slot](const InternalSlot &other) { return other.slot == slot; });
    if (!table || !inventory || info == slots.end()) {
        return result;
    }
    // A lightsaber's two crystal slots never hold the same crystal.
    std::vector<std::string> elsewhere;
    for (const auto &other : slots) {
        if (other.slot != slot && other.upgradeType == info->upgradeType) {
            if (const auto held = chosenInternal(other.slot)) {
                elsewhere.push_back(*held);
            }
        }
    }
    std::vector<std::string> seen;
    for (int row = 0; row < table->getRowCount(); ++row) {
        const auto tag = boost::to_lower_copy(table->getString(row, "Template"));
        if (table->getInt(row, "UpgradeType", 0) != info->upgradeType || tag.empty() ||
            std::find(seen.begin(), seen.end(), tag) != seen.end() || std::find(elsewhere.begin(), elsewhere.end(), tag) != elsewhere.end()) {
            continue;
        }
        seen.push_back(tag);
        if (auto item = inventory->getItemByTag(tag)) {
            result.push_back(item);
        }
    }
    return result;
}

std::optional<std::string> LightsaberWorkbench::chooseInternal(int slot, const std::optional<std::string> &tag) {
    if (!isOpen()) {
        return std::string("the bench is not open");
    }
    const auto slots = internalSlots();
    const auto info = std::find_if(slots.begin(), slots.end(), [slot](const InternalSlot &other) { return other.slot == slot; });
    if (info == slots.end()) {
        return "this lightsaber has no upgrade slot " + std::to_string(slot);
    }
    const auto lower = tag ? std::optional<std::string>(boost::to_lower_copy(*tag)) : std::nullopt;
    if (lower) {
        const auto candidates = internalCandidates(slot);
        const bool carried = std::any_of(candidates.begin(), candidates.end(), [&lower](const std::shared_ptr<Item> &item) {
            return boost::iequals(item->tag(), *lower);
        });
        if (!carried && lower != builtInternal(slot)) {
            return "the party has no " + *lower + " for the " + info->name + " slot, or it is chosen for the other one";
        }
    }
    _complete = false;
    if (lower == builtInternal(slot)) {
        _internalChoices.erase(slot);
    } else {
        _internalChoices[slot] = lower;
    }
    _message = lower ? "Chose " + *lower + " for the " + info->name + " slot" : "The " + info->name + " slot is to be empty";
    return std::nullopt;
}

std::optional<std::string> LightsaberWorkbench::internalsRefusal() const {
    for (const auto &[slot, tag] : _internalChoices) {
        if (!tag) {
            continue;
        }
        const auto candidates = internalCandidates(slot);
        const bool carried = std::any_of(candidates.begin(), candidates.end(), [&tag](const std::shared_ptr<Item> &item) {
            return boost::iequals(item->tag(), *tag);
        });
        if (!carried) {
            return "the party no longer has " + *tag + ", or it is chosen for two slots";
        }
    }
    return std::nullopt;
}

// As the upgrade screen does, slot by slot: the upgrade there comes out and
// goes back to the party, then the one chosen is taken from the party and goes
// in. TSL records the first upgrade.2da row with the upgrade's template and
// takes its properties; KotOR records the row.
void LightsaberWorkbench::applyInternals(Item &lightsaber) {
    auto table = _game.services().resource.twoDas.get(kUpgradeTable);
    auto leader = _game.party().getLeader();
    auto inventory = leader ? _game.party().sharedInventoryReceiver(leader) : nullptr;
    if (!table || !inventory) {
        return;
    }
    const bool tsl = _game.isTSL();
    const auto slots = internalSlots();
    auto rowOf = [&table](const std::string &tag, std::optional<int> upgradeType) -> std::optional<int> {
        for (int row = 0; row < table->getRowCount(); ++row) {
            if (boost::iequals(table->getString(row, "Template"), tag) && (!upgradeType || table->getInt(row, "UpgradeType", 0) == *upgradeType)) {
                return row;
            }
        }
        return std::nullopt;
    };
    for (const auto &[slot, tag] : _internalChoices) {
        const auto info = std::find_if(slots.begin(), slots.end(), [slot = slot](const InternalSlot &other) { return other.slot == slot; });
        if (info == slots.end()) {
            continue;
        }
        if (const auto built = builtInternal(slot)) {
            if (tsl) {
                lightsaber.removeUpgrade(slot);
                lightsaber.setUpgradeSlot(slot, std::nullopt);
            } else if (const auto row = rowOf(*built, info->upgradeType)) {
                lightsaber.setUpgradeInstalled(*row, false);
            }
            inventory->addItem(*built);
        }
        if (!tag) {
            continue;
        }
        auto stack = inventory->getItemByTag(*tag);
        const auto row = rowOf(*tag, info->upgradeType);
        if (!stack || !row) {
            continue;
        }
        std::shared_ptr<Item> taken = stack;
        if (stack->stackSize() > 1) {
            taken = takeEquipmentCandidate(_game, *inventory, stack);
        } else {
            inventory->removeItemStack(stack);
        }
        if (tsl) {
            lightsaber.setUpgradeSlot(slot, rowOf(*tag, std::nullopt));
            lightsaber.addUpgrade(*taken, slot);
        } else {
            lightsaber.setUpgradeInstalled(*row, true);
        }
    }
    _internalChoices.clear();
}

LightsaberWorkbench::CrystalLook LightsaberWorkbench::crystalLook(const std::string &tag) const {
    CrystalLook look;
    look.model = kCrystalModel;
    auto looks = _game.services().resource.twoDas.get(kCrystalLooksTable);
    for (int row = 0; looks && row < looks->getRowCount(); ++row) {
        if (boost::iequals(looks->getString(row, "tag"), tag)) {
            look.model = boost::to_lower_copy(looks->getString(row, "model"));
            look.texture = boost::to_lower_copy(looks->getString(row, "texture"));
            look.listed = true;
            look.rest = looks->getFloat(row, "rest", 0.0f);
            look.modelD = boost::to_lower_copy(looks->getString(row, "modeld"));
            look.textureD = boost::to_lower_copy(looks->getString(row, "textured"));
            look.model9 = boost::to_lower_copy(looks->getString(row, "model9"));
            look.texture9 = boost::to_lower_copy(looks->getString(row, "texture9"));
            look.length = looks->getFloat(row, "length", 0.0f);
            look.gripZ = looks->getFloat(row, "gripz", 0.0f);
            std::vector<std::string> steps;
            const std::string profile = looks->getString(row, "profile");
            if (!profile.empty()) {
                boost::split(steps, profile, boost::is_any_of("_"));
                look.profile.clear();
                for (const auto &step : steps) {
                    try {
                        look.profile.push_back(std::stof(step) * 0.001f);
                    } catch (const std::exception &) {
                        look.profile.clear();
                        break;
                    }
                }
            }
            for (int direction = 0; direction < 3; ++direction) {
                const std::string column = std::string("reach") + (direction == 0 ? "30" : direction == 1 ? "150" : "270");
                const std::string values = looks->getString(row, column);
                look.along[direction].clear();
                if (values.empty()) {
                    continue;
                }
                std::vector<std::string> parts;
                boost::split(parts, values, boost::is_any_of("_"));
                for (const auto &part : parts) {
                    try {
                        look.along[direction].push_back(std::stof(part) * 0.001f);
                    } catch (const std::exception &) {
                        look.along[direction].clear();
                        break;
                    }
                }
                if (look.along[direction].size() != look.profile.size()) {
                    look.along[direction].clear();
                }
            }
        }
    }
    // Its shape says how it comes to rest when put down: a cluster, a rounded stone and a stub
    // sit on their bases; the long ones, a prism, a shard, a twin, lie on their sides.
    look.lies = !(boost::ends_with(look.model, "cluster") || boost::ends_with(look.model, "round") || boost::ends_with(look.model, "stub"));
    return look;
}

// V8: the seats. V5 (set 0): the support's 80 mm centred on the chamber, the crystals in line on it at
// 4, 41 and 70 mm, the cell under it, the conduit, lens and internal emitter 2, 34 and 36 mm into the
// emitter. Architecture D (set 1; v8/scripts/feasibility_d.py): the three crystal units (103 mm) end
// at the chamber's top, the power assembly and gate (90 mm) under them, the energisers, lens and
// internal emitter 2, 32 and 42 mm into the emitter. The crystals' feet from the units' markers.
float LightsaberWorkbench::markerHeight(const std::string &model, const std::string &marker, float fallback) const {
    auto found = _game.services().resource.models.get(model);
    if (!found) {
        return fallback;
    }
    auto node = found->getNodeByNameRecursive(marker);
    return node ? node->absoluteTransform()[3].z : fallback;
}

LightsaberWorkbench::InternalSeats LightsaberWorkbench::internalSeats(float chamberStart, float chamberLength, float emitterStart) const {
    InternalSeats seats;
    if (_tuning.internalsSet >= 3) {
        // V8C (set 4): the user's own mechanism takes the same path, its pieces in the i9 roles: the power
        // cell (with the primary crystal's socket and claws), the supplementary assemblies on its top, the
        // lens holder as the coupler and the user's stepped emitter as the head, with no stem.
        // V8B: the i9 family. The power assembly from the body's foot, the chamber (its crystals) on its
        // gate, the coupler on the chamber; if the coupler would reach a narrow neck of the emitter (its
        // measured bore, the parts table's "bore"), the stack is let down as far as the body's foot
        // allows. The projection head under the emitter's blade exit (its "blade" marker); the stem
        // between. Lengths from the models' markers (v8/V8B.md).
        const std::string chamberModel = genericModel(kRoleSupport);
        const std::string couplerModel = genericModel(kRoleConduit);
        const std::string headModel = genericModel(kRoleEmitter);
        const float lp = markerHeight(genericModel(kRoleCell), "mate_top", 0.078f);
        const float lc = markerHeight(chamberModel, "mate_top", 0.1025f);
        const float lk = markerHeight(couplerModel, "mate_top", 0.013f);
        const float lh = markerHeight(headModel, "mate_top", 0.0045f);
        const auto &structure = _layout.structure();
        const auto &parts = _layout.parts();
        std::vector<Slot> closed;
        std::vector<std::vector<Slot>> joints;
        layOut(closed, joints, true);
        auto indexOf = [&structure](const char *name) {
            const auto found = std::find(structure.begin(), structure.end(), std::string(name));
            return found != structure.end() ? static_cast<int>(found - structure.begin()) : -1;
        };
        const int chamberIndex = indexOf("chamber");
        const int bodyIndex = indexOf("body");
        const int emitterIndex = indexOf("emitter");
        const float delta = chamberIndex >= 0 && chamberIndex < static_cast<int>(closed.size()) ? chamberStart - closed[chamberIndex].start : 0.0f;
        const float bodyStart = bodyIndex >= 0 && bodyIndex < static_cast<int>(closed.size()) ? closed[bodyIndex].start + delta : chamberStart - lp - 0.001f;
        // the emitter's blade exit and its bore, by its model and its row in the parts table
        float blade = 0.0955f;
        std::vector<float> bore;
        if (emitterIndex >= 0 && emitterIndex < static_cast<int>(parts.size()) && !parts[emitterIndex].empty()) {
            auto &resource = _game.services().resource;
            if (const auto model = lightsaberPartModel(parts[emitterIndex], resource.twoDas.get(kLightsaberSizesTable).get())) {
                blade = markerHeight(*model, "blade", blade) - markerHeight(*model, "bottom", 0.0f);
            }
            if (auto catalogue = resource.twoDas.get(kLightsaberPartsTable)) {
                for (int row = 0; row < catalogue->getRowCount(); ++row) {
                    if (boost::iequals(catalogue->getString(row, "model"), parts[emitterIndex])) {
                        std::vector<std::string> steps;
                        const std::string text = catalogue->getString(row, "bore");
                        // run-length: <radius in tenths of a mm>x<how many mm> (install_v8b.py)
                        if (!text.empty()) {
                            boost::split(steps, text, boost::is_any_of("_"));
                            for (const auto &step : steps) {
                                const auto cross = step.find('x');
                                try {
                                    const float radius = std::stof(step.substr(0, cross)) * 0.0001f;
                                    const int count = cross == std::string::npos ? 1 : std::stoi(step.substr(cross + 1));
                                    bore.insert(bore.end(), std::max(0, count), radius);
                                } catch (const std::exception &) {
                                    bore.push_back(0.0f);
                                }
                            }
                        }
                    }
                }
            }
        }
        seats.emitterLength = lh;
        if (_tuning.internalsSet == 5) {
            // V8E (2026-12-02): every emitter seated where the user's file seats the user's own (its top a fixed
            // height above the housing's foot; lower in L, by the user), whatever the blade exit: the blade
            // leaves from one height in every housing (the user's plane, the housings' "blade" marker), the
            // emitters' crowns standing at or a little above it
            seats.emitter = emitterStart + v8dEmitterSeatTop(partIn("emitter")) - lh;
        } else {
            seats.emitter = emitterStart + blade - lh - 0.0003f;
        }
        float couplerRadius = 0.0118f;
        if (auto model = _game.services().resource.models.get(couplerModel)) {
            const auto &box = model->aabb();
            couplerRadius = std::max({std::abs(box.min().x), std::abs(box.max().x), std::abs(box.min().y), std::abs(box.max().y)});
        }
        float powerFoot = bodyStart + 0.001f;
        const float top = powerFoot + lp + lc + lk;
        // (V8D, set 5: the lens holder's own profile was checked against every emitter's bore
        // (v8d/scripts/compat_v8d.py): its slim neck enters the emitter, its wide body never does; the
        // stack stays at its seats)
        for (size_t step = 0; _tuning.internalsSet != 5 && step < bore.size(); ++step) {
            const float z = static_cast<float>(step) * 0.001f;
            if (emitterStart + z >= seats.emitter) {
                break;
            }
            if (bore[step] > 0.0f && bore[step] < couplerRadius + 0.0002f) {
                const float neck = emitterStart + z;
                if (top > neck) {
                    powerFoot = std::max(bodyStart, powerFoot - (top - neck));
                    seats.overrun = std::max(0.0f, powerFoot + lp + lc + lk - neck);
                }
                break;
            }
        }
        seats.cell = powerFoot;
        seats.cellLength = lp;
        seats.support = powerFoot + lp;
        seats.supportLength = lc;
        seats.principal = seats.support + markerHeight(chamberModel, "crystal_p", 0.0055f);
        // the supplementary crystals in order: the first in the first cartridge, whichever slot it is for
        const float first = seats.support + markerHeight(chamberModel, "crystal_1", 0.0435f);
        const float second = seats.support + markerHeight(chamberModel, "crystal_2", 0.073f);
        const bool one = chosenInternal(kInternalRoles[kRoleCrystalOne].slot).has_value();
        seats.auxOne = first;
        seats.auxTwo = one ? second : first;
        seats.conduit = seats.support + lc;
        seats.conduitLength = lk;
        seats.lens = seats.conduit + markerHeight(couplerModel, "lens", 0.002f);
        seats.stem = seats.conduit + lk;
        seats.stemLength = std::max(0.0f, seats.emitter - seats.stem);
        if (_tuning.internalsSet == 4) {
            // V8C: each crystal stands on its seat unless the one below reaches it; then it slides up
            // through its collar (it stays held while it spans the collar) to stand 1 mm clear. The lens
            // holder keeps the user's 4.2 mm above the top crystal's tip. Crystals keep their size.
            auto lengthOf = [this](const std::optional<std::string> &tag) {
                return tag ? crystalLook(*tag).length : 0.0f;
            };
            std::optional<std::string> colour;
            for (const auto &piece : _pieces) {
                if (piece.category == kCrystal && piece.where == Piece::Where::Mount && (!colour || !piece.fromLightsaber)) {
                    colour = piece.component;
                }
            }
            std::vector<std::optional<std::string>> held;
            for (const int role : {kRoleCrystalOne, kRoleCrystalTwo}) {
                if (const auto crystal = chosenInternal(kInternalRoles[role].slot)) {
                    held.push_back(crystal);
                }
            }
            float tip = seats.principal + lengthOf(colour);
            if (!held.empty()) {
                seats.auxOne = std::max(seats.auxOne, tip + 0.001f);
                tip = seats.auxOne + lengthOf(held[0]);
            }
            if (held.size() > 1) {
                seats.auxTwo = std::max(seats.auxTwo, tip + 0.001f);
                tip = seats.auxTwo + lengthOf(held[1]);
            } else {
                seats.auxTwo = seats.auxOne;
            }
            const float lift = std::max(0.0f, tip + 0.0042f - seats.conduit);
            seats.conduit += lift;
            seats.lens += lift;
            seats.stem = seats.conduit + lk;
            seats.stemLength = std::max(0.0f, seats.emitter - seats.stem);
            if (seats.conduit + lk > seats.emitter) {
                seats.overrun = std::max(seats.overrun, seats.conduit + lk - seats.emitter);
            }
        }
        if (_tuning.internalsSet == 5) {
            // V8D: each crystal at its own seat, by its own authored size: the primary standing on the
            // contact in the claws' cup; a supplementary crystal centred in its collar (the chamber model's
            // crystal_1c, crystal_2c). Only if a crystal is too long to stand clear of the one below is it
            // lifted, and that is reported: the crystals were sized not to need it (v8d/V8D.md).
            auto lengthOf = [this](const std::optional<std::string> &tag) {
                return tag ? crystalLook(*tag).length : 0.0f;
            };
            std::optional<std::string> colour;
            for (const auto &piece : _pieces) {
                if (piece.category == kCrystal && piece.where == Piece::Where::Mount && (!colour || !piece.fromLightsaber)) {
                    colour = piece.component;
                }
            }
            std::vector<std::optional<std::string>> held;
            for (const int role : {kRoleCrystalOne, kRoleCrystalTwo}) {
                if (const auto crystal = chosenInternal(kInternalRoles[role].slot)) {
                    held.push_back(crystal);
                }
            }
            float tip = seats.principal + lengthOf(colour);
            const float centres[2] = {seats.support + markerHeight(chamberModel, "crystal_1c", 0.0227f), seats.support + markerHeight(chamberModel, "crystal_2c", 0.0503f)};
            float *aux[2] = {&seats.auxOne, &seats.auxTwo};
            for (size_t k = 0; k < held.size() && k < 2; ++k) {
                const float length = lengthOf(held[k]);
                float foot = centres[k] - 0.5f * length;
                if (foot < tip + 0.0005f) {
                    warn("Assembly: supplementary crystal " + *held[k] + " is too long for its collar; lifted " + std::to_string(static_cast<int>(std::lround((tip + 0.0005f - foot) * 1000.0f))) + " mm",
                         LogChannel::Global);
                    foot = tip + 0.0005f;
                }
                *aux[k] = foot;
                tip = foot + length;
            }
            if (held.size() < 2) {
                seats.auxTwo = seats.auxOne;
            }
        }
        if (seats.overrun > 0.0f) {
            warn("Assembly: the internal mechanism does not fit this hilt's neck by " + std::to_string(static_cast<int>(std::lround(seats.overrun * 1000.0f))) + " mm",
                 LogChannel::Global);
        }
        return seats;
    }
    if (_tuning.internalsSet >= 1) {
        // V8: architecture D. The lengths and the crystals' feet are the models' own markers (the
        // values here are what D's first models have, for a model without them): the chamber's stack
        // (103 mm) ends at the chamber's top; the power assembly and gate (90 mm) under it; in the
        // emitter, the energisers, the lens and the internal emitter end to end, 2 mm in.
        const std::string chamberModel = genericModel(kRoleSupport);
        const std::string cellModel = genericModel(kRoleCell);
        seats.supportLength = markerHeight(chamberModel, "mate_top", 0.103f);
        seats.support = chamberStart + chamberLength - seats.supportLength;
        seats.principal = seats.support + markerHeight(chamberModel, "crystal_p", 0.004f);
        seats.auxOne = seats.support + markerHeight(chamberModel, "crystal_1", 0.0435f);
        seats.auxTwo = seats.support + markerHeight(chamberModel, "crystal_2", 0.074f);
        seats.cellLength = markerHeight(cellModel, "mate_top", 0.090f);
        seats.cell = seats.support - seats.cellLength;
        seats.conduit = emitterStart + 0.002f;
        seats.conduitLength = markerHeight(genericModel(kRoleConduit), "mate_top", 0.028f);
        seats.lens = seats.conduit + seats.conduitLength + 0.002f;
        seats.emitter = seats.lens + markerHeight(genericModel(kRoleLens), "mate_top", kLensLength);
        seats.emitterLength = markerHeight(genericModel(kRoleEmitter), "mate_top", 0.040f);
        return seats;
    }
    const float middle = chamberStart + chamberLength * 0.5f;
    seats.supportLength = kMountLength;
    seats.support = middle - kMountLength * 0.5f;
    seats.principal = seats.support + kCrystalSeatMain;
    seats.auxOne = seats.support + kCrystalSeatAuxOne;
    seats.auxTwo = seats.support + kCrystalSeatAuxTwo;
    seats.cellLength = kCellLength;
    seats.cell = seats.support - kCellLength;
    seats.conduit = emitterStart + 0.002f;
    seats.conduitLength = kFocusLength;
    seats.lens = emitterStart + 0.034f;
    seats.emitter = emitterStart + 0.036f;
    seats.emitterLength = kInternalEmitterLength;
    return seats;
}

int LightsaberWorkbench::supplementaryCount() const {
    int count = 0;
    for (const int role : {kRoleCrystalOne, kRoleCrystalTwo}) {
        if (chosenInternal(kInternalRoles[role].slot)) {
            ++count;
        }
    }
    return count;
}

// V8D: where each piece of the user's mechanism lies along the line in the mechanism region, from the
// line's middle (m, along the pieces' own axis): in the order they go together (cell, chamber with its
// supplementary assemblies, lens, lens holder, internal emitter), each the spread apart; or, with a
// spread below 0, at their seats as they stand assembled (the emitter 10 mm beyond the lens holder,
// since where it stands depends on the emitter chosen).
float LightsaberWorkbench::v8dLineOffset(int role) const {
    const int order[] = {kRoleCell, kRoleSupport, kRoleLens, kRoleConduit, kRoleEmitter};
    std::map<int, float> at;
    float low = 1e9f, high = -1e9f;
    auto extent = [this](int r, float &lo, float &hi) {
        lo = hi = 0.0f;
        auto model = _game.services().resource.models.get(genericModel(r));
        if (!model) {
            return false;
        }
        lo = model->aabb().min().z;
        hi = model->aabb().max().z;
        return true;
    };
    if (_tuning.mechanismSpread < 0.0f) {
        const float lp = markerHeight(genericModel(kRoleCell), "mate_top", 0.112f);
        const float lc = markerHeight(genericModel(kRoleSupport), "mate_top", 0.067f);
        const float lk = markerHeight(genericModel(kRoleConduit), "mate_top", 0.027f);
        at[kRoleCell] = 0.0f;
        at[kRoleSupport] = lp;
        at[kRoleConduit] = lp + lc;
        at[kRoleLens] = lp + lc + markerHeight(genericModel(kRoleConduit), "lens", 0.0f);
        float lo, hi;
        extent(kRoleEmitter, lo, hi);
        at[kRoleEmitter] = lp + lc + lk + 0.01f - lo;
    } else {
        float cursor = 0.0f;
        for (const int r : order) {
            float lo, hi;
            if (!extent(r, lo, hi) || hi - lo < 0.001f) {
                at[r] = cursor;
                continue;
            }
            at[r] = cursor - lo;
            cursor += (hi - lo) + _tuning.mechanismSpread;
        }
    }
    for (const int r : order) {
        float lo, hi;
        if (extent(r, lo, hi) && hi - lo >= 0.001f) {
            low = std::min(low, at[r] + lo);
            high = std::max(high, at[r] + hi);
        }
    }
    const float middle = low < high ? 0.5f * (low + high) : 0.0f;
    const auto found = at.find(role);
    return found != at.end() ? found->second - middle : 0.0f;
}

// V8D: the part in a place of the hilt being made ("body", "chamber", "emitter"): its model, or empty.
std::string LightsaberWorkbench::partIn(const char *place) const {
    const auto &structure = _layout.structure();
    const auto &parts = _layout.parts();
    const auto found = std::find(structure.begin(), structure.end(), std::string(place));
    if (found == structure.end()) {
        return std::string();
    }
    const auto index = static_cast<size_t>(found - structure.begin());
    return index < parts.size() ? boost::to_lower_copy(parts[index]) : std::string();
}

// V8D: the user's mechanism in its conventional envelope (c) in the conventional housings, whose bores
// V8D opened to their own walls (bodies A, D, S; chambers A, S); its slender envelope (s) in every
// other hilt (the T-size family). v8d/V8D.md, section 3.
std::string LightsaberWorkbench::v8dVariant() const {
    const std::string body = partIn("body");
    const std::string chamber = partIn("chamber");
    const bool wideBody = body == "lsp_bdy_a" || body == "lsp_bdy_d" || body == "lsp_bdy_s";
    const bool wideChamber = chamber == "lsp_chm_a" || chamber == "lsp_chm_s";
    return wideBody && wideChamber ? "c" : "s";
}

// V8E (2026-12-02): the user's four emitters are the four families of TSL's internal-emitter upgrades
// (u_l_emit_01..13: Deflection 01, 05, 09; Disrupting 02, 06, 10; Phobium 03, 07, 11, 13; Fencing 04, 08, 12).
std::string LightsaberWorkbench::v8dEmitterUpgradeModel(const std::string &tag) {
    const std::string lower = boost::to_lower_copy(tag);
    static const char prefix[] = "u_l_emit_";
    if (!boost::starts_with(lower, prefix) || lower.size() <= sizeof(prefix) - 1) {
        return std::string();
    }
    int number = 0;
    for (size_t i = sizeof(prefix) - 1; i < lower.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(lower[i]))) {
            return std::string();
        }
        number = number * 10 + (lower[i] - '0');
    }
    switch (number) {
    case 1:
    case 5:
    case 9:
        return "lsp_v8d_em_defl";
    case 2:
    case 6:
    case 10:
        return "lsp_v8d_em_disr";
    case 3:
    case 7:
    case 11:
    case 13:
        return "lsp_v8d_em_phob";
    case 4:
    case 8:
    case 12:
        return "lsp_v8d_em_fenc";
    default:
        return std::string();
    }
}

// V8F-B (2026-12-02): the user's lens geometry families (the user's mapping; Adegan confirmed as type 2 by the user):
//   type 1  Kunda, Vibration, Ossus          u_l_lens_01, 05, 06, 10, 11
//   type 2  Pontite, Beam Gem, Dragite, Adegan  u_l_lens_02, 04, 07, 09, 12
//   type 3  Byrothsis                        u_l_lens_03, 08, 13
// V8F-B: an item's own lens model (lsp_v8d_lns<NN>, make_lens_variants.py / export_lens_variants.py)
std::string LightsaberWorkbench::v8dLensItemModel(const std::string &tag) {
    if (v8dLensUpgradeModel(tag).empty()) {
        return std::string();
    }
    char name[32];
    std::snprintf(name, sizeof(name), "lsp_v8d_lns%02d", std::stoi(tag.substr(9)));
    return name;
}

std::string LightsaberWorkbench::v8dLensUpgradeModel(const std::string &tag) {
    const std::string lower = boost::to_lower_copy(tag);
    static const char prefix[] = "u_l_lens_";
    if (!boost::starts_with(lower, prefix) || lower.size() <= sizeof(prefix) - 1) {
        return std::string();
    }
    int number = 0;
    for (size_t i = sizeof(prefix) - 1; i < lower.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(lower[i]))) {
            return std::string();
        }
        number = number * 10 + (lower[i] - '0');
    }
    switch (number) {
    case 1:
    case 5:
    case 6:
    case 10:
    case 11:
        return "lsp_v8d_lns1";
    case 2:
    case 4:
    case 7:
    case 9:
    case 12:
        return "lsp_v8d_lns2";
    case 3:
    case 8:
    case 13:
        return "lsp_v8d_lns3";
    default:
        return std::string();
    }
}

// V8F-C (2026-12-02): the user's energy-cell geometry families, by the series of TSL's energy-cell upgrades (their own
// names and icons in the K2 installation, v8e/mechanism/CELLS.md; not by object order):
//   type 1  Discharge (tapered)      u_l_cell_01, 05, 09
//   type 2  Ion (waisted)            u_l_cell_03, 07, 11
//   type 3  Telgorn (reinforced)     u_l_cell_04, 08, 12
//   type 4  Diatium (conventional)   u_l_cell_02, 06, 10, 13
// Types 5 (specialised) and 6 (improvised) have no upgrade item: the development tuning internals.cellType only.
int LightsaberWorkbench::v8dCellUpgradeFamily(const std::string &tag) {
    const std::string lower = boost::to_lower_copy(tag);
    static const char prefix[] = "u_l_cell_";
    if (!boost::starts_with(lower, prefix) || lower.size() <= sizeof(prefix) - 1) {
        return 0;
    }
    int number = 0;
    for (size_t i = sizeof(prefix) - 1; i < lower.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(lower[i]))) {
            return 0;
        }
        number = number * 10 + (lower[i] - '0');
    }
    switch (number) {
    case 1:
    case 5:
    case 9:
        return 1;
    case 3:
    case 7:
    case 11:
        return 2;
    case 4:
    case 8:
    case 12:
        return 3;
    case 2:
    case 6:
    case 10:
    case 13:
        return 4;
    default:
        return 0;
    }
}

// V8F-C (2026-12-03): an energy-cell upgrade's own model, its family's geometry wearing the item's own artwork
// (v8e/mechanism/scripts/make_cell_variants.py); the four family masters' items have none and use the family model.
std::string LightsaberWorkbench::v8dCellItemModel(const std::string &tag, const std::string &variant) {
    if (v8dCellUpgradeFamily(tag) == 0) {
        return std::string();
    }
    char name[32];
    std::snprintf(name, sizeof(name), "lsp_v8d_cl%02d_%s", std::stoi(tag.substr(9)), variant.c_str());
    return name;
}

// V8E (2026-12-02): the texture of an internal-emitter upgrade's own artwork, lsp_v8d_emt<NN> for u_l_emit_<NN>
// (v8e/mechanism/scripts/make_emitter_variants.py); empty for anything else.
std::string LightsaberWorkbench::v8dEmitterUpgradeTexture(const std::string &tag) {
    if (v8dEmitterUpgradeModel(tag).empty()) {
        return std::string();
    }
    const int number = std::stoi(tag.substr(9));
    char name[32];
    std::snprintf(name, sizeof(name), "lsp_v8d_emt%02d", number);
    return name;
}

// V8E (2026-12-02, the user's internals fixed.blend; v8e/mechanism/audit/emitter_seats.json): the user's own emitter's
// top stands 95.20 mm above every emitter housing's foot, but in L, where the user lowered it under the crown to
// 86.33 mm. Every emitter (the user's own, the upgrades) is seated by it.
float LightsaberWorkbench::v8dEmitterSeatTop(const std::string &housing) {
    return boost::iequals(housing, "lsp_emt_l") ? 0.086325f : 0.0952f;
}

std::string LightsaberWorkbench::genericModel(int role) const {
    if (_tuning.internalsSet == 5) {
        // V8D: the user's mechanism, refined (export/v8d/mechanism); the internal emitter composed for
        // the emitter housing chosen (its head in that mouth, its stem through that neck)
        const std::string v = v8dVariant();
        switch (role) {
        case kRoleCell: {
            // V8F-C (2026-12-02): a fitted energy-cell upgrade as its geometry family's model (the user's cell types
            // 1-4, each with the approved crystal mount); with none (and in KotOR) the approved standard cell. The
            // development tuning internals.cellType overrides it (types 5 and 6 have no item).
            int family = _tuning.internalsCellType;
            if (family < 0) {
                const auto held = chosenInternal(kInternalRoles[kRoleCell].slot);
                family = held ? v8dCellUpgradeFamily(*held) : 0;
                // (V8F-C variants: the item's own model where it has one)
                if (held) {
                    const std::string own = v8dCellItemModel(*held, v);
                    if (!own.empty() && _game.services().resource.models.get(own)) {
                        return own;
                    }
                }
            }
            if (family >= 1) {
                const std::string model = "lsp_v8d_cl" + std::to_string(family) + "_" + v;
                if (_game.services().resource.models.get(model)) {
                    return model;
                }
            }
            return "lsp_v8d_cell_" + v;
        }
        case kRoleSupport:
            // (resource names are at most 16 characters: longer ones share a name)
            return "lsp_v8d_ch_" + v + std::to_string(1 + supplementaryCount());
        case kRoleConduit:
            return "lsp_v8d_lh_" + v;
        case kRoleLens: {
            // V8F-B (2026-12-02): a fitted focusing-lens upgrade as its geometry family's model (the user's lens types
            // 1-3, optical element and retaining bracket); with none (and in KotOR) the approved standard lens
            // (each item its own model, lsp_v8d_lns<NN>: its family's geometry wearing its own bracket and glass; the
            // family's master model where an item has none)
            if (const auto held = chosenInternal(kInternalRoles[kRoleLens].slot)) {
                for (const std::string &model : {v8dLensItemModel(*held), v8dLensUpgradeModel(*held)}) {
                    if (!model.empty() && _game.services().resource.models.get(model)) {
                        return model;
                    }
                }
            }
            return "lsp_v8d_lens";
        }
        case kRoleEmitter: {
            // V8E (2026-12-02, the user's internals fixed.blend): the internal-emitter upgrade fitted, by its
            // family, as the user's model of it; with none (and in KotOR, whose lightsabers take no emitter
            // upgrade) the user's own emitter, whole. (The per-housing composed emitters of V8D are retired:
            // the user's emitters stand in every housing as drawn; the housings' throats, angled away in the
            // cutscene, are not modelled to take them.)
            if (const auto held = chosenInternal(kInternalRoles[kRoleEmitter].slot)) {
                const std::string model = v8dEmitterUpgradeModel(*held);
                if (!model.empty() && _game.services().resource.models.get(model)) {
                    return model;
                }
            }
            return "lsp_v8d_em_user";
        }
        default:
            break;
        }
    }
    if (_tuning.internalsSet == 4) {
        // V8C: the user's own mechanism (export/v8c); its supplementary assemblies composed for the design's crystals
        switch (role) {
        case kRoleCell:
            return "lsp_v8c_cell";
        case kRoleSupport:
            return "lsp_v8c_chamber_" + std::to_string(1 + supplementaryCount());
        case kRoleConduit:
            return "lsp_v8c_lensholder";
        case kRoleLens:
            return "lsp_v8c_lens";
        case kRoleEmitter:
            return "lsp_v8c_emitter";
        default:
            break;
        }
    }
    if (_tuning.internalsSet == 3) {
        // V8B: the i9 family; its chamber holds as many crystals as the design has
        switch (role) {
        case kRoleCell:
            return "lsp_i9_power";
        case kRoleSupport:
            return "lsp_i9_chamber_" + std::to_string(1 + supplementaryCount());
        case kRoleConduit:
            return "lsp_i9_coupler";
        case kRoleEmitter:
            return "lsp_i9_head";
        default:
            break;
        }
    }
    if (_tuning.internalsSet == 2) {
        // V8 wide (2026-11-30): for housings of about 2 mm walls (export/v8_walls): larger, and the design pass
        switch (role) {
        case kRoleCell:
            return "lsp_i8w_power";
        case kRoleSupport:
            return "lsp_i8w_chamber";
        case kRoleConduit:
            return "lsp_i8w_energ";
        case kRoleEmitter:
            return "lsp_i8w_emit";
        default:
            break;
        }
    }
    if (_tuning.internalsSet == 1) {
        switch (role) {
        case kRoleCell:
            return "lsp_i8_power";
        case kRoleSupport:
            return "lsp_i8_chamber";
        case kRoleConduit:
            return "lsp_i8_energise";
        case kRoleEmitter:
            return "lsp_i8_emit";
        default:
            break;
        }
    }
    return kInternalRoles[role].generic ? kInternalRoles[role].generic : "";
}

float LightsaberWorkbench::CrystalLook::reachAt(float height, int direction) const {
    const auto &steps = direction >= 0 && direction < 3 && !along[direction].empty() ? along[direction] : profile;
    if (steps.size() < 2 || length <= 0.0f || height < 0.0f || height > length) {
        return 0.0f;
    }
    const float at = height / length * static_cast<float>(steps.size() - 1);
    const int below = std::min(static_cast<int>(at), static_cast<int>(steps.size()) - 2);
    const float t = at - static_cast<float>(below);
    return steps[below] * (1.0f - t) + steps[below + 1] * t;
}

// V8: the unit's jaws close on the crystal at its grip; its alignment ring slides on the rods to
// four fifths of the crystal's height (never above where it was made); the pads close on the crystal
// there. Each node keeps its direction from the axis: only its distance (and the ring's height) change.
void LightsaberWorkbench::fitMount(ModelSceneNode &chamber, const std::string &unit, const std::optional<std::string> &crystal) {
    auto *footNode = chamber.getNodeByName("crystal_" + unit);
    auto *ringNode = chamber.getNodeByName("ring_" + unit);
    if (!footNode || !ringNode) {
        return;
    }
    auto rest = [this, &chamber](ModelNodeSceneNode *node) {
        const std::string key = node->modelNode().name();
        auto known = _mountRest.find(key);
        if (known == _mountRest.end()) {
            known = _mountRest.emplace(key, node->localTransform()).first;
        }
        return known->second;
    };
    const float foot = rest(footNode)[3].z;
    const glm::mat4 ringRest = rest(ringNode);
    CrystalLook look;
    if (crystal) {
        look = crystalLook(*crystal);
    }
    const bool fitted = look.profile.size() >= 2 && look.length > 0.0f;
    // closed on nothing: the jaws and pads at their least
    const float closedJaw = unit == "p" ? 0.0022f : 0.0016f;
    const float gripAt = look.gripZ > 0.0f ? look.gripZ : look.length * 0.3f;
    float ringZ = ringRest[3].z;
    if (fitted) {
        ringZ = std::min(ringZ, foot + look.length * 0.8f);
    }
    // each jaw and pad meets the crystal along its own direction (the model's jaws stand at 30, 150 and 270 degrees)
    auto reachOf = [&](int k, float height) {
        return fitted ? std::max(closedJaw, look.reachAt(height, k)) : closedJaw;
    };
    glm::mat4 ring = ringRest;
    ring[3].z = ringZ;
    ringNode->setLocalTransform(ring);
    for (int k = 0; k < 3; ++k) {
        for (const bool jaw : {true, false}) {
            auto *node = chamber.getNodeByName((jaw ? "jaw_" : "pad_") + unit + "_" + std::to_string(k));
            if (!node) {
                continue;
            }
            glm::mat4 placed = rest(node);
            const glm::vec2 from(placed[3].x, placed[3].y);
            const float length = glm::length(from);
            if (length < 1e-6f) {
                continue;
            }
            // a jaw's centre is 0.7 mm out from its face, a pad's 1.75 mm
            const float centre = jaw ? reachOf(k, gripAt) + 0.0007f : reachOf(k, ringZ + 0.00125f - foot) + 0.00175f;
            const glm::vec2 to = from / length * centre;
            placed[3].x = to.x;
            placed[3].y = to.y;
            if (!jaw) {
                placed[3].z = ringZ + 0.00125f;
            }
            node->setLocalTransform(placed);
        }
    }
}

std::string LightsaberWorkbench::itemName(const std::string &tag) const {
    auto leader = _game.party().getLeader();
    auto inventory = leader ? _game.party().sharedInventoryReceiver(leader) : nullptr;
    const auto carried = inventory ? inventory->getItemByTag(tag) : nullptr;
    std::string name = carried && !carried->localizedName().empty() ? carried->localizedName() : tag;
    // TSL's names may begin with a note in braces, which the game never shows.
    if (!name.empty() && name.front() == '{' && name.find('}') != std::string::npos) {
        name = name.substr(name.find('}') + 1);
    }
    return name;
}

std::vector<std::pair<std::string, bool>> LightsaberWorkbench::availableCrystals() const {
    std::vector<std::pair<std::string, bool>> result;
    std::vector<std::string> used;
    for (const auto &piece : _pieces) {
        if (piece.category == kCrystal && !piece.fromLightsaber) {
            used.push_back(boost::to_lower_copy(piece.component));
        }
    }
    for (const auto &[slot, tag] : _internalChoices) {
        if (tag) {
            used.push_back(*tag);
        }
    }
    auto add = [&](const std::string &tag, bool colour) {
        const auto lower = boost::to_lower_copy(tag);
        if (std::find(used.begin(), used.end(), lower) != used.end()) {
            return;
        }
        for (const auto &known : result) {
            if (known.first == lower) {
                return;
            }
        }
        result.emplace_back(lower, colour);
    };
    for (const auto &crystal : _layout.crystalsCarried()) {
        add(crystal->tag(), true);
    }
    for (const int role : {kRoleCrystalOne, kRoleCrystalTwo}) {
        for (const auto &item : internalCandidates(kInternalRoles[role].slot)) {
            add(item->tag(), false);
        }
    }
    return result;
}

// V8: the crystals to choose from lie in a row along the back of the cloth, a page of them at a
// time, each as it rests; only in the crystals' view.
void LightsaberWorkbench::syncCandidates() {
    auto &graph = _game.services().scene.graphs.get(kScene);
    const bool shown = _tuning.loosePreparation && isOpen() && _viewName == kInternals && _internalsRegion == InternalsRegion::Crystals &&
                       _tuning.internalsSet >= 1 && !_assembly;
    const auto available = shown ? availableCrystals() : std::vector<std::pair<std::string, bool>>();
    const int pages = std::max(1, (static_cast<int>(available.size()) + kCandidatesPerPage - 1) / kCandidatesPerPage);
    _candidatePage = std::clamp(_candidatePage, 0, pages - 1);
    std::vector<std::pair<std::string, bool>> page;
    for (int index = _candidatePage * kCandidatesPerPage; index < static_cast<int>(available.size()) && static_cast<int>(page.size()) < kCandidatesPerPage; ++index) {
        page.push_back(available[index]);
    }
    for (size_t index = page.size(); index < _crystalCandidates.size(); ++index) {
        if (_crystalCandidates[index].node) {
            graph.removeRoot(*_crystalCandidates[index].node);
        }
    }
    _crystalCandidates.resize(page.size());
    for (size_t index = 0; index < page.size(); ++index) {
        auto &candidate = _crystalCandidates[index];
        const auto look = crystalLook(page[index].first);
        if (candidate.tag != page[index].first || !candidate.node) {
            if (candidate.node) {
                graph.removeRoot(*candidate.node);
                candidate.node.reset();
            }
            candidate.tag = page[index].first;
            candidate.colour = page[index].second;
            if (auto model = _game.services().resource.models.get(look.model)) {
                candidate.node = graph.newModel(model, ModelUsage::GUI);
                candidate.node->setBlendedDepth(false);
                graph.addRoot(candidate.node);
                if (!look.texture.empty()) {
                    if (auto texture = _game.services().resource.textures.get(look.texture, TextureUsage::MainTex)) {
                        candidate.node->setMainTexture(texture);
                    }
                }
            }
        }
        if (!candidate.node) {
            continue;
        }
        const float across = (static_cast<float>(index) - 0.5f * static_cast<float>(kCandidatesPerPage - 1)) * 0.03f;
        glm::vec3 at = onCloth(glm::vec3(across, 0.055f, 0.0f));
        glm::quat turned = glm::angleAxis(glm::radians(clothTurn() + 80.0f + static_cast<float>(index % 3) * 7.0f), glm::vec3(0.0f, 0.0f, 1.0f));
        if (look.lies) {
            turned = turned * alongFixture();
            at.z += look.rest > 0.0f ? look.rest : kCrystalLying;
        }
        candidate.node->setEnabled(true);
        candidate.node->setHiliteColor(static_cast<int>(index) == _hoveredCandidate ? std::optional<glm::vec3>(glm::vec3(1.25f, 1.2f, 1.1f)) : std::nullopt);
        candidate.node->setLocalTransform(glm::translate(glm::mat4(1.0f), at) * glm::toMat4(turned));
    }
}

// V8: one deliberate choice: a colour crystal goes to the colour crystal's mount, set in it; another
// to the crystal mount chosen, else the first free one. Chosen is provisional: nothing leaves the
// inventory until the work is confirmed.
void LightsaberWorkbench::chooseCandidate(int index) {
    if (index < 0 || index >= static_cast<int>(_crystalCandidates.size())) {
        return;
    }
    const auto candidate = _crystalCandidates[index];
    const std::string name = itemName(candidate.tag);
    if (candidate.colour && _activeCrystalMount < 0) {
        if (auto failure = chooseCrystal(candidate.tag)) {
            _message = "Refused: " + *failure;
        } else if (auto failure = install(_selected)) {
            _message = "Refused: " + *failure;
        } else {
            _message = "Set " + name + " in the colour crystal's mount";
        }
        _activeCrystalMount = -2;
        return;
    }
    int mount = _activeCrystalMount;
    if (candidate.colour && (mount == kRoleCrystalOne || mount == kRoleCrystalTwo)) {
        const auto fits = internalCandidates(kInternalRoles[mount].slot);
        if (std::none_of(fits.begin(), fits.end(), [&candidate](const std::shared_ptr<Item> &item) { return boost::iequals(item->tag(), candidate.tag); })) {
            _message = name + " is a colour crystal: it goes in the colour crystal's mount, not a supplementary one";
            _activeCrystalMount = -2;
            return;
        }
    }
    if (mount != kRoleCrystalOne && mount != kRoleCrystalTwo) {
        mount = !chosenInternal(kInternalRoles[kRoleCrystalOne].slot) ? kRoleCrystalOne : !chosenInternal(kInternalRoles[kRoleCrystalTwo].slot) ? kRoleCrystalTwo : kRoleCrystalOne;
    }
    if (auto failure = chooseInternal(kInternalRoles[mount].slot, candidate.tag)) {
        _message = "Refused: " + *failure;
    } else {
        _message = "Set " + name + (mount == kRoleCrystalOne ? " in the first" : " in the second") + " supplementary mount";
    }
    _activeCrystalMount = -2;
}

// V8: a crystal in its mount: chosen as the mount the next crystal goes to; clicked again, looked at
// close. A part of the mechanism (TSL): its slot steps to the next upgrade carried, then back to none.
void LightsaberWorkbench::clickRole(int role, bool second) {
    if (role == kRoleCrystalOne || role == kRoleCrystalTwo) {
        if (second && _roleNodes[role].node) {
            _crystalFocus = glm::vec3(_roleNodes[role].node->absoluteTransform()[3]);
            settleView();
            return;
        }
        _activeCrystalMount = role;
        _message = std::string(role == kRoleCrystalOne ? "The first" : "The second") + " supplementary mount: choose a crystal on the cloth for it";
        return;
    }
    if (_internalsRegion != InternalsRegion::Mechanism) {
        openInternals(InternalsRegion::Mechanism);
        return;
    }
    const int slot = kInternalRoles[role].slot;
    const auto slots = internalSlots();
    const bool upgradeable = slot >= 0 && std::any_of(slots.begin(), slots.end(), [slot](const InternalSlot &other) { return other.slot == slot; });
    if (!upgradeable) {
        _message = std::string("The ") + kInternalRoles[role].name + " is part of every lightsaber: it is not chosen";
        return;
    }
    stepUpgrade(role, 1);
}

// V8B: a mechanical upgrade's slot to the next (or previous) upgrade carried, through none.
void LightsaberWorkbench::stepUpgrade(int role, int direction) {
    const int slot = kInternalRoles[role].slot;
    std::vector<std::optional<std::string>> choices {std::nullopt};
    for (const auto &item : internalCandidates(slot)) {
        choices.push_back(boost::to_lower_copy(item->tag()));
    }
    if (const auto built = builtInternal(slot)) {
        if (std::find(choices.begin(), choices.end(), built) == choices.end()) {
            choices.push_back(built);
        }
    }
    const auto now = chosenInternal(slot);
    const auto at = std::find(choices.begin(), choices.end(), now);
    const int count = static_cast<int>(choices.size());
    const int index = at == choices.end() ? 0 : static_cast<int>(at - choices.begin());
    const auto next = choices[((index + direction) % count + count) % count];
    if (auto failure = chooseInternal(slot, next)) {
        _message = "Refused: " + *failure;
    } else if (next) {
        _message = "Fitted " + itemName(*next) + " as the " + kInternalRoles[role].name + " (provisionally)";
    } else {
        _message = std::string("The ") + kInternalRoles[role].name + " is to be the lightsaber's own generic one";
    }
}

// V8B: the crystals' region: what each mount holds, taking a crystal out, choosing the mount the next
// crystal goes to, the cloth's pages. Choosing itself is on the cloth.
void LightsaberWorkbench::drawCrystalsPanel() {
    ImGui::SetNextWindowPos(ImVec2(10.0f, 10.0f), ImGuiCond_Always);
    ImGui::Begin("Crystals##v8b", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings);
    ImGui::TextDisabled("Crystals: click one on the cloth to set it, twice to look closer.");
    // the colour crystal's mount
    const auto chosen = std::find_if(_pieces.begin(), _pieces.end(), [](const Piece &piece) { return piece.category == kCrystal && !piece.fromLightsaber; });
    const auto own = std::find_if(_pieces.begin(), _pieces.end(), [](const Piece &piece) { return piece.category == kCrystal && piece.fromLightsaber; });
    const std::string colour = chosen != _pieces.end() ? itemName(chosen->component) : own != _pieces.end() ? itemName(own->component) + " (as built)" : "none";
    if (ImGui::RadioButton("##mountcolour", _activeCrystalMount == -1)) {
        _activeCrystalMount = -1;
    }
    ImGui::SameLine();
    ImGui::Text("Colour crystal: %s", colour.c_str());
    if (chosen != _pieces.end()) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Take out##colour")) {
            const std::string name = itemName(chosen->component);
            release(chosen->id);
            _message = "Took " + name + " out of the colour crystal's mount (back with the party)";
        }
    }
    for (const int role : {kRoleCrystalOne, kRoleCrystalTwo}) {
        const int slot = kInternalRoles[role].slot;
        const auto held = chosenInternal(slot);
        const std::string id = "##mount" + std::to_string(role);
        if (ImGui::RadioButton(id.c_str(), _activeCrystalMount == role)) {
            _activeCrystalMount = role;
        }
        ImGui::SameLine();
        ImGui::Text("%s supplementary: %s", role == kRoleCrystalOne ? "First" : "Second", held ? itemName(*held).c_str() : "empty");
        if (held) {
            ImGui::SameLine();
            if (ImGui::SmallButton(("Take out" + id).c_str())) {
                const std::string name = itemName(*held);
                if (auto failure = chooseInternal(slot, std::nullopt)) {
                    _message = "Refused: " + *failure;
                } else {
                    _message = "Took " + name + " out (back with the party)";
                }
            }
        }
    }
    ImGui::TextDisabled("The mount chosen above takes the next crystal set; none chosen: a colour crystal goes to its mount, another to the first free.");
    const int total = static_cast<int>(availableCrystals().size());
    const int pages = std::max(1, (total + kCandidatesPerPage - 1) / kCandidatesPerPage);
    ImGui::Text("On the cloth: %d crystal%s carried, page %d of %d", total, total == 1 ? "" : "s", _candidatePage + 1, pages);
    ImGui::SameLine();
    ImGui::BeginDisabled(_candidatePage <= 0);
    if (ImGui::SmallButton("<##page")) {
        --_candidatePage;
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(_candidatePage + 1 >= pages);
    if (ImGui::SmallButton(">##page")) {
        ++_candidatePage;
    }
    ImGui::EndDisabled();
    if (ImGui::SmallButton("The mechanism")) {
        openInternals(InternalsRegion::Mechanism);
    }
    ImGui::End();
}

// V8B: the mechanism's region: in TSL its cell, lens and internal emitter, each stepped through the
// upgrades carried; in KotOR the mechanism as every lightsaber has it.
void LightsaberWorkbench::drawMechanismPanel() {
    ImGui::SetNextWindowPos(ImVec2(10.0f, 10.0f), ImGuiCond_Always);
    ImGui::Begin("Mechanism##v8b", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings);
    bool any = false;
    for (const auto &slot : internalSlots()) {
        int role = -1;
        for (int candidate = 0; candidate < kRoleCount; ++candidate) {
            if (kInternalRoles[candidate].slot == slot.slot && kInternalRoles[candidate].generic) {
                role = candidate;
            }
        }
        if (role < 0) {
            continue;
        }
        any = true;
        const auto held = chosenInternal(slot.slot);
        const std::string id = "##upgrade" + std::to_string(role);
        if (ImGui::SmallButton(("<" + id).c_str())) {
            stepUpgrade(role, -1);
        }
        ImGui::SameLine();
        if (ImGui::SmallButton((">" + id).c_str())) {
            stepUpgrade(role, 1);
        }
        ImGui::SameLine();
        ImGui::Text("%s: %s", slot.name.c_str(), held ? itemName(*held).c_str() : "the lightsaber's own");
    }
    if (!any) {
        ImGui::TextDisabled("KotOR lightsabers take no mechanical upgrades: the mechanism is as every lightsaber has it.");
    } else {
        ImGui::TextDisabled("Upgrades are provisional until the work is confirmed; or click a part of the mechanism.");
    }
    if (ImGui::SmallButton("The crystals")) {
        openInternals(InternalsRegion::Crystals);
    }
    ImGui::End();
}

// V8B: the stem is made at its length (a twelve-sided rod, as made adapters are) and follows the
// projection head: below its foot, along its axis. On the bench, the length it was last seated at.
void LightsaberWorkbench::syncStem() {
    auto &graph = _game.services().scene.graphs.get(kScene);
    const auto &head = _roleNodes.size() > kRoleEmitter ? _roleNodes[kRoleEmitter].node : nullptr;
    const bool shown = _tuning.internalsSet == 3 && head && head->isEnabled() && _stemLength > 0.002f;
    char name[64];
    std::snprintf(name, sizeof(name), "ring12_0052_0052_%04d_lsp_i9_stem", static_cast<int>(std::lround(_stemLength * 10000.0f)));
    const std::string key = shown ? name : "";
    if (key != _stemKey) {
        if (_stemNode) {
            graph.removeRoot(*_stemNode);
            _stemNode.reset();
        }
        _stemKey = key;
        if (!key.empty()) {
            if (auto model = _game.services().resource.models.get(key)) {
                _stemNode = graph.newModel(model, ModelUsage::GUI);
                graph.addRoot(_stemNode);
            }
        }
    }
    if (!_stemNode) {
        return;
    }
    _stemNode->setEnabled(shown);
    _stemNode->setFadeAlpha(head->fadeAlpha());
    _stemNode->setLocalTransform(head->localTransform() * glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, -_stemLength)));
}

void LightsaberWorkbench::syncInternals() {
    auto &services = _game.services();
    auto &graph = services.scene.graphs.get(kScene);
    _roleNodes.resize(kRoleCount);
    const bool laidOut = _tuning.loosePreparation && isOpen() && !inspecting();
    for (int role = 0; role < kRoleCount; ++role) {
        const auto &info = kInternalRoles[role];
        auto &shown = _roleNodes[role];
        // What fills it: the upgrade chosen for its slot; else, in a new lightsaber, its generic component.
        const auto choice = info.slot >= 0 ? _internalChoices.find(info.slot) : _internalChoices.end();
        const bool chosen = choice != _internalChoices.end() && choice->second.has_value();
        CrystalLook look;
        look.model.clear();
        if (chosen && !info.generic) {
            look = crystalLook(*choice->second);
        } else if (chosen || (!_layout.lightsaber() && _tuning.showInternals && info.generic)) {
            look.model = info.generic ? genericModel(role) : "";
            // V8E (2026-12-02): each internal-emitter upgrade wears its own artwork on its family's model (the family's
            // approved master with the item's own band or conductor colour, from its icon)
            if (_tuning.internalsSet == 5 && role == kRoleEmitter) {
                if (const auto held = chosenInternal(info.slot)) {
                    const std::string own = v8dEmitterUpgradeTexture(*held);
                    if (!own.empty() && services.resource.textures.get(own, TextureUsage::MainTex)) {
                        look.texture = own;
                    }
                }
            }
            look.lies = true;
            // An upgrade the looks table names has its own model, in the generic one's place. V8: not in D
            // for the cell and the internal emitter, whose V5 upgrade models are D's lengths no longer.
            const bool d = _tuning.internalsSet >= 1 && (role == kRoleCell || role == kRoleEmitter);
            if (chosen && d) {
                // V8: in D, the upgrade's own D model where it has one at this set's sizes (the wide set's are
                // lsp_i8w_*); else D's generic, tinted as chosen
                const CrystalLook own = crystalLook(*choice->second);
                if (_tuning.internalsSet == 2 && boost::starts_with(own.modelD, "lsp_i8w_")) {
                    look.model = own.modelD;
                    look.texture = own.textureD;
                } else if (_tuning.internalsSet == 3 && boost::starts_with(own.model9, "lsp_i9_")) {
                    // V8B: the same identity in the i9 family: its own head or power assembly, in its tier
                    look.model = own.model9;
                    look.texture = own.texture9;
                }
            } else if (chosen && !(_tuning.internalsSet >= 4 && role == kRoleLens)) {
                // (V8C: a chosen lens is the user's lens, its identity marked as chosen, until the
                // upgrade identities are made for this family)
                const CrystalLook own = crystalLook(*choice->second);
                if (own.listed) {
                    look.model = own.model;
                    look.texture = own.texture;
                }
            }
            // A lens rests on its back, its glass up: on its edge it would show only its mount.
            look.lies = role != kRoleLens;
        }
        const std::string wanted = laidOut && !look.model.empty() ? look.model + "|" + look.texture : std::string();
        if (wanted != shown.look) {
            if (shown.node) {
                graph.removeRoot(*shown.node);
                shown.node.reset();
            }
            shown.look = wanted;
            if (!wanted.empty()) {
                if (auto model = services.resource.models.get(look.model)) {
                    shown.node = graph.newModel(model, ModelUsage::GUI);
                    graph.addRoot(shown.node);
                    // V8: a crystal's translucent shell must not hide its own body and veils
                    shown.node->setBlendedDepth(false);
                    if (!look.texture.empty()) {
                        if (auto colour = services.resource.textures.get(look.texture, TextureUsage::MainTex)) {
                            shown.node->setMainTexture(colour);
                        }
                    }
                }
            }
        }
        shown.shown = static_cast<bool>(shown.node);
        if (!shown.node) {
            continue;
        }
        glm::quat turned = glm::angleAxis(glm::radians(info.yaw), glm::vec3(0.0f, 0.0f, 1.0f));
        glm::vec3 at = _tuning.crystalPad + glm::vec3(info.x, info.y, 0.0f);
        if (_tuning.separateInternals) {
            // V7G: the mechanism loose on the plate about its own anchor, each turned its own way; the
            // crystals on their cloth, turned with it
            const auto &spot = kSeparateSpots[role];
            if (info.generic) {
                const float anchorTurn = _tuning.mechanicsAt.z;
                const glm::vec3 along(glm::rotate(glm::mat4(1.0f), glm::radians(anchorTurn), glm::vec3(0.0f, 0.0f, 1.0f)) * glm::vec4(spot.x, spot.y, 0.0f, 0.0f));
                at = glm::vec3(_tuning.mechanicsAt.x, _tuning.mechanicsAt.y, 0.0f) + along;
                turned = glm::angleAxis(glm::radians(anchorTurn + spot.z), glm::vec3(0.0f, 0.0f, 1.0f));
            } else {
                at = onCloth(glm::vec3(spot.x, spot.y, 0.0f));
                turned = glm::angleAxis(glm::radians(clothTurn() + spot.z), glm::vec3(0.0f, 0.0f, 1.0f));
            }
        }
        bool lined = false;
        if (_tuning.separateInternals && info.generic && _tuning.internalsSet == 5) {
            // V8D: the user's mechanism in one line along the fixture, in the order it goes together
            // (v8dLineOffset), resting on the plate on its widest radius; framed whole (mechanicsBox)
            turned = glm::angleAxis(glm::radians(_tuning.mechanicsAt.z), glm::vec3(0.0f, 0.0f, 1.0f)) * alongFixture();
            const glm::vec3 axis = turned * glm::vec3(0.0f, 0.0f, 1.0f);
            at = glm::vec3(_tuning.mechanicsAt.x, _tuning.mechanicsAt.y, kV8dLying) + axis * v8dLineOffset(role);
            lined = true;
        }
        if (look.lies && !lined) {
            turned = turned * alongFixture();
            at.z += info.generic ? kInternalLying : (look.rest > 0.0f ? look.rest : kCrystalLying);
        }
        shown.node->setEnabled(true);
        shown.node->setFadeAlpha(1.0f);
        shown.node->setHiliteColor(chosen && info.generic ? std::optional<glm::vec3>(kChosenUpgradeTint) : std::nullopt);
        shown.node->setLocalTransform(glm::translate(glm::mat4(1.0f), at) * glm::toMat4(turned));
        if (role == kRoleSupport && _tuning.internalsSet >= 1) {
            // V8: the chamber's units made ready for the crystals of the design: the colour crystal set
            // in it (or the lightsaber's own), and the two chosen for the crystal slots
            std::optional<std::string> primary;
            for (const auto &piece : _pieces) {
                if (piece.category == kCrystal && piece.where == Piece::Where::Mount && (!primary || !piece.fromLightsaber)) {
                    primary = piece.component;
                }
            }
            auto chosenFor = [this](int slot) {
                const auto choice = _internalChoices.find(slot);
                return choice != _internalChoices.end() ? choice->second : std::nullopt;
            };
            fitMount(*shown.node, "p", primary);
            if (_tuning.internalsSet >= 3) {
                // V8B: the cartridges hold the supplementary crystals in order, whichever slots they are for
                std::vector<std::optional<std::string>> held;
                for (const int slot : {kInternalRoles[kRoleCrystalOne].slot, kInternalRoles[kRoleCrystalTwo].slot}) {
                    if (const auto crystal = chosenInternal(slot)) {
                        held.push_back(crystal);
                    }
                }
                fitMount(*shown.node, "1", held.size() > 0 ? held[0] : std::nullopt);
                fitMount(*shown.node, "2", held.size() > 1 ? held[1] : std::nullopt);
            } else {
                fitMount(*shown.node, "1", chosenFor(kInternalRoles[kRoleCrystalOne].slot));
                fitMount(*shown.node, "2", chosenFor(kInternalRoles[kRoleCrystalTwo].slot));
            }
        }
    }
}

// ASSEMBLY (V4A; its choreography V4E)

namespace {

// V4G: what the Force moves begins and ends more gently than what a hand puts down: no speed and
// no change of speed at either end.
float gentle(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

glm::mat4 blended(const glm::mat4 &from, const glm::mat4 &to, float u) {
    const glm::vec3 position = glm::mix(glm::vec3(from[3]), glm::vec3(to[3]), u);
    const glm::quat orientation = glm::slerp(glm::quat_cast(glm::mat3(from)), glm::quat_cast(glm::mat3(to)), u);
    return glm::translate(glm::mat4(1.0f), position) * glm::toMat4(orientation);
}

glm::mat4 moved(float x, float y = 0.0f, float z = 0.0f) {
    return glm::translate(glm::mat4(1.0f), glm::vec3(x, y, z));
}

glm::mat4 placed(const glm::vec3 &position, const glm::quat &orientation) {
    return glm::translate(glm::mat4(1.0f), position) * glm::toMat4(orientation);
}

// A thing lifted straight up from where it lies, as it is.
glm::mat4 raised(const glm::mat4 &from, float height) {
    return moved(0.0f, 0.0f, height) * from;
}

} // namespace

bool LightsaberWorkbench::hiltReady() const {
    if (!isOpen()) {
        return false;
    }
    for (const auto &part : _layout.parts()) {
        if (part.empty()) {
            return false;
        }
    }
    return misfits().empty();
}

LightsaberWorkbench::AssemblyMode LightsaberWorkbench::assemblyModeFor(bool modification) const {
    const int mode = modification ? _tuning.assemblyModifyMode : _tuning.assemblyNewMode;
    return mode <= 0 ? AssemblyMode::Full : mode == 1 ? AssemblyMode::Short : mode == 2 ? AssemblyMode::Skip : modification ? AssemblyMode::Short : AssemblyMode::Ceremonial;
}

// The steps follow one another; each begins where the one before ends. The
// short change to a built lightsaber is its own, shorter, sequence: it is
// played while some of the lightsaber is kept; one whose every part is
// replaced is assembled as a new one is.
LightsaberWorkbench::AssemblyTimes LightsaberWorkbench::assemblyTimes(AssemblyMode mode) const {
    AssemblyTimes times;
    if (mode == AssemblyMode::Skip) {
        return times;
    }
    const bool keeps = std::any_of(_pieces.begin(), _pieces.end(), [](const Piece &piece) {
        return piece.fromLightsaber && piece.category != kCrystal && (piece.where == Piece::Where::Place || piece.where == Piece::Where::Joint);
    });
    times.abbreviated = _layout.lightsaber() && mode == AssemblyMode::Short && keeps;
    if (times.abbreviated) {
        times.open = _tuning.modifyRise;
        times.exchange = times.open + _tuning.modifyOpen;
        times.close = times.exchange + _tuning.modifyExchange;
        times.settle = times.close + _tuning.modifyClose;
        times.end = times.settle + _tuning.modifySettle;
        return times;
    }
    // V4G: the profile's moves and stills, one after another.
    const AssemblyProfile &profile = mode == AssemblyMode::Ceremonial ? _tuning.ceremonial : _tuning.ordinary;
    const float s = mode == AssemblyMode::Short ? _tuning.assemblyShortScale : 1.0f;
    times.scale = s;
    times.crystalCount = 1;
    for (const int slot : {0, 2}) {
        const auto chosen = _internalChoices.find(slot);
        if (chosen != _internalChoices.end() && chosen->second) {
            ++times.crystalCount;
        }
    }
    times.lift = profile.still * s;
    times.present = times.lift + profile.rise * s;
    times.open = times.present + profile.poise * s;
    times.opened = times.open + profile.open * s;
    times.mechanism = times.opened + profile.opened * s;
    times.aligned = times.mechanism + profile.mechanism * s;
    times.crystals = times.aligned + profile.aligned * s;
    times.crystalLasts = profile.crystal * s;
    times.auxLasts = profile.auxCrystal * s;
    times.crystalStill = profile.crystalStill * s;
    times.insert = times.crystals + times.crystalLasts + times.crystalStill + (times.crystalCount - 1) * (times.auxLasts + times.crystalStill * 0.5f);
    times.onAxis = times.insert + profile.insert * s * 0.42f;
    times.slide = times.onAxis + profile.axisStill * s;
    times.close = times.slide + profile.insert * s * 0.58f;
    times.closed = times.close + profile.close * s;
    times.emitter = times.closed + profile.closed * s;
    times.emitterIn = times.emitter + profile.emitter * s;
    times.hold = times.emitterIn;
    times.settle = times.hold + profile.hold * s;
    times.end = times.settle + profile.settle * s;
    return times;
}

float LightsaberWorkbench::assemblyDuration(AssemblyMode mode) const {
    return assemblyTimes(mode).end;
}

// The transaction's boundary: the work is confirmed once, when the assembly
// ends (or at once, skipped). Beginning checks everything the work will check,
// so that an assembly that begins can end; it takes nothing. Stopped, or the
// bench closed, before its end, nothing has changed.
std::optional<std::string> LightsaberWorkbench::beginConstruction(std::optional<AssemblyMode> asked) {
    if (!isOpen()) {
        return std::string("the bench is not open");
    }
    if (_assembly) {
        return std::string("the lightsaber is being assembled already");
    }
    if (!_layout.hasChanges() && !internalsChanged()) {
        return std::string("there is nothing to change: the lightsaber is built as it is laid out");
    }
    if (auto refusal = _layout.refusal()) {
        _message = "Cannot begin: " + *refusal;
        return refusal;
    }
    if (auto refusal = internalsRefusal()) {
        _message = "Cannot begin: " + *refusal;
        return refusal;
    }
    if (std::abs(std::remainder(_hiltRollShown, 360.0f)) > 0.5f || std::abs(std::remainder(_hiltRoll, 360.0f)) > 0.5f) {
        // V7G: the hilt turns back to its own orientation first; construction begins when it has
        _hiltRoll = 0.0f;
        _beginPending = true;
        _pendingMode = asked;
        _message = "Turning the hilt back before construction";
        return std::nullopt;
    }
    _beginPending = false;
    _hiltRoll = _hiltRollShown = 0.0f;
    const bool modification = _layout.lightsaber() != nullptr;
    const auto mode = asked.value_or(assemblyModeFor(modification));
    if (mode == AssemblyMode::Skip) {
        return confirm();
    }
    Assembly assembly;
    assembly.mode = mode;
    assembly.modification = modification;
    assembly.times = assemblyTimes(mode);
    assembly.lift = assembly.times.abbreviated ? _tuning.assemblyModifyLift : _tuning.assemblyLift;
    _assembly = std::move(assembly);
    _assemblyHeld = false;
    _chestOpen = false;
    _chestFits = -1;
    _selected = 0;
    _hovered = 0;
    _hoveredHilt = false;
    _hoveredDrawerItem = -1;
    setView(kConstruct);
    _message = std::string("Constructing") + (mode == AssemblyMode::Short ? " (short)" : mode == AssemblyMode::Ceremonial ? " (with ceremony)" : "") +
               ": nothing is built until it ends";
    return std::nullopt;
}

std::optional<std::string> LightsaberWorkbench::advanceAssembly(float seconds) {
    if (!_assembly) {
        return std::nullopt;
    }
    _assembly->time += seconds;
    if (_assembly->time >= _assembly->times.end) {
        return endAssembly(true);
    }
    return std::nullopt;
}

std::optional<std::string> LightsaberWorkbench::skipAssembly() {
    if (!_assembly) {
        return std::string("nothing is being assembled");
    }
    return endAssembly(true);
}

void LightsaberWorkbench::stopAssembly() {
    if (_assembly) {
        endAssembly(false);
    }
}

std::optional<std::string> LightsaberWorkbench::endAssembly(bool confirmed) {
    if (_sceneBuilt) {
        auto &graph = _game.services().scene.graphs.get(kScene);
        for (auto &extra : _assembly->extras) {
            graph.removeRoot(*extra);
        }
    }
    _assembly.reset();
    if (!confirmed) {
        setView(_layout.lightsaber() && !preparing() ? kAssembly : kBench);
        _message = "Construction stopped before anything was built: everything is as it was";
        return std::nullopt;
    }
    auto failure = confirm();
    if (failure) {
        setView(kBench);
        _message = "Construction stopped: " + *failure;
    }
    return failure;
}

glm::mat4 LightsaberWorkbench::fixturePlacement(const Model &model, int components, const glm::vec3 &offset) const {
    auto top = model.getNodeByName("part0_blade");
    auto bottom = model.getNodeByName("part" + std::to_string(components - 1) + "_bottom");
    glm::mat4 transform = glm::translate(glm::mat4(1.0f), fixtureStart() + offset) * glm::toMat4(hiltRollTurn());
    if (top && bottom) {
        const glm::vec3 from(bottom->absoluteTransform()[3]);
        const glm::vec3 to(top->absoluteTransform()[3]);
        if (glm::distance(from, to) > 1e-4f) {
            const glm::quat turn = glm::rotation(glm::normalize(to - from), glm::vec3(1.0f, 0.0f, 0.0f));
            transform = transform * glm::toMat4(turn) * glm::translate(glm::mat4(1.0f), -from);
        }
    }
    return transform;
}

LightsaberWorkbench::View LightsaberWorkbench::framed(const glm::vec3 &centre, float width, float margin, float pitch, float yaw) const {
    View view = _tuning.views[kConstruct];
    view.focus += centre;
    view.pitch = pitch;
    // V7E: the construction view's own turn adds to the choreography's (none by default)
    view.yaw = _tuning.views[kConstruct].yaw + yaw;
    const float aspect = _size.x > 0 && _size.y > 0 ? _size.x / static_cast<float>(_size.y) : 16.0f / 9.0f;
    const float halfHeight = std::tan(glm::radians(fieldOfViewOf(kConstruct)) * 0.5f);
    view.distance = std::max(_tuning.assemblyCameraNear, width * 0.5f * margin / (halfHeight * aspect));
    return view;
}

// The construction's first view: the whole hilt, floating over the cradle.
LightsaberWorkbench::View LightsaberWorkbench::constructView() const {
    const float length = hiltLength();
    const float lift = _assembly ? _assembly->lift : _tuning.assemblyLift;
    return framed(fixtureStart() + glm::vec3(length * 0.5f, 0.0f, lift), length, _tuning.assemblyCameraWide, _tuning.views[kConstruct].pitch, 0.0f);
}

// The hilt floats over the cradle, turned a little towards the viewer, its
// emitter end a little raised: about its middle, as it lies on the cradle.
glm::mat4 LightsaberWorkbench::hiltPose(const Assembly &assembly, float time) const {
    const auto &keys = assembly.pose;
    if (keys.empty()) {
        return glm::mat4(1.0f);
    }
    PoseKey now = keys.back();
    if (time <= keys.front().time) {
        now = keys.front();
    } else {
        for (size_t index = 0; index + 1 < keys.size(); ++index) {
            if (time < keys[index + 1].time) {
                const float span = keys[index + 1].time - keys[index].time;
                const float u = span > 0.0f ? gentle((time - keys[index].time) / span) : 1.0f;
                now.lift = glm::mix(keys[index].lift, keys[index + 1].lift, u);
                now.yaw = glm::mix(keys[index].yaw, keys[index + 1].yaw, u);
                now.tilt = glm::mix(keys[index].tilt, keys[index + 1].tilt, u);
                break;
            }
        }
    }
    const glm::quat turned = glm::angleAxis(glm::radians(-now.yaw), glm::vec3(0.0f, 0.0f, 1.0f)) * glm::angleAxis(glm::radians(-now.tilt), glm::vec3(0.0f, 1.0f, 0.0f));
    return glm::translate(glm::mat4(1.0f), assembly.centre + glm::vec3(0.0f, 0.0f, now.lift)) * glm::toMat4(turned) * glm::translate(glm::mat4(1.0f), -assembly.centre);
}

glm::mat4 LightsaberWorkbench::placeOf(const Assembly &assembly, const Mover &mover, float time) const {
    const auto &keys = mover.keys;
    if (keys.empty()) {
        return glm::mat4(1.0f);
    }
    const glm::mat4 pose = hiltPose(assembly, time);
    auto there = [&pose](const Key &key) {
        return key.held ? pose * key.transform : key.transform;
    };
    if (time <= keys.front().time) {
        return there(keys.front());
    }
    for (size_t index = 0; index + 1 < keys.size(); ++index) {
        if (time < keys[index + 1].time) {
            const float span = keys[index + 1].time - keys[index].time;
            return blended(there(keys[index]), there(keys[index + 1]), span > 0.0f ? gentle((time - keys[index].time) / span) : 1.0f);
        }
    }
    return there(keys.back());
}

// The movers are the very nodes on the bench. Each housing goes where the
// design's model has it, by the part's root in that model; each internal to a
// seat in the part that holds it.
//
// TEMPORARY seats, until the parts carry their own markers (see the design
// document): along the hilt's axis from its pommel end, the crystal support
// centred in the chamber, the colour crystal low on it, one other crystal in
// line above and one beside it; the cell below the support; in the emitter,
// from its bottom, the focusing conduit, the lens, the internal emitter. Each
// at its own length. The parts are solid, without bores: what goes inside one
// is drawn inside it.
//
// The choreography, in the hilt's own frame along its axis:
//  1. The shell comes together, floating, from the parts on the mat.
//  2. It opens: what lies before the chamber goes forward, what lies behind it
//     goes back by the mechanism's whole length and room to spare; the chamber
//     stays. A transition made to measure goes with the part it hangs from.
//  3. The mechanism (cell, support, conduit, lens) rises from the cloth as one
//     and is held beside the opening.
//  4. The crystals go onto it: the colour crystal, then the others.
//  5. It goes sideways onto the axis, in the opening, clear of every housing;
//     then back along the axis into the rear housing.
//  6. The rear housing closes on the chamber, taking the mechanism through it;
//     the emitter's housing closes over the conduit and lens.
//  7. The internal emitter lines up ahead of the emitter's mouth and goes in.
//  8. Held, turning a little; set down on the cradle.
void LightsaberWorkbench::planAssembly(Assembly &assembly) {
    assembly.planned = true;
    if (assembly.times.abbreviated) {
        planChange(assembly);
        return;
    }
    auto &services = _game.services();
    auto &models = services.resource.models;
    auto sizes = services.resource.twoDas.get(kLightsaberSizesTable);
    const auto &components = _layout.components();
    const int count = static_cast<int>(components.size());
    auto design = _layout.designPreview();
    auto model = design ? design->model() : nullptr;
    if (!model || count == 0) {
        return;
    }
    const AssemblyTimes &times = assembly.times;
    const float s = times.scale;
    const float length = hiltLength();
    assembly.centre = fixtureStart() + glm::vec3(length * 0.5f, 0.0f, 0.0f);
    const glm::mat4 onCradle = fixturePlacement(*model, count, glm::vec3(0.0f));
    auto partTransform = [&](const Model &composed, const glm::mat4 &placement, int index, const std::string &component) -> std::optional<glm::mat4> {
        const auto drawn = lightsaberPartModel(component, sizes.get());
        auto part = drawn ? models.get(*drawn) : nullptr;
        if (!part || !part->rootNode()) {
            return std::nullopt;
        }
        auto node = composed.getNodeByName("part" + std::to_string(index) + "_" + part->rootNode()->name());
        if (!node) {
            return std::nullopt;
        }
        return placement * node->absoluteTransform() * glm::inverse(part->rootNode()->localTransform());
    };
    // The lightsaber as built, for what stays in it or comes out of it (a change played in full).
    std::shared_ptr<Model> original;
    glm::mat4 originalOnCradle(1.0f);
    std::vector<LightsaberConstruction::Part> originalParts;
    if (const auto &lightsaber = _layout.lightsaber(); lightsaber && lightsaber->lightsaberConstruction()) {
        originalParts = lightsaber->lightsaberConstruction()->parts;
        original = lightsaber->model();
        if (original) {
            originalOnCradle = fixturePlacement(*original, static_cast<int>(originalParts.size()), glm::vec3(0.0f));
        }
    }
    std::vector<bool> originalUsed(originalParts.size(), false);
    auto inOriginal = [&](const std::string &component) -> std::optional<glm::mat4> {
        for (int index = 0; original && index < static_cast<int>(originalParts.size()); ++index) {
            if (!originalUsed[index] && boost::iequals(originalParts[index].component, component)) {
                originalUsed[index] = true;
                return partTransform(*original, originalOnCradle, index, component);
            }
        }
        return std::nullopt;
    };

    // Where each component lies along the closed hilt, and which side of the chamber it is on.
    std::vector<Slot> places;
    std::vector<std::vector<Slot>> joints;
    layOut(places, joints, true);
    const auto &structure = _layout.structure();
    int central = static_cast<int>(std::find(structure.begin(), structure.end(), std::string("chamber")) - structure.begin());
    if (central >= static_cast<int>(places.size())) {
        // A form without a chamber of its own: the place the hilt's middle lies in holds the crystal.
        central = 0;
        for (int place = 0; place < static_cast<int>(places.size()); ++place) {
            if (length * 0.5f >= places[place].start) {
                central = place;
                break;
            }
        }
    }
    enum Side {
        Front,
        Central,
        Rear
    };
    struct Component {
        Side side {Central};
        Slot slot;
        /** The component whose time it keeps: its own, or for a transition the part it hangs from. */
        int with {0};
    };
    std::vector<Component> laid;
    for (int place = 0; place < static_cast<int>(places.size()); ++place) {
        const Side side = place < central ? Front : place == central ? Central : Rear;
        const int part = static_cast<int>(laid.size());
        laid.push_back(Component {side, places[place], part});
        if (place < static_cast<int>(joints.size())) {
            for (const auto &slot : joints[place]) {
                laid.push_back(Component {side, slot, part});
            }
        }
    }
    float centralFront = places[central].start + places[central].length;
    float centralRear = places[central].start;
    bool anyFront = false;
    bool anyRear = false;
    for (const auto &component : laid) {
        if (component.side == Central) {
            centralRear = std::min(centralRear, component.slot.start);
        }
        anyFront = anyFront || component.side == Front;
        anyRear = anyRear || component.side == Rear;
    }

    // The seats (V8: by the internals set; internalSeats).
    const auto emitterPlace = std::find(structure.begin(), structure.end(), std::string("emitter"));
    const float emitterStart = emitterPlace != structure.end() ? places[emitterPlace - structure.begin()].start : std::max(0.0f, length - 0.09f);
    const InternalSeats seats = internalSeats(places[central].start, places[central].length, emitterStart);
    if (seats.stemLength > 0.0f) {
        _stemLength = seats.stemLength;
    }
    const float principal = seats.principal;
    const float support = seats.support;
    const float cell = seats.cell;
    const float focus = seats.conduit;
    const float lens = seats.lens;
    const float inner = seats.emitter;
    if (inner + seats.emitterLength > length) {
        warn("Assembly: the internal emitter reaches past the emitter's end by " + std::to_string(static_cast<int>((inner + seats.emitterLength - length) * 1000.0f)) + " mm",
             LogChannel::Global);
    }
    if (cell < 0.0f) {
        warn("Assembly: the energy cell reaches past the pommel end by " + std::to_string(static_cast<int>(-cell * 1000.0f)) + " mm", LogChannel::Global);
    }
    auto seat = [&](float along, float aside = 0.0f) {
        return placed(fixtureStart() + glm::vec3(along, aside, 0.0f), alongFixture());
    };
    auto shown = [this](int role) {
        return role < static_cast<int>(_roleNodes.size()) && _roleNodes[role].node && _roleNodes[role].shown;
    };
    // The mechanism: what goes in as one, its ends along the axis.
    struct Member {
        int role;
        float along;
        float size;
    };
    std::vector<Member> mechanism;
    for (const auto &member : {Member {kRoleCell, cell, seats.cellLength}, Member {kRoleSupport, support, seats.supportLength}, Member {kRoleConduit, focus, seats.conduitLength},
                               Member {kRoleLens, lens, kLensLength}}) {
        if (shown(member.role)) {
            mechanism.push_back(member);
        }
    }
    float tip = principal + kCrystalLength;
    float tail = principal;
    for (const auto &member : mechanism) {
        tip = std::max(tip, member.along + member.size);
        tail = std::min(tail, member.along);
    }
    const float clear = _tuning.assemblyClear;
    // Beside the opening, its front end clear of the chamber's rear; the opening is as long as it and room either end.
    const float holdAlong = centralRear - clear - tip;
    const float rearGap = anyRear ? (tip - tail) + 2.0f * clear : 0.0f;
    const float frontGap = anyFront ? std::max(_tuning.assemblyFrontGap, tip - centralFront + clear) : 0.0f;
    const glm::mat4 hold = moved(holdAlong, -_tuning.assemblySide, -_tuning.assemblyDrop);
    const glm::mat4 onAxis = moved(holdAlong);
    const glm::mat4 inRear = moved(-rearGap);

    // The steps' times. The rear housing closes first, then the emitter's; each comes near fast and closes the rest slowly.
    const float gather = times.present;
    const float closing = times.closed - times.close;
    const float rearNear = times.close + closing * 0.4f;
    const float rearClosed = times.close + closing * 0.58f;
    const float frontCloses = times.close + closing * 0.42f;
    const float frontNear = times.close + closing * 0.82f;
    const float near = _tuning.assemblyNear;

    // The housings: the chain's links, in the order the layout has them (2026-11-28: the fittings
    // among the components put every link after them out of step, and the last ones went unshown).
    std::vector<bool> used(_pieces.size(), false);
    const auto chain = chainComponents();
    for (int link = 0; link < static_cast<int>(chain.size()) && link < static_cast<int>(laid.size()); ++link) {
        const int index = chain[link].second;
        std::string component = chain[link].first;
        if (!component.empty() && component.front() == '~') {
            component = component.substr(1);
        }
        int found = -1;
        for (int candidate = 0; candidate < static_cast<int>(_pieces.size()) && found < 0; ++candidate) {
            const auto &piece = _pieces[candidate];
            if (!used[candidate] && piece.category != kCrystal && (piece.where == Piece::Where::Place || piece.where == Piece::Where::Joint) &&
                boost::iequals(piece.component, component)) {
                found = candidate;
            }
        }
        const auto to = partTransform(*model, onCradle, index, component);
        if (found < 0 || !to || !_pieces[found].node) {
            warn("Assembly: component " + component + " has no piece or no place in the design; it is not shown moving", LogChannel::Global);
            continue;
        }
        used[found] = true;
        const auto &piece = _pieces[found];
        const auto &where = laid[link];
        Mover mover;
        mover.node = piece.node;
        // V4G: the shell is fitted together on the fixture already: after a still it rises from
        // there as it is, each part coming true to its place in the design as it does.
        const glm::mat4 rest = placed(piece.position, piece.orientation);
        mover.keys.push_back(Key {0.0f, rest, true});
        mover.keys.push_back(Key {times.lift, rest, true});
        mover.keys.push_back(Key {gather, *to, true});
        if (where.side == Front) {
            mover.keys.push_back(Key {times.open, *to, true});
            mover.keys.push_back(Key {times.opened, moved(frontGap) * *to, true});
            mover.keys.push_back(Key {frontCloses, moved(frontGap) * *to, true});
            mover.keys.push_back(Key {frontNear, moved(near) * *to, true});
            mover.keys.push_back(Key {times.closed, *to, true});
        } else if (where.side == Rear) {
            mover.keys.push_back(Key {times.open, *to, true});
            mover.keys.push_back(Key {times.opened, moved(-rearGap) * *to, true});
            mover.keys.push_back(Key {times.close, moved(-rearGap) * *to, true});
            mover.keys.push_back(Key {rearNear, moved(-near) * *to, true});
            mover.keys.push_back(Key {rearClosed, *to, true});
        }
        assembly.movers.push_back(std::move(mover));
    }

    // What comes out of a lightsaber changed in full: its crystal, when another goes in, put aside by the cloth.
    // (A part set aside lies on the mat already, and stays there.)
    const bool crystalChanged = std::any_of(_pieces.begin(), _pieces.end(), [](const Piece &piece) {
        return piece.category == kCrystal && !piece.fromLightsaber && piece.where == Piece::Where::Mount;
    });
    for (const auto &piece : _pieces) {
        if (!piece.node || !piece.fromLightsaber || piece.category != kCrystal || !crystalChanged) {
            continue;
        }
        Mover mover;
        mover.node = piece.node;
        mover.keys.push_back(Key {times.open, seat(principal), true});
        mover.keys.push_back(Key {times.opened, moved(-rearGap * 0.5f) * seat(principal), true});
        mover.keys.push_back(Key {times.aligned, placed(_tuning.crystalBowl, glm::quat(1.0f, 0.0f, 0.0f, 0.0f)), false});
        mover.vanishFrom = times.opened + (times.aligned - times.opened) * 0.6f;
        mover.vanishTo = times.aligned;
        assembly.movers.push_back(std::move(mover));
    }

    // The mechanism: gathered over the cloth as it will be, then held beside the opening, turned a
    // little from the axis; still. It turns true as it goes onto the axis; still; it slides back
    // into the rear housing; and goes forward with it as that closes.
    const glm::vec3 overCloth = (_tuning.separateInternals ? glm::vec3(_tuning.mechanicsAt.x, _tuning.mechanicsAt.y, 0.0f) : _tuning.crystalPad) + glm::vec3(0.0f, 0.0f, 0.1f);
    const glm::vec3 pivot = fixtureStart() + glm::vec3((tip + tail) * 0.5f, 0.0f, 0.0f);
    const glm::mat4 held = hold * glm::translate(glm::mat4(1.0f), pivot) * glm::toMat4(glm::angleAxis(glm::radians(_tuning.assemblyHeldTurn), glm::vec3(0.0f, 0.0f, 1.0f))) *
                           glm::translate(glm::mat4(1.0f), -pivot);
    auto follow = [&](Mover &mover, const glm::mat4 &seated) {
        mover.keys.push_back(Key {times.insert, held * seated, true});
        mover.keys.push_back(Key {times.onAxis, onAxis * seated, true});
        mover.keys.push_back(Key {times.slide, onAxis * seated, true});
        mover.keys.push_back(Key {times.close, inRear * seated, true});
        mover.keys.push_back(Key {rearNear, moved(anyRear ? -near : 0.0f) * seated, true});
        mover.keys.push_back(Key {rearClosed, seated, true});
    };
    for (const auto &member : mechanism) {
        const auto &node = _roleNodes[member.role].node;
        const glm::mat4 rest = node->localTransform();
        const glm::mat4 seated = seat(member.along);
        Mover mover;
        mover.node = node;
        mover.keys.push_back(Key {0.0f, rest, false});
        mover.keys.push_back(Key {times.mechanism, rest, false});
        mover.keys.push_back(Key {times.mechanism + (times.aligned - times.mechanism) * 0.45f,
                                  placed(overCloth + glm::vec3(member.along - (tip + tail) * 0.5f, 0.0f, 0.0f), alongFixture()), false});
        mover.keys.push_back(Key {times.aligned, held * seated, true});
        follow(mover, seated);
        assembly.movers.push_back(std::move(mover));
    }
    // The crystals, each in its turn: up from the cloth; over its seat, turned about its own axis;
    // down, turning true; the last of the way slowly; in, and still.
    int turn = 0;
    auto spun = [](float degrees) {
        return glm::toMat4(glm::angleAxis(glm::radians(degrees), glm::vec3(0.0f, 0.0f, 1.0f)));
    };
    auto crystal = [&](const std::shared_ptr<ModelSceneNode> &node, const glm::mat4 &rest, const glm::mat4 &seated) {
        const float begins = times.crystals + (turn == 0 ? 0.0f : times.crystalLasts + times.crystalStill + (turn - 1) * (times.auxLasts + times.crystalStill * 0.5f));
        const float lasts = turn == 0 ? times.crystalLasts : times.auxLasts;
        ++turn;
        const float over = _tuning.assemblyCrystalOver;
        Mover mover;
        mover.node = node;
        mover.keys.push_back(Key {0.0f, rest, false});
        mover.keys.push_back(Key {begins, rest, false});
        mover.keys.push_back(Key {begins + lasts * 0.24f, raised(rest, 0.08f), false});
        mover.keys.push_back(Key {begins + lasts * 0.62f, held * moved(0.0f, 0.0f, over) * seated * spun(_tuning.assemblyCrystalTurn), true});
        mover.keys.push_back(Key {begins + lasts * 0.82f, held * moved(0.0f, 0.0f, over * 0.2f) * seated * spun(_tuning.assemblyCrystalTurn * 0.12f), true});
        mover.keys.push_back(Key {begins + lasts, held * seated, true});
        follow(mover, seated);
        assembly.movers.push_back(std::move(mover));
    };
    for (const auto &piece : _pieces) {
        if (piece.node && piece.category == kCrystal && !piece.fromLightsaber && piece.where == Piece::Where::Mount) {
            crystal(piece.node, placed(piece.position, piece.orientation), seat(principal));
        }
    }
    turn = std::max(turn, 1);
    if (shown(kRoleCrystalOne)) {
        crystal(_roleNodes[kRoleCrystalOne].node, _roleNodes[kRoleCrystalOne].node->localTransform(), seat(seats.auxOne));
    }
    if (shown(kRoleCrystalTwo)) {
        crystal(_roleNodes[kRoleCrystalTwo].node, _roleNodes[kRoleCrystalTwo].node->localTransform(), seat(seats.auxTwo));
    }
    // The internal emitter, last: ahead of the emitter's mouth, on the axis; still; and in.
    const float ahead = (length - inner) + std::max(_tuning.assemblyMouth, frontGap + 0.02f);
    if (shown(kRoleEmitter)) {
        const auto &node = _roleNodes[kRoleEmitter].node;
        const glm::mat4 rest = node->localTransform();
        Mover mover;
        mover.node = node;
        mover.keys.push_back(Key {0.0f, rest, false});
        mover.keys.push_back(Key {times.close, rest, false});
        mover.keys.push_back(Key {times.close + closing * 0.3f, raised(rest, 0.1f), false});
        mover.keys.push_back(Key {times.emitter, moved(ahead) * seat(inner), true});
        mover.keys.push_back(Key {times.emitter + (times.emitterIn - times.emitter) * 0.18f, moved(ahead) * seat(inner), true});
        mover.keys.push_back(Key {times.emitter + (times.emitterIn - times.emitter) * 0.8f, moved(near) * seat(inner), true});
        mover.keys.push_back(Key {times.emitterIn, seat(inner), true});
        assembly.movers.push_back(std::move(mover));
    }

    // The hilt's pose: still on the fixture; it rises, turning towards the viewer; it turns
    // slowly back as it is built; held, it turns a little on; it is set down.
    const float yaw = _tuning.assemblyYaw;
    const float tilt = _tuning.assemblyTilt;
    assembly.pose.push_back(PoseKey {0.0f, 0.0f, 0.0f, 0.0f});
    assembly.pose.push_back(PoseKey {times.lift, 0.0f, 0.0f, 0.0f});
    assembly.pose.push_back(PoseKey {gather, assembly.lift, yaw, tilt});
    assembly.pose.push_back(PoseKey {times.hold, assembly.lift, yaw * 0.35f, tilt * 0.7f});
    assembly.pose.push_back(PoseKey {times.settle, assembly.lift, -yaw * 0.2f, tilt * 0.4f});
    assembly.pose.push_back(PoseKey {times.end, 0.0f, 0.0f, 0.0f});

    // The camera: in from the bench as the shell rises; on the opened hilt; on the mechanism as
    // its crystals go in; on the opening as it goes in; back as the housings close; on the
    // emitter's mouth; back. Each move takes half the time until the next, within limits: no cuts.
    const float pitch = _tuning.views[kConstruct].pitch;
    auto at = [&](float time, float along, float aside, float below) {
        return glm::vec3(hiltPose(assembly, time) * glm::vec4(fixtureStart() + glm::vec3(along, aside, below), 1.0f));
    };
    auto look = [&](float time, const View &view) {
        assembly.camera.push_back(CameraKey {time, view, 0.0f});
    };
    look(0.0f, framed(at(gather, length * 0.5f, 0.0f, 0.0f), length, _tuning.assemblyCameraWide, pitch, 0.0f));
    look(times.open, framed(at(times.opened, length * 0.5f + (frontGap - rearGap) * 0.5f, 0.0f, 0.0f), length + frontGap + rearGap, _tuning.assemblyCameraMargin, pitch, 0.0f));
    look(times.mechanism + (times.aligned - times.mechanism) * 0.4f,
         framed(at(times.aligned, holdAlong + (tip + tail) * 0.5f, -_tuning.assemblySide * 0.6f, -_tuning.assemblyDrop), (tip - tail) + 0.1f, 1.8f, _tuning.assemblyCameraPitch, 8.0f));
    look(times.insert, framed(at(times.insert, (centralRear - rearGap + tip) * 0.5f, -_tuning.assemblySide * 0.3f, 0.0f), rearGap + (tip - centralRear) + 0.12f, _tuning.assemblyCameraMargin,
                              (pitch + _tuning.assemblyCameraPitch) * 0.5f, 4.0f));
    look(times.close, framed(at(times.close, length * 0.5f + (frontGap - rearGap) * 0.25f, 0.0f, 0.0f), length + (frontGap + rearGap) * 0.6f, _tuning.assemblyCameraMargin + 0.15f, pitch, 0.0f));
    if (shown(kRoleEmitter)) {
        // V8E (2026-12-02, the user: "the emitter throat will be angled away in the cutscene, and you'll just see
        // the emitter entering that side, then once in the emitter disappears"): looked at from behind the mouth,
        // the housing between the camera and its throat
        look(frontNear, framed(at(times.emitter, length + ahead * 0.25f, 0.0f, 0.0f), 0.26f, 1.4f, pitch + _tuning.assemblyEmitterPitch, _tuning.assemblyEmitterYaw));
    }
    look(times.hold, framed(at(times.hold, length * 0.5f, 0.0f, 0.0f), length, _tuning.assemblyCameraWide, pitch, 0.0f));
    for (size_t key = 0; key < assembly.camera.size(); ++key) {
        const float until = key + 1 < assembly.camera.size() ? assembly.camera[key + 1].time : times.settle;
        assembly.camera[key].turn = std::clamp((until - assembly.camera[key].time) * 0.6f, 0.35f, _tuning.assemblyCameraTurn * 1.6f);
    }
    assembly.camera.front().turn = std::max(0.35f, gather * 0.9f);
}

// The short change to a built lightsaber. It rises a little from the cradle;
// it opens only where it is changed: between two housings one of which is
// replaced, and behind the chamber when a crystal or an upgrade is; what
// comes out goes, to its bin or the bowl, and what goes in comes, from the
// mat or the cloth, into the opening and along the axis to its place; it
// closes and is set down. The chamber stays where it is while it is kept.
void LightsaberWorkbench::planChange(Assembly &assembly) {
    auto &services = _game.services();
    auto &graph = services.scene.graphs.get(kScene);
    auto &models = services.resource.models;
    auto sizes = services.resource.twoDas.get(kLightsaberSizesTable);
    const auto &components = _layout.components();
    const int count = static_cast<int>(components.size());
    auto design = _layout.designPreview();
    auto model = design ? design->model() : nullptr;
    const auto &lightsaber = _layout.lightsaber();
    if (!model || count == 0 || !lightsaber || !lightsaber->lightsaberConstruction()) {
        return;
    }
    const AssemblyTimes &times = assembly.times;
    const float length = hiltLength();
    assembly.centre = fixtureStart() + glm::vec3(length * 0.5f, 0.0f, 0.0f);
    const glm::mat4 onCradle = fixturePlacement(*model, count, glm::vec3(0.0f));
    auto partTransform = [&](const Model &composed, const glm::mat4 &placement, int index, const std::string &component) -> std::optional<glm::mat4> {
        const auto drawn = lightsaberPartModel(component, sizes.get());
        auto part = drawn ? models.get(*drawn) : nullptr;
        if (!part || !part->rootNode()) {
            return std::nullopt;
        }
        auto node = composed.getNodeByName("part" + std::to_string(index) + "_" + part->rootNode()->name());
        if (!node) {
            return std::nullopt;
        }
        return placement * node->absoluteTransform() * glm::inverse(part->rootNode()->localTransform());
    };
    const auto originalParts = lightsaber->lightsaberConstruction()->parts;
    auto original = lightsaber->model();
    const glm::mat4 originalOnCradle = original ? fixturePlacement(*original, static_cast<int>(originalParts.size()), glm::vec3(0.0f)) : glm::mat4(1.0f);
    std::vector<bool> originalUsed(originalParts.size(), false);
    auto inOriginal = [&](const std::string &component) -> std::optional<glm::mat4> {
        for (int index = 0; original && index < static_cast<int>(originalParts.size()); ++index) {
            if (!originalUsed[index] && boost::iequals(originalParts[index].component, component)) {
                originalUsed[index] = true;
                return partTransform(*original, originalOnCradle, index, component);
            }
        }
        return std::nullopt;
    };

    // The design's components, each with its piece, its place along the closed hilt and whether it is kept.
    std::vector<Slot> places;
    std::vector<std::vector<Slot>> joints;
    layOut(places, joints, true);
    const auto &structure = _layout.structure();
    struct Component {
        int piece {-1};
        std::string name;
        glm::mat4 to {1.0f};
        Slot slot;
        /** Its structural place; -1 for a transition. */
        int place {-1};
        bool kept {false};
        /** Where it is in the lightsaber as built, on the cradle; none when it is not in it. */
        std::optional<glm::mat4> was;
        /** The component it goes with: a transition made to measure with its loose part; -1 for none. */
        int with {-1};
        float offset {0.0f};
    };
    std::vector<Component> laid;
    std::vector<int> ofPlace(places.size(), -1);
    for (int place = 0; place < static_cast<int>(places.size()); ++place) {
        Component part;
        part.slot = places[place];
        part.place = place;
        ofPlace[place] = static_cast<int>(laid.size());
        laid.push_back(part);
        if (place < static_cast<int>(joints.size())) {
            for (const auto &slot : joints[place]) {
                Component adapter;
                adapter.slot = slot;
                laid.push_back(adapter);
            }
        }
    }
    // The chain's links, as the layout has them; the fittings follow the parts they are on.
    const auto chain = chainComponents();
    if (laid.size() != chain.size()) {
        warn("Assembly: the design's components and its layout differ; the change is not shown", LogChannel::Global);
        return;
    }
    std::vector<bool> used(_pieces.size(), false);
    for (int index = 0; index < static_cast<int>(laid.size()); ++index) {
        auto &component = laid[index];
        component.name = chain[index].first;
        if (!component.name.empty() && component.name.front() == '~') {
            component.name = component.name.substr(1);
        }
        for (int candidate = 0; candidate < static_cast<int>(_pieces.size()) && component.piece < 0; ++candidate) {
            const auto &piece = _pieces[candidate];
            if (!used[candidate] && piece.category != kCrystal && (piece.where == Piece::Where::Place || piece.where == Piece::Where::Joint) &&
                boost::iequals(piece.component, component.name)) {
                used[candidate] = true;
                component.piece = candidate;
                // Kept: the lightsaber's own; and a transition made to measure that it has as built and that goes with no new part.
                component.kept = piece.fromLightsaber;
                if (piece.fromLightsaber || (piece.made && !carrierOf(piece))) {
                    component.was = inOriginal(piece.component);
                    component.kept = component.kept || component.was.has_value();
                }
            }
        }
        component.to = partTransform(*model, onCradle, chain[index].second, component.name).value_or(glm::mat4(1.0f));
    }
    const int links = static_cast<int>(laid.size());
    for (int index = 0; index < links; ++index) {
        auto &component = laid[index];
        if (component.piece < 0 || component.place >= 0) {
            continue;
        }
        if (const auto *carrier = carrierOf(_pieces[component.piece])) {
            for (int other = 0; other < links; ++other) {
                if (laid[other].piece >= 0 && &_pieces[laid[other].piece] == carrier) {
                    component.with = other;
                }
            }
        }
    }
    // What stays where it is: the chamber while it is kept; else the kept component nearest it.
    int chamber = static_cast<int>(std::find(structure.begin(), structure.end(), std::string("chamber")) - structure.begin());
    if (chamber >= static_cast<int>(places.size())) {
        chamber = 0;
        for (int place = 0; place < static_cast<int>(places.size()); ++place) {
            if (length * 0.5f >= places[place].start) {
                chamber = place;
                break;
            }
        }
    }
    const int chamberAt = ofPlace[chamber];
    int anchor = -1;
    for (int index = 0; index < links; ++index) {
        if (laid[index].kept && (anchor < 0 || std::abs(index - chamberAt) < std::abs(anchor - chamberAt))) {
            anchor = index;
        }
    }
    if (anchor < 0) {
        return;
    }
    // The chamber's rear: the last component that goes with it, a transition hanging from it.
    int chamberRear = chamberAt;
    while (chamberRear + 1 < links && laid[chamberRear + 1].place < 0) {
        ++chamberRear;
    }
    const bool crystalChanged = std::any_of(_pieces.begin(), _pieces.end(), [](const Piece &piece) {
        return piece.category == kCrystal && !piece.fromLightsaber && piece.where == Piece::Where::Mount;
    });
    const bool internalsIn = crystalChanged || std::any_of(_roleNodes.begin(), _roleNodes.end(), [](const RoleNode &role) { return role.node && role.shown; });
    const float crystalGap = kCrystalLength + 0.04f;
    // Between each two components next to one another: how far they part.
    std::vector<float> gaps(std::max(0, count - 1), 0.0f);
    for (int index = 0; index + 1 < count; ++index) {
        const bool together = laid[index].with == index + 1 || laid[index + 1].with == index;
        if (!together && (!laid[index].kept || !laid[index + 1].kept)) {
            gaps[index] = _tuning.modifyGap;
        }
    }
    if (internalsIn && chamberRear + 1 < count) {
        gaps[chamberRear] = std::max(gaps[chamberRear], crystalGap);
    }
    float widest = 0.0f;
    for (int index = 0; index < count; ++index) {
        float offset = 0.0f;
        for (int between = std::min(index, anchor); between < std::max(index, anchor); ++between) {
            offset += gaps[between];
        }
        laid[index].offset = index < anchor ? offset : -offset;
        widest = std::max(widest, offset);
    }

    const float exchange = times.close - times.exchange;
    const float goes = times.exchange + exchange * 0.45f;
    const float comes = times.exchange + exchange * 0.35f;
    const auto categories = drawerCategories();
    // V4G: the housings are on the fixture as proposed, the new ones among them: the hilt rises,
    // parts where it was changed, and closes true. What was replaced lies on the mat already.
    for (int index = 0; index < count; ++index) {
        const auto &component = laid[index];
        if (component.piece < 0 || !_pieces[component.piece].node) {
            continue;
        }
        const auto &piece = _pieces[component.piece];
        const glm::mat4 opened = moved(component.offset) * component.to;
        Mover mover;
        mover.node = piece.node;
        mover.keys.push_back(Key {0.0f, placed(piece.position, piece.orientation), true});
        mover.keys.push_back(Key {times.open, component.to, true});
        mover.keys.push_back(Key {times.exchange, opened, true});
        mover.keys.push_back(Key {times.close, opened, true});
        mover.keys.push_back(Key {times.settle, component.to, true});
        assembly.movers.push_back(std::move(mover));
    }

    // The seats (V8: by the internals set, as in the full assembly), and the way in: behind the chamber, along the axis.
    const auto emitterAt = std::find(structure.begin(), structure.end(), std::string("emitter"));
    const InternalSeats seats = internalSeats(places[chamber].start, places[chamber].length,
                                              emitterAt != structure.end() ? places[emitterAt - structure.begin()].start : std::max(0.0f, length - 0.09f));
    if (seats.stemLength > 0.0f) {
        _stemLength = seats.stemLength;
    }
    const float principal = seats.principal;
    const float chamberStart = laid[chamberRear].slot.start;
    const float chamberOffset = laid[chamberAt].offset;
    auto seat = [&](float along, float aside = 0.0f) {
        return placed(fixtureStart() + glm::vec3(along, aside, 0.0f), alongFixture());
    };
    auto goesIn = [&](const std::shared_ptr<ModelSceneNode> &node, const glm::mat4 &rest, float along, float size, float aside) {
        const glm::mat4 seated = seat(along, aside);
        // In the opening behind the chamber, on the axis.
        const glm::mat4 entry = moved(chamberOffset - (along - chamberStart) - size - 0.01f) * seated;
        Mover mover;
        mover.node = node;
        mover.keys.push_back(Key {0.0f, rest, false});
        mover.keys.push_back(Key {comes, rest, false});
        mover.keys.push_back(Key {comes + exchange * 0.15f, raised(rest, 0.08f), false});
        mover.keys.push_back(Key {comes + exchange * 0.45f, entry, true});
        mover.keys.push_back(Key {times.close, moved(chamberOffset) * seated, true});
        mover.keys.push_back(Key {times.settle, seated, true});
        assembly.movers.push_back(std::move(mover));
    };
    for (const auto &piece : _pieces) {
        if (!piece.node || piece.category != kCrystal) {
            continue;
        }
        if (!piece.fromLightsaber && piece.where == Piece::Where::Mount) {
            goesIn(piece.node, placed(piece.position, piece.orientation), principal, kCrystalLength, 0.0f);
        } else if (piece.fromLightsaber && crystalChanged) {
            // The crystal as built comes out the way the new one goes in, and away to the bowl.
            const glm::mat4 seated = seat(principal);
            const glm::mat4 entry = moved(chamberOffset - (principal - chamberStart) - kCrystalLength - 0.01f) * seated;
            Mover mover;
            mover.node = piece.node;
            mover.keys.push_back(Key {0.0f, seated, true});
            mover.keys.push_back(Key {times.exchange, moved(chamberOffset) * seated, true});
            mover.keys.push_back(Key {times.exchange + exchange * 0.2f, entry, true});
            mover.keys.push_back(Key {times.exchange + exchange * 0.35f, moved(0.0f, -0.09f, 0.03f) * entry, true});
            mover.keys.push_back(Key {goes + exchange * 0.25f, placed(_tuning.crystalBowl, glm::quat(1.0f, 0.0f, 0.0f, 0.0f)), false});
            mover.vanishFrom = goes;
            mover.vanishTo = goes + exchange * 0.25f;
            assembly.movers.push_back(std::move(mover));
        }
    }
    struct Seat {
        int role;
        float along;
        float size;
        float aside;
    };
    for (const auto &upgrade : {Seat {kRoleCell, seats.cell, seats.cellLength, 0.0f}, Seat {kRoleLens, seats.lens, kLensLength, 0.0f},
                                Seat {kRoleEmitter, seats.emitter, seats.emitterLength, 0.0f}, Seat {kRoleCrystalOne, seats.auxOne, kAuxCrystalLength, 0.0f},
                                Seat {kRoleCrystalTwo, seats.auxTwo, kAuxCrystalLength, 0.0f}}) {
        if (upgrade.role < static_cast<int>(_roleNodes.size()) && _roleNodes[upgrade.role].node && _roleNodes[upgrade.role].shown) {
            const auto &node = _roleNodes[upgrade.role].node;
            goesIn(node, node->localTransform(), upgrade.along, upgrade.size, upgrade.aside);
        }
    }

    // It rises a little, turned a little; it is set down.
    const float yaw = _tuning.assemblyYaw * 0.6f;
    const float tilt = _tuning.assemblyTilt * 0.6f;
    assembly.pose.push_back(PoseKey {0.0f, 0.0f, 0.0f, 0.0f});
    assembly.pose.push_back(PoseKey {times.open, assembly.lift, yaw, tilt});
    assembly.pose.push_back(PoseKey {times.settle, assembly.lift, yaw * 0.5f, tilt});
    assembly.pose.push_back(PoseKey {times.end, 0.0f, 0.0f, 0.0f});
    // One view, from above enough that the table is behind it: the hilt with its openings; or,
    // when only what is inside it changes, the opening behind the chamber.
    bool housings = false;
    for (int index = 0; index < count; ++index) {
        housings = housings || (!laid[index].kept && laid[index].place >= 0);
    }
    const glm::vec3 lifted(0.0f, 0.0f, assembly.lift);
    const View view = housings ? framed(assembly.centre + lifted, length + 2.0f * widest, _tuning.assemblyCameraMargin, _tuning.modifyCameraPitch, 0.0f)
                               : framed(fixtureStart() + lifted + glm::vec3(chamberStart - crystalGap * 0.5f, -0.02f, 0.0f), 0.2f, 1.6f, _tuning.modifyCameraPitch, 6.0f);
    assembly.camera.push_back(CameraKey {0.0f, view, std::min(_tuning.assemblyCameraTurn, times.exchange)});
}

void LightsaberWorkbench::showAssembly() {
    auto &assembly = *_assembly;
    if (!assembly.planned && _sceneBuilt) {
        planAssembly(assembly);
    }
    // The movers show over the bench, and what was brought out to compare stays on the mat; the
    // design's model and the lightsaber as built stand aside.
    for (auto &piece : _pieces) {
        if (piece.node && !isCandidate(piece)) {
            piece.node->setEnabled(false);
        }
    }
    for (auto &role : _roleNodes) {
        if (role.node) {
            role.node->setEnabled(false);
        }
    }
    for (auto &node : _internals) {
        if (node) {
            node->setEnabled(false);
        }
    }
    if (_previewNode) {
        _previewNode->setEnabled(false);
    }
    if (_originalNode) {
        _originalNode->setEnabled(false);
    }
    for (auto &ring : _rings) {
        ring->setEnabled(false);
    }
    const float t = assembly.time;
    // The camera goes to its place for this time.
    int place = -1;
    for (int index = 0; index < static_cast<int>(assembly.camera.size()); ++index) {
        if (t >= assembly.camera[index].time) {
            place = index;
        }
    }
    if (t >= assembly.times.settle && !assembly.settling) {
        // It goes down with the hilt to the cradle, as it settles.
        assembly.settling = true;
        setView(kAssembly);
        _viewDuration = std::max(0.05f, assembly.times.end - assembly.times.settle);
    } else if (!assembly.settling && place != assembly.cameraAt && place >= 0) {
        assembly.cameraAt = place;
        _viewFrom = _view;
        _viewTo = assembly.camera[place].view;
        _viewDuration = std::max(0.05f, assembly.camera[place].turn);
        _viewTravelled = 0.0f;
    }
    if (_assemblySnap) {
        // Development: sought to a time, the camera is there at once.
        _assemblySnap = false;
        _view = _viewTo;
        _viewTravelled = 1.0f;
    }
    for (auto &mover : assembly.movers) {
        if (!mover.node) {
            continue;
        }
        float alpha = 1.0f;
        if (mover.vanishFrom >= 0.0f) {
            const float span = mover.vanishTo - mover.vanishFrom;
            alpha = 1.0f - (span > 0.0f ? std::clamp((t - mover.vanishFrom) / span, 0.0f, 1.0f) : (t >= mover.vanishFrom ? 1.0f : 0.0f));
        }
        const bool begun = mover.keys.empty() || t >= mover.keys.front().time;
        mover.node->setEnabled(alpha > 0.0f && begun);
        mover.node->setHiliteColor(std::nullopt);
        mover.node->setFadeAlpha(alpha);
        mover.node->setLocalTransform(placeOf(assembly, mover, t));
    }
}

bool LightsaberWorkbench::preparing() const {
    const auto now = stage();
    return now == Stage::New || now == Stage::Pending;
}

// V4G: a part chosen is on the fixture, in the provisional hilt; only the crystal chosen lies loose, on the internals' cloth.
bool LightsaberWorkbench::liesLoose(const Piece &piece) const {
    return _tuning.loosePreparation && !piece.fromLightsaber && !piece.made && piece.category == kCrystal;
}

const LightsaberWorkbench::Piece *LightsaberWorkbench::carrierOf(const Piece &piece) const {
    // V4G: a transition made to measure is at its joint on the fixture, with the parts it joins; nothing carries it.
    if (_tuning.loosePreparation || !piece.made || piece.fromLightsaber || piece.where != Piece::Where::Joint) {
        return nullptr;
    }
    const Piece *below = nullptr;
    for (const auto &other : _pieces) {
        if (other.where != Piece::Where::Place || other.fromLightsaber) {
            continue;
        }
        if (other.index == piece.index) {
            return &other;
        }
        if (other.index == piece.index + 1) {
            below = &other;
        }
    }
    if (below) {
        // The part above it is the lightsaber's own: a transition the lightsaber as built has
        // already stays on that part, in it; only one newly made comes with the new part below.
        if (const auto &lightsaber = _layout.lightsaber(); lightsaber && lightsaber->lightsaberConstruction()) {
            for (const auto &part : lightsaber->lightsaberConstruction()->parts) {
                if (boost::iequals(part.component, piece.component)) {
                    return nullptr;
                }
            }
        }
    }
    return below;
}

bool LightsaberWorkbench::carriedLoose(const Piece &piece) const {
    return carrierOf(piece) != nullptr;
}

// 2026-11-29: the chest's one drawer, sliding out towards the player.
glm::mat4 LightsaberWorkbench::drawerTransform() const {
    // C1-C3: rising, tilted and turned as it comes out
    const float out = eased(_chestOut);
    return glm::translate(glm::mat4(1.0f), _tuning.chestPosition + glm::vec3(0.0f, -_tuning.chestDrawerOut * out, _tuning.chestDrawerFloor + _tuning.trayRise * out)) *
           glm::toMat4(glm::angleAxis(glm::radians(_tuning.trayYaw), glm::vec3(0.0f, 0.0f, 1.0f)) *
                       glm::angleAxis(glm::radians(_tuning.trayTilt * out), glm::vec3(1.0f, 0.0f, 0.0f)));
}

glm::mat4 LightsaberWorkbench::openTrayTransform() const {
    return glm::translate(glm::mat4(1.0f), _tuning.chestPosition + glm::vec3(0.0f, -_tuning.chestDrawerOut, _tuning.chestDrawerFloor + _tuning.trayRise)) *
           glm::toMat4(glm::angleAxis(glm::radians(_tuning.trayYaw), glm::vec3(0.0f, 0.0f, 1.0f)) *
                       glm::angleAxis(glm::radians(_tuning.trayTilt), glm::vec3(1.0f, 0.0f, 0.0f)));
}

int LightsaberWorkbench::trayWindow() const {
    const DrawerGrid grid = drawerGrid();
    if (_tuning.drawerScroll) {
        return std::max(1, grid.columns > 1 ? grid.columns : grid.rows);
    }
    return grid.perPage();
}

// C1-C3: the build view turns about the hilt's middle; its distance and a lens shift are found so
// that the hilt (at least buildFitLength long, so that a partial hilt is not framed larger) and the
// tray's shown compartments fill the screen above the case panel, whatever the screen's shape.
LightsaberWorkbench::View LightsaberWorkbench::fittedBuildView(glm::vec2 &shift) const {
    View view = _tuning.views[kDrawer];
    shift = glm::vec2(0.0f);
    if (_size.x <= 0 || _size.y <= 0) {
        return view;
    }
    const float length = std::max(_tuning.buildFitLength, hiltLength());
    const glm::vec3 middle(_tuning.fixtureOrigin.x, _tuning.fixtureOrigin.y, _tuning.fixtureOrigin.z);
    std::vector<glm::vec3> points;
    for (const float x : {-0.5f, 0.5f}) {
        for (const float y : {-0.025f, 0.025f}) {
            // above the axis: room for a tall emitter's shroud and a fitting on top
            for (const float z : {-0.03f, 0.06f}) {
                points.push_back(middle + glm::vec3(x * length, y, z));
            }
        }
    }
    const DrawerGrid grid = drawerGrid();
    const int window = trayWindow();
    const bool vertical = _tuning.drawerScroll && grid.columns == 1;
    const float halfX = 0.5f * grid.spacingX * static_cast<float>(_tuning.drawerScroll ? (vertical ? 1 : window) : grid.columns);
    const float halfY = 0.5f * grid.spacingY * static_cast<float>(_tuning.drawerScroll ? (vertical ? window : 1) : grid.rows);
    const glm::mat4 tray = openTrayTransform();
    for (const float x : {-1.0f, 1.0f}) {
        for (const float y : {-1.0f, 1.0f}) {
            for (const float z : {0.0f, 0.05f}) {
                points.push_back(glm::vec3(tray * glm::vec4(x * halfX, y * halfY, z, 1.0f)));
            }
        }
    }
    return fitted(view, middle + view.focus, points, fieldOfViewOf(kDrawer), _tuning.buildFitMargin, 0.0f, shift);
}

LightsaberWorkbench::View LightsaberWorkbench::fitted(View view, const glm::vec3 &middle, const std::vector<glm::vec3> &points, float fieldOfView,
                                                      float fitMargin, float headroom, glm::vec2 &shift, float reserve) const {
    shift = glm::vec2(0.0f);
    if (_size.x <= 0 || _size.y <= 0 || points.empty()) {
        return view;
    }
    const float aspect = _size.x / static_cast<float>(_size.y);
    const float tanHalf = std::tan(glm::radians(fieldOfView) * 0.5f);
    const float margin = 2.0f * fitMargin;
    const float bottom = -1.0f + 2.0f * ((reserve >= 0.0f ? reserve : _panelHeight) + 12.0f) / static_cast<float>(_size.y) + margin;
    const glm::vec2 low(-1.0f + margin, bottom);
    const glm::vec2 high(1.0f - margin, 1.0f - margin - 2.0f * headroom);
    view.focus = middle;
    auto bounds = [&](float distance, glm::vec2 &lowest, glm::vec2 &highest) {
        View trial = view;
        trial.distance = distance;
        const glm::vec3 position = cameraPosition(trial);
        const glm::mat4 look = glm::lookAt(position, middle, glm::vec3(0.0f, 0.0f, 1.0f));
        lowest = glm::vec2(std::numeric_limits<float>::max());
        highest = glm::vec2(std::numeric_limits<float>::lowest());
        for (const auto &point : points) {
            const glm::vec3 seen(look * glm::vec4(point, 1.0f));
            if (seen.z > -0.01f) {
                return false;
            }
            const glm::vec2 device(seen.x / (-seen.z * tanHalf * aspect), seen.y / (-seen.z * tanHalf));
            lowest = glm::min(lowest, device);
            highest = glm::max(highest, device);
        }
        return highest.x - lowest.x <= high.x - low.x && highest.y - lowest.y <= high.y - low.y;
    };
    float near = 0.12f;
    float far = 4.0f;
    glm::vec2 lowest, highest;
    for (int step = 0; step < 40; ++step) {
        const float distance = 0.5f * (near + far);
        if (bounds(distance, lowest, highest)) {
            far = distance;
        } else {
            near = distance;
        }
    }
    view.distance = far;
    bounds(far, lowest, highest);
    shift = 0.5f * (low + high) - 0.5f * (lowest + highest);
    return view;
}

glm::mat4 LightsaberWorkbench::anchorTransform(const glm::vec3 &anchor) {
    return glm::translate(glm::mat4(1.0f), glm::vec3(anchor.x, anchor.y, 0.0f)) *
           glm::toMat4(glm::angleAxis(glm::radians(anchor.z), glm::vec3(0.0f, 0.0f, 1.0f)));
}

// V7D: the default view shows the whole interactive workspace: the hilt, and what lies at the
// anchors about it (the manuscript, the internals' cloth, the holocron, the channel's cover),
// whatever the screen's shape. It is found from the anchors and the models that lie at them, so an
// environment that puts them elsewhere, or has other models, is framed in the same way.
LightsaberWorkbench::View LightsaberWorkbench::fittedBenchView(glm::vec2 &shift) const {
    View view = _tuning.views[kBench];
    // V7I: a fixed working length, where set: installing, removing or lengthening never refits the view
    const float length = _tuning.benchFitLength > 0.0f ? _tuning.benchFitLength : std::max(_tuning.buildFitLength, hiltLength());
    const glm::vec3 middle = _tuning.fixtureOrigin;
    std::vector<glm::vec3> points;
    for (const float x : {-0.5f, 0.5f}) {
        for (const float y : {-0.025f, 0.025f}) {
            for (const float z : {-0.03f, 0.06f}) {
                points.push_back(middle + glm::vec3(x * length, y, z));
            }
        }
    }
    // each anchor's object by the room it takes (a model's own box is not kept to its meshes)
    auto box = [&points](bool there, const glm::vec3 &size, const glm::mat4 &transform) {
        if (!there) {
            return;
        }
        for (const float x : {-0.5f, 0.5f}) {
            for (const float y : {-0.5f, 0.5f}) {
                for (const float z : {0.0f, 1.0f}) {
                    points.push_back(glm::vec3(transform * glm::vec4(x * size.x, y * size.y, z * size.z, 1.0f)));
                }
            }
        }
    };
    const glm::mat4 atCloth = glm::translate(glm::mat4(1.0f), glm::vec3(_tuning.crystalPad.x, _tuning.crystalPad.y, 0.0f));
    const int current = envSet();
    if (current >= 0) {
        const auto &set = _envSets[current];
        box(static_cast<bool>(set.book), _tuning.bookSize, anchorTransform(_tuning.bookAt));
        box(static_cast<bool>(set.holocron), _tuning.holocronSize, anchorTransform(_tuning.holocronAt));
        box(static_cast<bool>(set.cloth), _tuning.clothSize, atCloth);
        box(_tuning.separateInternals, _tuning.mechanicsSize, glm::translate(glm::mat4(1.0f), glm::vec3(_tuning.mechanicsAt.x, _tuning.mechanicsAt.y, 0.0f)));
        box(set.cover && _tuning.coverTravel > 0.0f, _tuning.coverSize,
            glm::translate(glm::mat4(1.0f), glm::vec3(_tuning.fixtureOrigin.x, _tuning.fixtureOrigin.y, 0.0f) + _tuning.coverAt));
    } else {
        box(static_cast<bool>(_cloth), _tuning.clothSize, atCloth);
    }
    return fitted(view, middle + view.focus, points, fieldOfViewOf(kBench), _tuning.benchFitMargin, _tuning.benchHeadroom, shift, kFittedPanelReserve);
}

// The internals view follows the cloth wherever its anchor is.
LightsaberWorkbench::View LightsaberWorkbench::fittedInternalsView(glm::vec2 &shift) const {
    View view = _tuning.views[kInternals];
    if (_crystalFocus) {
        // V8: one crystal close: from a little above and in front, near enough for the smallest
        shift = glm::vec2(0.0f);
        view.focus = *_crystalFocus + glm::vec3(0.0f, 0.0f, 0.004f);
        view.yaw = 15.0f;
        view.pitch = 28.0f;
        view.distance = 0.075f;
        if (_focusOverride) {
            // V8D (dev): a piece of the mechanism looked at close, from where asked (focusrole)
            view.focus = *_crystalFocus;
            view.yaw = _focusOverride->x;
            view.pitch = _focusOverride->y;
            view.distance = _focusOverride->z;
        }
        return view;
    }
    if (_internalsRegion == InternalsRegion::Mechanism) {
        // V8: the mechanism on the plate, framed as the cloth is
        AABB box;
        if (mechanicsBox(box)) {
            std::vector<glm::vec3> points;
            const glm::vec3 low = box.min(), high = box.max();
            for (int k = 0; k < 8; ++k) {
                points.emplace_back(k & 1 ? high.x : low.x, k & 2 ? high.y : low.y, k & 4 ? high.z : low.z);
            }
            view.pitch = 40.0f;
            view.yaw = -6.0f;
            return fitted(view, (low + high) * 0.5f, points, fieldOfViewOf(kInternals), 0.02f, 0.0f, shift, kFittedPanelReserve);
        }
    }
    const int current = envSet();
    const auto &cloth = current >= 0 && _envSets[current].cloth ? _envSets[current].cloth : _cloth;
    if (!cloth) {
        shift = glm::vec2(0.0f);
        return view;
    }
    glm::vec3 at(_tuning.crystalPad.x, _tuning.crystalPad.y, 0.0f);
    std::vector<glm::vec3> points;
    for (const float x : {-0.5f, 0.5f}) {
        for (const float y : {-0.5f, 0.5f}) {
            // above the cloth: room for what stands on it
            for (const float z : {0.0f, 0.05f}) {
                points.push_back(at + glm::vec3(x * _tuning.clothSize.x, y * _tuning.clothSize.y, z));
                if (_tuning.separateInternals && _tuning.internalsFrameMechanics) {
                    // V7G: and the mechanism on the plate, the view between the two
                    points.push_back(glm::vec3(_tuning.mechanicsAt.x, _tuning.mechanicsAt.y, 0.0f) +
                                     glm::vec3(x * _tuning.mechanicsSize.x, y * _tuning.mechanicsSize.y, z));
                }
            }
        }
    }
    if (_tuning.separateInternals && _tuning.internalsFrameMechanics) {
        at = 0.5f * (at + glm::vec3(_tuning.mechanicsAt.x, _tuning.mechanicsAt.y, 0.0f));
    }
    // V8: and the row of crystals laid out to be chosen, with room for their labels above
    for (const auto &candidate : _crystalCandidates) {
        if (candidate.node) {
            points.push_back(glm::vec3(candidate.node->absoluteTransform()[3]) + glm::vec3(0.0f, 0.0f, 0.03f));
        }
    }
    return fitted(view, at + glm::vec3(0.0f, 0.0f, 0.02f) + view.focus, points, fieldOfViewOf(kInternals), _tuning.internalsFitMargin, 0.0f, shift, kFittedPanelReserve);
}

bool LightsaberWorkbench::fitsScreen(int view) const {
    return (view == kDrawer && _tuning.buildFit) || (view == kBench && _tuning.benchFit) || (view == kInternals && _tuning.internalsFit);
}

LightsaberWorkbench::View LightsaberWorkbench::homeView(int view, glm::vec2 &shift) const {
    shift = glm::vec2(0.0f);
    View home;
    if (view == kInspect) {
        home = inspectionView();
    } else if (view == kConstruct) {
        home = constructView();
    } else if (view == kDrawer) {
        home = _tuning.buildFit ? fittedBuildView(shift) : drawerView();
    } else if (view == kBench && _tuning.benchFit) {
        home = fittedBenchView(shift);
    } else if (view == kInternals && _tuning.internalsFit) {
        home = fittedInternalsView(shift);
    } else {
        home = _tuning.views[view];
    }
    // V7E: the presentation's own shift of the picture, none by default
    if (view >= 0 && view < static_cast<int>(_presentation.lensShift.size())) {
        shift += _presentation.lensShift[view];
    }
    return home;
}

float LightsaberWorkbench::fieldOfViewOf(int view) const {
    const float own = view == kDrawer      ? _tuning.buildFieldOfView
                      : view == kBench     ? _tuning.benchFieldOfView
                      : view == kInternals ? _tuning.internalsFieldOfView
                      : view == kInspect   ? _tuning.inspectFieldOfView
                      : view == kConstruct ? _tuning.constructFieldOfView
                                           : 0.0f;
    return own > 0.0f ? own : _tuning.fieldOfView;
}

glm::vec3 LightsaberWorkbench::fixtureStart() const {
    if (!_tuning.loosePreparation) {
        return _tuning.fixtureOrigin;
    }
    std::vector<Slot> places;
    std::vector<std::vector<Slot>> joints;
    layOut(places, joints, true);
    float length = 0.0f;
    for (const auto &place : places) {
        length = std::max(length, place.start + place.length);
    }
    return _tuning.fixtureOrigin - glm::vec3(length * 0.5f, 0.0f, 0.0f);
}

// V4G: what is on the left mat: brought out to compare, or a built lightsaber's own part set aside; assigned to nothing.
bool LightsaberWorkbench::isCandidate(const Piece &piece) const {
    return _tuning.loosePreparation && !piece.made && piece.category != kCrystal && piece.where == Piece::Where::Tray;
}

glm::vec3 LightsaberWorkbench::chestFront() const {
    return glm::vec3(drawerTransform() * glm::vec4(kChestHandle, 1.0f));
}

LightsaberWorkbench::View LightsaberWorkbench::drawerView() const {
    if (_tuning.buildFit) {
        glm::vec2 shift;
        return fittedBuildView(shift);
    }
    // From where the drawer is once out, whatever it is now.
    View view = _tuning.views[kDrawer];
    view.focus += _tuning.chestPosition + glm::vec3(0.0f, -_tuning.chestDrawerOut, _tuning.chestDrawerFloor);
    return view;
}

// V4D: the mat has two halves. On the left the chosen parts, in the order they have in the hilt
// as it lies on the cradle, pommel first; on the right the candidates brought out to compare, kind
// by kind. Each half is filled in rows from the back: a part takes its own length (with the
// transitions made for it, which hang from its end) and a gap, and begins a new row when the one
// it is in has no room. Each lies a little askew, by its own name, so the same part always lies
// the same way. Rows past the mat's front edge are not kept apart from what is there.
std::map<int, std::pair<glm::vec3, glm::quat>> LightsaberWorkbench::matLayout() const {
    std::map<int, std::pair<glm::vec3, glm::quat>> rests;
    if (!_tuning.loosePreparation) {
        return rests;
    }
    // V4G: the left mat holds what was brought out to compare, and nothing else. Its rows run
    // from the front one back; each is filled from its right end, by the cradle, leftwards. A row
    // reaches as far left as the view shows at its depth, and as far right as the cradle, or the
    // bins once they begin. A part goes into the first row that has room for it, kind by kind, so
    // long parts find the long rows; each lies a little askew, by its own name.
    std::vector<const Piece *> candidates;
    for (const auto &piece : _pieces) {
        if (isCandidate(piece)) {
            candidates.push_back(&piece);
        }
    }
    const auto &structure = _layout.structure();
    auto kindOf = [&structure](const Piece &piece) {
        const auto kind = std::find(structure.begin(), structure.end(), piece.category);
        return static_cast<int>(structure.end() - kind);
    };
    std::stable_sort(candidates.begin(), candidates.end(), [&kindOf](const Piece *left, const Piece *right) {
        const int leftKind = kindOf(*left);
        const int rightKind = kindOf(*right);
        return leftKind != rightKind ? leftKind < rightKind : left->index < right->index;
    });
    const float spread = std::max(0.1f, _tuning.matSpread);
    const int rows = std::max(1, _tuning.matRows);
    struct Row {
        float back;
        float left;
        float right;
        /** Where the next part's right end goes. */
        float at;
    };
    std::vector<Row> laid;
    for (int row = 0; row < rows; ++row) {
        const float back = _tuning.matFront + row * _tuning.matRowPitch * spread;
        const float right = back >= _tuning.matNarrowFrom ? _tuning.matRightBack : back <= _tuning.matWideTo ? _tuning.matRightWide : _tuning.matRight;
        laid.push_back(Row {back, _tuning.matLeftFront + (back - _tuning.matFront) * _tuning.matLeftSlope, right, right});
    }
    for (const auto *piece : candidates) {
        const float length = lengthOf(piece->component);
        // A short, wide part takes the room of its width, so neighbours keep clear of it.
        const float footprint = std::max(length, 2.0f * girthOf(piece->component));
        // The first row with room; else the one with most room left.
        int chosen = 0;
        float most = -1e9f;
        for (int row = 0; row < rows; ++row) {
            const float room = laid[row].at - laid[row].left;
            if (room >= footprint + 0.016f) {
                chosen = row;
                break;
            }
            if (room > most) {
                most = room;
                chosen = row;
            }
        }
        auto &row = laid[chosen];
        const size_t name = std::hash<std::string>()(piece->component);
        // Put down by hand: turned up to eleven degrees, a few millimetres off its row, a little along it.
        const float yaw = static_cast<float>(static_cast<int>(name % 23) - 11);
        const float aside = static_cast<float>(static_cast<int>((name / 23) % 7) - 3) * 0.004f;
        const float along = static_cast<float>((name / 161) % 5) * 0.004f;
        const glm::quat askew = glm::angleAxis(glm::radians(yaw), glm::vec3(0.0f, 0.0f, 1.0f));
        const glm::vec3 middle = _tuning.matOrigin + glm::vec3(row.at - along - footprint * 0.5f, row.back + aside, _tuning.matLift);
        rests[piece->id] = std::make_pair(middle - askew * glm::vec3(length * 0.5f, 0.0f, 0.0f), askew * alongFixture());
        row.at -= along + footprint + _tuning.matPartGap * spread;
    }
    return rests;
}

// How far a component reaches from its axis, from its mesh: every vertex is at a height along the
// axis and a distance from it; the rings of a turned part are few, so between two the outline runs
// straight from one to the next.
float LightsaberWorkbench::radiusOf(const std::string &component, float along) const {
    auto known = _profiles.find(component);
    if (known == _profiles.end()) {
        std::map<int, float> rings;
        auto &services = _game.services();
        const auto drawn = lightsaberPartModel(component, services.resource.twoDas.get(kLightsaberSizesTable).get());
        if (auto model = drawn ? services.resource.models.get(*drawn) : nullptr) {
            std::function<void(const ModelNode &)> visit = [&](const ModelNode &node) {
                if (node.isMesh() && !node.isSaberMesh() && node.mesh()->mesh) {
                    for (const auto &vertex : node.mesh()->mesh->vertices()) {
                        const glm::vec3 point(node.absoluteTransform() * glm::vec4(vertex.position, 1.0f));
                        auto &ring = rings[static_cast<int>(std::lround(point.z * 1000.0f))];
                        ring = std::max(ring, glm::length(glm::vec2(point)));
                    }
                }
                for (const auto &child : node.children()) {
                    visit(*child);
                }
            };
            if (model->rootNode()) {
                visit(*model->rootNode());
            }
        }
        std::vector<std::pair<float, float>> profile;
        for (const auto &[height, radius] : rings) {
            profile.emplace_back(height * 0.001f, radius);
        }
        known = _profiles.emplace(component, std::move(profile)).first;
    }
    const auto &profile = known->second;
    if (profile.empty()) {
        return kUnknownRadius;
    }
    const auto above = std::lower_bound(profile.begin(), profile.end(), along, [](const std::pair<float, float> &ring, float height) { return ring.first < height; });
    if (above == profile.begin()) {
        return above->second;
    }
    if (above == profile.end()) {
        return profile.back().second;
    }
    const auto below = above - 1;
    const float span = above->first - below->first;
    return span > 1e-5f ? glm::mix(below->second, above->second, (along - below->first) / span) : std::max(below->second, above->second);
}

float LightsaberWorkbench::girthOf(const std::string &component) const {
    radiusOf(component, 0.0f);
    float girth = 0.0f;
    for (const auto &ring : _profiles[component]) {
        girth = std::max(girth, ring.second);
    }
    return girth > 0.0f ? girth : kUnknownRadius;
}

float LightsaberWorkbench::hiltLength() const {
    std::vector<Slot> places;
    std::vector<std::vector<Slot>> joints;
    layOut(places, joints, true);
    float length = 0.0f;
    for (const auto &place : places) {
        length = std::max(length, place.start + place.length);
    }
    return length;
}

float LightsaberWorkbench::hiltRadiusAt(float along) const {
    std::vector<Slot> places;
    std::vector<std::vector<Slot>> joints;
    layOut(places, joints, true);
    const auto &parts = _layout.parts();
    for (size_t place = 0; place < places.size(); ++place) {
        if (along >= places[place].start && along <= places[place].start + places[place].length) {
            return parts[place].empty() ? kUnknownRadius : radiusOf(parts[place], along - places[place].start);
        }
    }
    const auto &made = _layout.joints();
    for (size_t joint = 0; joint < joints.size(); ++joint) {
        for (size_t order = 0; order < joints[joint].size(); ++order) {
            const auto &slot = joints[joint][order];
            if (along >= slot.start && along <= slot.start + slot.length) {
                return radiusOf(made[joint].adapters[order], along - slot.start);
            }
        }
    }
    return kUnknownRadius;
}

std::string LightsaberWorkbench::syncJoints() {
    std::string told;
    // A chosen adapter the layout left out goes to the tray, never away.
    for (const auto &[joint, component] : _layout.takeSetAside()) {
        Piece *found = nullptr;
        for (auto &piece : _pieces) {
            if (!piece.made && piece.where == Piece::Where::Joint && piece.index == joint && piece.component == component &&
                (!found || piece.order < found->order)) {
                found = &piece;
            }
        }
        if (found) {
            sendToTray(*found);
        } else {
            sendToTray(add(component, kAdapter, true, Piece::Where::Tray, 0));
        }
        told += "; set " + component + " aside on the tray: it no longer joins, so its joint is made anew";
    }
    // The chosen adapters left, numbered as the layout has them.
    for (int joint = 0; joint < static_cast<int>(_layout.adapters().size()); ++joint) {
        std::vector<Piece *> at;
        for (auto &piece : _pieces) {
            if (!piece.made && piece.where == Piece::Where::Joint && piece.index == joint) {
                at.push_back(&piece);
            }
        }
        std::sort(at.begin(), at.end(), [](const Piece *a, const Piece *b) { return a->order < b->order; });
        for (int order = 0; order < static_cast<int>(at.size()); ++order) {
            at[order]->order = order;
        }
    }
    // Adapters made to measure: as the joints have them.
    const auto &joints = _layout.joints();
    std::vector<int> gone;
    for (const auto &piece : _pieces) {
        const bool wanted = piece.made && piece.index < static_cast<int>(joints.size()) && joints[piece.index].made &&
                            joints[piece.index].adapters.front() == piece.component;
        if (piece.made && !wanted) {
            gone.push_back(piece.id);
        }
    }
    for (const int id : gone) {
        remove(id);
    }
    for (int joint = 0; joint < static_cast<int>(joints.size()); ++joint) {
        if (!joints[joint].made) {
            continue;
        }
        const bool there = std::any_of(_pieces.begin(), _pieces.end(), [joint](const Piece &piece) { return piece.made && piece.index == joint; });
        if (!there) {
            auto &made = add(joints[joint].adapters.front(), kAdapter, false, Piece::Where::Joint, joint, 0);
            made.made = true;
        }
    }
    return told;
}

// Crystals are compared in a list, never on the bench: only the one chosen
// appears, on its pad. It leaves the inventory when the work is confirmed.
std::optional<std::string> LightsaberWorkbench::chooseCrystal(const std::string &tag) {
    if (!isOpen()) {
        return std::string("the bench is not open");
    }
    std::shared_ptr<Item> crystal;
    for (const auto &carried : _layout.crystalsCarried()) {
        if (boost::iequals(carried->tag(), tag)) {
            crystal = carried;
        }
    }
    if (!crystal) {
        return "the party carries no crystal " + tag + " that colours a " + typeName(_layout.itemType()) + " lightsaber";
    }
    // One crystal is chosen at a time: the one chosen before goes back.
    for (const auto &other : std::vector<Piece>(_pieces)) {
        if (other.category == kCrystal && !other.fromLightsaber) {
            if (other.where == Piece::Where::Mount) {
                takeOut(other.id);
            }
            remove(other.id);
        }
    }
    auto &chosen = add(boost::to_lower_copy(crystal->tag()), kCrystal, false, Piece::Where::Pad, 0);
    chosen.lifted = true;
    _selected = chosen.id;
    // V7I: chosen is not set: it lies on the cloth until it is set in the hilt
    _message = "Chose colour crystal " + chosen.component + ": on the cloth, not yet set in the hilt";
    return std::nullopt;
}

// V7I: "Chose crystal" beside "it has no crystal" read as a contradiction. Both were true: a colour
// crystal chosen lies on the cloth and only colours the design once set in the hilt.
std::optional<std::string> LightsaberWorkbench::refusalShown() const {
    auto refusal = _layout.refusal();
    if (!refusal || *refusal != "it has no crystal") {
        return refusal;
    }
    const auto chosen = std::find_if(_pieces.begin(), _pieces.end(), [](const Piece &piece) {
        return piece.category == kCrystal && !piece.fromLightsaber && piece.where == Piece::Where::Pad;
    });
    if (chosen == _pieces.end()) {
        return std::string(_tuning.internalsSet >= 1 ? "no colour crystal chosen (choose one on the crystals' cloth)" : "no colour crystal chosen (choose one in the Internals panel)");
    }
    return "colour crystal " + chosen->component + " is chosen but not yet set in the hilt (" +
           (_tuning.internalsSet >= 1 ? std::string("choose it again on the crystals' cloth") : std::string("set it in the Internals panel")) + ")";
}

std::optional<std::string> LightsaberWorkbench::confirm() {
    if (!isOpen()) {
        return std::string("the bench is not open");
    }
    if (!_layout.hasChanges() && !internalsChanged()) {
        // Applying nothing must never make anything: no second lightsaber, crystal or component.
        return std::string("there is nothing to change: the lightsaber is built as it is laid out");
    }
    // The internals are checked with the rest, before anything changes.
    if (auto failure = internalsRefusal()) {
        _message = "Cannot build: " + *failure;
        return failure;
    }
    if (_layout.hasChanges()) {
        if (auto failure = _layout.assemble()) {
            _message = "Cannot build: " + *failure;
            return failure;
        }
    }
    if (const auto &made = _layout.lightsaber()) {
        applyInternals(*made);
    }
    // The work moved what it used out of storage and gave back what it took
    // out; everything else staged was never taken. The bench shows the
    // lightsaber as it now is.
    const auto &lightsaber = _layout.lightsaber();
    const std::string built = lightsaber ? lightsaber->tag() + " " + lightsaber->lightsaberConstruction()->identity : "";
    // V4E: what was brought out to compare stays on the mat, where it lies: it was never taken.
    std::vector<Piece> compared;
    for (const auto &piece : _pieces) {
        if (isCandidate(piece)) {
            compared.push_back(piece);
        }
    }
    opened();
    for (const auto &was : compared) {
        auto &again = add(was.component, was.category, false, Piece::Where::Tray, was.index);
        again.position = was.position;
        again.orientation = was.orientation;
        again.fromPosition = was.position;
        again.fromOrientation = was.orientation;
        again.placed = true;
    }
    _complete = true;
    _message = "Built " + built;
    return std::nullopt;
}

bool LightsaberWorkbench::showsBuilt() const {
    const auto now = stage();
    return now == Stage::Complete || now == Stage::Built;
}

bool LightsaberWorkbench::preparesInternals() const {
    return std::any_of(_pieces.begin(), _pieces.end(), [](const Piece &piece) {
        return piece.category == kCrystal && !piece.fromLightsaber;
    });
}

bool LightsaberWorkbench::separatesSelected() const {
    if (_tuning.loosePreparation) {
        // The selected component shows through the lightsaber, which stays whole.
        return false;
    }
    const auto selected = std::find_if(_pieces.begin(), _pieces.end(), [this](const Piece &piece) { return piece.id == _selected; });
    return selected != _pieces.end() && (selected->where == Piece::Where::Place || selected->where == Piece::Where::Joint);
}

// Built and unchanged, or previewed, the lightsaber is drawn whole until one
// of its parts is selected: that part is then shown separated from the rest.
bool LightsaberWorkbench::showsAssembled() const {
    return (_preview || showsBuilt()) && !_layout.refusal() && !separatesSelected();
}

// The hilt alone: from the pommel's end to the emitter's top, as laid out
// closed up, the blade left out. Framed whole, from the side, a little above.
LightsaberWorkbench::View LightsaberWorkbench::inspectionView() const {
    float length = 0.0f;
    const auto &parts = _layout.parts();
    const auto &joints = _layout.joints();
    for (size_t place = 0; place < parts.size(); ++place) {
        length += parts[place].empty() ? _tuning.emptyPlaceLength : lengthOf(parts[place]);
        if (place < joints.size()) {
            for (const auto &adapter : joints[place].adapters) {
                length += lengthOf(adapter);
            }
        }
    }
    View view = _tuning.views[kInspect];
    // V7E: the inspection's own target offset (none by default)
    view.focus = fixtureStart() + glm::vec3(length * 0.5f, 0.0f, 0.0f) + _tuning.views[kInspect].focus;
    const float aspect = _size.x > 0 && _size.y > 0 ? _size.x / static_cast<float>(_size.y) : 16.0f / 9.0f;
    const float halfHeight = std::tan(glm::radians(fieldOfViewOf(kInspect)) * 0.5f);
    // The side panels stand aside while inspecting, so the whole picture is the hilt's.
    const float usable = 1.0f;
    const float fitWidth = length * 0.5f * _tuning.inspectMargin / (halfHeight * aspect * usable);
    const float fitHeight = 0.04f * _tuning.inspectMargin / halfHeight;
    view.distance = std::max({fitWidth, fitHeight, _tuning.inspectMinDistance});
    return view;
}

LightsaberWorkbench::Stage LightsaberWorkbench::stage() const {
    if (!_layout.lightsaber()) {
        return Stage::New;
    }
    if (_layout.hasChanges() || internalsChanged()) {
        return Stage::Pending;
    }
    return _complete ? Stage::Complete : Stage::Built;
}

void LightsaberWorkbench::finish() {
    // DEVELOPMENT ONLY: one day the physical completion and first ignition follow here.
    close();
}

void LightsaberWorkbench::continueModifying() {
    _complete = false;
    _message = "Modifying " + (_layout.lightsaber() ? _layout.lightsaber()->tag() : std::string("the lightsaber")) + ": it stays as built until changes are applied";
}

std::optional<std::string> LightsaberWorkbench::discardChanges() {
    if (stage() != Stage::Pending) {
        return std::string("there are no changes to discard");
    }
    // Back to the lightsaber as built: what was staged from storage was never taken.
    _internalChoices.clear();
    auto lightsaber = _layout.lightsaber();
    if (!_layout.hasChanges()) {
        _message = "Discarded the changes: " + lightsaber->tag() + " is as built";
        return std::nullopt;
    }
    // V4G: what was brought out stays out: the candidates where they lie, and the parts that were
    // assigned from storage, which go from the fixture to the mat. None was ever taken.
    std::vector<Piece> kept;
    for (const auto &piece : _pieces) {
        if (_tuning.loosePreparation && !piece.fromLightsaber && !piece.made && piece.category != kCrystal) {
            kept.push_back(piece);
        }
    }
    if (auto failure = openBuilt(lightsaber)) {
        return failure;
    }
    for (const auto &was : kept) {
        auto &again = add(was.component, was.category, false, Piece::Where::Tray, freeTraySlot());
        again.position = was.position;
        again.orientation = was.orientation;
        again.fromPosition = was.position;
        again.fromOrientation = was.orientation;
        again.placed = true;
    }
    _message = "Discarded the changes: " + lightsaber->tag() + " is as built";
    return std::nullopt;
}

// VIEW

void LightsaberWorkbench::setPreview(bool preview) {
    _preview = preview;
}

void LightsaberWorkbench::setLit(bool lit) {
    _lit = lit;
    _previewKey.clear();
}

void LightsaberWorkbench::setExploded(bool exploded) {
    _exploded = exploded;
}

void LightsaberWorkbench::setView(int view) {
    if (view < 0 || view >= kViewCount) {
        return;
    }
    // V6: the case is open only in its own view (and while a hilt is inspected from it, which shuts it)
    if (view != kDrawer && _chestOpen) {
        _chestOpen = false;
        _chestFits = -1;
        _hoveredDrawerItem = -1;
    }
    _viewName = view;
    _viewDuration = -1.0f;
    _viewFrom = _view;
    // C1-C3: the fitted build view's picture shift travels with the view, and back to none
    _shiftFrom = _shift;
    _fovFrom = _fov > 0.0f ? _fov : fieldOfViewOf(view);
    _viewTo = homeView(view, _shiftTo);
    if (fitsScreen(view)) {
        _fittedSize = _size;
        _fittedEnv = envSet();
        _fittedCandidates = _crystalCandidates.size();
        _fittedMechanics = mechanicsExtent();
    }
    _viewTravelled = _tuning.cameraTime > 0.0f ? 0.0f : 1.0f;
    if (_viewTravelled >= 1.0f) {
        _view = _viewTo;
    }
}

void LightsaberWorkbench::openInternals(InternalsRegion region) {
    _showInternals = true;
    _chestOpen = false;
    _chestFits = -1;
    _selected = 0;
    _crystalFocus.reset();
    _focusOverride.reset();
    const bool changed = region != _internalsRegion;
    _internalsRegion = region;
    if (_viewName != kInternals) {
        setView(kInternals);
    } else if (changed) {
        setView(kInternals);
    }
}

void LightsaberWorkbench::closeInternals() {
    _showInternals = false;
    if (_viewName == kInternals) {
        setView(kBench);
    }
}

void LightsaberWorkbench::enterInspection() {
    if (inspecting()) {
        return;
    }
    _inspectReturn = _viewName == kDrawer || _viewName == kConstruct || _viewName == kInternals ? kBench : _viewName;
    _showInternals = false;
    _chestOpen = false;
    _chestFits = -1;
    _selected = 0;
    _hovered = 0;
    _hoveredHilt = false;
    setView(kInspect);
}

void LightsaberWorkbench::leaveInspection() {
    if (!inspecting()) {
        return;
    }
    _selected = 0;
    _hovered = 0;
    setView(_inspectReturn == kInspect ? kBench : _inspectReturn);
}

// The hilt drawn whole is one model, composed of its components' own: each is found in it by its
// root's name, and stands where the composition has it.
std::vector<LightsaberWorkbench::DesignPart> LightsaberWorkbench::designParts() const {
    std::vector<DesignPart> result;
    if (!_previewNode) {
        return result;
    }
    auto &services = _game.services();
    auto sizes = services.resource.twoDas.get(kLightsaberSizesTable);
    const auto &components = _layout.components();
    std::vector<bool> used(_pieces.size(), false);
    for (int index = 0; index < static_cast<int>(components.size()); ++index) {
        DesignPart part;
        part.component = components[index];
        if (!part.component.empty() && part.component.front() == '~') {
            part.component = part.component.substr(1);
        }
        const auto drawn = lightsaberPartModel(part.component, sizes.get());
        part.model = drawn ? services.resource.models.get(*drawn) : nullptr;
        if (!part.model || !part.model->rootNode()) {
            continue;
        }
        auto node = _previewNode->model().getNodeByName("part" + std::to_string(index) + "_" + part.model->rootNode()->name());
        if (!node) {
            continue;
        }
        part.transform = _previewNode->localTransform() * node->absoluteTransform() * glm::inverse(part.model->rootNode()->localTransform());
        for (int candidate = 0; candidate < static_cast<int>(_pieces.size()); ++candidate) {
            const auto &piece = _pieces[candidate];
            if (!used[candidate] && piece.category != kCrystal && (piece.where == Piece::Where::Place || piece.where == Piece::Where::Joint) &&
                boost::iequals(piece.component, part.component)) {
                used[candidate] = true;
                part.piece = piece.id;
                break;
            }
        }
        result.push_back(std::move(part));
    }
    return result;
}

// V4D: Escape, or Backspace, goes back one step: off a fitting, out of inspection, out of the parts
// case, out of the crystals' view, off a selection. V7I: the console's back takes the same step.
void LightsaberWorkbench::stepBack() {
    if (_selectedFitting >= 0) {
        _selectedFitting = -1;
    } else if (_placing >= 0) {
        _placing = -1;
        _placingSpot.reset();
        _message = "Left the fitting where it was";
    } else if (inspecting()) {
        leaveInspection();
    } else if (_chestOpen) {
        closeChest();
    } else if (_viewName == kInternals && _crystalFocus) {
        // V8: from a crystal looked at close, back to the crystals' view
        _crystalFocus.reset();
        _focusOverride.reset();
        setView(kInternals);
    } else if (_viewName == kInternals) {
        closeInternals();
    } else {
        _selected = 0;
    }
}

void LightsaberWorkbench::orbit(float yaw, float pitch) {
    _view.yaw = std::fmod(_view.yaw + yaw, 360.0f);
    _view.pitch = std::clamp(_view.pitch + pitch, -10.0f, 89.0f);
    keepInspectionAbove();
    _viewTravelled = 1.0f;
}

void LightsaberWorkbench::zoom(float steps) {
    _view.distance = std::clamp(_view.distance * (1.0f - steps * _tuning.zoomPerStep), inspecting() ? _tuning.inspectMinDistance : 0.15f, 6.0f);
    keepInspectionAbove();
    _viewTravelled = 1.0f;
}

void LightsaberWorkbench::keepInspectionAbove() {
    if (!inspecting()) {
        return;
    }
    _view.distance = std::min(_view.distance, _tuning.inspectMaxDistance);
    // the bench's top is at height 0: the eye's height is the focus's and distance times the tilt's sine
    const float least = std::clamp((_tuning.inspectEyeAbove - _view.focus.z) / std::max(_view.distance, 0.01f), -1.0f, 1.0f);
    _view.pitch = std::max(_view.pitch, glm::degrees(std::asin(least)));
}

void LightsaberWorkbench::select(int id) {
    _selected = find(id) ? id : 0;
    if (!_selected || !_tuning.cameraFollows) {
        return;
    }
    const auto where = find(id)->where;
    setView(where == Piece::Where::Tray ? kStaging : where == Piece::Where::Pad ? kInternals : kAssembly);
}

// TELLING

std::string LightsaberWorkbench::describe() const {
    if (!isOpen()) {
        return "closed";
    }
    const auto &lightsaber = _layout.lightsaber();
    std::string result = lightsaber ? "built " + lightsaber->tag() + " " + lightsaber->lightsaberConstruction()->identity
                                    : "new " + typeName(_layout.itemType());
    const Stage now = stage();
    result += now == Stage::Complete ? " (complete)" : now == Stage::Pending ? " (changes pending)" : now == Stage::Built ? " (no changes)" : "";
    std::string staged;
    std::string crystal = "-";
    for (const auto &piece : _pieces) {
        const std::string name = piece.component + "#" + std::to_string(piece.id) + (piece.fromLightsaber ? "(own)" : "");
        if (piece.where == Piece::Where::Tray) {
            staged += (staged.empty() ? "" : ",") + name;
        } else if (piece.where == Piece::Where::Pad && !piece.fromLightsaber) {
            crystal = name + " chosen";
        } else if (piece.where == Piece::Where::Mount) {
            crystal = name + " in";
        }
    }
    std::string hilt;
    const auto &parts = _layout.parts();
    const auto &joints = _layout.joints();
    for (size_t place = 0; place < parts.size(); ++place) {
        hilt += (hilt.empty() ? "" : " ") + _layout.structure()[place] + "=" + (parts[place].empty() ? "-" : parts[place]);
        for (const auto &fitting : _layout.fittings()) {
            if (fitting.place == static_cast<int>(place)) {
                char at[48];
                std::snprintf(at, sizeof(at), "@%.1fmm/turn%.0f", fitting.along * 1000.0f, fitting.turn);
                hilt += "+fitting:" + fitting.component + at;
            }
        }
        if (!_layout.gripPlaced().empty() && _layout.gripPlaced().front().place == static_cast<int>(place)) {
            hilt += "+grip:" + _layout.grip() + "x" + std::to_string(_layout.gripPlaced().size());
        }
        if (place < joints.size()) {
            for (const auto &adapter : joints[place].adapters) {
                hilt += "+" + std::string(joints[place].made ? "~" : "") + adapter;
            }
        }
    }
    result += " | tray " + (staged.empty() ? "-" : staged) + " | hilt " + hilt + " | crystal " + crystal;
    result += std::string(" | storage ") + (_ledger.isUnlimited() ? "unlimited" : "ledger");
    for (const auto &misfit : misfits()) {
        result += " | unjoined: " + misfit;
    }
    const auto refusal = _layout.refusal();
    result += " | " + (refusal ? "refused: " + *refusal : "ready");
    char view[128];
    std::snprintf(view, sizeof(view), " | view %s turn %.0f tilt %.0f distance %.2f%s%s%s", kViewNames[_viewName], _view.yaw, _view.pitch,
                  _view.distance, _exploded ? " apart" : " closed", _preview ? " preview" : "", _lit ? " lit" : " unlit");
    return result + view + (_message.empty() ? "" : " | " + _message);
}

std::string LightsaberWorkbench::runCommand(const std::vector<std::string> &args) {
    auto told = [this](const std::optional<std::string> &failure) {
        return (failure ? "failed: " + *failure : std::string("done")) + " | " + describe();
    };
    const std::string verb = args.empty() ? "" : boost::to_lower_copy(args[0]);
    auto text = [&args](size_t index) {
        return index < args.size() ? args[index] : std::string();
    };
    auto number = [&args](size_t index) {
        return index < args.size() ? static_cast<float>(std::atof(args[index].c_str())) : 0.0f;
    };
    auto pieceOf = [this, &text](size_t index) {
        auto *found = resolve(text(index));
        return found ? found->id : 0;
    };
    if (verb == "new") {
        return told(openNew(text(1) == "short" ? Item::kShortLightsaberItemType : Item::kLightsaberItemType));
    }
    if (verb == "equipbuilt") {
        // V8B, development: equipbuilt [identity prefix]: the leader takes a built lightsaber the party
        // carries (the one whose identity begins so; else the last) in the right hand, as the inventory
        // screen would: for a save, reload, equip and reopen round trip without the game's menus
        auto leader = _game.party().getLeader();
        auto inventory = leader ? _game.party().sharedInventoryReceiver(leader) : nullptr;
        std::shared_ptr<Item> found;
        for (const auto &item : inventory ? inventory->items() : std::vector<std::shared_ptr<Item>>()) {
            if (item->lightsaberConstruction() && (text(1).empty() || boost::istarts_with(item->lightsaberConstruction()->identity, text(1)))) {
                found = item;
            }
        }
        if (!found) {
            return "failed: the party carries no built lightsaber" + (text(1).empty() ? std::string() : " " + text(1));
        }
        // the game's own equip, as the equipment screen: from the shared inventory into the hand
        const auto outcome = runEquip(_game, *leader, found, InventorySlots::rightWeapon, true);
        if (outcome != EquipmentOperationOutcome::Applied && outcome != EquipmentOperationOutcome::Unchanged) {
            return "failed: the leader cannot take " + found->tag() + " in hand";
        }
        return "equipped " + found->tag() + " " + found->lightsaberConstruction()->identity + " in the right hand";
    }
    if (verb == "right" || verb == "left") {
        auto leader = _game.party().getLeader();
        auto lightsaber = leader ? leader->getEquippedItem(verb == "left" ? InventorySlots::leftWeapon : InventorySlots::rightWeapon) : nullptr;
        return told(openBuilt(lightsaber));
    }
    if (verb == "tune") {
        for (auto &field : fieldsOf(_tuning)) {
            if (boost::iequals(field.name, text(1))) {
                return setField(field, text(2)) ? "done: " + field.name + " = " + valueOf(field) : "failed: " + text(2) + " is no value for " + field.name;
            }
        }
        return "failed: no tuning named " + text(1);
    }
    if (verb == "savetuning") {
        saveTuning(kTuningFile);
        return std::string("done: saved ") + kTuningFile;
    }
    if (verb == "ledger" && args.size() > 2) {
        seedLedger();
        _ledger.set(boost::to_lower_copy(text(1)), static_cast<int>(number(2)));
        return "done: storage has " + std::to_string(_ledger.count(boost::to_lower_copy(text(1)))) + " " + text(1);
    }
    if (verb == "unlimited") {
        _ledger.setUnlimited(text(1) != "0");
        return std::string("done: storage is ") + (_ledger.isUnlimited() ? "unlimited" : "the ledger");
    }
    if (verb == "storage") {
        // What storage owns of each component, and how many of them the bench has out.
        seedLedger();
        std::string owned = _ledger.isUnlimited() ? "unlimited;" : "ledger;";
        auto catalogue = _game.services().resource.twoDas.get(kLightsaberPartsTable);
        for (int row = 0; catalogue && row < catalogue->getRowCount(); ++row) {
            const auto component = boost::to_lower_copy(catalogue->getString(row, "model"));
            owned += " " + component + " " + std::to_string(_ledger.count(component)) + "(" + std::to_string(takenFromStorage(component)) + " out)";
        }
        return owned;
    }
    if (!isOpen()) {
        return "closed; open with: new long|short, or right|left for the leader's built lightsaber";
    }
    if (verb == "stage") {
        return told(stage(text(1)));
    }
    if (verb == "install") {
        return told(install(pieceOf(1), args.size() > 2 ? std::optional<int>(static_cast<int>(number(2)) - 1) : std::nullopt));
    }
    if (verb == "out") {
        return told(takeOut(pieceOf(1)));
    }
    if (verb == "use") {
        return told(use(text(1)));
    }
    if (verb == "crystal") {
        return told(chooseCrystal(text(1)));
    }
    if (verb == "confirm") {
        return told(confirm());
    }
    if (verb == "finish") {
        finish();
        return "finished: the bench is closed";
    }
    if (verb == "continue") {
        continueModifying();
        return told(std::nullopt);
    }
    if (verb == "discard") {
        return told(discardChanges());
    }
    if (verb == "cancel") {
        close();
        return "cancelled, nothing changed";
    }
    if (verb == "preview") {
        setPreview(text(1) != "0");
        return told(std::nullopt);
    }
    if (verb == "lit") {
        setLit(text(1) != "0");
        return told(std::nullopt);
    }
    if (verb == "explode") {
        setExploded(text(1) != "0");
        return told(std::nullopt);
    }
    if (verb == "region") {
        // V8: region crystals|mechanism: the internals' view on that region
        openInternals(text(1) == "mechanism" ? InternalsRegion::Mechanism : InternalsRegion::Crystals);
        _view = _viewTo;
        _viewTravelled = 1.0f;
        return told(std::nullopt);
    }
    if (verb == "candidates") {
        // V8: the crystals laid out on the cloth now; candidate <n> [twice]: as a click on one
        std::string list;
        for (const auto &candidate : _crystalCandidates) {
            list += candidate.tag + (candidate.colour ? " (colour)" : "") + ", ";
        }
        return "candidates page " + std::to_string(_candidatePage + 1) + ": " + list;
    }
    if (verb == "candidate") {
        click(kCandidatePick - static_cast<int>(number(1)), glm::vec3(0.0f), text(2) == "twice");
        return told(std::nullopt);
    }
    if (verb == "mount") {
        // V8: mount 1|2|colour [twice] | mount cell|lens|emitter: as a click on that internal
        const std::string which = text(1);
        const int role = which == "1" ? kRoleCrystalOne : which == "2" ? kRoleCrystalTwo : which == "cell" ? kRoleCell : which == "lens" ? kRoleLens
                         : which == "emitter" ? kRoleEmitter : -1;
        if (role >= 0) {
            click(kRolePick - role, glm::vec3(0.0f), text(2) == "twice");
        } else {
            _activeCrystalMount = -1;
        }
        return told(std::nullopt);
    }
    if (verb == "candidatepage") {
        _candidatePage = std::max(0, _candidatePage + static_cast<int>(number(1)));
        return told(std::nullopt);
    }
    if (verb == "escape") {
        // V7I: as the Escape key: the same step back, the camera travelling as it does
        stepBack();
        return told(std::nullopt);
    }
    if (verb == "back") {
        // back: as Escape does (V7I: the same step, from wherever); back <piece>: that piece put back
        if (args.size() < 2) {
            stepBack();
            _view = _viewTo;
            _viewTravelled = 1.0f;
            return told(std::nullopt);
        }
        return told(putBack(pieceOf(1)));
    }
    if (verb == "clickhilt" || verb == "clickpart") {
        // As the mouse would: a click on the hilt on the fixture; inspecting, on its n-th component from the emitter.
        std::optional<glm::vec3> point;
        if (verb == "clickhilt") {
            const glm::vec3 lifted = _previewNode && !_previewSolid ? (_originalNode ? glm::vec3(0.0f) : _tuning.holoOffset) : glm::vec3(0.0f);
            point = fixtureStart() + lifted + glm::vec3(hiltLength() * 0.5f, 0.0f, 0.0f);
        } else {
            const auto parts = designParts();
            const int index = static_cast<int>(number(1));
            if (index >= 0 && index < static_cast<int>(parts.size())) {
                point = glm::vec3(parts[index].transform * glm::vec4(0.0f, 0.0f, lengthOf(parts[index].component) * 0.5f, 1.0f));
            } else if (parts.empty()) {
                // V4G: a design being prepared: its own parts on the fixture, from the emitter down.
                std::vector<const Piece *> fitted;
                for (const auto &piece : _pieces) {
                    if (piece.where == Piece::Where::Place || piece.where == Piece::Where::Joint) {
                        fitted.push_back(&piece);
                    }
                }
                std::sort(fitted.begin(), fitted.end(), [](const Piece *left, const Piece *right) { return left->position.x > right->position.x; });
                if (index >= 0 && index < static_cast<int>(fitted.size())) {
                    point = fitted[index]->position + fitted[index]->orientation * glm::vec3(0.0f, 0.0f, lengthOf(fitted[index]->component) * 0.5f);
                }
            }
        }
        const auto screen = point ? toScreen(*point) : std::nullopt;
        if (!screen) {
            return "failed: nothing to click there";
        }
        glm::vec3 onBench {0.0f};
        const int picked = pick(*screen, &onBench);
        click(picked, onBench, text(2) == "twice");
        _view = _viewTravelled < 1.0f ? _viewTo : _view;
        _viewTravelled = 1.0f;
        char at[64];
        std::snprintf(at, sizeof(at), "clicked %.0f %.0f, picked %d", screen->x, screen->y, picked);
        return std::string(at) + (inspecting() ? " inspecting" : "") + " selected " + std::to_string(_selected) + " | " + describe();
    }
    if (verb == "internalsview") {
        // As a click on the internals' cloth: their view, with their list; 0 goes back.
        if (text(1) == "0") {
            closeInternals();
        } else {
            openInternals();
        }
        _view = _viewTo;
        _viewTravelled = 1.0f;
        return told(std::nullopt);
    }
    if (verb == "clickcloth") {
        const auto screen = toScreen(_tuning.crystalPad + glm::vec3(0.09f, -0.08f, 0.0f));
        if (!screen) {
            return "failed: nothing to click there";
        }
        glm::vec3 onBench {0.0f};
        const int picked = pick(*screen, &onBench);
        click(picked, onBench, false);
        char at[64];
        std::snprintf(at, sizeof(at), "clicked %.0f %.0f, picked %d", screen->x, screen->y, picked);
        return std::string(at) + " | " + describe();
    }
    if (verb == "bringout") {
        _bringOut = text(1) != "0";
        return told(std::nullopt);
    }
    if (verb == "inspect") {
        enterInspection();
        _view = _viewTo;
        _viewTravelled = 1.0f;
        return told(std::nullopt);
    }
    if (verb == "view") {
        for (int view = 0; view < kViewCount; ++view) {
            if (text(1) == kViewNames[view]) {
                setView(view);
                _view = _viewTo;
                _viewTravelled = 1.0f;
                return told(std::nullopt);
            }
        }
        return "failed: views are overview, assembly, staging, storage, internals, hilt";
    }
    if (verb == "dev") {
        // V7I: dev 0|1: the bar's development controls hidden or shown, as its dev button does
        _showDevelopment = number(1) != 0.0f;
        return told(std::nullopt);
    }
    if (verb == "roles") {
        // V8D (dev): each piece of the mechanism as shown: its model, whether drawn, where, its size
        std::string out;
        for (int role = 0; role < static_cast<int>(_roleNodes.size()); ++role) {
            const auto &node = _roleNodes[role].node;
            char line[256];
            if (node) {
                const AABB box = node->aabb() * node->absoluteTransform();
                const glm::vec3 at(node->absoluteTransform()[3]);
                std::snprintf(line, sizeof(line), " | %d %s %s at %.3f %.3f %.3f size %.3f", role, _roleNodes[role].look.c_str(), node->isEnabled() ? "on" : "off",
                              at.x, at.y, at.z, glm::length(box.max() - box.min()));
            } else {
                std::snprintf(line, sizeof(line), " | %d none (%s)", role, genericModel(role).c_str());
            }
            out += line;
        }
        return out;
    }
    if (verb == "focuscrystal") {
        // V8E (dev): look close at a crystal lying on the cloth (the crystals' view): focuscrystal <tag>
        // [yaw pitch distance] (the artwork pipeline's captures, v8e/scripts/iterate.py)
        for (const auto &candidate : _crystalCandidates) {
            if (candidate.node && boost::iequals(candidate.tag, text(1))) {
                const AABB box = candidate.node->aabb() * candidate.node->absoluteTransform();
                _crystalFocus = (box.min() + box.max()) * 0.5f;
                _focusOverride = glm::vec3(number(2), number(3), number(4) > 0.0f ? number(4) : 0.06f);
                settleView();
                return told(std::nullopt);
            }
        }
        return std::string("no crystal ") + text(1) + " on the cloth";
    }
    if (verb == "focusrole") {
        // V8D (dev): look close at one piece of the mechanism in the internals view: focusrole <role>
        // [yaw pitch distance]; focusrole -1 lets go (the material benchmark's captures)
        const int role = static_cast<int>(number(1));
        if (role < 0 || role >= static_cast<int>(_roleNodes.size()) || !_roleNodes[role].node) {
            _crystalFocus.reset();
            _focusOverride.reset();
        } else {
            const AABB box = _roleNodes[role].node->aabb() * _roleNodes[role].node->absoluteTransform();
            _crystalFocus = (box.min() + box.max()) * 0.5f;
            _focusOverride = glm::vec3(number(2), number(3), number(4) > 0.0f ? number(4) : 0.12f);
        }
        settleView();
        return told(std::nullopt);
    }
    if (verb == "orbit") {
        orbit(number(1), number(2));
        return told(std::nullopt);
    }
    if (verb == "zoom") {
        zoom(number(1));
        return told(std::nullopt);
    }
    if (verb == "select") {
        select(pieceOf(1));
        return told(std::nullopt);
    }
    if (verb == "pick" || verb == "click") {
        // As the mouse would at a point of the screen: what is there, and for click, what a click there does.
        glm::vec3 onBench {0.0f};
        const int picked = pick(glm::vec2(number(1), number(2)), &onBench);
        if (verb == "click") {
            click(picked, onBench, text(3) == "twice");
        }
        const auto *under = piece(picked);
        char at[96];
        std::snprintf(at, sizeof(at), " at bench %.3f %.3f", onBench.x, onBench.y);
        return std::string(verb == "click" ? "clicked " : "picked ") + (picked == kStoragePick ? "storage" : under ? under->component + "#" + std::to_string(picked)
                                                             : picked <= kDrawerItemPick ? "tray item " + std::to_string(kDrawerItemPick - picked)
                                                             : picked <= kFittingPick && picked >= kFittingPickLast ? "fitting " + std::to_string(kFittingPick - picked) + (_selectedFitting >= 0 ? " (selected)" : "")
                                                             : "nothing") +
               at + " | " + describe();
    }
    if (verb == "choose") {
        return told(choose(text(1)));
    }
    if (verb == "begin") {
        std::optional<AssemblyMode> mode;
        if (text(1) == "full") {
            mode = AssemblyMode::Full;
        } else if (text(1) == "short") {
            mode = AssemblyMode::Short;
        } else if (text(1) == "ceremonial") {
            mode = AssemblyMode::Ceremonial;
        } else if (text(1) == "skip") {
            mode = AssemblyMode::Skip;
        }
        return told(beginConstruction(mode));
    }
    if (verb == "skip") {
        return told(skipAssembly());
    }
    if (verb == "stop") {
        stopAssembly();
        return told(std::nullopt);
    }
    if (verb == "assemblytime") {
        char line[320];
        const auto times = _assembly ? _assembly->times : assemblyTimes(AssemblyMode::Full);
        std::snprintf(line, sizeof(line),
                      "full %.2f s, short %.2f s, at %.2f s; %s: present %.2f open %.2f mechanism %.2f crystals %.2f (%d) insert %.2f exchange %.2f close %.2f emitter %.2f hold %.2f settle %.2f end %.2f",
                      assemblyDuration(AssemblyMode::Full), assemblyDuration(AssemblyMode::Short), _assembly ? _assembly->time : 0.0f, times.abbreviated ? "change" : "assembly",
                      times.present, times.open, times.mechanism, times.crystals, times.crystalCount, times.insert, times.exchange, times.close, times.emitter, times.hold, times.settle,
                      times.end);
        return line;
    }
    if (verb == "assemblyhold") {
        // Development: the assembly stays at its time, or goes on.
        _assemblyHeld = text(1) != "0";
        return told(std::nullopt);
    }
    if (verb == "assemblyseek") {
        // Development: the assembly at a time of its own, before its end; the camera there at once.
        if (!_assembly) {
            return "failed: nothing is being assembled";
        }
        _assembly->time = std::clamp(number(1), 0.0f, std::max(0.0f, _assembly->times.end - 0.001f));
        _assembly->cameraAt = -1;
        _assembly->settling = false;
        _assemblySnap = true;
        return told(std::nullopt);
    }
    if (verb == "internal") {
        // internal <slot> <template> | none | built
        const int slot = static_cast<int>(number(1));
        if (text(2) == "built") {
            return told(chooseInternal(slot, builtInternal(slot)));
        }
        return told(chooseInternal(slot, text(2) == "none" ? std::nullopt : std::optional<std::string>(text(2))));
    }
    if (verb == "internals") {
        std::string result;
        for (int role = 0; role < static_cast<int>(_roleNodes.size()); ++role) {
            const auto &shown = _roleNodes[role];
            result += std::string(kInternalRoles[role].name) + (role == kRoleCrystalTwo ? " 2" : "") + "=" + (shown.shown ? shown.look : std::string("-")) + ", ";
        }
        result += "| ";
        for (const auto &slot : internalSlots()) {
            result += std::to_string(slot.slot) + " " + slot.name + ": built " + builtInternal(slot.slot).value_or("-") + ", chosen " +
                      chosenInternal(slot.slot).value_or("-") + ", carried";
            for (const auto &candidate : internalCandidates(slot.slot)) {
                result += " " + candidate->tag() + "x" + std::to_string(candidate->stackSize());
            }
            result += "; ";
        }
        return result;
    }
    if (verb == "release") {
        return told(release(pieceOf(1)));
    }
    if (verb == "drawer") {
        // drawer last | all | <kind> | <kind's number> | fits <place> | close: the parts chest, opened on it
        const auto categories = drawerCategories();
        if (text(1) == "close" || text(1) == "-1") {
            closeChest();
        } else if (text(1) == "fits") {
            const int place = static_cast<int>(number(2));
            if (place < 0 || place >= static_cast<int>(_layout.structure().size())) {
                return told(std::string("no place ") + text(2));
            }
            openChest(_layout.structure()[place], place);
        } else {
            std::string category;
            for (int index = 0; index < static_cast<int>(categories.size()); ++index) {
                if (boost::iequals(text(1), categories[index]) || text(1) == std::to_string(index)) {
                    category = categories[index];
                }
            }
            if (text(1) == "all") {
                category = kChestEveryKind;
            }
            if (category.empty() && !text(1).empty() && text(1) != "last") {
                return told(std::string("the chest holds no ") + text(1));
            }
            openChest(category);
        }
        // As at once, for a script: the drawer out and the camera there.
        _chestOut = _chestOpen ? 1.0f : 0.0f;
        _view = _viewTo;
        _viewTravelled = 1.0f;
        return told(std::nullopt);
    }
    if (verb == "clickitem" || verb == "clickpiece" || verb == "clickdrawer" || verb == "clickplace") {
        // As the mouse would: a click at the screen point of a component in the open drawer, a
        // piece, a drawer's front or a place on the fixture, picked from there as any click is.
        const int index = static_cast<int>(number(1));
        std::optional<glm::vec3> point;
        if (verb == "clickitem" && _chestOpen && index >= 0 && index < static_cast<int>(_drawerItems.size())) {
            point = glm::vec3(drawerTransform() * glm::vec4(_drawerItems[index].position + glm::vec3(0.0f, 0.0f, _tuning.matLift), 1.0f));
        } else if (verb == "clickpiece") {
            if (const auto *found = resolve(text(1))) {
                const float half = found->category == kCrystal ? kCrystalLength * 0.5f : lengthOf(found->component) * 0.5f;
                point = found->position + found->orientation * glm::vec3(0.0f, 0.0f, half);
            }
        } else if (verb == "clickdrawer" && _chestDrawer && _chestDrawer->isEnabled()) {
            point = chestFront();
        } else if (verb == "clickplace") {
            std::vector<Slot> places;
            std::vector<std::vector<Slot>> joints;
            layOut(places, joints);
            if (index >= 0 && index < static_cast<int>(places.size())) {
                point = fixtureStart() + glm::vec3(places[index].start + places[index].length * 0.5f, 0.0f, 0.0f);
            }
        }
        const auto screen = point ? toScreen(*point) : std::nullopt;
        if (!screen) {
            return "failed: nothing to click there";
        }
        glm::vec3 onBench {0.0f};
        const int picked = pick(*screen, &onBench);
        click(picked, onBench, text(2) == "twice");
        char at[64];
        std::snprintf(at, sizeof(at), "clicked %.0f %.0f, picked %d", screen->x, screen->y, picked);
        return std::string(at) + " | " + describe();
    }
    if (verb == "layout") {
        return told(applyLayout(boost::to_lower_copy(text(1))));
    }
    if (verb == "clearance") {
        // V7H: the least gap under the hovering hilt at each suspension unit, millimetres, at its turn now
        char line[96];
        std::snprintf(line, sizeof(line), "clearance %.1f mm, %.1f mm (want %.1f)", _unitGap[0] * 1000.0f, _unitGap[1] * 1000.0f,
                      _tuning.hoverClearance * 1000.0f);
        return line;
    }
    if (verb == "presskey") {
        // 2026-12-02 (dev): presskey <a|d|w|s|q|e|left|right> [seconds]: the key as if pressed and held, through
        // ImGui's own input, so the bench's key bindings run as they do for a player
        static const std::pair<const char *, ImGuiKey> keys[] = {{"a", ImGuiKey_A}, {"d", ImGuiKey_D}, {"w", ImGuiKey_W}, {"s", ImGuiKey_S}, {"q", ImGuiKey_Q},
                                                                 {"e", ImGuiKey_E}, {"left", ImGuiKey_LeftArrow}, {"right", ImGuiKey_RightArrow}};
        for (const auto &[name, key] : keys) {
            if (boost::iequals(text(1), name)) {
                _pressKey = static_cast<int>(key);
                _pressFor = number(2) > 0.0f ? number(2) : 0.05f;
                _pressDown = false;
                return told(std::nullopt);
            }
        }
        return std::string("failed: no key ") + text(1);
    }
    if (verb == "turn") {
        // V7G: the whole hilt's turn about its axis, degrees: turn <degrees> [now]
        setHiltRoll(number(1), text(2) == "now");
        return told(std::nullopt);
    }
    if (verb == "rearrange") {
        // V7E, developers: the presentation editor without the mouse (on, off, select <n>, move <n> x y z,
        // save <name>, export <name>, load <name>, reset)
        if (!_editor) {
            return std::string("refused: no presentation editor (developer mode, built with REONE_LIGHTSABER_PRESENTATION_EDITOR)");
        }
        const std::string what = text(1);
        if (what == "on") {
            _editor->enter();
        } else if (what == "off") {
            _editor->leave();
        } else if (what == "select") {
            _editor->select(static_cast<int>(number(2)));
        } else if (what == "move") {
            _editor->beginChange();
            placeObject(static_cast<int>(number(2)), glm::vec3(number(3), number(4), number(5)));
            _editor->endChange();
        } else if (what == "save" || what == "export") {
            return "done: " + _editor->savePreset(text(2), what == "export");
        } else if (what == "load") {
            if (auto refused = _editor->loadPreset(text(2))) {
                return "refused: " + *refused;
            }
        } else if (what == "reset") {
            _editor->beginChange();
            resetPresentation(text(2));
            _editor->endChange();
            settleView();
        } else if (what == "hide") {
            _editor->setHidden(!_editor->hidden());
        } else if (what == "undo") {
            _editor->undo();
        } else {
            return std::string("rearrange on, off, select <n>, move <n> x y z, save <name>, export <name>, load <name>, reset [c3k|c3w|c3g|c3h], undo");
        }
        return told(std::nullopt);
    }
    if (verb == "scroll") {
        scrollTray(static_cast<int>(number(1)));
        _rowScroll = _rowTarget;
        return told(std::nullopt);
    }
    if (verb == "step") {
        return told(stepPart(static_cast<int>(number(1))));
    }
    if (verb == "page") {
        turnDrawerPage(static_cast<int>(number(1)));
        return told(std::nullopt);
    }
    if (verb == "selected") {
        // selected off | selected move: what the clicked fitting's panel does
        if (_selectedFitting < 0) {
            return told(std::string("no fitting on the hilt is selected"));
        }
        const int count = static_cast<int>(_layout.fittings().size());
        const int index = std::exchange(_selectedFitting, -1);
        if (text(1) == "off") {
            return told(index >= count ? _layout.clearGrip() : _layout.removeFitting(index));
        }
        if (text(1) == "move" && index < count) {
            _placing = index;
            _placingSpot.reset();
            return told(std::nullopt);
        }
        return told(std::string("selected off | selected move (an activator)"));
    }
    if (verb == "grip") {
        // grip <tag> [count] | grip count <n> | grip none
        if (text(1) == "none") {
            return told(_layout.clearGrip());
        }
        if (text(1) == "count") {
            return told(_layout.setGripCount(static_cast<int>(number(2))));
        }
        auto failure = choose(text(1));
        if (!failure && !text(2).empty()) {
            failure = _layout.setGripCount(static_cast<int>(number(2)));
        }
        return told(failure);
    }
    if (verb == "activator") {
        // activator <tag> [at <category> <mm along> <flat 0-11, or a turn in degrees>] | activator move <tag> <category> <mm> <same>
        // | activator off <tag> | activator none
        if (text(1) == "none") {
            return told(_layout.removeFitting(-1));
        }
        if (text(1) == "off") {
            const auto &fittings = _layout.fittings();
            for (int index = 0; index < static_cast<int>(fittings.size()); ++index) {
                if (fittings[index].component == boost::to_lower_copy(text(2))) {
                    return told(_layout.removeFitting(index));
                }
            }
            return told(std::string("no fitting ") + text(2) + " is on the hilt");
        }
        if (text(1) == "move") {
            return told(placeFittingOn(text(2), text(3), number(4), number(5)));
        }
        auto failure = choose(text(1));
        if (!failure && text(2) == "at") {
            failure = placeFittingOn(text(1), text(3), number(4), number(5));
        }
        return told(failure);
    }
    if (verb == "locate") {
        // Where things show on the screen, for driving the mouse: the drawers, the open one's components, the pieces.
        std::string result;
        auto at = [this, &result](const std::string &name, const glm::vec3 &point) {
            if (const auto screen = toScreen(point)) {
                char line[160];
                std::snprintf(line, sizeof(line), "%s %.0f %.0f; ", name.c_str(), screen->x, screen->y);
                result += line;
            }
        };
        if (_chestDrawer && _chestDrawer->isEnabled()) {
            at("chest", chestFront());
        }
        const glm::mat4 open = drawerTransform();
        for (int index = 0; index < static_cast<int>(_drawerItems.size()); ++index) {
            at("item" + std::to_string(index) + ":" + _drawerItems[index].component,
               glm::vec3(open * glm::vec4(_drawerItems[index].position + glm::vec3(0.0f, 0.0f, _tuning.matLift), 1.0f)));
        }
        for (const auto &piece : _pieces) {
            const float half = piece.category == kCrystal ? kCrystalLength * 0.5f : lengthOf(piece.component) * 0.5f;
            at("piece" + std::to_string(piece.id) + ":" + piece.component, piece.position + piece.orientation * glm::vec3(0.0f, 0.0f, half));
        }
        std::vector<Slot> places;
        std::vector<std::vector<Slot>> joints;
        layOut(places, joints);
        for (int place = 0; place < static_cast<int>(places.size()); ++place) {
            at("place" + std::to_string(place), fixtureStart() + glm::vec3(places[place].start + places[place].length * 0.5f, 0.0f, 0.0f));
        }
        // V7G: the internals' places, and the presentation's objects
        at("cloth", glm::vec3(_tuning.crystalPad.x, _tuning.crystalPad.y, 0.0f));
        if (_tuning.separateInternals) {
            at("mechanics", glm::vec3(_tuning.mechanicsAt.x, _tuning.mechanicsAt.y, 0.0f));
        }
        for (int object = 0; object < kPresentedCount; ++object) {
            at(std::string("object:") + presentedName(object), objectPosition(object) + glm::vec3(0.0f, 0.0f, object == kPresentHolocron ? 0.03f : 0.004f));
        }
        return result;
    }
    if (verb == "status") {
        return describe();
    }
    return "usage: new long|short | right|left | use <component> | stage <component> | back <piece> | install <piece> [joint] | out <piece> | crystal <tag> | "
           "confirm | finish | continue | discard | cancel | preview 0|1 | lit 0|1 | explode 0|1 | view <name> | orbit <yaw> <pitch> | zoom <steps> | select <piece> | dev 0|1 | escape | "
           "pick <x> <y> | click <x> <y> [twice] | storage | ledger <component> <count> | unlimited 0|1 | tune <name> <value> | savetuning | status "
           "(a piece is its number, or its component)";
}

// TUNING FILE

bool LightsaberWorkbench::loadTuning(const std::string &path) {
    std::ifstream file(path);
    if (!file) {
        return false;
    }
    auto fields = fieldsOf(_tuning);
    for (std::string line; std::getline(file, line);) {
        const auto equals = line.find('=');
        if (equals == std::string::npos || boost::starts_with(boost::trim_copy(line), "#")) {
            continue;
        }
        const auto name = boost::trim_copy(line.substr(0, equals));
        const auto value = boost::trim_copy(line.substr(equals + 1));
        for (auto &field : fields) {
            if (field.name == name) {
                setField(field, value);
            }
        }
    }
    return true;
}

void LightsaberWorkbench::saveTuning(const std::string &path) const {
    std::ofstream file(path);
    file << "# Lightsaber workbench prototype tuning. Bench frame: metres, +X right, +Y away, +Z up; angles in degrees.\n";
    auto tuning = _tuning;
    for (const auto &field : fieldsOf(tuning)) {
        file << field.name << " = " << valueOf(field) << "\n";
    }
}

// LAYOUT ON THE BENCH

float LightsaberWorkbench::lengthOf(const std::string &component) const {
    const auto known = _lengths.find(component);
    if (known != _lengths.end()) {
        return known->second;
    }
    float length = kUnknownLength;
    const auto drawn = lightsaberPartModel(component, _game.services().resource.twoDas.get(kLightsaberSizesTable).get());
    if (auto model = drawn ? _game.services().resource.models.get(*drawn) : nullptr) {
        if (auto top = model->getNodeByName("top")) {
            length = top->absoluteTransform()[3].z;
        } else {
            length = model->aabb().max().z - model->aabb().min().z;
        }
    }
    _lengths[component] = length;
    return length;
}

float LightsaberWorkbench::extentOf(const std::string &component) const {
    const auto drawn = lightsaberPartModel(component, _game.services().resource.twoDas.get(kLightsaberSizesTable).get());
    if (auto model = drawn ? _game.services().resource.models.get(*drawn) : nullptr) {
        return model->aabb().max().z - model->aabb().min().z;
    }
    return lengthOf(component);
}

// From the pommel end: each place's part, then the adapters of the joint
// above it from the lowest up, a gap between any two while spread apart.
void LightsaberWorkbench::layOut(std::vector<Slot> &places, std::vector<std::vector<Slot>> &joints, bool closed) const {
    const auto &parts = _layout.parts();
    const auto &made = _layout.joints();
    // V4G: the provisional hilt is fitted together, closed up.
    const float gap = !closed && !_tuning.loosePreparation && _exploded && !_preview && !inspecting() && !showsBuilt() ? _tuning.explodeGap : 0.0f;
    places.assign(parts.size(), Slot());
    joints.assign(made.size(), {});
    float along = 0.0f;
    for (int place = static_cast<int>(parts.size()) - 1; place >= 0; --place) {
        const float length = parts[place].empty() ? _tuning.emptyPlaceLength : lengthOf(parts[place]);
        places[place] = Slot {along, length};
        along += length;
        if (place == 0) {
            break;
        }
        const auto &joint = made[place - 1].adapters;
        joints[place - 1].assign(joint.size(), Slot());
        for (int order = static_cast<int>(joint.size()) - 1; order >= 0; --order) {
            along += gap;
            const float adapterLength = lengthOf(joint[order]);
            joints[place - 1][order] = Slot {along, adapterLength};
            along += adapterLength;
        }
        along += gap;
    }
}

glm::vec3 LightsaberWorkbench::traySlotPosition(int slot) const {
    const int columns = std::max(1, _tuning.trayColumns);
    return _tuning.trayOrigin + glm::vec3((slot % columns) * _tuning.traySpacingX, (slot / columns) * _tuning.traySpacingY, 0.0f);
}

void LightsaberWorkbench::restOf(const Piece &piece, const std::vector<Slot> &places, const std::vector<std::vector<Slot>> &joints,
                                 glm::vec3 &position, glm::quat &orientation) const {
    const glm::vec3 axis(1.0f, 0.0f, 0.0f);
    orientation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    // V4B: an adapter made to measure hangs from the end of the loose part above it.
    if (const auto *carrier = carrierOf(piece)) {
        const auto rests = matLayout();
        const auto rest = rests.find(carrier->id);
        if (rest != rests.end()) {
            position = rest->second.first;
            orientation = rest->second.second;
        }
        // From the end of its part: hung below it, those before it in the joint and itself; stood on it, those after it.
        const bool hangs = carrier->index == piece.index;
        float offset = hangs ? 0.0f : lengthOf(carrier->component);
        for (const auto &other : _pieces) {
            if (other.index != piece.index || carrierOf(other) != carrier) {
                continue;
            }
            if (hangs && other.order <= piece.order) {
                offset -= lengthOf(other.component);
            } else if (!hangs && other.order > piece.order) {
                offset += lengthOf(other.component);
            }
        }
        position += orientation * glm::vec3(0.0f, 0.0f, offset);
        return;
    }
    // V4D: what was chosen, and what was brought out to compare, lie on the mat, each where the
    // mat's layout has it; the colour crystal on the internals' cloth, as its shape comes to rest.
    if (isCandidate(piece) || (liesLoose(piece) && (piece.where == Piece::Where::Place || piece.where == Piece::Where::Joint))) {
        const auto rests = matLayout();
        const auto rest = rests.find(piece.id);
        if (rest != rests.end()) {
            position = rest->second.first;
            orientation = rest->second.second;
            return;
        }
    }
    if (liesLoose(piece) && (piece.where == Piece::Where::Mount || piece.where == Piece::Where::Pad)) {
        const glm::quat askew = glm::angleAxis(glm::radians(kColourCrystalYaw + (_tuning.separateInternals ? clothTurn() : 0.0f)), glm::vec3(0.0f, 0.0f, 1.0f));
        position = _tuning.separateInternals ? onCloth(kSeparateColourSpot) : _tuning.crystalPad + kColourCrystalSpot;
        orientation = askew;
        const auto look = crystalLook(piece.component);
        if (look.lies) {
            orientation = askew * alongFixture();
            position += glm::vec3(0.0f, 0.0f, look.rest > 0.0f ? look.rest : kCrystalLying);
        }
        return;
    }
    switch (piece.where) {
    case Piece::Where::Tray:
        position = traySlotPosition(piece.index);
        break;
    case Piece::Where::Place:
        position = fixtureStart() + axis * (piece.index < static_cast<int>(places.size()) ? places[piece.index].start : 0.0f);
        // V7G: turned with the whole hilt about its axis (the axis is the fixture's +X through its start)
        orientation = hiltRollTurn() * alongFixture();
        break;
    case Piece::Where::Joint: {
        float start = 0.0f;
        if (piece.index < static_cast<int>(joints.size()) && piece.order < static_cast<int>(joints[piece.index].size())) {
            start = joints[piece.index][piece.order].start;
        }
        position = fixtureStart() + axis * start;
        orientation = hiltRollTurn() * alongFixture();
        break;
    }
    case Piece::Where::Pad:
        position = _tuning.crystalPad + (piece.fromLightsaber ? glm::vec3(kOwnCrystalAside, 0.0f, 0.0f) : glm::vec3(0.0f));
        break;
    case Piece::Where::Mount: {
        // Above the chamber, or the middle of the hilt when the form has none.
        const auto &structure = _layout.structure();
        const auto chamber = std::find(structure.begin(), structure.end(), "chamber");
        float middle = 0.0f;
        if (chamber != structure.end()) {
            const auto &slot = places[chamber - structure.begin()];
            middle = slot.start + slot.length * 0.5f;
        } else if (!places.empty()) {
            middle = (places.front().start + places.front().length) * 0.5f;
        }
        // Laid loose in front of the fixture, where it will sit along the hilt.
        position = fixtureStart() + axis * (middle - kCrystalLength * 0.5f) +
                   glm::vec3(0.0f, -_tuning.internalsRowOffset, _tuning.internalsRowHeight - fixtureStart().z);
        orientation = alongFixture();
        break;
    }
    }
}

// SCENE

glm::vec3 LightsaberWorkbench::cameraPosition(const View &view) const {
    const float yaw = glm::radians(view.yaw);
    const float pitch = glm::radians(view.pitch);
    return view.focus + view.distance * glm::vec3(std::sin(yaw) * std::cos(pitch), -std::cos(yaw) * std::cos(pitch), std::sin(pitch));
}

void LightsaberWorkbench::buildScene() {
    auto &services = _game.services();
    auto &graphs = services.scene.graphs;
    graphs.reset(kScene);
    auto &graph = graphs.get(kScene);
    graph.clear();
    auto &models = services.resource.models;
    if (auto model = models.get(kBenchModel)) {
        _bench = graph.newModel(model, ModelUsage::GUI);
        graph.addRoot(_bench);
    }
    if (auto model = models.get(kStorageModel)) {
        _storage = graph.newModel(model, ModelUsage::GUI);
        graph.addRoot(_storage);
    }
    if (auto model = models.get(kMatModel)) {
        _mat = graph.newModel(model, ModelUsage::GUI);
        graph.addRoot(_mat);
    }
    if (auto model = models.get(kCradleModel)) {
        _cradle = graph.newModel(model, ModelUsage::GUI);
        graph.addRoot(_cradle);
    }
    if (auto model = models.get(kSupportModel)) {
        for (auto &support : _supports) {
            support = graph.newModel(model, ModelUsage::GUI);
            graph.addRoot(support);
        }
    }
    if (auto model = models.get(kClothModel)) {
        _cloth = graph.newModel(model, ModelUsage::GUI);
        graph.addRoot(_cloth);
    }
    if (auto model = models.get(kChestModel)) {
        _chest = graph.newModel(model, ModelUsage::GUI);
        graph.addRoot(_chest);
    }
    if (auto model = models.get(kChestDrawerModel)) {
        _chestDrawer = graph.newModel(model, ModelUsage::GUI);
        graph.addRoot(_chestDrawer);
    }
    if (auto model = models.get(kStripModel)) {
        _strip = graph.newModel(model, ModelUsage::GUI);
        graph.addRoot(_strip);
    }
    if (auto model = models.get(kStationModel)) {
        _station = graph.newModel(model, ModelUsage::GUI);
        graph.addRoot(_station);
    }
    if (auto model = models.get(kStation2Model)) {
        _station2 = graph.newModel(model, ModelUsage::GUI);
        graph.addRoot(_station2);
    }
    if (auto model = models.get(kChannelModel)) {
        _channel = graph.newModel(model, ModelUsage::GUI);
        graph.addRoot(_channel);
    }
    if (auto model = models.get(kRackModel)) {
        _rack = graph.newModel(model, ModelUsage::GUI);
        graph.addRoot(_rack);
    }
    if (auto model = models.get(kSupport2Model)) {
        for (auto &support : _supports2) {
            support = graph.newModel(model, ModelUsage::GUI);
            graph.addRoot(support);
        }
    }
    if (auto model = models.get(kClampModel)) {
        for (auto &clamp : _clamps) {
            clamp = graph.newModel(model, ModelUsage::GUI);
            graph.addRoot(clamp);
        }
    }
    if (auto model = models.get(kBenchDimModel)) {
        _benchDim = graph.newModel(model, ModelUsage::GUI);
        graph.addRoot(_benchDim);
    }
    auto add = [this](const char *name) { return addModel(name); };
    // V7F: the environment sets and K1's room are loaded when shown (ensureEnvironment), not all at once
    _shadows.clear();
    for (int index = 0; index < kShadowCount; ++index) {
        auto shadow = add("lsp_en2_shadow");
        if (!shadow) {
            shadow = add(kEncShadowModel);
        }
        if (shadow) {
            // a contact shadow darkens what lies beneath it: no depth written before it is blended
            shadow->setBlendedDepth(false);
            _shadows.push_back(shadow);
        }
    }
    if (auto model = models.get(kStation3Model)) {
        _station3 = graph.newModel(model, ModelUsage::GUI);
        graph.addRoot(_station3);
    }
    if (auto model = models.get(kCoverModel)) {
        _cover = graph.newModel(model, ModelUsage::GUI);
        graph.addRoot(_cover);
    }
    _drawerItems.clear();
    _drawerKey.clear();
    _originalNode.reset();
    _originalKey.clear();
    _camera = graph.newCamera();
    graph.setActiveCamera(_camera.get());
    _rings.clear();
    _internals.clear();
    _previewNode.reset();
    _previewKey.clear();
    for (auto &piece : _pieces) {
        piece.node.reset();
        piece.placed = false;
    }
    gatherLights();
    _sceneBuilt = true;
}

void LightsaberWorkbench::dropScene() {
    if (!_sceneBuilt) {
        return;
    }
    auto &graph = _game.services().scene.graphs.get(kScene);
    _presentedLights.clear();
    graph.clear();
    _bench.reset();
    _storage.reset();
    _mat.reset();
    _cradle.reset();
    _supports = {};
    _cloth.reset();
    _chest.reset();
    _chestDrawer.reset();
    _strip.reset();
    _station.reset();
    _station2.reset();
    _channel.reset();
    _rack.reset();
    _supports2 = {};
    _station3.reset();
    _benchDim.reset();
    _envSets = {};
    _hostRoom.reset();
    _hostLooked = false;
    _shadows.clear();
    _cover.reset();
    _clamps = {};
    _drawerItems.clear();
    _drawerKey.clear();
    _originalNode.reset();
    _originalKey.clear();
    _camera.reset();
    _rings.clear();
    _internals.clear();
    _fittingsShown.clear();
    _selectedFitting = -1;
    _hoveredFitting = -1;
    _placing = -1;
    _placingSpot.reset();
    _previewNode.reset();
    _previewItem.reset();
    _previewKey.clear();
    _roleNodes.clear();
    _texture = nullptr;
    for (auto &piece : _pieces) {
        piece.node.reset();
    }
    _sceneBuilt = false;
}

void LightsaberWorkbench::placeCamera() {
    if (!_camera || _size.x <= 0 || _size.y <= 0) {
        return;
    }
    const float aspect = _size.x / static_cast<float>(_size.y);
    // the field of view travels with the view: one workspace looked at, not one picture cut to another
    const float fieldOfViewTo = fieldOfViewOf(_viewName);
    const float fieldOfView = _fovFrom > 0.0f ? glm::mix(_fovFrom, fieldOfViewTo, eased(_viewTravelled)) : fieldOfViewTo;
    _fov = fieldOfView;
    _shift = glm::mix(_shiftFrom, _shiftTo, eased(_viewTravelled));
    // V8: a view as close as a crystal's (under 20 cm) is cut by the near plane no more than inspection is
    _camera->setPerspectiveProjection(glm::radians(fieldOfView), aspect, inspecting() || _view.distance < 0.2f ? kInspectNear : kNear, kFar, _shift);
    // The camera and what it looks at move right together, so that the picture moves left.
    const glm::vec3 position = cameraPosition(_view);
    const glm::vec3 right = glm::normalize(glm::cross(_view.focus - position, glm::vec3(0.0f, 0.0f, 1.0f)));
    const float screenShift = inspecting() || _assembly ? 0.0f : _tuning.loosePreparation ? _tuning.prepareScreenShift : _tuning.screenShift;
    const glm::vec3 shift = right * (_view.distance * std::tan(glm::radians(fieldOfView) * 0.5f) * aspect * screenShift);
    _camera->setLocalTransform(glm::inverse(glm::lookAt(position + shift, _view.focus + shift, glm::vec3(0.0f, 0.0f, 1.0f))));
}

// The lightsaber as the work would make it, drawn as the game draws it, laid
// on the fixture where its components were: its pommel end on the fixture's
// origin, its blade along the fixture.
void LightsaberWorkbench::placeOnFixture(ModelSceneNode &node, int components, const glm::vec3 &offset) const {
    node.setLocalTransform(fixturePlacement(node.model(), components, offset));
}

// EXPERIMENT (V2): while changes to a built lightsaber are prepared, it lies
// on the fixture as it is, whole and untouched, until they are applied.
void LightsaberWorkbench::refreshOriginal() {
    auto &graph = _game.services().scene.graphs.get(kScene);
    const auto &lightsaber = _layout.lightsaber();
    // V4G: no second lightsaber: while changes are prepared the fixture shows the proposed parts themselves.
    const bool wanted = false;
    const auto *construction = wanted ? &*lightsaber->lightsaberConstruction() : nullptr;
    std::string key;
    if (construction) {
        key = construction->identity + ":" + construction->crystal;
        for (const auto &part : construction->parts) {
            key += "," + part.component;
        }
    }
    if (key != _originalKey) {
        if (_originalNode) {
            graph.removeRoot(*_originalNode);
            _originalNode.reset();
        }
        _originalKey = key;
        if (construction) {
            if (auto model = lightsaber->model()) {
                _originalNode = graph.newModel(model, ModelUsage::GUI);
                graph.addRoot(_originalNode);
                _originalNode->playAnimation("off", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
            }
        }
    }
    if (_originalNode && construction) {
        placeOnFixture(*_originalNode, static_cast<int>(construction->parts.size()), glm::vec3(0.0f));
        _originalNode->setHiliteColor(_hoveredHilt && !_assembly ? std::optional<glm::vec3>(glm::vec3(1.2f, 1.17f, 1.08f)) : std::nullopt);
    }
}

void LightsaberWorkbench::refreshPreview() {
    auto &graph = _game.services().scene.graphs.get(kScene);
    // V1: drawn whole while built or previewed. V2: also, while preparing, as
    // a hologram over the fixture; and whole, alone, while inspected.
    const bool loose = _tuning.loosePreparation;
    // V4G: no ghost. The lightsaber as built is drawn whole; a design being prepared is its own parts on the fixture.
    const bool solid = showsAssembled();
    const bool wanted = solid && (!loose || !_layout.components().empty());
    const bool lit = solid && _lit && !(inspecting() && _tuning.inspectUnlit);
    std::string key;
    if (wanted) {
        key = std::string(lit ? "lit" : "unlit");
        for (const auto &component : _layout.components()) {
            key += "," + component;
        }
        for (const auto &piece : _pieces) {
            if (piece.where == Piece::Where::Mount) {
                key += "," + piece.component;
            }
        }
    }
    if (key != _previewKey) {
        if (_previewNode) {
            graph.removeRoot(*_previewNode);
            _previewNode.reset();
        }
        _previewItem.reset();
        _previewKey = key;
        if (wanted) {
            _previewItem = loose ? _layout.designPreview() : _layout.preview();
            auto model = _previewItem ? _previewItem->model() : nullptr;
            if (model) {
                _previewNode = graph.newModel(model, ModelUsage::GUI);
                graph.addRoot(_previewNode);
                _previewNode->playAnimation(lit ? "powered" : "off", nullptr, AnimationProperties::fromFlags(AnimationFlags::loop));
            }
        }
    }
    _previewSolid = solid;
    if (!_previewNode) {
        return;
    }
    // V4D: the design lies where the hilt will, held by the supports: the fixture's start is its
    // pommel end already, by its own length. Only while the lightsaber as built is in the cradle
    // does the design float clear of it.
    const glm::vec3 offset = solid ? glm::vec3(0.0f) : _originalNode ? _tuning.holoBeside : _tuning.holoOffset;
    placeOnFixture(*_previewNode, static_cast<int>(_layout.components().size()), offset);
    _previewNode->setFadeAlpha(solid ? 1.0f : _tuning.holoAlpha);
    // Pointed at, it answers: a click goes to look at it.
    const bool pointed = _hoveredHilt && !inspecting() && !_assembly;
    _previewNode->setHiliteColor(solid ? (pointed ? std::optional<glm::vec3>(glm::vec3(1.2f, 1.17f, 1.08f)) : std::nullopt)
                                       : std::optional<glm::vec3>(_tuning.holoTint * (pointed ? 1.35f : 1.0f)));
}

// 2026-11-29: the parts chest. Its drawer slides out when it is opened and shows a page of what
// its tabs choose, each in a compartment, as many as storage can give; shut, it shows nothing.
void LightsaberWorkbench::syncDrawers(float dt) {
    auto &services = _game.services();
    auto &graph = services.scene.graphs.get(kScene);
    const bool shown = _tuning.loosePreparation;
    const float step = _tuning.drawerTime > 0.0f ? dt / _tuning.drawerTime : 1.0f;
    const float target = _chestOpen ? 1.0f : 0.0f;
    _chestOut = target > _chestOut ? std::min(target, _chestOut + step) : std::max(target, _chestOut - step);
    const auto hilite = _hoveredChest && !_chestOpen ? std::optional<glm::vec3>(glm::vec3(1.25f, 1.2f, 1.1f)) : std::nullopt;
    const bool cased = _tuning.trayStyle == 0;
    if (_chest) {
        _chest->setEnabled(shown && cased);
        _chest->setLocalTransform(glm::translate(glm::mat4(1.0f), _tuning.chestPosition));
        _chest->setHiliteColor(hilite);
    }
    if (_channel) {
        // C1-C3: the continuous channel tray, out of the platform; shut, it is not seen.
        _channel->setEnabled(shown && _tuning.trayStyle == 2 && _chestOut > 0.0f);
        _channel->setLocalTransform(drawerTransform() * glm::scale(glm::mat4(1.0f), glm::vec3(_tuning.trayScaleX, _tuning.trayScaleY, 1.0f)));
    }
    if (_rack) {
        _rack->setEnabled(shown && _tuning.trayStyle == 3 && _chestOut > 0.0f);
        _rack->setLocalTransform(drawerTransform() * glm::scale(glm::mat4(1.0f), glm::vec3(_tuning.trayScaleX, _tuning.trayScaleY, 1.0f)));
    }
    const int current = envSet();
    const bool enclave = current >= 0;
    if (_bench && _benchDim) {
        // C3 refined: the dimmer room's bench in place of the bench; V7: neither in the Enclave
        _bench->setEnabled(!_tuning.dimRoom && !enclave);
        _benchDim->setEnabled(_tuning.dimRoom && !enclave);
    } else if (_benchDim) {
        _benchDim->setEnabled(false);
    }
    const glm::mat4 atFixture = glm::translate(glm::mat4(1.0f), glm::vec3(_tuning.fixtureOrigin.x, _tuning.fixtureOrigin.y, 0.0f));
    const bool hosted = _tuning.environment >= 3 && _hostRoom && _hostRoomFits;
    if (_hostRoom) {
        // the K1 room placed so that its spot for the bench is at the bench's origin
        _hostRoom->setEnabled(hosted);
        _hostRoom->setLocalTransform(glm::toMat4(glm::angleAxis(glm::radians(-_tuning.hostYaw), glm::vec3(0.0f, 0.0f, 1.0f))) *
                                     glm::translate(glm::mat4(1.0f), -_tuning.hostAt));
    }
    const glm::vec3 coverAt = glm::vec3(_tuning.fixtureOrigin.x, _tuning.fixtureOrigin.y, 0.0f) + _tuning.coverAt +
                              glm::vec3(0.0f, _tuning.coverTravel * eased(_chestOut), -_tuning.coverDrop * eased(_chestOut));
    // V7E: each object as the presentation dresses it (none by default), from the set it chooses
    const auto &dress = _presentation.dress;
    auto lying = [&dress](int object, const glm::vec3 &anchor) {
        return anchorTransform(anchor) * glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, dress[object].lift)) *
               glm::scale(glm::mat4(1.0f), dress[object].scale);
    };
    for (int index = 0; index < static_cast<int>(_envSets.size()); ++index) {
        auto &set = _envSets[index];
        const bool on = index == current;
        if (set.room) {
            set.room->setEnabled(on && !hosted);
        }
        if (set.table) {
            set.table->setEnabled(index == setFor(kPresentTable) && dress[kPresentTable].visible);
        }
        if (set.props) {
            set.props->setEnabled(on);
        }
        if (set.lamp) {
            set.lamp->setEnabled(index == setFor(kPresentTaskLight) && dress[kPresentTaskLight].visible);
            set.lamp->setLocalTransform(glm::translate(glm::mat4(1.0f), _tuning.lampAt) *
                                        glm::rotate(glm::mat4(1.0f), glm::radians(dress[kPresentTaskLight].yaw), glm::vec3(0.0f, 0.0f, 1.0f)) *
                                        glm::scale(glm::mat4(1.0f), dress[kPresentTaskLight].scale));
        }
        if (set.book) {
            set.book->setEnabled(on && dress[kPresentManuscript].visible);
            set.book->setLocalTransform(lying(kPresentManuscript, _tuning.bookAt));
        }
        if (set.holocron) {
            set.holocron->setEnabled(on && dress[kPresentHolocron].visible);
            set.holocron->setLocalTransform(lying(kPresentHolocron, _tuning.holocronAt));
        }
        if (set.tools) {
            set.tools->setEnabled(on && dress[kPresentInstruments].visible);
            set.tools->setLocalTransform(lying(kPresentInstruments, _tuning.toolsAt));
        }
        if (set.station) {
            // the station's footprint (x, y) is a preview: the table's cut is not made with it
            set.station->setEnabled(index == setFor(kPresentStation) && shown && _tuning.stationStyle == 4 && dress[kPresentStation].visible);
            set.station->setLocalTransform(glm::translate(atFixture, _presentation.stationOffset) *
                                           glm::scale(glm::mat4(1.0f), glm::vec3(dress[kPresentStation].scale.x, dress[kPresentStation].scale.y, 1.0f)));
        }
        if (set.cover) {
            set.cover->setEnabled(index == setFor(kPresentChannel) && shown && _tuning.coverTravel > 0.0f && dress[kPresentChannel].visible);
            set.cover->setLocalTransform(glm::translate(glm::mat4(1.0f), coverAt) *
                                         glm::scale(glm::mat4(1.0f), glm::vec3(dress[kPresentChannel].scale.x, dress[kPresentChannel].scale.y, 1.0f)));
        }
        if (set.cloth) {
            set.cloth->setEnabled(index == setFor(kPresentCloth) && _tuning.loosePreparation && dress[kPresentCloth].visible);
            set.cloth->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(_tuning.crystalPad.x, _tuning.crystalPad.y, 0.0f)) *
                                         glm::rotate(glm::mat4(1.0f), glm::radians(clothTurn()), glm::vec3(0.0f, 0.0f, 1.0f)));
        }
        for (int tool = 0; tool < 4; ++tool) {
            if (set.toolset[tool]) {
                set.toolset[tool]->setEnabled(on && dress[kPresentToolA + tool].visible);
                set.toolset[tool]->setLocalTransform(lying(kPresentToolA + tool, _tuning.toolAt[tool]));
            }
        }
    }
    if (_station3) {
        _station3->setEnabled(shown && _tuning.stationStyle == 3);
        _station3->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(_tuning.fixtureOrigin.x, _tuning.fixtureOrigin.y, 0.0f)));
    }
    if (_cover) {
        // the channel's cover slides back into the plate as the channel opens
        _cover->setEnabled(shown && _tuning.coverTravel > 0.0f && !enclave);
        _cover->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(_tuning.fixtureOrigin.x, _tuning.fixtureOrigin.y, 0.0f) + _tuning.coverAt +
                                                                      glm::vec3(0.0f, _tuning.coverTravel * eased(_chestOut), -_tuning.coverDrop * eased(_chestOut))));
    }
    if (_station2) {
        _station2->setEnabled(shown && _tuning.stationStyle == 2);
        _station2->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(_tuning.fixtureOrigin.x, _tuning.fixtureOrigin.y, 0.0f)));
    }
    if (_strip) {
        // V6 prototypes B and C: the long tray slides out from under the cradle; shut, it is not seen.
        _strip->setEnabled(shown && _tuning.trayStyle == 1 && _chestOut > 0.0f);
        _strip->setLocalTransform(drawerTransform() * glm::scale(glm::mat4(1.0f), glm::vec3(_tuning.trayScaleX, _tuning.trayScaleY, 1.0f)));
    }
    if (_station) {
        _station->setEnabled(shown && _tuning.showStation);
        _station->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(_tuning.fixtureOrigin.x, _tuning.fixtureOrigin.y, 0.0f)));
    }
    if (_tuning.drawerScroll) {
        const float glide = std::min(1.0f, dt * 14.0f);
        _rowScroll += (_rowTarget - _rowScroll) * glide;
        if (std::abs(_rowTarget - _rowScroll) < 0.001f) {
            _rowScroll = _rowTarget;
        }
    }
    if (_chestDrawer) {
        // V6: the lid, its origin on its hinge, turns over towards the player as the case opens.
        _chestDrawer->setEnabled(shown && cased);
        _chestDrawer->setLocalTransform(glm::translate(glm::mat4(1.0f), _tuning.chestPosition + _tuning.chestLidHinge) *
                                        glm::toMat4(glm::angleAxis(glm::radians(_tuning.chestLidOpen) * eased(_chestOut), glm::vec3(1.0f, 0.0f, 0.0f))));
        _chestDrawer->setHiliteColor(hilite);
    }
    // The page shown while the drawer is out; what it held stays in it as it slides shut.
    std::vector<std::string> page;
    std::string key;
    if (_chestOpen && shown) {
        page = _tuning.drawerScroll ? chestContents() : drawerPage();
        key = _chestCategory + ":" + std::to_string(_chestFits) + ":" + std::to_string(_drawerPage) + ":" + std::to_string(_tuning.drawerColumns) + "x" +
              std::to_string(_tuning.drawerRows);
        for (const auto &component : page) {
            key += "," + component;
        }
    } else if (_chestOut > 0.0f && shown) {
        key = _drawerKey;
    }
    if (key != _drawerKey) {
        for (auto &item : _drawerItems) {
            if (item.node) {
                graph.removeRoot(*item.node);
            }
            if (item.liner) {
                graph.removeRoot(*item.liner);
            }
        }
        _drawerItems.clear();
        _drawerKey = key;
        _hoveredDrawerItem = -1;
        auto sizes = services.resource.twoDas.get(kLightsaberSizesTable);
        auto liner = services.resource.models.get(kLinerModel);
        for (const auto &component : page) {
            DrawerItem item;
            item.component = component;
            item.category = _layout.categoryOf(component);
            item.length = lengthOf(component);
            if (const auto drawn = lightsaberPartModel(component, sizes.get())) {
                if (auto model = services.resource.models.get(*drawn)) {
                    item.node = graph.newModel(model, ModelUsage::GUI);
                    graph.addRoot(item.node);
                }
            }
            if (liner) {
                item.liner = graph.newModel(liner, ModelUsage::GUI);
                graph.addRoot(item.liner);
            }
            _drawerItems.push_back(std::move(item));
        }
    }
    const DrawerGrid grid = drawerGrid();
    const int columns = grid.columns;
    // As many rows as the page fills, about the drawer's middle.
    const int rows = std::max(1, std::min(grid.rows, (static_cast<int>(_drawerItems.size()) + columns - 1) / columns));
    const glm::mat4 tray = drawerTransform();
    for (int index = 0; index < static_cast<int>(_drawerItems.size()); ++index) {
        auto &item = _drawerItems[index];
        if (_tuning.drawerScroll) {
            // V6 prototypes: one row (C2: one column), gliding along; only what is over the tray is shown
            const float slot = static_cast<float>(index) - _rowScroll;
            const int window = trayWindow();
            item.position = columns > 1 ? glm::vec3((slot - (window - 1) * 0.5f) * grid.spacingX, 0.0f, 0.0f)
                                        : glm::vec3(0.0f, ((window - 1) * 0.5f - slot) * grid.spacingY, 0.0f);
            const bool over = slot > -0.5f && slot < static_cast<float>(window) - 0.5f;
            if (item.node) {
                item.node->setEnabled(over);
            }
            if (item.liner) {
                item.liner->setEnabled(over);
            }
        } else {
            if (item.node) {
                item.node->setEnabled(true);
            }
            if (item.liner) {
                item.liner->setEnabled(true);
            }
        }
        if (!_tuning.drawerScroll) {
        // Row by row from the back left, each compartment's middle.
        const int column = index % columns;
        const int row = index / columns;
        item.position = glm::vec3((column - (columns - 1) * 0.5f) * grid.spacingX, ((rows - 1) * 0.5f - row) * grid.spacingY, 0.0f);
        }
        if (item.liner && !_tuning.showLiners) {
            item.liner->setEnabled(false);
        }
        if (item.liner) {
            item.liner->setLocalTransform(tray * glm::translate(glm::mat4(1.0f), item.position) *
                                          glm::scale(glm::mat4(1.0f), glm::vec3(grid.spacingX * 0.9f, grid.spacingY * 0.9f, 1.0f)));
            // V6: the alternative in the design is marked by its compartment, warm
            item.liner->setHiliteColor(inDesign(item.component) ? std::optional<glm::vec3>(glm::vec3(1.7f, 1.35f, 0.75f)) : std::nullopt);
        }
        if (item.node) {
            const bool left = available(item.component) != 0;
            const bool hovered = index == _hoveredDrawerItem && left;
            const float rise = _tuning.matLift + (hovered ? _tuning.drawerHoverLift : 0.0f);
            item.node->setLocalTransform(tray * lieInBin(item.category, item.position, item.length, rise));
            // None left: a ghost of it in its empty compartment.
            item.node->setFadeAlpha(left ? 1.0f : 0.25f);
            item.node->setHiliteColor(hovered ? std::optional<glm::vec3>(glm::vec3(1.2f, 1.15f, 1.0f))
                                      : _tuning.trayDim < 1.0f ? std::optional<glm::vec3>(glm::vec3(_tuning.trayDim))
                                                                : std::nullopt);
        }
    }
    // V7: soft contact shadows, the first under the hilt, then one under each part shown in the tray
    for (auto &shadow : _shadows) {
        shadow->setEnabled(false);
    }
    if (_tuning.contactShadows && !_shadows.empty()) {
        const float length = hiltLength();
        if (length > 0.0f && !_assembly) {
            const glm::vec3 start = fixtureStart();
            _shadows[0]->setEnabled(true);
            _shadows[0]->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(start.x + length * 0.5f, start.y, _tuning.hiltShadowZ)) *
                                           glm::scale(glm::mat4(1.0f), glm::vec3(length * 1.12f, 0.075f, 1.0f)));
        }
        int next = 1;
        for (const auto &item : _drawerItems) {
            if (next >= static_cast<int>(_shadows.size()) || !item.node || !item.node->isEnabled() || isLightsaberFittingCategory(item.category)) {
                continue;
            }
            const float size = std::max(0.03f, item.length);
            _shadows[next]->setEnabled(true);
            _shadows[next]->setLocalTransform(tray * glm::translate(glm::mat4(1.0f), item.position + glm::vec3(0.0f, 0.0f, 0.0012f)) *
                                              glm::toMat4(glm::angleAxis(glm::radians(_tuning.drawerItemYaw), glm::vec3(0.0f, 0.0f, 1.0f))) *
                                              glm::scale(glm::mat4(1.0f), glm::vec3(size * 1.2f, 0.062f, 1.0f)));
            ++next;
        }
        // the internals and crystals lying on the cloth (V7E: as long as the cloth is shown)
        if (!_assembly && _tuning.separateInternals) {
            // V7G: the mechanism's shadows on the plate; the crystals' on their cloth
            for (int role = 0; role < static_cast<int>(_roleNodes.size()) && next < static_cast<int>(_shadows.size()); ++role) {
                const auto &node = _roleNodes[role].node;
                if (node && node->isEnabled()) {
                    next = kInternalRoles[role].generic ? shadowUnder(next, *node, 0.0006f) : shadowUnder(next, *node, _tuning.crystalPad.z + 0.0004f, 1.15f, true);
                }
            }
        } else if (!_assembly && _cloth && (setFor(kPresentCloth) >= 0 ? _envSets[setFor(kPresentCloth)].cloth && _envSets[setFor(kPresentCloth)].cloth->isEnabled() : _cloth->isEnabled())) {
            for (const auto &node : _internals) {
                if (node && node->isEnabled() && next < static_cast<int>(_shadows.size())) {
                    next = shadowUnder(next, *node, 0.0047f, 1.15f, true);
                }
            }
        }
    }
    presentShadows();
}

std::shared_ptr<ModelSceneNode> LightsaberWorkbench::addModel(const std::string &name) {
    auto &services = _game.services();
    auto model = services.resource.models.get(name);
    if (!model) {
        return nullptr;
    }
    auto &graph = services.scene.graphs.get(kScene);
    auto node = graph.newModel(model, ModelUsage::GUI);
    graph.addRoot(node);
    return node;
}

void LightsaberWorkbench::ensureSet(int index) {
    if (index < 0 || index >= static_cast<int>(_envSets.size()) || _envSets[index].loaded || !_sceneBuilt) {
        return;
    }
    static const std::array<const char *, 5> kPrefixes {"lsp_enc_", "lsp_en2_", "lsp_en3_", "lsp_en4_", "lsp_en5_"};
    const std::string prefix = kPrefixes[index];
    auto &set = _envSets[index];
    set.loaded = true;
    // its own model, or the V7D set's: the V7F worktable shares V7D's room, props, cloth and clamps.
    // V7G fills each role itself where it has one, or the V7D set's, or leaves it empty: it has no
    // rail ("station") and no instrument mat ("tools"), and its task light is its key light rig.
    auto add = [this, &prefix, index](const char *name) {
        const std::string role(name);
        // the workshop's holocron is the user's own model (lsp_en6_holo, 2026-12-05) where it is
        // installed; V7H's (lsp_en5_holo) is kept and shown where it is not
        auto node = index == 4 && role == "holo" ? addModel("lsp_en6_holo") : nullptr;
        if (!node) {
            node = addModel(prefix + name);
        }
        // V7G and V7H have no rail, no instrument mat, no props model; V7G's task light is its key rig
        const bool none = index >= 3 && (role == "station" || role == "tools" || role == "props" || (index == 3 && role == "lamp"));
        // V7H takes V7G's model where it has none (the manuscript, the room: V7D's), V7G and V7F V7D's
        if (!node && index == 4 && !none) {
            node = addModel(std::string("lsp_en4_") + name);
        }
        if (!node && index >= 2 && !none) {
            node = addModel(std::string("lsp_en2_") + name);
        }
        return node;
    };
    set.room = add("room");
    set.table = add("table");
    set.lamp = add("lamp");
    // V7D: the scholarly objects each their own model, placed at the bench's anchors; before,
    // one model of all three where they then lay
    set.book = add("book");
    set.holocron = add("holo");
    set.tools = add("tools");
    for (const auto &node : {set.book, set.holocron, set.tools}) {
        if (node) {
            node->setBlendedDepth(false);
        }
    }
    if (!set.book && !set.holocron && !set.tools) {
        set.props = add("props");
        if (!set.props) {
            set.props = addModel(kEncPropsModel);
        }
    }
    if (set.props) {
        // its contact shadows only darken the table beneath
        set.props->setBlendedDepth(false);
    }
    if (index >= 1 && set.table) {
        // V7D on: the worktable carries its light in a lightmap
        settle(*set.table);
    }
    for (int tool = 0; tool < 4; ++tool) {
        // V7G: the instruments are a set's own, never another's
        set.toolset[tool] = addModel(prefix + "tool_" + static_cast<char>('a' + tool));
        if (set.toolset[tool]) {
            set.toolset[tool]->setBlendedDepth(false);
        }
    }
    set.cloth = add("cloth");
    if (index == 3 && set.cloth) {
        set.cloth->setBlendedDepth(false);
    }
    set.station = add("station");
    set.cover = add("cover");
    for (auto &clamp : set.clamps) {
        clamp = add("clamp");
    }
    for (const auto &model : {set.room, set.table, set.lamp, set.station, set.cloth, set.cover, set.book, set.holocron, set.tools, set.props}) {
        gatherLightsOf(model, index, false);
    }
    for (const auto &clamp : set.clamps) {
        gatherLightsOf(clamp, index, false);
    }
}

glm::vec3 LightsaberWorkbench::onCloth(const glm::vec3 &offset) const {
    return _tuning.crystalPad + glm::vec3(glm::rotate(glm::mat4(1.0f), glm::radians(clothTurn()), glm::vec3(0.0f, 0.0f, 1.0f)) * glm::vec4(offset, 0.0f));
}

float LightsaberWorkbench::clothTurn() const {
    return _presentation.dress[kPresentCloth].yaw;
}

glm::vec3 LightsaberWorkbench::mechanicsExtent() const {
    AABB box;
    // to the millimetre: a refit when the mechanism laid out changes (a chamber for more crystals, another set)
    return mechanicsBox(box) ? glm::round((box.max() - box.min()) * 1000.0f) : glm::vec3(0.0f);
}

bool LightsaberWorkbench::mechanicsBox(AABB &box) const {
    box = AABB();
    bool any = false;
    for (int role = 0; role < static_cast<int>(_roleNodes.size()); ++role) {
        const auto &node = _roleNodes[role].node;
        if (node && node->isEnabled() && kInternalRoles[role].generic) {
            box.expand(node->aabb() * node->absoluteTransform());
            any = true;
        }
    }
    return any;
}

void LightsaberWorkbench::ensureEnvironment() {
    if (!_sceneBuilt) {
        return;
    }
    const int environment = _tuning.environment;
    ensureSet(environment == 1 ? 0 : environment == 2 || environment == 3 ? 1 : environment == 4 ? 2 : environment == 5 ? 3 : environment == 6 ? 4 : -1);
    for (const auto &dress : _presentation.dress) {
        ensureSet(dress.variant);
    }
    if (environment >= 3 && !_hostLooked) {
        _hostLooked = true;
        // K1's workshop room, from the installed game (none in TSL: the set's own room instead)
        _hostRoom = addModel("m13aa_06a");
        _hostRoomFits = false;
        if (_hostRoom) {
            // the room as the original ships it, not a replacement of another size: else the authored room
            const glm::vec3 size = _hostRoom->aabb().max() - _hostRoom->aabb().min();
            _hostRoomFits = glm::all(glm::lessThan(glm::abs(size - kHostRoomSize), kHostRoomSize * 0.15f));
            if (!_hostRoomFits) {
                warn("Lightsaber workbench: m13aa_06a is not the room expected (" + std::to_string(size.x) + " x " + std::to_string(size.y) + " x " +
                         std::to_string(size.z) + " m): the authored room stands in", LogChannel::Global);
            }
            settle(*_hostRoom);
            gatherLightsOf(_hostRoom, -1, true);
        }
    }
}

void LightsaberWorkbench::settle(ModelSceneNode &node) const {
    std::stack<std::reference_wrapper<const ModelNode>> nodes;
    nodes.push(*node.model().rootNode());
    while (!nodes.empty()) {
        const ModelNode &modelNode = nodes.top();
        nodes.pop();
        if (auto *sceneNode = node.getNodeByName(modelNode.name())) {
            sceneNode->setStatic(true);
        }
        for (const auto &child : modelNode.children()) {
            nodes.push(*child);
        }
    }
}

void LightsaberWorkbench::presentShadows() {
    // V7E: the presentation's intensity and footprint, over each shadow placed (as they are by default)
    const float footprint = _presentation.shadowFootprint;
    for (auto &shadow : _shadows) {
        if (!shadow->isEnabled()) {
            continue;
        }
        shadow->setFadeAlpha(_presentation.shadowIntensity);
        if (footprint != 1.0f) {
            shadow->setLocalTransform(shadow->localTransform() * glm::scale(glm::mat4(1.0f), glm::vec3(footprint, footprint, 1.0f)));
        }
    }
}

int LightsaberWorkbench::shadowUnder(int index, const ModelSceneNode &node, float z, float scale, bool onCloth) {
    const AABB box = node.aabb() * node.absoluteTransform();
    glm::vec3 centre = (box.min() + box.max()) * 0.5f;
    const glm::vec3 size = box.max() - box.min();
    // a footprint the size of a part or a crystal, never more (a node's box can be far larger than it)
    const float limit = onCloth ? kClothShadowMax : 0.2f;
    const glm::vec2 footprint(std::clamp(size.x * scale, 0.01f, limit), std::clamp(size.y * scale, 0.01f, limit));
    if (onCloth) {
        // V7D: what lies on the cloth shades the cloth, not the table beside it (2026-11-30: boxes
        // reaching past the parts put a broad dark patch on the table between the book and the cloth)
        const glm::vec2 half = 0.5f * glm::vec2(_tuning.clothSize) - 0.5f * footprint;
        centre.x = std::clamp(centre.x, _tuning.crystalPad.x - std::max(0.0f, half.x), _tuning.crystalPad.x + std::max(0.0f, half.x));
        centre.y = std::clamp(centre.y, _tuning.crystalPad.y - std::max(0.0f, half.y), _tuning.crystalPad.y + std::max(0.0f, half.y));
    }
    auto &shadow = _shadows[index];
    shadow->setEnabled(true);
    shadow->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(centre.x, centre.y, z)) *
                              glm::scale(glm::mat4(1.0f), glm::vec3(footprint, 1.0f)));
    return index + 1;
}

void LightsaberWorkbench::syncScene(float dt) {
    auto &services = _game.services();
    auto &graph = services.scene.graphs.get(kScene);
    graph.setAmbientLightColor(glm::vec3(_tuning.ambient));
    {
        // V7G: the hilt's turn eases to where it is asked, the short way round
        const float towards = std::remainder(_hiltRoll - _hiltRollShown, 360.0f);
        _hiltRollShown += std::abs(towards) < 0.05f ? towards : towards * std::min(1.0f, dt * 12.0f);
        if (_beginPending && std::abs(std::remainder(_hiltRollShown, 360.0f)) <= 0.5f) {
            _hiltRoll = _hiltRollShown = 0.0f;
            beginConstruction(_pendingMode);
        }
    }
    ensureEnvironment();
    applyLights();
    {
        // V7D: the room behind grows dim with distance; the bench's own models are not touched by it
        FogProperties dim;
        dim.enabled = _tuning.roomDim > 0.0f && envSet() >= 0;
        dim.nearPlane = _tuning.roomDimNear;
        // the renderer's fog is full at its far plane: one that is never more than roomDim full ends further away
        dim.farPlane = _tuning.roomDimNear + (std::max(_tuning.roomDimFar, _tuning.roomDimNear + 0.1f) - _tuning.roomDimNear) / std::max(0.05f, _tuning.roomDim);
        dim.color = _tuning.roomDimColor;
        graph.setFog(dim);
    }
    if (_storage) {
        _storage->setLocalTransform(glm::translate(glm::mat4(1.0f), _tuning.storagePosition));
    }

    // The camera moves to its view, then stays where the mouse puts it.
    if (_viewTravelled < 1.0f) {
        const float takes = _viewDuration >= 0.0f ? _viewDuration : _tuning.cameraTime;
        _viewTravelled = takes > 0.0f ? std::min(1.0f, _viewTravelled + dt / takes) : 1.0f;
        _view = mixed(_viewFrom, _viewTo, eased(_viewTravelled));
    }
    if (_assembly && !_assemblyHeld) {
        // It may end here, confirmed, and the bench show the lightsaber made.
        advanceAssembly(dt);
    }
    placeCamera();
    refreshOriginal();
    refreshPreview();
    syncDrawers(dt);
    syncInternals();
    syncCandidates();
    syncStem();
    // V4C: the cradle under the hilt's middle, its supports where the hilt as laid out needs them.
    if (_cradle) {
        _cradle->setEnabled(_tuning.stationStyle < 2);
        _cradle->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(_tuning.fixtureOrigin.x, _tuning.fixtureOrigin.y, 0.0f)));
    }
    {
        // V4D: each support stands where it holds the hilt, and is as tall as the hilt's underside
        // is there: the hilt's axis is at the fixture's height, and its outline is its parts' own.
        const float length = hiltLength();
        const glm::vec3 start = fixtureStart();
        for (int index = 0; index < 2; ++index) {
            if (!_supports[index]) {
                continue;
            }
            const float along = length * (index == 0 ? _tuning.supportAt : 1.0f - _tuning.supportAt);
            // Under the widest of the hilt over the support's own width: under a neck between ribs
            // it stood up between them, and showed through the ribs as if they were glass.
            float widest = 0.0f;
            for (int step = -4; step <= 4; ++step) {
                widest = std::max(widest, hiltRadiusAt(std::clamp(along + static_cast<float>(step) * 0.004f, 0.0f, length)));
            }
            const float under = start.z - widest;
            const float stretch = std::clamp((under - _tuning.cradleTop) / _tuning.supportSeat, kSupportStretchMin, kSupportStretchMax);
            _supports[index]->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(start.x + along, start.y, _tuning.cradleTop)) *
                                                glm::scale(glm::mat4(1.0f), glm::vec3(1.0f, 1.0f, stretch)));
            // C1-C3: the integrated platform's supports, plain metal; C3 refined: the station's compact clamps
            const int style = _tuning.supportStyle;
            if (style == 4) {
                // V7G: a suspension unit holds nothing: the hilt hovers over it, through its whole turn.
                // It stands where the hilt reaches least near its place (a little either way), and sinks
                // into its mounting slot as far as it must to keep the gap; never higher than the plate.
                constexpr float kUnitHalf = 0.026f;
                float best = along;
                float reach = envelopeAt(along, kUnitHalf);
                for (const float shift : {-0.03f, -0.02f, -0.01f, 0.01f, 0.02f, 0.03f}) {
                    const float at = std::clamp(along + shift, kUnitHalf, std::max(kUnitHalf, length - kUnitHalf));
                    const float there = envelopeAt(at, kUnitHalf);
                    if (there < reach - 0.001f) {
                        reach = there;
                        best = at;
                    }
                }
                const float foot = std::clamp(start.z - reach - _tuning.hoverClearance - _tuning.supportSeat, _tuning.cradleTop - 0.012f, _tuning.cradleTop);
                _unitGap[index] = start.z - reach - (foot + _tuning.supportSeat);
                _supports[index]->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(start.x + best, start.y, foot)));
            }
            _supports[index]->setEnabled(style == 0 || (style == 1 && !_supports2[index]) || (style == 2 && !_clamps[index]));
            if (_supports2[index]) {
                _supports2[index]->setEnabled(style == 1);
                _supports2[index]->setLocalTransform(_supports[index]->localTransform());
            }
            if (_clamps[index]) {
                _clamps[index]->setEnabled(style == 2);
                _clamps[index]->setLocalTransform(_supports[index]->localTransform());
            }
            const int shownSet = setFor(kPresentFixture);
            for (int set = 0; set < static_cast<int>(_envSets.size()); ++set) {
                const auto &clamp = _envSets[set].clamps[index];
                if (clamp) {
                    clamp->setEnabled((style == 3 || style == 4) && set == shownSet && _presentation.dress[kPresentFixture].visible);
                    clamp->setLocalTransform(_supports[index]->localTransform());
                }
            }
            if ((style == 3 || style == 4) && shownSet >= 0 && _envSets[shownSet].clamps[index]) {
                _supports[index]->setEnabled(false);
            }
        }
    }
    if (_cloth) {
        _cloth->setEnabled(_tuning.loosePreparation && envSet() < 0);
        _cloth->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(_tuning.crystalPad.x, _tuning.crystalPad.y, 0.0f)));
    }
    if (_storage) {
        // V2 keeps its storage in the drawer chest; the V1 cabinet stands in the same place.
        _storage->setEnabled(!_tuning.loosePreparation && !inspecting());
    }
    if (_mat) {
        // The candidates rest on the bare bench: no mat.
        _mat->setEnabled(false);
        _mat->setLocalTransform(glm::translate(glm::mat4(1.0f), glm::vec3(_tuning.matOrigin.x, _tuning.matOrigin.y, 0.0f)));
    }

    std::vector<Slot> places;
    std::vector<std::vector<Slot>> joints;
    layOut(places, joints);
    const auto inspected = _tuning.loosePreparation && inspecting() ? designParts() : std::vector<DesignPart>();
    for (auto &piece : _pieces) {
        if (!piece.node) {
            const bool crystal = piece.category == kCrystal;
            std::optional<std::string> drawn;
            std::string texture;
            if (crystal) {
                const auto look = crystalLook(piece.component);
                drawn = look.model;
                texture = look.texture;
            } else {
                drawn = lightsaberPartModel(piece.component, services.resource.twoDas.get(kLightsaberSizesTable).get());
            }
            auto model = drawn ? services.resource.models.get(*drawn) : nullptr;
            if (!model && crystal) {
                model = services.resource.models.get(kCrystalModel);
            }
            if (model) {
                piece.node = graph.newModel(model, ModelUsage::GUI);
                graph.addRoot(piece.node);
                if (crystal) {
                    // V8: a crystal's translucent shell must not hide its own body and veils
                    piece.node->setBlendedDepth(false);
                }
                if (!texture.empty()) {
                    if (auto colour = services.resource.textures.get(texture, TextureUsage::MainTex)) {
                        piece.node->setMainTexture(colour);
                    }
                }
            }
        }
        glm::vec3 rest;
        glm::quat turned;
        restOf(piece, places, joints, rest, turned);
        if (!piece.placed) {
            // What comes from storage comes from the cabinet; the lightsaber's own is there already.
            glm::vec3 from = piece.category == kCrystal ? rest : _tuning.storagePosition + glm::vec3(0.0f, -0.16f, 0.2f);
            if (_tuning.loosePreparation) {
                // V2: from where in the chest's drawer it was taken, or the drawer's front; a crystal is set down.
                from = piece.category == kCrystal ? rest + glm::vec3(0.0f, 0.0f, 0.12f) : chestFront() + glm::vec3(0.0f, 0.0f, 0.04f);
                if (_takenFrom && _takenFrom->first == piece.component) {
                    from = _takenFrom->second;
                    _takenFrom.reset();
                }
                piece.lifted = true;
            }
            piece.position = piece.fromLightsaber || piece.made ? rest : from;
            piece.orientation = turned;
            piece.fromPosition = piece.position;
            piece.fromOrientation = piece.orientation;
            piece.travelled = piece.fromLightsaber || piece.made ? 1.0f : 0.0f;
            piece.placed = true;
        }
        if (piece.lifted && piece.travelled >= 1.0f) {
            piece.fromPosition = piece.position;
            piece.fromOrientation = piece.orientation;
            piece.travelled = 0.0f;
        } else if (_tuning.loosePreparation && piece.travelled >= 1.0f && !piece.fromLightsaber && glm::distance(piece.position, rest) > 1e-4f) {
            // V4D: the mat makes room: what lies on it slides to its new place.
            piece.fromPosition = piece.position;
            piece.fromOrientation = piece.orientation;
            piece.travelled = 0.0f;
        }
        glm::vec3 shown = rest;
        glm::quat shownTurned = turned;
        if (piece.travelled < 1.0f) {
            piece.travelled = _tuning.moveTime > 0.0f ? std::min(1.0f, piece.travelled + dt / _tuning.moveTime) : 1.0f;
            const float t = eased(piece.travelled);
            shown = glm::mix(piece.fromPosition, rest, t);
            if (piece.lifted) {
                shown.z += std::sin(glm::pi<float>() * t) * _tuning.liftHeight;
            }
            shownTurned = glm::slerp(piece.fromOrientation, turned, t);
            if (piece.travelled >= 1.0f) {
                piece.lifted = false;
            }
        } else {
            piece.lifted = false;
        }
        piece.position = shown;
        piece.orientation = shownTurned;
        if (piece.refused > 0.0f) {
            piece.refused = std::max(0.0f, piece.refused - dt);
            shown.x += std::sin(piece.refused * 60.0f) * kRefusedShake;
        }
        const bool inside = piece.fromLightsaber && (piece.where == Piece::Where::Place || piece.where == Piece::Where::Joint);
        const bool onFixture = piece.where == Piece::Where::Place || piece.where == Piece::Where::Joint;
        if (piece.id == _selected && piece.travelled >= 1.0f && !(_tuning.loosePreparation && onFixture)) {
            shown.z += kSelectedRise;
        }
        if (piece.node) {
            bool shownNow = false;
            bool through = false;
            std::optional<glm::mat4> inHilt;
            if (_tuning.loosePreparation) {
                // V2: loose, what was chosen. The lightsaber's own components are inside it, drawn
                // whole, the one selected showing through it. Inspected, the hilt is alone.
                // V4G: the parts assigned are the provisional hilt on the fixture, there to be inspected too;
                // the candidates lie on the left mat, the crystal on the right cloth.
                shownNow = onFixture ? preparing() : (isCandidate(piece) || liesLoose(piece)) && !inspecting();
                if (!shownNow && inside && piece.id == _selected && !inspecting() && ((_previewNode && _previewSolid) || _originalNode)) {
                    shownNow = true;
                    through = true;
                }
                // V4D: inspecting, the part selected, and the one pointed at, show through the hilt where they are in it.
                if (inspecting() && (piece.id == _selected || piece.id == _hovered)) {
                    for (const auto &part : inspected) {
                        if (part.piece == piece.id) {
                            shownNow = true;
                            through = true;
                            inHilt = part.transform;
                        }
                    }
                }
            } else {
                const bool inLightsaber = piece.where == Piece::Where::Place || piece.where == Piece::Where::Joint || piece.where == Piece::Where::Mount;
                const bool waiting = piece.where == Piece::Where::Tray || piece.where == Piece::Where::Pad;
                shownNow = !(_previewNode && inLightsaber);
                // A crystal is shown loose only while being prepared: the lightsaber's own, installed, is inside it.
                if (piece.category == kCrystal && !preparesInternals()) {
                    shownNow = false;
                }
                if (piece.category == kCrystal && piece.fromLightsaber && piece.where == Piece::Where::Mount) {
                    shownNow = false;
                }
                if (inspecting() && (waiting || piece.category == kCrystal)) {
                    shownNow = false;
                }
            }
            piece.node->setEnabled(shownNow);
            piece.node->setFadeAlpha(!through ? 1.0f : inHilt && piece.id != _selected ? kHoveredThroughAlpha : kSelectedThroughAlpha);
            std::optional<glm::vec3> tint;
            if (through) {
                tint = kSelectedThroughTint;
            } else if (_tuning.loosePreparation && onFixture && inspecting() && piece.id == _selected) {
                tint = kSelectedThroughTint * 1.25f;
            } else if (_tuning.loosePreparation && onFixture && _chestOpen && !inspecting() && piece.category == activeKind()) {
                // V6: the part of the hilt the case shows alternatives for, a little warmer
                tint = glm::vec3(1.22f, 1.12f, 0.92f);
            } else if (_tuning.loosePreparation && onFixture && ((inspecting() && piece.id == _hovered) || (!inspecting() && _hoveredHilt))) {
                tint = glm::vec3(1.2f, 1.17f, 1.08f);
            } else if (isCandidate(piece) && piece.id != _selected && piece.id != _hovered) {
                tint = kCandidateTint;
            }
            piece.node->setHiliteColor(tint);
            glm::mat4 transform = inHilt ? *inHilt : glm::translate(glm::mat4(1.0f), shown) * glm::toMat4(shownTurned);
            if (through) {
                transform = transform * glm::scale(glm::mat4(1.0f), glm::vec3(kSelectedThroughScale, kSelectedThroughScale, 1.0f));
            }
            piece.node->setLocalTransform(transform);
        }
    }

    // The other internals, while a crystal is being prepared: laid loose in front of the fixture,
    // each where it will sit along the hilt and fitted to the part it lies in, the power cell's
    // cradle reaching the crystal, the rails either side of it, the internal emitter beyond.
    const bool crystalIn = !_tuning.loosePreparation && preparesInternals() && !inspecting() && std::any_of(_pieces.begin(), _pieces.end(), [](const Piece &piece) {
        return piece.where == Piece::Where::Mount && !piece.fromLightsaber;
    });
    for (size_t index = 0; index < std::size(kStandIns); ++index) {
        const auto &internal = kStandIns[index];
        if (_internals.size() <= index) {
            auto model = services.resource.models.get(internal.model);
            _internals.push_back(model ? graph.newModel(model, ModelUsage::GUI) : nullptr);
            if (_internals.back()) {
                graph.addRoot(_internals.back());
            }
        }
        auto &node = _internals[index];
        if (!node) {
            continue;
        }
        const auto &structure = _layout.structure();
        const auto within = std::find(structure.begin(), structure.end(), internal.within);
        const bool shown = _tuning.showInternals && crystalIn && !_previewNode && within != structure.end();
        node->setEnabled(shown);
        if (shown) {
            const int place = static_cast<int>(within - structure.begin());
            const auto &slot = places[place];
            // The part above it, which it may reach into: the one before it in the form.
            const float above = place > 0 ? places[place - 1].length : 0.0f;
            const float fitted = slot.length * internal.fill + above * internal.reach;
            const float start = slot.start + (slot.length * (1.0f - internal.fill)) * internal.along;
            const glm::vec3 at = fixtureStart() + glm::vec3(start, -_tuning.internalsRowOffset, _tuning.internalsRowHeight - fixtureStart().z);
            node->setLocalTransform(glm::translate(glm::mat4(1.0f), at) * glm::toMat4(alongFixture()) *
                                    glm::scale(glm::mat4(1.0f), glm::vec3(1.0f, 1.0f, fitted / internal.length)));
        }
    }

    // Marker rings: the fixture's empty places, the tray's free slots and the empty crystal pad.
    std::vector<std::pair<glm::vec3, glm::quat>> marks;
    if (!_previewNode || !_previewSolid) {
        for (size_t place = 0; place < places.size(); ++place) {
            // V4G: the bench marks only the empty place pointed at; the V1 bench marks them all.
            if (_layout.parts()[place].empty() && (!_tuning.loosePreparation || static_cast<int>(place) == _hoveredPlace)) {
                marks.emplace_back(fixtureStart() + glm::vec3(places[place].start + places[place].length * 0.5f, 0.0f, 0.0f), alongFixture());
            }
        }
    }
    // V2 sets things on the tray only aside; its empty slots are not marked.
    // V4C: candidates rest on the mat; the V1 tray's slots are not marked.
    const bool trayInUse = !_tuning.loosePreparation;
    for (int slot = 0; trayInUse && slot < _tuning.maxStaged; ++slot) {
        const bool used = std::any_of(_pieces.begin(), _pieces.end(), [slot](const Piece &piece) {
            return piece.where == Piece::Where::Tray && piece.index == slot;
        });
        if (!used) {
            marks.emplace_back(traySlotPosition(slot) + glm::vec3(0.0f, 0.0f, 0.003f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
        }
    }
    // V4D: the cloth needs no mark; the V1 bench's empty pad keeps its ring.
    if (!_tuning.loosePreparation && std::none_of(_pieces.begin(), _pieces.end(), [](const Piece &piece) { return piece.where == Piece::Where::Pad && !piece.fromLightsaber; })) {
        marks.emplace_back(_tuning.crystalPad + glm::vec3(0.0f, 0.0f, 0.003f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
    }
    auto ringModel = services.resource.models.get(kRingModel);
    while (ringModel && _rings.size() < marks.size()) {
        _rings.push_back(graph.newModel(ringModel, ModelUsage::GUI));
        graph.addRoot(_rings.back());
    }
    if (inspecting()) {
        marks.clear();
    }

    for (size_t ring = 0; ring < _rings.size(); ++ring) {
        _rings[ring]->setEnabled(ring < marks.size());
        if (ring < marks.size()) {
            _rings[ring]->setLocalTransform(glm::translate(glm::mat4(1.0f), marks[ring].first) * glm::toMat4(marks[ring].second));
        }
    }
    if (_assembly) {
        showAssembly();
    }
    placeActivator();
    graph.update(dt);
}

void LightsaberWorkbench::placeActivator() {
    auto &services = _game.services();
    auto &graph = services.scene.graphs.get(kScene);
    auto catalogue = services.resource.twoDas.get(kLightsaberPartsTable);
    // What is to be shown: each fitting chosen (the one following the pointer where it would go),
    // then the grip's strips or wrap; each with its model and its place on its part's piece.
    struct Wanted {
        std::string model;
        const Piece *holder {nullptr};
        LightsaberFittingPlacement placement;
        bool placing {false};
    };
    std::vector<Wanted> wanted;
    auto want = [&](const LightsaberBenchTool::Fitting &fitting, bool placing) {
        Wanted one;
        one.model = fitting.component;
        one.placing = placing;
        FittingSpot spot {fitting.place, fitting.along, fitting.turn};
        if (placing && _placingSpot) {
            spot = *_placingSpot;
        }
        const Piece *holder = nullptr;
        for (const auto &piece : _pieces) {
            if (piece.where == Piece::Where::Place && piece.index == spot.place && piece.node) {
                holder = &piece;
            }
        }
        const auto type = lightsaberFittingType(fitting.component, catalogue.get());
        const auto landing = holder && type ? lightsaberLandingAt(*type, lightsaberLandings(holder->component, catalogue.get()), spot.along) : std::nullopt;
        if (landing) {
            one.holder = holder;
            one.placement = lightsaberFittingPlacement(*type, *landing, spot.along, spot.turn);
            if (type->sized()) {
                one.model = lightsaberWrapModel(fitting.component, landing->radius);
            }
        }
        wanted.push_back(std::move(one));
    };
    const auto &fittings = _layout.fittings();
    for (int index = 0; index < static_cast<int>(fittings.size()); ++index) {
        want(fittings[index], index == _placing);
    }
    for (const auto &strip : _layout.gripPlaced()) {
        want(strip, false);
    }
    // One node for each, made again when what is wanted changes.
    bool same = _fittingsShown.size() == wanted.size();
    for (size_t index = 0; same && index < wanted.size(); ++index) {
        same = _fittingsShown[index].component == wanted[index].model;
    }
    if (!same) {
        for (auto &shown : _fittingsShown) {
            if (shown.node) {
                graph.removeRoot(*shown.node);
            }
            if (shown.band) {
                graph.removeRoot(*shown.band);
            }
        }
        _fittingsShown.clear();
        for (const auto &one : wanted) {
            FittingShown shown;
            shown.component = one.model;
            if (auto model = services.resource.models.get(one.model)) {
                shown.node = graph.newModel(model, ModelUsage::GUI);
                graph.addRoot(shown.node);
                // It hangs by its mount node, as the built lightsaber hangs it.
                auto mount = model->getNodeByName("mount");
                shown.mount = mount ? mount->absoluteTransform() : glm::mat4(1.0f);
            }
            _fittingsShown.push_back(std::move(shown));
        }
    }
    for (size_t index = 0; index < wanted.size(); ++index) {
        auto &shown = _fittingsShown[index];
        const auto &one = wanted[index];
        if (!shown.node || !one.holder) {
            if (shown.node) {
                shown.node->setEnabled(false);
            }
            if (shown.band) {
                shown.band->setEnabled(false);
            }
            continue;
        }
        // On the part's piece as it stands this frame (it moves in construction), placed as the
        // built lightsaber places it, from the part's own frame.
        const glm::mat4 base = one.holder->node->localTransform();
        shown.node->setEnabled(one.holder->node->isEnabled());
        // (2026-11-28, the user: a fitting once put on is slaved to its part, in construction too:
        // it goes wherever its part goes, and is seen whenever its part is)
        shown.node->setLocalTransform(base * one.placement.mount * glm::inverse(shown.mount));
        shown.node->setFadeAlpha(one.placing ? 0.7f : 1.0f);
        {
            // the one clicked, and every strip of the grip with it; the one pointed at
            const int count = static_cast<int>(_layout.fittings().size());
            const int at = static_cast<int>(index);
            const bool selected = _selectedFitting >= 0 && (at == _selectedFitting || (at >= count && _selectedFitting >= count));
            const bool pointed = _hoveredFitting >= 0 && (at == _hoveredFitting || (at >= count && _hoveredFitting >= count));
            shown.node->setHiliteColor(selected ? std::optional<glm::vec3>(glm::vec3(1.5f, 1.4f, 1.1f)) : pointed ? std::optional<glm::vec3>(glm::vec3(1.25f, 1.2f, 1.1f)) : std::nullopt);
        }
        const std::string bandModel = one.placement.bandModel.value_or("");
        if (bandModel != shown.bandModel) {
            if (shown.band) {
                graph.removeRoot(*shown.band);
                shown.band.reset();
            }
            shown.bandModel = bandModel;
            if (!bandModel.empty()) {
                if (auto model = services.resource.models.get(bandModel)) {
                    shown.band = graph.newModel(model, ModelUsage::GUI);
                    graph.addRoot(shown.band);
                }
            }
        }
        if (shown.band) {
            shown.band->setEnabled(one.holder->node->isEnabled());
            shown.band->setLocalTransform(base * one.placement.band);
            shown.band->setFadeAlpha(one.placing ? 0.7f : 1.0f);
        }
    }
}

// The ray under the pointer against each part of the hilt that has landings, taken as round as
// their widest, a little wider so that near is near enough; the nearest part met, and the spot on
// it the fitting snaps to, free of the others.
std::optional<LightsaberWorkbench::FittingSpot> LightsaberWorkbench::spotUnderPointer(int index) const {
    if (index < 0 || index >= static_cast<int>(_layout.fittings().size())) {
        return std::nullopt;
    }
    auto catalogue = _game.services().resource.twoDas.get(kLightsaberPartsTable);
    std::optional<FittingSpot> best;
    float nearest = std::numeric_limits<float>::max();
    for (const auto &piece : _pieces) {
        if (piece.where != Piece::Where::Place || !piece.node || !piece.node->isEnabled()) {
            continue;
        }
        const auto landings = lightsaberLandings(piece.component, catalogue.get());
        if (landings.empty()) {
            continue;
        }
        float radius = 0.0f;
        float low = std::numeric_limits<float>::max();
        float high = -std::numeric_limits<float>::max();
        for (const auto &landing : landings) {
            radius = std::max(radius, landing.radius);
            low = std::min(low, landing.z0);
            high = std::max(high, landing.z1);
        }
        radius += 0.006f;
        const glm::mat4 world = piece.node->absoluteTransform();
        const glm::mat4 inverse = glm::inverse(world);
        const glm::vec3 origin(inverse * glm::vec4(_rayOrigin, 1.0f));
        const glm::vec3 direction(glm::mat3(inverse) * _rayDirection);
        const float a = direction.x * direction.x + direction.y * direction.y;
        if (a < 1e-10f) {
            continue;
        }
        const float b = 2.0f * (origin.x * direction.x + origin.y * direction.y);
        const float c = origin.x * origin.x + origin.y * origin.y - radius * radius;
        const float discriminant = b * b - 4.0f * a * c;
        if (discriminant < 0.0f) {
            continue;
        }
        const float t = (-b - std::sqrt(discriminant)) / (2.0f * a);
        if (t <= 0.0f) {
            continue;
        }
        const glm::vec3 hit = origin + direction * t;
        if (hit.z < low - 0.006f || hit.z > high + 0.006f) {
            continue;
        }
        const float distance = glm::distance(glm::vec3(world * glm::vec4(hit, 1.0f)), _rayOrigin);
        if (distance >= nearest) {
            continue;
        }
        if (const auto spot = _layout.fittingSpot(index, piece.index, hit.z, glm::degrees(std::atan2(hit.y, hit.x)))) {
            nearest = distance;
            best = FittingSpot {piece.index, spot->along, spot->turn};
        }
    }
    return best;
}

std::optional<std::string> LightsaberWorkbench::placeFittingOn(const std::string &component, const std::string &category, float mm, float seat) {
    const auto lower = boost::to_lower_copy(component);
    const auto &fittings = _layout.fittings();
    const auto found = std::find_if(fittings.begin(), fittings.end(), [&lower](const auto &fitting) { return fitting.component == lower; });
    if (found == fittings.end()) {
        return "no fitting " + lower + " is on the hilt";
    }
    const auto &structure = _layout.structure();
    const auto place = std::find(structure.begin(), structure.end(), boost::to_lower_copy(category));
    if (place == structure.end()) {
        return "this lightsaber has no " + category;
    }
    // under 12: a flat's number; 12 or more: a turn in degrees (180: straight up, over a corner)
    const float turn = seat < 12.0f ? lightsaberFlatTurn(static_cast<int>(seat)) : seat;
    return _layout.placeFitting(static_cast<int>(found - fittings.begin()), static_cast<int>(place - structure.begin()), mm / 1000.0f, turn);
}

std::optional<glm::vec2> LightsaberWorkbench::toScreen(const glm::vec3 &point) const {
    if (!_camera || _size.x <= 0) {
        return std::nullopt;
    }
    const auto camera = _camera->camera();
    const glm::vec4 clip = camera->projection() * camera->view() * glm::vec4(point, 1.0f);
    if (clip.w <= 0.0f) {
        return std::nullopt;
    }
    const glm::vec3 device = glm::vec3(clip) / clip.w;
    return glm::vec2((device.x * 0.5f + 0.5f) * _size.x, (0.5f - device.y * 0.5f) * _size.y);
}

int LightsaberWorkbench::pick(const glm::vec2 &screen, glm::vec3 *onBench) const {
    if (!_camera || _size.x <= 0 || _size.y <= 0) {
        return 0;
    }
    const auto camera = _camera->camera();
    const glm::mat4 inverse = glm::inverse(camera->projection() * camera->view());
    const glm::vec2 device(2.0f * screen.x / _size.x - 1.0f, 1.0f - 2.0f * screen.y / _size.y);
    glm::vec4 nearPoint = inverse * glm::vec4(device, -1.0f, 1.0f);
    glm::vec4 farPoint = inverse * glm::vec4(device, 1.0f, 1.0f);
    nearPoint /= nearPoint.w;
    farPoint /= farPoint.w;
    const glm::vec3 origin(nearPoint);
    const glm::vec3 direction = glm::normalize(glm::vec3(farPoint) - origin);
    _rayOrigin = origin;
    _rayDirection = direction;
    if (onBench) {
        // Where the ray meets the bench top; nowhere when it runs along it.
        *onBench = std::abs(direction.z) > 1e-5f ? origin + direction * (-origin.z / direction.z) : glm::vec3(1e6f);
    }
    int picked = 0;
    float nearest = std::numeric_limits<float>::max();
    auto test = [&](const std::shared_ptr<ModelSceneNode> &node, int id, bool standsIn = false) {
        if (!node || !(node->isEnabled() || standsIn)) {
            return;
        }
        const AABB box = node->aabb() * node->absoluteTransform();
        float distance = 0.0f;
        if (box.raycast(origin, 1.0f / direction, kFar, distance) && distance < nearest) {
            nearest = distance;
            picked = id;
        }
    };
    test(_storage, kStoragePick);
    // V8: in the internals' view, the crystals laid out to be chosen, and the internals themselves
    if (_tuning.loosePreparation && _viewName == kInternals && !_assembly) {
        int best = 0;
        float bestDistance = std::numeric_limits<float>::max();
        auto consider = [&](const std::shared_ptr<ModelSceneNode> &node, int id) {
            if (!node || !node->isEnabled()) {
                return;
            }
            const AABB box = node->aabb() * node->absoluteTransform();
            float distance = 0.0f;
            if (box.raycast(origin, 1.0f / direction, kFar, distance) && distance < bestDistance) {
                bestDistance = distance;
                best = id;
            }
        };
        for (int index = 0; index < static_cast<int>(_crystalCandidates.size()) && kCandidatePick - index >= kCandidatePickLast; ++index) {
            consider(_crystalCandidates[index].node, kCandidatePick - index);
        }
        for (int role = 0; role < static_cast<int>(_roleNodes.size()); ++role) {
            if (_roleNodes[role].shown) {
                consider(_roleNodes[role].node, kRolePick - role);
            }
        }
        for (const auto &piece : _pieces) {
            if (piece.category == kCrystal && piece.where == Piece::Where::Mount) {
                consider(piece.node, piece.id);
            }
        }
        if (best != 0) {
            return best;
        }
    }
    // A fitting on the hilt comes before the hilt it is on: clicked, it is moved or taken off.
    if (!_chestOpen && _placing < 0 && !_assembly && preparing()) {
        int fitting = -1;
        float fittingNearest = std::numeric_limits<float>::max();
        for (int index = 0; index < static_cast<int>(_fittingsShown.size()) && kFittingPick - index >= kFittingPickLast; ++index) {
            for (const auto &node : {_fittingsShown[index].node, _fittingsShown[index].band}) {
                if (!node || !node->isEnabled()) {
                    continue;
                }
                const AABB box = node->aabb() * node->absoluteTransform();
                float distance = 0.0f;
                if (box.raycast(origin, 1.0f / direction, kFar, distance) && distance < fittingNearest) {
                    fittingNearest = distance;
                    fitting = index;
                }
            }
        }
        if (fitting >= 0) {
            return kFittingPick - fitting;
        }
    }
    if (_tuning.loosePreparation && inspecting()) {
        // V4D: inspecting, the hilt's components are picked where they are in it; it stays whole.
        for (const auto &part : designParts()) {
            const AABB box = part.model->aabb() * part.transform;
            float distance = 0.0f;
            if (part.piece && box.raycast(origin, 1.0f / direction, kFar, distance) && distance < nearest) {
                nearest = distance;
                picked = part.piece;
            }
        }
        if (!_previewNode) {
            // V4G: a design being prepared is its own parts on the fixture.
            for (const auto &piece : _pieces) {
                if (piece.where == Piece::Where::Place || piece.where == Piece::Where::Joint) {
                    test(piece.node, piece.id);
                }
            }
        }
        return picked;
    }
    // Drawn whole, the V1 bench's parts are still picked where they lie in the lightsaber.
    const bool assembled = ((_previewNode && _previewSolid) || _originalNode) && !inspecting();
    for (const auto &piece : _pieces) {
        const bool inPlace = piece.where == Piece::Where::Place || piece.where == Piece::Where::Joint;
        test(piece.node, piece.id, !_tuning.loosePreparation && assembled && inPlace);
    }
    if (!_tuning.loosePreparation) {
        return picked;
    }
    // V4G: a part of the provisional hilt is the hilt: one thing to click, the part remembered.
    _hiltPiece = 0;
    if (const auto *under = piece(picked); under && (under->where == Piece::Where::Place || under->where == Piece::Where::Joint)) {
        _hiltPiece = picked;
        picked = kHiltPick;
    }
    // V4D: the lightsaber as built on the fixture is one thing to click: about its axis, its length.
    if (_previewNode || _originalNode) {
        const float length = hiltLength();
        auto hilt = [&](const glm::vec3 &start) {
            const AABB box(start - glm::vec3(0.0f, kHiltReach, kHiltReach), start + glm::vec3(length, kHiltReach, kHiltReach));
            float distance = 0.0f;
            if (box.raycast(origin, 1.0f / direction, kFar, distance) && distance < nearest) {
                nearest = distance;
                picked = kHiltPick;
                // V6: which part of the hilt drawn whole is pointed at, so that a click opens the case on its kind
                float partNearest = std::numeric_limits<float>::max();
                for (const auto &part : designParts()) {
                    const AABB partBox = part.model->aabb() * part.transform;
                    float partDistance = 0.0f;
                    if (part.piece && partBox.raycast(origin, 1.0f / direction, kFar, partDistance) && partDistance < partNearest) {
                        partNearest = partDistance;
                        _hiltPiece = part.piece;
                    }
                }
            }
        };
        hilt(fixtureStart());
        if (_previewNode && !_previewSolid) {
            hilt(fixtureStart() + (_originalNode ? _tuning.holoBeside : _tuning.holoOffset));
        }
    }
    // Composition pass: the internals' cloth, where nothing on it is nearer.
    const int clothSet = setFor(kPresentCloth);
    const auto &clothNode = clothSet >= 0 && _envSets[clothSet].cloth && _envSets[clothSet].cloth->isEnabled() ? _envSets[clothSet].cloth : _cloth;
    if (!_chestOpen && clothNode && clothNode->isEnabled() && _viewName != kInternals) {
        const AABB box = clothNode->aabb() * clothNode->absoluteTransform();
        float distance = 0.0f;
        if (box.raycast(origin, 1.0f / direction, kFar, distance) && distance < nearest) {
            nearest = distance;
            picked = kClothPick;
        }
    }
    AABB mechanics;
    if (!_chestOpen && _tuning.separateInternals && _viewName != kInternals && mechanicsBox(mechanics)) {
        // V7G: the mechanism lying on the plate is the internals' too. V8: its own region.
        float distance = 0.0f;
        if (mechanics.raycast(origin, 1.0f / direction, kFar, distance) && distance < nearest) {
            nearest = distance;
            picked = kRolePick - kRoleSupport;
        }
    }
    // EXPERIMENT (V2): a component in the open drawer comes before the drawer it lies in.
    if (_chestOpen && _chestOut > 0.9f) {
        int item = 0;
        float itemNearest = std::numeric_limits<float>::max();
        for (int index = 0; index < static_cast<int>(_drawerItems.size()); ++index) {
            const auto &node = _drawerItems[index].node;
            if (!node || !node->isEnabled()) {
                continue;
            }
            // Where it rests, not where it is: one pointed at rises, and picked where it had risen
            // to a small thing left the pointer, fell back, and rose again, many times a second
            // (2026-11-28: grips and buttons flickered in their trays and clicks on them missed).
            const glm::mat4 rest = drawerTransform() * lieInBin(_drawerItems[index].category, _drawerItems[index].position, _drawerItems[index].length, _tuning.matLift);
            float distance = 0.0f;
            if (isLightsaberFittingCategory(_drawerItems[index].category)) {
                // a small thing is picked anywhere in its compartment
                const DrawerGrid grid = drawerGrid();
                const glm::vec3 centre(drawerTransform() * glm::vec4(_drawerItems[index].position, 1.0f));
                const AABB cell(centre - glm::vec3(grid.spacingX * 0.46f, grid.spacingY * 0.44f, 0.0f),
                                centre + glm::vec3(grid.spacingX * 0.46f, grid.spacingY * 0.44f, 0.03f));
                if (cell.raycast(origin, 1.0f / direction, kFar, distance) && distance < itemNearest) {
                    itemNearest = distance;
                    item = kDrawerItemPick - index;
                }
                continue;
            }
            const AABB box = node->aabb() * rest;
            if (box.raycast(origin, 1.0f / direction, kFar, distance) && distance < itemNearest) {
                itemNearest = distance;
                item = kDrawerItemPick - index;
            }
        }
        if (item) {
            return item;
        }
    }
    // The parts chest opens at a click on it.
    if (!_chestOpen) {
        for (const auto &node : {_chest, _chestDrawer}) {
            if (!node || !node->isEnabled()) {
                continue;
            }
            const AABB box = node->aabb() * node->absoluteTransform();
            float distance = 0.0f;
            if (box.raycast(origin, 1.0f / direction, kFar, distance) && distance < nearest) {
                nearest = distance;
                picked = kDrawerPick;
            }
        }
    }
    return picked;
}

// MOUSE

// A click on a component selects it, and a second one acts on it; a click on
// the fixture puts the selected staged component in, one on the tray takes
// the selected installed one out, and one on the cabinet opens storage.
void LightsaberWorkbench::click(int picked, const glm::vec3 &onBench, bool second) {
    if (_assembly) {
        return;
    }
    // A fitting following the pointer goes down where it is shown; a click off the hilt leaves it
    // where it was.
    if (_placing < 0 && picked <= kFittingPick && picked >= kFittingPickLast) {
        _selectedFitting = kFittingPick - picked;
        _selected = 0;
        _message = "Move it or take it off, in its panel; Escape leaves it";
        return;
    }
    _selectedFitting = -1;
    if (_placing >= 0) {
        const int index = _placing;
        // Where the click is: pick has just cast the ray it was made along.
        const auto spot = spotUnderPointer(index);
        _placing = -1;
        _placingSpot.reset();
        const auto &fittings = _layout.fittings();
        if (index >= static_cast<int>(fittings.size())) {
            return;
        }
        const std::string component = fittings[index].component;
        if (!spot) {
            _message = "Left " + component + " where it was";
        } else if (auto failure = _layout.placeFitting(index, spot->place, spot->along, spot->turn)) {
            _message = "Refused: " + *failure;
        } else {
            _message = "Put " + component + " down on the " + _layout.structure()[spot->place];
        }
        return;
    }
    // EXPERIMENT (V2): a component in the open drawer is chosen at a click.
    if (picked <= kDrawerItemPick) {
        const int index = kDrawerItemPick - picked;
        if (index < static_cast<int>(_drawerItems.size()) && _chestOpen) {
            const auto item = _drawerItems[index];
            if (available(item.component) == 0) {
                _message = "Storage has no more " + item.component;
                return;
            }
            _takenFrom = std::make_pair(item.component, glm::vec3(drawerTransform() * lieInBin(item.category, item.position, item.length, _tuning.matLift)[3]));
            if (_bringOut || shiftHeld()) {
                // V4C: brought out to the mat to compare, chosen for nothing, taken from no one. V4D:
                // by shift, or with the bin's switch on, one after another, the bin staying open.
                if (auto failure = stage(item.component)) {
                    _takenFrom.reset();
                    _message = "Refused: " + *failure;
                } else {
                    _selected = 0;
                    _message = "Put " + item.component + " on the mat to compare";
                }
                return;
            }
            if (auto failure = choose(item.component)) {
                _takenFrom.reset();
                _message = "Refused: " + *failure;
            } else {
                // A fitting chosen follows the pointer over the hilt until a click puts it down.
                const auto &fittings = _layout.fittings();
                for (int fitting = 0; fitting < static_cast<int>(fittings.size()); ++fitting) {
                    if (fittings[fitting].component == item.component) {
                        _placing = fitting;
                        _placingSpot.reset();
                        _message = "Move " + item.component + " over the hilt and click to put it down; Escape leaves it where it is";
                    }
                }
                if (_tuning.drawerClosesOnChoice) {
                    closeChest();
                }
            }
        }
        return;
    }
    if (picked == kDrawerPick) {
        // The chest opens at a click on it, on every kind it holds.
        if (!_chestOpen) {
            openChest();
        }
        return;
    }
    if (_tuning.loosePreparation && picked == kClothPick) {
        openInternals();
        return;
    }
    // V8: the crystals laid out on the cloth, the crystals' mounts, the parts of the mechanism
    if (_tuning.loosePreparation && picked <= kCandidatePick && picked >= kCandidatePickLast) {
        const int index = kCandidatePick - picked;
        if (second && index < static_cast<int>(_crystalCandidates.size()) && _crystalCandidates[index].node) {
            _crystalFocus = glm::vec3(_crystalCandidates[index].node->absoluteTransform()[3]);
            settleView();
            return;
        }
        chooseCandidate(index);
        return;
    }
    if (_tuning.loosePreparation && picked <= kRolePick && picked >= kRolePickLast) {
        const int role = kRolePick - picked;
        if (_viewName != kInternals) {
            openInternals(InternalsRegion::Mechanism);
            return;
        }
        clickRole(role, second);
        return;
    }
    if (_tuning.loosePreparation && _viewName == kInternals && picked > 0) {
        if (const auto *under = piece(picked); under && under->category == kCrystal) {
            // the colour crystal in its mount: chosen as the mount crystals go to; again, looked at close
            if (second && under->node) {
                _crystalFocus = glm::vec3(under->node->absoluteTransform()[3]);
                settleView();
                return;
            }
            _activeCrystalMount = -1;
            _message = "The colour crystal's mount: choose a colour crystal on the cloth for it";
            return;
        }
    }
    if (_tuning.loosePreparation && picked == kHiltPick) {
        // V4G: with shift, the part of the provisional hilt clicked goes back to the mat.
        if (const auto *under = piece(_hiltPiece); under && shiftHeld() && !under->made && preparing()) {
            const std::string component = under->component;
            if (auto failure = takeOut(_hiltPiece)) {
                _message = "Refused: " + *failure;
            } else {
                _selected = 0;
                _message = "Set " + component + " aside on the mat";
            }
            return;
        }
        // 2026-11-29: a part of the hilt being prepared opens the drawer on its kind, beside the
        // hilt; the lightsaber as built is looked at.
        const Stage now = stage();
        if (const auto *under = piece(_hiltPiece); under && (now == Stage::New || now == Stage::Built || now == Stage::Pending) && !under->made && under->category != kCrystal) {
            const auto categories = drawerCategories();
            if (std::find(categories.begin(), categories.end(), under->category) != categories.end()) {
                openChest(under->category);
                return;
            }
        }
        if (_chestOpen) {
            return;
        }
        // V4D: a click on the hilt, the design or the lightsaber as built, goes to look at it.
        enterInspection();
        return;
    }
    if (_tuning.loosePreparation && picked != kStoragePick) {
        const auto categories = drawerCategories();
        if (picked > 0) {
            const auto *under = piece(picked);
            if (under && inspecting()) {
                // V4G: inspecting, a part of the provisional hilt is selected; clicked again twice, the chest opens on its kind.
                if (picked == _selected && second) {
                    const auto drawer = std::find(categories.begin(), categories.end(), under->category);
                    if (drawer != categories.end() && !under->made) {
                        openChest(under->category);
                    }
                    return;
                }
                select(picked);
                return;
            }
            if (under && !inspecting() && shiftHeld() && !under->fromLightsaber && !under->made && under->category != kCrystal) {
                // V4D: shift: back to storage, chosen or candidate.
                const std::string component = under->component;
                if (auto failure = release(picked)) {
                    _message = "Refused: " + *failure;
                } else {
                    _message = "Put " + component + " back in storage";
                }
                return;
            }
            if (under && isCandidate(*under)) {
                // V4D: a candidate is used at a click: the design changes at once, and the part it
                // replaces stays on the mat, a candidate in its turn.
                const std::string component = under->component;
                if (auto failure = install(picked)) {
                    _message = "Refused: " + *failure;
                } else {
                    _selected = picked;
                    _message = "Using " + component + "; what it replaced stays on the mat";
                }
                return;
            }
            if (under && picked == _selected && second) {
                // A second click opens the chest on its kind, to choose another.
                const auto drawer = std::find(categories.begin(), categories.end(), under->category);
                if (drawer != categories.end()) {
                    openChest(under->category);
                }
                return;
            }
            select(picked);
            return;
        }
        if (inspecting()) {
            _selected = 0;
            return;
        }
        // A click on an empty place of the fixture opens the chest on what goes there and joins
        // the parts either side as they are; the drawer open or not.
        if (const int place = emptyPlaceAt(onBench); place >= 0) {
            openChest(_layout.structure()[place], place);
            return;
        }
        if (_chestOpen) {
            closeChest();
            return;
        }
        _selected = 0;
        return;
    }
    if (picked == kStoragePick) {
        _showStorage = true;
        if (_tuning.cameraFollows) {
            setView(kStorage);
        }
        return;
    }
    if (picked > 0) {
        const auto *under = piece(picked);
        if (under && picked == _selected && second && _tuning.doubleClickActs) {
            const bool waiting = under->where == Piece::Where::Tray || under->where == Piece::Where::Pad;
            const auto failure = waiting ? install(picked) : takeOut(picked);
            if (failure) {
                _message = "Refused: " + *failure;
            }
            return;
        }
        select(picked);
        return;
    }
    const auto *selected = piece(_selected);
    if (selected) {
        const auto &fixture = fixtureStart();
        const int rows = (std::max(1, _tuning.maxStaged) + std::max(1, _tuning.trayColumns) - 1) / std::max(1, _tuning.trayColumns);
        const bool onFixture = onBench.x > fixture.x - 0.12f && onBench.x < fixture.x + 0.95f && std::abs(onBench.y - fixture.y) < 0.12f;
        const bool onTray = onBench.x > _tuning.trayOrigin.x - 0.12f &&
                            onBench.x < _tuning.trayOrigin.x + (std::max(1, _tuning.trayColumns) - 1) * _tuning.traySpacingX + 0.12f &&
                            onBench.y > _tuning.trayOrigin.y - 0.1f && onBench.y < _tuning.trayOrigin.y + (rows - 1) * _tuning.traySpacingY + 0.1f;
        const bool waiting = selected->where == Piece::Where::Tray || selected->where == Piece::Where::Pad;
        std::optional<std::string> failure;
        if (onFixture && waiting) {
            failure = install(_selected);
        } else if (onTray && !waiting) {
            failure = takeOut(_selected);
        } else {
            _selected = 0;
            return;
        }
        if (failure) {
            _message = "Refused: " + *failure;
        }
        return;
    }
    _selected = 0;
}

glm::vec3 LightsaberWorkbench::atHeight(const glm::vec3 &onBench, float height) const {
    const glm::vec3 eye = cameraPosition(_view);
    return eye.z > 1e-4f ? onBench + (eye - onBench) * (height / eye.z) : onBench;
}

int LightsaberWorkbench::emptyPlaceAt(const glm::vec3 &onBench) const {
    std::vector<Slot> places;
    std::vector<std::vector<Slot>> joints;
    layOut(places, joints);
    const glm::vec3 start = fixtureStart();
    const glm::vec3 point = atHeight(onBench, start.z);
    if (std::abs(point.y - start.y) > 0.05f) {
        return -1;
    }
    for (int place = 0; place < static_cast<int>(places.size()); ++place) {
        const float along = point.x - start.x;
        if (_layout.parts()[place].empty() && along >= places[place].start && along < places[place].start + places[place].length) {
            return place;
        }
    }
    return -1;
}

// V6: whether a point of the screen is over the open case's tray.
bool LightsaberWorkbench::pointsAtTray(const glm::vec2 &mouse) const {
    if (!_chestOpen || !_camera) {
        return false;
    }
    const DrawerGrid grid = drawerGrid();
    const bool vertical = _tuning.drawerScroll && grid.columns == 1;
    const int window = trayWindow();
    const glm::vec3 half(grid.spacingX * (_tuning.drawerScroll ? (vertical ? 1 : window) : grid.columns) * 0.5f,
                         grid.spacingY * (_tuning.drawerScroll ? (vertical ? window : 1) : grid.rows) * 0.5f, 0.0f);
    const glm::mat4 tray = drawerTransform();
    const auto corner = [&](float x, float y) { return toScreen(glm::vec3(tray * glm::vec4(x * half.x, y * half.y, 0.0f, 1.0f))); };
    glm::vec2 low(std::numeric_limits<float>::max()), high(std::numeric_limits<float>::lowest());
    for (const auto &point : {corner(-1, -1), corner(1, -1), corner(-1, 1), corner(1, 1)}) {
        if (!point) {
            return false;
        }
        low = glm::min(low, glm::vec2(*point));
        high = glm::max(high, glm::vec2(*point));
    }
    return mouse.x >= low.x && mouse.x <= high.x && mouse.y >= low.y && mouse.y <= high.y;
}

void LightsaberWorkbench::handleMouse() {
    const ImGuiIO &io = ImGui::GetIO();
    if (io.WantCaptureMouse) {
        _hovered = 0;
        _hoveredDrawerItem = -1;
        _hoveredHilt = false;
        return;
    }
    const glm::vec2 mouse(io.MousePos.x, io.MousePos.y);
    glm::vec3 onBench {0.0f};
    const int picked = pick(mouse, &onBench);
    if (_placing >= 0) {
        _placingSpot = spotUnderPointer(_placing);
    }
    _hoveredFitting = picked <= kFittingPick && picked >= kFittingPickLast ? kFittingPick - picked : -1;
    _hovered = picked > 0 ? picked : 0;
    _hoveredHilt = picked == kHiltPick;
    _hoveredCloth = picked == kClothPick;
    _hoveredPlace = _tuning.loosePreparation && picked == 0 && !inspecting() && preparing() ? emptyPlaceAt(onBench) : -1;
    _hoveredDrawerItem = picked <= kDrawerItemPick ? kDrawerItemPick - picked : -1;
    _hoveredChest = picked == kDrawerPick;
    _hoveredCandidate = picked <= kCandidatePick && picked >= kCandidatePickLast ? kCandidatePick - picked : -1;
    _hoveredRole = picked <= kRolePick && picked >= kRolePickLast ? kRolePick - picked : -1;
    // A hilt under inspection is turned about; the bench itself keeps its views. V6: in the build
    // view the view turns about the hilt and the case a little, and comes back to it at Escape.
    const bool building = _chestOpen && _viewName == kDrawer && !inspecting();
    // V7D: the fitted workspace and internals views turn and zoom a little about their own, as the build view does
    const bool looking = !inspecting() && !_assembly && !_tuning.freeView && (_viewName == kBench || _viewName == kInternals) && fitsScreen(_viewName);
    if (io.MouseDown[ImGuiMouseButton_Right] && (inspecting() || _tuning.freeView || building || looking)) {
        orbit(-io.MouseDelta.x * _tuning.orbitPerPixel, io.MouseDelta.y * _tuning.orbitPerPixel);
        if (building || looking) {
            glm::vec2 unused;
            const View home = homeView(_viewName, unused);
            _view.yaw = std::clamp(_view.yaw > 180.0f ? _view.yaw - 360.0f : _view.yaw, home.yaw - _tuning.buildTurn, home.yaw + _tuning.buildTurn);
            _view.pitch = std::clamp(_view.pitch, home.pitch - _tuning.buildTilt, home.pitch + _tuning.buildTilt);
        }
    }
    if (io.MouseDown[ImGuiMouseButton_Middle] && _tuning.freeView) {
        // The view slides over the bench with the mouse.
        const float yaw = glm::radians(_view.yaw);
        const glm::vec3 right(std::cos(yaw), std::sin(yaw), 0.0f);
        const glm::vec3 away(-std::sin(yaw), std::cos(yaw), 0.0f);
        const float scale = _view.distance * 0.0016f;
        _view.focus += (-io.MouseDelta.x * right + io.MouseDelta.y * away) * scale;
        _viewTravelled = 1.0f;
    }
    if (io.MouseWheel != 0.0f) {
        if (building && (picked <= kDrawerItemPick || pointsAtTray(mouse))) {
            // V6: over the tray, the wheel goes through its pages
            scrollTray(io.MouseWheel > 0.0f ? -1 : 1);
        } else {
            zoom(io.MouseWheel);
            if (building || looking) {
                glm::vec2 unused;
                const float home = homeView(_viewName, unused).distance;
                _view.distance = std::clamp(_view.distance, home * (1.0f - _tuning.buildZoom), home * (1.0f + _tuning.buildZoom));
            }
        }
    }
    // V7G: Ctrl and a drag on the hilt turns it about its axis, whole; no click goes through
    const Piece *onHilt = picked > 0 ? piece(picked) : nullptr;
    const bool hiltUnder = picked == kHiltPick || (onHilt && (onHilt->where == Piece::Where::Place || onHilt->where == Piece::Where::Joint));
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && io.KeyCtrl && hiltUnder && !_assembly && _placing < 0) {
        _rolling = true;
    }
    if (_rolling) {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            // the near side follows the pointer: up turns it up and over
            _hiltRoll += -io.MouseDelta.y * 0.6f + io.MouseDelta.x * 0.15f;
            _hiltRollShown = _hiltRoll;
        } else {
            _rolling = false;
        }
        return;
    }
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        click(picked, onBench, ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left));
    }
}

// FRAME

void LightsaberWorkbench::update(float dt) {
    if (!isOpen()) {
        return;
    }
    ImGuiIO &io = ImGui::GetIO();
    if (_pressKey != 0) {
        // (dev, presskey) down at once, up when its time is over: ImGui sees it from the next frame
        if (!_pressDown) {
            io.AddKeyEvent(static_cast<ImGuiKey>(_pressKey), true);
            _pressDown = true;
        } else if ((_pressFor -= dt) <= 0.0f) {
            io.AddKeyEvent(static_cast<ImGuiKey>(_pressKey), false);
            _pressKey = 0;
            _pressDown = false;
        }
    }
    _size = glm::ivec2(static_cast<int>(io.DisplaySize.x), static_cast<int>(io.DisplaySize.y));
    {
        // V7D: the bench's text keeps its share of the screen at any resolution: the engine's scale
        // at 1280 by 720, more above (by the narrower of the two: a 4:3 screen's lines fit across it);
        // given back when the bench closes
        auto &style = ImGui::GetStyle();
        if (!_fontScaleBefore) {
            _fontScaleBefore = style.FontScaleMain;
        }
        style.FontScaleMain = *_fontScaleBefore * _tuning.uiScale * std::clamp(std::min(io.DisplaySize.y / 720.0f, io.DisplaySize.x / 1280.0f), 0.75f, 4.0f);
    }
    if (!_sceneBuilt) {
        buildScene();
    }
    syncScene(dt);
    // The bench covers the game's own pointer, so the overlay draws one.
    io.MouseDrawCursor = true;
    ImGui::SetMouseCursor(ImGuiMouseCursor_Arrow);
    if (_texture) {
        // The scene's texture is drawn bottom up.
        ImGui::GetBackgroundDrawList()->AddImage(ImTextureRef(static_cast<ImTextureID>(_texture->nameGL())), ImVec2(0.0f, 0.0f), io.DisplaySize,
                                                 ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f));
    }
    if ((_viewName != kDrawer || _chestOpen) && fitsScreen(_viewName) &&
        (_fittedSize != _size || _fittedEnv != envSet() || (_viewName == kInternals && _fittedCandidates != _crystalCandidates.size()) ||
         (_viewName == kInternals && _internalsRegion == InternalsRegion::Mechanism && mechanicsExtent() != _fittedMechanics)) && _size.x > 0) {
        // the screen changed shape, or (V7I) the workspace's models came in after the view was fitted, as
        // they do when the bench opens again: fitted again, at once
        const View fitted = homeView(_viewName, _shiftTo);
        _view.distance = fitted.distance;
        _view.focus = fitted.focus;
        _viewTo = fitted;
        _shiftFrom = _shiftTo;
        _fittedSize = _size;
        _fittedEnv = envSet();
        _fittedCandidates = _crystalCandidates.size();
        _fittedMechanics = mechanicsExtent();
    }
    if (_editor && _editor->active()) {
        // V7E: rearranging: the editor has the mouse, the keys and the panels; nothing is crafted
        _editor->update(dt);
        return;
    }
    handleMouse();
    for (int view = 0; view < kViewCount; ++view) {
        if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_F1 + view), false)) {
            if (view == kDrawer) {
                openChest(_chestCategory, _chestFits);
            } else if (view == kInspect) {
                enterInspection();
            } else {
                setView(view);
            }
        }
    }
    // 2026-12-02 (the user): A and D, or Left and Right, put the part before or after on the hilt, as stepping
    // through the case's line (its page follows, the next page of the same kind at the line's end); Q and E
    // show the kind before or after; W and S turn the hilt about its axis while held (Shift slower). The case
    // opens on its kind if it was shut. Held keys repeat. (Since 2026-11-29 only Left/Right and Q/E, and
    // only with the case already open; the hilt turned on [ and ].)
    if (!_assembly && !io.WantTextInput) {
        const bool back = ImGui::IsKeyPressed(ImGuiKey_LeftArrow) || ImGui::IsKeyPressed(ImGuiKey_A);
        const bool on = ImGui::IsKeyPressed(ImGuiKey_RightArrow) || ImGui::IsKeyPressed(ImGuiKey_D);
        if (back != on) {
            if (auto failure = stepPartByKey(back ? -1 : 1)) {
                _message = "Refused: " + *failure;
            }
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Q, false) != ImGui::IsKeyPressed(ImGuiKey_E, false)) {
            stepKind(ImGui::IsKeyPressed(ImGuiKey_Q, false) ? -1 : 1);
        }
    }
    if (!_assembly && !io.WantTextInput && _layout.components().size() > 0) {
        const float turning = (ImGui::IsKeyDown(ImGuiKey_W) ? 1.0f : 0.0f) - (ImGui::IsKeyDown(ImGuiKey_S) ? 1.0f : 0.0f);
        if (turning != 0.0f) {
            // up turns it up and over, as a Ctrl-drag upward does
            setHiltRoll(_hiltRoll + turning * (io.KeyShift ? 40.0f : 120.0f) * dt, true);
        }
        const float step = io.KeyShift ? 5.0f : 15.0f;
        if (ImGui::IsKeyPressed(ImGuiKey_LeftBracket)) {
            _hiltRoll -= step;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_RightBracket)) {
            _hiltRoll += step;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Backslash, false)) {
            _hiltRoll = std::round(_hiltRoll / 360.0f) * 360.0f;
        }
    }
    if (_assembly && ImGui::IsKeyPressed(ImGuiKey_Space, false)) {
        skipAssembly();
    }
    // V4D: Escape, or Backspace, goes back one step: out of inspection, out of a bin, off a selection.
    if (!_assembly && _tuning.loosePreparation && !io.WantTextInput &&
        (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_Backspace, false))) {
        stepBack();
    }
    if (!_assembly) {
        drawLabels();
    }
    // V4B: the assembly, and an open tray, have the screen to themselves, but for their own controls.
    // V7I: the panel along the bottom measures itself (none: 0), for what must stand clear of it
    _bottomHeight = 0.0f;
    if (_assembly) {
        drawAssemblyControls();
    } else if (_tuning.loosePreparation && inspecting()) {
        drawInspection();
    } else if (!_tuning.loosePreparation) {
        drawBar();
    } else if (!_chestOpen) {
        drawStrip();
        if (isOpen() && _showDevelopment) {
            drawDevelopment();
        }
    }
    // Inspecting the hilt, the side panels stand aside.
    if (isOpen() && _showStorage && !inspecting() && !_assembly) {
        drawStorage();
    }
    // An open drawer has the screen to itself: the internals list stands aside with the other panels.
    // V8: in architecture D the internals are chosen on the bench itself; the list is a developer's
    // V8B: the crystals' and the mechanism's own panels, in their regions
    if (isOpen() && _viewName == kInternals && !inspecting() && !_chestOpen && !_assembly && _tuning.internalsSet >= 1) {
        if (_internalsRegion == InternalsRegion::Crystals) {
            drawCrystalsPanel();
        } else {
            drawMechanismPanel();
        }
    }
    if (isOpen() && _showInternals && !inspecting() && !_chestOpen && !_assembly && (_tuning.internalsSet == 0 || _showDevelopment)) {
        drawInternals();
        if (isOpen() && !_showInternals && _viewName == kInternals) {
            // Its window was shut: back to the bench.
            closeInternals();
        }
    }
    if (isOpen() && _chestOpen && !inspecting() && !_assembly) {
        drawDrawer();
    }
    if (isOpen() && !_assembly && !_chestOpen && !(_tuning.loosePreparation && inspecting())) {
        drawSelection();
    }
    if (isOpen() && !_assembly && _selectedFitting >= 0) {
        drawFittingSelection();
    }
    if (isOpen() && _showTuning) {
        drawTuning();
    }
}

void LightsaberWorkbench::render() {
    if (!isOpen() || !_sceneBuilt || _size.x <= 0 || _size.y <= 0) {
        return;
    }
    auto &graph = _game.services().scene.graphs.get(kScene);
    _game.services().graphics.context.withBlendMode(BlendMode::None, [this, &graph]() {
        _texture = &graph.render(_size);
    });
}

// PANELS

namespace {

// V7I: the next item on this line if it fits in the window, else on the next line: the bars wrap
// rather than run off the screen in a small window.
std::string visibleLabel(const std::string &label) {
    const auto hidden = label.find("##");
    return hidden == std::string::npos ? label : label.substr(0, hidden);
}

void flow(const std::string &label, bool button = true) {
    const ImGuiStyle &style = ImGui::GetStyle();
    const float width = ImGui::CalcTextSize(visibleLabel(label).c_str()).x + (button ? style.FramePadding.x * 2.0f : 0.0f);
    const float right = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
    if (ImGui::GetItemRectMax().x + style.ItemSpacing.x + width <= right) {
        ImGui::SameLine();
    }
}

} // namespace

void LightsaberWorkbench::drawLabels() {
    auto *draw = ImGui::GetBackgroundDrawList();
    auto label = [this, draw](const glm::vec3 &point, const std::string &text, ImU32 colour) {
        const auto screen = toScreen(point);
        if (!screen) {
            return;
        }
        const ImVec2 size = ImGui::CalcTextSize(text.c_str());
        // V7I: a thing off the screen, or behind the bar, is not named; one near an edge is named whole on the screen
        const ImVec2 display = ImGui::GetIO().DisplaySize;
        const float above = display.y - _bottomHeight;
        if (screen->x < 0.0f || screen->x > display.x || screen->y < 0.0f || screen->y > above) {
            return;
        }
        const ImVec2 at(std::clamp(screen->x - size.x * 0.5f, 6.0f, std::max(6.0f, display.x - size.x - 6.0f)),
                        std::clamp(screen->y - size.y - 4.0f, 4.0f, std::max(4.0f, above - size.y - 4.0f)));
        draw->AddRectFilled(ImVec2(at.x - 4.0f, at.y - 2.0f), ImVec2(at.x + size.x + 4.0f, at.y + size.y + 2.0f), kLabelBack, 3.0f);
        draw->AddText(at, colour, text.c_str());
    };
    std::vector<Slot> places;
    std::vector<std::vector<Slot>> joints;
    layOut(places, joints);
    const auto &structure = _layout.structure();
    if (!_previewNode || !_previewSolid) {
        for (size_t place = 0; place < places.size(); ++place) {
            if (_layout.parts()[place].empty() && (!_tuning.loosePreparation || static_cast<int>(place) == _hoveredPlace)) {
                // Staggered, so that short empty places' names don't run together.
                label(fixtureStart() + glm::vec3(places[place].start + places[place].length * 0.5f, 0.0f, 0.045f + 0.03f * (place % 2)), structure[place],
                      kLabelEmpty);
            }
        }
        const auto unjoined = misfits();
        if (!unjoined.empty()) {
            label(fixtureStart() + glm::vec3(0.15f, 0.0f, 0.11f), "does not join: " + unjoined.front(), kLabelMisfit);
        }
    }
    const auto inspected = _tuning.loosePreparation && inspecting() ? designParts() : std::vector<DesignPart>();
    auto name = [this, &label, &inspected](int id, ImU32 colour) {
        const auto *shown = piece(id);
        if (!shown) {
            return;
        }
        std::string text = shown->component + " (" + shown->category + ")";
        if (shown->made) {
            text += " - made to measure";
        } else if (shown->fromLightsaber) {
            text += " - the lightsaber's own";
        } else if (isCandidate(*shown)) {
            text += " - to compare";
        }
        if (_tuning.loosePreparation && inspecting()) {
            // Inspecting, it is named where it is in the hilt.
            for (const auto &part : inspected) {
                if (part.piece == id) {
                    label(glm::vec3(part.transform * glm::vec4(0.0f, 0.0f, lengthOf(part.component) * 0.5f, 1.0f)) + glm::vec3(0.0f, 0.0f, 0.035f), text, colour);
                    return;
                }
            }
        }
        if (_tuning.loosePreparation && (shown->where == Piece::Where::Place || shown->where == Piece::Where::Joint)) {
            // In the provisional hilt: named over its middle.
            label(shown->position + shown->orientation * glm::vec3(0.0f, 0.0f, lengthOf(shown->component) * 0.5f) + glm::vec3(0.0f, 0.0f, 0.04f), text, colour);
            return;
        }
        // V4D: on the V2 bench everything lies; the V1 bench stands what waits on its tray.
        const bool upright = !_tuning.loosePreparation && (shown->where == Piece::Where::Tray || shown->where == Piece::Where::Pad);
        const float height = shown->category == kCrystal ? kCrystalLength : lengthOf(shown->component);
        label(shown->position + glm::vec3(0.0f, 0.0f, upright ? height + 0.03f : 0.06f), text, colour);
    };
    if (_hovered != _selected) {
        name(_hovered, kLabelText);
    }
    name(_selected, kLabelEmpty);
    if (_hoveredCloth && !inspecting()) {
        label(_tuning.crystalPad + glm::vec3(0.0f, 0.0f, 0.05f), "internals", kLabelText);
    }
    if (_hoveredHilt && !inspecting()) {
        label(fixtureStart() + glm::vec3(hiltLength() * 0.5f, 0.0f, 0.07f), "inspect", kLabelText);
    }
    // V8: what lies in the internals' regions, under the pointer
    if (_viewName == kInternals && !_assembly) {
        if (_hoveredCandidate >= 0 && _hoveredCandidate < static_cast<int>(_crystalCandidates.size()) && _crystalCandidates[_hoveredCandidate].node) {
            const auto &candidate = _crystalCandidates[_hoveredCandidate];
            label(glm::vec3(candidate.node->absoluteTransform()[3]) + glm::vec3(0.0f, 0.0f, 0.018f),
                  itemName(candidate.tag) + (candidate.colour ? " - colour crystal" : " - power crystal") + ": click to set it, twice to look closer", kLabelText);
        }
        if (_hoveredRole >= 0 && _hoveredRole < static_cast<int>(_roleNodes.size()) && _roleNodes[_hoveredRole].node) {
            const int slot = kInternalRoles[_hoveredRole].slot;
            const auto chosen = slot >= 0 ? chosenInternal(slot) : std::nullopt;
            std::string text = std::string(kInternalRoles[_hoveredRole].name) + (_hoveredRole == kRoleCrystalTwo ? " 2" : "");
            text += chosen ? ": " + itemName(*chosen) : "";
            label(glm::vec3(_roleNodes[_hoveredRole].node->absoluteTransform()[3]) + glm::vec3(0.0f, 0.0f, 0.02f), text, kLabelText);
        }
    }
    // The chest while it is pointed at, and the component under the mouse in its open drawer.
    if (_tuning.loosePreparation && !inspecting()) {
        if (!_chestOpen) {
            if (_hoveredChest) {
                label(chestFront() + glm::vec3(0.0f, 0.0f, 0.07f), "parts chest", kLabelText); // on its front: higher, it was off the top of the bench view
            }
        } else if (_hoveredDrawerItem >= 0 && _hoveredDrawerItem < static_cast<int>(_drawerItems.size())) {
            const auto &item = _drawerItems[_hoveredDrawerItem];
            auto catalogue = _game.services().resource.twoDas.get(kLightsaberPartsTable);
            std::string sizes;
            for (int row = 0; catalogue && row < catalogue->getRowCount(); ++row) {
                if (boost::iequals(catalogue->getString(row, "model"), item.component)) {
                    const auto upper = catalogue->getString(row, "top");
                    const auto lower = catalogue->getString(row, "bottom");
                    sizes = " " + (upper.empty() ? std::string("-") : upper) + "/" + (lower.empty() ? std::string("-") : lower);
                }
            }
            const int left = available(item.component);
            const auto fit = fitOf(item.component);
            const auto &fittings = _layout.fittings();
            const bool chosen = std::any_of(fittings.begin(), fittings.end(), [&item](const auto &fitting) { return fitting.component == item.component; }) ||
                                std::any_of(_pieces.begin(), _pieces.end(), [&item](const Piece &piece) {
                return piece.where == Piece::Where::Place && piece.component == item.component;
            });
            std::string text = item.component + sizes;
            char length[32];
            // V7D: the part's own extent, end to end: its joint ("top") height is not its length
            // (pommel G's top joint is at its foot: it read 0 mm)
            std::snprintf(length, sizeof(length), ", %.0f mm", extentOf(item.component) * 1000.0f);
            text += length;
            text += left < 0 ? "" : ", " + std::to_string(left) + " left";
            text += chosen ? " - in the design" : fit.kind == Fit::Kind::Adapted ? " - fits by a transition" : fit.kind == Fit::Kind::Cannot ? " - cannot go in" : "";
            label(glm::vec3(drawerTransform() * glm::vec4(item.position + glm::vec3(0.0f, 0.0f, 0.06f), 1.0f)), text,
                  fit.kind == Fit::Kind::Cannot ? kLabelMisfit : left == 0 ? kLabelEmpty : kLabelText);
        }
        // V7I: every kind at once: each kind named over its first part in view, so where one ends and the next
        // begins can be seen
        if (_chestOpen && _chestFits < 0 && _chestCategory == kChestEveryKind) {
            std::string previous;
            for (int index = 0; index < static_cast<int>(_drawerItems.size()); ++index) {
                const auto &item = _drawerItems[index];
                if (item.category != previous && index != _hoveredDrawerItem) {
                    label(glm::vec3(drawerTransform() * glm::vec4(item.position + glm::vec3(0.0f, 0.0f, 0.035f), 1.0f)), kindsOf(item.category), kLabelKind);
                }
                previous = item.category;
            }
        }
    }
    if (_storage && !_tuning.loosePreparation) {
        label(_tuning.storagePosition + glm::vec3(0.0f, 0.0f, 0.42f), "storage", kLabelText);
    }
}

void LightsaberWorkbench::drawBar() {
    // V2 keeps the bar low on the left, off the chest at the bench's rear left.
    // V4C: top left, over the wall, off the mat and the shelf's bins.
    ImGui::SetNextWindowPos(ImVec2(10.0f, 10.0f), ImGuiCond_FirstUseEver);
    ImGui::Begin("Lightsaber workbench - PROTOTYPE", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::TextColored(kPrototypeColour, "PROTOTYPE, development only.");
    const auto &lightsaber = _layout.lightsaber();
    const Stage now = stage();
    const std::string name = lightsaber ? lightsaber->tag() + " (" + lightsaber->lightsaberConstruction()->identity.substr(0, 8) + ")" : "";
    if (now == Stage::Complete) {
        ImGui::TextColored(kReadyColour, "CONSTRUCTION COMPLETE");
        ImGui::TextUnformatted((name + " is built and in the inventory.").c_str());
        if (ImGui::Button("Finish")) {
            finish();
            ImGui::End();
            return;
        }
        ImGui::SameLine();
        if (ImGui::Button("Continue modifying")) {
            continueModifying();
        }
        ImGui::SameLine();
        if (ImGui::Button("Inspect hilt")) {
            enterInspection();
        }
        ImGui::TextDisabled("Finish leaves the bench. Continue keeps working on this same lightsaber.");
        ImGui::End();
        return;
    }
    ImGui::TextUnformatted((now == Stage::New ? "New " + typeName(_layout.itemType()) + " lightsaber: not built yet"
                            : now == Stage::Pending ? "Modifying " + name + ": changes not applied yet"
                                                    : "Modifying " + name + ": no changes")
                               .c_str());
    const auto refusal = refusalShown();
    std::string missing;
    for (size_t place = 0; place < _layout.parts().size(); ++place) {
        if (_layout.parts()[place].empty()) {
            missing += (missing.empty() ? "" : ", ") + _layout.structure()[place];
        }
    }
    const auto unjoined = misfits();
    const bool changed = _layout.hasChanges();
    ImGui::PushTextWrapPos(430.0f);
    if (!changed) {
        ImGui::TextColored(kReadyColour, "Built and in the inventory. Select a part, or choose a crystal, to modify it.");
    } else if (!unjoined.empty()) {
        ImGui::TextColored(kRefusalColour, "Cannot be joined: %s", unjoined.front().c_str());
    } else if (!missing.empty()) {
        ImGui::TextColored(kPrototypeColour, "Incomplete: still needs %s", missing.c_str());
    } else if (refusal) {
        ImGui::TextColored(kRefusalColour, "Cannot build yet: %s", refusal->c_str());
    } else {
        ImGui::TextColored(kReadyColour, now == Stage::New ? "Ready to build." : "Ready to apply the changes.");
    }
    ImGui::PopTextWrapPos();
    // Only what would change something is offered.
    if (_tuning.loosePreparation && (now == Stage::New || now == Stage::Pending)) {
        // V4A: the hilt's readiness, told; one action begins construction.
        ImGui::TextColored(hiltReady() ? kReadyColour : kPrototypeColour, hiltReady() ? "Hilt design ready." : "Hilt design not complete yet.");
    }
    if (_tuning.loosePreparation && now == Stage::New) {
        ImGui::BeginDisabled(refusal.has_value());
        if (ImGui::Button("Begin construction")) {
            beginConstruction();
        }
        ImGui::SameLine();
        if (ImGui::SmallButton("at once")) {
            beginConstruction(AssemblyMode::Skip);
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Abandon and close")) {
            close();
            ImGui::End();
            return;
        }
    } else if (now == Stage::New) {
        ImGui::BeginDisabled(refusal.has_value());
        if (ImGui::Button("Build lightsaber")) {
            confirm();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Abandon and close")) {
            close();
            ImGui::End();
            return;
        }
    } else if (now == Stage::Pending) {
        ImGui::BeginDisabled(refusal.has_value());
        if (_tuning.loosePreparation) {
            if (ImGui::Button("Begin construction")) {
                beginConstruction();
            }
            ImGui::SameLine();
            if (ImGui::SmallButton("in full")) {
                beginConstruction(AssemblyMode::Full);
            }
        } else if (ImGui::Button("Apply changes")) {
            confirm();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ImGui::Button("Discard changes")) {
            discardChanges();
        }
        ImGui::SameLine();
        if (ImGui::Button("Close, discarding changes")) {
            close();
            ImGui::End();
            return;
        }
        ImGui::PushTextWrapPos(430.0f);
        ImGui::TextDisabled("Discarding changes leaves the lightsaber as built; it is never undone.");
        ImGui::PopTextWrapPos();
    } else {
        if (ImGui::Button("Finish")) {
            finish();
            ImGui::End();
            return;
        }
        ImGui::SameLine();
        if (ImGui::Button("Inspect hilt")) {
            enterInspection();
        }
    }
    auto switches = [this, &refusal]() {
        ImGui::BeginDisabled(refusal.has_value());
        bool preview = _preview && !refusal;
        if (ImGui::Checkbox("Preview", &preview)) {
            setPreview(preview);
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        bool lit = _lit;
        if (ImGui::Checkbox("Lit", &lit)) {
            setLit(lit);
        }
        ImGui::SameLine();
        bool exploded = _exploded;
        if (ImGui::Checkbox("Apart", &exploded)) {
            setExploded(exploded);
        }
    };
    if (!_tuning.loosePreparation) {
        ImGui::SameLine();
        switches();
    }
    if (_tuning.loosePreparation) {
        // The parts chest, and the internals.
        if (ImGui::SmallButton(_chestOpen ? "Parts case (shut)" : "Parts case")) {
            if (_chestOpen) {
                closeChest();
            } else {
                openChest();
            }
        }
        ImGui::SameLine();
        if (ImGui::SmallButton(_showInternals ? "Internals (shown)" : "Internals")) {
            _showInternals = !_showInternals;
        }
    }
    // V2 keeps the views and the panels' switches folded away, the bar small.
    // V4D: the bench, a bin, the hilt and the construction are the game's views, reached by what is
    // clicked; the rest are for development.
    const bool more = !_tuning.loosePreparation || ImGui::TreeNode("Development views and panels");
    if (more) {
        for (int view = 0; view < kViewCount; ++view) {
            if (view > 0) {
                ImGui::SameLine();
            }
            if (ImGui::SmallButton(kViewNames[view])) {
                if (view == kDrawer) {
                    openChest(_chestCategory, _chestFits);
                } else if (view == kInspect) {
                    enterInspection();
                } else {
                    setView(view);
                }
            }
        }
        ImGui::Checkbox("Storage", &_showStorage);
        ImGui::SameLine();
        ImGui::Checkbox("Internals", &_showInternals);
        ImGui::SameLine();
        ImGui::Checkbox("Tuning", &_showTuning);
        if (_tuning.loosePreparation) {
            switches();
            ImGui::TreePop();
        }
    }
    if (!_message.empty()) {
        ImGui::PushTextWrapPos(430.0f);
        ImGui::TextUnformatted(_message.c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::TextDisabled("(controls)");
    if (ImGui::IsItemHovered()) {
        if (_tuning.loosePreparation) {
            ImGui::SetTooltip("Click a part of the hilt, or the parts case, to open the case on its kind; click a part in it to put it on the hilt.\n"
                              "Shift-click one, or switch on Bring out to compare, to put it on the mat as a candidate instead.\n"
                              "Click a candidate on the mat to use it: the part it replaces stays there as a candidate.\n"
                              "Shift-click a part on the mat to put it back in storage.\n"
                              "Click the hilt on the cradle to inspect it; there, click a part to select it. Escape goes back.\n"
                              "Choose the crystal and the upgrades under Internals.\n"
                              "A/D or Left/Right: the part before or after; Q/E: the kind before or after; W/S: turn the hilt (Shift slower).\n"
                              "The wheel zooms.");
        } else
        ImGui::SetTooltip("Click a component to select it; click it again to install it or take it out.\n"
                          "With a staged component selected, click the fixture to install it.\n"
                          "With an installed one selected, click the tray to take it out.\n"
                          "Click the cabinet to open storage.\n"
                          "Right drag turns the view, middle drag slides it, the wheel zooms. F1 to F5 are the views.");
    }
    ImGui::End();
}

void LightsaberWorkbench::drawStorage() {
    // The panels keep to the right, off the tray, the fixture and the cabinet.
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(display.x - 370.0f, 10.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(360.0f, std::min(470.0f, display.y - 20.0f)), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Storage (external components)", &_showStorage)) {
        bool unlimited = _ledger.isUnlimited();
        if (ImGui::Checkbox("Unlimited (development)", &unlimited)) {
            _ledger.setUnlimited(unlimited);
        }
        ImGui::Text("On the tray: %d of %d", stagedFromStorage(), _tuning.maxStaged);
        auto catalogue = _game.services().resource.twoDas.get(kLightsaberPartsTable);
        auto categories = _layout.structure();
        categories.push_back(kAdapter);
        for (const auto &category : categories) {
            if (!ImGui::CollapsingHeader(category.c_str(), ImGuiTreeNodeFlags_DefaultOpen)) {
                continue;
            }
            for (const auto &component : _layout.componentsOf(category)) {
                std::string sizes;
                for (int row = 0; catalogue && row < catalogue->getRowCount(); ++row) {
                    if (boost::iequals(catalogue->getString(row, "model"), component)) {
                        const auto top = catalogue->getString(row, "top");
                        const auto bottom = catalogue->getString(row, "bottom");
                        sizes = (top.empty() ? "-" : top) + "/" + (bottom.empty() ? "-" : bottom);
                    }
                }
                const int left = available(component);
                ImGui::BeginDisabled(left == 0);
                if (ImGui::SmallButton(("Use##" + component).c_str())) {
                    use(component);
                }
                ImGui::EndDisabled();
                ImGui::SameLine();
                const bool can = left != 0 && stagedFromStorage() < _tuning.maxStaged;
                ImGui::BeginDisabled(!can);
                if (ImGui::SmallButton(("Stage##" + component).c_str())) {
                    if (auto failure = stage(component)) {
                        _message = "Refused: " + *failure;
                    } else if (_tuning.cameraFollows) {
                        setView(kStaging);
                    }
                }
                ImGui::EndDisabled();
                ImGui::SameLine();
                // Before it is tried: whether it would go in as the lightsaber is now.
                const auto fit = fitOf(component);
                const ImVec4 colour = fit.kind == Fit::Kind::Fits ? kReadyColour : fit.kind == Fit::Kind::Adapted ? kAdaptedColour : kRefusalColour;
                const char *mark = fit.kind == Fit::Kind::Fits ? "fits" : fit.kind == Fit::Kind::Adapted ? "fits~" : "no";
                if (left < 0) {
                    ImGui::Text("%s %s", component.c_str(), sizes.c_str());
                } else {
                    ImGui::Text("%s %s x%d", component.c_str(), sizes.c_str(), left);
                }
                ImGui::SameLine();
                ImGui::TextColored(colour, "%s", mark);
                if (ImGui::IsItemHovered() && !fit.detail.empty()) {
                    ImGui::SetTooltip("%s", fit.detail.c_str());
                }
            }
        }
        ImGui::TextDisabled("Use: straight in. Stage: to the tray.");
        ImGui::TextDisabled("fits~: a transition is made to measure.");
        ImGui::TextDisabled("Sizes are top/bottom connectors.");
    }
    ImGui::End();
}

void LightsaberWorkbench::drawInternals() {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(display.x - 540.0f, display.y - 250.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(530.0f, 240.0f), ImGuiCond_FirstUseEver);
    if (_tuning.loosePreparation) {
        // Composition pass: left, under the strip; the internals' view has the cloth on the right.
        ImGui::SetNextWindowPos(ImVec2(10.0f, 10.0f), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(560.0f, 0.0f), ImGuiCond_Always);
    }
    if (_tuning.loosePreparation && ImGui::Begin("Internals", &_showInternals)) {
        // EXPERIMENT (V2C): every slot at once, as built and as chosen; a choice is made in its list.
        auto nameOf = [this](const std::optional<std::string> &tag) -> std::string {
            if (!tag) {
                return "-";
            }
            auto leader = _game.party().getLeader();
            auto inventory = leader ? _game.party().sharedInventoryReceiver(leader) : nullptr;
            const auto carried = inventory ? inventory->getItemByTag(*tag) : nullptr;
            std::string name = carried && !carried->localizedName().empty() ? carried->localizedName() : *tag;
            // TSL's names may begin with a note in braces, which the game never shows.
            if (!name.empty() && name.front() == '{' && name.find('}') != std::string::npos) {
                name = name.substr(name.find('}') + 1);
            }
            return name;
        };
        if (ImGui::BeginTable("internals", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV)) {
            ImGui::TableSetupColumn("Slot", ImGuiTableColumnFlags_WidthFixed, 110.0f);
            ImGui::TableSetupColumn("As built", ImGuiTableColumnFlags_WidthFixed, 150.0f);
            ImGui::TableSetupColumn("Chosen");
            ImGui::TableHeadersRow();
            // The colour crystal: the work's own choice.
            const auto own = std::find_if(_pieces.begin(), _pieces.end(), [](const Piece &piece) { return piece.category == kCrystal && piece.fromLightsaber; });
            const auto chosen = std::find_if(_pieces.begin(), _pieces.end(), [](const Piece &piece) { return piece.category == kCrystal && !piece.fromLightsaber; });
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::TextUnformatted("Colour crystal");
            ImGui::TableSetColumnIndex(1);
            ImGui::TextUnformatted(own != _pieces.end() ? nameOf(own->component).c_str() : "-");
            ImGui::TableSetColumnIndex(2);
            // V7I: chosen but not yet set in the hilt (on the cloth): said so, and choosing it again sets it
            const bool chosenLoose = chosen != _pieces.end() && chosen->where == Piece::Where::Pad;
            const std::string shown = chosen != _pieces.end() ? nameOf(chosen->component) + (chosenLoose ? " (not set)" : "")
                                      : own != _pieces.end() ? "(as built)"
                                                             : "none yet";
            ImGui::SetNextItemWidth(-1.0f);
            // What the list needs, read before anything is chosen: choosing changes the pieces.
            const bool hasOwn = own != _pieces.end();
            const int chosenId = chosen != _pieces.end() ? chosen->id : 0;
            const std::string chosenTag = chosen != _pieces.end() ? chosen->component : std::string();
            std::optional<std::string> pickedCrystal;
            bool backToBuilt = false;
            if (ImGui::BeginCombo("##colour", shown.c_str())) {
                if (hasOwn && ImGui::Selectable("(as built)", chosenId == 0) && chosenId != 0) {
                    backToBuilt = true;
                }
                for (const auto &crystal : _layout.crystalsCarried()) {
                    const std::string label = nameOf(crystal->tag()) + " x" + std::to_string(crystal->stackSize()) + "##" + crystal->tag();
                    const bool now = chosenId != 0 && boost::iequals(chosenTag, crystal->tag());
                    if (ImGui::Selectable(label.c_str(), now) && (!now || chosenLoose)) {
                        pickedCrystal = crystal->tag();
                    }
                    if (ImGui::IsItemHovered() && !crystal->descIdentified().empty()) {
                        ImGui::SetTooltip("%s", crystal->descIdentified().c_str());
                    }
                }
                ImGui::EndCombo();
            }
            // Acted on once the list is closed.
            if (backToBuilt) {
                release(chosenId);
            } else if (pickedCrystal && chosenLoose && boost::iequals(*pickedCrystal, chosenTag)) {
                // V7I: the one chosen, chosen again: set in the hilt
                if (auto failure = install(chosenId)) {
                    _message = "Refused: " + *failure;
                } else {
                    _message = "Set colour crystal " + chosenTag + " in the hilt";
                }
            } else if (pickedCrystal) {
                // Chosen is enough: it lies loose by the pad, in the design already.
                if (auto failure = chooseCrystal(*pickedCrystal)) {
                    _message = "Refused: " + *failure;
                } else if (auto failure = install(_selected)) {
                    _message = "Refused: " + *failure;
                }
            }
            // The other slots: the game's upgrades.
            for (const auto &slot : internalSlots()) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(slot.name.c_str());
                ImGui::TableSetColumnIndex(1);
                const auto built = builtInternal(slot.slot);
                ImGui::TextUnformatted(nameOf(built).c_str());
                ImGui::TableSetColumnIndex(2);
                const auto now = chosenInternal(slot.slot);
                const bool changed = _internalChoices.count(slot.slot) > 0;
                const auto candidates = internalCandidates(slot.slot);
                const std::string preview = changed ? (now ? nameOf(now) : "none") : built ? "(as built)" : candidates.empty() ? "none carried" : "none";
                ImGui::SetNextItemWidth(-1.0f);
                if (ImGui::BeginCombo(("##slot" + std::to_string(slot.slot)).c_str(), preview.c_str())) {
                    if (built && ImGui::Selectable("(as built)", !changed)) {
                        chooseInternal(slot.slot, built);
                    }
                    if (ImGui::Selectable("none", changed && !now)) {
                        chooseInternal(slot.slot, std::nullopt);
                    }
                    for (const auto &candidate : candidates) {
                        const std::string label = nameOf(candidate->tag()) + " x" + std::to_string(candidate->stackSize()) + "##" + candidate->tag();
                        if (ImGui::Selectable(label.c_str(), changed && now && boost::iequals(*now, candidate->tag()))) {
                            if (auto failure = chooseInternal(slot.slot, candidate->tag())) {
                                _message = "Refused: " + *failure;
                            }
                        }
                        if (ImGui::IsItemHovered() && !candidate->descIdentified().empty()) {
                            ImGui::SetTooltip("%s", candidate->descIdentified().c_str());
                        }
                    }
                    ImGui::EndCombo();
                }
            }
            ImGui::EndTable();
        }
        ImGui::TextDisabled(_game.isTSL() ? "TSL: two crystals, a lens, an emitter and an energy cell besides the colour crystal."
                                          : "KotOR: two crystals besides the colour crystal.");
        ImGui::TextDisabled("Chosen internals lie by the pad; nothing is taken from the party until the work is applied.");
    }
    if (_tuning.loosePreparation) {
        ImGui::End();
        return;
    }
    if (ImGui::Begin("Internals: the crystal", &_showInternals)) {
        auto upcrystals = _game.services().resource.twoDas.get("upcrystals");
        const auto crystals = _layout.crystalsCarried();
        if (crystals.empty()) {
            ImGui::TextUnformatted("The party carries no crystal that colours this lightsaber.");
        } else if (ImGui::BeginTable("crystals", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV)) {
            ImGui::TableSetupColumn("Crystal");
            ImGui::TableSetupColumn("Carried");
            ImGui::TableSetupColumn("Makes");
            ImGui::TableSetupColumn("");
            ImGui::TableHeadersRow();
            for (const auto &crystal : crystals) {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted((crystal->localizedName().empty() ? crystal->tag() : crystal->localizedName() + " (" + crystal->tag() + ")").c_str());
                ImGui::TableSetColumnIndex(1);
                ImGui::Text("%d", crystal->stackSize());
                ImGui::TableSetColumnIndex(2);
                const auto colour = upcrystals ? crystalColourTemplate(*upcrystals, crystal->tag(), _layout.itemType()) : std::nullopt;
                ImGui::TextUnformatted(colour ? colour->c_str() : "-");
                ImGui::TableSetColumnIndex(3);
                if (ImGui::SmallButton(("Choose##" + crystal->tag()).c_str())) {
                    if (auto failure = chooseCrystal(crystal->tag())) {
                        _message = "Refused: " + *failure;
                    } else if (_tuning.cameraFollows) {
                        setView(kInternals);
                    }
                }
            }
            ImGui::EndTable();
        }
        ImGui::TextDisabled("Only the crystal chosen appears on the bench. Lenses, cells and internal emitters are not in this prototype.");
    }
    ImGui::End();
}

void LightsaberWorkbench::drawAssemblyControls() {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos(ImVec2(display.x * 0.5f, display.y - 12.0f), ImGuiCond_Always, ImVec2(0.5f, 1.0f));
    ImGui::SetNextWindowBgAlpha(0.6f);
    ImGui::Begin("Constructing", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove);
    const float total = _assembly->times.end;
    ImGui::ProgressBar(total > 0.0f ? std::min(1.0f, _assembly->time / total) : 1.0f, ImVec2(220.0f, 0.0f), "");
    ImGui::SameLine();
    if (ImGui::SmallButton("Skip (Space)")) {
        skipAssembly();
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Stop")) {
        stopAssembly();
    }
    ImGui::End();
}

// V4D: inspecting, the hilt has the screen: one small panel says what is looked at, and goes back.
void LightsaberWorkbench::drawInspection() {
    ImGui::SetNextWindowPos(ImVec2(10.0f, 10.0f), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.7f);
    ImGui::Begin("Inspecting", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove);
    const auto &lightsaber = _layout.lightsaber();
    const Stage now = stage();
    if (now == Stage::New) {
        ImGui::TextColored(kPrototypeColour, "Provisional design: not built yet.");
    } else if (now == Stage::Pending) {
        ImGui::TextColored(kPrototypeColour, "Provisional design: %s with changes not applied yet.", lightsaber->tag().c_str());
    } else {
        ImGui::TextColored(kReadyColour, "%s, as built.", lightsaber->tag().c_str());
    }
    if (ImGui::Button("Back (Esc)")) {
        leaveInspection();
        ImGui::End();
        return;
    }
    const auto *selected = piece(_selected);
    if (selected) {
        const auto categories = drawerCategories();
        const auto drawer = std::find(categories.begin(), categories.end(), selected->category);
        if (!selected->made && drawer != categories.end() && now != Stage::Complete) {
            ImGui::SameLine();
            if (ImGui::Button(selected->fromLightsaber ? "Replace from the chest" : "Choose another")) {
                openChest(selected->category);
                ImGui::End();
                return;
            }
        }
        if (!selected->made && preparing() && (selected->where == Piece::Where::Place || selected->where == Piece::Where::Joint)) {
            ImGui::SameLine();
            if (ImGui::Button("Set aside on the mat")) {
                const int id = selected->id;
                _selected = 0;
                if (auto failure = takeOut(id)) {
                    _message = "Refused: " + *failure;
                }
                ImGui::End();
                return;
            }
        }
        ImGui::Text("%s (%s)%s", selected->component.c_str(), selected->category.c_str(),
                    selected->made ? " - made to measure" : selected->fromLightsaber ? " - the lightsaber's own" : "");
    } else {
        ImGui::TextDisabled("Click a part to select it. Right drag turns it, the wheel zooms.");
    }
    ImGui::End();
}

// Composition pass: the bench's bar along the top of the screen, two lines: what is being made and
// how it stands; then what can be done. The hilt and what lies about it stay clear.
void LightsaberWorkbench::drawStrip() {
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    // Along the bottom of the screen, over the table's front edge: the bins at the top stay clear.
    ImGui::SetNextWindowPos(ImVec2(0.0f, display.y), ImGuiCond_Always, ImVec2(0.0f, 1.0f));
    ImGui::SetNextWindowSize(ImVec2(display.x, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.72f);
    ImGui::Begin("Lightsaber workbench - PROTOTYPE", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings);
    const auto &lightsaber = _layout.lightsaber();
    const Stage now = stage();
    const std::string name = lightsaber ? lightsaber->tag() + " (" + lightsaber->lightsaberConstruction()->identity.substr(0, 8) + ")" : "";
    const auto refusal = refusalShown();
    ImGui::TextColored(kPrototypeColour, "PROTOTYPE");
    ImGui::SameLine();
    if (now == Stage::Complete) {
        ImGui::TextColored(kReadyColour, "CONSTRUCTION COMPLETE");
        ImGui::SameLine();
        ImGui::TextUnformatted((name + " is built and in the inventory.").c_str());
    } else {
        ImGui::TextUnformatted((now == Stage::New ? "New " + typeName(_layout.itemType()) + " lightsaber"
                                : now == Stage::Pending ? "Modifying " + name + ": changes not applied"
                                                        : "Modifying " + name)
                                   .c_str());
        std::string missing;
        for (size_t place = 0; place < _layout.parts().size(); ++place) {
            if (_layout.parts()[place].empty()) {
                missing += (missing.empty() ? "" : ", ") + _layout.structure()[place];
            }
        }
        const auto unjoined = misfits();
        std::string state;
        ImVec4 colour = kReadyColour;
        if (!_layout.hasChanges() && !internalsChanged()) {
            state = "Built. Click a part of the hilt, the parts case or the internals to change it.";
        } else if (!unjoined.empty()) {
            state = "Cannot be joined: " + unjoined.front();
            colour = kRefusalColour;
        } else if (!missing.empty()) {
            state = "Needs " + missing;
            colour = kPrototypeColour;
        } else if (refusal) {
            state = "Cannot build yet: " + *refusal;
            colour = kRefusalColour;
        } else {
            state = now == Stage::New ? "Ready to build." : "Ready to apply the changes.";
        }
        // V7I: on this line if it fits; else on its own, wrapped: never cut off at the screen's edge
        flow(state, false);
        ImGui::PushStyleColor(ImGuiCol_Text, colour);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(state.c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    }
    if (!_message.empty()) {
        // V7I: on this line if it fits; else on its own, wrapped
        flow("| " + _message, false);
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("| %s", _message.c_str());
        ImGui::PopTextWrapPos();
    }
    // What can be done.
    if (now == Stage::Complete) {
        if (ImGui::Button("Finish")) {
            finish();
            ImGui::End();
            return;
        }
        flow("Continue modifying");
        if (ImGui::Button("Continue modifying")) {
            continueModifying();
        }
    } else if (now == Stage::New || now == Stage::Pending) {
        ImGui::BeginDisabled(refusal.has_value());
        if (ImGui::Button("Begin construction")) {
            beginConstruction();
        }
        flow(now == Stage::New ? "at once" : "in full");
        if (ImGui::SmallButton(now == Stage::New ? "at once" : "in full")) {
            beginConstruction(now == Stage::New ? AssemblyMode::Skip : AssemblyMode::Full);
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (now == Stage::Pending) {
            if (ImGui::Button("Discard changes")) {
                discardChanges();
            }
            ImGui::SameLine();
        }
        if (ImGui::Button(now == Stage::New ? "Abandon and close" : "Close, discarding")) {
            close();
            ImGui::End();
            return;
        }
    } else {
        if (ImGui::Button("Finish")) {
            finish();
            ImGui::End();
            return;
        }
    }
    flow("Inspect hilt");
    if (ImGui::Button("Inspect hilt")) {
        enterInspection();
    }
    ImGui::SameLine();
    flow("Parts case");
    if (ImGui::SmallButton("Parts case")) {
        openChest();
    }
    // V7I: a switch keeps its label and shows that it is on by its colour: a label that grew when
    // pressed reflowed the bar and moved the buttons under the pointer
    const auto toggle = [](const char *label, bool on) {
        flow(label);
        if (on) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.2f, 0.45f, 0.7f, 1.0f));
        }
        const bool pressed = ImGui::SmallButton(label);
        if (on) {
            ImGui::PopStyleColor();
        }
        return pressed;
    };
    if (toggle("Internals", _viewName == kInternals)) {
        if (_viewName == kInternals) {
            closeInternals();
        } else {
            openInternals();
        }
    }
    if (toggle("dev", _showDevelopment)) {
        _showDevelopment = !_showDevelopment;
    }
    // V7G: the hilt's turn about its axis (also Ctrl-drag on the hilt, [ and ], \\ to square it)
    {
        char turn[32];
        std::snprintf(turn, sizeof(turn), "| turn %.0f deg", std::remainder(_hiltRoll, 360.0f));
        flow(turn, false);
        ImGui::TextDisabled("%s", turn);
    }
    flow("<##turn");
    if (ImGui::SmallButton("<##turn")) {
        _hiltRoll -= 15.0f;
    }
    flow(">##turn");
    if (ImGui::SmallButton(">##turn")) {
        _hiltRoll += 15.0f;
    }
    flow("square");
    if (ImGui::SmallButton("square")) {
        _hiltRoll = std::round(_hiltRoll / 360.0f) * 360.0f;
    }
    if (_editor) {
        // V7E, developers only: arrange the presentation
        flow("Rearrange");
        if (ImGui::SmallButton("Rearrange")) {
            _editor->enter();
        }
    }
    _bottomHeight = ImGui::GetWindowSize().y;
    ImGui::End();
}

// The development views and switches, out of the way until asked for.
void LightsaberWorkbench::drawDevelopment() {
    ImGui::SetNextWindowPos(ImVec2(10.0f, 10.0f), ImGuiCond_FirstUseEver);
    ImGui::Begin("Development views and panels", &_showDevelopment, ImGuiWindowFlags_AlwaysAutoResize);
    for (int view = 0; view < kViewCount; ++view) {
        if (view > 0) {
            ImGui::SameLine();
        }
        if (ImGui::SmallButton(kViewNames[view])) {
            if (view == kDrawer) {
                openChest(_chestCategory, _chestFits);
            } else if (view == kInspect) {
                enterInspection();
            } else if (view == kInternals) {
                openInternals();
            } else {
                setView(view);
            }
        }
    }
    ImGui::Checkbox("Tuning", &_showTuning);
    ImGui::SameLine();
    // V4G: the ceremony of a first significant construction, for trying it: a story will ask for it.
    bool ceremony = _tuning.assemblyNewMode == 3;
    if (ImGui::Checkbox("Ceremonial construction", &ceremony)) {
        _tuning.assemblyNewMode = ceremony ? 3 : 0;
    }
    ImGui::SameLine();
    bool lit = _lit;
    if (ImGui::Checkbox("Lit", &lit)) {
        setLit(lit);
    }
    // V7I: wrapped, so that the panel stays within a small window
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + std::min(ImGui::GetFontSize() * 34.0f, ImGui::GetIO().DisplaySize.x * 0.5f));
    ImGui::TextDisabled("Click the parts chest to open it and a part in it to choose it; shift-click, or the chest's switch, brings a candidate out.");
    ImGui::TextDisabled("Click a candidate to use it; shift-click a part on the mat to put it back.");
    ImGui::TextDisabled("Click the hilt to inspect it; click the internals' cloth to choose the crystal and upgrades. Escape goes back.");
    ImGui::PopTextWrapPos();
    ImGui::End();
}

void LightsaberWorkbench::drawDrawer() {
    if (!_chestOpen) {
        return;
    }
    const auto categories = drawerCategories();
    const auto &structure = _layout.structure();
    const bool fitting = _chestFits >= 0 && _chestFits < static_cast<int>(structure.size());
    const ImVec2 display = ImGui::GetIO().DisplaySize;
    // V4D: along the bottom of the screen, whatever its height: under the drawer.
    ImGui::SetNextWindowPos(ImVec2(display.x * 0.5f, display.y - 8.0f), ImGuiCond_Always, ImVec2(0.5f, 1.0f));
    // no keyboard navigation: the arrow keys step the parts on the hilt (V6)
    ImGui::Begin("Parts case", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoNav);
    const int count = static_cast<int>(chestContents().size());
    const int pages = std::max(1, static_cast<int>(chestPages().size()));
    const auto page = drawerPage();
    const bool every = !fitting && _chestCategory == kChestEveryKind;
    // under every kind, the kind of the page shown
    const std::string shown = fitting ? kindsOf(structure[_chestFits]) + " that fit the hilt"
                              : every ? "every part" + [&]() {
                                    // V7I: every kind in view named, not the first alone
                                    std::vector<std::string> kinds;
                                    for (const auto &component : page) {
                                        const auto kind = kindsOf(_layout.categoryOf(component));
                                        if (std::find(kinds.begin(), kinds.end(), kind) == kinds.end()) {
                                            kinds.push_back(kind);
                                        }
                                    }
                                    return kinds.empty() ? std::string() : ", now " + boost::join(kinds, " and ");
                                }()
                                      : kindsOf(_chestCategory);
    if (_tuning.drawerScroll) {
        const int first = std::min(count, static_cast<int>(_rowTarget) + 1);
        const int last = std::min(count, static_cast<int>(_rowTarget) + trayWindow());
        ImGui::Text("Parts: %s, %d %s, %d-%d shown", shown.c_str(), count, count == 1 ? "kind" : "kinds", first, last);
    } else {
        ImGui::Text("Parts case: %s, %d %s, page %d of %d", shown.c_str(), count, count == 1 ? "kind" : "kinds", _drawerPage + 1, pages);
    }
    // PROTOTYPE (2026-11-29): the compositions to compare
    if (_showDevelopment) {
        // V7I: the experimental layouts are for developers: the dev switch on the bar shows them
        flow("  layout:", false);
        ImGui::TextDisabled("  layout:");
        for (const char *name : {"v6", "a", "b", "c", "c1", "c2", "c3", "c3p", "c3s", "c3k", "c3w", "c3g", "c3h"}) {
            flow(name);
            const bool current = _layoutName == name;
            if (current) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.2f, 0.45f, 0.7f, 1.0f));
            }
            if (ImGui::SmallButton((std::string(name) + "##layout").c_str())) {
                applyLayout(name);
            }
            if (current) {
                ImGui::PopStyleColor();
            }
        }
    }
    if (fitting && count == 0) {
        ImGui::TextDisabled("Nothing in the chest joins the parts either side as they are: see all the %s.", kindsOf(structure[_chestFits]).c_str());
    }
    // The tabs: what fits the place it was opened from, every kind (each its own pages), each kind.
    auto tab = [this](const std::string &name, bool current, const std::function<void()> &choose) {
        if (current) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.2f, 0.45f, 0.7f, 1.0f));
        }
        if (ImGui::SmallButton(name.c_str()) && !current) {
            choose();
        }
        if (current) {
            ImGui::PopStyleColor();
        }
        ImGui::SameLine();
    };
    if (fitting) {
        const std::string category = structure[_chestFits];
        const int place = _chestFits;
        tab("Fits here##tab", true, [this, category, place]() { openChest(category, place); });
    }
    tab("All##tab", every, [this]() { openChest(kChestEveryKind); });
    for (const auto &category : categories) {
        tab(kindsOf(category) + "##tab", !fitting && _chestCategory == category, [this, category]() { openChest(category); });
    }
    ImGui::NewLine();
    ImGui::BeginDisabled(_drawerPage == 0);
    if (ImGui::SmallButton("< page")) {
        turnDrawerPage(-1);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(_drawerPage + 1 >= pages);
    if (ImGui::SmallButton("page >")) {
        turnDrawerPage(1);
    }
    ImGui::EndDisabled();
    const bool steps = (fitting && !isLightsaberFittingCategory(structure[_chestFits])) ||
                       (!fitting && _chestCategory != kChestEveryKind && _chestCategory != kLightsaberActivatorCategory);
    if (steps) {
        flow("< part");
        if (ImGui::SmallButton("< part")) {
            if (auto failure = stepPart(-1)) {
                _message = "Refused: " + *failure;
            }
        }
        flow("part >");
        if (ImGui::SmallButton("part >")) {
            if (auto failure = stepPart(1)) {
                _message = "Refused: " + *failure;
            }
        }
    }
    flow("Done (Esc)");
    if (ImGui::SmallButton("Done (Esc)")) {
        closeChest();
    }
    // V6: on to the internals from here; the design stays as it is
    flow("Internals");
    if (ImGui::SmallButton("Internals")) {
        openInternals();
    }
    if (_chestCategory == kLightsaberActivatorCategory && !fitting) {
        const auto fittings = _layout.fittings();
        for (int index = 0; index < static_cast<int>(fittings.size()); ++index) {
            ImGui::PushID(index);
            ImGui::TextUnformatted(fittings[index].component.c_str());
            flow("Move");
            if (ImGui::SmallButton("Move")) {
                _placing = index;
                _placingSpot.reset();
                _message = "Move " + fittings[index].component + " over the hilt and click to put it down; Escape leaves it where it is";
                closeChest();
            }
            flow("Take off");
            if (ImGui::SmallButton("Take off")) {
                _layout.removeFitting(index);
                _message = "Took " + fittings[index].component + " off";
            }
            ImGui::PopID();
        }
    }
    if (_chestCategory == kLightsaberGripCategory && !fitting && !_layout.grip().empty()) {
        ImGui::TextUnformatted(_layout.grip().c_str());
        const auto type = lightsaberFittingType(_layout.grip(), _game.services().resource.twoDas.get(kLightsaberPartsTable).get());
        if (type && type->strip()) {
            // strips stand evenly on the body's twelve flats: three, four, six or twelve
            for (const int count : {3, 4, 6, 12}) {
                ImGui::SameLine();
                ImGui::BeginDisabled(count == _layout.gripCount());
                if (ImGui::SmallButton((std::to_string(count) + " strips").c_str())) {
                    if (auto failure = _layout.setGripCount(count)) {
                        _message = "Refused: " + *failure;
                    }
                }
                ImGui::EndDisabled();
            }
        }
        flow("Take the grip off");
        if (ImGui::SmallButton("Take the grip off")) {
            _layout.clearGrip();
            _message = "Took the grip off";
        }
    }
    ImGui::SameLine();
    ImGui::Checkbox("Bring out to compare", &_bringOut);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Clicked parts go onto the bench beside the hilt as candidates (or shift-click one).");
    }
    ImGui::TextDisabled("Click a part to put it on the hilt; A/D or Left/Right step, Q/E kind, W/S turn the hilt, wheel over the tray pages.");
    _panelHeight = ImGui::GetWindowSize().y;
    _bottomHeight = _panelHeight;
    ImGui::End();
}

void LightsaberWorkbench::drawFittingSelection() {
    const auto fittings = _layout.fittings();
    const int count = static_cast<int>(fittings.size());
    const bool grip = _selectedFitting >= count;
    if (_selectedFitting < 0 || (grip && _layout.gripPlaced().empty())) {
        _selectedFitting = -1;
        return;
    }
    const ImGuiIO &io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(io.DisplaySize.x * 0.5f, io.DisplaySize.y - std::max(110.0f, _bottomHeight + 6.0f)), ImGuiCond_Always, ImVec2(0.5f, 1.0f));
    ImGui::Begin("On the hilt##fitting", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
    if (grip) {
        ImGui::Text("%s (grip, %d)", _layout.grip().c_str(), static_cast<int>(_layout.gripPlaced().size()));
        const auto type = lightsaberFittingType(_layout.grip(), _game.services().resource.twoDas.get(kLightsaberPartsTable).get());
        if (type && type->strip()) {
            for (const int strips : {3, 4, 6, 12}) {
                ImGui::BeginDisabled(strips == _layout.gripCount());
                if (ImGui::Button((std::to_string(strips) + " strips").c_str())) {
                    if (auto failure = _layout.setGripCount(strips)) {
                        _message = "Refused: " + *failure;
                    }
                }
                ImGui::EndDisabled();
                ImGui::SameLine();
            }
        }
        if (ImGui::Button("Take the grip off")) {
            _layout.clearGrip();
            _message = "Took the grip off";
            _selectedFitting = -1;
        }
    } else {
        const std::string component = fittings[_selectedFitting].component;
        ImGui::Text("%s", component.c_str());
        if (ImGui::Button("Move")) {
            _placing = _selectedFitting;
            _placingSpot.reset();
            _selectedFitting = -1;
            _message = "Move " + component + " over the hilt and click to put it down; Escape leaves it where it is";
        }
        ImGui::SameLine();
        if (ImGui::Button("Take off")) {
            _layout.removeFitting(_selectedFitting);
            _message = "Took " + component + " off";
            _selectedFitting = -1;
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Leave it")) {
        _selectedFitting = -1;
    }
    ImGui::End();
}

void LightsaberWorkbench::drawSelection() {
    const auto *selected = piece(_selected);
    if (!selected) {
        return;
    }
    // Below the bar, top left: a window that reaches past the screen's edge hides its bottom and its right.
    // V2: low on the left, off the fixture, whose parts are clicked, and off the drawers' fronts.
    // V4D: along the bottom of the screen, over the table's front edge: off the bins, the cradle and the mat's parts.
    if (_tuning.loosePreparation) {
        // Composition pass: at the bottom right, over the strip.
        const ImVec2 display = ImGui::GetIO().DisplaySize;
        // V7I: above the bar, however many lines it has wrapped to
        ImGui::SetNextWindowPos(ImVec2(display.x - 8.0f, display.y - std::max(62.0f, _bottomHeight + 6.0f)), ImGuiCond_Always, ImVec2(1.0f, 1.0f));
    } else {
        ImGui::SetNextWindowPos(ImVec2(10.0f, 290.0f), ImGuiCond_FirstUseEver);
    }
    ImGui::Begin("Selected", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse | (_tuning.loosePreparation ? ImGuiWindowFlags_NoMove : 0));
    const int id = selected->id;
    const bool waiting = selected->where == Piece::Where::Tray || selected->where == Piece::Where::Pad;
    const bool adapter = selected->category == kAdapter;
    ImGui::Text("%s (%s)%s", selected->component.c_str(), selected->category.c_str(), selected->fromLightsaber ? " - the lightsaber's own" : "");
    if (_tuning.loosePreparation) {
        // EXPERIMENT (V2): no installing by hand: another is chosen from its drawer, or this one put back.
        std::optional<std::string> failure;
        const auto categories = drawerCategories();
        const auto drawer = std::find(categories.begin(), categories.end(), selected->category);
        if (isCandidate(*selected)) {
            ImGui::TextDisabled("On the mat to compare: not chosen, taken from no one.");
            if (ImGui::Button("Use this")) {
                failure = install(id);
            }
            ImGui::SameLine();
        } else if (!selected->fromLightsaber && !selected->made && selected->category != kCrystal) {
            ImGui::TextDisabled("In the design.");
        }
        if (selected->made) {
            ImGui::TextDisabled("Made to measure for its joint: it comes and goes as the parts either side need it.");
        } else if (isCandidate(*selected)) {
        } else if (drawer != categories.end()) {
            if (ImGui::Button(selected->fromLightsaber ? "Replace from the chest" : "Choose another")) {
                openChest(selected->category);
            }
        }
        if (!selected->fromLightsaber && !selected->made) {
            if (drawer != categories.end()) {
                ImGui::SameLine();
            }
            if (ImGui::Button(selected->category == kCrystal ? "Put away" : "Put back")) {
                failure = release(id);
            }
        }
        if (failure) {
            _message = "Refused: " + *failure;
        }
        ImGui::End();
        return;
    }
    if (selected->category != kCrystal && (selected->where == Piece::Where::Tray)) {
        const auto fit = fitOf(selected->component);
        if (fit.kind == Fit::Kind::Adapted) {
            ImGui::PushTextWrapPos(430.0f);
            ImGui::TextColored(kAdaptedColour, "Fits: %s", fit.detail.c_str());
            ImGui::PopTextWrapPos();
        } else if (fit.kind == Fit::Kind::Cannot) {
            ImGui::PushTextWrapPos(430.0f);
            ImGui::TextColored(kRefusalColour, "Cannot go in now: %s", fit.detail.c_str());
            ImGui::PopTextWrapPos();
        }
    }
    std::optional<std::string> failure;
    bool acted = false;
    if (waiting) {
        if (adapter) {
            const auto &structure = _layout.structure();
            for (int joint = 0; joint + 1 < static_cast<int>(structure.size()); ++joint) {
                if (joint > 0) {
                    ImGui::SameLine();
                }
                if (ImGui::Button(("Install between " + structure[joint] + " and " + structure[joint + 1] + "##joint" + std::to_string(joint)).c_str())) {
                    failure = install(id, joint);
                    acted = true;
                }
            }
        } else if (ImGui::Button("Install")) {
            failure = install(id);
            acted = true;
        }
        if (!acted && !selected->fromLightsaber) {
            ImGui::SameLine();
            if (ImGui::Button(selected->category == kCrystal ? "Put away" : "Back to storage")) {
                failure = putBack(id);
                acted = true;
            }
        }
    } else if (selected->made) {
        ImGui::TextDisabled("Made to measure for this joint: it goes when the parts either side");
        ImGui::TextDisabled("no longer need it. An adapter installed here replaces it.");
    } else if (ImGui::Button("Take out")) {
        failure = takeOut(id);
        acted = true;
    }
    if (acted && failure) {
        _message = "Refused: " + *failure;
    }
    ImGui::End();
}

void LightsaberWorkbench::drawTuning() {
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x - 830.0f, 150.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(430.0f, 520.0f), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("Tuning", &_showTuning)) {
        if (ImGui::Button("Save")) {
            saveTuning(kTuningFile);
            _message = std::string("Saved ") + kTuningFile;
        }
        ImGui::SameLine();
        if (ImGui::Button("Reload")) {
            _message = loadTuning(kTuningFile) ? std::string("Loaded ") + kTuningFile : std::string("No ") + kTuningFile + " to load";
        }
        ImGui::SameLine();
        if (ImGui::Button("Defaults")) {
            _tuning = Tuning();
        }
        ImGui::SameLine();
        if (ImGui::Button("View from camera")) {
            // The view shown becomes the named view's tuning.
            const glm::vec3 drawerBase = drawerView().focus - _tuning.views[kDrawer].focus;
            _tuning.views[_viewName] = _view;
            if (_viewName == kDrawer) {
                // The drawer's view is kept from the drawer's middle.
                _tuning.views[kDrawer].focus -= drawerBase;
            }
        }
        ImGui::TextDisabled("Saved beside the engine as %s. \"View from camera\" keeps the camera as view %s.", kTuningFile, kViewNames[_viewName]);
        std::string group;
        bool shown = false;
        for (auto &field : fieldsOf(_tuning)) {
            const auto dot = field.name.find('.');
            const auto head = field.name.substr(0, dot);
            if (head != group) {
                group = head;
                shown = ImGui::CollapsingHeader(group.c_str());
            }
            if (!shown) {
                continue;
            }
            const auto name = field.name.substr(dot + 1);
            const auto label = name + "##" + field.name;
            if (field.number) {
                ImGui::SliderFloat(label.c_str(), field.number, field.low, field.high, "%.3f");
            } else if (field.count) {
                ImGui::SliderInt(label.c_str(), field.count, static_cast<int>(field.low), static_cast<int>(field.high));
            } else {
                ImGui::Checkbox(label.c_str(), field.flag);
            }
        }
    }
    ImGui::End();
}

} // namespace game

} // namespace reone
