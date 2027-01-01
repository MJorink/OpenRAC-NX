// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The game thread's record of the banks and the sounds there are. The mixer works a little ahead, on
// its own thread; the game wants its answers at once, and the same ones as from an engine it waits
// for. So every answer comes from here: a call is checked, answered and recorded, and what the mixer
// has to do about it is sent as a command. The mixer's word that a sound has ended comes back as an
// event, which is read before each answer.
//
// When a sound is over:
//
// - in the mix, at its Ended event: it then no longer counts for its instance limit;
// - for the game, once the frame of that event is heard, that is, has left the output's ring: until
//   then it still plays, also when the game released it;
// - at once, when the game cuts it (stop_all, its bank unloaded) or stops it after its end in the mix.
//
// The device's own delay is never counted: Bluetooth must not change what the game is told.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <utility>
#include <vector>

#include "taunter/api/types.h"
#include "taunter/control/events.h"
#include "taunter/control/handles.h"
#include "taunter/control/lanes.h"
#include "taunter/control/later_log.h"
#include "taunter/control/lent_objects.h"
#include "taunter/control/loaded_bank.h"
#include "taunter/control/snapshot.h"

namespace openrac::taunter {

// The reverbs the mixer may have at once. Each is up to 560 KB. A second one is there while the
// mixer comes to it; more only when it stands still. START VALUE.
constexpr std::size_t kMostReverbs = 8;

// The registry: 989snd's calls for bank sounds, and a save state's part. The game thread's alone;
// it never waits for the mixer.
//
// Neither copyable nor movable. The lanes and the events outlive it; the mixer thread has stopped
// before it goes, since it owns the banks the mixer plays from.
class Registry {
public:
    // Makes a bank from its file. Returns null when it is none.
    using MakeBank = std::function<std::unique_ptr<LoadedBank>(std::span<const std::uint8_t> file)>;

    // Sends on the game's lane of `lanes` and reads `events`, which nobody else does.
    Registry(CommandLanes& lanes, EventQueue& events);
    Registry(const Registry&) = delete;
    Registry& operator=(const Registry&) = delete;

    // Returns the lines for the log that this thread has not the time to write; whoever has writes them.
    [[nodiscard]] LaterLog& later_log() noexcept { return m_log; }

    // Adds `bank`. Returns its handle; or 0, with a warning in the log and `bank` freed, when there is
    // no place for it. The game then has the answer it gets for a file that is no bank, and its plays
    // from handle 0 answer 0.
    std::uint32_t add_bank(std::unique_ptr<LoadedBank> bank);
    // Forgets the bank and cuts its sounds: they are over at once. One not loaded is ignored.
    void unload_bank(std::uint32_t bank);

    // Starts sound number `sound` of `bank`. Returns its handle, or 0 when the bank is not loaded,
    // there is no such sound or it is empty, its instance limit refuses it, or kMostSounds are there.
    // `place` is where it is, if somebody said.
    std::uint32_t play(
        std::uint32_t bank,
        std::int32_t sound,
        const SoundParams& params,
        const SoundPlace& place = {}
    );
    // Says where a sound is; nothing for one that is over.
    void place(const SoundPlace& place);
    // Changes what `mask` names of a sound (Sounds::set_params). Returns `sound` while it plays for
    // the game, else 0.
    std::uint32_t set_params(std::uint32_t sound, std::int32_t mask, const SoundParams& params);
    // Whether `sound` still plays for the game.
    bool playing(std::uint32_t sound);
    // Releases `sound`. It plays on for the game, and counts for its limit, until its release ends.
    void stop(std::uint32_t sound);
    // Cuts every sound: they are over at once.
    void stop_all();

    // Sets the master volume of `group`, below kVolumeGroups.
    void set_group_volume(std::size_t group, std::int32_t volume);
    // Pauses, or lets go on, the sounds of the groups whose bits `mask` has.
    void pause_groups(std::uint32_t mask);
    void continue_groups(std::uint32_t mask);
    // Pauses `sound`, or lets it go on (Sounds::pause); nothing for one that is over in the mix.
    void pause(std::uint32_t sound, bool paused);
    // Sets a register that all scripts read; nothing for one there is not.
    void set_register(std::int32_t number, std::int8_t value);
    // Has everything be alike on both sides, or not (Sounds::set_mono).
    void set_mono(bool mono);
    // Sets the reverb; a type there is not turns it off (Sounds::set_reverb).
    void set_reverb(
        std::int32_t type, std::int32_t depth, std::int32_t delay, std::int32_t feedback
    );
    // Moves its depth (Sounds::glide_reverb).
    void glide_reverb(std::int32_t depth, std::int32_t delta);
    // Sets one of the duckers (Sounds::set_ducker).
    void set_ducker(std::size_t index, const DuckerSetting& setting);

    // The output mixes ahead: `unheard` says how many frames mixed it has not played. Null: every
    // frame is heard as it is mixed.
    void set_unheard(UnheardFrames unheard, void* user);
    // Once a tick: reads the events, frees what the mixer is done with, and sends what waits.
    void tick();

    // The bank files stay valid while their banks are loaded. Restore makes new banks before
    // releasing any that the snapshot may refer to.
    [[nodiscard]] Snapshot snapshot() const;
    bool restore(const Snapshot& saved, const MakeBank& make_bank);

    // Writes the banks, the handles and the volumes to `output` (snapshot.h). Returns false when they
    // do not fit.
    bool save_snapshot(std::span<std::uint8_t> output);
    // Puts back what save_snapshot wrote, each bank made anew by `make_bank` from its file, null when it
    // is none. Every sound is cut. Returns false, with everything as it was, when `input` is damaged or
    // a bank is none.
    bool load_snapshot(std::span<const std::uint8_t> input, const MakeBank& make_bank);

    // Returns the banks' handles, the next ones and the volumes, for a program in step (Engine::save_handles). The
    // rest of it is the others'.
    [[nodiscard]] Handles handles() const;
    // Gives the banks that are loaded the handles they have in `handles`, each made anew as above, and takes the rest
    // over. Every sound is cut. Returns false, with everything as it was, when one of them is not loaded.
    bool take_handles(const Handles& handles, const MakeBank& make_bank);

    // Returns whether the game has a bank loaded.
    [[nodiscard]] bool has_banks() const { return !m_banks.empty(); }

    // Has the mixer begin anew, as a save state does that has no banks: every bank and sound is gone. The volumes,
    // mono, the reverb, the duckers and the next handles stay.
    void start_afresh();

    // Returns how many banks and effects the mixer has, or has not given back yet.
    [[nodiscard]] std::size_t lent() const { return m_lent.size(); }

    // Returns the commands that wait for the mixer beyond what its lane holds.
    [[nodiscard]] std::size_t waiting() const { return m_lane.waiting(); }

    // ---- For the recordings (recordings.h), which use the same way to the mixer ----

    // Sends `action`, for the frame of now (CommandLane::send).
    void send(const Action& action);

    // Takes `object` and returns the pointer to send, or null when too much is lent (LentObjects::lend).
    [[nodiscard]] LentObject* lend(std::unique_ptr<LentObject> object) {
        return m_lent.lend(std::move(object));
    }

    // Reads the mixer's events, and forgets the sounds that are over for the game now.
    void read_events();

    // Returns the StreamEnded events read since the last call.
    std::vector<Event> take_ended_streams() { return std::exchange(m_ended_streams, {}); }

    // Returns the frame up to which the output has played the mix.
    [[nodiscard]] std::int64_t heard_to() const;

private:
    // A bank the game has loaded.
    struct BankRecord {
        std::uint32_t slot = 0;            // Its place in the mixer.
        const LoadedBank* bank = nullptr;  // Owned by m_lent until its Retired event is read.
    };

    // A sound that is not over for the game yet.
    struct SoundRecord {
        std::uint32_t bank = 0;               // Its bank's handle.
        std::uint32_t sound = 0;              // Its number there.
        std::int32_t volume = 0;              // As last asked: the quieter copy gives way.
        std::optional<std::int64_t> mix_end;  // Where it ended in the mix, once it has.
    };

    // Forgets the sounds whose end has been heard.
    void forget_heard();
    // Sends the reverb as it is set, with a new effect when `fresh`. With kMostReverbs out it
    // waits, and tick() tries again.
    void send_reverb(bool fresh);
    // Frees `object`, which the mixer is done with or never saw.
    void take_back(LentObject* object);
    // Lends `bank` to the mixer at a free place, as `handle`. Returns false when there is no place
    // for it.
    bool lend_bank(std::uint32_t handle, std::unique_ptr<LoadedBank> bank);
    // At the instance limit, stops the copy of the sound that gives way to a new one at `volume`.
    // Returns false when none may, so that the new one does not start.
    bool make_room(
        std::uint32_t bank, std::uint32_t sound, const assets::SfxSound& limits, std::int32_t volume
    );

    CommandLanes& m_lanes;  // The engine's; it outlives this.
    CommandLane& m_lane;    // The game's of m_lanes.
    EventQueue& m_events;   // The engine's; it outlives this.
    LaterLog m_log;         // later_log()'s.
    LentObjects m_lent;     // The banks the mixer has, unloaded ones it still uses included.

    std::map<std::uint32_t, BankRecord> m_banks;  // By the game's handle.
    std::array<bool, kBankSlots> m_slot_taken{};  // Whether a bank of m_banks is in the place.
    std::map<std::uint32_t, SoundRecord>
        m_sounds;                               // By handle, which is the order they started in.
    std::vector<std::uint32_t> m_unheard_ends;  // The sounds with a mix_end.
    std::uint32_t m_next_bank = 1;              // The next bank's handle.
    std::uint32_t m_next_sound = 1;             // The next sound's handle.
    std::uint32_t m_epoch = 0;                  // The last Reset's number.
    bool m_full = false;                        // True once the log has kMostSounds reached.
    std::vector<Event> m_ended_streams;         // For take_ended_streams().

    // The reverb as the game set it.
    struct ReverbSetting {
        std::int32_t type = 0;      // libsd's, below kReverbTypes.
        std::int32_t depth = 0;     // Where a glide ends, during one.
        std::int32_t delay = 0;     // 0 to 127.
        std::int32_t feedback = 0;  // 0 to 127.
    };

    // What a loaded save state sends again.
    std::array<std::int32_t, kVolumeGroups> m_group_volumes{};  // As the game last set them.
    ReverbSetting m_reverb;
    std::array<DuckerSetting, kDuckers> m_duckers{};  // As the game set them.
    bool m_mono = false;                              // set_mono()'s.
    std::set<const LentObject*> m_reverbs;            // Of m_lent, the reverbs.
    const bool m_reverb_on;                           // OPENRAC_AUDIO_REVERB, a developer's switch.
    bool m_reverb_waits = false;  // True while the mixer has too many to get another.

    UnheardFrames m_unheard = nullptr;  // The output's count; null when it does not mix ahead.
    void* m_unheard_user = nullptr;     // What it is called with; the output's.
};

}  // namespace openrac::taunter
