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

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include "reone/graphics/model.h"
#include "reone/graphics/modelnode.h"
#include "reone/graphics/options.h"
#include "reone/graphics/statistic.h"
#include "reone/resource/provider/models.h"
#include "reone/resource/provider/textures.h"
#include "reone/system/binarywriter.h"
#include "reone/system/stream/memoryoutput.h"

#include "../../fixtures/resource.h"

using namespace reone;
using namespace reone::graphics;
using namespace reone::resource;

using testing::_;
using testing::Invoke;

namespace {

// An MDL of one dummy node, named \p rootName. Offsets in the MDL are relative
// to the end of the 12-byte file header.
ByteBuffer oneNodeMdl(const std::string &modelName, const std::string &rootName) {
    ByteBuffer bytes;
    MemoryOutputStream stream(bytes);
    BinaryWriter writer(stream);
    const uint32_t names = 196;
    const uint32_t rootNode = names + 4 + static_cast<uint32_t>(rootName.size()) + 1;
    // File Header
    writer.write(12, 0);
    // Geometry Header (0)
    writer.write(2 * 4, 0); // model function pointers
    writer.writeString(std::string(modelName).append(32 - modelName.size(), '\0'));
    writer.writeUint32(rootNode);
    writer.writeUint32(1);          // number of nodes
    writer.write(6 * 4 + 4 + 4, 0); // unknown, reference counter, model type
    // Model Header (80)
    writer.write(4, 0);             // classification, subclassification, unknown, fog
    writer.writeUint32(0);          // number of child models
    writer.write(3 * 4, 0);         // animations
    writer.writeUint32(0);          // supermodel reference
    writer.write(6 * 4 + 4 + 4, 0); // bounding box, radius, animation scale
    writer.writeString(std::string("NULL").append(28, '\0'));
    writer.write(4 * 4, 0); // animation root, unknown, MDX size, MDX offset
    writer.writeUint32(names);
    writer.writeUint32(1);
    writer.writeUint32(1);
    // Name Offsets (196), Names (200)
    writer.writeUint32(names + 4);
    writer.writeCString(rootName);
    // Root Node
    writer.write(2 * 4 + 4 + 4 + 3 * 4, 0); // flags, number, name index, padding, root and parent offsets, position
    writer.writeFloat(1.0f);                // orientation (W)
    writer.write(3 * 4 + 3 * 3 * 4, 0);     // orientation (X, Y, Z), children, controller keys and values
    return bytes;
}

// Resources that a test can add models to as it goes, each addition a new
// generation, as mounting a folder would be.
class Library {
public:
    Library() {
        ON_CALL(resources, find(_)).WillByDefault(Invoke([this](const ResourceId &id) -> std::optional<Resource> {
            auto it = _models.find(id.resRef.value());
            if (it == _models.end() || (id.type != ResType::Mdl && id.type != ResType::Mdx)) {
                return std::nullopt;
            }
            return Resource {id.type == ResType::Mdl ? it->second : ByteBuffer(), source(id)};
        }));
        ON_CALL(resources, locate(_)).WillByDefault(Invoke([this](const ResourceId &id) -> std::optional<ResourceSourceRef> {
            if (_models.count(id.resRef.value()) == 0) {
                return std::nullopt;
            }
            return source(id);
        }));
        ON_CALL(resources, generation()).WillByDefault(Invoke([this]() { return _generation; }));
    }

    void add(const std::string &model, const std::string &rootName) {
        _models[model] = oneNodeMdl(model, rootName);
        ++_generation;
    }

    testing::NiceMock<MockResources> resources;

private:
    std::map<std::string, ByteBuffer> _models;
    std::uint64_t _generation {1};

    static ResourceSourceRef source(const ResourceId &id) {
        ResourceSourceRef ref;
        ref.form = ResourceSourceForm::Folder;
        ref.path = id.resRef.value();
        return ref;
    }
};

ModelComposition baseWithPart() {
    ModelComposition composition;
    composition.base = "w_base";
    composition.parts.push_back({"a", "w_part", "base_root", ""});
    return composition;
}

} // namespace

TEST(Models, should_compose_a_model_once_from_its_resrefs) {
    // given
    Library library;
    library.add("w_base", "base_root");
    library.add("w_part", "part_root");
    auto options = GraphicsOptions();
    auto textures = resource::Textures(options, library.resources);
    Statistic statistic;
    auto models = resource::Models(textures, library.resources, statistic);

    // when
    auto first = models.compose(baseWithPart());
    auto second = models.compose(baseWithPart());

    // then
    ASSERT_TRUE(first);
    EXPECT_EQ(first, second);
    EXPECT_EQ(baseWithPart().key(), first->name());
    EXPECT_TRUE(first->getNodeByName("base_root"));
    EXPECT_TRUE(first->getNodeByName("a_part_root"));
    EXPECT_FALSE(models.get("w_base")->getNodeByName("a_part_root"));
}

TEST(Models, should_compose_a_missing_part_once_it_can_be_found) {
    // given
    Library library;
    library.add("w_base", "base_root");
    auto options = GraphicsOptions();
    auto textures = resource::Textures(options, library.resources);
    Statistic statistic;
    auto models = resource::Models(textures, library.resources, statistic);

    // when
    auto missing = models.compose(baseWithPart());
    library.add("w_part", "part_root");
    auto found = models.compose(baseWithPart());

    // then
    EXPECT_FALSE(missing);
    ASSERT_TRUE(found);
    EXPECT_TRUE(found->getNodeByName("a_part_root"));
}

TEST(Models, should_compose_different_placements_apart) {
    // given
    Library library;
    library.add("w_base", "base_root");
    library.add("w_part", "part_root");
    auto options = GraphicsOptions();
    auto textures = resource::Textures(options, library.resources);
    Statistic statistic;
    auto models = resource::Models(textures, library.resources, statistic);
    auto moved = baseWithPart();
    moved.parts[0].position = glm::vec3(0.0f, 0.0f, 0.18f);

    // when
    auto atRoot = models.compose(baseWithPart());
    auto atOffset = models.compose(moved);

    // then
    ASSERT_TRUE(atRoot);
    ASSERT_TRUE(atOffset);
    EXPECT_NE(atRoot, atOffset);
    EXPECT_FLOAT_EQ(0.18f, atOffset->getNodeByName("a_part_root")->absoluteTransform()[3].z);
}
