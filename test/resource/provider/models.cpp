/*
 * Copyright (c) 2020-2023 The reone project contributors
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
#include "reone/resource/provider/models.h"
#include "reone/resource/provider/textures.h"
#include "reone/resource/resources.h"
#include "reone/system/jobs.h"

#include "../../fixtures/graphics.h"

using namespace reone;
using namespace reone::graphics;
using namespace reone::resource;

using testing::NiceMock;

// Decoding ahead, with models no source holds: a model that is found needs
// the device for its meshes, which these tests have none of.

TEST(Models, should_give_the_same_for_a_model_whether_or_not_it_was_asked_for_ahead) {
    auto options = GraphicsOptions();
    Resources resources;
    NiceMock<MockStatistic> statistic;
    JobService jobs;
    resource::Textures textures(options, resources, &jobs);
    resource::Models models(textures, resources, statistic, &jobs);

    models.prefetch({"ahead", "AHEAD", ""});
    models.poll();

    EXPECT_EQ(models.get("plain"), models.get("ahead"));
    EXPECT_NE(std::string::npos, models.describePrefetch().find("1 decoded ahead and used")) << models.describePrefetch();
}

TEST(Models, should_ask_ahead_for_nothing_without_workers) {
    auto options = GraphicsOptions();
    Resources resources;
    NiceMock<MockStatistic> statistic;
    resource::Textures textures(options, resources);
    resource::Models models(textures, resources, statistic);

    models.prefetch({"ahead"});
    models.poll();

    EXPECT_EQ("", models.describePrefetch());
    EXPECT_EQ(nullptr, models.get("ahead"));
}

TEST(Models, should_let_go_of_what_was_decoded_ahead_and_never_asked_for) {
    auto options = GraphicsOptions();
    Resources resources;
    NiceMock<MockStatistic> statistic;
    JobService jobs;
    resource::Textures textures(options, resources, &jobs);
    resource::Models models(textures, resources, statistic, &jobs);

    models.prefetch({"unwanted"});
    models.discardUnclaimed();
    // Asked for after all, it is decoded then and there.
    EXPECT_EQ(nullptr, models.get("unwanted"));

    EXPECT_NE(std::string::npos, models.describePrefetch().find("0 decoded ahead and used")) << models.describePrefetch();
}
