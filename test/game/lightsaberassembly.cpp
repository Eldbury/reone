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

#include <gtest/gtest.h>

#include <gmock/gmock.h>

#include "../fixtures/engine.h"
#include "../fixtures/game.h"
#include "../fixtures/resource.h"
#include "reone/game/game.h"
#include "reone/game/lightsaberassembly.h"
#include "reone/game/object/item.h"
#include "reone/graphics/animation.h"
#include "reone/graphics/mesh.h"
#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/resource/2da.h"
#include "reone/resource/gff.h"

using namespace reone;
using namespace reone::game;
using namespace reone::graphics;
using namespace reone::resource;

using testing::_;
using testing::AnyNumber;
using testing::Invoke;
using testing::Return;

namespace {

const glm::quat kIdentity {1.0f, 0.0f, 0.0f, 0.0f};
const glm::vec3 kBladeRoot {0.0f, 0.0f, 0.18f};
constexpr float kBladeBelowTop = 0.011f;

std::shared_ptr<ModelNode> addNode(ModelNode &parent, uint16_t number, const std::string &name, glm::vec3 position, glm::quat orientation = kIdentity) {
    auto node = std::make_shared<ModelNode>(number, name, position, orientation, false, &parent);
    parent.addChild(node);
    return node;
}

std::shared_ptr<ModelNode::TriangleMesh> mesh(bool saber = false) {
    auto result = std::make_shared<ModelNode::TriangleMesh>();
    result->saber = saber;
    return result;
}

// A lightsaber as the games ship one: a hilt mesh under a dummy, and blade
// meshes beneath the hilt, all beginning at one point and turned about the
// blade's axis, which \p axis turns +Z to. A double-bladed one has as many
// again beginning the other way.
std::shared_ptr<Model> makeRig(const std::string &name, glm::quat axis = kIdentity, int blades = 2, bool doubleBladed = false) {
    auto root = std::make_shared<ModelNode>(0, name, glm::vec3(0.0f), kIdentity, false, nullptr);
    auto dummy = addNode(*root, 1, "dummy01", glm::vec3(-0.1f, 0.0f, 0.2f), glm::angleAxis(glm::half_pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f)));
    auto hilt = addNode(*dummy, 2, "lshandle01", glm::vec3(0.1f, -0.27f, 0.0f), glm::angleAxis(-glm::half_pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f)));
    hilt->setMesh(mesh());
    const glm::vec3 bladeRoot = axis * kBladeRoot;
    for (int i = 0; i < blades; ++i) {
        auto blade = addNode(*hilt, static_cast<uint16_t>(3 + i), "plane" + std::to_string(i), bladeRoot,
                             axis * glm::angleAxis(glm::half_pi<float>() * i, glm::vec3(0.0f, 0.0f, 1.0f)));
        blade->setMesh(mesh(true));
        if (doubleBladed) {
            const glm::quat reversed = glm::angleAxis(glm::pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f)) * axis;
            auto other = addNode(*hilt, static_cast<uint16_t>(3 + blades + i), "plane" + std::to_string(blades + i), reversed * kBladeRoot, reversed);
            other->setMesh(mesh(true));
        }
    }
    auto animRoot = std::make_shared<ModelNode>(0, name, glm::vec3(0.0f), kIdentity, true, nullptr);
    auto powerup = std::make_shared<Animation>("powerup", 1.0f, 0.0f, name, animRoot, std::vector<Animation::Event>());
    auto model = std::make_shared<Model>(name, 0x10, root, std::vector<std::shared_ptr<Animation>> {powerup}, "", 1.0f);
    model->init();
    return model;
}

// A hilt mesh reaching \p below the blade root down and \p exit above it,
// along the blade's axis \p axis, kept on the CPU only.
std::shared_ptr<ModelNode::TriangleMesh> hiltMesh(glm::vec3 root, glm::quat axis, float exit, float below) {
    Mesh::VertexLayout layout;
    layout.stride = 3 * sizeof(float);
    layout.offPosition = 0;
    const glm::vec3 along = axis * glm::vec3(0.0f, 0.0f, 1.0f);
    const glm::vec3 across = axis * glm::vec3(0.02f, 0.0f, 0.0f);
    std::vector<Mesh::Vertex> vertices(3);
    vertices[0].position = root + along * exit;
    vertices[1].position = root - along * below + across;
    vertices[2].position = root - along * below - across;
    auto result = mesh();
    result->mesh = std::make_shared<Mesh>(std::move(vertices), layout, std::vector<Mesh::Face> {Mesh::Face({0, 1, 2})});
    return result;
}

// A part as exported: its origin at its bottom connector, its top one above,
// and an emitter's blade connector a little below its top.
std::shared_ptr<Model> makePart(const std::string &name, float length, bool emitter = false) {
    auto root = std::make_shared<ModelNode>(0, name, glm::vec3(0.0f), kIdentity, false, nullptr);
    addNode(*root, 1, "bottom", glm::vec3(0.0f));
    addNode(*root, 2, "top", glm::vec3(0.0f, 0.0f, length));
    if (emitter) {
        addNode(*root, 3, "blade", glm::vec3(0.0f, 0.0f, length - kBladeBelowTop));
    }
    addNode(*root, 4, name + "_g", glm::vec3(0.0f))->setMesh(mesh());
    auto model = std::make_shared<Model>(name, 0, root, std::vector<std::shared_ptr<Animation>>(), "", 1.0f);
    model->init();
    return model;
}

std::shared_ptr<TwoDA> catalogue() {
    TwoDA::Builder builder;
    builder.columns({"model", "category", "top", "bottom"});
    builder.row({"lsp_emt_s", "emitter", "", "S"});
    builder.row({"lsp_emt_m", "emitter", "", "M"});
    builder.row({"lsp_emt_x", "emitter", "", "X"});
    builder.row({"lsp_chm_st", "chamber", "S", "T"});
    builder.row({"lsp_chm_mm", "chamber", "M", "M"});
    builder.row({"lsp_adp_xm", "adapter", "X", "M"});
    builder.row({"lsp_bdy_tt", "body", "T", "T"});
    builder.row({"lsp_pml_t", "pommel", "T", ""});
    builder.row({"lsp_pml_m", "pommel", "M", ""});
    return std::shared_ptr<TwoDA>(builder.build());
}

std::map<std::string, std::shared_ptr<Model>> partModels() {
    return {
        {"lsp_emt_s", makePart("lsp_emt_s", 0.0955f, true)},
        {"lsp_emt_m", makePart("lsp_emt_m", 0.0955f, true)},
        {"lsp_chm_st", makePart("lsp_chm_st", 0.0955f)},
        {"lsp_chm_mm", makePart("lsp_chm_mm", 0.0955f)},
        {"lsp_bdy_tt", makePart("lsp_bdy_tt", 0.0992f)},
        {"lsp_pml_t", makePart("lsp_pml_t", 0.0064f)},
        {"lsp_pml_m", makePart("lsp_pml_m", 0.0125f)}};
}

// K1's colour crystals as upcrystals.2da lists them, cut to three colours, and
// a crystal listed with no long lightsaber.
std::shared_ptr<TwoDA> upcrystals() {
    TwoDA::Builder builder;
    builder.columns({"label", "template", "shortmdlvar", "longmdlvar", "doublemdlvar"});
    builder.row({"BLUE", "G_W_SBRCRSTL14", "g_w_shortsbr01", "g_w_lghtsbr01", "G_W_DBLSBR001"});
    builder.row({"GREEN", "G_W_SBRCRSTL16", "g_w_shortsbr03", "g_w_lghtsbr03", "G_W_DBLSBR003"});
    builder.row({"RED", "G_W_SBRCRSTL18", "g_w_shortsbr02", "g_w_lghtsbr02", "G_W_DBLSBR002"});
    builder.row({"SHORT", "G_W_SBRCRSTL99", "g_w_shortsbr99", "", ""});
    return std::shared_ptr<TwoDA>(builder.build());
}

constexpr int kLightsaberBaseItem = 8;

// baseitems.2da as far as a lightsaber reads it: row 8 is the long lightsaber.
std::shared_ptr<TwoDA> lightsaberBaseItems() {
    TwoDA::Builder builder;
    builder.columns({"itemclass", "itemtype", "genderspecific", "ammunitiontype"});
    for (int row = 0; row < kLightsaberBaseItem; ++row) {
        builder.row({"", "", "", ""});
    }
    builder.row({"w_lghtsbr", std::to_string(Item::kLightsaberItemType), "0", ""});
    return std::shared_ptr<TwoDA>(builder.build());
}

// A long lightsaber's colour template; its colour is its model variation. It
// has two properties, the second's cost value its variation.
std::shared_ptr<Gff> colourTemplate(int variation) {
    auto property = [](int name, int costValue) {
        return Gff::Builder()
            .type(0)
            .field(Gff::Field::newWord("PropertyName", static_cast<uint16_t>(name)))
            .field(Gff::Field::newByte("CostTable", 1))
            .field(Gff::Field::newWord("CostValue", static_cast<uint16_t>(costValue)))
            .build();
    };
    return Gff::Builder()
        .field(Gff::Field::newInt("BaseItem", kLightsaberBaseItem))
        .field(Gff::Field::newByte("ModelVariation", static_cast<uint8_t>(variation)))
        .field(Gff::Field::newCExoString("Tag", "g_w_lghtsbr0" + std::to_string(variation)))
        .field(Gff::Field::newList("PropertiesList", {property(38, 2), property(11, variation)}))
        .build();
}

// Parts from the emitter down, each hung from the bottom of the one before.
LightsaberConstruction stack(const std::vector<std::string> &components) {
    LightsaberConstruction construction;
    construction.identity = "0123456789abcdef0123456789abcdef";
    construction.crystal = "g_w_sbrcrstl14";
    for (int i = 0; i < static_cast<int>(components.size()); ++i) {
        construction.parts.push_back({components[i], i == 0 ? std::nullopt : std::optional<int>(i - 1), i == 0 ? "" : "bottom"});
    }
    return construction;
}

std::shared_ptr<Model> composeAssembly(const LightsaberAssembly &assembly, const Model &rig) {
    const auto models = partModels();
    std::vector<ModelPart> parts;
    for (auto &part : assembly.composition->parts) {
        parts.push_back(ModelPart {part.name, models.at(part.model), part.parentNode, part.mount, part.position, part.orientation});
    }
    return Model::compose("built", rig, parts, assembly.composition->meshlessNodes);
}

// A node's place in the hilt's frame.
glm::vec3 inHilt(const Model &model, const std::string &node) {
    const glm::mat4 hiltFrame = glm::inverse(model.getNodeByName("lshandle01")->absoluteTransform());
    return glm::vec3(hiltFrame * model.getNodeByName(node)->absoluteTransform()[3]);
}

void expectNear(const glm::vec3 &expected, const glm::vec3 &actual) {
    EXPECT_NEAR(expected.x, actual.x, 1e-5f);
    EXPECT_NEAR(expected.y, actual.y, 1e-5f);
    EXPECT_NEAR(expected.z, actual.z, 1e-5f);
}

} // namespace

TEST(LightsaberAssembly, hangs_each_fitting_where_it_was_put_on_its_part_and_a_sleeve_on_a_band_made_for_it) {
    // given: a chamber with one plain stretch; a plate on it, a sleeve beside it, a button put where no stretch holds it
    auto rig = makeRig("w_lghtsbr_001");
    TwoDA::Builder builder;
    builder.columns({"model", "category", "top", "bottom", "landings", "fitting"});
    builder.row({"lsp_emt_s", "emitter", "", "S", "", ""});
    builder.row({"lsp_chm_st", "chamber", "S", "T", "0.005:0.090:0.019", ""});
    builder.row({"lsp_act_box", "activator", "", "", "", "plate 0.030 0.020"});
    builder.row({"lsp_act_sleeve", "activator", "", "", "", "sleeve 0.030 0.020 0.034 0.0018"});
    builder.row({"lsp_act_knob", "activator", "", "", "", "button 0.010 0.010"});
    std::shared_ptr<TwoDA> table(builder.build());
    auto construction = stack({"lsp_emt_s", "lsp_chm_st"});
    LightsaberConstruction::Part plate {"lsp_act_box", 1, "surface"};
    plate.along = 0.025f;
    plate.turn = 225.0f;
    LightsaberConstruction::Part sleeve {"lsp_act_sleeve", 1, "surface"};
    sleeve.along = 0.070f;
    sleeve.turn = 45.0f;
    LightsaberConstruction::Part astray {"lsp_act_knob", 1, "surface"};
    astray.along = 0.0f;
    construction.parts.push_back(plate);
    construction.parts.push_back(sleeve);
    construction.parts.push_back(astray);

    // when
    auto assembly = assembleLightsaber(construction, "w_lghtsbr_001", *rig, table.get());

    // then
    ASSERT_TRUE(assembly.composition);
    const auto &parts = assembly.composition->parts;
    ASSERT_EQ(5u, parts.size());
    EXPECT_EQ("part2", parts[2].name);
    EXPECT_EQ("part1_surface", parts[2].parentNode);
    EXPECT_EQ("mount", parts[2].mount);
    EXPECT_NEAR(0.025f, parts[2].position.z, 1e-6f);
    EXPECT_NEAR(0.019f * std::cos(glm::radians(15.0f)), glm::length(glm::vec2(parts[2].position)), 1e-6f);
    EXPECT_EQ("part3band", parts[3].name);
    EXPECT_EQ("ring12_0420_0420_0340_lsp_sleeve", parts[3].model);
    EXPECT_EQ("part1_surface", parts[3].parentNode);
    EXPECT_NEAR(0.070f - 0.017f, parts[3].position.z, 1e-6f);
    EXPECT_EQ("part3", parts[4].name);
    EXPECT_EQ("lsp_act_sleeve", parts[4].model);
    EXPECT_EQ(std::vector<std::string> {"activator lsp_act_knob has no place on lsp_chm_st where it was put"}, assembly.problems);
}

TEST(LightsaberAssembly, hangs_the_emitter_where_the_blade_begins_and_each_part_from_the_one_above) {
    // given
    auto rig = makeRig("w_lghtsbr_001");
    auto table = catalogue();

    // when
    auto assembly = assembleLightsaber(stack({"lsp_emt_s", "lsp_chm_st", "lsp_bdy_tt", "lsp_pml_t"}), "w_lghtsbr_001", *rig, table.get());

    // then
    EXPECT_TRUE(assembly.problems.empty());
    ASSERT_TRUE(assembly.composition);
    const auto &composition = *assembly.composition;
    EXPECT_EQ("w_lghtsbr_001", composition.base);
    EXPECT_EQ(std::set<std::string> {"lshandle01"}, composition.meshlessNodes);
    ASSERT_EQ(4u, composition.parts.size());
    EXPECT_EQ("lsp_emt_s", composition.parts[0].model);
    EXPECT_EQ("lshandle01", composition.parts[0].parentNode);
    EXPECT_EQ("blade", composition.parts[0].mount);
    expectNear(kBladeRoot, composition.parts[0].position);
    EXPECT_EQ(kIdentity, composition.parts[0].orientation);
    for (size_t i = 1; i < composition.parts.size(); ++i) {
        EXPECT_EQ(composition.parts[i - 1].name + "_bottom", composition.parts[i].parentNode);
        EXPECT_EQ("top", composition.parts[i].mount);
        EXPECT_EQ(glm::vec3(0.0f), composition.parts[i].position);
    }
}

TEST(LightsaberAssembly, puts_the_blade_connector_on_the_blade_root_and_each_top_on_the_bottom_above) {
    // given
    auto rig = makeRig("w_lghtsbr_001");
    auto table = catalogue();
    auto assembly = assembleLightsaber(stack({"lsp_emt_s", "lsp_chm_st", "lsp_bdy_tt", "lsp_pml_t"}), "w_lghtsbr_001", *rig, table.get());

    // when
    auto built = composeAssembly(assembly, *rig);

    // then: the hilt mesh is gone, the blades stay as they were
    EXPECT_FALSE(built->getNodeByName("lshandle01")->isMesh());
    for (auto &blade : rig->getNodeByName("lshandle01")->children()) {
        auto drawn = built->getNodeByName(blade->name());
        ASSERT_TRUE(drawn);
        EXPECT_EQ(blade->number(), drawn->number());
        EXPECT_EQ(blade->mesh(), drawn->mesh());
        EXPECT_EQ(blade->absoluteTransform(), drawn->absoluteTransform());
    }
    EXPECT_EQ(rig->getAnimation("powerup"), built->getAnimation("powerup"));
    // and the hilt runs down from the blade root, joint against joint
    expectNear(kBladeRoot, inHilt(*built, "part0_blade"));
    expectNear(kBladeRoot + glm::vec3(0.0f, 0.0f, kBladeBelowTop), inHilt(*built, "part0_top"));
    for (int i = 1; i < 4; ++i) {
        const auto above = "part" + std::to_string(i - 1) + "_bottom";
        const auto own = "part" + std::to_string(i) + "_top";
        expectNear(inHilt(*built, above), inHilt(*built, own));
    }
    const float length = 0.0955f + 0.0955f + 0.0992f + 0.0064f - kBladeBelowTop;
    expectNear(kBladeRoot - glm::vec3(0.0f, 0.0f, length), inHilt(*built, "part3_bottom"));
}

TEST(LightsaberAssembly, follows_a_blade_that_runs_along_another_axis_of_its_hilt) {
    // given: a short lightsaber's blade runs along the hilt's +Y
    const glm::quat alongY = glm::angleAxis(-glm::half_pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f));
    auto rig = makeRig("w_shortsbr_001", alongY);
    auto table = catalogue();

    // when
    auto assembly = assembleLightsaber(stack({"lsp_emt_s", "lsp_chm_st"}), "w_shortsbr_001", *rig, table.get());
    auto built = composeAssembly(assembly, *rig);

    // then
    const glm::vec3 root = alongY * kBladeRoot;
    expectNear(root, inHilt(*built, "part0_blade"));
    expectNear(root + glm::vec3(0.0f, kBladeBelowTop, 0.0f), inHilt(*built, "part0_top"));
    expectNear(root - glm::vec3(0.0f, 2 * 0.0955f - kBladeBelowTop, 0.0f), inHilt(*built, "part1_bottom"));
}

TEST(LightsaberAssembly, draws_joints_that_do_not_mate_as_built_and_tells_them) {
    // given
    auto rig = makeRig("w_lghtsbr_001");
    auto table = catalogue();

    // when: an S emitter on an M chamber, and a non-standard adapter on an X emitter
    auto unfit = assembleLightsaber(stack({"lsp_emt_s", "lsp_chm_mm", "lsp_pml_m"}), "w_lghtsbr_001", *rig, table.get());
    auto nonStandard = assembleLightsaber(stack({"lsp_emt_x", "lsp_adp_xm", "lsp_pml_m"}), "w_lghtsbr_001", *rig, table.get());

    // then
    ASSERT_TRUE(unfit.composition);
    EXPECT_EQ(3u, unfit.composition->parts.size());
    EXPECT_EQ(std::vector<std::string> {"lsp_emt_s bottom (S) does not mate with lsp_chm_mm top (M)"}, unfit.problems);
    ASSERT_TRUE(nonStandard.composition);
    EXPECT_EQ(std::vector<std::string> {"lsp_emt_x bottom (X) does not mate with lsp_adp_xm top (X)"}, nonStandard.problems);
}

TEST(LightsaberAssembly, does_not_draw_parts_that_cannot_be_hung) {
    auto rig = makeRig("w_lghtsbr_001");
    auto twoBlades = makeRig("w_dblsbr_001", kIdentity, 2, true);
    auto noBlade = makeRig("w_lghtsbr_001", kIdentity, 0);
    auto table = catalogue();
    auto sideways = stack({"lsp_emt_s", "lsp_chm_st"});
    sideways.parts[1].socket = "flank";
    auto onTheSide = stack({"lsp_emt_s", "lsp_chm_st"});
    onTheSide.parts[1].socket = "side";
    auto twoBelow = stack({"lsp_emt_s", "lsp_chm_st", "lsp_bdy_tt"});
    twoBelow.parts[2].parent = 0;
    auto aboveTheEmitter = stack({"lsp_emt_s", "lsp_chm_st"});
    aboveTheEmitter.parts[1].socket = "top";
    auto belowThePommel = stack({"lsp_emt_s", "lsp_chm_st", "lsp_pml_t", "lsp_bdy_tt"});
    auto none = stack({});
    struct Case {
        LightsaberConstruction construction;
        const Model *model;
        const TwoDA *table;
        std::string problem;
    };
    const std::vector<Case> cases {
        {stack({"lsp_emt_s"}), rig.get(), nullptr, "there is no table of lightsaber parts, lightsaberparts.2da"},
        {stack({"lsp_emt_s", "lsp_chm_zz"}), rig.get(), table.get(), "part lsp_chm_zz is not in lightsaberparts.2da"},
        {stack({"lsp_chm_st", "lsp_bdy_tt"}), rig.get(), table.get(), "its first part, lsp_chm_st, is not an emitter"},
        {sideways, rig.get(), table.get(), "part lsp_chm_st hangs from connector flank, which takes no part"},
        {onTheSide, rig.get(), table.get(), "part lsp_chm_st hangs from the side of lsp_emt_s, where only an activator goes"},
        {twoBelow, rig.get(), table.get(), "two parts hang from the bottom connector of lsp_emt_s"},
        {aboveTheEmitter, rig.get(), table.get(), "part lsp_emt_s has no top connector to hang lsp_chm_st from"},
        {belowThePommel, rig.get(), table.get(), "part lsp_pml_t has no bottom connector to hang lsp_bdy_tt from"},
        {none, rig.get(), table.get(), "it has no parts"},
        {stack({"lsp_emt_s"}), noBlade.get(), table.get(), "model w_lghtsbr_001 has no blade"},
        {stack({"lsp_emt_s"}), twoBlades.get(), table.get(), "model w_lghtsbr_001 has more than one blade"},
    };
    for (size_t i = 0; i < cases.size(); ++i) {
        // when
        auto assembly = assembleLightsaber(cases[i].construction, "w_lghtsbr_001", *cases[i].model, cases[i].table);

        // then
        EXPECT_FALSE(assembly.composition) << "case " << i;
        EXPECT_EQ(std::vector<std::string> {cases[i].problem}, assembly.problems) << "case " << i;
    }
}

TEST(LightsaberAssembly, finds_the_colour_template_a_crystal_gives_each_kind_of_lightsaber) {
    // given
    auto table = upcrystals();

    // then
    EXPECT_EQ(std::optional<std::string>("g_w_lghtsbr02"), crystalColourTemplate(*table, "g_w_sbrcrstl18", Item::kLightsaberItemType));
    EXPECT_EQ(std::optional<std::string>("g_w_shortsbr02"), crystalColourTemplate(*table, "G_W_SBRCRSTL18", Item::kShortLightsaberItemType));
    EXPECT_EQ(std::optional<std::string>("g_w_dblsbr002"), crystalColourTemplate(*table, "g_w_sbrcrstl18", Item::kDoubleLightsaberItemType));
    EXPECT_FALSE(crystalColourTemplate(*table, "g_w_sbrcrstl01", Item::kLightsaberItemType));
    EXPECT_FALSE(crystalColourTemplate(*table, "g_w_sbrcrstl99", Item::kLightsaberItemType));
    EXPECT_FALSE(crystalColourTemplate(*table, "g_w_sbrcrstl18", Item::kGrenadeItemType));
}

namespace {

/**
 * Items drawn on their own engine, so the expectations one test sets on the
 * resource mocks never reach another.
 */
class BuiltLightsaberModelTest : public testing::Test {
protected:
    void SetUp() override {
        _engine.init();
        _game = std::make_unique<Game>(GameID::KotOR, "", _engine.options(), _engine.services(), _console);
        _rig = makeRig("w_lghtsbr_001");
        _composed = makeRig("composed");
        auto &models = _engine.resourceModule().models();
        EXPECT_CALL(models, get(_)).Times(AnyNumber());
        ON_CALL(models, get(_)).WillByDefault(Return(_rig));
        ON_CALL(models, compose(_)).WillByDefault(Invoke([this](const ModelComposition &composition) {
            _composedKeys.push_back(composition.key());
            _composedBases.push_back(composition.base);
            return _composed;
        }));
        auto &twoDas = _engine.resourceModule().twoDas();
        ON_CALL(twoDas, get(std::string(kLightsaberPartsTable))).WillByDefault(Return(catalogue()));
        ON_CALL(twoDas, get(std::string("upcrystals"))).WillByDefault(Return(upcrystals()));
        ON_CALL(twoDas, get(std::string("baseitems"))).WillByDefault(Return(lightsaberBaseItems()));
        auto &gffs = _engine.resourceModule().gffs();
        EXPECT_CALL(gffs, get(_, _)).Times(AnyNumber());
        for (int variation : {1, 2, 3, 5}) {
            ON_CALL(gffs, get("g_w_lghtsbr0" + std::to_string(variation), ResType::Uti)).WillByDefault(Return(colourTemplate(variation)));
        }
    }

    // A lightsaber made from a template of the given variation, then built
    // from parts around a crystal.
    std::shared_ptr<Item> builtItem(const std::vector<std::string> &components, const std::string &crystal = "g_w_sbrcrstl14", int variation = 5) {
        auto item = _game->newItem();
        item->deserialize(*colourTemplate(variation), SerializedIdentityContext::templateResource("g_w_lghtsbr0" + std::to_string(variation)));
        item->constructLightsaber(stack(components).parts, crystal);
        return item;
    }

    // The base of the model last composed.
    std::string composedBase() const {
        return _composedBases.empty() ? "" : _composedBases.back();
    }

    TestEngine _engine;
    StubConsole _console;
    std::unique_ptr<Game> _game;
    std::shared_ptr<Model> _rig;
    std::shared_ptr<Model> _composed;
    std::vector<std::string> _composedKeys;
    std::vector<std::string> _composedBases;
};

} // namespace

TEST_F(BuiltLightsaberModelTest, lightsabers_built_alike_are_drawn_with_one_model_whatever_their_identities) {
    // given
    auto first = builtItem({"lsp_emt_s", "lsp_chm_st", "lsp_pml_t"});
    auto second = builtItem({"lsp_emt_s", "lsp_chm_st", "lsp_pml_t"});
    auto other = builtItem({"lsp_emt_s", "lsp_chm_st", "lsp_bdy_tt", "lsp_pml_t"});
    EXPECT_CALL(_engine.resourceModule().models(), compose(_)).Times(3);

    // when
    auto firstModel = first->model();
    auto secondModel = second->model();
    other->model();

    // then
    EXPECT_NE(first->lightsaberConstruction()->identity, second->lightsaberConstruction()->identity);
    EXPECT_EQ(_composed, firstModel);
    EXPECT_EQ(_composed, secondModel);
    ASSERT_EQ(3u, _composedKeys.size());
    EXPECT_EQ(_composedKeys[0], _composedKeys[1]);
    EXPECT_NE(_composedKeys[0], _composedKeys[2]);
    EXPECT_EQ(std::string::npos, _composedKeys[0].find(first->lightsaberConstruction()->identity));
}

TEST_F(BuiltLightsaberModelTest, a_lightsaber_rebuilt_is_drawn_with_its_new_parts_and_another_keeps_its_own) {
    // given
    auto rebuilt = builtItem({"lsp_emt_s", "lsp_chm_st", "lsp_pml_t"});
    auto untouched = builtItem({"lsp_emt_s", "lsp_chm_st", "lsp_pml_t"});
    EXPECT_CALL(_engine.resourceModule().models(), compose(_)).Times(4);
    rebuilt->model();
    untouched->model();

    // when
    rebuilt->setLightsaberParts(stack({"lsp_emt_s", "lsp_chm_st", "lsp_bdy_tt", "lsp_pml_t"}).parts);
    rebuilt->model();
    untouched->model();

    // then
    ASSERT_EQ(4u, _composedKeys.size());
    EXPECT_NE(_composedKeys[0], _composedKeys[2]);
    EXPECT_EQ(_composedKeys[1], _composedKeys[3]);
}

TEST_F(BuiltLightsaberModelTest, a_lightsaber_whose_parts_cannot_be_hung_is_drawn_as_its_model_and_keeps_its_record) {
    // given
    auto item = builtItem({"lsp_emt_s", "lsp_unknown"});
    const auto record = *item->lightsaberConstruction();
    EXPECT_CALL(_engine.resourceModule().models(), compose(_)).Times(0);

    // when
    auto model = item->model();

    // then
    EXPECT_EQ(_rig, model);
    EXPECT_EQ(record, *item->lightsaberConstruction());
}

TEST_F(BuiltLightsaberModelTest, a_lightsaber_whose_parts_do_not_load_is_drawn_as_its_model) {
    // given
    auto item = builtItem({"lsp_emt_s", "lsp_chm_st"});
    EXPECT_CALL(_engine.resourceModule().models(), compose(_)).WillOnce(Return(nullptr));

    // when
    auto model = item->model();

    // then
    EXPECT_EQ(_rig, model);
}

TEST_F(BuiltLightsaberModelTest, an_item_not_built_from_parts_is_drawn_as_before) {
    // given
    auto item = _game->newItem();
    EXPECT_CALL(_engine.resourceModule().twoDas(), get(std::string(kLightsaberPartsTable))).Times(0);
    EXPECT_CALL(_engine.resourceModule().models(), compose(_)).Times(0);

    // when
    auto model = item->model();

    // then
    EXPECT_EQ(_rig, model);
}

TEST_F(BuiltLightsaberModelTest, a_built_lightsaber_takes_its_blade_from_its_crystal_not_its_own_model) {
    // given: lightsabers made from the violet template, built around blue and red crystals
    auto blue = builtItem({"lsp_emt_s", "lsp_chm_st", "lsp_pml_t"}, "g_w_sbrcrstl14");
    auto red = builtItem({"lsp_emt_s", "lsp_chm_st", "lsp_pml_t"}, "g_w_sbrcrstl18");
    EXPECT_CALL(_engine.resourceModule().models(), compose(_)).Times(2);

    // when
    blue->model();
    const auto blueBase = composedBase();
    red->model();
    const auto redBase = composedBase();

    // then
    EXPECT_EQ("w_lghtsbr_005", blue->modelResRef());
    EXPECT_EQ("w_lghtsbr_001", blueBase);
    EXPECT_EQ("w_lghtsbr_002", redBase);
    ASSERT_EQ(2u, _composedKeys.size());
    EXPECT_NE(_composedKeys[0], _composedKeys[1]);
}

TEST_F(BuiltLightsaberModelTest, a_new_crystal_changes_the_blade_and_nothing_else) {
    // given
    auto item = builtItem({"lsp_emt_s", "lsp_chm_st", "lsp_pml_t"}, "g_w_sbrcrstl14");
    const auto before = *item->lightsaberConstruction();
    EXPECT_CALL(_engine.resourceModule().models(), compose(_)).Times(2);
    item->model();

    // when
    item->setLightsaberCrystal("g_w_sbrcrstl16");
    item->model();

    // then
    EXPECT_EQ("w_lghtsbr_003", composedBase());
    EXPECT_EQ(before.identity, item->lightsaberConstruction()->identity);
    EXPECT_EQ(before.parts, item->lightsaberConstruction()->parts);
    EXPECT_EQ("w_lghtsbr_005", item->modelResRef());
}

TEST_F(BuiltLightsaberModelTest, a_crystal_that_gives_no_colour_leaves_the_items_own_blade) {
    // given: a crystal no row lists, one listed only for short lightsabers,
    // and one whose colour template is missing
    auto unlisted = builtItem({"lsp_emt_s", "lsp_chm_st"}, "g_w_sbrcrstl01");
    auto shortOnly = builtItem({"lsp_emt_s", "lsp_chm_st"}, "g_w_sbrcrstl99");
    ON_CALL(_engine.resourceModule().gffs(), get("g_w_lghtsbr02", ResType::Uti)).WillByDefault(Return(nullptr));
    auto missingTemplate = builtItem({"lsp_emt_s", "lsp_chm_st"}, "g_w_sbrcrstl18");
    EXPECT_CALL(_engine.resourceModule().models(), compose(_)).Times(3);

    // when, then
    unlisted->model();
    EXPECT_EQ("w_lghtsbr_005", composedBase());
    shortOnly->model();
    EXPECT_EQ("w_lghtsbr_005", composedBase());
    missingTemplate->model();
    EXPECT_EQ("w_lghtsbr_005", composedBase());
    EXPECT_EQ("g_w_sbrcrstl18", missingTemplate->lightsaberConstruction()->crystal);
}

TEST_F(BuiltLightsaberModelTest, a_crystal_whose_model_is_missing_leaves_the_items_own_blade) {
    // given
    ON_CALL(_engine.resourceModule().models(), get("w_lghtsbr_003")).WillByDefault(Return(nullptr));
    auto item = builtItem({"lsp_emt_s", "lsp_chm_st"}, "g_w_sbrcrstl16");
    EXPECT_CALL(_engine.resourceModule().models(), compose(_)).Times(1);

    // when
    item->model();

    // then
    EXPECT_EQ("w_lghtsbr_005", composedBase());
}

TEST_F(BuiltLightsaberModelTest, a_new_built_lightsaber_is_its_crystals_colour_with_every_property_marked_as_its) {
    // when
    auto lightsaber = newBuiltLightsaber(*_game, "G_W_SBRCRSTL18", Item::kLightsaberItemType, stack({"lsp_emt_s", "lsp_chm_st"}).parts);

    // then
    ASSERT_TRUE(lightsaber);
    ASSERT_TRUE(lightsaber->lightsaberConstruction());
    EXPECT_EQ("g_w_sbrcrstl18", lightsaber->lightsaberConstruction()->crystal);
    EXPECT_EQ(32u, lightsaber->lightsaberConstruction()->identity.size());
    EXPECT_EQ(stack({"lsp_emt_s", "lsp_chm_st"}).parts, lightsaber->lightsaberConstruction()->parts);
    EXPECT_EQ("g_w_lghtsbr02", lightsaber->tag());
    ASSERT_EQ(2u, lightsaber->properties().size());
    for (const auto &property : lightsaber->properties()) {
        EXPECT_EQ("g_w_lghtsbr02", property.colourTemplate);
    }
    EXPECT_TRUE(lightsaber->knowsColourContribution(nullptr));
}

TEST_F(BuiltLightsaberModelTest, no_lightsaber_is_built_around_a_crystal_without_a_colour_or_its_template) {
    // given
    ON_CALL(_engine.resourceModule().gffs(), get("g_w_lghtsbr03", ResType::Uti)).WillByDefault(Return(nullptr));

    // then
    EXPECT_FALSE(newBuiltLightsaber(*_game, "g_w_sbrcrstl01", Item::kLightsaberItemType, stack({"lsp_emt_s"}).parts));
    EXPECT_FALSE(newBuiltLightsaber(*_game, "g_w_sbrcrstl99", Item::kLightsaberItemType, stack({"lsp_emt_s"}).parts));
    EXPECT_FALSE(newBuiltLightsaber(*_game, "g_w_sbrcrstl16", Item::kLightsaberItemType, stack({"lsp_emt_s"}).parts));
}

TEST(LightsaberAssembly, the_table_of_parts_checks_a_hilt_without_a_model) {
    // given
    auto table = catalogue();
    auto twoBelow = stack({"lsp_emt_s", "lsp_chm_st", "lsp_bdy_tt"});
    twoBelow.parts[2].parent = 0;

    // when
    const auto fit = checkLightsaberParts(stack({"lsp_emt_s", "lsp_chm_st", "lsp_bdy_tt", "lsp_pml_t"}).parts, table.get());
    const auto unfit = checkLightsaberParts(stack({"lsp_emt_s", "lsp_chm_mm", "lsp_pml_m"}).parts, table.get());
    const auto refused = checkLightsaberParts(twoBelow.parts, table.get());
    const auto none = checkLightsaberParts({}, table.get());
    const auto noTable = checkLightsaberParts(stack({"lsp_emt_s"}).parts, nullptr);

    // then
    EXPECT_FALSE(fit.refusal);
    EXPECT_TRUE(fit.unmated.empty());
    EXPECT_FALSE(unfit.refusal);
    EXPECT_EQ(std::vector<std::string> {"lsp_emt_s bottom (S) does not mate with lsp_chm_mm top (M)"}, unfit.unmated);
    EXPECT_EQ(std::optional<std::string>("two parts hang from the bottom connector of lsp_emt_s"), refused.refusal);
    EXPECT_EQ(std::optional<std::string>("it has no parts"), none.refusal);
    EXPECT_EQ(std::optional<std::string>("there is no table of lightsaber parts, lightsaberparts.2da"), noTable.refusal);
}

TEST(LightsaberAssembly, one_joint_is_checked_alone_whatever_else_the_hilt_has) {
    // given
    auto table = catalogue();

    // when: no emitter need be there, a bench joining parts in any order
    const auto mated = lightsaberJointMisfit("lsp_chm_st", "lsp_bdy_tt", table.get());
    const auto unmated = lightsaberJointMisfit("lsp_emt_s", "lsp_chm_mm", table.get());
    const auto neverMates = lightsaberJointMisfit("lsp_emt_x", "lsp_adp_xm", table.get());
    const auto nothingBelow = lightsaberJointMisfit("lsp_pml_t", "lsp_bdy_tt", table.get());
    const auto nothingAbove = lightsaberJointMisfit("lsp_bdy_tt", "lsp_emt_s", table.get());
    const auto unlisted = lightsaberJointMisfit("lsp_chm_st", "lsp_bdy_zz", table.get());
    const auto noTable = lightsaberJointMisfit("lsp_chm_st", "lsp_bdy_tt", nullptr);

    // then: told as the whole hilt's check tells an unmated joint
    EXPECT_FALSE(mated);
    EXPECT_EQ(std::optional<std::string>("lsp_emt_s bottom (S) does not mate with lsp_chm_mm top (M)"), unmated);
    EXPECT_EQ(std::optional<std::string>("lsp_emt_x bottom (X) does not mate with lsp_adp_xm top (X)"), neverMates);
    EXPECT_EQ(std::optional<std::string>("part lsp_pml_t has no bottom connector to hang lsp_bdy_tt from"), nothingBelow);
    EXPECT_EQ(std::optional<std::string>("part lsp_emt_s has no top connector to hang by"), nothingAbove);
    EXPECT_EQ(std::optional<std::string>("part lsp_bdy_zz is not in lightsaberparts.2da"), unlisted);
    EXPECT_EQ(std::optional<std::string>("there is no table of lightsaber parts, lightsaberparts.2da"), noTable);
}

TEST_F(BuiltLightsaberModelTest, no_lightsaber_is_built_of_parts_the_table_refuses_or_whose_joints_do_not_mate) {
    // given
    auto sideways = stack({"lsp_emt_s", "lsp_chm_st"});
    sideways.parts[1].socket = "side";

    // then
    EXPECT_FALSE(newBuiltLightsaber(*_game, "g_w_sbrcrstl14", Item::kLightsaberItemType, stack({"lsp_emt_s", "lsp_chm_zz"}).parts));
    EXPECT_FALSE(newBuiltLightsaber(*_game, "g_w_sbrcrstl14", Item::kLightsaberItemType, stack({"lsp_chm_st", "lsp_bdy_tt"}).parts));
    EXPECT_FALSE(newBuiltLightsaber(*_game, "g_w_sbrcrstl14", Item::kLightsaberItemType, sideways.parts));
    EXPECT_FALSE(newBuiltLightsaber(*_game, "g_w_sbrcrstl14", Item::kLightsaberItemType, stack({"lsp_emt_s", "lsp_chm_mm", "lsp_pml_m"}).parts));
    EXPECT_FALSE(newBuiltLightsaber(*_game, "g_w_sbrcrstl14", Item::kLightsaberItemType, {}));
    EXPECT_TRUE(newBuiltLightsaber(*_game, "g_w_sbrcrstl14", Item::kLightsaberItemType, stack({"lsp_emt_s", "lsp_chm_st", "lsp_pml_t"}).parts));
}

TEST(LightsaberAssembly, hangs_the_emitter_where_the_blade_leaves_the_models_own_hilt) {
    // given: a long lightsaber whose hilt reaches 0.011 above where its blade
    // begins, and a short one, its blade along the hilt's +Y, whose hilt hides
    // the first 0.0726 of its blade
    const glm::quat alongY = glm::angleAxis(-glm::half_pi<float>(), glm::vec3(1.0f, 0.0f, 0.0f));
    auto longRig = makeRig("w_lghtsbr_001");
    auto shortRig = makeRig("w_shortsbr_001", alongY);
    longRig->getNodeByName("lshandle01")->setMesh(hiltMesh(kBladeRoot, kIdentity, 0.011f, 0.3245f));
    shortRig->getNodeByName("lshandle01")->setMesh(hiltMesh(alongY * kBladeRoot, alongY, 0.0726f, 0.2595f));
    auto table = catalogue();

    // when
    auto longBuilt = composeAssembly(assembleLightsaber(stack({"lsp_emt_s", "lsp_chm_st"}), "w_lghtsbr_001", *longRig, table.get()), *longRig);
    auto shortBuilt = composeAssembly(assembleLightsaber(stack({"lsp_emt_s", "lsp_chm_st"}), "w_shortsbr_001", *shortRig, table.get()), *shortRig);

    // then: the emitter's blade connector is where each hilt let the blade out
    expectNear(kBladeRoot + glm::vec3(0.0f, 0.0f, 0.011f), inHilt(*longBuilt, "part0_blade"));
    expectNear(alongY * kBladeRoot + glm::vec3(0.0f, 0.0726f, 0.0f), inHilt(*shortBuilt, "part0_blade"));
    // and the blades themselves stay where they were
    for (const auto &[rig, built] : {std::pair {longRig, longBuilt}, std::pair {shortRig, shortBuilt}}) {
        for (auto &blade : rig->getNodeByName("lshandle01")->children()) {
            EXPECT_EQ(blade->absoluteTransform(), built->getNodeByName(blade->name())->absoluteTransform());
        }
    }
}

TEST(LightsaberAssembly, an_adapter_made_to_measure_is_a_component_named_by_its_two_sizes) {
    // given: sizes S and T listed, and a ring of no standard size on a body
    auto table = catalogue();
    TwoDA::Builder builder;
    builder.columns({"label", "diameter"});
    builder.row({"S", "390"});
    builder.row({"T", "365"});
    auto sizes = std::shared_ptr<TwoDA>(builder.build());

    // when
    const auto made = madeLightsaberAdapter("S", "M");
    const auto toMeasure = madeLightsaberAdapter("T", "D0469", 0.005f);

    // then: it is an adapter, with those connectors, joining what a modelled one of them would
    EXPECT_EQ("lsa_s_m", made);
    EXPECT_EQ("lsa_t_d0469_0050", toMeasure);
    EXPECT_TRUE(isMadeLightsaberAdapter(made));
    EXPECT_FALSE(isMadeLightsaberAdapter("lsp_adp_xm"));
    EXPECT_EQ(std::optional<std::string>("adapter"), lightsaberPartCategory(made, table.get()));
    EXPECT_EQ(std::optional<std::string>("chamber"), lightsaberPartCategory("lsp_chm_st", table.get()));
    EXPECT_FALSE(lightsaberPartCategory("lsp_chm_zz", table.get()));
    EXPECT_FALSE(lightsaberJointMisfit("lsp_emt_s", made, table.get()));
    EXPECT_FALSE(lightsaberJointMisfit(made, "lsp_chm_mm", table.get()));
    EXPECT_EQ(std::optional<std::string>("lsa_s_m bottom (M) does not mate with lsp_chm_st top (S)"), lightsaberJointMisfit(made, "lsp_chm_st", table.get()));
    EXPECT_EQ((std::optional<std::pair<std::string, std::string>>(std::make_pair(std::string("S"), std::string("M")))),
              lightsaberJointSizes("lsp_emt_s", "lsp_chm_mm", table.get()));
    // and a whole hilt with it between two sizes is checked as any other
    const auto check = checkLightsaberParts(stack({"lsp_emt_s", made, "lsp_chm_mm", "lsp_pml_m"}).parts, table.get());
    EXPECT_FALSE(check.refusal);
    EXPECT_TRUE(check.unmated.empty());
    // and it is drawn as the ring between its sizes' diameters, a listed one or one written out; a modelled part as itself
    // V8B: made adapters are tubes, their bore 2.2 mm inside the narrower end (b: its diameter across corners)
    EXPECT_EQ(std::optional<std::string>("ring12_0365_0390_0034_b0319_lsp_fin_steel"), lightsaberPartModel(madeLightsaberAdapter("T", "S"), sizes.get()));
    EXPECT_EQ(std::optional<std::string>("ring12_0365_0469_0050_b0319_lsp_fin_steel"), lightsaberPartModel(toMeasure, sizes.get()));
    EXPECT_EQ(std::optional<std::string>("lsp_chm_st"), lightsaberPartModel("lsp_chm_st", sizes.get()));
    EXPECT_FALSE(lightsaberPartModel(made, sizes.get()));
    EXPECT_FALSE(lightsaberPartModel(made, nullptr));
}

TEST(LightsaberAssembly, joints_are_made_by_the_adapters_chosen_directly_or_to_measure_and_only_where_they_can_be) {
    // given: sizes S, T and M with diameters; X has none
    auto table = catalogue();
    TwoDA::Builder builder;
    builder.columns({"label", "diameter"});
    builder.row({"S", "390"});
    builder.row({"T", "365"});
    builder.row({"M", "417"});
    auto sizes = std::shared_ptr<TwoDA>(builder.build());
    const std::vector<std::vector<std::string>> none(3);
    using Components = std::vector<std::string>;

    // when
    const auto direct = resolveLightsaberJoints({"lsp_emt_s", "lsp_chm_st", "lsp_bdy_tt", "lsp_pml_t"}, none, table.get(), sizes.get());
    const auto made = resolveLightsaberJoints({"lsp_emt_m", "lsp_chm_st", "lsp_bdy_tt", "lsp_pml_m"}, none, table.get(), sizes.get());
    const auto gap = resolveLightsaberJoints({"lsp_emt_m", "", "lsp_bdy_tt", ""}, none, table.get(), sizes.get());
    const auto kept = resolveLightsaberJoints({"lsp_emt_m", "lsp_chm_st", "", ""}, {{"lsa_m_s"}, {}, {}}, table.get(), sizes.get());
    const auto provisional = resolveLightsaberJoints({"lsp_emt_m", "", "", ""}, {{"lsa_m_s"}, {}, {}}, table.get(), sizes.get());
    const auto setAside = resolveLightsaberJoints({"lsp_emt_s", "lsp_chm_st", "", ""}, {{"lsa_m_s"}, {}, {}}, table.get(), sizes.get());
    const auto noDiameter = resolveLightsaberJoints({"lsp_emt_x", "lsp_chm_st", "", ""}, none, table.get(), sizes.get());
    const auto noSizes = resolveLightsaberJoints({"lsp_emt_m", "lsp_chm_st", "", ""}, none, table.get(), nullptr);

    // then: parts that join are joined directly
    EXPECT_EQ(Components({"lsp_emt_s", "lsp_chm_st", "lsp_bdy_tt", "lsp_pml_t"}), direct.components);
    for (const auto &joint : direct.joints) {
        EXPECT_FALSE(joint.made);
        EXPECT_FALSE(joint.problem);
    }
    // and parts of two sizes by a transition made to measure, each joint by itself
    EXPECT_EQ(Components({"lsp_emt_m", "lsa_m_s", "lsp_chm_st", "lsp_bdy_tt", "lsa_t_m", "lsp_pml_m"}), made.components);
    EXPECT_TRUE(made.joints[0].made);
    EXPECT_FALSE(made.joints[1].made);
    EXPECT_TRUE(made.joints[2].made);
    // and nothing is made across a place still empty
    EXPECT_EQ(Components({"lsp_emt_m", "lsp_bdy_tt"}), gap.components);
    // and an adapter chosen is kept while it joins, even with a side still empty
    EXPECT_EQ(Components({"lsp_emt_m", "lsa_m_s", "lsp_chm_st"}), kept.components);
    EXPECT_FALSE(kept.joints[0].made);
    EXPECT_EQ(Components({"lsp_emt_m", "lsa_m_s"}), provisional.components);
    // and set aside, the joint made anew, when it no longer joins
    EXPECT_EQ(Components({"lsp_emt_s", "lsp_chm_st"}), setAside.components);
    EXPECT_EQ(Components({"lsa_m_s"}), setAside.joints[0].setAside);
    // and only a ring with no diameter to make a transition to cannot be joined
    EXPECT_EQ(std::optional<std::string>("lsp_emt_x bottom (X) does not mate with lsp_chm_st top (S)"), noDiameter.joints[0].problem);
    EXPECT_EQ(std::optional<std::string>("lsp_emt_m bottom (M) does not mate with lsp_chm_st top (S)"), noSizes.joints[0].problem);
}
