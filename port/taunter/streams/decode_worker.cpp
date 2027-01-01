// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The worker's rounds (decode_worker.h).

#include "taunter/streams/decode_worker.h"

#include <chrono>
#include <utility>

namespace openrac::taunter {
namespace {

// How long the thread rests between two looks at rings that are full, which last ten times as long. The
// mixer, which empties them, may not wake it. START VALUE.
constexpr std::chrono::milliseconds kBetweenLooks{100};

}  // namespace

DecodeWorker::DecodeWorker(const Host& host, LaterLog* log)
    : m_host(host),
      m_log(log),
      m_thread([this] { run(); }) {}

void DecodeWorker::look_at_log() {
    // As nearly always.
    if (m_log == nullptr || !m_log->waiting()) {
        return;
    }

    // The thread has ended, and the program is about to.
    if (m_ended.load(std::memory_order_acquire)) {
        m_log->write_all();
        return;
    }

    m_wake.release();
}

void DecodeWorker::add(Track& track, bool at_once) {
    // The program is ending: nobody reads it.
    if (m_stop.load(std::memory_order_acquire)) {
        track.fail();
        return;
    }

    // Here and now: the game asks about it in its next line.
    if (at_once) {
        m_here.push_back(&track);
        fill_here();
        return;
    }

    // Far more than any game asks for in a moment.
    if (!m_new.push(&track)) {
        track.fail();
        return;
    }

    m_wake.release();
}

void DecodeWorker::fill_here() {
    // Ends when every ring is full or its recording at its end.
    while (work(m_here)) {
    }
}

void DecodeWorker::hand_over() {
    // As a new one each; after stop() there is none.
    for (Track* const track : std::exchange(m_here, {})) {
        add(*track, false);
    }
}

void DecodeWorker::stop() {
    // Only once.
    if (m_stop.exchange(true, std::memory_order_acq_rel)) {
        return;
    }

    m_wake.release();
    m_thread.join();
    // From now on the game's thread writes its lines itself.
    m_ended.store(true, std::memory_order_release);

    // Those it never came to.
    while (Track* const* const track = m_new.front()) {
        (*track)->fail();
        m_new.pop();
    }

    // Nobody reads the rest any more either.
    for (Track* const track : m_here) {
        track->say_let_go();
    }

    m_here.clear();
}

bool DecodeWorker::work(std::vector<Track*>& tracks) {
    // The game frees these once it is told, so nothing here may touch them after.
    std::erase_if(tracks, [](Track* track) {
        const bool given_up = track->given_up();

        if (given_up) {
            track->say_let_go();
        }

        return given_up;
    });

    bool more = false;
    bool opening = false;

    // Those that cannot be heard yet.
    for (Track* const track : tracks) {
        if (track->state() == TrackState::Opening) {
            track->work(m_host);
            opening = true;
        }
    }

    // The others have a second and more left.
    for (Track* const track : tracks) {
        if (!opening && track->state() == TrackState::Ready) {
            more = track->work(m_host) || more;
        }
    }

    return more || opening;
}

void DecodeWorker::run() {
    std::vector<Track*> tracks;

    // Until the program ends.
    while (!m_stop.load(std::memory_order_acquire)) {
        // The new ones.
        while (Track* const* const track = m_new.front()) {
            tracks.push_back(*track);
            m_new.pop();
        }

        // The game's lines, which say when this thread was late.
        if (m_log != nullptr) {
            m_log->write_all();
        }

        // There is more to do.
        if (work(tracks)) {
            continue;
        }

        // Nothing plays: until there is something new. Else until the rings have some room again.
        if (tracks.empty()) {
            m_wake.acquire();
        } else {
            (void)m_wake.try_acquire_for(kBetweenLooks);
        }
    }

    // Nobody reads them any more.
    for (Track* const track : tracks) {
        track->say_let_go();
    }

    // The last lines.
    if (m_log != nullptr) {
        m_log->write_all();
    }
}

}  // namespace openrac::taunter
