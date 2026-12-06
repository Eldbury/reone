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

#pragma once

#include "reone/system/jobs.h"

#include "decodedcache.h"

namespace reone {

namespace resource {

struct PreparedAssetStats {
    /** Asked for and handed to a worker. */
    std::uint64_t requested {0};
    /** Asked for while already held: nothing was started again. */
    std::uint64_t coalesced {0};
    /** Not started: no workers, no room, or the service would not take it. */
    std::uint64_t refused {0};
    /** Taken and used. */
    std::uint64_t taken {0};
    /** Of those taken, how many the taker had to wait for. */
    std::uint64_t waited {0};
    /** Prepared from sources that no longer answer: thrown away. */
    std::uint64_t stale {0};
    std::uint64_t failed {0};
    std::uint64_t cancelled {0};
    /** Prepared and never asked for: thrown away. */
    std::uint64_t unclaimed {0};
};

/**
 * Assets being made ready on workers ahead of the thread that will use them.
 *
 * An asset has two halves. The first reads and decodes it, touches nothing
 * the game owns, and so can run anywhere: it reads through a detached list
 * and records what it read. The second gives it to the device, or to whatever
 * else belongs to one thread, and stays there. This holds the first half's
 * results until the second half comes for them.
 *
 * request() starts the first half on a worker; asking again for one already
 * held starts nothing and only makes it more urgent. take() is the owner
 * coming for one: it gets the payload if it is ready, waits for it if a
 * worker has it (moving it to the front first), and gets nothing if it was
 * never asked for, failed, or was read from a source that no longer answers.
 * Getting nothing is never an error: the owner makes the asset itself, as it
 * would have, so what the game sees does not depend on whether a worker got
 * there first.
 *
 * How many are held, and how many bytes of finished payload, are bounded;
 * past either, a request is refused.
 *
 * request(), take() and the rest are for the owner thread. What prepare
 * returns must not be touched by the worker afterwards.
 */
template <class Key, class Payload, class Hash = std::hash<Key>>
class PreparedAssets : boost::noncopyable {
public:
    struct Prepared {
        std::shared_ptr<Payload> payload;
        ResourceReads reads;
    };

    using Sizer = std::function<std::size_t(const Payload &)>;

    /** The bounds are choices: enough for one area's assets, and no more than a load should keep waiting in memory. */
    struct Options {
        /** How many may be held, in flight or ready. */
        std::size_t maxHeld {256};
        /** How many bytes of ready payload may be held before more are refused. */
        std::size_t maxReadyBytes {256 * 1024 * 1024};
    };

    /** No job service means nothing is ever prepared ahead. */
    PreparedAssets(IJobService *jobs, std::string name, Sizer sizer, Options options) :
        _jobs(jobs),
        _name(std::move(name)),
        _sizer(std::move(sizer)),
        _options(options) {
    }

    PreparedAssets(IJobService *jobs, std::string name, Sizer sizer = nullptr) :
        PreparedAssets(jobs, std::move(name), std::move(sizer), Options {}) {
    }

    ~PreparedAssets() {
        cancel();
    }

    bool enabled() const { return _jobs != nullptr; }

    /**
     * Starts prepare(context) on a worker, to give a Prepared. Returns
     * whether the asset is now held (started here or before).
     */
    template <class Prepare>
    bool request(const Key &key, JobPriority priority, std::uint64_t world, Prepare prepare) {
        if (!_jobs) {
            return false;
        }
        auto it = _held.find(key);
        if (it != _held.end()) {
            ++_stats.coalesced;
            if (static_cast<int>(priority) < static_cast<int>(it->second.priority)) {
                it->second.priority = priority;
                _jobs->promote(it->second.job, priority);
            }
            return true;
        }
        if (_held.size() >= _options.maxHeld || readyBytes() >= _options.maxReadyBytes) {
            ++_stats.refused;
            return false;
        }
        JobRequest request;
        request.name = _name;
        request.priority = priority;
        request.world = world;
        auto job = submitJob(*_jobs, std::move(request), std::move(prepare));
        if (job->state() == JobState::Refused) {
            ++_stats.refused;
            return false;
        }
        ++_stats.requested;
        _held.emplace(key, Held {std::move(job), priority, std::nullopt, false});
        return true;
    }

    bool holds(const Key &key) const {
        return _held.find(key) != _held.end();
    }

    /**
     * The asset, if it was prepared and what it was read from still answers.
     * One a worker has not finished is waited for. It is no longer held
     * afterwards, whatever the outcome.
     */
    std::optional<Prepared> take(const Key &key) {
        auto it = _held.find(key);
        if (it == _held.end()) {
            return std::nullopt;
        }
        auto job = std::move(it->second.job);
        _held.erase(it);
        if (!job->finished()) {
            _jobs->promote(job, JobPriority::Demand);
            _jobs->wait(job);
            ++_stats.waited;
        }
        switch (job->state()) {
        case JobState::Done:
            break;
        case JobState::Failed:
            ++_stats.failed;
            return std::nullopt;
        default:
            ++_stats.cancelled;
            return std::nullopt;
        }
        Prepared prepared = std::move(job->value());
        if (!prepared.reads.current()) {
            ++_stats.stale;
            return std::nullopt;
        }
        ++_stats.taken;
        return prepared;
    }

    /**
     * Calls seen(key, payload) once for each asset a worker has finished
     * since the last call, while it stays held. For what one asset leads to:
     * the owner asks for that next without waiting to take the first. The
     * callback must not ask this holder for anything.
     */
    template <class Seen>
    void eachNewlyReady(Seen seen) {
        for (auto &held : _held) {
            auto &entry = held.second;
            if (entry.seen || !entry.job->finished()) {
                continue;
            }
            entry.seen = true;
            if (entry.job->state() == JobState::Done && entry.job->value().payload) {
                seen(held.first, *entry.job->value().payload);
            }
        }
    }

    /** Lets go of everything held that nobody came for. */
    void discardUnclaimed() {
        for (auto &held : _held) {
            if (held.second.job->finished()) {
                ++_stats.unclaimed;
            } else {
                _jobs->cancel(held.second.job);
                ++_stats.cancelled;
            }
        }
        _held.clear();
    }

    /** Lets go of everything, and returns once no worker is preparing any of it. */
    void cancel() {
        if (!_jobs) {
            return;
        }
        std::vector<std::shared_ptr<Job>> jobs;
        for (auto &held : _held) {
            if (!held.second.job->finished()) {
                _jobs->cancel(held.second.job);
                jobs.push_back(held.second.job);
                ++_stats.cancelled;
            }
        }
        _held.clear();
        // What a job reads through is the caller's: it must not be read
        // once this returns.
        for (auto &job : jobs) {
            _jobs->wait(job);
        }
    }

    std::size_t held() const { return _held.size(); }

    /** Bytes of finished payload held, by the sizer; nothing without one. */
    std::size_t readyBytes() {
        if (!_sizer) {
            return 0;
        }
        std::size_t bytes = 0;
        for (auto &held : _held) {
            auto &entry = held.second;
            if (!entry.bytes && entry.job->state() == JobState::Done) {
                auto &payload = entry.job->value().payload;
                entry.bytes = payload ? _sizer(*payload) : 0;
            }
            bytes += entry.bytes.value_or(0);
        }
        return bytes;
    }

    const PreparedAssetStats &stats() const { return _stats; }

private:
    struct Held {
        std::shared_ptr<JobOf<Prepared>> job;
        JobPriority priority;
        std::optional<std::size_t> bytes;
        bool seen {false};
    };

    IJobService *_jobs;
    std::string _name;
    Sizer _sizer;
    Options _options;
    std::unordered_map<Key, Held, Hash> _held;
    PreparedAssetStats _stats;
};

} // namespace resource

} // namespace reone
