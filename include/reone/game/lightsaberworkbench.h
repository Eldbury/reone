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

#include <algorithm>

#include <array>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include "reone/game/lightsaberbenchtool.h"

namespace reone {

namespace graphics {

class Model;
class Texture;

} // namespace graphics

namespace scene {

class CameraSceneNode;
class LightSceneNode;
class ModelSceneNode;

} // namespace scene

namespace game {

class Game;
class Item;

/**
 * PROTOTYPE, development only: the components a party owns, counted. It
 * stands in for whatever will hold acquired components, items of an inventory
 * or a ledger of the party's: it lives for the engine session and is saved
 * nowhere. While unlimited, every component can be had and none is counted.
 *
 * DEVELOPMENT ONLY: an adapter made to measure (isMadeLightsaberAdapter) can
 * always be had here, uncounted. That is this stand-in's allowance, no rule
 * of the work's: the work asks its supply for a made adapter as for any
 * component, so making one can come to cost what the game decides.
 */
class LightsaberPartLedger : public LightsaberComponentSupply {
public:
    bool isUnlimited() const { return _unlimited; }
    void setUnlimited(bool unlimited) { _unlimited = unlimited; }

    /** How many of \p component are owned. */
    int count(const std::string &component) const;
    void set(const std::string &component, int count);

    bool canSupply(const std::string &component, int count) const override;
    void take(const std::string &component) override;
    void giveBack(const std::string &component) override;

private:
    bool _unlimited {false};
    std::map<std::string, int> _counts;
};

/**
 * PROTOTYPE, development only, and an experiment: a bench seen in 3D on which
 * a lightsaber is built by hand, to find out what makes building one
 * enjoyable. Nothing here is the game's interface, and everything about how
 * it behaves is expected to change: what can be tuned is in its Tuning, which
 * the bench reads from and saves to lightsaberbench.cfg beside the engine.
 *
 * Components are taken from storage (the ledger) onto a tray, a few at a
 * time, and from the tray into the lightsaber on the fixture, in any order;
 * the crystal is chosen from a list and only the one chosen appears. Storage
 * stays what the party owns: staging takes nothing from it, cancelling gives
 * everything back, and only confirming moves components, as the
 * LightsaberWork behind it does. The bench holds no rule of its own: the
 * layout and the work are a LightsaberBenchTool's, driven without its window,
 * and whether two components join is the table of parts' answer.
 */
class LightsaberPresentationEditor;

class LightsaberWorkbench {
public:
    /** Where the camera looks from: about a point, turned and tilted in degrees, at a distance. */
    struct View {
        glm::vec3 focus {0.0f};
        float yaw {0.0f};
        float pitch {30.0f};
        float distance {1.0f};
    };

    enum ViewName {
        kOverview,
        kAssembly,
        kStaging,
        kStorage,
        kInternals,
        kInspect, // the hilt alone, framed from its own bounds
        kDrawer,  // down into the open drawer; its focus is kept from the drawer's middle
        kBench,   // the bench while a lightsaber is prepared: the fixture, the mat and the internals
        kConstruct, // the assembly as it is built over the fixture; its focus is kept from the hilt's middle, raised
        kViewCount
    };

    /**
     * V4G: the times of a new lightsaber's assembly, seconds: each move, and
     * the still after it.
     */
    struct AssemblyProfile {
        /** Before anything moves. */
        float still {0.0f};
        /** The shell rises from the fixture; then is poised. */
        float rise {0.0f};
        float poise {0.0f};
        /** It opens; then is still. */
        float open {0.0f};
        float opened {0.0f};
        /** The mechanism rises to its holding place; then is still. */
        float mechanism {0.0f};
        float aligned {0.0f};
        /** The colour crystal goes in; the still after a crystal; each other crystal. */
        float crystal {0.0f};
        float crystalStill {0.0f};
        float auxCrystal {0.0f};
        /** The mechanism goes onto the axis and into the rear housing; the still once it is on the axis. */
        float insert {0.0f};
        float axisStill {0.0f};
        /** The housings close; then are still. */
        float close {0.0f};
        float closed {0.0f};
        /** The internal emitter goes in. */
        float emitter {0.0f};
        /** The finished hilt is held; and set down. */
        float hold {0.0f};
        float settle {0.0f};
    };

    /** Everything about the bench meant to be changed while trying it, in the bench's frame, metres. */
    struct Tuning {
        // V4A layout, all on the bench top: rear left the drawer chest, rear centre the fixture, rear
        // right the crystal bowl, front centre the mat, front right the internals tray, front left
        // the staging tray (V1). The bench model is made to match these defaults.
        // Staging: slots in rows on the tray; components stand upright in them.
        int maxStaged {8};
        glm::vec3 trayOrigin {-0.74f, -0.33f, 0.012f};
        int trayColumns {2};
        float traySpacingX {0.16f};
        float traySpacingY {0.11f};
        // The fixture: V4C, the middle of the cradle, at the height of the hilt's axis; the hilt lies
        // centred on it, from its pommel end along +X (the V1 bench: its pommel end there).
        glm::vec3 fixtureOrigin {0.0f, -0.09f, 0.10f};
        /** V4C: where along the hilt the cradle's two supports hold it, as shares of its length. */
        float supportAt {0.22f};
        float explodeGap {0.035f};
        float emptyPlaceLength {0.07f};
        // Internals: where the chosen crystal waits, and how far above its chamber it sits once in.
        glm::vec3 crystalPad {0.32f, -0.025f, 0.006f};
        float crystalMountHeight {0.055f};
        /** Whether the stand-ins for the other internals show about a crystal that is in. */
        bool showInternals {true};
        // The storage: the V1 cabinet's foot, or V4C the middle of the row of bins on the shelf, their floor.
        glm::vec3 storagePosition {0.0f, 0.265f, 0.014f};
        // Motion, seconds and metres; no time moves at once.
        float moveTime {0.25f};
        float liftHeight {0.05f};
        float cameraTime {0.3f};
        // The camera.
        float fieldOfView {40.0f};
        float orbitPerPixel {0.3f};
        float zoomPerStep {0.1f};
        /** How far the picture is moved left, clear of the panels on the right, as a part of its half width. */
        float screenShift {0.22f};
        std::array<View, kViewCount> views {{
            // Composition pass. Overview, staging and storage are development views. The bench and
            // the built lightsaber on its cradle share one composition: the hilt at the middle, the
            // parts either side, the bins behind; about 40 degrees down, near.
            {{0.0f, 0.1f, 0.06f}, 0.0f, 32.0f, 1.5f},
            {{0.0f, 0.01f, 0.05f}, 0.0f, 40.0f, 0.74f},
            {{-0.42f, 0.14f, 0.02f}, 0.0f, 50.0f, 0.8f},
            {{0.0f, 0.38f, 0.05f}, 0.0f, 42.0f, 0.62f},
            {{0.27f, -0.02f, 0.02f}, 0.0f, 52.0f, 0.5f},
            {{0.0f, 0.0f, 0.0f}, 20.0f, 18.0f, 0.6f},
            // V6 the build view: the hilt, and the case open in front of it, in one view; from the
            // case's tray, nearly the bench's own angle
            {{0.0f, 0.04f, 0.008f}, 0.0f, 41.0f, 0.62f},
            {{0.0f, 0.01f, 0.05f}, 0.0f, 40.0f, 0.74f},
            {{0.0f, 0.0f, 0.0f}, 0.0f, 15.0f, 0.4f},
        }};
        // Hilt inspection: how much room is left about the hilt, the nearest the camera goes, and whether the blade is off.
        float inspectMargin {1.6f};
        float inspectMinDistance {0.12f};
        /** V7I: the farthest the inspection zooms out (metres), and the least height of its eye over the bench's top. */
        float inspectMaxDistance {0.6f};
        float inspectEyeAbove {0.02f};
        bool inspectUnlit {true};
        // Internals laid out loose: how far in front of the fixture, and how high.
        float internalsRowOffset {0.11f};
        float internalsRowHeight {0.016f};
        float ambient {0.7f};
        // Behaviour.
        /** A component that doesn't join its neighbours is refused; otherwise it goes in and the joint is told. */
        bool rejectMisfits {true};
        /** A component put in where another is sends that one to the tray; otherwise back to storage. */
        bool replacedToTray {true};
        /** A second click on the selected component installs it, or takes it out. */
        bool doubleClickActs {true};
        /** Choosing a component in storage puts it straight into the lightsaber when it fits. */
        bool storageInstallsDirectly {false};
        /** Selecting a component, the tray, the fixture or storage moves the camera there. */
        bool cameraFollows {false};
        /** How many of each component the ledger starts with. */
        int ledgerSeed {2};

        // EXPERIMENT (V2): preparation. Components are chosen from drawers and lie loose on a
        // work mat; the design they make shows as a hologram over the fixture. Off: the V1
        // bench, components staged on the tray and installed on the fixture.
        bool loosePreparation {true};
        /** The middle of the work mat's surface; the loose components rest about it. */
        glm::vec3 matOrigin {-0.34f, 0.38f, 0.006f};
        /** How far apart the mat's rows and the parts in them are, as a share of their usual spacing. */
        float matSpread {1.0f};
        // V4D: the mat's two halves, from its middle: the chosen parts on the left, in the order they
        // have in the hilt; the candidates brought out to compare on the right, by kind. Each half is
        // filled in rows from the back, every part given its own length and a gap.
        // V4G: the left mat holds only what was brought out to compare, across the table's left
        // from its front: rows from the front one back, each from its right end, by the cradle,
        // leftwards. From the mat's origin: the front row; how many rows; the left end of the front
        // row and how it runs out per metre back (as the view widens); the right end, and the
        // right end from where the bins begin.
        float matFront {-0.2f};
        int matRows {5};
        float matLeftFront {-0.22f};
        float matLeftSlope {-0.35f};
        float matRight {0.06f};
        float matRightBack {-0.02f};
        float matNarrowFrom {0.1f};
        /** V4I: the front rows, in front of the cradle, up to this far back, reach further right: to here. */
        float matWideTo {-0.17f};
        float matRightWide {0.19f};
        float matRowPitch {0.085f};
        float matPartGap {0.03f};
        /** How high a component lying on the mat has its axis. */
        float matLift {0.016f};
        /** Where the hologram lies on the fixture, from the middle of the fixture's length. */
        glm::vec3 holoOffset {0.0f, 0.0f, 0.0f};
        /** Where it floats instead while the lightsaber as built is on the fixture: over it. */
        glm::vec3 holoBeside {0.0f, 0.0f, 0.085f};
        float holoAlpha {0.6f};
        glm::vec3 holoTint {0.5f, 1.2f, 1.8f};
        // V6 (2026-11-29): the artificer's case lies on the bench just in front of the cradle; opened,
        // its lid flips over towards the player and its tray shows a page of the kind chosen, the
        // hilt in the same view. (Before: a chest behind the cradle with a drawer, the camera going to it.)
        /** Where the case lies: the middle of its bottom, its front towards the player. */
        glm::vec3 chestPosition {0.0f, -0.29f, 0.0f};
        /** How far its tray slides out (none: it opens in place), and how high the tray's floor is in the case. */
        float chestDrawerOut {0.0f};
        float chestDrawerFloor {0.012f};
        /** The lid's hinge, along its front top edge, from the case's origin; how far it turns open, degrees. */
        glm::vec3 chestLidHinge {0.0f, -0.13f, 0.037f};
        float chestLidOpen {186.0f};
        /** In the build view, how far the view may be turned and zoomed from its own: degrees, and a share of its distance. */
        float buildTurn {35.0f};
        float buildTilt {20.0f};
        float buildZoom {0.3f};
        // V6 composition prototypes (2026-11-29; LightsaberWorkbench::applyLayout sets these together).
        /** The build view's field of view, degrees; 0: the bench's own. */
        float buildFieldOfView {0.0f};
        /** The tray: 0 the case with its lid; 1 a long shallow tray sliding out from under the cradle, hidden while shut. */
        int trayStyle {0};
        /** A one-row tray scrolls through the kind item by item, smoothly, instead of turning pages. */
        bool drawerScroll {false};
        /** How a part lies in its compartment: turned this far from lying along the tray, degrees. */
        float drawerItemYaw {0.0f};
        /** The long tray's size, from its model's 0.6 by 0.1. */
        float trayScaleX {1.0f};
        float trayScaleY {1.0f};
        /** Prototype C: a low machined platform under the cradle and the tray. */
        bool showStation {false};
        // C1-C3 (2026-11-29).
        /** 2: the integrated platform (its own cradle bed; the cradle is not drawn). */
        int stationStyle {0};
        /** The build view fitted to the screen: turned about the hilt's middle, its yaw and pitch the view's own, its distance and its picture's place found so that the hilt and the tray's shown compartments fill the room above the panel. */
        bool buildFit {false};
        /** The hilt length the fit allows for at least (a partial hilt is not framed larger), and the margin kept, a share of the screen. */
        float buildFitLength {0.32f};
        float buildFitMargin {0.04f};
        /** The open tray: risen this far, tilted towards the player about its long edge, and turned about the vertical, degrees. */
        float trayRise {0.0f};
        float trayTilt {0.0f};
        float trayYaw {0.0f};
        /** The compartments' liners: each part on its own pad, or none (a continuous tray). */
        bool showLiners {true};
        // C3 refined (2026-11-29): the construction station.
        /** Where the supports stand, and how high their seat is above their foot (the models': the cradle's 0.024 and 0.058; the station's rail 0.012 and its clamps 0.022). */
        float cradleTop {0.024f};
        float supportSeat {0.058f};
        /** 0 the cradle's supports, 1 plain metal, 2 the station's compact clamps, 3 the environment's clamps, 4 (V7G) the environment's repulsorlift suspension units: the hilt hovers. */
        int supportStyle {0};
        /** V7G: the least gap under a hovering hilt, through the whole of its turn about its axis, metres. */
        float hoverClearance {0.007f};
        /** The channel's cover: where it lies shut (from the fixture's middle), and how far back it slides as the channel opens; none for no cover. */
        glm::vec3 coverAt {0.0f, -0.11f, 0.008f};
        float coverTravel {0.0f};
        /** The parts in the tray a little subdued, so that the hilt draws the eye: 1 as they are. */
        float trayDim {1.0f};
        /** The bench in a dimmer room (its broad key and fill turned down), so that the station's own light on the hilt tells. */
        bool dimRoom {false};
        // V7 (2026-11-29): where the construction is presented. The construction itself is the same
        // in every environment; an environment is a set of models around it.
        /**
         * 0 the placeholder bench; 1 the V7 Dantooine Enclave workroom; 2 the V2 Enclave (sandstone
         * table, stone room); 3 the V2 equipment inside K1's own workshop room (m13aa_06a), loaded
         * from the installed game: the production Enclave (2026-11-30). Where that room is missing or
         * is not the room it should be, as 2. v7/scripts/make_enclave.py. 4 (V7F) the integrated
         * worktable (lsp_en3_, v7/scripts/make_worktop.py) in K1's room, or the authored room. 5 (V7G)
         * the artificer's workspace (lsp_en4_, v7/scripts/make_artificer.py), likewise.
         */
        int environment {0};
        /** V7F: how far the channel's cover drops as it slides back (under a flush surface: below it). */
        float coverDrop {0.004f};
        /** Study 3: where the bench top's origin is in the K1 room, and the room turned about it (degrees). */
        // in the room model's own frame: the room is laid out at (168.8, 112.5, 5.0) in m13aa.lyt
        glm::vec3 hostAt {-0.2f, -6.9f, 8.48f};
        float hostYaw {0.0f};
        /** Where the Enclave's lit lamp stands on its table. */
        glm::vec3 lampAt {-0.36f, 0.14f, 0.0f};
        // V7D (2026-11-30): the workspace's other anchors, the same in every environment: where the
        // manuscript, the holocron and the instruments lie (x, y; z their turn about the vertical,
        // degrees). An environment that has no model for one shows none.
        glm::vec3 bookAt {-0.345f, -0.035f, 12.0f};
        glm::vec3 holocronAt {0.43f, 0.17f, 25.0f};
        glm::vec3 toolsAt {0.64f, 0.27f, -8.0f};
        // V7G (2026-11-30): the mechanical internals apart from the crystals: they lie loose on the
        // plate about their own anchor (x, y, turn), the crystals on their cloth at crystalPad (which
        // turns with the cloth's dressing); and four instruments, each at its own anchor.
        bool separateInternals {false};
        glm::vec3 mechanicsAt {0.27f, 0.1f, 0.0f};
        std::array<glm::vec3, 4> toolAt {{{-0.5f, -0.2f, 90.0f}, {-0.3f, -0.28f, 70.0f}, {0.03f, -0.31f, -3.0f}, {0.46f, -0.1f, 20.0f}}};
        /** The room the mechanical internals take about their anchor (width, depth, height). */
        glm::vec3 mechanicsSize {0.24f, 0.14f, 0.03f};
        /** The room each takes about its anchor (width, depth, height), and the cloth's and the channel cover's: what the fitted views keep in the picture. */
        glm::vec3 bookSize {0.29f, 0.21f, 0.02f};
        glm::vec3 holocronSize {0.07f, 0.07f, 0.09f};
        glm::vec3 clothSize {0.24f, 0.3f, 0.01f};
        glm::vec3 coverSize {0.42f, 0.09f, 0.01f};
        /**
         * The default view fitted to the screen: its yaw and pitch the bench view's own, its distance
         * and its picture's place found so that the hilt, the manuscript, the internals' cloth, the
         * holocron and the channel's cover fill the room above the panel, whatever the screen's shape.
         */
        bool benchFit {false};
        /** The bench's text, as a share of the screen's height: 1 the engine's own scale at 720 lines. */
        float uiScale {1.0f};
        /** Its field of view, degrees (0: the bench's own), the margin kept, and more kept free at the top, shares of the screen. */
        float benchFieldOfView {0.0f};
        /** V7E: the inspection's and the construction's fields of view, degrees (0: the bench's own). */
        float inspectFieldOfView {0.0f};
        float constructFieldOfView {0.0f};
        float benchFitMargin {0.03f};
        /** V7I: the length of hilt the workspace view is fitted to, whatever is on the fixture, so that it does not refit as
         * components come and go (metres); 0: the hilt as it is, at least build.fitLength (V7D to V7H). */
        float benchFitLength {0.0f};
        float benchHeadroom {0.0f};
        /** The internals view fitted to the cloth in the same way; its field of view (0: the bench's own) and how much is kept around the cloth. */
        bool internalsFit {false};
        /** V7H: whether the internals view, the mechanism and the crystals apart, takes in the mechanism too (else the crystals' cloth alone). */
        bool internalsFrameMechanics {true};
        /** V8: which internal mechanism is shown and seated: 0 V5's stand-ins (crystals on one support), 1 architecture D
         * (power assembly and gate, three crystal units in line, energisers, lens, internal emitter; v8/V8_ARCHITECTURE.md). */
        int internalsSet {0};
        /** V8F-C (development only): the energy cell's geometry family shown in set 5, whatever is fitted: -1 the fitted
         * upgrade's (none: the approved cell), 0 the approved cell, 1-6 that family (5 and 6 have no upgrade item; 6 is
         * the improvised battery). Not a game rule: no item, crafting or save carries it. */
        int internalsCellType {-1};
        /** V8D: the mechanism region's layout: the gap between the pieces laid in a line (m); below 0, as seated in the hilt. */
        float mechanismSpread {0.012f};
        float internalsFieldOfView {0.0f};
        float internalsFitMargin {0.12f};
        // V7D lighting. The table and the room are static, as a module's rooms are: they carry their
        // light in lightmaps and take only the lights meant for everything. The bench's own lights are
        // for what is not static: the hilt, the parts, the station, the scholarly objects.
        /** How much of the host room's own lights is kept (they were made for a room, not for a bench top). */
        float hostLights {0.0f};
        /** The room grows dim with distance from the camera: from where, to where, how far at most (0: not), and towards what. */
        float roomDimNear {1.5f};
        float roomDimFar {9.0f};
        float roomDim {0.0f};
        glm::vec3 roomDimColor {0.02f, 0.022f, 0.026f};
        /** Soft contact shadows under the tray's parts and the hilt, and the height they lie at under the hilt. */
        bool contactShadows {false};
        float hiltShadowZ {0.0068f};
        // Development: the view may be turned and slid about the bench. Play keeps the bench's own
        // views: only a hilt under inspection is turned.
        bool freeView {false};
        float drawerTime {0.35f};
        /** The drawer's compartments: so many across and deep, so far apart. A part lies along its compartment, seen from the side. */
        int drawerColumns {3};
        int drawerRows {3};
        float drawerSpacingX {0.14f};
        float drawerSpacingY {0.078f};
        /** How far the component under the mouse rises from its compartment. */
        float drawerHoverLift {0.02f};
        /** Choosing from the drawer shuts it and goes back to the bench (2026-11-29: no; it stays open by the hilt). */
        bool drawerClosesOnChoice {false};
        /** As screenShift, while preparing: the panels are on the left then. */
        float prepareScreenShift {0.0f};

        // V4A: the assembly, played from Begin construction until the work is confirmed. V4E: its
        // choreography. Seconds, metres, degrees.
        /** How a new lightsaber is assembled, and a built one changed: 0 in full, 1 short, 2 at once, 3 (a new one) with ceremony. */
        int assemblyNewMode {0};
        int assemblyModifyMode {1};
        /** How much of each step's time a new lightsaber's short assembly takes. */
        float assemblyShortScale {0.35f};
        /** How high over the cradle a new lightsaber is assembled, and a built one changed. */
        float assemblyLift {0.3f};
        float assemblyModifyLift {0.11f};
        /** How the floating hilt is turned, its emitter end towards the viewer, and how far that end is raised; it turns slowly back as it is built. */
        float assemblyYaw {14.0f};
        float assemblyTilt {7.0f};
        /** The mechanism, held while its crystals go in: how far in front of the hilt's axis, how far below it; and the room it keeps from the housings as it goes onto the axis. */
        float assemblySide {0.085f};
        float assemblyDrop {0.02f};
        float assemblyClear {0.015f};
        /** The least the emitter's end opens. */
        float assemblyFrontGap {0.05f};
        /** How far over its seat a crystal comes before it goes in. */
        float assemblyCrystalOver {0.05f};
        /** How far ahead of the emitter's mouth the internal emitter lines up. */
        float assemblyMouth {0.07f};
        /** V8E (2026-12-02): the camera's turn as the internal emitter goes in: the mouth (its throat, which the user's
         *  emitters are not modelled to pass) turned away, the emitter seen going in and vanishing into the housing. */
        float assemblyEmitterYaw {-60.0f};
        float assemblyEmitterPitch {14.0f};
        // The construction's camera: how much room it leaves about the opened hilt and about the
        // whole one, the nearest it comes for the close work, its tilt there, and how long a move of it takes.
        float assemblyCameraMargin {1.3f};
        float assemblyCameraWide {1.9f};
        float assemblyCameraNear {0.36f};
        float assemblyCameraPitch {13.0f};
        float assemblyCameraTurn {0.9f};
        /** Where a crystal taken out of a lightsaber goes: the crystal bowl. */
        glm::vec3 crystalBowl {0.36f, 0.2f, 0.05f};
        // V4G: the assembly's pace. Two profiles of the same choreography: an ordinary new
        // lightsaber's, satisfying but brisk; and the ceremonial one of a first significant
        // construction, which a story asks for explicitly (assembly.newMode 3). The moves have
        // their times and the stills between them theirs: a still is where the eye rests.
        AssemblyProfile ordinary {0.15f, 0.75f, 0.2f, 0.65f, 0.1f, 0.75f, 0.15f, 0.75f, 0.2f, 0.45f, 0.85f, 0.1f, 0.75f, 0.15f, 0.6f, 0.4f, 0.65f};
        AssemblyProfile ceremonial {0.5f, 1.5f, 0.5f, 1.1f, 0.4f, 1.4f, 0.5f, 1.7f, 0.6f, 0.8f, 1.4f, 0.35f, 1.4f, 0.5f, 1.1f, 0.8f, 1.1f};
        /** How far the mechanism is turned from the hilt's axis while it is held beside the opening; it turns true as it goes onto the axis. */
        float assemblyHeldTurn {14.0f};
        /** How far a crystal is turned about its own axis as it comes over its seat; it turns true as it goes in. */
        float assemblyCrystalTurn {100.0f};
        /** How far short of its place a housing comes fast, before it closes the rest slowly. */
        float assemblyNear {0.006f};
        // A change to a built lightsaber, short: it rises; it opens where it is changed; what
        // comes out goes and what goes in comes; it closes; it is set down.
        float modifyRise {0.45f};
        float modifyOpen {0.45f};
        float modifyExchange {1.1f};
        float modifyClose {0.5f};
        float modifySettle {0.5f};
        /** How far two housings part for one of them to be changed. */
        float modifyGap {0.045f};
        /** How steeply the camera looks down on a change: enough that the table is behind the hilt, not the bins. */
        float modifyCameraPitch {44.0f};
    };

    /** A component, or the crystal, as a thing on the bench. */
    struct Piece {
        enum class Where {
            Tray,  // staged: index is its slot
            Place, // in the lightsaber: index is its structural place
            Joint, // an adapter in the lightsaber: index is its joint, order its turn among that joint's adapters
            Pad,   // the crystal chosen, waiting
            Mount  // the crystal in the lightsaber
        };
        int id {0};
        /** The component's resref; for a crystal, its tag. */
        std::string component;
        /** The component's category in the table of parts; "crystal" for a crystal. */
        std::string category;
        /** Whether it is the lightsaber's own, not taken from storage. */
        bool fromLightsaber {false};
        Where where {Where::Tray};
        int index {0};
        int order {0};

        // Presentation.
        glm::vec3 position {0.0f};
        glm::quat orientation {1.0f, 0.0f, 0.0f, 0.0f};
        glm::vec3 fromPosition {0.0f};
        glm::quat fromOrientation {1.0f, 0.0f, 0.0f, 0.0f};
        /** How far along its move it is, 0 to 1; 1 when at rest. */
        float travelled {1.0f};
        bool placed {false};
        /** An adapter the bench made to measure for its joint: no one's choice, and nothing to stage. */
        bool made {false};
        /** Whether its move takes it up off the bench on the way: it changed places. */
        bool lifted {false};
        /** Seconds left of the shake of a refused component. */
        float refused {0.0f};
        std::shared_ptr<scene::ModelSceneNode> node;
    };

    explicit LightsaberWorkbench(Game &game);
    ~LightsaberWorkbench();

    bool isOpen() const { return _layout.isOpen(); }

    /** Opens the bench, empty, for a new lightsaber of \p itemType; why not, when it cannot. */
    std::optional<std::string> openNew(int itemType);
    /** Opens the bench with \p lightsaber, built from parts, assembled on the fixture; why not, when it cannot. */
    std::optional<std::string> openBuilt(std::shared_ptr<Item> lightsaber);
    /** Cancels: changes nothing, gives everything staged back, and closes. */
    void close();

    /** Takes one \p component from storage onto the tray; why not, when it cannot. */
    std::optional<std::string> stage(const std::string &component);
    /** Puts staged component \p piece back in storage; why not, when it cannot. */
    std::optional<std::string> putBack(int piece);
    /**
     * Puts staged component \p piece into the lightsaber, in the place of its
     * category, or for an adapter at \p joint (the first it joins, when none
     * is given); a chosen crystal goes into it too. Why not, when it cannot.
     */
    std::optional<std::string> install(int piece, std::optional<int> joint = std::nullopt);
    /** Takes component \p piece out of the lightsaber onto the tray, a crystal to its pad; why not, when it cannot. */
    std::optional<std::string> takeOut(int piece);
    /** Takes one \p component from storage straight into the lightsaber, past the tray; why not, when it cannot. */
    std::optional<std::string> use(const std::string &component);
    /**
     * EXPERIMENT (V2): chooses \p component for the design, in the place of
     * its kind, in place of what was chosen there before, which goes back to
     * storage. A built lightsaber's own component, chosen again, goes back in
     * as its own. Nothing changes hands until the work is confirmed. Why not,
     * when it cannot.
     */
    std::optional<std::string> choose(const std::string &component);
    /**
     * EXPERIMENT (V2): lets go of chosen component \p piece: back to storage,
     * a built lightsaber's own component going back in its place. Why not,
     * when it cannot.
     */
    std::optional<std::string> release(int piece);
    /** The kinds of component the parts chest holds, in the order its tabs show them. */
    std::vector<std::string> drawerCategories() const;
    /**
     * The design's components that are links of its chain, each with its place among all its
     * components (its part's index in the composed model): the fittings on its surfaces are none,
     * and follow the part they are on (placeActivator).
     */
    std::vector<std::pair<std::string, int>> chainComponents() const;
    /**
     * Opens the parts chest at its first page showing the parts of \p category, or every kind for
     * kChestEveryKind; for none, what it last showed (the first kind, the first time). A page holds
     * one kind only (the user, 2026-11-29): every kind is each kind's pages one after another. For
     * \p fits, a structural place, only the parts of its kind that join the parts either side of it
     * as they are (Fit::Kind::Fits).
     */
    void openChest(const std::string &category = std::string(), int fits = -1);
    /** Shuts the parts chest, and goes back to the bench. */
    void closeChest();
    bool chestOpen() const { return _chestOpen; }
    /** The kind the open chest shows; the place whose fitting parts it shows, -1 for none. */
    const std::string &chestCategory() const { return _chestCategory; }
    int chestFits() const { return _chestFits; }
    /** Turns the open chest's page by \p pages; a scrolling tray moves on that many trays' worth. */
    void turnDrawerPage(int pages);
    /** A scrolling tray moves on by \p items; a paged one turns a page either way. */
    void scrollTray(int items);
    /** V6 prototypes: sets the build view, the tray and the camera for layout \p name: v6, a, b or c. Why not, when there is none. */
    std::optional<std::string> applyLayout(const std::string &name);
    const std::string &layoutName() const { return _layoutName; }
    /**
     * Puts on the hilt the part \p steps after the one there now, of the kind the open drawer
     * shows (a structural part or a grip), as the drawer lists them, round from the end to the
     * start; one storage has none of is passed over. Its page is shown. Why not, when it cannot.
     */
    std::optional<std::string> stepPart(int steps);
    /** 2026-12-02: what A/D and Left/Right do: the part before or after on the hilt (stepPart), the case opened
        on its kind first if it is shut. Empty when stepped or opened; else why not. */
    std::optional<std::string> stepPartByKey(int steps);
    /** 2026-12-02: what Q/E do: the case opened on the kind before or after the one it shows. */
    void stepKind(int steps);
    /** Every component the open chest shows, page after page. */
    std::vector<std::string> chestContents() const;
    /** The open chest's pages, each of one kind. */
    std::vector<std::vector<std::string>> chestPages() const;
    /** What openChest takes for every kind. */
    static constexpr char kChestEveryKind[] = "*";
    /** The components of the open chest's page, as laid in its drawer. */
    std::vector<std::string> drawerPage() const;

    /**
     * EXPERIMENT (V2C): a slot of the lightsaber's for an upgrade other than
     * its colour crystal, as the game has it: KotOR's two crystal slots, and
     * TSL's two crystal slots, lens, emitter and energy cell.
     */
    struct InternalSlot {
        /** The slot's place among the item's upgrade slots. */
        int slot {0};
        /** The upgrade.2da UpgradeType it takes. */
        int upgradeType {0};
        std::string name;
    };
    /** The lightsaber's upgrade slots other than its colour crystal's, as the game has them. */
    std::vector<InternalSlot> internalSlots() const;
    /** The template of the upgrade the lightsaber as built has in \p slot; none for an empty slot or a new lightsaber. */
    std::optional<std::string> builtInternal(int slot) const;
    /** The template of the upgrade \p slot is to hold as prepared; none for an empty slot. */
    std::optional<std::string> chosenInternal(int slot) const;
    /** The party's upgrades \p slot can take, one of each, its paired slot's choice left out. */
    std::vector<std::shared_ptr<Item>> internalCandidates(int slot) const;
    /**
     * Chooses the upgrade with template \p tag for \p slot, none to leave it
     * empty; the one built in, chosen again, takes back the choice. Nothing
     * changes hands until the work is confirmed. Why not, when it cannot.
     */
    std::optional<std::string> chooseInternal(int slot, const std::optional<std::string> &tag);
    /** Whether any slot's upgrade is to change. */
    bool internalsChanged() const { return !_internalChoices.empty(); }

    /** V4A: whether the hilt as designed is whole and joins: a readiness, not a step to take. */
    bool hiltReady() const;
    enum class AssemblyMode {
        Full,       // an ordinary new lightsaber's assembly
        Short,      // a change to a built lightsaber; a new one's assembly, quicker
        Skip,       // at once
        Ceremonial  // V4G: a first significant construction's, asked for explicitly
    };
    /**
     * V4A: begins construction. Everything the work checks is checked first;
     * then the assembly plays, in full, short or not at all, as the tuning
     * says for a new lightsaber or a change, or as \p mode asks. The work is
     * confirmed once, when it ends; until then nothing changes hands. Why
     * not, when it cannot begin.
     */
    std::optional<std::string> beginConstruction(std::optional<AssemblyMode> mode = std::nullopt);
    /** Moves the assembly on by \p seconds; at its end the work is confirmed. What the work said, when it refused. */
    std::optional<std::string> advanceAssembly(float seconds);
    /** Ends the assembly at once, as its end would: the work is confirmed. */
    std::optional<std::string> skipAssembly();
    /** Stops the assembly before the work is confirmed: nothing has changed, and the bench is as it was. */
    void stopAssembly();
    bool assembling() const { return _assembly.has_value(); }
    /** How long the assembly takes in \p mode, in seconds, for the work as it is laid out. */
    float assemblyDuration(AssemblyMode mode) const;
    /**
     * V4E: when each step of the assembly begins, in seconds, for the work as
     * laid out. A new lightsaber's steps, in full or short; or, for a built
     * one changed and some of it kept, the short change's.
     */
    struct AssemblyTimes {
        /** Whether it is the short change to a built lightsaber. */
        bool abbreviated {false};
        /** How much of each step's time it takes. */
        float scale {1.0f};
        // A new lightsaber. V4G: after a still the shell rises (from lift), and is poised (from present).
        float lift {0.0f};
        float present {0.0f};
        float open {0.0f};
        /** The opening is done; a still. */
        float opened {0.0f};
        float mechanism {0.0f};
        /** The mechanism is in its holding place; a still. */
        float aligned {0.0f};
        float crystals {0.0f};
        /** How long the colour crystal's move takes, each other crystal's, and the still after a crystal. */
        float crystalLasts {0.0f};
        float auxLasts {0.0f};
        float crystalStill {0.0f};
        /** The mechanism is on the axis; a still; then it slides (from slide). */
        float onAxis {0.0f};
        float slide {0.0f};
        /** The housings are closed; a still. */
        float closed {0.0f};
        /** The internal emitter is in. */
        float emitterIn {0.0f};
        /** How many crystals go in: the colour crystal and the others chosen. */
        int crystalCount {1};
        float insert {0.0f};
        float close {0.0f};
        float emitter {0.0f};
        float hold {0.0f};
        // A change: it rises from 0; then open (above), exchange, close (above).
        float exchange {0.0f};
        float settle {0.0f};
        float end {0.0f};
    };
    AssemblyTimes assemblyTimes(AssemblyMode mode) const;
    /** Chooses the crystal carried with tag \p tag: it appears on its pad. Why not, when it cannot. */
    std::optional<std::string> chooseCrystal(const std::string &tag);
    /** Builds or changes the lightsaber as laid out and stays open on it; why not, when it is refused. */
    std::optional<std::string> confirm();

    /** Where the work stands, as the bench tells it. */
    enum class Stage {
        New,      // a lightsaber not built yet
        Complete, // just built, nothing changed since
        Built,    // a lightsaber built, open to change, nothing changed yet
        Pending   // a lightsaber built, with changes not yet applied
    };
    Stage stage() const;
    /** Leaves the bench: a lightsaber built stays as it is; changes not applied, and anything staged, are let go. */
    void finish();
    /** Stays at the bench on the lightsaber just built, to change it further. */
    void continueModifying();
    /** Lets go of the changes not applied, back to the lightsaber as built, staying at the bench; why not, when there is none. */
    std::optional<std::string> discardChanges();

    /** Shows the lightsaber as the work would make it, in place of its components, while it can be made. */
    void setPreview(bool preview);
    /**
     * Whether the lightsaber is drawn whole on the fixture, its parts still
     * picked where they lie: while previewed, and while built with nothing
     * pending, until one of its parts is selected to be worked on.
     */
    bool showsAssembled() const;
    /** Shows the previewed blade lit or not. */
    void setLit(bool lit);
    /** Spreads the components on the fixture apart, or closes them up. */
    void setExploded(bool exploded);
    /** Moves the camera to view \p view. */
    void setView(int view);
    /** V7I: the view as it is now, and the one a view comes home to. */
    const View &viewNow() const { return _view; }
    int viewName() const { return _viewName; }
    View homeOf(int view) const {
        glm::vec2 shift;
        return homeView(view, shift);
    }
    /** Turns the camera by \p yaw and tilts it by \p pitch, in degrees. */
    /** Escape's step back: off a fitting, out of inspection, the parts case or the crystals' view, off a selection. */
    void stepBack();
    void orbit(float yaw, float pitch);
    /** V4D: goes to look at the hilt alone, whole and solid; where it came from is kept. */
    void enterInspection();
    /** V4D: goes back from the hilt to where inspection was entered. */
    void leaveInspection();
    bool inspectingHilt() const { return _viewName == kInspect; }
    /** Moves the camera \p steps nearer, or further for negative steps. */
    void zoom(float steps);
    /** V7I: an inspection's eye kept over the bench's top and within reach: it never looks up through the plate. */
    void keepInspectionAbove();
    /** Selects \p piece; none for 0. */
    void select(int piece);

    /** The staged component, crystal or installed one with id \p piece; none when there is none. */
    const Piece *piece(int id) const;
    const std::vector<Piece> &pieces() const { return _pieces; }
    /** How many more of \p component storage can stage; -1 while it is unlimited. */
    int available(const std::string &component) const;
    /** How a component of storage would go into the lightsaber as it is laid out. */
    struct Fit {
        enum class Kind {
            Fits,        // it joins what it would touch, or would touch nothing yet
            Adapted,     // it joins a neighbour through a transition made to measure
            Cannot       // nothing storage has joins it to a neighbour
        };
        Kind kind {Kind::Fits};
        /** The transitions it would be joined by, or why it cannot go in. */
        std::string detail;
        /** The transitions made to measure it would be joined by. */
        std::vector<std::string> adapters;
    };
    /** How \p component would go in: asked of the table of parts, for the components it would touch. */
    Fit fitOf(const std::string &component) const;
    /** Each joint of the lightsaber, as laid out, whose two components don't join; none while they all do or one is missing. */
    std::vector<std::string> misfits() const;
    /** V8: where along the hilt (from its pommel end, metres) each internal sits, and how long it is, for the internals set in use. */
    struct InternalSeats {
        float cell {0.0f}, cellLength {0.0f}, support {0.0f}, supportLength {0.0f}, conduit {0.0f}, conduitLength {0.0f};
        float lens {0.0f}, emitter {0.0f}, emitterLength {0.0f}, principal {0.0f}, auxOne {0.0f}, auxTwo {0.0f};
        /** V8B (set 3): the stem from the coupler to the projection head; 0 long: none. */
        float stem {0.0f}, stemLength {0.0f};
        /** V8B: how far the mechanism does not fit this hilt (metres; 0: it fits). */
        float overrun {0.0f};
    };
    InternalSeats internalSeats(float chamberStart, float chamberLength, float emitterStart) const;
    /** V8: a marker's height in a model (its absolute position's z), or \p fallback when the model or the marker is missing:
     * the internals declare their own lengths and seats (mate_top, crystal_p, crystal_1, crystal_2), so that a model can be
     * made again without the engine changing. */
    float markerHeight(const std::string &model, const std::string &marker, float fallback) const;
    /** V8: the model an internal role shows while no upgrade of its own is chosen, for the internals set in use. */
    std::string genericModel(int role) const;
    std::string partIn(const char *place) const;
    std::string v8dVariant() const;
    /** V8E: the user's model of an internal-emitter upgrade (TSL u_l_emit_NN, by family); empty for any other. */
    static std::string v8dEmitterUpgradeModel(const std::string &tag);
    /** V8E: the texture of an internal-emitter upgrade's own artwork (lsp_v8d_emt<NN>); empty for any other. */
    static std::string v8dEmitterUpgradeTexture(const std::string &tag);
    /** V8F-B: the model of a focusing-lens upgrade's geometry family (TSL u_l_lens_NN); empty for any other. */
    static std::string v8dLensUpgradeModel(const std::string &tag);
    /** V8F-B: a focusing-lens upgrade's own model (lsp_v8d_lns<NN>); empty for any other. */
    static std::string v8dLensItemModel(const std::string &tag);
    /** V8F-C: the energy-cell geometry family of an energy-cell upgrade (TSL u_l_cell_NN, by its series: 1 Discharge,
     * 2 Ion, 3 Telgorn, 4 Diatium); 0 for any other. */
    static int v8dCellUpgradeFamily(const std::string &tag);
    /** V8F-C: an energy-cell upgrade's own model in the given envelope (lsp_v8d_cl<NN>_<c|s>); empty for any other. */
    static std::string v8dCellItemModel(const std::string &tag, const std::string &variant);
    /** V8E: where an emitter's top is seated in an emitter housing, above the housing's foot (metres). */
    static float v8dEmitterSeatTop(const std::string &housing);
    float v8dLineOffset(int role) const;
    /** V8B: how many supplementary crystals the design holds (chosen, or the lightsaber's own). */
    int supplementaryCount() const;
    /** V8B: the generated stem between the coupler and the projection head (set 3). */
    std::shared_ptr<scene::ModelSceneNode> _stemNode;
    std::string _stemKey;
    float _stemLength {0.06f};
    void syncStem();
    void drawCrystalsPanel();
    void drawMechanismPanel();
    void stepUpgrade(int role, int direction);
    /** V8: a crystal unit of architecture D's chamber fitted to the crystal it holds (none: its jaws and pads closed,
     * its ring where it was made): the jaws close on the crystal at its grip, the ring slides to it, the pads close on it. */
    void fitMount(scene::ModelSceneNode &chamber, const std::string &unit, const std::optional<std::string> &crystal);
    /** The chamber's adjustable nodes as they were made, by name: where fitMount moves them from. */
    std::map<std::string, glm::mat4> _mountRest;
    /** V7I: why the design cannot be built yet, said for the player: a colour crystal chosen but not yet set is told apart from none chosen. */
    std::optional<std::string> refusalShown() const;

    LightsaberPartLedger &ledger() { return _ledger; }
    Tuning &tuning() { return _tuning; }
    /** The status line the bench shows. */
    const std::string &message() const { return _message; }
    const LightsaberBenchTool &layout() const { return _layout; }

    /** One line telling the bench: the work, what is staged and installed, and why it would be refused. */
    std::string describe() const;
    /**
     * Runs the developer console's lightsaberworkbench command, \p args
     * after the command's name; returns what it did, to be told.
     */
    std::string runCommand(const std::vector<std::string> &args);

    /** Moves the pieces and the camera, and draws the bench's panels, when open, into the frame being built. */
    void update(float dt);
    /** Renders the bench, when open, for the frame to show. */
    void render();

    // WHOLE-HILT TURN (V7G, 2026-11-30). The hilt on its fixture turns about its own axis as a
    // whole: every part, adapter, fitting and grip with it, their places on the hilt unchanged.
    // Presentation only: nothing of the lightsaber's design or identity changes, and construction
    // turns it back first.
    /** Turns the hilt to \p degrees (any; at once, or eased). */
    void setHiltRoll(float degrees, bool atOnce = false);
    float hiltRoll() const { return _hiltRoll; }
    /** The turn as shown this frame (eased towards hiltRoll). */
    float hiltRollShown() const { return _hiltRollShown; }
    /** Whether construction waits for the hilt to turn back. */
    bool constructionWaiting() const { return _beginPending; }

    /** Reads the tuning from \p path; whether it was there. */
    bool loadTuning(const std::string &path);
    void saveTuning(const std::string &path) const;

    // PRESENTATION (V7E, 2026-11-30). How the workspace is presented: the objects about the
    // construction, where they stand and how they look, the cameras, the lights. The construction
    // itself never depends on it. The anchors and cameras are tuning; the rest is here. A
    // developer arranges it with the presentation editor (LightsaberPresentationEditor) and keeps it
    // as a preset (lightsaberpresentation.cpp); without the editor it is simply applied.

    /** The objects of the workspace that can be arranged. */
    enum PresentedObject {
        kPresentManuscript,
        kPresentHolocron,
        kPresentCloth,       // the internals' cloth: the internals, crystals, their picking and shadows go with it
        kPresentInstruments,
        kPresentTaskLight,   // the task light's housing; its light goes with it unless told not to
        kPresentStation,     // the whole construction station: the fixture, the hilt, the channel go with it
        kPresentChannel,     // the component channel and its cover: the tray's parts and their picking go with it
        kPresentFixture,     // the hilt's fixture (rail, clamps, the hilt), moved about on the station
        kPresentTable,       // the worktable: its visibility and variant only
        kPresentMechanics,   // V7G: the mechanical internals lying on the plate, their picking and their gathering in construction with them
        kPresentToolA,       // V7G: four instruments, each its own (an environment that has none shows none)
        kPresentToolB,
        kPresentToolC,
        kPresentToolD,
        kPresentedCount
    };
    static const char *presentedName(int object);

    /** What the anchors leave out: a lift, a turn, a size, whether it is shown, and which set's model it takes. */
    struct Dress {
        /** Above its anchor, metres (the manuscript, holocron, instruments). */
        float lift {0.0f};
        /** About the vertical, degrees (the task light; the others turn by their anchor's z). */
        float yaw {0.0f};
        /** The model's size: uniform for the objects lying about; the station's footprint (x, y) and the channel cover's (x, y); the task light's length (x). */
        glm::vec3 scale {1.0f};
        bool visible {true};
        /** -1: the environment's own set; else that set's model (0 the V7 set, 1 the V7D set). */
        int variant {-1};
    };
    /** A light of the presentation as changed from its model's own. */
    struct LightSetting {
        bool enabled {true};
        float multiplier {1.0f};
        glm::vec3 color {1.0f};
        float radius {1.0f};
        /** Moved from where its model has it, metres. */
        glm::vec3 offset {0.0f};
    };
    struct Presentation {
        std::array<Dress, kPresentedCount> dress;
        /** The station's model from the fixture's middle: a preview, the table's cut is not moved with it. */
        glm::vec3 stationOffset {0.0f};
        /** Whether the task light's light goes with its housing; if not, where it stays (x, y, z, turn). */
        bool taskLightFollows {true};
        glm::vec4 taskLightAt {0.0f};
        /** The movable contact shadows: how dark (0 to 1) and how large, against their own. */
        float shadowIntensity {1.0f};
        float shadowFootprint {1.0f};
        /** A shift of the picture for each view, on top of any fit's (a share of the screen's half). */
        std::array<glm::vec2, 9> lensShift {};
        /** The lights changed, by "model/node". */
        std::map<std::string, LightSetting> lights;
    };
    Presentation &presentation() { return _presentation; }
    const Presentation &presentation() const { return _presentation; }

    /** Where an object stands (its anchor; for the manuscript, holocron and instruments z is the lift), and its turn. */
    glm::vec3 objectPosition(int object) const;
    float objectYaw(int object) const;
    /** Whether an object can be moved vertically, turned, sized uniformly. */
    static bool objectLifts(int object);
    static bool objectTurns(int object);
    static bool objectScales(int object);
    /** Moves an object and everything that depends on it (see PresentedObject). */
    void placeObject(int object, const glm::vec3 &position);
    void turnObject(int object, float yaw);

    /** A light of the presentation: its key, the node, and its model's own values. */
    struct PresentedLight {
        std::string key;
        scene::LightSceneNode *node {nullptr};
        bool host {false};       // one of K1's own room's
        bool static_ {false};    // reaches static models (the lightmapped table) too
        glm::vec3 color {1.0f};
        float multiplier {1.0f};
        float radius {1.0f};
        glm::mat4 local {1.0f};
        /** Which env set it belongs to (-1: the host room); and its model, to know whether it is shown. */
        int set {-1};
        scene::ModelSceneNode *model {nullptr};
    };
    const std::vector<PresentedLight> &presentedLights() const { return _presentedLights; }

    /** The presentation's part of the tuning: the names of its fields, by section (anchors, cameras, lighting, fog, shadows). */
    static const std::vector<std::pair<std::string, std::vector<std::string>>> &presentationSections();
    /** The V7D baseline: the tuning as layout c3k sets it on the defaults. */
    Tuning presentationBaseline(const std::string &layout = std::string());
    /**
     * The layout a presentation is kept over: c3w (V7F, the integrated worktable) while the bench is
     * in it, else c3k (V7D). Presets name theirs; one that does not is V7D's.
     */
    std::string presentationLayout() const { return _layoutName == "c3w" || _layoutName == "c3g" || _layoutName == "c3h" ? _layoutName : "c3k"; }
    static const char *baselineName(const std::string &layout) {
        return layout == "c3h" ? "V7H" : layout == "c3g" ? "V7G" : layout == "c3w" ? "V7F" : "V7D";
    }
    /** The presentation a layout starts with (none but for c3g's picture shift). */
    static Presentation layoutPresentation(const std::string &layout);
    /** Back to the V7D baseline: c3k, its presentation fields, no dressing. */
    void resetPresentation(const std::string &layout = std::string());
    /**
     * The presentation as a versioned document (format "reone-lightsaber-presentation", version 1):
     * the tuning's presentation fields by section, the objects' dressing, the station, task light,
     * shadows, lens shifts and the lights changed; and, for production, what each change from the
     * V7D baseline needs (productionChanges). Loaded back, the production section is only read.
     */
    std::string presentationDocument(const std::string &name);
    /** How a change from the baseline is made permanent. */
    enum class Production {
        Configuration, // the document itself: loaded as it is
        Geometry,      // models to remake (make_enclave.py), then installed
        LightMap       // the table's light map to bake again (make_enclave.py --v2 table)
    };
    struct ProductionChange {
        std::string what;
        Production how {Production::Configuration};
        std::string detail;
    };
    /** Each change of the presentation from the V7D baseline, and what making it permanent needs. */
    std::vector<ProductionChange> productionChanges();
    /**
     * Applies a document over the V7D baseline. Refuses (returns why, changing nothing) one of
     * another format or a later version; skips unknown fields and clamps values out of range,
     * telling each in \p notes.
     */
    std::optional<std::string> applyPresentationDocument(const std::string &text, std::vector<std::string> &notes);
    /** Puts the camera at once where the view it is in rests, as the presentation now has it. */
    void settleView();

    /** One value of the tuning, by name: a number, a count or a flag, and its range. */
    struct TuningField {
        std::string name;
        float *number {nullptr};
        int *count {nullptr};
        bool *flag {nullptr};
        float low {0.0f};
        float high {1.0f};
    };
    static std::vector<TuningField> tuningFields(Tuning &tuning);
    static const char *viewName(int view);

private:
    friend class LightsaberPresentationEditor;
    float _hiltRoll {0.0f};
    // 2026-12-02 (dev, presskey): a key fed to ImGui as if pressed, held for a time, so headless runs exercise the
    // bench's own key bindings
    int _pressKey {0};
    float _pressFor {0.0f};
    bool _pressDown {false};
    float _hiltRollShown {0.0f};
    bool _rolling {false};
    bool _beginPending {false};
    std::optional<AssemblyMode> _pendingMode;
    /** V7G: where a thing lies on the crystals' cloth, from its middle (turned with the cloth), and the cloth's turn. */
    glm::vec3 onCloth(const glm::vec3 &offset) const;
    float clothTurn() const;
    /** V7G: the mechanical internals' box in the world, as they lie; whether any lie. */
    bool mechanicsBox(graphics::AABB &box) const;
    /** The turn of the hilt about its axis, as shown. */
    glm::quat hiltRollTurn() const;
    /** The farthest the hilt reaches from its axis, through its whole turn, about \p along over \p half each side: its parts' outline and its fittings. */
    float envelopeAt(float along, float half) const;
    Presentation _presentation;
    std::vector<PresentedLight> _presentedLights;
    /** Gathers the presentation's lights after the scene is built; applies the presentation's lights every frame. */
    void gatherLights();
    void applyLights();
    /** The env set an object's model is taken from, for an object with variants. */
    int setFor(int object) const;
    /** The developer's presentation editor; none outside development. */
    std::unique_ptr<LightsaberPresentationEditor> _editor;

    struct Slot {
        /** Where it begins along the fixture, from the pommel end. */
        float start {0.0f};
        float length {0.0f};
    };

    Game &_game;
    LightsaberPartLedger _ledger;
    bool _ledgerSeeded {false};
    /** The layout and the work, a development tool's, driven without its window. */
    LightsaberBenchTool _layout;
    Tuning _tuning;

    std::vector<Piece> _pieces;
    int _nextPiece {1};
    int _selected {0};
    std::string _message;
    bool _preview {false};
    bool _lit {true};
    bool _exploded {true};
    /** Whether the lightsaber on the bench was just built and the player has not chosen to go on yet. */
    bool _complete {false};

    /** Whether the lightsaber stands as built, nothing pending: its installed internals are not shown loose. */
    bool showsBuilt() const;
    /** Whether internals are being prepared: a crystal chosen that is not yet the lightsaber's. */
    bool preparesInternals() const;
    /** Whether the selected component is one of the lightsaber's parts or adapters, separated out of it to be worked on. */
    bool separatesSelected() const;
    /** EXPERIMENT (V2): whether a lightsaber is being prepared: a new one, or a built one with changes not applied. */
    bool preparing() const;
    /** EXPERIMENT (V2): whether \p piece lies loose on the bench: chosen, not the lightsaber's own, nor made to measure. */
    bool liesLoose(const Piece &piece) const;
    bool inspecting() const { return _viewName == kInspect; }
    // V4D: inspection is entered by a click on the hilt, and left by Escape or Back.
    /** A component of the hilt as it is drawn whole: where it is in it, and the piece that stands for it. */
    struct DesignPart {
        std::string component;
        std::shared_ptr<graphics::Model> model;
        glm::mat4 transform {1.0f};
        /** The piece's id; 0 when it has none. */
        int piece {0};
    };
    /** The components of the hilt drawn whole on the fixture, from the emitter down; none while none is drawn. */
    std::vector<DesignPart> designParts() const;
    /** The view to go back to from inspection. */
    int _inspectReturn {kBench};
    /** Whether the mouse points at the hilt on the fixture. */
    bool _hoveredHilt {false};
    /** V4D: clicks in an open bin bring candidates out to the mat, not choices. */
    bool _bringOut {false};
    /** How far from its axis \p component reaches about \p along from its bottom connector: from its mesh. */
    float radiusOf(const std::string &component, float along) const;
    /** Each component's outline: how far it reaches from its axis at each height its mesh has a ring, sorted by height. */
    mutable std::map<std::string, std::vector<std::pair<float, float>>> _profiles;
    /** How far from the hilt's axis the hilt as laid out, closed, reaches about \p along from its pommel end. */
    float hiltRadiusAt(float along) const;
    /** How far from its axis \p component reaches at its thickest. */
    float girthOf(const std::string &component) const;
    /** The hilt as laid out, closed: its length. */
    float hiltLength() const;
    /** V4D: where each loose part and candidate rests on the mat: its bottom connector and how it is turned, by piece id. */
    std::map<int, std::pair<glm::vec3, glm::quat>> matLayout() const;
    /** The model and texture a crystal with tag \p tag is drawn with, and whether it lies on its side. */
    struct CrystalLook {
        std::string model;
        std::string texture;
        bool lies {true};
        /** Whether the looks table names this item; if not, the model is the plain crystal's. */
        bool listed {false};
        /** V8: how high its axis lies above what it rests on, on its side (the table's "rest"); 0: the stand-in's. */
        float rest {0.0f};
        /** V8: its length, where its jaws close, and its widest reach from its axis at even heights from its foot to its
         * tip (the table's "length", "gripz" and "profile", metres); empty: the crystal gives none. */
        float length {0.0f};
        float gripZ {0.0f};
        std::vector<float> profile;
        /** How far out a jaw or pad moving in along each of the three mount directions (30, 150, 270 degrees) meets it, at
         * the same heights (the table's "reach30", "reach150", "reach270"); empty: use the profile. */
        std::array<std::vector<float>, 3> along;
        /** V8: the item's own model and texture in architecture D (the table's "modeld", "textured"): TSL's cells and
         * internal emitters made again at D's sizes; empty: it has none. */
        std::string modelD;
        std::string textureD;
        /** V8B: the same in the i9 family (the table's "model9", "texture9"). */
        std::string model9;
        std::string texture9;
        /** Its reach at a height above its foot, from the profile (or along mount direction \p direction); 0 past its ends. */
        float reachAt(float height, int direction = -1) const;
    };
    CrystalLook crystalLook(const std::string &tag) const;
    /** The view that frames the hilt as laid out, closed up, blade left out. */
    View inspectionView() const;

    View _view;
    View _viewFrom;
    View _viewTo;
    float _viewTravelled {1.0f};
    int _viewName {kOverview};

    // Presentation.
    bool _sceneBuilt {false};
    bool _showStorage {true};
    bool _showInternals {false};
    // V8: the two working regions of the internals: the crystals on their cloth, the mechanism on the plate.
    enum class InternalsRegion {
        Crystals,
        Mechanism
    };
    InternalsRegion _internalsRegion {InternalsRegion::Crystals};
    /** V8: a crystal the party carries and the design does not use, laid on the cloth to be chosen. */
    struct CrystalCandidate {
        std::string tag;
        bool colour {false};
        std::string look;
        std::shared_ptr<scene::ModelSceneNode> node;
    };
    std::vector<CrystalCandidate> _crystalCandidates;
    int _candidatePage {0};
    int _hoveredCandidate {-1};
    /** V8: the internal role under the pointer (a crystal's mount, a part of the mechanism); -1 none. */
    int _hoveredRole {-1};
    /** V8: the crystal mount a chosen crystal goes to: -1 the colour crystal's, else kRoleCrystalOne or kRoleCrystalTwo. */
    int _activeCrystalMount {-2};
    /** V8: a crystal looked at close (its position), from the crystals' view; none: the view as it is. */
    std::optional<glm::vec3> _crystalFocus;
    std::optional<glm::vec3> _focusOverride; // V8D (dev): yaw, pitch, distance for focusrole
    void syncCandidates();
    /** V8: the crystals the party carries that the design does not use, colour crystals first. */
    std::vector<std::pair<std::string, bool>> availableCrystals() const;
    std::string itemName(const std::string &tag) const;
    void chooseCandidate(int index);
    void clickRole(int role, bool second);
    bool _showTuning {false};
    std::shared_ptr<scene::ModelSceneNode> _bench;
    std::shared_ptr<scene::ModelSceneNode> _storage;
    std::shared_ptr<scene::CameraSceneNode> _camera;
    std::vector<std::shared_ptr<scene::ModelSceneNode>> _rings;
    /** Stand-ins for the internals about the crystal: power cell, focusing rails, internal emitter. Show only. */
    std::vector<std::shared_ptr<scene::ModelSceneNode>> _internals;
    std::shared_ptr<scene::ModelSceneNode> _previewNode;
    /** The fittings chosen, each drawn on its part: its model, where its mount is in it, and a sleeve's band made for it. */
    struct FittingShown {
        std::string component;
        std::shared_ptr<scene::ModelSceneNode> node;
        glm::mat4 mount {1.0f};
        std::string bandModel;
        std::shared_ptr<scene::ModelSceneNode> band;
    };
    std::vector<FittingShown> _fittingsShown;
    /** Where a fitting goes on the hilt: the structural place of its part, how far along it, which way round. */
    struct FittingSpot {
        int place {-1};
        float along {0.0f};
        float turn {0.0f};
    };
    /** The fitting following the pointer over the hilt, to be put down at a click, by its index; -1 while none is. */
    int _placing {-1};
    /**
     * The fitting on the hilt that was clicked, by its place among those shown (the activators,
     * then the grip's strips), to be moved or taken off from its panel; and the one pointed at.
     * -1 while none is.
     */
    int _selectedFitting {-1};
    int _hoveredFitting {-1};
    /** Where it would go under the pointer; none while the pointer is over no spot that holds it. */
    std::optional<FittingSpot> _placingSpot;
    /** The ray under the pointer, as pick last made it. */
    mutable glm::vec3 _rayOrigin {0.0f};
    mutable glm::vec3 _rayDirection {0.0f, 0.0f, -1.0f};
    std::shared_ptr<Item> _previewItem;
    std::string _previewKey;
    /** Whether the preview is drawn whole on the fixture; otherwise, while preparing, it is the hologram. */
    bool _previewSolid {true};
    /** EXPERIMENT (V2): the lightsaber as built, whole on the fixture, while changes to it are prepared. */
    std::shared_ptr<scene::ModelSceneNode> _originalNode;
    std::string _originalKey;

    // V4A: the assembly under way.
    // V4E: everything that moves has its places in time. A place is on the bench, or in the hilt:
    // one in the hilt is given as the hilt lies on the cradle, and is carried by the hilt's pose
    // as it floats, turns and is set down. Between two places a thing goes eased, straight.
    struct Key {
        float time {0.0f};
        glm::mat4 transform {1.0f};
        /** In the hilt, carried by its pose; else on the bench. */
        bool held {false};
    };
    struct Mover {
        std::shared_ptr<scene::ModelSceneNode> node;
        std::vector<Key> keys;
        /** Going away, into storage or the bowl: between these times it fades. None while negative. */
        float vanishFrom {-1.0f};
        float vanishTo {-1.0f};
    };
    /** The floating hilt at a time: how high over the cradle, turned and tilted. */
    struct PoseKey {
        float time {0.0f};
        float lift {0.0f};
        float yaw {0.0f};
        float tilt {0.0f};
    };
    /** Where the camera goes at a time, and how long it takes to get there. */
    struct CameraKey {
        float time {0.0f};
        View view;
        float turn {0.0f};
    };
    struct Assembly {
        AssemblyMode mode {AssemblyMode::Full};
        bool modification {false};
        float time {0.0f};
        AssemblyTimes times;
        float lift {0.0f};
        bool planned {false};
        /** V4C: whether the camera has gone down with it as it settles. */
        bool settling {false};
        /** The middle of the hilt as it lies on the cradle: its pose turns about it. */
        glm::vec3 centre {0.0f};
        std::vector<Mover> movers;
        std::vector<PoseKey> pose;
        std::vector<CameraKey> camera;
        /** The camera's place now; -1 before its first. */
        int cameraAt {-1};
        /** Stand-ins shown for the assembly only. */
        std::vector<std::shared_ptr<scene::ModelSceneNode>> extras;
    };
    /** The hilt's pose at \p time: what carries a place in the hilt, as it lies on the cradle, to where it floats. */
    glm::mat4 hiltPose(const Assembly &assembly, float time) const;
    /** Where a mover is at \p time. */
    glm::mat4 placeOf(const Assembly &assembly, const Mover &mover, float time) const;
    /** A view of \p width about \p centre, with \p margin of room. */
    View framed(const glm::vec3 &centre, float width, float margin, float pitch, float yaw) const;
    /** V4E: plans the short change to a built lightsaber. */
    void planChange(Assembly &assembly);
    /** How long the camera's move under way takes; the tuning's while negative. */
    float _viewDuration {-1.0f};
    /** Development: the assembly held at its time; and the camera to be put where it is going, at once. */
    bool _assemblyHeld {false};
    bool _assemblySnap {false};
    /** V4E: the loose part an adapter made to measure goes with on the mat: the one above it, else the one below; none when neither is loose. */
    const Piece *carrierOf(const Piece &piece) const;
    std::optional<Assembly> _assembly;
    AssemblyMode assemblyModeFor(bool modification) const;
    /** Plans the movers from the scene's nodes and the design's model; once the scene is there. */
    void planAssembly(Assembly &assembly);
    /** Places the movers for the assembly's time, the rest hidden. */
    void showAssembly();
    /** Ends the assembly: confirmed when \p confirmed, else let go, nothing changed. What the work said, when it refused. */
    std::optional<std::string> endAssembly(bool confirmed);
    /** The view of the assembly over the fixture. */
    View constructView() const;
    /** Where a lightsaber model of \p components components lies on the fixture, moved by \p offset. */
    glm::mat4 fixturePlacement(const graphics::Model &model, int components, const glm::vec3 &offset) const;

    // EXPERIMENT (V2C): what each upgrade slot is to hold, where it differs from the lightsaber as built; none to empty it.
    std::map<int, std::optional<std::string>> _internalChoices;
    // V4D: the internals on their cloth, by role: the structural mechanism (a new lightsaber's
    // generic cell, crystal support, conduit, lens and internal emitter, no one's choice and no
    // item) and the upgrades chosen, each in its own place whatever the others are.
    struct RoleNode {
        std::shared_ptr<scene::ModelSceneNode> node;
        /** What it is drawn as: its model and texture. */
        std::string look;
        bool shown {false};
    };
    std::vector<RoleNode> _roleNodes;
    /** Why the internals chosen could not be applied now; none when they could. */
    std::optional<std::string> internalsRefusal() const;
    /** Applies the internals chosen to \p lightsaber: the upgrades go in, those they replace back to the party. */
    void applyInternals(Item &lightsaber);
    /** Lays the internals chosen loose beside the crystal's pad. */
    void syncInternals();
    /** Shows each fitting chosen on its part's piece, wherever that piece is; the one following the pointer where it would go. */
    void placeActivator();
    /** The spot on the hilt under the pointer where fitting \p index would go; none when the pointer is over no part that holds it there. */
    std::optional<FittingSpot> spotUnderPointer(int index) const;
    /** Puts the fitting \p component on the part of \p category, \p mm along it, on flat \p seat (under 12) or at that turn in degrees; why not, when it cannot. */
    std::optional<std::string> placeFittingOn(const std::string &component, const std::string &category, float mm, float seat);
    /** V4B: whether \p piece is an adapter made to measure that goes with a loose part, hung from its end. */
    bool carriedLoose(const Piece &piece) const;
    /** V4B: the small panel the assembly keeps while it plays: how far it is, Skip and Stop. */
    void drawAssemblyControls();

    // EXPERIMENT (V2): the drawers. 2026-11-29: the parts chest's one drawer.
    struct DrawerItem {
        std::string component;
        std::string category;
        std::shared_ptr<scene::ModelSceneNode> node;
        std::shared_ptr<scene::ModelSceneNode> liner;
        /** The middle of its compartment, on the drawer's floor. */
        glm::vec3 position {0.0f};
        float length {0.0f};
    };
    bool _chestOpen {false};
    std::string _chestCategory;
    /** The kind the chest showed last, which it opens on again. */
    std::string _chestLastCategory;
    int _chestFits {-1};
    int _drawerPage {0};
    /** How far out the chest's drawer is, 0 shut to 1 open. */
    float _chestOut {0.0f};
    std::shared_ptr<scene::ModelSceneNode> _chest;
    std::shared_ptr<scene::ModelSceneNode> _chestDrawer;
    bool _hoveredChest {false};
    /** chestContents, kept while the chest, its filter and the design are as they were. */
    std::string _layoutName {"v6"};
    /** A scrolling tray: the first item shown, and where it is on its way there. */
    float _rowTarget {0.0f};
    float _rowScroll {0.0f};
    std::shared_ptr<scene::ModelSceneNode> _station;
    std::shared_ptr<scene::ModelSceneNode> _station2;
    std::shared_ptr<scene::ModelSceneNode> _channel;
    std::shared_ptr<scene::ModelSceneNode> _rack;
    std::shared_ptr<scene::ModelSceneNode> _station3;
    std::shared_ptr<scene::ModelSceneNode> _benchDim;
    // V7: the Enclave set, its station, cover, clamps, and the contact shadows (one under the hilt, then one per tray part)
    /**
     * A presentation of the construction: the models around the same anchors (the fixture, the
     * channel, the cloth, the lamp's spot). The construction never depends on which is shown.
     */
    struct EnvSet {
        std::shared_ptr<scene::ModelSceneNode> room;
        std::shared_ptr<scene::ModelSceneNode> table;
        std::shared_ptr<scene::ModelSceneNode> lamp;
        std::shared_ptr<scene::ModelSceneNode> props;
        std::shared_ptr<scene::ModelSceneNode> book;
        std::shared_ptr<scene::ModelSceneNode> holocron;
        std::shared_ptr<scene::ModelSceneNode> tools;
        /** V7G: the instruments, each its own model (tool_a to tool_d). */
        std::array<std::shared_ptr<scene::ModelSceneNode>, 4> toolset;
        std::shared_ptr<scene::ModelSceneNode> cloth;
        std::shared_ptr<scene::ModelSceneNode> station;
        std::shared_ptr<scene::ModelSceneNode> cover;
        std::array<std::shared_ptr<scene::ModelSceneNode>, 2> clamps;
        /** Whether its models were looked for: a set is loaded only when shown (V7F). */
        bool loaded {false};
    };
    /** 0 the V7 set (lsp_enc_), 1 the V7D set (lsp_en2_), 2 the V7F integrated worktable (lsp_en3_), 3 the V7G artificer's workspace (lsp_en4_). */
    std::array<EnvSet, 5> _envSets;
    /** V7H: the least gap under the hovering hilt at each suspension unit, as last placed (metres; negative: they meet). */
    std::array<float, 2> _unitGap {0.0f, 0.0f};
    /** Loads a set's models, if not yet: its own, or (for what it does not have) the V7D set's. */
    void ensureSet(int index);
    /** Loads what the presentation shows: its environment's set, any variant's, K1's room. */
    void ensureEnvironment();
    bool _hostLooked {false};
    /** Gathers the lights of one model of the presentation (each node once). */
    void gatherLightsOf(const std::shared_ptr<scene::ModelSceneNode> &model, int set, bool host);
    std::shared_ptr<scene::ModelSceneNode> addModel(const std::string &name);
    /** K1's own room, loaded from the installed game; whether it is the room it should be (a mod may replace it). */
    std::shared_ptr<scene::ModelSceneNode> _hostRoom;
    bool _hostRoomFits {false};
    /** Places contact shadow \p index under \p node's footprint, its bottom at \p z; returns the next index. */
    int shadowUnder(int index, const scene::ModelSceneNode &node, float z, float scale = 1.15f, bool onCloth = false);
    /** The presentation's intensity and footprint over the contact shadows placed this frame. */
    void presentShadows();
    /** Which set the environment shows; -1 for none. */
    int envSet() const;
    /** Makes \p node's meshes static, as a room's are (its lights are the presentation's: applyLights). */
    void settle(scene::ModelSceneNode &node) const;
    std::vector<std::shared_ptr<scene::ModelSceneNode>> _shadows;
    std::shared_ptr<scene::ModelSceneNode> _cover;
    std::array<std::shared_ptr<scene::ModelSceneNode>, 2> _clamps;
    std::array<std::shared_ptr<scene::ModelSceneNode>, 2> _supports2;
    /** The fitted build view's picture shift: where it travels from and to with the view. */
    glm::vec2 _shiftFrom {0.0f};
    glm::vec2 _shiftTo {0.0f};
    glm::vec2 _shift {0.0f};
    /** The case panel's height last drawn, pixels, and the screen size the fit was made for. */
    float _panelHeight {130.0f};
    /** V7I: the height of the panel along the bottom of the screen this frame (the bar or the parts case; 0: none). */
    float _bottomHeight {0.0f};
    glm::ivec2 _fittedSize {0};
    /** V7I: the environment set the view was fitted with (-1: none loaded). */
    int _fittedEnv {-1};
    /** V8: how many crystals lay on the cloth to be chosen when the crystals' view was fitted. */
    size_t _fittedCandidates {0};
    /** V8B: the mechanism's extent when its region was fitted (mechanicsExtent). */
    glm::vec3 _fittedMechanics {0.0f};
    glm::vec3 mechanicsExtent() const;
    /** The build view fitted to the screen as it is (buildFit), with its picture shift. */
    View fittedBuildView(glm::vec2 &shift) const;
    /**
     * \p base turned about \p focus, its distance and the picture's shift found so that \p points
     * fill the screen above the panel, \p margin kept all round and \p headroom more at the top.
     */
    /** reserve: the room left at the bottom for a panel, pixels (negative: the parts case's as measured). */
    View fitted(View base, const glm::vec3 &focus, const std::vector<glm::vec3> &points, float fieldOfView, float margin, float headroom, glm::vec2 &shift,
                float reserve = -1.0f) const;
    /** V7D: the default view fitted to the workspace's anchors (benchFit), and the internals view to the cloth (internalsFit). */
    View fittedBenchView(glm::vec2 &shift) const;
    View fittedInternalsView(glm::vec2 &shift) const;
    /** Where \p view rests: fitted where it is fitted, else as tuned; with its picture shift. */
    View homeView(int view, glm::vec2 &shift) const;
    /** Whether \p view is one fitted to the screen. */
    bool fitsScreen(int view) const;
    /** The field of view \p view is seen with, degrees. */
    float fieldOfViewOf(int view) const;
    /** An anchor's place: at its x and y, turned by its z, degrees. */
    static glm::mat4 anchorTransform(const glm::vec3 &anchor);
    /** The field of view travels with the view. */
    float _fovFrom {0.0f};
    /** The engine's text scale, kept while the bench scales its own. */
    std::optional<float> _fontScaleBefore;
    float _fov {0.0f};
    /** The open tray, all the way out, wherever it is now. */
    glm::mat4 openTrayTransform() const;
    /** How many parts the tray shows at once. */
    int trayWindow() const;
    std::shared_ptr<scene::ModelSceneNode> _strip;
    /** The kind the open case shows: of the place it was opened from, of the page under every kind, or its own. */
    std::string activeKind() const;
    /** Whether \p component is in the design: in its place, the grip, or a fitting on the hilt. */
    bool inDesign(const std::string &component) const;
    mutable std::string _chestContentsKey;
    mutable std::vector<std::string> _chestContentsKept;
    std::vector<DrawerItem> _drawerItems;
    std::string _drawerKey;
    int _hoveredDrawerItem {-1};
    /** A component just chosen from a drawer, and where it was taken from: its move begins there. */
    std::optional<std::pair<std::string, glm::vec3>> _takenFrom;
    std::shared_ptr<scene::ModelSceneNode> _mat;
    /** V4C: the cradle and its two supports, the internals cloth. */
    std::shared_ptr<scene::ModelSceneNode> _cradle;
    std::array<std::shared_ptr<scene::ModelSceneNode>, 2> _supports;
    std::shared_ptr<scene::ModelSceneNode> _cloth;
    /** V4C: where the hilt's pommel end lies: the cradle's middle less half the hilt as laid out. */
    glm::vec3 fixtureStart() const;
    /** V4C: whether \p piece is a candidate on the mat, brought out to compare and not chosen. */
    bool isCandidate(const Piece &piece) const;
    graphics::Texture *_texture {nullptr};
    glm::ivec2 _size {0};
    int _hovered {0};
    mutable std::map<std::string, float> _lengths;

    std::optional<std::string> opened();
    /** Stocks the ledger, once, with the tuning's count of each component of the table of parts. */
    void seedLedger();
    /** The piece \p reference names: an id, or a component, the first staged, else the first installed. */
    Piece *resolve(const std::string &reference);
    Piece *find(int id);
    Piece &add(std::string component, std::string category, bool fromLightsaber, Piece::Where where, int index, int order = 0);
    void remove(int id);
    /** The first free tray slot; slots past the staging limit take what comes out of the lightsaber. */
    int freeTraySlot() const;
    int stagedFromStorage() const;
    /** How many pieces of \p component came from storage, staged or installed. */
    int takenFromStorage(const std::string &component) const;
    /** The component just above \p place in the lightsaber, the last adapter of the joint above it or the part there; blank when none. */
    std::string above(int place) const;
    /** The component just below \p place: the first adapter of its joint or the part below; blank when none. */
    std::string below(int place) const;
    std::optional<std::string> installPart(Piece &piece);
    std::optional<std::string> installAdapter(Piece &piece, std::optional<int> joint);
    std::optional<std::string> installCrystal(Piece &piece);
    void sendToTray(Piece &piece);
    /**
     * Brings the pieces at the joints into line with the layout: chosen
     * adapters it left out go to the tray, the rest numbered as it has them,
     * and adapters made to measure appear and go as the joints need them.
     * Returns what to tell of what was set aside.
     */
    std::string syncJoints();
    void refuse(Piece &piece, const std::string &why);

    /** How long \p component is, from its bottom connector to its top one. */
    float lengthOf(const std::string &component) const;
    /** A part's extent along its axis, end to end, as drawn: what the label reports. */
    float extentOf(const std::string &component) const;
    /** Where each structural place and each joint's adapters lie along the fixture; \p closed, as built, whatever the bench shows. */
    void layOut(std::vector<Slot> &places, std::vector<std::vector<Slot>> &joints, bool closed = false) const;
    glm::vec3 traySlotPosition(int slot) const;
    /** Where \p piece belongs, and how it is turned there. */
    void restOf(const Piece &piece, const std::vector<Slot> &places, const std::vector<std::vector<Slot>> &joints,
                glm::vec3 &position, glm::quat &orientation) const;

    /** The chest's drawer, as far out as it is: the middle of its floor. */
    glm::mat4 drawerTransform() const;
    /** How a component of \p category lies in the drawer, from its compartment's middle: a part on its side, an activator standing as it would on a hilt. */
    glm::mat4 lieInBin(const std::string &category, const glm::vec3 &at, float length, float rise) const;
    // How the drawer's compartments are laid out: so many across and deep, so far apart.
    struct DrawerGrid {
        int columns {1};
        int rows {1};
        float spacingX {0.0f};
        float spacingY {0.0f};
        int perPage() const { return std::max(1, columns * rows); }
    };
    DrawerGrid drawerGrid() const;
    /** The handle on the front of the chest's drawer, as far out as it is. */
    glm::vec3 chestFront() const;
    /** The view down into the chest's drawer, open. V6: the build view, the hilt and the open case together. */
    View drawerView() const;
    /** V6: whether \p mouse, a point of the screen, is over the open case's tray. */
    bool pointsAtTray(const glm::vec2 &mouse) const;
    /** Shows the open drawer's page, rebuilding it when the drawer, its page or what storage can give changed. */
    void syncDrawers(float dt);
    /** Places \p node, a model of a lightsaber of \p components components, on the fixture, moved by \p offset. */
    void placeOnFixture(scene::ModelSceneNode &node, int components, const glm::vec3 &offset) const;
    void refreshOriginal();
    void drawDrawer();

    void buildScene();
    void dropScene();
    void syncScene(float dt);
    void placeCamera();
    void refreshPreview();
    glm::vec3 cameraPosition(const View &view) const;
    /** The point of the screen a point of the bench shows at; none when it is behind the camera. */
    std::optional<glm::vec2> toScreen(const glm::vec3 &point) const;
    /** The piece under a point of the screen; 0 when none. -1 for the storage cabinet. */
    int pick(const glm::vec2 &screen, glm::vec3 *onBench = nullptr) const;

    void handleMouse();
    void click(int picked, const glm::vec3 &onBench, bool second);
    void drawBar();
    void drawStorage();
    void drawInternals();
    void drawSelection();
    /** The panel of the fitting clicked on the hilt: move it, or take it off. */
    void drawFittingSelection();
    void drawInspection();
    // Composition pass: the bench's bar is a strip along the top of the screen, clear of the hilt;
    // the development views and switches have a small window of their own.
    void drawStrip();
    void drawDevelopment();
    bool _showDevelopment {false};
    /** Goes to the internals on their cloth, with their list; and back to the bench. */
    void openInternals(InternalsRegion region = InternalsRegion::Crystals);
    void closeInternals();
    bool _hoveredCloth {false};
    // V4G: the piece of the provisional hilt under the mouse, when the hilt is; and the empty place of the fixture under it.
    mutable int _hiltPiece {0};
    int _hoveredPlace {-1};
    /** Where the line from the eye through a point of the bench top is at \p height. */
    glm::vec3 atHeight(const glm::vec3 &onBench, float height) const;
    /** The empty place of the fixture at a point of the bench top; -1 for none. */
    int emptyPlaceAt(const glm::vec3 &onBench) const;
    void drawTuning();
    void drawLabels();
};

} // namespace game

} // namespace reone
