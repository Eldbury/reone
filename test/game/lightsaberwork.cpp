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
#include "reone/game/lightsaberbenchtool.h"
#include "reone/game/lightsaberpresentationeditor.h"
#include "reone/game/lightsaberworkbench.h"
#include "reone/game/lightsaberwork.h"
#include "reone/game/object/creature.h"
#include "reone/game/object/item.h"
#include "reone/game/object/placeable.h"
#include "reone/game/party.h"
#include "reone/game/saveprovenance.h"
#include "reone/resource/2da.h"
#include "reone/resource/gff.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;

using testing::_;
using testing::AnyNumber;
using testing::Return;

namespace {

constexpr int kLightsaberBaseItem = 8;
constexpr int kCrystalBaseItem = 9;
// An item type no form is for.
constexpr int kNoFormItemType = Item::kDoubleLightsaberItemType;

// Parts of two sizes, S and T, and adapters between them. The S parts have
// plain stretches a fitting may sit on: the emitter one, the chamber two with
// a gap between, the body one; the pommel none. Activators as first made
// (no fitting described), and fittings: two plates, a sleeve, three buttons.
std::shared_ptr<TwoDA> catalogue() {
    TwoDA::Builder builder;
    builder.columns({"model", "category", "top", "bottom", "landings", "fitting"});
    builder.row({"lsp_emt_s", "emitter", "", "S", "0.000:0.040:0.019", ""});
    builder.row({"lsp_emt_t", "emitter", "", "T", "", ""});
    builder.row({"lsp_chm_s", "chamber", "S", "S", "0.005:0.045:0.019 0.050:0.090:0.020", ""});
    builder.row({"lsp_chm_s2", "chamber", "S", "S", "", ""});
    builder.row({"lsp_bdy_s", "body", "S", "S", "0.000:0.100:0.019", ""});
    builder.row({"lsp_pml_s", "pommel", "S", "", "", ""});
    builder.row({"lsp_pml_s2", "pommel", "S", "", "", ""});
    builder.row({"lsp_adp_ts", "adapter", "T", "S", "", ""});
    builder.row({"lsp_act_red", "activator", "", "", "", ""});
    builder.row({"lsp_act_blue", "activator", "", "", "", ""});
    builder.row({"lsp_act_box", "activator", "", "", "", "plate 0.030 0.020"});
    builder.row({"lsp_act_lens", "activator", "", "", "", "plate 0.030 0.020"});
    builder.row({"lsp_act_sleeve", "activator", "", "", "", "sleeve 0.030 0.020 0.034 0.0018"});
    builder.row({"lsp_ac_rail", "activator", "", "", "", "collar 0.030 0.060"});
    builder.row({"lsp_act_knob1", "activator", "", "", "", "button 0.010 0.010"});
    builder.row({"lsp_act_knob2", "activator", "", "", "", "button 0.010 0.010"});
    builder.row({"lsp_act_knob3", "activator", "", "", "", "button 0.010 0.010"});
    builder.row({"lsp_grp_bar", "grip", "", "", "", "strip 0.084 0.005"});
    builder.row({"lsp_grp_tee", "grip", "", "", "", "strip 0.084 0.007"});
    builder.row({"lsp_gw_a", "grip", "", "", "", "wrap 0.088 0.010"});
    return std::shared_ptr<TwoDA>(builder.build());
}

std::shared_ptr<TwoDA> forms() {
    TwoDA::Builder builder;
    builder.columns({"label", "itemtypes", "structure"});
    builder.row({"conventional",
                 std::to_string(Item::kShortLightsaberItemType) + " " + std::to_string(Item::kLightsaberItemType),
                 "emitter chamber body pommel"});
    return std::shared_ptr<TwoDA>(builder.build());
}

std::shared_ptr<TwoDA> upcrystals() {
    TwoDA::Builder builder;
    builder.columns({"label", "template", "shortmdlvar", "longmdlvar", "doublemdlvar"});
    builder.row({"BLUE", "G_W_SBRCRSTL14", "g_w_shortsbr01", "g_w_lghtsbr01", "g_w_dblsbr001"});
    builder.row({"RED", "G_W_SBRCRSTL18", "g_w_shortsbr02", "g_w_lghtsbr02", "g_w_dblsbr002"});
    return std::shared_ptr<TwoDA>(builder.build());
}

std::shared_ptr<TwoDA> baseItems() {
    TwoDA::Builder builder;
    builder.columns({"itemclass", "itemtype", "genderspecific", "ammunitiontype", "stacking"});
    for (int row = 0; row < kLightsaberBaseItem; ++row) {
        builder.row({"", "", "", "", ""});
    }
    builder.row({"w_lghtsbr", std::to_string(Item::kLightsaberItemType), "0", "", "1"});
    builder.row({"", "54", "0", "", "10"});
    return std::shared_ptr<TwoDA>(builder.build());
}

std::shared_ptr<Gff> property(int name, int costValue) {
    return Gff::Builder()
        .type(0)
        .field(Gff::Field::newWord("PropertyName", static_cast<uint16_t>(name)))
        .field(Gff::Field::newByte("CostTable", 1))
        .field(Gff::Field::newWord("CostValue", static_cast<uint16_t>(costValue)))
        .build();
}

// A long lightsaber's colour template: its colour is its model variation, and
// it gives two properties, the second's cost value its variation.
std::shared_ptr<Gff> colourTemplate(int variation) {
    return Gff::Builder()
        .field(Gff::Field::newInt("BaseItem", kLightsaberBaseItem))
        .field(Gff::Field::newByte("ModelVariation", static_cast<uint8_t>(variation)))
        .field(Gff::Field::newCExoString("Tag", "g_w_lghtsbr0" + std::to_string(variation)))
        .field(Gff::Field::newDword("Cost", 900))
        .field(Gff::Field::newList("PropertiesList", {property(38, 2), property(11, variation)}))
        .build();
}

std::shared_ptr<Gff> crystalTemplate(const std::string &tag) {
    return Gff::Builder()
        .field(Gff::Field::newInt("BaseItem", kCrystalBaseItem))
        .field(Gff::Field::newCExoString("Tag", tag))
        .field(Gff::Field::newWord("StackSize", 1))
        .build();
}

const std::vector<std::string> kConventional {"lsp_emt_s", "lsp_chm_s", "lsp_bdy_s", "lsp_pml_s"};

// Components from the emitter down, each hung from the bottom of the one above.
std::vector<LightsaberConstruction::Part> stacked(const std::vector<std::string> &components) {
    std::vector<LightsaberConstruction::Part> parts;
    for (int i = 0; i < static_cast<int>(components.size()); ++i) {
        parts.push_back({components[i], i == 0 ? std::nullopt : std::optional<int>(i - 1), i == 0 ? "" : "bottom"});
    }
    return parts;
}

// A supply of components counted out, as acquired ones will be.
class CountedSupply : public LightsaberComponentSupply {
public:
    explicit CountedSupply(std::map<std::string, int> stock) :
        _stock(std::move(stock)) {
    }

    bool canSupply(const std::string &component, int count) const override {
        auto found = _stock.find(component);
        return found != _stock.end() && found->second >= count;
    }
    void take(const std::string &component) override { --_stock[component]; }
    void giveBack(const std::string &component) override { ++_stock[component]; }

    int stock(const std::string &component) { return _stock[component]; }

private:
    std::map<std::string, int> _stock;
};

class LightsaberWorkTest : public testing::Test {
protected:
    void SetUp() override {
        _engine.init();
        _game = std::make_unique<Game>(GameID::KotOR, "", _engine.options(), _engine.services(), _console);
        auto &twoDas = _engine.resourceModule().twoDas();
        EXPECT_CALL(twoDas, get(_)).Times(AnyNumber());
        ON_CALL(twoDas, get(std::string(kLightsaberPartsTable))).WillByDefault(Return(catalogue()));
        ON_CALL(twoDas, get(std::string(kLightsaberFormsTable))).WillByDefault(Return(forms()));
        ON_CALL(twoDas, get(std::string("upcrystals"))).WillByDefault(Return(upcrystals()));
        ON_CALL(twoDas, get(std::string("baseitems"))).WillByDefault(Return(baseItems()));
        auto &gffs = _engine.resourceModule().gffs();
        EXPECT_CALL(gffs, get(_, _)).Times(AnyNumber());
        for (int variation : {1, 2}) {
            ON_CALL(gffs, get("g_w_lghtsbr0" + std::to_string(variation), ResType::Uti)).WillByDefault(Return(colourTemplate(variation)));
        }
        for (const std::string tag : {"g_w_sbrcrstl14", "g_w_sbrcrstl18"}) {
            ON_CALL(gffs, get(tag, ResType::Uti)).WillByDefault(Return(crystalTemplate(tag)));
        }
        _inventory = _game->newPlaceable();
    }

    // Crystals made from a template into the inventory, as one stack.
    std::shared_ptr<Item> crystals(const std::string &tag, int count, bool stolen = false) {
        auto crystal = _game->newItemFromBlueprint(tag);
        crystal->setStackSize(count);
        crystal->setStolen(stolen);
        return _inventory->addItem(crystal, ItemStacking::Own);
    }

    // How many items of a tag the inventory holds, stacks counted out.
    int count(const std::string &tag) const {
        int result = 0;
        for (const auto &item : _inventory->items()) {
            if (item->tag() == tag) {
                result += item->stackSize();
            }
        }
        return result;
    }

    std::vector<std::shared_ptr<Item>> lightsabers() const {
        std::vector<std::shared_ptr<Item>> result;
        for (const auto &item : _inventory->items()) {
            if (item->lightsaberConstruction()) {
                result.push_back(item);
            }
        }
        return result;
    }

    // A lightsaber built new, of the given components, around a blue crystal.
    std::shared_ptr<Item> built(const std::vector<std::string> &components = kConventional, bool stolenCrystal = false) {
        auto blue = crystals("g_w_sbrcrstl14", 1, stolenCrystal);
        LightsaberWork work(*_game, *_inventory, _unlimited, Item::kLightsaberItemType);
        work.setComponents(components);
        work.setCrystal(blue);
        return work.commit();
    }

    static std::vector<std::string> componentsOf(const Item &lightsaber) {
        std::vector<std::string> result;
        for (const auto &part : lightsaber.lightsaberConstruction()->parts) {
            result.push_back(part.component);
        }
        return result;
    }

    TestEngine _engine;
    StubConsole _console;
    std::unique_ptr<Game> _game;
    std::shared_ptr<Placeable> _inventory;
    UnlimitedLightsaberComponents _unlimited;
};

} // namespace

TEST(LightsaberForm, the_table_of_forms_names_the_form_of_each_part_in_its_place_with_adapters_between) {
    // given
    auto parts = catalogue();
    auto table = forms();
    const int type = Item::kLightsaberItemType;

    // when
    const auto plain = checkLightsaberForm(kConventional, type, parts.get(), table.get());
    const auto adapted = checkLightsaberForm({"lsp_emt_t", "lsp_adp_ts", "lsp_chm_s", "lsp_bdy_s", "lsp_pml_s"}, type, parts.get(), table.get());
    const auto noChamber = checkLightsaberForm({"lsp_emt_s", "lsp_bdy_s", "lsp_pml_s"}, type, parts.get(), table.get());
    const auto swapped = checkLightsaberForm({"lsp_emt_s", "lsp_bdy_s", "lsp_chm_s", "lsp_pml_s"}, type, parts.get(), table.get());
    const auto twoChambers = checkLightsaberForm({"lsp_emt_s", "lsp_chm_s", "lsp_chm_s2", "lsp_bdy_s", "lsp_pml_s"}, type, parts.get(), table.get());
    const auto adapterAtTheEnd = checkLightsaberForm({"lsp_emt_s", "lsp_chm_s", "lsp_bdy_s", "lsp_pml_s", "lsp_adp_ts"}, type, parts.get(), table.get());
    const auto noForm = checkLightsaberForm(kConventional, kNoFormItemType, parts.get(), table.get());
    const auto noTable = checkLightsaberForm(kConventional, type, parts.get(), nullptr);

    // then
    EXPECT_EQ(std::optional<std::string>("conventional"), plain.form);
    EXPECT_EQ(std::optional<std::string>("conventional"), adapted.form);
    EXPECT_EQ("its parts (emitter, body, pommel) make no form: conventional (emitter, chamber, body, pommel)", noChamber.refusal);
    EXPECT_EQ("its parts (emitter, body, chamber, pommel) make no form: conventional (emitter, chamber, body, pommel)", swapped.refusal);
    EXPECT_FALSE(twoChambers.form);
    EXPECT_EQ("adapter lsp_adp_ts joins no two parts", adapterAtTheEnd.refusal);
    EXPECT_EQ("lightsaberforms.2da has no form for item type " + std::to_string(kNoFormItemType), noForm.refusal);
    EXPECT_EQ("there is no table of lightsaber forms, lightsaberforms.2da", noTable.refusal);
}

TEST(LightsaberForm, an_activator_is_no_place_of_the_form_and_one_first_made_needs_a_chamber_above_it) {
    // given
    auto parts = catalogue();
    auto table = forms();
    const int type = Item::kLightsaberItemType;
    const std::vector<std::string> beforeChamber {"lsp_emt_s", "lsp_act_red", "lsp_chm_s", "lsp_bdy_s", "lsp_pml_s"};
    const std::vector<std::string> two {"lsp_emt_s", "lsp_chm_s", "lsp_act_red", "lsp_act_blue", "lsp_bdy_s", "lsp_pml_s"};

    // when
    const auto onChamber = checkLightsaberForm({"lsp_emt_s", "lsp_chm_s", "lsp_act_red", "lsp_bdy_s", "lsp_pml_s"}, type, parts.get(), table.get());
    const auto formBeforeChamber = checkLightsaberForm(beforeChamber, type, parts.get(), table.get());
    const auto hungBeforeChamber = checkLightsaberParts(lightsaberStack(beforeChamber, parts.get()), parts.get());
    const auto twoFirstMade = checkLightsaberFittings(lightsaberStack(two, parts.get()), parts.get());

    // then: the form is the parts', whatever fittings there are; one with no place hangs from a chamber's side, one there
    EXPECT_EQ(std::optional<std::string>("conventional"), onChamber.form);
    EXPECT_EQ(std::optional<std::string>("conventional"), formBeforeChamber.form);
    EXPECT_EQ(std::optional<std::string>("activator lsp_act_red hangs from the bottom connector of lsp_emt_s, not its side"), hungBeforeChamber.refusal);
    EXPECT_EQ(std::optional<std::string>("a lightsaber carries one activator plate, not more"), twoFirstMade);
}

TEST(LightsaberFittings, a_fitting_snaps_to_the_nearest_flat_and_as_near_as_a_landing_that_holds_it_lets_it) {
    // given
    auto parts = catalogue();
    const auto landings = lightsaberLandings("lsp_chm_s", parts.get());
    const auto plate = lightsaberFittingType("lsp_act_box", parts.get());
    auto tooLong = *plate;
    tooLong.length = 0.05f;

    // when
    const auto nearTheEnd = snapLightsaberFitting(*plate, landings, 0.010f, 230.0f);
    const auto inTheGap = snapLightsaberFitting(*plate, landings, 0.047f, 10.0f);
    const auto onTheSecond = snapLightsaberFitting(*plate, landings, 0.075f, 100.0f);
    const auto nowhere = snapLightsaberFitting(tooLong, landings, 0.040f, 0.0f);

    // then
    ASSERT_EQ(2u, landings.size());
    EXPECT_FLOAT_EQ(0.020f, landings[1].radius);
    ASSERT_TRUE(plate);
    EXPECT_EQ("plate", plate->kind);
    ASSERT_TRUE(nearTheEnd);
    EXPECT_FLOAT_EQ(0.020f, nearTheEnd->along);
    EXPECT_EQ(7, nearTheEnd->flat);
    EXPECT_FLOAT_EQ(225.0f, nearTheEnd->turn);
    EXPECT_FLOAT_EQ(225.0f, lightsaberFlatTurn(nearTheEnd->flat));
    ASSERT_TRUE(inTheGap);
    EXPECT_FLOAT_EQ(0.030f, inTheGap->along);
    EXPECT_EQ(0, inTheGap->flat);
    ASSERT_TRUE(onTheSecond);
    EXPECT_FLOAT_EQ(0.075f, onTheSecond->along);
    EXPECT_FLOAT_EQ(0.050f, onTheSecond->landing.z0);
    EXPECT_EQ(3, onTheSecond->flat);
    EXPECT_FALSE(nowhere);
    EXPECT_EQ(11, lightsaberNearestFlat(359.0f));
    EXPECT_EQ(11, lightsaberNearestFlat(-5.0f));
    EXPECT_EQ(0, lightsaberNearestFlat(20.0f));
    EXPECT_FLOAT_EQ(345.0f, lightsaberFlatTurn(-1));
}

TEST(LightsaberFittings, a_hilt_carries_one_activator_plate_and_two_buttons_at_most) {
    // given
    auto parts = catalogue();
    auto stacked = [&parts](std::vector<std::string> components, std::vector<LightsaberFittingPlace> places) {
        return lightsaberStack(components, parts.get(), places);
    };

    // when
    const auto allowed = stacked({"lsp_emt_s", "lsp_chm_s", "lsp_act_box", "lsp_act_knob1", "lsp_bdy_s", "lsp_act_knob2", "lsp_pml_s"},
                                 {{1, 0.025f, 225.0f}, {1, 0.070f, 225.0f}, {4, 0.050f, 45.0f}});
    const auto twoPlates = stacked({"lsp_emt_s", "lsp_chm_s", "lsp_act_box", "lsp_act_lens", "lsp_bdy_s", "lsp_pml_s"},
                                   {{1, 0.025f, 225.0f}, {1, 0.070f, 225.0f}});
    const auto sleeveAndPlate = stacked({"lsp_emt_s", "lsp_chm_s", "lsp_act_sleeve", "lsp_bdy_s", "lsp_act_box", "lsp_pml_s"},
                                        {{1, 0.025f, 225.0f}, {3, 0.050f, 225.0f}});
    const auto threeButtons = stacked({"lsp_emt_s", "lsp_chm_s", "lsp_bdy_s", "lsp_act_knob1", "lsp_act_knob2", "lsp_act_knob3", "lsp_pml_s"},
                                      {{2, 0.020f, 225.0f}, {2, 0.050f, 225.0f}, {2, 0.080f, 225.0f}});

    // then
    EXPECT_FALSE(checkLightsaberParts(allowed, parts.get()).refusal);
    EXPECT_EQ(std::nullopt, checkLightsaberFittings(allowed, parts.get()));
    EXPECT_EQ(std::optional<std::string>("a lightsaber carries one activator plate, not more"), checkLightsaberFittings(twoPlates, parts.get()));
    EXPECT_EQ(std::optional<std::string>("a lightsaber carries one activator plate, not more"), checkLightsaberFittings(sleeveAndPlate, parts.get()));
    EXPECT_EQ(std::optional<std::string>("a lightsaber carries two buttons at most"), checkLightsaberFittings(threeButtons, parts.get()));
}

TEST(LightsaberFittings, a_grip_is_one_wrap_or_three_to_twelve_strips_of_one_kind_and_is_no_place_of_the_form) {
    // given
    auto parts = catalogue();
    auto table = forms();
    auto hilt = [&parts](int strips, const std::string &kind, const std::string &last = "") {
        std::vector<std::string> components {"lsp_emt_s", "lsp_chm_s", "lsp_bdy_s"};
        std::vector<LightsaberFittingPlace> places;
        for (int strip = 0; strip < strips; ++strip) {
            components.push_back(strip + 1 == strips && !last.empty() ? last : kind);
            places.push_back(LightsaberFittingPlace {2, 0.050f, 15.0f + 360.0f / static_cast<float>(strips) * static_cast<float>(strip)});
        }
        components.push_back("lsp_pml_s");
        return std::make_pair(components, lightsaberStack(components, parts.get(), places));
    };

    // when
    const auto six = hilt(6, "lsp_grp_bar");
    const auto two = hilt(2, "lsp_grp_bar");
    const auto mixed = hilt(4, "lsp_grp_bar", "lsp_grp_tee");
    const auto wrap = hilt(1, "lsp_gw_a");
    auto wrapAndPlate = hilt(1, "lsp_gw_a");
    LightsaberConstruction::Part plate {"lsp_act_box", 2, "surface"};
    plate.along = 0.050f;
    plate.turn = 225.0f;
    wrapAndPlate.second.push_back(plate);

    // then
    EXPECT_EQ(std::optional<std::string>("conventional"), checkLightsaberForm(six.first, Item::kLightsaberItemType, parts.get(), table.get()).form);
    EXPECT_FALSE(checkLightsaberParts(six.second, parts.get()).refusal);
    EXPECT_EQ("surface", six.second[3].socket);
    EXPECT_EQ(std::optional<int>(2), six.second[9].parent); // the pommel under the body, not under a strip
    EXPECT_EQ(std::nullopt, checkLightsaberFittings(six.second, parts.get()));
    EXPECT_EQ(std::nullopt, checkLightsaberFittings(two.second, parts.get())); // what is left of a grip round an activator
    EXPECT_EQ(std::optional<std::string>("a grip has 12 strips at most, not 13"), checkLightsaberFittings(hilt(13, "lsp_grp_bar").second, parts.get()));
    EXPECT_EQ(std::optional<std::string>("a grip's strips are all of one kind, at one place"), checkLightsaberFittings(mixed.second, parts.get()));
    EXPECT_EQ(std::nullopt, checkLightsaberFittings(wrap.second, parts.get()));
    EXPECT_EQ(std::optional<std::string>("activators lsp_gw_a and lsp_act_box are in each other's way on lsp_bdy_s"), checkLightsaberFittings(wrapAndPlate.second, parts.get()));
    EXPECT_EQ("lsp_gw_a_0182", lightsaberWrapModel("lsp_gw_a", 0.0182f));
}

TEST(LightsaberFittings, fittings_in_each_others_way_are_refused_and_a_sleeve_takes_its_stretch_all_the_way_round) {
    // given
    auto parts = catalogue();
    using Part = LightsaberConstruction::Part;
    auto hilt = [](std::vector<Part> fittings) {
        std::vector<Part> result {Part {"lsp_emt_s", std::nullopt, ""}, Part {"lsp_chm_s", 0, "bottom"}};
        result.insert(result.end(), fittings.begin(), fittings.end());
        return result;
    };
    auto fitting = [](const std::string &component, float along, float turn) {
        Part part {component, 1, "surface"};
        part.along = along;
        part.turn = turn;
        return part;
    };

    // when
    const auto sameFlat = checkLightsaberFittings(hilt({fitting("lsp_act_knob1", 0.070f, 225.0f), fitting("lsp_act_knob2", 0.072f, 225.0f)}), parts.get());
    const auto oppositeFlats = checkLightsaberFittings(hilt({fitting("lsp_act_knob1", 0.070f, 225.0f), fitting("lsp_act_knob2", 0.070f, 45.0f)}), parts.get());
    const auto onTheSleeve = checkLightsaberFittings(hilt({fitting("lsp_act_sleeve", 0.025f, 225.0f), fitting("lsp_act_knob1", 0.030f, 45.0f)}), parts.get());
    const auto besideTheSleeve = checkLightsaberFittings(hilt({fitting("lsp_act_sleeve", 0.025f, 225.0f), fitting("lsp_act_knob1", 0.070f, 225.0f)}), parts.get());

    // then
    EXPECT_EQ(std::optional<std::string>("activators lsp_act_knob1 and lsp_act_knob2 are in each other's way on lsp_chm_s"), sameFlat);
    EXPECT_EQ(std::nullopt, oppositeFlats);
    EXPECT_EQ(std::optional<std::string>("activators lsp_act_sleeve and lsp_act_knob1 are in each other's way on lsp_chm_s"), onTheSleeve);
    EXPECT_EQ(std::nullopt, besideTheSleeve);
}

TEST(LightsaberFittings, a_fitting_off_every_plain_stretch_is_refused) {
    // given
    auto parts = catalogue();
    using Part = LightsaberConstruction::Part;
    Part overTheGap {"lsp_act_box", 1, "surface"};
    overTheGap.along = 0.0475f;
    Part onThePommel {"lsp_act_knob1", 1, "surface"};
    onThePommel.along = 0.003f;

    // when
    const auto gap = checkLightsaberFittings({Part {"lsp_emt_s", std::nullopt, ""}, Part {"lsp_chm_s", 0, "bottom"}, overTheGap}, parts.get());
    const auto pommel = checkLightsaberFittings({Part {"lsp_emt_s", std::nullopt, ""}, Part {"lsp_pml_s", 0, "bottom"}, onThePommel}, parts.get());

    // then
    EXPECT_EQ(std::optional<std::string>("activator lsp_act_box at 47.5 mm along lsp_chm_s is on no plain stretch long enough for it"), gap);
    EXPECT_EQ(std::optional<std::string>("activator lsp_act_knob1 at 3.0 mm along lsp_pml_s is on no plain stretch long enough for it"), pommel);
}

TEST(LightsaberFittings, an_activator_with_a_place_hangs_from_the_surface_of_its_part_and_the_chain_goes_on_below_that_part) {
    // given
    auto parts = catalogue();
    const std::vector<std::string> components {"lsp_emt_s", "lsp_chm_s", "lsp_act_box", "lsp_bdy_s", "lsp_pml_s"};

    // when
    const auto placed = lightsaberStack(components, parts.get(), {{1, 0.025f, 225.0f}});
    const auto onALaterPart = lightsaberStack(components, parts.get(), {{3, 0.025f, 225.0f}});

    // then
    ASSERT_EQ(5u, placed.size());
    EXPECT_EQ(std::optional<int>(1), placed[2].parent);
    EXPECT_EQ("surface", placed[2].socket);
    EXPECT_FLOAT_EQ(0.025f, placed[2].along);
    EXPECT_FLOAT_EQ(225.0f, placed[2].turn);
    EXPECT_EQ(std::optional<int>(1), placed[3].parent);
    EXPECT_EQ("bottom", placed[3].socket);
    EXPECT_FALSE(checkLightsaberParts(placed, parts.get()).refusal);
    // a place on a part after it is no place: as first made, on the chamber's side
    EXPECT_EQ("side", onALaterPart[2].socket);
}

TEST(LightsaberFittings, a_fitting_sits_on_a_flat_or_over_a_corner_and_a_collar_on_a_flat_only) {
    // given: a plate and a collar, each brought to 182 degrees (near the top as a hilt lies: a corner)
    auto parts = catalogue();
    const auto landings = lightsaberLandings("lsp_chm_s", parts.get());
    const auto plate = *lightsaberFittingType("lsp_act_box", parts.get());
    const auto collar = *lightsaberFittingType("lsp_ac_rail", parts.get());

    // when
    const auto overTheCorner = snapLightsaberFitting(plate, landings, 0.020f, 182.0f);
    const auto onAFlat = snapLightsaberFitting(plate, landings, 0.020f, 191.0f);
    const auto collarOnAFlat = snapLightsaberFitting(collar, landings, 0.075f, 182.0f);

    // then: the plate straight up over the corner, or on the next flat; the collar on a flat
    ASSERT_TRUE(overTheCorner);
    EXPECT_FLOAT_EQ(180.0f, overTheCorner->turn);
    EXPECT_FLOAT_EQ(kLightsaberTopTurn, overTheCorner->turn);
    ASSERT_TRUE(onAFlat);
    EXPECT_FLOAT_EQ(195.0f, onAFlat->turn);
    EXPECT_EQ(6, onAFlat->flat);
    ASSERT_TRUE(collarOnAFlat);
    EXPECT_FLOAT_EQ(195.0f, collarOnAFlat->turn);
    EXPECT_FLOAT_EQ(0.0f, lightsaberSeatTurn(24));
    EXPECT_FLOAT_EQ(345.0f, lightsaberSeatTurn(-1));
}

TEST(LightsaberFittings, a_collar_goes_round_its_part_on_the_parts_axis_and_is_the_hilts_one_plate) {
    // given
    auto parts = catalogue();
    const auto collar = *lightsaberFittingType("lsp_ac_rail", parts.get());
    const auto knob = *lightsaberFittingType("lsp_act_knob1", parts.get());
    const LightsaberLanding landing {0.005f, 0.045f, 0.019f};

    // when
    const auto placed = lightsaberFittingPlacement(collar, landing, 0.025f, 225.0f);

    // then: on the axis, at the spot; its +x over the flat, its z along the part; no band made
    EXPECT_TRUE(collar.collar());
    EXPECT_TRUE(collar.plate());
    EXPECT_TRUE(collar.sized());
    const glm::vec3 at(placed.mount[3]);
    EXPECT_NEAR(0.0f, at.x, 1e-6f);
    EXPECT_NEAR(0.0f, at.y, 1e-6f);
    EXPECT_NEAR(0.025f, at.z, 1e-6f);
    const glm::vec3 block(placed.mount * glm::vec4(1.0f, 0.0f, 0.0f, 0.0f));
    EXPECT_NEAR(std::cos(glm::radians(225.0f)), block.x, 1e-5f);
    EXPECT_NEAR(std::sin(glm::radians(225.0f)), block.y, 1e-5f);
    const glm::vec3 axis(placed.mount * glm::vec4(0.0f, 0.0f, 1.0f, 0.0f));
    EXPECT_NEAR(1.0f, axis.z, 1e-5f);
    EXPECT_FALSE(placed.bandModel);
    EXPECT_EQ("lsp_ac_rail_0190", lightsaberWrapModel("lsp_ac_rail", landing.radius));
    // and nothing shares its stretch, whichever flat it is on
    EXPECT_TRUE(lightsaberFittingsClash(collar, 0.025f, 225.0f, knob, 0.030f, 45.0f, 0.019f));
    EXPECT_FALSE(lightsaberFittingsClash(collar, 0.025f, 225.0f, knob, 0.080f, 225.0f, 0.019f));
}

TEST(LightsaberFittings, a_plate_sits_on_its_flat_and_a_sleeve_on_a_band_made_round_the_part) {
    // given
    auto parts = catalogue();
    const auto plate = *lightsaberFittingType("lsp_act_box", parts.get());
    const auto sleeve = *lightsaberFittingType("lsp_act_sleeve", parts.get());
    const LightsaberLanding landing {0.005f, 0.045f, 0.019f};
    const float flat = std::cos(glm::radians(15.0f));
    const float angle = glm::radians(225.0f);

    // when
    const auto onPart = lightsaberFittingPlacement(plate, landing, 0.025f, 225.0f);
    const auto onBand = lightsaberFittingPlacement(sleeve, landing, 0.025f, 225.0f);

    // then: the mount on the flat, its +Z out of it; the band round the part, the plate on the band's flat
    const glm::vec3 out(std::cos(angle), std::sin(angle), 0.0f);
    const glm::vec3 at(onPart.mount[3]);
    EXPECT_NEAR(0.019f * flat * out.x, at.x, 1e-6f);
    EXPECT_NEAR(0.019f * flat * out.y, at.y, 1e-6f);
    EXPECT_NEAR(0.025f, at.z, 1e-6f);
    const glm::vec3 facing(onPart.mount * glm::vec4(0.0f, 0.0f, 1.0f, 0.0f));
    EXPECT_NEAR(out.x, facing.x, 1e-5f);
    EXPECT_NEAR(out.y, facing.y, 1e-5f);
    EXPECT_NEAR(0.0f, facing.z, 1e-5f);
    EXPECT_FALSE(onPart.bandModel);
    ASSERT_TRUE(onBand.bandModel);
    EXPECT_EQ("ring12_0420_0420_0340_lsp_sleeve", *onBand.bandModel);
    EXPECT_NEAR(0.025f - 0.017f, onBand.band[3].z, 1e-6f);
    EXPECT_NEAR(0.0210f * flat, glm::length(glm::vec2(onBand.mount[3])), 1e-6f);
}

TEST_F(LightsaberWorkTest, a_lightsaber_built_with_fittings_records_where_each_is_and_work_on_it_finds_them_there) {
    // given
    auto blue = crystals("g_w_sbrcrstl14", 1);
    LightsaberWork work(*_game, *_inventory, _unlimited, Item::kLightsaberItemType);
    work.setComponents({"lsp_emt_s", "lsp_chm_s", "lsp_act_box", "lsp_bdy_s", "lsp_act_knob1", "lsp_pml_s"});
    work.setPlaces({{1, 0.025f, 225.0f}, {3, 0.050f, 45.0f}});
    work.setCrystal(blue);

    // when
    ASSERT_FALSE(work.refusal()) << *work.refusal();
    auto lightsaber = work.commit();
    ASSERT_TRUE(lightsaber);
    LightsaberWork again(*_game, *_inventory, _unlimited, lightsaber);

    // then
    const auto &parts = lightsaber->lightsaberConstruction()->parts;
    ASSERT_EQ(6u, parts.size());
    EXPECT_EQ("surface", parts[2].socket);
    EXPECT_EQ(std::optional<int>(1), parts[2].parent);
    EXPECT_FLOAT_EQ(0.025f, parts[2].along);
    EXPECT_EQ("surface", parts[4].socket);
    EXPECT_EQ(std::optional<int>(3), parts[4].parent);
    EXPECT_FLOAT_EQ(45.0f, parts[4].turn);
    EXPECT_EQ(std::optional<int>(1), parts[3].parent);
    EXPECT_EQ(std::optional<int>(3), parts[5].parent);
    EXPECT_EQ(work.places(), again.places());
    EXPECT_FALSE(again.changesComponents());
}

TEST(LightsaberForm, an_activator_hangs_from_the_side_of_its_chamber_and_the_chain_goes_on_below_the_chamber) {
    // given
    auto parts = catalogue();
    const std::vector<std::string> components {"lsp_emt_s", "lsp_chm_s", "lsp_act_red", "lsp_bdy_s", "lsp_pml_s"};

    // when
    const auto stacked = lightsaberStack(components, parts.get());
    const auto plain = lightsaberStack(components);
    const auto check = checkLightsaberParts(stacked, parts.get());

    // then: the activator on the chamber's side; the body under the chamber, not under the activator
    ASSERT_EQ(5u, stacked.size());
    EXPECT_EQ(std::optional<int>(1), stacked[2].parent);
    EXPECT_EQ("side", stacked[2].socket);
    EXPECT_EQ(std::optional<int>(1), stacked[3].parent);
    EXPECT_EQ("bottom", stacked[3].socket);
    EXPECT_EQ(std::optional<int>(3), stacked[4].parent);
    EXPECT_FALSE(check.refusal);
    EXPECT_TRUE(check.unmated.empty());
    // without the table every part hangs from the one above, as before
    EXPECT_EQ(std::optional<int>(2), plain[3].parent);
    EXPECT_EQ("bottom", plain[2].socket);
}

TEST(LightsaberForm, only_an_activator_hangs_from_a_side_and_only_from_a_chamber) {
    // given
    auto parts = catalogue();
    using Part = LightsaberConstruction::Part;

    // when
    const auto onBody = checkLightsaberParts({Part {"lsp_emt_s", std::nullopt, ""}, Part {"lsp_chm_s", 0, "bottom"}, Part {"lsp_bdy_s", 1, "bottom"}, Part {"lsp_act_red", 2, "side"}}, parts.get());
    const auto partOnSide = checkLightsaberParts({Part {"lsp_emt_s", std::nullopt, ""}, Part {"lsp_chm_s", 0, "bottom"}, Part {"lsp_bdy_s", 1, "side"}}, parts.get());
    const auto activatorBelow = checkLightsaberParts({Part {"lsp_emt_s", std::nullopt, ""}, Part {"lsp_chm_s", 0, "bottom"}, Part {"lsp_act_red", 1, "bottom"}}, parts.get());
    const auto twoOnOne = checkLightsaberParts({Part {"lsp_emt_s", std::nullopt, ""}, Part {"lsp_chm_s", 0, "bottom"}, Part {"lsp_act_red", 1, "side"}, Part {"lsp_act_blue", 1, "side"}}, parts.get());

    // then
    EXPECT_EQ(std::optional<std::string>("activator lsp_act_red hangs from lsp_bdy_s, which is no chamber"), onBody.refusal);
    EXPECT_EQ(std::optional<std::string>("part lsp_bdy_s hangs from the side of lsp_chm_s, where only an activator goes"), partOnSide.refusal);
    EXPECT_EQ(std::optional<std::string>("activator lsp_act_red hangs from the bottom connector of lsp_chm_s, not its side"), activatorBelow.refusal);
    EXPECT_EQ(std::optional<std::string>("two activators hang from the side of lsp_chm_s"), twoOnOne.refusal);
}

TEST_F(LightsaberWorkTest, a_lightsaber_built_with_an_activator_records_it_on_the_side_of_its_chamber) {
    // given
    auto lightsaber = built({"lsp_emt_s", "lsp_chm_s", "lsp_act_red", "lsp_bdy_s", "lsp_pml_s"});
    ASSERT_TRUE(lightsaber);

    // when
    const auto &parts = lightsaber->lightsaberConstruction()->parts;

    // then
    ASSERT_EQ(5u, parts.size());
    EXPECT_EQ("lsp_act_red", parts[2].component);
    EXPECT_EQ("side", parts[2].socket);
    EXPECT_EQ(std::optional<int>(1), parts[3].parent);
}

TEST_F(LightsaberWorkTest, a_new_lightsaber_is_built_around_a_crystal_taken_from_the_inventory_and_holds_that_crystal) {
    // given: two blue crystals in one stack
    auto blue = crystals("g_w_sbrcrstl14", 2);
    LightsaberWork work(*_game, *_inventory, _unlimited, Item::kLightsaberItemType);
    work.setComponents({"LSP_EMT_S", "lsp_chm_s", "lsp_bdy_s", "lsp_pml_s"});
    work.setCrystal(blue);

    // when
    ASSERT_FALSE(work.refusal()) << *work.refusal();
    auto lightsaber = work.commit();

    // then: one crystal left in the inventory, the other in the lightsaber
    ASSERT_TRUE(lightsaber);
    EXPECT_EQ(1, count("g_w_sbrcrstl14"));
    EXPECT_EQ(std::vector<std::shared_ptr<Item>> {lightsaber}, lightsabers());
    EXPECT_EQ(kConventional, componentsOf(*lightsaber));
    const auto &construction = *lightsaber->lightsaberConstruction();
    EXPECT_EQ("g_w_sbrcrstl14", construction.crystal);
    EXPECT_EQ(32u, construction.identity.size());
    ASSERT_TRUE(construction.crystalItem);
    EXPECT_EQ("g_w_sbrcrstl14", construction.crystalItem->getString("Tag"));
    EXPECT_EQ(1, construction.crystalItem->getInt("StackSize"));
    EXPECT_EQ("g_w_lghtsbr01", lightsaber->tag());
    for (const auto &entry : lightsaber->properties()) {
        EXPECT_EQ("g_w_lghtsbr01", entry.colourTemplate);
    }
    EXPECT_TRUE(lightsaber->isIdentified());
}

TEST_F(LightsaberWorkTest, a_lightsaber_the_tables_or_the_inventory_do_not_allow_is_refused_and_nothing_changes) {
    // given
    auto blue = crystals("g_w_sbrcrstl14", 2);
    auto elsewhere = _game->newItemFromBlueprint("g_w_sbrcrstl18");
    struct Case {
        std::vector<std::string> components;
        std::shared_ptr<Item> crystal;
        int itemType;
        std::string refusal;
    };
    const std::vector<Case> cases {
        {{"lsp_emt_s", "lsp_bdy_s", "lsp_pml_s"}, blue, Item::kLightsaberItemType,
         "its parts (emitter, body, pommel) make no form: conventional (emitter, chamber, body, pommel)"},
        {{"lsp_emt_s", "lsp_chm_s", "lsp_chm_s2", "lsp_bdy_s", "lsp_pml_s"}, blue, Item::kLightsaberItemType,
         "its parts (emitter, chamber, chamber, body, pommel) make no form: conventional (emitter, chamber, body, pommel)"},
        {{"lsp_emt_s", "lsp_chm_zz", "lsp_bdy_s", "lsp_pml_s"}, blue, Item::kLightsaberItemType,
         "part lsp_chm_zz is not in lightsaberparts.2da"},
        {{"lsp_emt_t", "lsp_chm_s", "lsp_bdy_s", "lsp_pml_s"}, blue, Item::kLightsaberItemType,
         "lsp_emt_t bottom (T) does not mate with lsp_chm_s top (S)"},
        {kConventional, nullptr, Item::kLightsaberItemType, "it has no crystal"},
        {kConventional, elsewhere, Item::kLightsaberItemType, "crystal g_w_sbrcrstl18 is not in the inventory"},
        {kConventional, blue, kNoFormItemType, "lightsaberforms.2da has no form for item type " + std::to_string(kNoFormItemType)},
    };
    for (size_t i = 0; i < cases.size(); ++i) {
        LightsaberWork work(*_game, *_inventory, _unlimited, cases[i].itemType);
        work.setComponents(cases[i].components);
        work.setCrystal(cases[i].crystal);

        // when
        const auto refusal = work.refusal();
        auto lightsaber = work.commit();

        // then
        EXPECT_EQ(std::optional<std::string>(cases[i].refusal), refusal) << "case " << i;
        EXPECT_FALSE(lightsaber) << "case " << i;
        EXPECT_EQ(2, count("g_w_sbrcrstl14")) << "case " << i;
        EXPECT_TRUE(lightsabers().empty()) << "case " << i;
    }
}

TEST_F(LightsaberWorkTest, an_adapter_joining_parts_of_two_sizes_is_a_part_of_the_lightsaber) {
    // when
    auto lightsaber = built({"lsp_emt_t", "lsp_adp_ts", "lsp_chm_s", "lsp_bdy_s", "lsp_pml_s"});

    // then
    ASSERT_TRUE(lightsaber);
    EXPECT_EQ((std::vector<std::string> {"lsp_emt_t", "lsp_adp_ts", "lsp_chm_s", "lsp_bdy_s", "lsp_pml_s"}), componentsOf(*lightsaber));
}

TEST_F(LightsaberWorkTest, a_new_crystal_goes_in_and_the_old_one_comes_back_out_as_the_very_item_it_went_in_as) {
    // given: a lightsaber around a stolen blue crystal, with an upgrade in
    // slot 3, and a red crystal in the inventory
    auto lightsaber = built(kConventional, true);
    ASSERT_TRUE(lightsaber);
    auto lens = _game->newItem();
    lens->deserialize(*Gff::Builder().field(Gff::Field::newList("PropertiesList", {property(45, 1)})).build(), SerializedIdentityContext::templateResource("lens"));
    lightsaber->addUpgrade(*lens, 3);
    lightsaber->setUpgradeSlot(3, 7);
    const auto identity = lightsaber->lightsaberConstruction()->identity;
    const auto propertyCount = lightsaber->properties().size();
    auto red = crystals("g_w_sbrcrstl18", 1);
    LightsaberWork work(*_game, *_inventory, _unlimited, lightsaber);
    work.setCrystal(red);

    // when
    ASSERT_FALSE(work.refusal()) << *work.refusal();
    auto worked = work.commit();

    // then: the red crystal is in the lightsaber, the stolen blue one back out
    ASSERT_EQ(lightsaber, worked);
    EXPECT_EQ(0, count("g_w_sbrcrstl18"));
    ASSERT_EQ(1, count("g_w_sbrcrstl14"));
    for (const auto &item : _inventory->items()) {
        if (item->tag() == "g_w_sbrcrstl14") {
            EXPECT_TRUE(item->stolen());
        }
    }
    const auto &construction = *lightsaber->lightsaberConstruction();
    EXPECT_EQ("g_w_sbrcrstl18", construction.crystal);
    EXPECT_EQ("g_w_sbrcrstl18", construction.crystalItem->getString("Tag"));
    EXPECT_EQ(identity, construction.identity);
    EXPECT_EQ(kConventional, componentsOf(*lightsaber));
    EXPECT_EQ("g_w_lghtsbr02", lightsaber->tag());
    ASSERT_EQ(propertyCount, lightsaber->properties().size());
    EXPECT_EQ("g_w_lghtsbr02", lightsaber->properties().front().colourTemplate);
    EXPECT_TRUE(lightsaber->properties().back().addedBySlot(3));
    EXPECT_EQ(std::optional<int>(7), lightsaber->upgradeSlots()[3]);
    EXPECT_EQ(std::vector<std::shared_ptr<Item>> {lightsaber}, lightsabers());
}

TEST_F(LightsaberWorkTest, new_components_are_taken_from_the_supply_and_the_ones_they_replace_given_back) {
    // given
    CountedSupply supply({{"lsp_emt_s", 1}, {"lsp_chm_s", 1}, {"lsp_chm_s2", 1}, {"lsp_bdy_s", 1}, {"lsp_pml_s", 1}, {"lsp_pml_s2", 1}});
    auto blue = crystals("g_w_sbrcrstl14", 1);
    LightsaberWork build(*_game, *_inventory, supply, Item::kLightsaberItemType);
    build.setComponents(kConventional);
    build.setCrystal(blue);
    auto lightsaber = build.commit();
    ASSERT_TRUE(lightsaber);
    const auto identity = lightsaber->lightsaberConstruction()->identity;
    LightsaberWork rebuild(*_game, *_inventory, supply, lightsaber);
    rebuild.setComponents({"lsp_emt_s", "lsp_chm_s2", "lsp_bdy_s", "lsp_pml_s2"});

    // when
    auto worked = rebuild.commit();

    // then
    ASSERT_EQ(lightsaber, worked);
    EXPECT_EQ((std::vector<std::string> {"lsp_emt_s", "lsp_chm_s2", "lsp_bdy_s", "lsp_pml_s2"}), componentsOf(*lightsaber));
    EXPECT_EQ(identity, lightsaber->lightsaberConstruction()->identity);
    EXPECT_EQ("g_w_sbrcrstl14", lightsaber->lightsaberConstruction()->crystal);
    EXPECT_EQ(0, supply.stock("lsp_emt_s"));
    EXPECT_EQ(1, supply.stock("lsp_chm_s"));
    EXPECT_EQ(0, supply.stock("lsp_chm_s2"));
    EXPECT_EQ(0, supply.stock("lsp_bdy_s"));
    EXPECT_EQ(1, supply.stock("lsp_pml_s"));
    EXPECT_EQ(0, supply.stock("lsp_pml_s2"));
}

TEST_F(LightsaberWorkTest, a_component_the_supply_cannot_give_refuses_the_work) {
    // given: no second pommel to be had
    CountedSupply supply({{"lsp_emt_s", 1}, {"lsp_chm_s", 1}, {"lsp_bdy_s", 1}, {"lsp_pml_s", 1}});
    auto blue = crystals("g_w_sbrcrstl14", 1);
    LightsaberWork build(*_game, *_inventory, supply, Item::kLightsaberItemType);
    build.setComponents(kConventional);
    build.setCrystal(blue);
    auto lightsaber = build.commit();
    ASSERT_TRUE(lightsaber);
    LightsaberWork rebuild(*_game, *_inventory, supply, lightsaber);
    rebuild.setComponents({"lsp_emt_s", "lsp_chm_s", "lsp_bdy_s", "lsp_pml_s2"});

    // when
    const auto refusal = rebuild.refusal();
    auto worked = rebuild.commit();

    // then
    EXPECT_EQ(std::optional<std::string>("component lsp_pml_s2 cannot be had"), refusal);
    EXPECT_FALSE(worked);
    EXPECT_EQ(kConventional, componentsOf(*lightsaber));
    EXPECT_EQ(0, supply.stock("lsp_pml_s"));
}

TEST_F(LightsaberWorkTest, work_dropped_or_only_previewed_changes_nothing) {
    // given
    auto lightsaber = built();
    ASSERT_TRUE(lightsaber);
    const auto before = *lightsaber->lightsaberConstruction();
    const auto properties = lightsaber->properties().size();
    const auto tag = lightsaber->tag();
    auto red = crystals("g_w_sbrcrstl18", 1);

    // when
    std::shared_ptr<Item> preview;
    {
        LightsaberWork work(*_game, *_inventory, _unlimited, lightsaber);
        work.setComponents({"lsp_emt_s", "lsp_chm_s2", "lsp_bdy_s", "lsp_pml_s2"});
        work.setCrystal(red);
        preview = work.preview();
    }

    // then: the preview shows the work; the lightsaber and the inventory are as they were
    ASSERT_TRUE(preview);
    EXPECT_EQ((std::vector<std::string> {"lsp_emt_s", "lsp_chm_s2", "lsp_bdy_s", "lsp_pml_s2"}), componentsOf(*preview));
    EXPECT_EQ("g_w_sbrcrstl18", preview->lightsaberConstruction()->crystal);
    EXPECT_EQ(before, *lightsaber->lightsaberConstruction());
    EXPECT_EQ(before.crystalItem, lightsaber->lightsaberConstruction()->crystalItem);
    EXPECT_EQ(properties, lightsaber->properties().size());
    EXPECT_EQ(tag, lightsaber->tag());
    EXPECT_EQ(1, count("g_w_sbrcrstl18"));
    EXPECT_EQ(0, count("g_w_sbrcrstl14"));
    EXPECT_EQ(std::vector<std::shared_ptr<Item>> {lightsaber}, lightsabers());
}

TEST_F(LightsaberWorkTest, a_lightsaber_whose_properties_carry_no_marks_keeps_its_crystal) {
    // given: a lightsaber built from a colour template whose properties were never marked
    auto lightsaber = _game->newItemFromBlueprint("g_w_lghtsbr01");
    lightsaber->constructLightsaber({{"lsp_emt_s", std::nullopt, ""}}, "g_w_sbrcrstl14");
    _inventory->addItem(lightsaber);
    auto red = crystals("g_w_sbrcrstl18", 1);
    LightsaberWork work(*_game, *_inventory, _unlimited, lightsaber);
    work.setCrystal(red);

    // then
    EXPECT_EQ(std::optional<std::string>("its properties don't show what its colour contributed"), work.refusal());
    EXPECT_FALSE(work.commit());
    EXPECT_EQ(1, count("g_w_sbrcrstl18"));
    EXPECT_EQ("g_w_sbrcrstl14", lightsaber->lightsaberConstruction()->crystal);
}

TEST_F(LightsaberWorkTest, the_crystal_of_a_lightsaber_whose_crystal_was_never_an_item_comes_out_made_from_its_template) {
    // given: a lightsaber authored built, its properties marked, no crystal item in its record
    auto lightsaber = _game->newItemFromBlueprint("g_w_lghtsbr01");
    lightsaber->constructLightsaberFromColour(stacked(kConventional), "g_w_sbrcrstl14", "g_w_lghtsbr01");
    _inventory->addItem(lightsaber);
    auto red = crystals("g_w_sbrcrstl18", 1);
    LightsaberWork work(*_game, *_inventory, _unlimited, lightsaber);
    work.setCrystal(red);

    // when
    auto worked = work.commit();

    // then
    ASSERT_TRUE(worked);
    EXPECT_EQ(1, count("g_w_sbrcrstl14"));
    EXPECT_EQ(0, count("g_w_sbrcrstl18"));
    EXPECT_EQ("g_w_sbrcrstl18", lightsaber->lightsaberConstruction()->crystalItem->getString("Tag"));
}

TEST_F(LightsaberWorkTest, the_crystal_a_lightsabers_record_holds_is_made_again_as_the_item_it_was) {
    // given
    auto lightsaber = built(kConventional, true);
    ASSERT_TRUE(lightsaber);

    // when
    auto crystal = installedCrystalItem(*_game, *lightsaber);

    // then
    ASSERT_TRUE(crystal);
    EXPECT_EQ("g_w_sbrcrstl14", crystal->tag());
    EXPECT_EQ(1, crystal->stackSize());
    EXPECT_TRUE(crystal->stolen());
    EXPECT_FALSE(installedCrystalItem(*_game, *_game->newItemFromBlueprint("g_w_lghtsbr01")));
}

TEST_F(LightsaberWorkTest, a_crystal_set_without_an_item_keeps_the_installed_crystal_item_whatever_it_is) {
    // given
    auto same = built();
    auto other = built();
    ASSERT_TRUE(same);
    ASSERT_TRUE(other);

    // when
    same->setLightsaberCrystal("g_w_sbrcrstl14");
    other->setLightsaberCrystal("g_w_sbrcrstl18");

    // then
    EXPECT_TRUE(same->lightsaberConstruction()->crystalItem);
    ASSERT_TRUE(other->lightsaberConstruction()->crystalItem);
    EXPECT_EQ("g_w_sbrcrstl14", other->lightsaberConstruction()->crystalItem->getString("Tag"));
}

TEST_F(LightsaberWorkTest, a_crystal_change_gives_back_the_crystal_item_held_even_when_the_record_names_another) {
    // given: a lightsaber that holds a blue crystal item but names red
    auto lightsaber = built();
    ASSERT_TRUE(lightsaber);
    lightsaber->setLightsaberCrystal("g_w_sbrcrstl18");
    auto red = crystals("g_w_sbrcrstl18", 1);
    LightsaberWork work(*_game, *_inventory, _unlimited, lightsaber);
    work.setCrystal(red);

    // when
    auto worked = work.commit();

    // then: the blue crystal it held comes back; nothing is made from a template
    ASSERT_TRUE(worked);
    EXPECT_EQ(1, count("g_w_sbrcrstl14"));
    EXPECT_EQ(0, count("g_w_sbrcrstl18"));
    EXPECT_EQ("g_w_sbrcrstl18", lightsaber->lightsaberConstruction()->crystalItem->getString("Tag"));
}

namespace {

// The bench tool needs a party: its leader carries the crystals.
class LightsaberBenchToolTest : public LightsaberWorkTest {
protected:
    void SetUp() override {
        LightsaberWorkTest::SetUp();
        _leader = _game->newCreature();
        _game->party().addMember(kNpcPlayer, _leader);
        _game->party().setPlayer(_leader);
        _tool = std::make_unique<LightsaberBenchTool>(*_game);
    }

    void give(const std::string &tag, int count) {
        auto crystal = _game->newItemFromBlueprint(tag);
        crystal->setStackSize(count);
        _leader->addItem(crystal, ItemStacking::Own);
    }

    int carried(const std::string &tag) const {
        int result = 0;
        for (const auto &item : _leader->items()) {
            if (item->tag() == tag) {
                result += item->stackSize();
            }
        }
        return result;
    }

    std::shared_ptr<Item> carriedLightsaber() const {
        for (const auto &item : _leader->items()) {
            if (item->lightsaberConstruction()) {
                return item;
            }
        }
        return nullptr;
    }

    std::shared_ptr<Creature> _leader;
    std::unique_ptr<LightsaberBenchTool> _tool;
};

class LightsaberWorkbenchTest : public LightsaberBenchToolTest {
protected:
    using Where = LightsaberWorkbench::Piece::Where;

    void SetUp() override {
        LightsaberBenchToolTest::SetUp();
        _bench = std::make_unique<LightsaberWorkbench>(*_game);
        // Whatever tuning file lies beside the tests, they run on the defaults.
        _bench->tuning() = LightsaberWorkbench::Tuning();
    }

    // Stages a component and puts it into the lightsaber; why not, when either is refused.
    std::optional<std::string> put(const std::string &component) {
        if (auto failure = _bench->stage(component)) {
            return failure;
        }
        return _bench->install(_bench->pieces().back().id);
    }

    // The piece of a component that is where asked; 0 when none is.
    int pieceOf(const std::string &component, Where where) const {
        for (const auto &piece : _bench->pieces()) {
            if (piece.component == component && piece.where == where) {
                return piece.id;
            }
        }
        return 0;
    }

    // Sizes S and T with their diameters, so that a transition can be made between them.
    void withSizes() {
        TwoDA::Builder builder;
        builder.columns({"label", "diameter"});
        builder.row({"S", "390"});
        builder.row({"T", "365"});
        ON_CALL(_engine.resourceModule().twoDas(), get(std::string(kLightsaberSizesTable)))
            .WillByDefault(Return(std::shared_ptr<TwoDA>(builder.build())));
    }

    int piecesAt(Where where) const {
        int result = 0;
        for (const auto &piece : _bench->pieces()) {
            result += piece.where == where ? 1 : 0;
        }
        return result;
    }

    std::unique_ptr<LightsaberWorkbench> _bench;
};

} // namespace

TEST_F(LightsaberBenchToolTest, the_tool_builds_a_new_lightsaber_from_its_commands_and_refuses_nothing_silently) {
    // given
    give("g_w_sbrcrstl14", 2);
    _tool->runCommand({"new", "long"});

    // when: a misfit, then the right parts, an adapter and a crystal
    const auto misfit = _tool->runCommand({"part", "emitter", "lsp_chm_s"});
    _tool->runCommand({"part", "emitter", "lsp_emt_t"});
    _tool->runCommand({"adapter", "0", "lsp_adp_ts"});
    _tool->runCommand({"part", "chamber", "lsp_chm_s"});
    _tool->runCommand({"part", "body", "lsp_bdy_s"});
    const auto noCrystal = _tool->runCommand({"part", "pommel", "lsp_pml_s"});
    _tool->runCommand({"crystal", "g_w_sbrcrstl14"});
    const auto assembled = _tool->runCommand({"assemble"});

    // then
    EXPECT_NE(std::string::npos, misfit.find("failed: component lsp_chm_s is no emitter"));
    EXPECT_NE(std::string::npos, noCrystal.find("refused: it has no crystal"));
    EXPECT_EQ(0u, assembled.find("done | built g_w_lghtsbr01"));
    auto lightsaber = carriedLightsaber();
    ASSERT_TRUE(lightsaber);
    EXPECT_EQ((std::vector<std::string> {"lsp_emt_t", "lsp_adp_ts", "lsp_chm_s", "lsp_bdy_s", "lsp_pml_s"}), componentsOf(*lightsaber));
    EXPECT_EQ(1, carried("g_w_sbrcrstl14"));
    EXPECT_TRUE(_tool->isOpen());
}

TEST_F(LightsaberBenchToolTest, the_tool_lays_a_built_lightsabers_parts_in_the_forms_places_and_changes_them_in_place) {
    // given: a lightsaber built with an adapter below its emitter
    give("g_w_sbrcrstl14", 1);
    give("g_w_sbrcrstl18", 1);
    LightsaberWork work(*_game, *_leader, _unlimited, Item::kLightsaberItemType);
    work.setComponents({"lsp_emt_t", "lsp_adp_ts", "lsp_chm_s", "lsp_bdy_s", "lsp_pml_s"});
    work.setCrystal(_leader->getItemByTag("g_w_sbrcrstl14"));
    auto lightsaber = work.commit();
    ASSERT_TRUE(lightsaber);
    const auto identity = lightsaber->lightsaberConstruction()->identity;

    // when
    ASSERT_FALSE(_tool->openBuilt(lightsaber));
    const auto opened = _tool->describe();
    _tool->runCommand({"part", "pommel", "lsp_pml_s2"});
    _tool->runCommand({"crystal", "g_w_sbrcrstl18"});
    _tool->runCommand({"assemble"});

    // then
    EXPECT_NE(std::string::npos, opened.find("parts lsp_emt_t,lsp_adp_ts,lsp_chm_s,lsp_bdy_s,lsp_pml_s"));
    EXPECT_EQ((std::vector<std::string> {"lsp_emt_t", "lsp_adp_ts", "lsp_chm_s", "lsp_bdy_s", "lsp_pml_s2"}), componentsOf(*lightsaber));
    EXPECT_EQ(identity, lightsaber->lightsaberConstruction()->identity);
    EXPECT_EQ("g_w_sbrcrstl18", lightsaber->lightsaberConstruction()->crystal);
    EXPECT_EQ(1, carried("g_w_sbrcrstl14"));
    EXPECT_EQ(0, carried("g_w_sbrcrstl18"));
}

TEST_F(LightsaberBenchToolTest, parts_outside_the_form_are_kept_as_built_until_a_part_is_changed_and_cancel_changes_nothing) {
    // given: a lightsaber authored with two chambers, which no form has
    give("g_w_sbrcrstl18", 1);
    auto lightsaber = _game->newItemFromBlueprint("g_w_lghtsbr01");
    lightsaber->constructLightsaberFromColour(stacked({"lsp_emt_s", "lsp_chm_s", "lsp_chm_s2", "lsp_bdy_s", "lsp_pml_s"}), "g_w_sbrcrstl14", "g_w_lghtsbr01");
    _leader->addItem(lightsaber);

    // when: the crystal alone is changed, then the tool is reopened, a part changed and cancelled
    ASSERT_FALSE(_tool->openBuilt(lightsaber));
    _tool->runCommand({"crystal", "g_w_sbrcrstl18"});
    _tool->runCommand({"assemble"});
    const auto crystalChanged = componentsOf(*lightsaber);
    _tool->runCommand({"part", "pommel", "lsp_pml_s2"});
    const auto pending = _tool->describe();
    _tool->runCommand({"cancel"});

    // then
    EXPECT_EQ((std::vector<std::string> {"lsp_emt_s", "lsp_chm_s", "lsp_chm_s2", "lsp_bdy_s", "lsp_pml_s"}), crystalChanged);
    EXPECT_NE(std::string::npos, pending.find("parts lsp_emt_s,lsp_chm_s,lsp_bdy_s,lsp_pml_s2"));
    EXPECT_EQ(crystalChanged, componentsOf(*lightsaber));
    EXPECT_EQ("g_w_sbrcrstl18", lightsaber->lightsaberConstruction()->crystal);
    EXPECT_FALSE(_tool->isOpen());
}

TEST_F(LightsaberBenchToolTest, the_tool_offers_no_form_for_a_double_bladed_lightsaber) {
    // when
    const auto told = _tool->openNew(Item::kDoubleLightsaberItemType);

    // then
    EXPECT_EQ(std::optional<std::string>("lightsaberforms.2da has no form for a double lightsaber"), told);
    EXPECT_FALSE(_tool->isOpen());
}

TEST_F(LightsaberWorkbenchTest, staging_takes_nothing_from_storage_and_cancelling_gives_everything_back) {
    // given: a bench open on a new lightsaber, storage holding two of each component
    give("g_w_sbrcrstl14", 1);
    _bench->tuning().maxStaged = 3;
    ASSERT_FALSE(_bench->openNew(Item::kLightsaberItemType));
    EXPECT_EQ(2, _bench->available("lsp_emt_s"));

    // when: both emitters are staged, a third asked for, and one put back
    EXPECT_FALSE(_bench->stage("lsp_emt_s"));
    EXPECT_FALSE(_bench->stage("lsp_emt_s"));
    const auto noMore = _bench->stage("lsp_emt_s");
    const auto unlisted = _bench->stage("lsp_emt_zz");
    EXPECT_FALSE(_bench->putBack(pieceOf("lsp_emt_s", Where::Tray)));

    // then: storage still owns both, and only what may be staged changed
    EXPECT_EQ(std::optional<std::string>("storage has no more lsp_emt_s"), noMore);
    EXPECT_EQ(std::optional<std::string>("component lsp_emt_zz is not in lightsaberparts.2da"), unlisted);
    EXPECT_EQ(2, _bench->ledger().count("lsp_emt_s"));
    EXPECT_EQ(1, _bench->available("lsp_emt_s"));

    // when: the tray is filled, one more asked for, and the bench closed
    EXPECT_FALSE(_bench->stage("lsp_chm_s"));
    EXPECT_FALSE(_bench->stage("lsp_bdy_s"));
    const auto full = _bench->stage("lsp_pml_s");
    EXPECT_FALSE(_bench->install(pieceOf("lsp_chm_s", Where::Tray)));
    EXPECT_FALSE(_bench->chooseCrystal("g_w_sbrcrstl14"));
    _bench->close();

    // then: nothing was taken, from storage or the inventory, and nothing made
    EXPECT_EQ(std::optional<std::string>("the tray is full: 3 components are staged"), full);
    for (const std::string component : {"lsp_emt_s", "lsp_chm_s", "lsp_bdy_s", "lsp_pml_s"}) {
        EXPECT_EQ(2, _bench->ledger().count(component)) << component;
    }
    EXPECT_EQ(1, carried("g_w_sbrcrstl14"));
    EXPECT_FALSE(carriedLightsaber());
    EXPECT_FALSE(_bench->isOpen());
    EXPECT_TRUE(_bench->pieces().empty());
}

TEST_F(LightsaberWorkbenchTest, components_go_in_in_any_order_and_one_that_does_not_join_its_neighbour_is_refused) {
    // given
    ASSERT_FALSE(_bench->openNew(Item::kLightsaberItemType));

    // when: from the pommel up, then an emitter of another size onto the chamber
    EXPECT_FALSE(put("lsp_pml_s"));
    EXPECT_FALSE(put("lsp_chm_s"));
    EXPECT_FALSE(put("lsp_bdy_s"));
    const auto misfit = put("lsp_emt_t");

    // then: it stays on the tray, told why, and the lightsaber is as it was
    EXPECT_EQ(std::optional<std::string>("lsp_emt_t bottom (T) does not mate with lsp_chm_s top (S)"), misfit);
    EXPECT_NE(0, pieceOf("lsp_emt_t", Where::Tray));
    EXPECT_EQ(std::vector<std::string>({"", "lsp_chm_s", "lsp_bdy_s", "lsp_pml_s"}), _bench->layout().parts());

    // when: the adapter goes in, finding its joint by what it joins, and the emitter after it
    EXPECT_FALSE(put("lsp_adp_ts"));
    EXPECT_FALSE(_bench->install(pieceOf("lsp_emt_t", Where::Tray)));

    // then: the hilt is whole and joined, wanting only its crystal
    EXPECT_EQ(std::vector<std::string>({"lsp_emt_t", "lsp_adp_ts", "lsp_chm_s", "lsp_bdy_s", "lsp_pml_s"}), _bench->layout().components());
    EXPECT_NE(0, pieceOf("lsp_adp_ts", Where::Joint));
    EXPECT_TRUE(_bench->misfits().empty());
    EXPECT_EQ(std::optional<std::string>("it has no crystal"), _bench->layout().refusal());

    // when: misfits are let in instead, and the adapter is taken out again
    _bench->tuning().rejectMisfits = false;
    EXPECT_FALSE(_bench->takeOut(pieceOf("lsp_adp_ts", Where::Joint)));

    // then: the joint is told, and the work refuses to build it
    EXPECT_EQ(std::vector<std::string>({"lsp_emt_t bottom (T) does not mate with lsp_chm_s top (S)"}), _bench->misfits());
    EXPECT_EQ(std::optional<std::string>("lsp_emt_t bottom (T) does not mate with lsp_chm_s top (S)"), _bench->layout().refusal());
    EXPECT_NE(0, pieceOf("lsp_adp_ts", Where::Tray));
}

TEST_F(LightsaberWorkbenchTest, confirming_builds_the_lightsaber_laid_out_and_moves_only_what_it_used_out_of_storage) {
    // given: a whole hilt on the fixture, a chamber more on the tray, and a crystal chosen and put in;
    // the V1 bench, whose tray is emptied when the lightsaber is built (the V2 bench keeps its candidates on the mat)
    _bench->tuning().loosePreparation = false;
    give("g_w_sbrcrstl14", 2);
    ASSERT_FALSE(_bench->openNew(Item::kLightsaberItemType));
    for (const std::string component : {"lsp_bdy_s", "lsp_emt_s", "lsp_pml_s", "lsp_chm_s"}) {
        ASSERT_FALSE(put(component)) << component;
    }
    ASSERT_FALSE(_bench->stage("lsp_chm_s2"));
    const auto noCrystal = _bench->confirm();
    ASSERT_FALSE(_bench->chooseCrystal("g_w_sbrcrstl14"));
    ASSERT_FALSE(_bench->install(pieceOf("g_w_sbrcrstl14", Where::Pad)));

    // when
    const auto refused = _bench->confirm();

    // then: the lightsaber is in the inventory, of those components, around one of the crystals
    EXPECT_EQ(std::optional<std::string>("it has no crystal"), noCrystal);
    EXPECT_FALSE(refused);
    auto lightsaber = carriedLightsaber();
    ASSERT_TRUE(lightsaber);
    EXPECT_EQ(kConventional, componentsOf(*lightsaber));
    EXPECT_EQ(1, carried("g_w_sbrcrstl14"));
    // and storage gave exactly what went into it: the chamber only staged was never taken
    for (const std::string component : kConventional) {
        EXPECT_EQ(1, _bench->ledger().count(component)) << component;
    }
    EXPECT_EQ(2, _bench->ledger().count("lsp_chm_s2"));
    // and the bench stays open on it, assembled, its tray empty
    EXPECT_EQ(lightsaber, _bench->layout().lightsaber());
    EXPECT_EQ(4, piecesAt(Where::Place));
    EXPECT_EQ(1, piecesAt(Where::Mount));
    EXPECT_EQ(0, piecesAt(Where::Tray));
    for (const auto &piece : _bench->pieces()) {
        EXPECT_TRUE(piece.fromLightsaber) << piece.component;
    }
}

TEST_F(LightsaberWorkbenchTest, a_built_lightsaber_opens_assembled_and_a_part_swapped_on_the_bench_changes_hands_only_when_confirmed) {
    // given: a lightsaber built at the bench, which stays open on it; the V1 bench, whose tray is emptied
    // when the work is confirmed (the V2 bench keeps what was set aside on its mat, to compare)
    _bench->tuning().loosePreparation = false;
    give("g_w_sbrcrstl14", 1);
    ASSERT_FALSE(_bench->openNew(Item::kLightsaberItemType));
    for (const std::string component : kConventional) {
        ASSERT_FALSE(put(component)) << component;
    }
    ASSERT_FALSE(_bench->chooseCrystal("g_w_sbrcrstl14"));
    ASSERT_FALSE(_bench->install(pieceOf("g_w_sbrcrstl14", Where::Pad)));
    ASSERT_FALSE(_bench->confirm());
    auto lightsaber = carriedLightsaber();
    const auto identity = lightsaber->lightsaberConstruction()->identity;

    // when: another chamber is put in its chamber's place, and the bench cancelled
    ASSERT_FALSE(put("lsp_chm_s2"));
    const int own = pieceOf("lsp_chm_s", Where::Tray);
    const auto keepsOwn = _bench->putBack(own);
    _bench->close();

    // then: the chamber it had came out to the tray, still its own, and nothing changed hands
    EXPECT_NE(0, own);
    EXPECT_EQ(std::optional<std::string>("lsp_chm_s is the lightsaber's own: it goes back to storage when the construction is confirmed"), keepsOwn);
    EXPECT_EQ(kConventional, componentsOf(*lightsaber));
    EXPECT_EQ(1, _bench->ledger().count("lsp_chm_s"));
    EXPECT_EQ(2, _bench->ledger().count("lsp_chm_s2"));

    // when: the bench is opened on it again, the pommel swapped, and the work confirmed
    ASSERT_FALSE(_bench->openBuilt(lightsaber));
    EXPECT_EQ(4, piecesAt(Where::Place));
    ASSERT_FALSE(put("lsp_pml_s2"));
    EXPECT_FALSE(_bench->confirm());

    // then: it is the same lightsaber with the new pommel; storage gave that one and took the old one back
    EXPECT_EQ(identity, lightsaber->lightsaberConstruction()->identity);
    EXPECT_EQ(std::vector<std::string>({"lsp_emt_s", "lsp_chm_s", "lsp_bdy_s", "lsp_pml_s2"}), componentsOf(*lightsaber));
    EXPECT_EQ(1, _bench->ledger().count("lsp_pml_s2"));
    EXPECT_EQ(2, _bench->ledger().count("lsp_pml_s"));
    EXPECT_EQ(0, piecesAt(Where::Tray));
}

TEST_F(LightsaberWorkbenchTest, a_crystal_is_chosen_from_a_list_and_only_the_one_chosen_is_on_the_bench) {
    // given: a lightsaber built around a blue crystal, a red one carried, the bench open on it
    give("g_w_sbrcrstl14", 1);
    give("g_w_sbrcrstl18", 1);
    ASSERT_FALSE(_bench->openNew(Item::kLightsaberItemType));
    for (const std::string component : kConventional) {
        ASSERT_FALSE(put(component)) << component;
    }
    ASSERT_FALSE(_bench->chooseCrystal("g_w_sbrcrstl18"));
    ASSERT_FALSE(_bench->chooseCrystal("g_w_sbrcrstl14"));
    EXPECT_EQ(1, piecesAt(Where::Pad));
    ASSERT_FALSE(_bench->install(pieceOf("g_w_sbrcrstl14", Where::Pad)));
    ASSERT_FALSE(_bench->confirm());
    const int own = pieceOf("g_w_sbrcrstl14", Where::Mount);

    // when: its crystal is asked out, then the red one chosen and put in
    const auto keeps = _bench->takeOut(own);
    ASSERT_FALSE(_bench->chooseCrystal("g_w_sbrcrstl18"));
    ASSERT_FALSE(_bench->install(pieceOf("g_w_sbrcrstl18", Where::Pad)));

    // then: the blue one waits beside the pad, its own still, and nothing has left the inventory
    EXPECT_EQ(std::optional<std::string>("the lightsaber keeps its crystal until another is installed in its place"), keeps);
    EXPECT_EQ(own, pieceOf("g_w_sbrcrstl14", Where::Pad));
    EXPECT_NE(0, pieceOf("g_w_sbrcrstl18", Where::Mount));
    EXPECT_EQ(1, carried("g_w_sbrcrstl18"));

    // when: the red one is taken out again
    EXPECT_FALSE(_bench->takeOut(pieceOf("g_w_sbrcrstl18", Where::Mount)));

    // then: the lightsaber's own goes back in
    EXPECT_EQ(own, pieceOf("g_w_sbrcrstl14", Where::Mount));
    EXPECT_NE(0, pieceOf("g_w_sbrcrstl18", Where::Pad));

    // when: it goes in after all and the work is confirmed
    ASSERT_FALSE(_bench->install(pieceOf("g_w_sbrcrstl18", Where::Pad)));
    EXPECT_FALSE(_bench->confirm());

    // then: the red crystal is in the lightsaber and the blue one back in the inventory
    EXPECT_EQ("g_w_sbrcrstl18", carriedLightsaber()->lightsaberConstruction()->crystal);
    EXPECT_EQ(0, carried("g_w_sbrcrstl18"));
    EXPECT_EQ(1, carried("g_w_sbrcrstl14"));
    EXPECT_NE(0, pieceOf("g_w_sbrcrstl18", Where::Mount));
    EXPECT_EQ(0, piecesAt(Where::Pad));
}

TEST_F(LightsaberWorkbenchTest, the_bench_runs_from_its_commands_and_keeps_its_tuning_in_a_file) {
    // given
    const std::string path = "lightsaberbench_test.cfg";

    // when: the bench is driven as the console drives it
    const auto closed = _bench->runCommand({"stage", "lsp_emt_s"});
    _bench->runCommand({"new", "long"});
    _bench->runCommand({"stage", "lsp_emt_s"});
    const auto installed = _bench->runCommand({"install", "lsp_emt_s"});
    const auto tuned = _bench->runCommand({"tune", "staging.maxStaged", "9"});
    const auto unknown = _bench->runCommand({"tune", "staging.nothing", "9"});
    _bench->tuning().views[LightsaberWorkbench::kStaging].distance = 1.25f;
    _bench->tuning().rejectMisfits = false;
    _bench->saveTuning(path);
    _bench->tuning() = LightsaberWorkbench::Tuning();
    const bool loaded = _bench->loadTuning(path);
    const auto cancelled = _bench->runCommand({"cancel"});
    std::remove(path.c_str());

    // then
    EXPECT_NE(std::string::npos, closed.find("closed"));
    EXPECT_NE(std::string::npos, installed.find("done | new long | tray - | hilt emitter=lsp_emt_s chamber=- body=- pommel=- | crystal - | storage ledger"));
    EXPECT_EQ("done: staging.maxStaged = 9", tuned);
    EXPECT_EQ("failed: no tuning named staging.nothing", unknown);
    EXPECT_TRUE(loaded);
    EXPECT_EQ(9, _bench->tuning().maxStaged);
    EXPECT_FLOAT_EQ(1.25f, _bench->tuning().views[LightsaberWorkbench::kStaging].distance);
    EXPECT_FALSE(_bench->tuning().rejectMisfits);
    EXPECT_EQ("cancelled, nothing changed", cancelled);
    EXPECT_FALSE(_bench->loadTuning("no_such_tuning.cfg"));
}

TEST_F(LightsaberWorkTest, an_adapter_made_to_measure_is_built_in_asked_of_the_supply_and_kept_in_the_record) {
    // given: an emitter of size T over a chamber of size S, and a supply that has no made adapter to give
    const std::vector<std::string> components {"lsp_emt_t", "lsa_t_s", "lsp_chm_s", "lsp_bdy_s", "lsp_pml_s"};
    CountedSupply none({{"lsp_emt_t", 1}, {"lsp_chm_s", 1}, {"lsp_bdy_s", 1}, {"lsp_pml_s", 1}});
    CountedSupply one({{"lsp_emt_t", 1}, {"lsa_t_s", 1}, {"lsp_chm_s", 1}, {"lsp_bdy_s", 1}, {"lsp_pml_s", 1}});
    auto blue = crystals("g_w_sbrcrstl14", 2);

    // when
    LightsaberWork refused(*_game, *_inventory, none, Item::kLightsaberItemType);
    refused.setComponents(components);
    refused.setCrystal(blue);
    const auto refusal = refused.refusal();
    LightsaberWork work(*_game, *_inventory, one, Item::kLightsaberItemType);
    work.setComponents(components);
    work.setCrystal(blue);
    auto lightsaber = work.commit();

    // then: a made adapter is a component like any other: had from the supply, and part of the lightsaber
    EXPECT_EQ(std::optional<std::string>("component lsa_t_s cannot be had"), refusal);
    ASSERT_TRUE(lightsaber);
    EXPECT_EQ(components, componentsOf(*lightsaber));
    EXPECT_EQ(0, one.stock("lsa_t_s"));
}

TEST_F(LightsaberWorkbenchTest, storage_tells_what_fits_what_fits_by_a_transition_and_what_cannot_go_in) {
    // given: a chamber of size S on the fixture
    using Kind = LightsaberWorkbench::Fit::Kind;
    withSizes();
    ASSERT_FALSE(_bench->openNew(Item::kLightsaberItemType));
    const auto nothingYet = _bench->fitOf("lsp_emt_t");
    ASSERT_FALSE(put("lsp_chm_s"));

    // when
    const auto fits = _bench->fitOf("lsp_emt_s");
    const auto adapted = _bench->fitOf("lsp_emt_t");
    const auto adapter = _bench->fitOf("lsp_adp_ts");
    ON_CALL(_engine.resourceModule().twoDas(), get(std::string(kLightsaberSizesTable))).WillByDefault(Return(std::shared_ptr<TwoDA>()));
    const auto cannot = _bench->fitOf("lsp_emt_t");

    // then
    EXPECT_EQ(Kind::Fits, nothingYet.kind);
    EXPECT_EQ(Kind::Fits, fits.kind);
    EXPECT_EQ(Kind::Adapted, adapted.kind);
    EXPECT_EQ(std::vector<std::string>({"lsa_t_s"}), adapted.adapters);
    EXPECT_EQ("joined by a transition made to measure: lsa_t_s", adapted.detail);
    EXPECT_EQ(Kind::Fits, adapter.kind);
    EXPECT_EQ(Kind::Cannot, cannot.kind);
    EXPECT_EQ("lsp_emt_t bottom (T) does not mate with lsp_chm_s top (S), and no transition can be made between them", cannot.detail);
}

TEST_F(LightsaberWorkbenchTest, parts_go_in_in_any_order_and_a_joint_of_two_sizes_is_made_to_measure_without_being_asked) {
    // given
    withSizes();
    ASSERT_FALSE(_bench->openNew(Item::kLightsaberItemType));

    // when: the body first, then an emitter of another size, the pommel, the chamber
    EXPECT_FALSE(put("lsp_bdy_s"));
    EXPECT_FALSE(put("lsp_emt_t"));
    const auto beforeChamber = _bench->layout().components();
    EXPECT_FALSE(put("lsp_pml_s"));
    EXPECT_FALSE(put("lsp_chm_s"));

    // then: nothing is made across the empty chamber, then the joint is made to measure, a real component
    EXPECT_EQ(std::vector<std::string>({"lsp_emt_t", "lsp_bdy_s"}), beforeChamber);
    EXPECT_EQ(std::vector<std::string>({"lsp_emt_t", "lsa_t_s", "lsp_chm_s", "lsp_bdy_s", "lsp_pml_s"}), _bench->layout().components());
    EXPECT_TRUE(_bench->layout().joints()[0].made);
    const int made = pieceOf("lsa_t_s", Where::Joint);
    ASSERT_NE(0, made);
    EXPECT_TRUE(_bench->piece(made)->made);
    EXPECT_TRUE(_bench->misfits().empty());
    EXPECT_EQ(std::optional<std::string>("it has no crystal"), _bench->layout().refusal());
    EXPECT_TRUE(_bench->takeOut(made).has_value());

    // when: the emitter is replaced by one of the chamber's size
    EXPECT_FALSE(put("lsp_emt_s"));

    // then: only that joint is made again, directly, and the emitter it had waits on the tray
    EXPECT_EQ(std::vector<std::string>({"lsp_emt_s", "lsp_chm_s", "lsp_bdy_s", "lsp_pml_s"}), _bench->layout().components());
    EXPECT_EQ(0, pieceOf("lsa_t_s", Where::Joint));
    EXPECT_NE(0, pieceOf("lsp_emt_t", Where::Tray));
}

TEST_F(LightsaberWorkbenchTest, a_chosen_adapter_is_kept_while_it_joins_and_set_aside_on_the_tray_when_a_change_leaves_it_unjoined) {
    // given: an emitter of size T over a chamber of size S, joined to measure
    withSizes();
    ASSERT_FALSE(_bench->openNew(Item::kLightsaberItemType));
    ASSERT_FALSE(put("lsp_chm_s"));
    ASSERT_FALSE(put("lsp_emt_t"));
    ASSERT_NE(0, pieceOf("lsa_t_s", Where::Joint));

    // when: a modelled adapter is chosen for the joint
    EXPECT_FALSE(put("lsp_adp_ts"));

    // then: it is used in place of the one made to measure
    EXPECT_EQ(std::vector<std::string>({"lsp_emt_t", "lsp_adp_ts", "lsp_chm_s"}), _bench->layout().components());
    EXPECT_FALSE(_bench->layout().joints()[0].made);
    EXPECT_EQ(0, pieceOf("lsa_t_s", Where::Joint));
    EXPECT_NE(0, pieceOf("lsp_adp_ts", Where::Joint));

    // when: the emitter is replaced by one the adapter does not join
    EXPECT_FALSE(put("lsp_emt_s"));

    // then: the adapter is set aside on the tray, told, never lost, and the joint made directly
    EXPECT_NE(0, pieceOf("lsp_adp_ts", Where::Tray));
    EXPECT_EQ(std::vector<std::string>({"lsp_emt_s", "lsp_chm_s"}), _bench->layout().components());
    EXPECT_NE(std::string::npos, _bench->describe().find("set lsp_adp_ts aside on the tray"));
    EXPECT_EQ(2, _bench->ledger().count("lsp_adp_ts"));
}

TEST_F(LightsaberWorkbenchTest, a_lightsaber_built_with_a_joint_made_to_measure_keeps_it_and_opens_with_it_made_again) {
    // given: a lightsaber built at the bench, its emitter a size above its chamber
    withSizes();
    give("g_w_sbrcrstl14", 1);
    ASSERT_FALSE(_bench->openNew(Item::kLightsaberItemType));
    for (const std::string component : {"lsp_pml_s", "lsp_emt_t", "lsp_chm_s", "lsp_bdy_s"}) {
        ASSERT_FALSE(put(component)) << component;
    }
    ASSERT_FALSE(_bench->chooseCrystal("g_w_sbrcrstl14"));
    ASSERT_FALSE(_bench->install(pieceOf("g_w_sbrcrstl14", Where::Pad)));
    ASSERT_FALSE(_bench->confirm());
    auto lightsaber = carriedLightsaber();
    ASSERT_TRUE(lightsaber);
    const std::vector<std::string> built {"lsp_emt_t", "lsa_t_s", "lsp_chm_s", "lsp_bdy_s", "lsp_pml_s"};
    const auto identity = lightsaber->lightsaberConstruction()->identity;

    // then: the transition is a component of the lightsaber, and storage gave only the parts chosen
    EXPECT_EQ(built, componentsOf(*lightsaber));
    for (const std::string component : {"lsp_emt_t", "lsp_chm_s", "lsp_bdy_s", "lsp_pml_s"}) {
        EXPECT_EQ(1, _bench->ledger().count(component)) << component;
    }

    // when: it is opened again
    _bench->close();
    ASSERT_FALSE(_bench->openBuilt(lightsaber));

    // then: the transition is made again, not held as a choice, and nothing is to change
    EXPECT_TRUE(_bench->layout().adapters()[0].empty());
    EXPECT_TRUE(_bench->layout().joints()[0].made);
    EXPECT_NE(0, pieceOf("lsa_t_s", Where::Joint));
    EXPECT_EQ(built, _bench->layout().components());
    EXPECT_FALSE(_bench->layout().refusal());

    // when: its emitter is changed, then the bench cancelled
    ASSERT_FALSE(put("lsp_emt_s"));
    _bench->close();

    // then: nothing changed hands
    EXPECT_EQ(built, componentsOf(*lightsaber));
    EXPECT_EQ(identity, lightsaber->lightsaberConstruction()->identity);
    EXPECT_EQ(2, _bench->ledger().count("lsp_emt_s"));
    EXPECT_EQ(1, _bench->ledger().count("lsp_emt_t"));
}

TEST_F(LightsaberWorkbenchTest, a_component_used_from_storage_goes_straight_in_past_the_tray) {
    // given: a tray of one
    withSizes();
    _bench->tuning().maxStaged = 1;
    ASSERT_FALSE(_bench->openNew(Item::kLightsaberItemType));

    // when: all four are used, in no order, then the body again
    for (const std::string component : {"lsp_bdy_s", "lsp_emt_t", "lsp_pml_s", "lsp_chm_s"}) {
        EXPECT_FALSE(_bench->use(component)) << component;
    }
    const int onTray = piecesAt(Where::Tray);
    EXPECT_FALSE(_bench->use("lsp_bdy_s"));

    // then: they are in the lightsaber, the joint between two sizes made, and the body replaced waits on the tray
    EXPECT_EQ(0, onTray);
    EXPECT_EQ(std::vector<std::string>({"lsp_emt_t", "lsa_t_s", "lsp_chm_s", "lsp_bdy_s", "lsp_pml_s"}), _bench->layout().components());
    EXPECT_EQ(1, piecesAt(Where::Tray));
    EXPECT_EQ(2, _bench->ledger().count("lsp_bdy_s"));
    EXPECT_EQ(0, _bench->available("lsp_bdy_s"));
}

TEST_F(LightsaberWorkbenchTest, after_building_the_bench_offers_finish_or_more_and_applying_nothing_makes_nothing) {
    // given: a lightsaber laid out and built
    using Stage = LightsaberWorkbench::Stage;
    give("g_w_sbrcrstl14", 2);
    ASSERT_FALSE(_bench->openNew(Item::kLightsaberItemType));
    const auto unbuilt = _bench->stage();
    for (const std::string component : kConventional) {
        ASSERT_FALSE(put(component)) << component;
    }
    ASSERT_FALSE(_bench->chooseCrystal("g_w_sbrcrstl14"));
    ASSERT_FALSE(_bench->install(pieceOf("g_w_sbrcrstl14", Where::Pad)));
    ASSERT_FALSE(_bench->confirm());
    auto lightsaber = carriedLightsaber();
    ASSERT_TRUE(lightsaber);
    const auto identity = lightsaber->lightsaberConstruction()->identity;
    const auto complete = _bench->stage();

    // when: it is confirmed again, with nothing changed
    const auto again = _bench->confirm();

    // then: nothing more is made or taken
    EXPECT_EQ(Stage::New, unbuilt);
    EXPECT_EQ(Stage::Complete, complete);
    EXPECT_EQ(std::optional<std::string>("there is nothing to change: the lightsaber is built as it is laid out"), again);
    int built = 0;
    for (const auto &item : _leader->items()) {
        built += item->lightsaberConstruction() ? 1 : 0;
    }
    EXPECT_EQ(1, built);
    EXPECT_EQ(1, carried("g_w_sbrcrstl14"));
    for (const std::string component : kConventional) {
        EXPECT_EQ(1, _bench->ledger().count(component)) << component;
    }

    // when: modifying goes on, a change is made, then discarded
    _bench->continueModifying();
    const auto continued = _bench->stage();
    ASSERT_FALSE(put("lsp_pml_s2"));
    const auto pending = _bench->stage();
    EXPECT_FALSE(_bench->discardChanges());

    // then: the lightsaber is as built, still at the bench, and nothing changed hands
    EXPECT_EQ(Stage::Built, continued);
    EXPECT_EQ(Stage::Pending, pending);
    EXPECT_EQ(Stage::Built, _bench->stage());
    EXPECT_TRUE(_bench->isOpen());
    EXPECT_EQ(kConventional, componentsOf(*lightsaber));
    EXPECT_EQ(2, _bench->ledger().count("lsp_pml_s2"));
    EXPECT_TRUE(_bench->discardChanges().has_value());

    // when: a change is applied, then the bench finished
    ASSERT_FALSE(put("lsp_pml_s2"));
    EXPECT_FALSE(_bench->confirm());
    const auto applied = _bench->stage();
    _bench->finish();

    // then: the same lightsaber, changed, and the bench closed
    EXPECT_EQ(Stage::Complete, applied);
    EXPECT_FALSE(_bench->isOpen());
    EXPECT_EQ(identity, lightsaber->lightsaberConstruction()->identity);
    EXPECT_EQ(std::vector<std::string>({"lsp_emt_s", "lsp_chm_s", "lsp_bdy_s", "lsp_pml_s2"}), componentsOf(*lightsaber));
    EXPECT_EQ(1, carried("g_w_sbrcrstl14"));
}

TEST_F(LightsaberWorkbenchTest, a_built_lightsaber_is_shown_whole_until_a_part_is_selected_or_changed) {
    // given: the V1 bench, a lightsaber laid out, not built yet
    _bench->tuning().loosePreparation = false;
    give("g_w_sbrcrstl14", 2);
    ASSERT_FALSE(_bench->openNew(Item::kLightsaberItemType));
    for (const std::string component : kConventional) {
        ASSERT_FALSE(put(component)) << component;
    }
    ASSERT_FALSE(_bench->chooseCrystal("g_w_sbrcrstl14"));
    ASSERT_FALSE(_bench->install(pieceOf("g_w_sbrcrstl14", Where::Pad)));
    const bool unbuilt = _bench->showsAssembled();

    // when: it is built, then modifying goes on
    ASSERT_FALSE(_bench->confirm());
    const bool complete = _bench->showsAssembled();
    _bench->continueModifying();
    const bool continued = _bench->showsAssembled();

    // then: whole once built, and still whole going on to modify it
    EXPECT_FALSE(unbuilt);
    EXPECT_TRUE(complete);
    EXPECT_TRUE(continued);

    // when: a part of it is selected, then let go
    _bench->select(pieceOf("lsp_pml_s", Where::Place));
    const bool selected = _bench->showsAssembled();
    _bench->select(0);
    const bool letGo = _bench->showsAssembled();

    // then: that part is separated out while selected, the lightsaber whole again after
    EXPECT_FALSE(selected);
    EXPECT_TRUE(letGo);

    // when: a replacement crystal is chosen, but not installed
    ASSERT_FALSE(_bench->chooseCrystal("g_w_sbrcrstl14"));
    _bench->select(0);

    // then: still whole, its own crystal still in it, the new one loose
    EXPECT_TRUE(_bench->showsAssembled());
    EXPECT_EQ(1, piecesAt(Where::Mount));
    EXPECT_EQ(1, piecesAt(Where::Pad));

    // when: a part is changed, then the change discarded
    ASSERT_FALSE(put("lsp_pml_s2"));
    const bool pending = _bench->showsAssembled();
    ASSERT_FALSE(_bench->discardChanges());

    // then: parts while the change is pending, whole again once it is let go
    EXPECT_FALSE(pending);
    EXPECT_TRUE(_bench->showsAssembled());
}

TEST_F(LightsaberWorkbenchTest, a_chosen_component_replaces_the_one_chosen_before_which_goes_back_to_storage) {
    // given: a new lightsaber prepared on the V2 bench, an emitter chosen
    ASSERT_TRUE(_bench->tuning().loosePreparation);
    ASSERT_FALSE(_bench->openNew(Item::kLightsaberItemType));
    ASSERT_FALSE(_bench->choose("lsp_pml_s"));
    ASSERT_FALSE(_bench->choose("lsp_emt_s"));
    const int beforeOther = _bench->available("lsp_emt_t");

    // when: another emitter is chosen, then the first again
    ASSERT_FALSE(_bench->choose("lsp_emt_t"));
    const int whileOther = _bench->available("lsp_emt_s");
    const int otherTaken = _bench->available("lsp_emt_t");
    const auto partsWhileOther = _bench->layout().parts();
    ASSERT_FALSE(_bench->choose("lsp_emt_s"));

    // then: one emitter at a time, the one let go back in storage, none of it on the tray, nothing taken yet
    EXPECT_EQ("lsp_emt_t", partsWhileOther[0]);
    EXPECT_EQ(2, whileOther);
    EXPECT_EQ(beforeOther - 1, otherTaken);
    EXPECT_EQ(beforeOther, _bench->available("lsp_emt_t"));
    EXPECT_EQ("lsp_emt_s", _bench->layout().parts()[0]);
    EXPECT_EQ(0, piecesAt(Where::Tray));
    EXPECT_EQ(2, _bench->ledger().count("lsp_emt_s"));

    // when: the pommel is let go
    ASSERT_FALSE(_bench->release(pieceOf("lsp_pml_s", Where::Place)));

    // then: its place is empty again and storage has it
    EXPECT_TRUE(_bench->layout().parts().back().empty());
    EXPECT_EQ(2, _bench->available("lsp_pml_s"));
}

TEST_F(LightsaberWorkbenchTest, a_built_lightsabers_own_component_replaced_by_choice_goes_back_in_when_chosen_or_let_go) {
    // given: a lightsaber built on the V2 bench, then modified
    give("g_w_sbrcrstl14", 1);
    ASSERT_FALSE(_bench->openNew(Item::kLightsaberItemType));
    for (const std::string component : kConventional) {
        ASSERT_FALSE(_bench->choose(component)) << component;
    }
    ASSERT_FALSE(_bench->chooseCrystal("g_w_sbrcrstl14"));
    ASSERT_FALSE(_bench->install(pieceOf("g_w_sbrcrstl14", Where::Pad)));
    ASSERT_FALSE(_bench->confirm());
    auto lightsaber = carriedLightsaber();
    ASSERT_TRUE(lightsaber);
    _bench->continueModifying();

    // when: its pommel is replaced by choice, then the original chosen again
    ASSERT_FALSE(_bench->choose("lsp_pml_s2"));
    const auto replaced = _bench->stage();
    const bool wholeWhilePending = _bench->showsAssembled();
    ASSERT_FALSE(_bench->choose("lsp_pml_s"));
    const auto restored = _bench->stage();

    // then: the change was pending, and choosing its own back undid it
    EXPECT_EQ(LightsaberWorkbench::Stage::Pending, replaced);
    EXPECT_FALSE(wholeWhilePending);
    EXPECT_EQ(LightsaberWorkbench::Stage::Built, restored);
    EXPECT_EQ(2, _bench->available("lsp_pml_s2"));

    // when: replaced again, then the replacement let go
    ASSERT_FALSE(_bench->choose("lsp_pml_s2"));
    ASSERT_FALSE(_bench->release(pieceOf("lsp_pml_s2", Where::Place)));

    // then: the lightsaber is as built, its own pommel in, nothing changed hands
    EXPECT_EQ(LightsaberWorkbench::Stage::Built, _bench->stage());
    EXPECT_EQ("lsp_pml_s", _bench->layout().parts().back());
    EXPECT_EQ(kConventional, componentsOf(*lightsaber));
    EXPECT_EQ(2, _bench->ledger().count("lsp_pml_s2"));
}

TEST_F(LightsaberWorkbenchTest, selecting_a_part_of_a_built_lightsaber_keeps_it_whole_on_the_v2_bench) {
    // given: a lightsaber built on the V2 bench
    give("g_w_sbrcrstl14", 1);
    ASSERT_FALSE(_bench->openNew(Item::kLightsaberItemType));
    for (const std::string component : kConventional) {
        ASSERT_FALSE(_bench->choose(component)) << component;
    }
    ASSERT_FALSE(_bench->chooseCrystal("g_w_sbrcrstl14"));
    ASSERT_FALSE(_bench->install(pieceOf("g_w_sbrcrstl14", Where::Pad)));
    ASSERT_FALSE(_bench->confirm());
    _bench->continueModifying();

    // when: its body is selected
    _bench->select(pieceOf("lsp_bdy_s", Where::Place));

    // then: it stays whole; the body is only identified
    EXPECT_TRUE(_bench->showsAssembled());
}

TEST_F(LightsaberWorkbenchTest, internals_chosen_from_the_games_upgrades_go_in_with_the_work_and_come_out_again) {
    // given: KotOR's crystal upgrades, two carried, and a lightsaber laid out on the V2 bench
    TwoDA::Builder upgrades;
    upgrades.columns({"label", "Template", "UpgradeType"});
    upgrades.row({"crystal1", "g_w_sbrcrstl01", "0"});
    upgrades.row({"crystal2", "g_w_sbrcrstl02", "0"});
    upgrades.row({"scope", "g_i_upgrade001", "4"});
    ON_CALL(_engine.resourceModule().twoDas(), get(std::string("upgrade"))).WillByDefault(Return(std::shared_ptr<TwoDA>(upgrades.build())));
    for (const std::string tag : {"g_w_sbrcrstl01", "g_w_sbrcrstl02"}) {
        ON_CALL(_engine.resourceModule().gffs(), get(tag, ResType::Uti)).WillByDefault(Return(crystalTemplate(tag)));
    }
    give("g_w_sbrcrstl14", 1);
    give("g_w_sbrcrstl01", 1);
    give("g_w_sbrcrstl02", 1);
    ASSERT_FALSE(_bench->openNew(Item::kLightsaberItemType));
    for (const std::string component : kConventional) {
        ASSERT_FALSE(_bench->choose(component)) << component;
    }
    ASSERT_FALSE(_bench->chooseCrystal("g_w_sbrcrstl14"));
    ASSERT_FALSE(_bench->install(pieceOf("g_w_sbrcrstl14", Where::Pad)));

    // when: a crystal is chosen for each crystal slot, and one for both
    const auto slots = _bench->internalSlots();
    ASSERT_EQ(2u, slots.size());
    ASSERT_EQ(std::nullopt, _bench->chooseInternal(slots[0].slot, std::string("g_w_sbrcrstl01")));
    ASSERT_FALSE(_bench->chooseInternal(slots[1].slot, std::string("g_w_sbrcrstl02")));
    const auto twice = _bench->chooseInternal(slots[0].slot, std::string("g_w_sbrcrstl02"));
    const int carriedBefore = carried("g_w_sbrcrstl01") + carried("g_w_sbrcrstl02");
    ASSERT_FALSE(_bench->confirm());
    auto lightsaber = carriedLightsaber();
    ASSERT_TRUE(lightsaber);

    // then: one crystal per slot; the work took both into the lightsaber
    EXPECT_TRUE(twice.has_value());
    EXPECT_EQ(2, carriedBefore);
    EXPECT_TRUE(lightsaber->isUpgradeInstalled(0));
    EXPECT_TRUE(lightsaber->isUpgradeInstalled(1));
    EXPECT_FALSE(lightsaber->isUpgradeInstalled(2));
    EXPECT_EQ(0, carried("g_w_sbrcrstl01") + carried("g_w_sbrcrstl02"));
    EXPECT_FALSE(_bench->internalsChanged());

    // when: the first is taken out, discarded, then taken out and applied
    _bench->continueModifying();
    ASSERT_FALSE(_bench->chooseInternal(slots[0].slot, std::nullopt));
    const auto pending = _bench->stage();
    ASSERT_FALSE(_bench->discardChanges());
    const bool keptByDiscard = lightsaber->isUpgradeInstalled(0);
    ASSERT_FALSE(_bench->chooseInternal(slots[0].slot, std::nullopt));
    ASSERT_FALSE(_bench->confirm());

    // then: discarding changed nothing; applying gave the crystal back, the same lightsaber kept
    EXPECT_EQ(LightsaberWorkbench::Stage::Pending, pending);
    EXPECT_TRUE(keptByDiscard);
    EXPECT_FALSE(lightsaber->isUpgradeInstalled(0));
    EXPECT_TRUE(lightsaber->isUpgradeInstalled(1));
    EXPECT_EQ(1, carried("g_w_sbrcrstl01"));
    EXPECT_EQ(lightsaber, carriedLightsaber());
}

TEST_F(LightsaberWorkbenchTest, construction_takes_nothing_until_its_assembly_ends_and_then_once) {
    // given: a new lightsaber prepared, its crystal chosen
    using Mode = LightsaberWorkbench::AssemblyMode;
    give("g_w_sbrcrstl14", 1);
    ASSERT_FALSE(_bench->openNew(Item::kLightsaberItemType));
    for (const std::string component : kConventional) {
        ASSERT_FALSE(_bench->choose(component)) << component;
    }
    ASSERT_FALSE(_bench->chooseCrystal("g_w_sbrcrstl14"));
    ASSERT_FALSE(_bench->install(pieceOf("g_w_sbrcrstl14", Where::Pad)));
    const float full = _bench->assemblyDuration(Mode::Full);
    ASSERT_GT(full, 0.0f);

    // when: construction begins and runs half way, then is stopped
    ASSERT_FALSE(_bench->beginConstruction(Mode::Full));
    const bool began = _bench->assembling();
    ASSERT_FALSE(_bench->advanceAssembly(full * 0.5f));
    const auto halfWay = carriedLightsaber();
    const int crystalHalfWay = carried("g_w_sbrcrstl14");
    _bench->stopAssembly();

    // then: nothing was taken or made, and the bench is as it was
    EXPECT_TRUE(began);
    EXPECT_EQ(nullptr, halfWay);
    EXPECT_EQ(1, crystalHalfWay);
    EXPECT_FALSE(_bench->assembling());
    EXPECT_EQ(nullptr, carriedLightsaber());
    EXPECT_EQ(1, carried("g_w_sbrcrstl14"));
    EXPECT_EQ(LightsaberWorkbench::Stage::New, _bench->stage());
    for (const std::string component : kConventional) {
        EXPECT_EQ(2, _bench->ledger().count(component)) << component;
    }

    // when: it begins again, short, and runs to its end and past it
    ASSERT_FALSE(_bench->beginConstruction(Mode::Short));
    ASSERT_FALSE(_bench->advanceAssembly(_bench->assemblyDuration(Mode::Short) + 0.1f));
    ASSERT_FALSE(_bench->advanceAssembly(1.0f));

    // then: one lightsaber, made once; the crystal and one of each component taken once
    int built = 0;
    for (const auto &item : _leader->items()) {
        built += item->lightsaberConstruction() ? 1 : 0;
    }
    EXPECT_EQ(1, built);
    EXPECT_EQ(0, carried("g_w_sbrcrstl14"));
    for (const std::string component : kConventional) {
        EXPECT_EQ(1, _bench->ledger().count(component)) << component;
    }
    EXPECT_EQ(LightsaberWorkbench::Stage::Complete, _bench->stage());
    EXPECT_FALSE(_bench->assembling());
}

TEST_F(LightsaberWorkbenchTest, closing_the_bench_while_assembling_builds_nothing) {
    // given: a construction under way
    give("g_w_sbrcrstl14", 1);
    ASSERT_FALSE(_bench->openNew(Item::kLightsaberItemType));
    for (const std::string component : kConventional) {
        ASSERT_FALSE(_bench->choose(component)) << component;
    }
    ASSERT_FALSE(_bench->chooseCrystal("g_w_sbrcrstl14"));
    ASSERT_FALSE(_bench->install(pieceOf("g_w_sbrcrstl14", Where::Pad)));
    ASSERT_FALSE(_bench->beginConstruction(LightsaberWorkbench::AssemblyMode::Full));
    ASSERT_FALSE(_bench->advanceAssembly(1.0f));

    // when: the bench is closed
    _bench->close();

    // then: nothing was built or taken
    EXPECT_FALSE(_bench->isOpen());
    EXPECT_EQ(nullptr, carriedLightsaber());
    EXPECT_EQ(1, carried("g_w_sbrcrstl14"));
}

TEST_F(LightsaberWorkbenchTest, skipping_the_assembly_makes_the_lightsaber_watching_it_would) {
    // given: two crystals, and the same design prepared twice
    using Mode = LightsaberWorkbench::AssemblyMode;
    give("g_w_sbrcrstl14", 2);
    auto prepare = [this]() {
        ASSERT_FALSE(_bench->openNew(Item::kLightsaberItemType));
        for (const std::string component : {"lsp_emt_s", "lsp_chm_s2", "lsp_bdy_s", "lsp_pml_s2"}) {
            ASSERT_FALSE(_bench->choose(component)) << component;
        }
        ASSERT_FALSE(_bench->chooseCrystal("g_w_sbrcrstl14"));
        ASSERT_FALSE(_bench->install(pieceOf("g_w_sbrcrstl14", Where::Pad)));
    };

    // when: one is watched to its end, the other skipped at once, and a third skipped part way
    prepare();
    ASSERT_FALSE(_bench->beginConstruction(Mode::Full));
    ASSERT_FALSE(_bench->advanceAssembly(_bench->assemblyDuration(Mode::Full)));
    const auto watched = carriedLightsaber();
    _bench->finish();
    prepare();
    ASSERT_FALSE(_bench->beginConstruction(Mode::Skip));
    std::shared_ptr<Item> skipped;
    for (const auto &item : _leader->items()) {
        if (item->lightsaberConstruction() && item != watched) {
            skipped = item;
        }
    }

    // then: the same lightsaber, twice over, each its own
    ASSERT_TRUE(watched);
    ASSERT_TRUE(skipped);
    EXPECT_EQ(componentsOf(*watched), componentsOf(*skipped));
    EXPECT_EQ(watched->lightsaberConstruction()->crystal, skipped->lightsaberConstruction()->crystal);
    EXPECT_NE(watched->lightsaberConstruction()->identity, skipped->lightsaberConstruction()->identity);
    EXPECT_FALSE(_bench->assembling());
}

TEST_F(LightsaberWorkbenchTest, a_change_assembled_keeps_the_lightsaber_and_its_parts_until_it_ends) {
    // given: a lightsaber built, its pommel replaced by choice
    give("g_w_sbrcrstl14", 1);
    ASSERT_FALSE(_bench->openNew(Item::kLightsaberItemType));
    for (const std::string component : kConventional) {
        ASSERT_FALSE(_bench->choose(component)) << component;
    }
    ASSERT_FALSE(_bench->chooseCrystal("g_w_sbrcrstl14"));
    ASSERT_FALSE(_bench->install(pieceOf("g_w_sbrcrstl14", Where::Pad)));
    ASSERT_FALSE(_bench->beginConstruction(LightsaberWorkbench::AssemblyMode::Skip));
    auto lightsaber = carriedLightsaber();
    ASSERT_TRUE(lightsaber);
    const auto identity = lightsaber->lightsaberConstruction()->identity;
    _bench->continueModifying();
    ASSERT_FALSE(_bench->choose("lsp_pml_s2"));

    // when: the change is assembled, half way, then to its end
    ASSERT_FALSE(_bench->beginConstruction());
    ASSERT_FALSE(_bench->advanceAssembly(0.1f));
    const auto halfWay = componentsOf(*lightsaber);
    ASSERT_FALSE(_bench->advanceAssembly(100.0f));

    // then: the lightsaber was as built until the end, and the same lightsaber after it
    EXPECT_EQ(kConventional, halfWay);
    EXPECT_EQ(std::vector<std::string>({"lsp_emt_s", "lsp_chm_s", "lsp_bdy_s", "lsp_pml_s2"}), componentsOf(*lightsaber));
    EXPECT_EQ(identity, lightsaber->lightsaberConstruction()->identity);
    EXPECT_EQ(1, _bench->ledger().count("lsp_pml_s2"));
    EXPECT_EQ(2, _bench->ledger().count("lsp_pml_s"));
}

TEST_F(LightsaberWorkbenchTest, candidates_on_the_mat_are_used_at_will_and_only_the_chosen_parts_are_taken) {
    // given: a new lightsaber prepared, room for two candidates, a pommel and a chamber brought out to compare
    give("g_w_sbrcrstl14", 1);
    _bench->tuning().maxStaged = 2;
    ASSERT_FALSE(_bench->openNew(Item::kLightsaberItemType));
    for (const std::string component : kConventional) {
        ASSERT_FALSE(_bench->choose(component)) << component;
    }
    ASSERT_FALSE(_bench->stage("lsp_pml_s2"));
    ASSERT_FALSE(_bench->stage("lsp_chm_s2"));
    const auto third = _bench->stage("lsp_emt_t");
    const auto partsBefore = _bench->layout().parts();

    // when: the candidate pommel is used, as a click on it does
    ASSERT_FALSE(_bench->install(pieceOf("lsp_pml_s2", Where::Tray)));

    // then: the design has it at once, and the pommel it replaced stays on the mat, a candidate in its turn
    EXPECT_TRUE(third.has_value());
    EXPECT_EQ("lsp_pml_s", partsBefore.back());
    EXPECT_EQ("lsp_pml_s2", _bench->layout().parts().back());
    const int replaced = pieceOf("lsp_pml_s", Where::Tray);
    ASSERT_NE(0, replaced);
    EXPECT_FALSE(_bench->piece(replaced)->fromLightsaber);
    EXPECT_EQ(2, piecesAt(Where::Tray));
    EXPECT_EQ(2, _bench->ledger().count("lsp_pml_s"));
    EXPECT_EQ(2, _bench->ledger().count("lsp_pml_s2"));

    // when: the first pommel is used again, and the lightsaber is built
    ASSERT_FALSE(_bench->install(replaced));
    ASSERT_FALSE(_bench->chooseCrystal("g_w_sbrcrstl14"));
    ASSERT_FALSE(_bench->install(pieceOf("g_w_sbrcrstl14", Where::Pad)));
    ASSERT_FALSE(_bench->beginConstruction(LightsaberWorkbench::AssemblyMode::Skip));

    // then: only the chosen parts were taken; the candidates are storage's still
    ASSERT_NE(nullptr, carriedLightsaber());
    for (const std::string component : kConventional) {
        EXPECT_EQ(1, _bench->ledger().count(component)) << component;
    }
    EXPECT_EQ(2, _bench->ledger().count("lsp_pml_s2"));
    EXPECT_EQ(2, _bench->ledger().count("lsp_chm_s2"));

    // when: the bench is left
    _bench->finish();

    // then: nothing more changed hands
    EXPECT_EQ(2, _bench->ledger().count("lsp_pml_s2"));
    EXPECT_EQ(2, _bench->ledger().count("lsp_chm_s2"));
    EXPECT_EQ(1, _bench->ledger().count("lsp_pml_s"));
}

TEST_F(LightsaberWorkbenchTest, a_new_lightsaber_is_assembled_in_full_and_a_change_to_a_built_one_in_short) {
    // given: a new lightsaber prepared, with a candidate left on the mat
    using Mode = LightsaberWorkbench::AssemblyMode;
    give("g_w_sbrcrstl14", 1);
    ASSERT_FALSE(_bench->openNew(Item::kLightsaberItemType));
    for (const std::string component : kConventional) {
        ASSERT_FALSE(_bench->choose(component)) << component;
    }
    ASSERT_FALSE(_bench->stage("lsp_pml_s2"));
    ASSERT_FALSE(_bench->chooseCrystal("g_w_sbrcrstl14"));
    ASSERT_FALSE(_bench->install(pieceOf("g_w_sbrcrstl14", Where::Pad)));

    // when: its assembly is timed, in full and short
    const auto full = _bench->assemblyTimes(Mode::Full);
    const auto quick = _bench->assemblyTimes(Mode::Short);

    const auto ceremony = _bench->assemblyTimes(Mode::Ceremonial);

    // then: an ordinary assembly's steps follow one another over six to eight seconds, each move
    // with its still; with ceremony, the same steps over twelve to sixteen; short, the same, quicker
    EXPECT_FALSE(full.abbreviated);
    EXPECT_GE(full.end, 6.0f);
    EXPECT_LE(full.end, 8.0f);
    EXPECT_FALSE(ceremony.abbreviated);
    EXPECT_GE(ceremony.end, 12.0f);
    EXPECT_LE(ceremony.end, 16.0f);
    for (const auto *times : {&full, &ceremony}) {
        EXPECT_LT(0.0f, times->lift);
        EXPECT_LT(times->lift, times->present);
        EXPECT_LT(times->present, times->open);
        EXPECT_LT(times->open, times->opened);
        EXPECT_LT(times->opened, times->mechanism);
        EXPECT_LT(times->mechanism, times->aligned);
        EXPECT_LT(times->aligned, times->crystals);
        EXPECT_LT(times->crystals + times->crystalLasts, times->insert);
        EXPECT_LT(times->insert, times->onAxis);
        EXPECT_LT(times->onAxis, times->slide);
        EXPECT_LT(times->slide, times->close);
        EXPECT_LT(times->close, times->closed);
        EXPECT_LT(times->closed, times->emitter);
        EXPECT_LT(times->emitter, times->emitterIn);
        EXPECT_LE(times->emitterIn, times->hold);
        EXPECT_LT(times->hold, times->settle);
        EXPECT_LT(times->settle, times->end);
    }
    EXPECT_EQ(1, full.crystalCount);
    EXPECT_FALSE(quick.abbreviated);
    EXPECT_NEAR(full.end * _bench->tuning().assemblyShortScale, quick.end, 1e-3f);
    EXPECT_FLOAT_EQ(full.end, _bench->assemblyDuration(Mode::Full));
    EXPECT_FLOAT_EQ(0.0f, _bench->assemblyDuration(Mode::Skip));

    // when: it is built, watched to its end
    ASSERT_FALSE(_bench->beginConstruction(Mode::Full));
    ASSERT_FALSE(_bench->advanceAssembly(full.end - 0.01f));
    const bool stillAssembling = _bench->assembling();
    const auto beforeEnd = carriedLightsaber();
    ASSERT_FALSE(_bench->advanceAssembly(0.02f));

    // then: it is made at the end and not before; the candidate is on the mat still, storage's still
    EXPECT_TRUE(stillAssembling);
    EXPECT_EQ(nullptr, beforeEnd);
    ASSERT_NE(nullptr, carriedLightsaber());
    const int compared = pieceOf("lsp_pml_s2", Where::Tray);
    ASSERT_NE(0, compared);
    EXPECT_FALSE(_bench->piece(compared)->fromLightsaber);
    EXPECT_EQ(2, _bench->ledger().count("lsp_pml_s2"));
    EXPECT_EQ(1, _bench->ledger().count("lsp_pml_s"));

    // when: it is changed by using the candidate, and the change is timed
    _bench->continueModifying();
    ASSERT_FALSE(_bench->install(compared));
    const auto change = _bench->assemblyTimes(Mode::Short);

    // then: the change is its own short sequence, two to four seconds: it rises, opens, exchanges, closes, is set down
    EXPECT_TRUE(change.abbreviated);
    EXPECT_GE(change.end, 2.0f);
    EXPECT_LE(change.end, 4.0f);
    EXPECT_LT(0.0f, change.open);
    EXPECT_LT(change.open, change.exchange);
    EXPECT_LT(change.exchange, change.close);
    EXPECT_LT(change.close, change.settle);
    EXPECT_LT(change.settle, change.end);
    EXPECT_FALSE(_bench->assemblyTimes(Mode::Full).abbreviated);

    // when: the change is assembled to its end
    ASSERT_FALSE(_bench->beginConstruction());
    ASSERT_FALSE(_bench->advanceAssembly(change.end - 0.01f));
    const auto partsBeforeEnd = componentsOf(*carriedLightsaber());
    ASSERT_FALSE(_bench->advanceAssembly(0.02f));

    // then: the pommel changed hands at the end, once; the one replaced is storage's again
    EXPECT_EQ(kConventional, partsBeforeEnd);
    EXPECT_EQ("lsp_pml_s2", componentsOf(*carriedLightsaber()).back());
    EXPECT_EQ(1, _bench->ledger().count("lsp_pml_s2"));
    EXPECT_EQ(2, _bench->ledger().count("lsp_pml_s"));
    EXPECT_FALSE(_bench->assembling());
}

TEST_F(LightsaberWorkbenchTest, parts_switch_between_the_mat_and_the_fixture_and_nothing_changes_hands_until_built) {
    // given: a lightsaber built, then two pommels brought out to its mat
    give("g_w_sbrcrstl14", 1);
    ASSERT_FALSE(_bench->openNew(Item::kLightsaberItemType));
    for (const std::string component : kConventional) {
        ASSERT_FALSE(_bench->choose(component)) << component;
    }
    ASSERT_FALSE(_bench->chooseCrystal("g_w_sbrcrstl14"));
    ASSERT_FALSE(_bench->install(pieceOf("g_w_sbrcrstl14", Where::Pad)));
    ASSERT_FALSE(_bench->beginConstruction(LightsaberWorkbench::AssemblyMode::Skip));
    auto lightsaber = carriedLightsaber();
    ASSERT_TRUE(lightsaber);
    const auto identity = lightsaber->lightsaberConstruction()->identity;
    _bench->continueModifying();
    ASSERT_FALSE(_bench->stage("lsp_pml_s2"));

    // when: the candidate is assigned, as a click on it does
    ASSERT_FALSE(_bench->install(pieceOf("lsp_pml_s2", Where::Tray)));

    // then: it is on the fixture, the lightsaber's own pommel on the mat, still its own; the item is as built
    const int own = pieceOf("lsp_pml_s", Where::Tray);
    ASSERT_NE(0, own);
    EXPECT_TRUE(_bench->piece(own)->fromLightsaber);
    EXPECT_NE(0, pieceOf("lsp_pml_s2", Where::Place));
    EXPECT_EQ(LightsaberWorkbench::Stage::Pending, _bench->stage());
    EXPECT_EQ(kConventional, componentsOf(*lightsaber));
    EXPECT_EQ(1, _bench->ledger().count("lsp_pml_s"));
    EXPECT_EQ(2, _bench->ledger().count("lsp_pml_s2"));

    // when: its own pommel is assigned again, as a click on it does
    ASSERT_FALSE(_bench->install(own));

    // then: the lightsaber is as built, nothing pending, the candidate back on the mat
    EXPECT_EQ(LightsaberWorkbench::Stage::Built, _bench->stage());
    EXPECT_NE(0, pieceOf("lsp_pml_s2", Where::Tray));

    // when: the candidate is assigned once more and the changes discarded
    ASSERT_FALSE(_bench->install(pieceOf("lsp_pml_s2", Where::Tray)));
    ASSERT_FALSE(_bench->discardChanges());

    // then: the lightsaber is as built, and the candidate is on the mat still, storage's still
    EXPECT_EQ(LightsaberWorkbench::Stage::Built, _bench->stage());
    EXPECT_EQ(kConventional, componentsOf(*lightsaber));
    EXPECT_NE(0, pieceOf("lsp_pml_s2", Where::Tray));
    EXPECT_EQ(2, _bench->ledger().count("lsp_pml_s2"));

    // when: it is assigned and built
    ASSERT_FALSE(_bench->install(pieceOf("lsp_pml_s2", Where::Tray)));
    ASSERT_FALSE(_bench->beginConstruction(LightsaberWorkbench::AssemblyMode::Skip));

    // then: the same lightsaber has it; the pommel it had is storage's, and lies on the mat to compare
    EXPECT_EQ(identity, lightsaber->lightsaberConstruction()->identity);
    EXPECT_EQ("lsp_pml_s2", componentsOf(*lightsaber).back());
    EXPECT_EQ(1, _bench->ledger().count("lsp_pml_s2"));
    EXPECT_EQ(2, _bench->ledger().count("lsp_pml_s"));
    const int setAside = pieceOf("lsp_pml_s", Where::Tray);
    ASSERT_NE(0, setAside);
    EXPECT_FALSE(_bench->piece(setAside)->fromLightsaber);
}

TEST_F(LightsaberWorkbenchTest, a_new_design_is_shown_before_its_crystal_is_chosen) {
    // given: a new lightsaber with only its emitter chosen, no crystal
    ASSERT_FALSE(_bench->openNew(Item::kLightsaberItemType));
    ASSERT_FALSE(_bench->choose("lsp_emt_s"));

    // when: it is previewed as the work would make it, and as a design
    const auto work = _bench->layout().preview();
    const auto design = _bench->layout().designPreview();

    // then: the work shows nothing without a crystal; the design shows the hilt in some colour
    EXPECT_EQ(nullptr, work);
    ASSERT_NE(nullptr, design);
    ASSERT_TRUE(design->lightsaberConstruction());
    EXPECT_EQ(1u, design->lightsaberConstruction()->parts.size());
}

TEST_F(LightsaberWorkTest, a_built_lightsabers_icon_follows_its_crystal_through_a_change) {
    // given: a lightsaber built around a blue crystal, its icons asked of the texture provider
    auto &textures = _engine.resourceModule().textures();
    EXPECT_CALL(textures, get(_, _)).Times(AnyNumber());
    EXPECT_CALL(textures, get(std::string("iw_lghtsbr_001"), _)).Times(AnyNumber());
    auto lightsaber = built();
    ASSERT_TRUE(lightsaber);
    EXPECT_EQ(1, lightsaber->modelVariation());

    // when: its crystal is changed to the red one, then expect the red icon to be taken
    EXPECT_CALL(textures, get(std::string("iw_lghtsbr_002"), _)).Times(testing::AtLeast(1));
    auto red = crystals("g_w_sbrcrstl18", 1);
    LightsaberWork work(*_game, *_inventory, _unlimited, lightsaber);
    work.setCrystal(red);
    ASSERT_TRUE(work.commit());

    // then: the same weapon, with the red colour's variation saved for its look
    EXPECT_EQ(2, lightsaber->modelVariation());
    EXPECT_EQ("g_w_sbrcrstl18", lightsaber->lightsaberConstruction()->crystal);
}

TEST_F(LightsaberWorkbenchTest, the_parts_chest_shows_one_kind_at_a_time_or_what_fits_an_empty_place_a_page_at_a_time) {
    // given: a new lightsaber with only its chamber in, an S; a drawer of two compartments
    ASSERT_FALSE(_bench->openNew(Item::kLightsaberItemType));
    EXPECT_FALSE(put("lsp_chm_s"));
    _bench->tuning().drawerColumns = 2;
    _bench->tuning().drawerRows = 1;

    // when: the chest is opened on nothing named, then on the activators and paged, then from the
    // empty emitter place, then shut and opened again on nothing named
    _bench->openChest();
    const auto first = _bench->chestContents();
    const auto firstKind = _bench->chestCategory();
    _bench->openChest("activator");
    const auto activators = _bench->chestContents();
    const auto firstPage = _bench->drawerPage();
    _bench->turnDrawerPage(1);
    const auto secondPage = _bench->drawerPage();
    _bench->openChest("emitter", 0);
    const auto fits = _bench->chestContents();
    const int fitsPlace = _bench->chestFits();
    _bench->closeChest();
    const auto shut = _bench->chestContents();
    _bench->openChest();
    const auto again = _bench->chestCategory();
    _bench->openChest(LightsaberWorkbench::kChestEveryKind);
    const auto pages = _bench->chestPages();

    // then: one kind at a time, the first kind the first time
    EXPECT_EQ("emitter", firstKind);
    EXPECT_EQ(std::vector<std::string>({"lsp_emt_s", "lsp_emt_t"}), first);
    ASSERT_GT(activators.size(), 3u);
    EXPECT_TRUE(std::all_of(activators.begin(), activators.end(), [this](const std::string &component) { return _bench->layout().categoryOf(component) == "activator"; }));
    // its pages go through that kind only
    EXPECT_EQ(std::vector<std::string>(activators.begin(), activators.begin() + 2), firstPage);
    EXPECT_EQ(std::vector<std::string>(activators.begin() + 2, activators.begin() + 4), secondPage);
    // from the empty place: of its kind only what joins the chamber as it is (no sizes: no transition can be made)
    EXPECT_EQ(std::vector<std::string>({"lsp_emt_s"}), fits);
    EXPECT_EQ(0, fitsPlace);
    EXPECT_TRUE(shut.empty());
    // opened again, on the kind it showed last
    EXPECT_EQ("emitter", again);
    // every kind: each kind's own pages, one after another, none of two kinds
    ASSERT_GE(pages.size(), 2u);
    EXPECT_EQ(std::vector<std::string>({"lsp_emt_s", "lsp_emt_t"}), pages[0]);
    EXPECT_EQ(std::vector<std::string>({"lsp_chm_s", "lsp_chm_s2"}), pages[1]);
    for (const auto &page : pages) {
        EXPECT_TRUE(std::all_of(page.begin(), page.end(), [this, &page](const std::string &component) {
            return _bench->layout().categoryOf(component) == _bench->layout().categoryOf(page.front());
        }));
    }
}

TEST_F(LightsaberWorkbenchTest, stepping_through_a_kind_puts_each_part_on_the_hilt_in_turn_and_wraps_round_taking_nothing_from_storage) {
    // given: a new lightsaber with its chamber in, the case open on the emitters
    ASSERT_FALSE(_bench->openNew(Item::kLightsaberItemType));
    EXPECT_FALSE(put("lsp_chm_s"));
    _bench->openChest("emitter");
    const auto emitters = _bench->chestContents();
    ASSERT_EQ(2u, emitters.size());

    // when: stepping on twice, and back once
    _bench->tuning().rejectMisfits = false;
    const auto first = _bench->stepPart(1);
    const auto afterFirst = _bench->layout().parts()[0];
    const auto second = _bench->stepPart(1);
    const auto afterSecond = _bench->layout().parts()[0];
    const auto back = _bench->stepPart(-1);
    const auto afterBack = _bench->layout().parts()[0];

    // then: each in turn, round from the end; the case still open; nothing built, so nothing taken
    EXPECT_FALSE(first);
    EXPECT_EQ(emitters[0], afterFirst);
    EXPECT_FALSE(second);
    EXPECT_EQ(emitters[1], afterSecond);
    EXPECT_FALSE(back);
    EXPECT_EQ(emitters[0], afterBack);
    EXPECT_TRUE(_bench->chestOpen());
    EXPECT_FALSE(_bench->layout().lightsaber());
    // activators are not stepped through: they are put on one by one
    _bench->openChest("activator");
    EXPECT_TRUE(_bench->stepPart(1));
}

TEST_F(LightsaberWorkbenchTest, the_step_keys_open_a_shut_case_first_then_step_the_part_and_the_kind_keys_go_round_the_kinds) {
    // 2026-12-02 (the user): A/D or Left/Right step the part; Q/E the kind; the case opens if it was shut
    // given: a new lightsaber with its chamber in, the case shown once on the emitters and shut again
    ASSERT_FALSE(_bench->openNew(Item::kLightsaberItemType));
    EXPECT_FALSE(put("lsp_chm_s"));
    _bench->openChest("emitter");
    const auto emitters = _bench->chestContents();
    ASSERT_EQ(2u, emitters.size());
    _bench->stepBack();
    ASSERT_FALSE(_bench->chestOpen());
    _bench->tuning().rejectMisfits = false;

    // when: a step key with the case shut, then again
    const auto opened = _bench->stepPartByKey(1);
    const bool openAfterFirst = _bench->chestOpen();
    const auto partAfterFirst = _bench->layout().parts()[0];
    const auto stepped = _bench->stepPartByKey(1);

    // then: the first only opens the case, on the kind it last showed; the second steps the part
    EXPECT_FALSE(opened);
    EXPECT_TRUE(openAfterFirst);
    EXPECT_TRUE(partAfterFirst.empty());
    EXPECT_FALSE(stepped);
    EXPECT_EQ(emitters[0], _bench->layout().parts()[0]);

    // and the kind keys: forward, back to where it was, and back past the first round to the last
    const auto kinds = _bench->drawerCategories();
    ASSERT_GE(kinds.size(), 2u);
    const auto start = std::find(kinds.begin(), kinds.end(), std::string("emitter")) - kinds.begin();
    _bench->stepKind(1);
    EXPECT_EQ(kinds[(start + 1) % kinds.size()], _bench->chestCategory());
    _bench->stepKind(-1);
    EXPECT_EQ("emitter", _bench->chestCategory());
    _bench->openChest(kinds[0]);
    _bench->stepKind(-1);
    EXPECT_TRUE(_bench->chestOpen());
    EXPECT_EQ(kinds.back(), _bench->chestCategory());
}

TEST_F(LightsaberWorkbenchTest, the_production_layout_gathers_the_workspace_behind_the_station_and_fits_its_views_and_another_layout_puts_it_back) {
    // V7D (2026-11-30): c3k lays the manuscript, the holocron and the internals' cloth behind the
    // station, where the table was empty, the strip light on the kerb between; the default and the
    // internals views are fitted to the screen. Every other layout keeps the bench's own views and anchors.
    ASSERT_FALSE(_bench->applyLayout("c3k"));
    const auto &tuning = _bench->tuning();
    EXPECT_TRUE(tuning.benchFit);
    EXPECT_TRUE(tuning.internalsFit);
    // the station's back edge is 0.1 m behind the fixture's line; the kerb's light lies between it and the rest
    const float stationBack = tuning.fixtureOrigin.y + 0.19f;
    EXPECT_GT(tuning.lampAt.y, stationBack);
    for (const glm::vec3 &behind : {tuning.bookAt, tuning.holocronAt, tuning.crystalPad}) {
        EXPECT_GT(behind.y, tuning.lampAt.y);
    }
    // the view is turned, so that the hilt lies aslant
    EXPECT_NE(0.0f, tuning.views[LightsaberWorkbench::kBench].yaw);

    ASSERT_FALSE(_bench->applyLayout("v6"));
    const LightsaberWorkbench::Tuning defaults;
    EXPECT_FALSE(_bench->tuning().benchFit);
    EXPECT_FALSE(_bench->tuning().internalsFit);
    EXPECT_EQ(defaults.bookAt, _bench->tuning().bookAt);
    EXPECT_EQ(defaults.views[LightsaberWorkbench::kBench].yaw, _bench->tuning().views[LightsaberWorkbench::kBench].yaw);
    EXPECT_EQ(0.0f, _bench->tuning().roomDim);
}

// V7E (2026-11-30): the presentation. Every field of the presentation's sections, by name, from a tuning.
static std::map<std::string, float> presentationValues(LightsaberWorkbench::Tuning tuning) {
    std::map<std::string, float> values;
    for (const auto &field : LightsaberWorkbench::tuningFields(tuning)) {
        for (const auto &[section, names] : LightsaberWorkbench::presentationSections()) {
            if (std::find(names.begin(), names.end(), field.name) != names.end()) {
                values[field.name] = field.number ? *field.number : field.count ? static_cast<float>(*field.count) : (*field.flag ? 1.0f : 0.0f);
            }
        }
    }
    return values;
}

TEST_F(LightsaberWorkbenchTest, the_presentation_resets_exactly_to_the_v7d_baseline_whatever_was_arranged) {
    _bench->applyLayout("c3k");
    const auto baseline = presentationValues(_bench->tuning());
    _bench->placeObject(LightsaberWorkbench::kPresentStation, glm::vec3(0.2f, 0.1f, 0.0f));
    _bench->placeObject(LightsaberWorkbench::kPresentManuscript, glm::vec3(-0.5f, 0.4f, 0.03f));
    _bench->turnObject(LightsaberWorkbench::kPresentHolocron, 70.0f);
    _bench->tuning().roomDim = 0.1f;
    _bench->tuning().views[LightsaberWorkbench::kBench].yaw = -40.0f;
    _bench->presentation().dress[LightsaberWorkbench::kPresentTaskLight].scale = glm::vec3(0.6f, 1.0f, 1.0f);
    _bench->presentation().lights["lsp_en2_lamp/tasklight"].multiplier = 0.2f;
    ASSERT_NE(baseline, presentationValues(_bench->tuning()));

    _bench->resetPresentation();

    EXPECT_EQ(baseline, presentationValues(_bench->tuning()));
    EXPECT_TRUE(_bench->presentation().lights.empty());
    EXPECT_EQ(glm::vec3(1.0f), _bench->presentation().dress[LightsaberWorkbench::kPresentTaskLight].scale);
    EXPECT_EQ(glm::vec3(0.0f), _bench->presentation().stationOffset);
}

TEST_F(LightsaberWorkbenchTest, moving_an_object_moves_what_depends_on_it_and_nothing_else) {
    _bench->applyLayout("c3k");
    const auto before = _bench->tuning();
    // the station: the fixture (the hilt, its construction anchors) and the channel go with it
    _bench->placeObject(LightsaberWorkbench::kPresentStation, glm::vec3(before.fixtureOrigin.x + 0.1f, before.fixtureOrigin.y - 0.05f, 0.0f));
    EXPECT_NEAR(before.fixtureOrigin.x + 0.1f, _bench->tuning().fixtureOrigin.x, 1e-5f);
    EXPECT_NEAR(before.chestPosition.x + 0.1f, _bench->tuning().chestPosition.x, 1e-5f);
    EXPECT_NEAR(before.chestPosition.y - 0.05f, _bench->tuning().chestPosition.y, 1e-5f);
    EXPECT_EQ(before.coverAt, _bench->tuning().coverAt);
    EXPECT_EQ(before.fixtureOrigin.z, _bench->tuning().fixtureOrigin.z);
    EXPECT_EQ(before.crystalPad, _bench->tuning().crystalPad);

    // the fixture alone: the station's model and the channel's cover stay where they are
    const auto moved = _bench->tuning();
    const glm::vec3 stationAt = moved.fixtureOrigin + _bench->presentation().stationOffset;
    const glm::vec3 coverAt = moved.fixtureOrigin + moved.coverAt;
    _bench->placeObject(LightsaberWorkbench::kPresentFixture, moved.fixtureOrigin + glm::vec3(0.03f, 0.02f, 0.01f));
    EXPECT_NEAR(moved.fixtureOrigin.z + 0.01f, _bench->tuning().fixtureOrigin.z, 1e-5f);
    const glm::vec3 stationNow = _bench->tuning().fixtureOrigin + _bench->presentation().stationOffset;
    const glm::vec3 coverNow = _bench->tuning().fixtureOrigin + _bench->tuning().coverAt;
    EXPECT_NEAR(stationAt.x, stationNow.x, 1e-5f);
    EXPECT_NEAR(stationAt.y, stationNow.y, 1e-5f);
    EXPECT_NEAR(coverAt.x, coverNow.x, 1e-5f);
    EXPECT_NEAR(coverAt.y, coverNow.y, 1e-5f);
    EXPECT_EQ(moved.chestPosition, _bench->tuning().chestPosition);

    // the channel: its tray and its cover together
    const auto again = _bench->tuning();
    _bench->placeObject(LightsaberWorkbench::kPresentChannel, glm::vec3(again.chestPosition.x - 0.04f, again.chestPosition.y, 0.0f));
    EXPECT_NEAR(again.chestPosition.x - 0.04f, _bench->tuning().chestPosition.x, 1e-5f);
    EXPECT_NEAR(again.coverAt.x - 0.04f, _bench->tuning().coverAt.x, 1e-5f);
    EXPECT_EQ(again.fixtureOrigin, _bench->tuning().fixtureOrigin);

    // the cloth: the internals' anchor itself
    _bench->placeObject(LightsaberWorkbench::kPresentCloth, glm::vec3(0.4f, 0.2f, 0.0f));
    EXPECT_EQ(0.4f, _bench->tuning().crystalPad.x);
    EXPECT_EQ(0.2f, _bench->tuning().crystalPad.y);
    EXPECT_EQ(again.crystalPad.z, _bench->tuning().crystalPad.z);
}

TEST_F(LightsaberWorkbenchTest, a_presentation_document_reloads_what_was_kept_over_the_baseline) {
    _bench->applyLayout("c3k");
    _bench->placeObject(LightsaberWorkbench::kPresentCloth, glm::vec3(0.31f, 0.4f, 0.0f));
    _bench->placeObject(LightsaberWorkbench::kPresentManuscript, glm::vec3(-0.3f, 0.35f, 0.012f));
    _bench->turnObject(LightsaberWorkbench::kPresentTaskLight, 12.0f);
    _bench->tuning().benchFit = false;
    _bench->tuning().views[LightsaberWorkbench::kBench].distance = 1.25f;
    _bench->tuning().roomDimColor = glm::vec3(0.1f, 0.05f, 0.02f);
    auto &presentation = _bench->presentation();
    presentation.dress[LightsaberWorkbench::kPresentHolocron].visible = false;
    presentation.dress[LightsaberWorkbench::kPresentTable].variant = 0;
    presentation.lensShift[LightsaberWorkbench::kBench] = glm::vec2(0.1f, -0.05f);
    presentation.shadowIntensity = 0.5f;
    presentation.taskLightFollows = false;
    presentation.taskLightAt = glm::vec4(0.1f, 0.2f, 0.0f, 5.0f);
    presentation.lights["lsp_en2_station/stkey"] = LightsaberWorkbench::LightSetting {false, 0.4f, glm::vec3(1.0f, 0.5f, 0.25f), 2.5f, glm::vec3(0.0f, 0.1f, 0.0f)};
    const auto values = presentationValues(_bench->tuning());
    const std::string document = _bench->presentationDocument("trial");
    EXPECT_NE(std::string::npos, document.find("\"format\": \"reone-lightsaber-presentation\""));

    _bench->resetPresentation();
    std::vector<std::string> notes;
    ASSERT_FALSE(_bench->applyPresentationDocument(document, notes));

    EXPECT_TRUE(notes.empty());
    const auto reloaded = presentationValues(_bench->tuning());
    ASSERT_EQ(values.size(), reloaded.size());
    for (const auto &[name, value] : values) {
        EXPECT_NEAR(value, reloaded.at(name), 1e-4f) << name;
    }
    const auto &now = _bench->presentation();
    EXPECT_FALSE(now.dress[LightsaberWorkbench::kPresentHolocron].visible);
    EXPECT_EQ(0, now.dress[LightsaberWorkbench::kPresentTable].variant);
    EXPECT_NEAR(0.012f, now.dress[LightsaberWorkbench::kPresentManuscript].lift, 1e-5f);
    EXPECT_NEAR(12.0f, now.dress[LightsaberWorkbench::kPresentTaskLight].yaw, 1e-4f);
    EXPECT_NEAR(0.1f, now.lensShift[LightsaberWorkbench::kBench].x, 1e-5f);
    EXPECT_NEAR(0.5f, now.shadowIntensity, 1e-5f);
    EXPECT_FALSE(now.taskLightFollows);
    EXPECT_NEAR(5.0f, now.taskLightAt.w, 1e-5f);
    ASSERT_EQ(1u, now.lights.count("lsp_en2_station/stkey"));
    const auto &light = now.lights.at("lsp_en2_station/stkey");
    EXPECT_FALSE(light.enabled);
    EXPECT_NEAR(2.5f, light.radius, 1e-5f);
    EXPECT_NEAR(0.5f, light.color.g, 1e-5f);
    EXPECT_NEAR(0.1f, light.offset.y, 1e-5f);
}

TEST_F(LightsaberWorkbenchTest, a_presentation_document_of_another_format_or_a_later_version_changes_nothing) {
    _bench->applyLayout("c3k");
    _bench->placeObject(LightsaberWorkbench::kPresentCloth, glm::vec3(0.5f, 0.5f, 0.0f));
    const auto values = presentationValues(_bench->tuning());
    std::vector<std::string> notes;

    EXPECT_TRUE(_bench->applyPresentationDocument("not json", notes));
    EXPECT_TRUE(_bench->applyPresentationDocument(R"({"format": "something else", "version": 1})", notes));
    EXPECT_TRUE(_bench->applyPresentationDocument(R"({"format": "reone-lightsaber-presentation", "version": 2})", notes));
    EXPECT_EQ(values, presentationValues(_bench->tuning()));
    EXPECT_TRUE(notes.empty());

    // known fields out of range are held at their range; unknown ones are skipped and told
    ASSERT_FALSE(_bench->applyPresentationDocument(
        R"({"format": "reone-lightsaber-presentation", "version": 1,
            "fog": {"light.roomDim": 7.0, "light.nonsense": 1.0},
            "cameras": {"view.bench.pitch": 45.0}, "objects": {"lamp of wonder": {}}})",
        notes));
    EXPECT_EQ(1.0f, _bench->tuning().roomDim);
    EXPECT_EQ(45.0f, _bench->tuning().views[LightsaberWorkbench::kBench].pitch);
    EXPECT_EQ(3u, notes.size());
    // what the document does not say is as V7D has it: the cloth is back
    _bench->resetPresentation();
    const float baselineCloth = _bench->tuning().crystalPad.x;
    EXPECT_NE(0.5f, baselineCloth);
}

TEST_F(LightsaberWorkbenchTest, the_presentation_editor_undoes_and_redoes_a_change_whole) {
    _bench->applyLayout("c3k");
    LightsaberPresentationEditor editor(*_bench);
    const auto before = _bench->tuning().crystalPad;

    editor.beginChange();
    _bench->placeObject(LightsaberWorkbench::kPresentCloth, glm::vec3(0.1f, 0.6f, 0.0f));
    _bench->placeObject(LightsaberWorkbench::kPresentCloth, glm::vec3(0.2f, 0.7f, 0.0f));
    editor.endChange();
    ASSERT_EQ(0.2f, _bench->tuning().crystalPad.x);

    ASSERT_TRUE(editor.undo());
    EXPECT_EQ(before, _bench->tuning().crystalPad);
    ASSERT_TRUE(editor.redo());
    EXPECT_EQ(0.2f, _bench->tuning().crystalPad.x);
    EXPECT_FALSE(editor.redo());
    // the editor is not rearranging until asked
    EXPECT_FALSE(editor.active());
}

TEST_F(LightsaberWorkbenchTest, an_exported_layout_tells_what_each_change_needs_for_production_and_loads_back) {
    using Production = LightsaberWorkbench::Production;
    _bench->applyLayout("c3k");
    auto needs = [this](const std::string &what) {
        std::vector<Production> found;
        for (const auto &change : _bench->productionChanges()) {
            if (change.what == what) {
                found.push_back(change.how);
            }
        }
        return found;
    };
    EXPECT_TRUE(_bench->productionChanges().empty());

    // lying on the table: the document alone
    _bench->placeObject(LightsaberWorkbench::kPresentManuscript, glm::vec3(-0.4f, 0.3f, 0.0f));
    EXPECT_EQ(std::vector<Production>({Production::Configuration}), needs("manuscript placed"));
    // the station: the table's cut, and its light map baked again
    _bench->placeObject(LightsaberWorkbench::kPresentStation, glm::vec3(0.1f, -0.09f, 0.0f));
    EXPECT_EQ(std::vector<Production>({Production::Geometry, Production::LightMap}), needs("construction station moved"));
    // the station moved whole carries the channel: not a channel change of its own
    EXPECT_TRUE(needs("component channel moved").empty());
    _bench->presentation().dress[LightsaberWorkbench::kPresentChannel].scale.x = 0.8f;
    EXPECT_EQ(std::vector<Production>({Production::Geometry}), needs("channel cover or tray size"));
    _bench->tuning().roomDim = 0.3f;
    EXPECT_EQ(std::vector<Production>({Production::Configuration}), needs("room fog"));

    const std::string document = _bench->presentationDocument("for production");
    EXPECT_NE(std::string::npos, document.find("\"production\": ["));
    EXPECT_NE(std::string::npos, document.find("\"needs\": \"light map\""));
    std::vector<std::string> notes;
    _bench->resetPresentation();
    ASSERT_FALSE(_bench->applyPresentationDocument(document, notes));
    EXPECT_TRUE(notes.empty());
    EXPECT_NEAR(0.3f, _bench->tuning().roomDim, 1e-5f);
    EXPECT_NEAR(0.1f, _bench->tuning().fixtureOrigin.x, 1e-5f);
}

TEST_F(LightsaberWorkbenchTest, the_integrated_worktable_layout_keeps_the_channel_below_its_flush_surface_and_its_own_baseline) {
    // V7F (2026-11-30): layout c3w, the integrated worktable, from the user's arrangement
    ASSERT_FALSE(_bench->applyLayout("c3w"));
    const auto tuning = _bench->tuning();
    EXPECT_EQ(4, tuning.environment);
    // the channel 0.11 in front of the fixture, its parts lying in a recess below the flush plate,
    // its cover dropping under the plate as it slides back
    EXPECT_NEAR(tuning.fixtureOrigin.y - 0.11f, tuning.chestPosition.y, 1e-5f);
    EXPECT_EQ(tuning.fixtureOrigin.x, tuning.chestPosition.x);
    EXPECT_LT(tuning.chestPosition.z + tuning.chestDrawerFloor, 0.0f);
    EXPECT_GT(tuning.coverDrop, 0.006f);
    EXPECT_NEAR(-0.11f, tuning.coverAt.y, 1e-5f);
    // the props where the user put them, the hilt among them
    EXPECT_NEAR(-0.376f, tuning.bookAt.x, 1e-5f);
    EXPECT_NEAR(32.5f, tuning.bookAt.z, 1e-5f);
    EXPECT_NEAR(0.321f, tuning.crystalPad.x, 1e-5f);
    EXPECT_TRUE(tuning.benchFit);
    EXPECT_EQ("c3w", _bench->presentationLayout());
    EXPECT_TRUE(_bench->productionChanges().empty());

    // a presentation kept here says so, and comes back over V7F
    _bench->placeObject(LightsaberWorkbench::kPresentHolocron, glm::vec3(-0.2f, 0.1f, 0.0f));
    const std::string document = _bench->presentationDocument("worktable");
    EXPECT_NE(std::string::npos, document.find("\"layout\": \"c3w\""));
    _bench->applyLayout("c3k");
    ASSERT_EQ(4.0e-3f, _bench->tuning().coverDrop);
    std::vector<std::string> notes;
    ASSERT_FALSE(_bench->applyPresentationDocument(document, notes));
    EXPECT_TRUE(notes.empty());
    EXPECT_EQ(4, _bench->tuning().environment);
    EXPECT_NEAR(-0.2f, _bench->tuning().holocronAt.x, 1e-5f);
    EXPECT_NEAR(0.008f, _bench->tuning().coverDrop, 1e-6f);

    // one that names no layout is V7D's, as the first exports were
    ASSERT_FALSE(_bench->applyPresentationDocument(R"({"format": "reone-lightsaber-presentation", "version": 1})", notes));
    EXPECT_EQ(3, _bench->tuning().environment);
    EXPECT_EQ("c3k", _bench->presentationLayout());
}

TEST_F(LightsaberWorkbenchTest, a_colour_crystal_chosen_but_not_set_is_told_apart_from_none_chosen) {
    // V7I (2026-11-30): "Chose crystal" beside "it has no crystal" read as a contradiction
    give("g_w_sbrcrstl14", 1);
    ASSERT_FALSE(_bench->openNew(Item::kLightsaberItemType));
    for (const std::string component : kConventional) {
        ASSERT_FALSE(put(component)) << component;
    }
    ASSERT_TRUE(_bench->refusalShown());
    EXPECT_EQ("no colour crystal chosen (choose one in the Internals panel)", *_bench->refusalShown());

    ASSERT_FALSE(_bench->chooseCrystal("g_w_sbrcrstl14"));
    EXPECT_EQ(std::optional<std::string>("it has no crystal"), _bench->layout().refusal());
    ASSERT_TRUE(_bench->refusalShown());
    EXPECT_NE(std::string::npos, _bench->refusalShown()->find("g_w_sbrcrstl14 is chosen but not yet set in the hilt"));
    EXPECT_NE(std::string::npos, _bench->message().find("not yet set in the hilt"));

    ASSERT_FALSE(_bench->install(pieceOf("g_w_sbrcrstl14", Where::Pad)));
    EXPECT_FALSE(_bench->refusalShown());
}

TEST_F(LightsaberWorkbenchTest, the_workspace_view_does_not_refit_as_the_hilt_changes_and_inspection_stays_above_the_bench) {
    // V7I (2026-11-30): the hub is fitted to a working length, not to the hilt on the fixture
    ASSERT_FALSE(_bench->openNew(Item::kLightsaberItemType));
    ASSERT_FALSE(_bench->applyLayout("c3h"));
    EXPECT_FLOAT_EQ(0.36f, _bench->tuning().benchFitLength);
    const auto empty = _bench->homeOf(LightsaberWorkbench::kBench);
    for (const std::string component : kConventional) {
        ASSERT_FALSE(put(component)) << component;
    }
    const auto built = _bench->homeOf(LightsaberWorkbench::kBench);
    EXPECT_FLOAT_EQ(empty.distance, built.distance);
    EXPECT_FLOAT_EQ(empty.focus.x, built.focus.x);
    EXPECT_FLOAT_EQ(empty.focus.z, built.focus.z);

    // inspected, the eye is never taken under the bench's top nor beyond reach
    _bench->tuning().cameraTime = 0.0f;
    _bench->setView(LightsaberWorkbench::kInspect);
    _bench->orbit(0.0f, -90.0f);
    _bench->zoom(-200.0f);
    const auto &view = _bench->viewNow();
    EXPECT_LE(view.distance, _bench->tuning().inspectMaxDistance + 1e-5f);
    EXPECT_GE(view.focus.z + view.distance * std::sin(glm::radians(view.pitch)), _bench->tuning().inspectEyeAbove - 1e-4f);
    _bench->zoom(200.0f);
    EXPECT_GE(_bench->viewNow().distance, _bench->tuning().inspectMinDistance - 1e-5f);
}

TEST_F(LightsaberWorkbenchTest, escape_steps_back_one_view_at_a_time_and_the_console_back_takes_the_same_step) {
    // V7I (2026-11-30): out of inspection, then the parts case, then off the selection; the console's
    // back, which once left only inspection, does as Escape does
    ASSERT_FALSE(_bench->openNew(Item::kLightsaberItemType));
    ASSERT_FALSE(_bench->applyLayout("c3h"));
    ASSERT_FALSE(put("lsp_chm_s"));
    _bench->openChest();
    ASSERT_TRUE(_bench->chestOpen());
    _bench->stepBack();
    EXPECT_FALSE(_bench->chestOpen());
    EXPECT_EQ(LightsaberWorkbench::kBench, _bench->viewName());

    _bench->runCommand({"view", "internals"});
    ASSERT_EQ(LightsaberWorkbench::kInternals, _bench->viewName());
    _bench->runCommand({"back"});
    EXPECT_EQ(LightsaberWorkbench::kBench, _bench->viewName());
}

TEST_F(LightsaberWorkbenchTest, turning_the_whole_hilt_changes_nothing_of_its_design_and_closing_turns_it_back) {
    // V7G (2026-11-30): the hilt turns about its axis as a whole; its parts, joints and fittings
    // keep their places on it, and the design is as it was
    ASSERT_FALSE(_bench->openNew(Item::kLightsaberItemType));
    ASSERT_FALSE(_bench->applyLayout("c3g"));
    EXPECT_FALSE(put("lsp_chm_s"));
    const auto components = _bench->layout().components();
    const auto described = _bench->describe();
    const auto fittings = _bench->layout().fittings().size();

    _bench->setHiltRoll(137.0f, true);
    EXPECT_FLOAT_EQ(137.0f, _bench->hiltRoll());
    EXPECT_FLOAT_EQ(137.0f, _bench->hiltRollShown());
    EXPECT_EQ(components, _bench->layout().components());
    EXPECT_EQ(fittings, _bench->layout().fittings().size());
    EXPECT_EQ(described, _bench->describe());
    // any angle, all the way round and more
    _bench->setHiltRoll(-725.0f, true);
    EXPECT_FLOAT_EQ(-725.0f, _bench->hiltRoll());
    EXPECT_EQ(components, _bench->layout().components());

    _bench->close();
    EXPECT_FLOAT_EQ(0.0f, _bench->hiltRoll());
    EXPECT_FLOAT_EQ(0.0f, _bench->hiltRollShown());
    EXPECT_FALSE(_bench->constructionWaiting());
}

TEST_F(LightsaberWorkbenchTest, the_artificers_workspace_layout_hovers_the_hilt_over_suspension_units) {
    ASSERT_FALSE(_bench->applyLayout("c3g"));
    const auto &tuning = _bench->tuning();
    EXPECT_EQ(5, tuning.environment);
    EXPECT_EQ(4, tuning.supportStyle);
    EXPECT_GT(tuning.hoverClearance, 0.0f);
    // the user's arrangement: the manuscript and holocron at the back left
    EXPECT_LT(tuning.bookAt.x, tuning.fixtureOrigin.x);
    EXPECT_LT(tuning.holocronAt.x, tuning.fixtureOrigin.x);
    EXPECT_GT(tuning.holocronAt.y, tuning.fixtureOrigin.y);
    EXPECT_EQ("c3g", _bench->presentationLayout());
    // its picture shift is its baseline's, and goes with the layout
    EXPECT_NEAR(0.03f, _bench->presentation().lensShift[LightsaberWorkbench::kBench].x, 1e-5f);
    EXPECT_TRUE(_bench->productionChanges().empty());
    ASSERT_FALSE(_bench->applyLayout("c3w"));
    EXPECT_EQ(0.0f, _bench->presentation().lensShift[LightsaberWorkbench::kBench].x);
}

TEST_F(LightsaberWorkbenchTest, the_mechanism_and_the_crystals_lie_apart_and_their_arrangement_survives_a_document) {
    // V7G (2026-11-30): in c3g the mechanical internals lie on the plate about their own anchor, the
    // crystals on their cloth, which turns; four instruments each their own
    ASSERT_FALSE(_bench->applyLayout("c3g"));
    EXPECT_TRUE(_bench->tuning().separateInternals);
    EXPECT_GT(_bench->tuning().mechanicsAt.y, _bench->tuning().crystalPad.y);  // the mechanism behind, the crystals in front
    EXPECT_GT(_bench->tuning().crystalPad.x, _bench->tuning().fixtureOrigin.x); // both to the right

    _bench->placeObject(LightsaberWorkbench::kPresentMechanics, glm::vec3(0.3f, 0.12f, 0.0f));
    _bench->turnObject(LightsaberWorkbench::kPresentMechanics, -20.0f);
    _bench->turnObject(LightsaberWorkbench::kPresentCloth, 33.0f);
    _bench->placeObject(LightsaberWorkbench::kPresentToolC, glm::vec3(-0.25f, -0.3f, 0.004f));
    _bench->turnObject(LightsaberWorkbench::kPresentToolC, 110.0f);
    EXPECT_NEAR(0.3f, _bench->objectPosition(LightsaberWorkbench::kPresentMechanics).x, 1e-5f);
    EXPECT_NEAR(33.0f, _bench->objectYaw(LightsaberWorkbench::kPresentCloth), 1e-5f);
    EXPECT_TRUE(LightsaberWorkbench::objectTurns(LightsaberWorkbench::kPresentCloth));
    EXPECT_FALSE(LightsaberWorkbench::objectScales(LightsaberWorkbench::kPresentMechanics));
    for (const auto &change : _bench->productionChanges()) {
        // lying on the plate: the document alone
        EXPECT_EQ(LightsaberWorkbench::Production::Configuration, change.how) << change.what;
    }

    const std::string document = _bench->presentationDocument("artificer");
    EXPECT_NE(std::string::npos, document.find("\"toolC\""));
    EXPECT_NE(std::string::npos, document.find("\"layout\": \"c3g\""));
    _bench->applyLayout("c3k");
    EXPECT_FALSE(_bench->tuning().separateInternals);
    std::vector<std::string> notes;
    ASSERT_FALSE(_bench->applyPresentationDocument(document, notes));
    EXPECT_TRUE(notes.empty());
    EXPECT_TRUE(_bench->tuning().separateInternals);
    EXPECT_NEAR(-20.0f, _bench->objectYaw(LightsaberWorkbench::kPresentMechanics), 1e-4f);
    EXPECT_NEAR(33.0f, _bench->objectYaw(LightsaberWorkbench::kPresentCloth), 1e-4f);
    EXPECT_NEAR(-0.25f, _bench->objectPosition(LightsaberWorkbench::kPresentToolC).x, 1e-5f);
    EXPECT_NEAR(0.004f, _bench->objectPosition(LightsaberWorkbench::kPresentToolC).z, 1e-5f);
    EXPECT_NEAR(110.0f, _bench->objectYaw(LightsaberWorkbench::kPresentToolC), 1e-4f);
}

TEST_F(LightsaberWorkbenchTest, the_workshop_layout_keeps_v7gs_arrangement_with_its_own_set_and_a_crystal_camera_on_the_cloth) {
    // V7H (2026-11-30): layout c3h, V7G's arrangement and suspension with its own artwork set
    ASSERT_FALSE(_bench->applyLayout("c3g"));
    const auto artificer = _bench->tuning();
    ASSERT_FALSE(_bench->applyLayout("c3h"));
    const auto &tuning = _bench->tuning();
    EXPECT_EQ(6, tuning.environment);
    EXPECT_EQ(4, tuning.supportStyle);
    EXPECT_TRUE(tuning.separateInternals);
    EXPECT_EQ(artificer.fixtureOrigin, tuning.fixtureOrigin);
    EXPECT_EQ(artificer.mechanicsAt, tuning.mechanicsAt);
    EXPECT_EQ(artificer.holocronAt, tuning.holocronAt);
    // V8E (2026-12-02): the workshop's mechanism is the approved one (set 5), with no override needed; the
    // manual playtest showed set 1 while every automated capture chose set 5 itself
    EXPECT_EQ(5, tuning.internalsSet);
    // the crystals' camera frames the cloth alone, nearer than V7G's
    EXPECT_FALSE(tuning.internalsFrameMechanics);
    EXPECT_TRUE(artificer.internalsFrameMechanics);
    EXPECT_LT(tuning.internalsFitMargin, artificer.internalsFitMargin);
    // the cloth lies askew by its layout's presentation, a baseline of its own
    EXPECT_NEAR(-9.0f, _bench->objectYaw(LightsaberWorkbench::kPresentCloth), 1e-5f);
    EXPECT_EQ("c3h", _bench->presentationLayout());
    EXPECT_STREQ("V7H", LightsaberWorkbench::baselineName("c3h"));
    EXPECT_TRUE(_bench->productionChanges().empty());
    const std::string document = _bench->presentationDocument("workshop");
    EXPECT_NE(std::string::npos, document.find("\"layout\": \"c3h\""));
    std::vector<std::string> notes;
    ASSERT_FALSE(_bench->applyLayout("c3k"));
    ASSERT_FALSE(_bench->applyPresentationDocument(document, notes));
    EXPECT_TRUE(notes.empty());
    EXPECT_EQ(6, _bench->tuning().environment);
    EXPECT_NEAR(-9.0f, _bench->objectYaw(LightsaberWorkbench::kPresentCloth), 1e-5f);
}

TEST(LightsaberWorkbenchEmitters, each_internal_emitter_upgrade_shows_its_familys_model_and_every_emitter_sits_at_the_users_seat) {
    // V8E (2026-12-02): the user's four emitters are TSL's four internal-emitter families
    EXPECT_EQ("lsp_v8d_em_defl", LightsaberWorkbench::v8dEmitterUpgradeModel("u_l_emit_01"));
    EXPECT_EQ("lsp_v8d_em_defl", LightsaberWorkbench::v8dEmitterUpgradeModel("U_L_EMIT_09"));
    EXPECT_EQ("lsp_v8d_em_disr", LightsaberWorkbench::v8dEmitterUpgradeModel("u_l_emit_06"));
    EXPECT_EQ("lsp_v8d_em_phob", LightsaberWorkbench::v8dEmitterUpgradeModel("u_l_emit_13"));
    EXPECT_EQ("lsp_v8d_em_fenc", LightsaberWorkbench::v8dEmitterUpgradeModel("u_l_emit_12"));
    EXPECT_EQ("", LightsaberWorkbench::v8dEmitterUpgradeModel("u_l_emit_14"));
    EXPECT_EQ("", LightsaberWorkbench::v8dEmitterUpgradeModel("u_l_emit_"));
    EXPECT_EQ("", LightsaberWorkbench::v8dEmitterUpgradeModel("u_l_lens_01"));
    // each item wears its own artwork on its family's model
    EXPECT_EQ("lsp_v8d_emt01", LightsaberWorkbench::v8dEmitterUpgradeTexture("u_l_emit_01"));
    EXPECT_EQ("lsp_v8d_emt13", LightsaberWorkbench::v8dEmitterUpgradeTexture("U_L_EMIT_13"));
    EXPECT_EQ("", LightsaberWorkbench::v8dEmitterUpgradeTexture("u_l_emit_14"));
    EXPECT_EQ("", LightsaberWorkbench::v8dEmitterUpgradeTexture("u_l_cell_01"));
    // the user's own emitter's seat: 95.20 mm above the housing's foot; in L 86.33 mm, as the user lowered it
    EXPECT_NEAR(0.0952f, LightsaberWorkbench::v8dEmitterSeatTop("lsp_emt_a"), 1e-6f);
    EXPECT_NEAR(0.0952f, LightsaberWorkbench::v8dEmitterSeatTop("lsp_emt_o"), 1e-6f);
    EXPECT_NEAR(0.086325f, LightsaberWorkbench::v8dEmitterSeatTop("LSP_EMT_L"), 1e-6f);
}

TEST(LightsaberWorkbenchLenses, each_focusing_lens_upgrade_shows_its_geometry_familys_model) {
    // V8F-B: the user's mapping (Kunda, Vibration, Ossus: type 1; Pontite, Beam Gem, Dragite, Adegan: type 2; Byrothsis: type 3)
    for (const char *tag : {"u_l_lens_01", "u_l_lens_05", "u_l_lens_06", "u_l_lens_10", "u_l_lens_11"}) {
        EXPECT_EQ("lsp_v8d_lns1", LightsaberWorkbench::v8dLensUpgradeModel(tag)) << tag;
    }
    for (const char *tag : {"u_l_lens_02", "u_l_lens_04", "u_l_lens_07", "u_l_lens_09", "U_L_LENS_12"}) {
        EXPECT_EQ("lsp_v8d_lns2", LightsaberWorkbench::v8dLensUpgradeModel(tag)) << tag;
    }
    for (const char *tag : {"u_l_lens_03", "u_l_lens_08", "u_l_lens_13"}) {
        EXPECT_EQ("lsp_v8d_lns3", LightsaberWorkbench::v8dLensUpgradeModel(tag)) << tag;
    }
    EXPECT_EQ("", LightsaberWorkbench::v8dLensUpgradeModel("u_l_lens_14"));
    EXPECT_EQ("", LightsaberWorkbench::v8dLensUpgradeModel("u_l_emit_01"));
    // each item its own model, over its family's
    EXPECT_EQ("lsp_v8d_lns01", LightsaberWorkbench::v8dLensItemModel("u_l_lens_01"));
    EXPECT_EQ("lsp_v8d_lns13", LightsaberWorkbench::v8dLensItemModel("U_L_LENS_13"));
    EXPECT_EQ("", LightsaberWorkbench::v8dLensItemModel("u_l_lens_14"));
    EXPECT_EQ("", LightsaberWorkbench::v8dLensItemModel("u_l_cell_01"));
}

TEST(LightsaberWorkbench, should_map_energy_cell_upgrades_to_the_users_cell_families) {
    // by the series of the K2 items' own names (Discharge, Ion, Telgorn, Diatium), not by order
    for (const char *tag : {"u_l_cell_01", "u_l_cell_05", "u_l_cell_09"}) {
        EXPECT_EQ(1, LightsaberWorkbench::v8dCellUpgradeFamily(tag)) << tag;
    }
    for (const char *tag : {"u_l_cell_03", "u_l_cell_07", "u_l_cell_11"}) {
        EXPECT_EQ(2, LightsaberWorkbench::v8dCellUpgradeFamily(tag)) << tag;
    }
    for (const char *tag : {"u_l_cell_04", "u_l_cell_08", "U_L_CELL_12"}) {
        EXPECT_EQ(3, LightsaberWorkbench::v8dCellUpgradeFamily(tag)) << tag;
    }
    for (const char *tag : {"u_l_cell_02", "u_l_cell_06", "u_l_cell_10", "u_l_cell_13"}) {
        EXPECT_EQ(4, LightsaberWorkbench::v8dCellUpgradeFamily(tag)) << tag;
    }
    // types 5 and 6 have no item; the quest fixtures and anything else keep the approved cell
    EXPECT_EQ(0, LightsaberWorkbench::v8dCellUpgradeFamily("u_l_cell_14"));
    EXPECT_EQ(0, LightsaberWorkbench::v8dCellUpgradeFamily("lspart01"));
    EXPECT_EQ(0, LightsaberWorkbench::v8dCellUpgradeFamily("u_l_lens_01"));
    EXPECT_EQ(0, LightsaberWorkbench::v8dCellUpgradeFamily("u_l_cell_"));
}

TEST(LightsaberWorkbench, should_name_each_energy_cell_upgrades_own_model) {
    EXPECT_EQ("lsp_v8d_cl01_c", LightsaberWorkbench::v8dCellItemModel("u_l_cell_01", "c"));
    EXPECT_EQ("lsp_v8d_cl09_s", LightsaberWorkbench::v8dCellItemModel("U_L_CELL_09", "s"));
    EXPECT_EQ("lsp_v8d_cl13_c", LightsaberWorkbench::v8dCellItemModel("u_l_cell_13", "c"));
    EXPECT_EQ("", LightsaberWorkbench::v8dCellItemModel("u_l_cell_14", "c"));
    EXPECT_EQ("", LightsaberWorkbench::v8dCellItemModel("lspart01", "c"));
}
