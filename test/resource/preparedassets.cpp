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

#include <gtest/gtest.h>

#include "reone/resource/format/erfwriter.h"
#include "reone/resource/preparedassets.h"
#include "reone/resource/resources.h"
#include "reone/system/stream/memoryoutput.h"

#include "../fixtures/archive.h"

using namespace reone;
using namespace reone::resource;
using namespace reone::test;

namespace {

using Assets = PreparedAssets<std::string, std::string>;

ByteBuffer memErfOf(const std::string &resRef, const std::string &text) {
    ErfWriter writer;
    writer.add(ErfWriter::Resource {resRef, ResType::Txt, toBytes(text)});
    ByteBuffer buffer;
    MemoryOutputStream stream(buffer);
    writer.save(ErfWriter::FileType::ERF, stream);
    return buffer;
}

/// Prepares the text of a resource, read through the list.
auto readText(std::shared_ptr<IResources> list, std::string resRef) {
    return [list = std::move(list), resRef = std::move(resRef)](const JobContext &) {
        Assets::Prepared prepared;
        auto resource = prepared.reads.find(*list, ResourceId(resRef, ResType::Txt));
        if (resource) {
            prepared.payload = std::make_shared<std::string>(resource->data.begin(), resource->data.end());
        }
        return prepared;
    };
}

auto fixedText(std::string text) {
    return [text = std::move(text)](const JobContext &) {
        Assets::Prepared prepared;
        prepared.payload = std::make_shared<std::string>(text);
        return prepared;
    };
}

/// Opened once; whatever waits on it is then let through.
class Gate {
public:
    void open() {
        {
            std::lock_guard<std::mutex> lock(_mutex);
            _open = true;
        }
        _changed.notify_all();
    }

    void wait() {
        std::unique_lock<std::mutex> lock(_mutex);
        _changed.wait(lock, [this]() { return _open; });
    }

private:
    std::mutex _mutex;
    std::condition_variable _changed;
    bool _open {false};
};

} // namespace

TEST(PreparedAssets, hands_over_once_what_a_worker_prepared) {
    JobService jobs;
    Assets assets(&jobs, "text");

    ASSERT_TRUE(assets.request("a", JobPriority::Transition, 0, fixedText("made ahead")));
    EXPECT_TRUE(assets.holds("a"));

    auto prepared = assets.take("a");

    ASSERT_TRUE(prepared);
    EXPECT_EQ("made ahead", *prepared->payload);
    EXPECT_FALSE(assets.holds("a"));
    EXPECT_FALSE(assets.take("a"));
    EXPECT_EQ(1u, assets.stats().taken);
}

TEST(PreparedAssets, prepares_nothing_ahead_without_workers) {
    Assets assets(nullptr, "text");

    EXPECT_FALSE(assets.enabled());
    EXPECT_FALSE(assets.request("a", JobPriority::Transition, 0, fixedText("never")));
    EXPECT_FALSE(assets.take("a"));
}

TEST(PreparedAssets, starts_one_asked_for_twice_only_once) {
    JobService jobs;
    Assets assets(&jobs, "text");
    std::atomic_int started {0};
    auto counted = [&started](const JobContext &) {
        ++started;
        Assets::Prepared prepared;
        prepared.payload = std::make_shared<std::string>("once");
        return prepared;
    };

    EXPECT_TRUE(assets.request("a", JobPriority::Speculative, 0, counted));
    EXPECT_TRUE(assets.request("a", JobPriority::Transition, 0, counted));
    auto prepared = assets.take("a");

    ASSERT_TRUE(prepared);
    EXPECT_EQ(1, started);
    EXPECT_EQ(1u, assets.stats().requested);
    EXPECT_EQ(1u, assets.stats().coalesced);
}

TEST(PreparedAssets, moves_one_it_is_asked_for_to_the_front_and_waits_for_it) {
    JobServiceOptions options;
    options.workers = 1;
    JobService jobs(options);
    Gate holding;
    Gate release;
    auto holder = submitJob(jobs, JobRequest {"hold", JobPriority::Demand}, [&](const JobContext &) {
        holding.open();
        release.wait();
    });
    holding.wait();
    Assets assets(&jobs, "text");
    std::mutex orderMutex;
    std::vector<std::string> order;
    auto named = [&](std::string name) {
        return [&, name](const JobContext &) {
            {
                std::lock_guard<std::mutex> lock(orderMutex);
                order.push_back(name);
            }
            Assets::Prepared prepared;
            prepared.payload = std::make_shared<std::string>(name);
            return prepared;
        };
    };
    ASSERT_TRUE(assets.request("first", JobPriority::Speculative, 0, named("first")));
    ASSERT_TRUE(assets.request("wanted", JobPriority::Speculative, 0, named("wanted")));

    // The one worker is let go once the taker has made its asset urgent.
    std::thread releaser([&]() {
        while (jobs.stats().pending[static_cast<int>(JobPriority::Demand)] == 0) {
            std::this_thread::yield();
        }
        release.open();
    });
    auto prepared = assets.take("wanted");
    releaser.join();

    ASSERT_TRUE(prepared);
    EXPECT_EQ("wanted", *prepared->payload);
    EXPECT_EQ(1u, assets.stats().waited);
    ASSERT_TRUE(assets.take("first"));
    EXPECT_EQ((std::vector<std::string> {"wanted", "first"}), order);
}

TEST(PreparedAssets, gives_nothing_for_one_whose_preparation_threw) {
    JobService jobs;
    Assets assets(&jobs, "text");

    ASSERT_TRUE(assets.request("a", JobPriority::Transition, 0, [](const JobContext &) -> Assets::Prepared {
        throw std::runtime_error("cannot be decoded");
    }));

    EXPECT_FALSE(assets.take("a"));
    EXPECT_EQ(1u, assets.stats().failed);
}

TEST(PreparedAssets, throws_away_one_read_from_a_source_that_no_longer_answers) {
    JobService jobs;
    Assets assets(&jobs, "text");
    Resources resources;
    resources.addMemERF(memErfOf("a", "underneath"), ResourceOwner::Global, ResourceSourceBucket::KeyBif);
    resources.addMemERF(memErfOf("b", "kept"), ResourceOwner::Global, ResourceSourceBucket::KeyBif);
    std::shared_ptr<IResources> detached = resources.detached({});

    ASSERT_TRUE(assets.request("a", JobPriority::Transition, 0, readText(detached, "a")));
    ASSERT_TRUE(assets.request("b", JobPriority::Transition, 0, readText(detached, "b")));
    // The game's list gains a source that answers for one of them. The
    // detached list the worker reads through does not see it.
    resources.addMemERF(memErfOf("a", "on top"), ResourceOwner::Global, ResourceSourceBucket::EncapsulatedClass1);

    EXPECT_FALSE(assets.take("a"));
    auto kept = assets.take("b");

    EXPECT_EQ(1u, assets.stats().stale);
    ASSERT_TRUE(kept);
    EXPECT_EQ("kept", *kept->payload);
    // What was read through the detached list is judged against the list it
    // was detached from, and goes on being judged there.
    EXPECT_TRUE(kept->reads.current());
    resources.addMemERF(memErfOf("b", "on top"), ResourceOwner::Global, ResourceSourceBucket::EncapsulatedClass1);
    EXPECT_FALSE(kept->reads.current());
}

TEST(PreparedAssets, counts_what_was_read_through_a_list_that_is_gone_as_out_of_date) {
    JobService jobs;
    Assets assets(&jobs, "text");
    auto resources = std::make_unique<Resources>();
    resources->addMemERF(memErfOf("a", "text"), ResourceOwner::Global);
    std::shared_ptr<IResources> detached = resources->detached({});

    ASSERT_TRUE(assets.request("a", JobPriority::Transition, 0, readText(detached, "a")));
    resources.reset();

    EXPECT_FALSE(assets.take("a"));
    EXPECT_EQ(1u, assets.stats().stale);
}

TEST(PreparedAssets, refuses_more_than_it_may_hold) {
    JobService jobs;
    Assets::Options options;
    options.maxHeld = 1;
    Assets assets(&jobs, "text", nullptr, options);

    EXPECT_TRUE(assets.request("a", JobPriority::Transition, 0, fixedText("a")));
    EXPECT_FALSE(assets.request("b", JobPriority::Transition, 0, fixedText("b")));
    EXPECT_EQ(1u, assets.stats().refused);

    // Taking one makes room.
    ASSERT_TRUE(assets.take("a"));
    EXPECT_TRUE(assets.request("b", JobPriority::Transition, 0, fixedText("b")));
}

TEST(PreparedAssets, refuses_more_once_the_ready_payload_passes_its_bound) {
    JobService jobs;
    Assets::Options options;
    options.maxReadyBytes = 4;
    Assets assets(&jobs, "text", [](const std::string &text) { return text.size(); }, options);

    ASSERT_TRUE(assets.request("a", JobPriority::Transition, 0, fixedText("12345")));
    while (assets.readyBytes() == 0) {
        std::this_thread::yield();
    }

    EXPECT_EQ(5u, assets.readyBytes());
    EXPECT_FALSE(assets.request("b", JobPriority::Transition, 0, fixedText("b")));
}

TEST(PreparedAssets, lets_go_of_what_nobody_came_for) {
    JobService jobs;
    Assets assets(&jobs, "text");
    ASSERT_TRUE(assets.request("a", JobPriority::Transition, 0, fixedText("a")));
    while (jobs.stats().done == 0) {
        std::this_thread::yield();
    }

    assets.discardUnclaimed();

    EXPECT_EQ(0u, assets.held());
    EXPECT_FALSE(assets.take("a"));
    EXPECT_EQ(1u, assets.stats().unclaimed);
}

TEST(PreparedAssets, cancel_returns_only_once_no_worker_is_preparing_anything) {
    JobService jobs;
    Assets assets(&jobs, "text");
    Gate started;
    std::atomic_bool finished {false};
    ASSERT_TRUE(assets.request("a", JobPriority::Transition, 0, [&](const JobContext &context) {
        started.open();
        while (!context.cancelled()) {
            std::this_thread::yield();
        }
        finished = true;
        return Assets::Prepared {};
    }));
    started.wait();

    assets.cancel();

    // What the worker read through may be destroyed now.
    EXPECT_TRUE(finished);
    EXPECT_EQ(0u, assets.held());
}

TEST(PreparedAssets, shows_each_finished_asset_once_while_it_stays_held) {
    JobService jobs;
    Assets assets(&jobs, "text");
    ASSERT_TRUE(assets.request("a", JobPriority::Transition, 0, fixedText("leads to b")));
    ASSERT_TRUE(assets.request("failed", JobPriority::Transition, 0, [](const JobContext &) -> Assets::Prepared {
        throw std::runtime_error("cannot be decoded");
    }));
    while (jobs.stats().done + jobs.stats().failed < 2) {
        std::this_thread::yield();
    }
    std::vector<std::string> seen;
    auto see = [&seen](const std::string &key, const std::string &payload) {
        seen.push_back(key + ": " + payload);
    };

    assets.eachNewlyReady(see);
    assets.eachNewlyReady(see);

    // Only the one that gave a payload, and only the first time.
    EXPECT_EQ((std::vector<std::string> {"a: leads to b"}), seen);
    EXPECT_TRUE(assets.holds("a"));
    ASSERT_TRUE(assets.take("a"));
}
