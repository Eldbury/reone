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

#include "reone/graphics/options.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/resources.h"
#include "reone/system/jobs.h"

#include "../../fixtures/archive.h"
#include "../../fixtures/resource.h"

using namespace reone;
using namespace reone::graphics;
using namespace reone::resource;

using testing::_;
using testing::Return;

// Each decode of a texture that doesn't exist looks for a TXI, a TGA and a TPC.

TEST(Textures, should_decode_a_texture_once_whatever_the_case_of_its_resref) {
    // given
    auto options = GraphicsOptions();
    auto resources = MockResources();
    EXPECT_CALL(resources, find(_)).Times(3).WillRepeatedly(Return(std::nullopt));
    auto textures = resource::Textures(options, resources);

    // when
    textures.get("Sample", TextureUsage::MainTex);
    textures.get("sample", TextureUsage::MainTex);
    textures.get("SAMPLE", TextureUsage::MainTex);
}

TEST(Textures, should_decode_a_texture_again_for_another_usage) {
    // given
    auto options = GraphicsOptions();
    auto resources = MockResources();
    EXPECT_CALL(resources, find(_)).Times(6).WillRepeatedly(Return(std::nullopt));
    auto textures = resource::Textures(options, resources);

    // when
    textures.get("sample", TextureUsage::GUI);
    textures.get("sample", TextureUsage::MainTex);
    textures.get("sample", TextureUsage::GUI);
}

// Decoding ahead. A texture that is found is given to the device when it is
// taken, which these tests have none of, so they ask ahead for textures no
// source holds: the asking, the holding and the letting go are the same.

TEST(Textures, should_ask_ahead_once_for_a_texture_whatever_its_case_and_again_for_another_usage) {
    auto options = GraphicsOptions();
    Resources resources;
    JobService jobs;
    auto textures = resource::Textures(options, resources, &jobs);

    textures.prefetch({{"sample", TextureUsage::MainTex},
                       {"SAMPLE", TextureUsage::MainTex},
                       {"", TextureUsage::MainTex},
                       {"sample", TextureUsage::Lightmap}});

    EXPECT_EQ(2u, textures.preparedStats().requested);
}

TEST(Textures, should_ask_ahead_for_nothing_without_workers) {
    auto options = GraphicsOptions();
    Resources resources;
    auto textures = resource::Textures(options, resources);

    textures.prefetch({{"sample", TextureUsage::MainTex}});

    EXPECT_EQ(0u, textures.preparedStats().requested);
    EXPECT_EQ("", textures.describePrefetch());
}

TEST(Textures, should_give_the_same_for_a_texture_whether_or_not_it_was_asked_for_ahead) {
    auto options = GraphicsOptions();
    Resources resources;
    JobService jobs;
    auto textures = resource::Textures(options, resources, &jobs);

    textures.prefetch({{"ahead", TextureUsage::MainTex}});

    EXPECT_EQ(textures.get("plain", TextureUsage::MainTex), textures.get("ahead", TextureUsage::MainTex));
    // Taken once, and cached from then on like any other.
    textures.prefetch({{"ahead", TextureUsage::MainTex}});
    EXPECT_EQ(1u, textures.preparedStats().requested);
}

TEST(Textures, should_let_go_of_what_was_decoded_ahead_once_the_sources_change) {
    auto options = GraphicsOptions();
    Resources resources;
    JobService jobs;
    auto textures = resource::Textures(options, resources, &jobs);
    textures.prefetch({{"before", TextureUsage::MainTex}});

    // The list the workers read through was taken before this source came.
    test::TmpDir dir("reone_test_textures_ahead");
    resources.addFolder(dir.path, ResourceOwner::Global);
    textures.prefetch({{"after", TextureUsage::MainTex}});

    const auto &stats = textures.preparedStats();
    EXPECT_EQ(2u, stats.requested);
    EXPECT_EQ(1u, stats.unclaimed + stats.cancelled);
    textures.discardUnclaimed();
    EXPECT_EQ(2u, stats.unclaimed + stats.cancelled);
}
