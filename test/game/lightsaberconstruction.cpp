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

#include <tuple>

#include <gtest/gtest.h>

#include <gmock/gmock.h>

#include "../fixtures/engine.h"
#include "../fixtures/game.h"
#include "../fixtures/resource.h"
#include "reone/game/game.h"
#include "reone/game/object/item.h"
#include "reone/game/object/store.h"
#include "reone/resource/2da.h"
#include "reone/resource/gff.h"

using namespace reone;
using namespace reone::game;
using namespace reone::resource;

using testing::AnyNumber;
using testing::Return;

namespace {

constexpr char kIdentity[] = "0123456789abcdef0123456789abcdef";

std::vector<LightsaberConstruction::Part> twoParts() {
    return {{"lsp_emt_b", std::nullopt, ""}, {"lsp_bdy_b", 0, "bottom"}};
}

std::shared_ptr<Gff> partRecord(const std::string &component, int parent, const std::string &socket) {
    return Gff::Builder()
        .type(0)
        .field(Gff::Field::newResRef("Component", component))
        .field(Gff::Field::newInt("Parent", parent))
        .field(Gff::Field::newCExoString("Socket", socket))
        .build();
}

// An item record holding a version 1 construction, whose fields \p change
// may alter before it is built.
std::shared_ptr<Gff> itemRecord(const std::function<void(Gff::Builder &)> &change = nullptr) {
    Gff::Builder construction;
    construction.type(0)
        .field(Gff::Field::newInt("Version", 1))
        .field(Gff::Field::newCExoString("Identity", kIdentity))
        .field(Gff::Field::newResRef("Crystal", "g_w_sbrcrstl14"))
        .field(Gff::Field::newList("Parts", {partRecord("lsp_emt_b", -1, ""), partRecord("lsp_bdy_b", 0, "bottom")}));
    if (change) {
        change(construction);
    }
    return Gff::Builder()
        .field(Gff::Field::newCExoString("Tag", "g_w_lghtsbr01"))
        .field(Gff::Field::newStruct("Construction", construction.build()))
        .build();
}

// Reading any item record looks up its base item's ammunition.
std::shared_ptr<TwoDA> baseItems() {
    TwoDA::Builder builder;
    builder.columns({"itemclass", "ammunitiontype"});
    builder.row({"w_lghtsbr", ""});
    return std::shared_ptr<TwoDA>(builder.build());
}

bool isIdentity(const std::string &identity) {
    return identity.size() == 32 && identity.find_first_not_of("0123456789abcdef") == std::string::npos;
}

struct TestProperty {
    int name;
    int subtype {0};
    int costValue {0};
    std::string colourTemplate;
    int upgradeMark {Item::PropertyEntry::kNoUpgradeMark};
};

std::shared_ptr<Gff> propertyRecord(const TestProperty &property) {
    Gff::Builder record;
    record.type(0)
        .field(Gff::Field::newWord("PropertyName", static_cast<uint16_t>(property.name)))
        .field(Gff::Field::newWord("Subtype", static_cast<uint16_t>(property.subtype)))
        .field(Gff::Field::newByte("CostTable", 1))
        .field(Gff::Field::newWord("CostValue", static_cast<uint16_t>(property.costValue)))
        .field(Gff::Field::newByte("Param1", 0xff))
        .field(Gff::Field::newByte("Param1Value", 0))
        .field(Gff::Field::newWord("PropUpgrade", static_cast<uint16_t>(property.upgradeMark)));
    if (!property.colourTemplate.empty()) {
        record.field(Gff::Field::newResRef("ColourTemplate", property.colourTemplate));
    }
    return record.build();
}

// An item record with a tag, a cost, an upgrade level and a property list.
std::shared_ptr<Gff> itemWithProperties(const std::string &tag, const std::vector<TestProperty> &properties, int addCost = 0, int upgradeLevel = 0) {
    std::vector<std::shared_ptr<Gff>> records;
    for (const auto &property : properties) {
        records.push_back(propertyRecord(property));
    }
    return Gff::Builder()
        .field(Gff::Field::newCExoString("Tag", tag))
        .field(Gff::Field::newDword("AddCost", static_cast<uint32_t>(addCost)))
        .field(Gff::Field::newByte("UpgradeLevel", static_cast<uint8_t>(upgradeLevel)))
        .field(Gff::Field::newList("PropertiesList", std::move(records)))
        .build();
}

// Each property's name, subtype, cost value, colour mark and upgrade mark, in order.
std::vector<std::tuple<int, int, int, std::string, int>> describe(const Item &item) {
    std::vector<std::tuple<int, int, int, std::string, int>> result;
    for (const auto &property : item.properties()) {
        result.emplace_back(property.propertyName, property.subtype, property.costValue, property.colourTemplate, property.upgradeMark);
    }
    return result;
}

constexpr int kAttackBonus = 38;
constexpr int kDamageBonus = 11;
constexpr int kKeen = 28;
constexpr int kDisguise = 59;

class LightsaberConstructionTest : public testing::Test {
protected:
    LightsaberConstructionTest() :
        _game(GameID::KotOR, "", testEngine().options(), testEngine().services(), _console),
        _tsl(GameID::TSL, "", testEngine().options(), testEngine().services(), _console) {
        EXPECT_CALL(testEngine().resourceModule().twoDas(), get("baseitems"))
            .Times(AnyNumber())
            .WillRepeatedly(Return(baseItems()));
    }

    std::shared_ptr<Item> read(const Gff &record, const SerializedIdentityContext &context) {
        auto item = _game.newItem();
        item->deserialize(record, context);
        return item;
    }

    std::shared_ptr<Item> readIn(Game &game, const Gff &record) {
        auto item = game.newItem();
        item->deserialize(record, SerializedIdentityContext::moduleGraph("module"));
        return item;
    }

    // A lightsaber built around the blue crystal, its first two properties
    // from the blue template.
    std::shared_ptr<Item> builtIn(Game &game, const std::vector<TestProperty> &properties, const std::string &tag = "lsp_test") {
        auto item = readIn(game, *itemWithProperties(tag, properties));
        item->constructLightsaber(twoParts(), "g_w_sbrcrstl14");
        return item;
    }

    StubConsole _console;
    Game _game;
    Game _tsl;
};

} // namespace

TEST_F(LightsaberConstructionTest, a_new_construction_has_an_identity_of_its_own) {
    // given
    auto first = _game.newItem();
    auto second = _game.newItem();

    // when
    first->constructLightsaber(twoParts(), "g_w_sbrcrstl14");
    second->constructLightsaber(twoParts(), "g_w_sbrcrstl14");

    // then
    ASSERT_TRUE(first->lightsaberConstruction());
    ASSERT_TRUE(second->lightsaberConstruction());
    EXPECT_TRUE(isIdentity(first->lightsaberConstruction()->identity));
    EXPECT_TRUE(isIdentity(second->lightsaberConstruction()->identity));
    EXPECT_NE(first->lightsaberConstruction()->identity, second->lightsaberConstruction()->identity);
    EXPECT_EQ(first->lightsaberConstruction()->parts, second->lightsaberConstruction()->parts);
    EXPECT_FALSE(first->isIdenticalTo(*second));
}

TEST_F(LightsaberConstructionTest, a_saved_construction_is_read_with_its_identity) {
    // when
    auto item = read(*itemRecord(), SerializedIdentityContext::moduleGraph("module"));

    // then
    ASSERT_TRUE(item->lightsaberConstruction());
    const auto &construction = *item->lightsaberConstruction();
    EXPECT_EQ(kIdentity, construction.identity);
    EXPECT_EQ("g_w_sbrcrstl14", construction.crystal);
    EXPECT_EQ(twoParts(), construction.parts);
}

TEST_F(LightsaberConstructionTest, each_item_made_from_a_template_is_a_new_weapon) {
    // when
    auto first = read(*itemRecord(), SerializedIdentityContext::templateResource("w_built"));
    auto second = read(*itemRecord(), SerializedIdentityContext::templateResource("w_built"));

    // then
    ASSERT_TRUE(first->lightsaberConstruction());
    ASSERT_TRUE(second->lightsaberConstruction());
    EXPECT_NE(kIdentity, first->lightsaberConstruction()->identity);
    EXPECT_TRUE(isIdentity(first->lightsaberConstruction()->identity));
    EXPECT_NE(first->lightsaberConstruction()->identity, second->lightsaberConstruction()->identity);
    EXPECT_EQ(twoParts(), first->lightsaberConstruction()->parts);
}

TEST_F(LightsaberConstructionTest, a_copy_of_the_same_item_keeps_the_identity_and_another_item_has_its_own) {
    // given
    auto original = _game.newItem();
    original->constructLightsaber(twoParts(), "g_w_sbrcrstl14");

    // when
    auto same = _game.newItemClone(*original, ItemCopy::SameItem);
    auto another = _game.newItemClone(*original, ItemCopy::AnotherItem);

    // then
    EXPECT_EQ(original->lightsaberConstruction(), same->lightsaberConstruction());
    EXPECT_TRUE(original->isIdenticalTo(*same));
    ASSERT_TRUE(another->lightsaberConstruction());
    EXPECT_NE(original->lightsaberConstruction()->identity, another->lightsaberConstruction()->identity);
    EXPECT_TRUE(isIdentity(another->lightsaberConstruction()->identity));
    EXPECT_EQ(original->lightsaberConstruction()->parts, another->lightsaberConstruction()->parts);
    EXPECT_EQ(original->lightsaberConstruction()->crystal, another->lightsaberConstruction()->crystal);
    EXPECT_FALSE(original->isIdenticalTo(*another));
}

TEST_F(LightsaberConstructionTest, changing_the_weapon_keeps_its_identity) {
    // given
    auto item = _game.newItem();
    item->constructLightsaber(twoParts(), "g_w_sbrcrstl14");
    const auto identity = item->lightsaberConstruction()->identity;

    // when
    item->setLightsaberParts({{"lsp_emt_a", std::nullopt, ""}, {"lsp_adp_nm", 0, "bottom"}});
    item->setLightsaberCrystal("g_w_sbrcrstl18");
    item->setTag("renamed");

    // then
    EXPECT_EQ(identity, item->lightsaberConstruction()->identity);
    EXPECT_EQ("lsp_emt_a", item->lightsaberConstruction()->parts.front().component);
    EXPECT_EQ("g_w_sbrcrstl18", item->lightsaberConstruction()->crystal);
}

TEST_F(LightsaberConstructionTest, an_item_without_a_construction_reads_and_compares_as_before) {
    // given
    auto record = Gff::Builder().field(Gff::Field::newCExoString("Tag", "g_w_lghtsbr01")).build();

    // when
    auto first = read(*record, SerializedIdentityContext::moduleGraph("module"));
    auto second = read(*record, SerializedIdentityContext::templateResource("g_w_lghtsbr01"));

    // then
    EXPECT_FALSE(first->lightsaberConstruction());
    EXPECT_FALSE(second->lightsaberConstruction());
    EXPECT_FALSE(first->hasUnreadableLightsaberConstruction());
    EXPECT_FALSE(second->hasUnreadableLightsaberConstruction());
    EXPECT_TRUE(first->isIdenticalTo(*second));
    EXPECT_FALSE(_game.newItemClone(*first, ItemCopy::AnotherItem)->lightsaberConstruction());
}

TEST_F(LightsaberConstructionTest, a_construction_that_cannot_be_read_leaves_the_item_without_one) {
    const std::vector<std::function<void(Gff::Builder &)>> faults {
        [](Gff::Builder &record) { record.field(Gff::Field::newInt("Version", 2)); },
        [](Gff::Builder &record) { record.field(Gff::Field::newCExoString("Version", "1")); },
        [](Gff::Builder &record) { record.field(Gff::Field::newCExoString("Identity", "")); },
        [](Gff::Builder &record) { record.field(Gff::Field::newCExoString("Identity", "0123456789ABCDEF0123456789ABCDEF")); },
        [](Gff::Builder &record) { record.field(Gff::Field::newResRef("Crystal", "")); },
        [](Gff::Builder &record) { record.field(Gff::Field::newList("Parts", {})); },
        [](Gff::Builder &record) { record.field(Gff::Field::newList("Parts", {partRecord("lsp_emt_b", 0, "bottom")})); },
        [](Gff::Builder &record) { record.field(Gff::Field::newList("Parts", {partRecord("lsp_emt_b", -1, ""), partRecord("lsp_bdy_b", 1, "bottom")})); },
        [](Gff::Builder &record) { record.field(Gff::Field::newList("Parts", {partRecord("lsp_emt_b", -1, ""), partRecord("", 0, "bottom")})); },
    };
    for (size_t i = 0; i < faults.size(); ++i) {
        // given: the fault's field comes before the good one of that name, which it hides
        Gff::Builder construction;
        construction.type(0);
        faults[i](construction);
        construction.field(Gff::Field::newInt("Version", 1))
            .field(Gff::Field::newCExoString("Identity", kIdentity))
            .field(Gff::Field::newResRef("Crystal", "g_w_sbrcrstl14"))
            .field(Gff::Field::newList("Parts", {partRecord("lsp_emt_b", -1, "")}));
        auto record = Gff::Builder()
                          .field(Gff::Field::newCExoString("Tag", "g_w_lghtsbr01"))
                          .field(Gff::Field::newStruct("Construction", construction.build()))
                          .build();

        // when
        auto item = read(*record, SerializedIdentityContext::moduleGraph("module"));

        // then
        EXPECT_FALSE(item->lightsaberConstruction()) << "fault " << i;
        EXPECT_TRUE(item->hasUnreadableLightsaberConstruction()) << "fault " << i;
        EXPECT_FALSE(item->unreadableLightsaberConstructionFault().empty()) << "fault " << i;
        EXPECT_EQ("g_w_lghtsbr01", item->tag()) << "fault " << i;
    }
    // A construction field of another type is no construction either.
    auto notARecord = Gff::Builder()
                          .field(Gff::Field::newCExoString("Tag", "g_w_lghtsbr01"))
                          .field(Gff::Field::newInt("Construction", 1))
                          .build();
    auto notConstructed = read(*notARecord, SerializedIdentityContext::moduleGraph("module"));
    EXPECT_FALSE(notConstructed->lightsaberConstruction());
    EXPECT_TRUE(notConstructed->hasUnreadableLightsaberConstruction());
    EXPECT_EQ("not a record", notConstructed->unreadableLightsaberConstructionFault());
}

TEST_F(LightsaberConstructionTest, a_built_lightsaber_sold_to_a_store_stays_itself) {
    // given: the store stocks the unbuilt lightsaber of the same template
    auto store = _game.newStore();
    auto stocked = read(*Gff::Builder().field(Gff::Field::newCExoString("Tag", "g_w_lghtsbr01")).build(),
                        SerializedIdentityContext::templateResource("g_w_lghtsbr01"));
    store->addItem(stocked);
    auto built = read(*itemRecord(), SerializedIdentityContext::moduleGraph("module"));

    // when
    auto kept = store->acquireItem(built);

    // then
    ASSERT_EQ(built, kept);
    EXPECT_EQ(kIdentity, kept->lightsaberConstruction()->identity);
    EXPECT_EQ(1, stocked->stackSize());
}

TEST_F(LightsaberConstructionTest, a_new_crystal_takes_away_exactly_what_the_old_colour_gave) {
    // given: two properties from the blue template, then one a script added
    // with the very values of the first, and one of the item's own
    auto item = builtIn(_game, {{kAttackBonus, 0, 2, "g_w_lghtsbr01"}, {kDamageBonus, 3, 4, "g_w_lghtsbr01"}, {kAttackBonus, 0, 2}, {kKeen}});
    const auto before = *item->lightsaberConstruction();
    auto heart = readIn(_game, *itemWithProperties("g1_w_lghtsbr01", {{kAttackBonus, 0, 5}, {kDamageBonus, 3, 6}, {kKeen}}, 7));
    auto blue = readIn(_game, *itemWithProperties("g_w_lghtsbr01", {{kAttackBonus, 0, 2}, {kDamageBonus, 3, 4}}));

    // when
    item->recolourLightsaber("G1_W_SBRCRSTL20", *heart, "G1_W_LGHTSBR01", blue.get());

    // then: the heart's three lead, marked as its; the script's and the item's own stay
    const std::vector<std::tuple<int, int, int, std::string, int>> expected {
        {kAttackBonus, 0, 5, "g1_w_lghtsbr01", 0xff},
        {kDamageBonus, 3, 6, "g1_w_lghtsbr01", 0xff},
        {kKeen, 0, 0, "g1_w_lghtsbr01", 0xff},
        {kAttackBonus, 0, 2, "", 0xff},
        {kKeen, 0, 0, "", 0xff}};
    EXPECT_EQ(expected, describe(*item));
    EXPECT_EQ("g1_w_sbrcrstl20", item->lightsaberConstruction()->crystal);
    EXPECT_EQ(before.identity, item->lightsaberConstruction()->identity);
    EXPECT_EQ(before.parts, item->lightsaberConstruction()->parts);
    EXPECT_EQ("lsp_test", item->tag());
    EXPECT_EQ(heart->cost(1.0f), item->cost(1.0f));
}

TEST_F(LightsaberConstructionTest, crystals_changed_back_and_forth_neither_double_nor_lose_a_property) {
    // given
    auto item = builtIn(_game, {{kAttackBonus, 0, 2, "g_w_lghtsbr01"}, {kDamageBonus, 3, 4, "g_w_lghtsbr01"}, {kKeen}});
    const auto start = describe(*item);
    auto heart = readIn(_game, *itemWithProperties("g1_w_lghtsbr01", {{kAttackBonus, 0, 5}, {kDamageBonus, 3, 6}, {kKeen}}));
    auto blue = readIn(_game, *itemWithProperties("g_w_lghtsbr01", {{kAttackBonus, 0, 2}, {kDamageBonus, 3, 4}}));

    // when
    for (int i = 0; i < 3; ++i) {
        item->recolourLightsaber("g1_w_sbrcrstl20", *heart, "g1_w_lghtsbr01", blue.get());
        item->recolourLightsaber("g_w_sbrcrstl14", *blue, "g_w_lghtsbr01", heart.get());
    }

    // then
    EXPECT_EQ(start, describe(*item));
}

TEST_F(LightsaberConstructionTest, a_new_crystal_keeps_what_the_slots_upgrades_added) {
    // given: TSL, at upgrade level 3, an upgrade in slot 2 that added a
    // property with the blue template's values, and the slot's row
    auto item = readIn(_tsl, *itemWithProperties("lsp_test", {{kAttackBonus, 0, 2, "g_w_lghtsbr01"}, {kAttackBonus, 0, 2, "", Item::PropertyEntry::markOfSlot(2)}}, 0, 3));
    item->constructLightsaber(twoParts(), "g_w_sbrcrstl14");
    item->setUpgradeSlot(2, 17);
    auto viridian = readIn(_tsl, *itemWithProperties("g_w_lghtsbr11", {{kAttackBonus, 0, 3}}, 0, 4));

    // when
    item->recolourLightsaber("u_l_colo_09", *viridian, "g_w_lghtsbr11", nullptr);

    // then
    const std::vector<std::tuple<int, int, int, std::string, int>> expected {
        {kAttackBonus, 0, 3, "g_w_lghtsbr11", 0xff},
        {kAttackBonus, 0, 2, "", Item::PropertyEntry::markOfSlot(2)}};
    EXPECT_EQ(expected, describe(*item));
    EXPECT_EQ(std::optional<int>(17), item->upgradeSlots()[2]);
    EXPECT_EQ(3, item->upgradeLevel());
}

TEST_F(LightsaberConstructionTest, a_colour_tag_follows_the_colour_and_any_other_tag_stays) {
    // given
    auto blue = readIn(_game, *itemWithProperties("g_w_lghtsbr01", {}));
    auto red = readIn(_game, *itemWithProperties("g_w_lghtsbr02", {}));
    auto colourTagged = builtIn(_game, {}, "G_W_LGHTSBR01");
    auto ownTagged = builtIn(_game, {}, "lsp_test");
    auto unknownColour = builtIn(_game, {}, "g_w_lghtsbr01");

    // when
    colourTagged->recolourLightsaber("g_w_sbrcrstl18", *red, "g_w_lghtsbr02", blue.get());
    ownTagged->recolourLightsaber("g_w_sbrcrstl18", *red, "g_w_lghtsbr02", blue.get());
    unknownColour->recolourLightsaber("g_w_sbrcrstl18", *red, "g_w_lghtsbr02", nullptr);

    // then
    EXPECT_EQ("g_w_lghtsbr02", colourTagged->tag());
    EXPECT_EQ("lsp_test", ownTagged->tag());
    EXPECT_EQ("g_w_lghtsbr01", unknownColour->tag());
}

TEST_F(LightsaberConstructionTest, only_marks_show_what_a_colour_contributed) {
    // given
    auto marked = builtIn(_game, {{kAttackBonus, 0, 2, "g_w_lghtsbr01"}});
    auto unmarked = builtIn(_game, {{kAttackBonus, 0, 2}});
    auto blue = readIn(_game, *itemWithProperties("g_w_lghtsbr01", {{kAttackBonus, 0, 2}}));
    auto bare = readIn(_game, *itemWithProperties("g_w_lghtsbr99", {}));

    // then
    EXPECT_TRUE(marked->knowsColourContribution(blue.get()));
    EXPECT_TRUE(marked->knowsColourContribution(nullptr));
    EXPECT_FALSE(unmarked->knowsColourContribution(blue.get()));
    EXPECT_FALSE(unmarked->knowsColourContribution(nullptr));
    EXPECT_TRUE(unmarked->knowsColourContribution(bare.get()));
}

TEST_F(LightsaberConstructionTest, a_new_colour_brings_its_effects_and_takes_the_old_ones_away) {
    // given: the old colour disguised its wielder; the new one does not
    auto item = builtIn(_game, {{kDisguise, 12, 0, "g_w_lghtsbr01"}});
    ASSERT_EQ(12, item->disguiseAppearance());
    auto red = readIn(_game, *itemWithProperties("g_w_lghtsbr02", {{kKeen}}));

    // when
    item->recolourLightsaber("g_w_sbrcrstl18", *red, "g_w_lghtsbr02", nullptr);

    // then
    EXPECT_EQ(-1, item->disguiseAppearance());
}

TEST_F(LightsaberConstructionTest, an_item_just_made_from_a_colour_template_is_built_with_every_property_marked_as_its) {
    // given
    auto item = readIn(_game, *itemWithProperties("g_w_lghtsbr02", {{kAttackBonus, 0, 2}, {kKeen}}));

    // when
    item->constructLightsaberFromColour(twoParts(), "G_W_SBRCRSTL18", "G_W_LGHTSBR02");

    // then
    const std::vector<std::tuple<int, int, int, std::string, int>> expected {
        {kAttackBonus, 0, 2, "g_w_lghtsbr02", 0xff},
        {kKeen, 0, 0, "g_w_lghtsbr02", 0xff}};
    EXPECT_EQ(expected, describe(*item));
    EXPECT_EQ("g_w_sbrcrstl18", item->lightsaberConstruction()->crystal);
    EXPECT_EQ(32u, item->lightsaberConstruction()->identity.size());
}

TEST_F(LightsaberConstructionTest, a_new_crystal_brings_its_templates_cost_but_never_its_upgrade_level) {
    // given: TSL, a lightsaber worth 900 at upgrade level 3 with an upgrade in
    // slot 3, and colours worth 1500 at level 0 and 900 at level 3
    auto item = readIn(_tsl, *itemWithProperties("lsp_test", {{kAttackBonus, 0, 2, "g_w_lghtsbr01"}, {kDamageBonus, 0, 1, "", Item::PropertyEntry::markOfSlot(3)}}, 900, 3));
    item->constructLightsaber(twoParts(), "u_l_colo_01");
    item->setUpgradeSlot(3, 232);
    auto dear = readIn(_tsl, *itemWithProperties("lsp_colour", {{kAttackBonus, 0, 4}}, 1500, 0));
    auto blue = readIn(_tsl, *itemWithProperties("g_w_lghtsbr01", {{kAttackBonus, 0, 2}}, 900, 3));
    const float multiplier = 1.0f;
    const int before = item->cost(multiplier);

    // when
    item->recolourLightsaber("lsp_crys", *dear, "lsp_colour", blue.get());
    const int dearCost = item->cost(multiplier);
    const int dearLevel = item->upgradeLevel();
    item->recolourLightsaber("u_l_colo_01", *blue, "g_w_lghtsbr01", dear.get());

    // then: the colour's cost comes and goes; the level and the slot's
    // upgrade stay throughout
    EXPECT_EQ(dear->cost(multiplier), dearCost);
    EXPECT_EQ(3, dearLevel);
    EXPECT_EQ(before, item->cost(multiplier));
    EXPECT_EQ(3, item->upgradeLevel());
    EXPECT_EQ(std::optional<int>(232), item->upgradeSlots()[3]);
    EXPECT_EQ(2u, item->properties().size());
    EXPECT_TRUE(item->properties()[1].addedBySlot(3));
}

TEST_F(LightsaberConstructionTest, a_construction_that_can_be_read_leaves_nothing_unread) {
    // when
    auto item = read(*itemRecord(), SerializedIdentityContext::moduleGraph("module"));

    // then
    EXPECT_TRUE(item->lightsaberConstruction());
    EXPECT_FALSE(item->hasUnreadableLightsaberConstruction());
    EXPECT_TRUE(item->unreadableLightsaberConstructionFault().empty());
}

TEST_F(LightsaberConstructionTest, an_unreadable_construction_goes_only_with_a_copy_of_the_same_item_and_is_never_merged_away) {
    // given: a lightsaber whose record is of a version to come, and the plain
    // lightsaber of its template stocked in a store
    auto future = Gff::Builder()
                      .field(Gff::Field::newCExoString("Tag", "g_w_lghtsbr01"))
                      .field(Gff::Field::newStruct("Construction", Gff::Builder()
                                                                       .type(0)
                                                                       .field(Gff::Field::newInt("Version", 2))
                                                                       .field(Gff::Field::newCExoString("Identity", kIdentity))
                                                                       .build()))
                      .build();
    auto unreadable = read(*future, SerializedIdentityContext::moduleGraph("module"));
    auto plain = read(*Gff::Builder().field(Gff::Field::newCExoString("Tag", "g_w_lghtsbr01")).build(),
                      SerializedIdentityContext::templateResource("g_w_lghtsbr01"));
    auto store = _game.newStore();
    auto stocked = read(*Gff::Builder().field(Gff::Field::newCExoString("Tag", "g_w_lghtsbr01")).build(),
                        SerializedIdentityContext::templateResource("g_w_lghtsbr01"));
    store->addItem(stocked);
    ASSERT_TRUE(unreadable->hasUnreadableLightsaberConstruction());

    // when
    auto same = _game.newItemClone(*unreadable, ItemCopy::SameItem);
    auto another = _game.newItemClone(*unreadable, ItemCopy::AnotherItem);
    auto kept = store->acquireItem(unreadable);
    auto merged = store->acquireItem(plain);

    // then: a copy of the same item carries the record; another item made like it doesn't
    EXPECT_TRUE(same->hasUnreadableLightsaberConstruction());
    EXPECT_FALSE(another->hasUnreadableLightsaberConstruction());
    EXPECT_TRUE(same->isIdenticalTo(*unreadable));
    EXPECT_FALSE(another->isIdenticalTo(*unreadable));
    // and sold to the store it stays itself, where a plain lightsaber joins the stock as before
    EXPECT_EQ(unreadable, kept);
    EXPECT_TRUE(kept->hasUnreadableLightsaberConstruction());
    EXPECT_FALSE(merged);
    EXPECT_EQ(2, stocked->stackSize());
}
