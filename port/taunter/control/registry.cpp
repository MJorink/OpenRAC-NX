// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The answers registry.h promises: 989snd's rules for what plays, and which copy gives way, after
// OpenGOAL's 989snd (game/sound/989snd, ISC License, Copyright (c) 2020-2026 OpenGOAL Team).

#include "taunter/control/registry.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string_view>
#include <utility>

#include "common/env.h"
#include "common/log.h"
#include "taunter/control/snapshot.h"
#include "taunter/effects/reverb.h"
#include "taunter/sequencer/library.h"

namespace openrac::taunter {
namespace {

// Full volume.
constexpr std::int32_t kFullVolume = 0x400;
// The library's words for a volume, and a pan, to keep.
constexpr std::int32_t kKeepVolume = 0x7FFF'FFFF;
constexpr std::int32_t kKeepPan = -2;

// The parts of a sound that Sounds::set_params's mask names.
constexpr std::int32_t kSetVolume = 1;
constexpr std::int32_t kSetPan = 6;       // Either of two bits.
constexpr std::int32_t kSetPitch = 0x18;  // The modifier's bit and the bend's.

// A bank sound's flags: it has an instance limit; the quieter, or the older, copy gives way.
constexpr std::uint16_t kLimited = 8;
constexpr std::uint16_t kQuieterYields = 0x10;
constexpr std::uint16_t kOlderYields = 0x20;

// Returns what an Unsupported event's `amount` stands for, for the log.
std::string_view left_out(std::uint32_t amount) {
    // Each of sequencer/library.h's.
    switch (static_cast<Unsupported>(amount)) {
        case Unsupported::NoVoice:
            return "a tone no voice was free for";
        case Unsupported::BankReference:
            return "a tone of another bank, which is not played";
        case Unsupported::ChildSound:
            return "a child sound, which is not played";
        case Unsupported::PluginMessage:
            return "a word to the game's plug-in, which has no effect";
        case Unsupported::EndlessGrains:
            return "a script without end, which was ended";
    }

    return "something the engine does not know";
}

// Returns the handle after `handle`; 0 is no handle, so the count skips it as it wraps.
std::uint32_t next_handle(std::uint32_t handle) {
    return handle == std::numeric_limits<std::uint32_t>::max() ? 1 : handle + 1;
}

}  // namespace

Registry::Registry(CommandLanes& lanes, EventQueue& events)
    : m_lanes(lanes),
      m_lane(lanes.lane(LaneId::Game)),
      m_events(events),
      m_reverb_on(env::flag(env::Var::AudioReverb)) {
    m_group_volumes.fill(kFullVolume);
}

// ---- Banks ----

std::uint32_t Registry::add_bank(std::unique_ptr<LoadedBank> bank) {
    const std::uint32_t handle = m_next_bank;

    read_events();

    // The game is told as it is for a damaged file: it has no bank.
    if (!lend_bank(handle, std::move(bank))) {
        log::warn(
            "sound: bank not loaded: {} are loaded, and the mixer still has {}",
            m_banks.size(),
            m_lent.size()
        );
        return 0;
    }

    m_next_bank = next_handle(handle);
    log::info(
        "sound: bank {} loaded, {} sounds",
        handle,
        m_banks.at(handle).bank->contents().sounds.size()
    );

    return handle;
}

bool Registry::lend_bank(std::uint32_t handle, std::unique_ptr<LoadedBank> bank) {
    const auto free = std::ranges::find(m_slot_taken, false);

    // Every place has a bank.
    if (free == m_slot_taken.end()) {
        return false;
    }

    auto* const lent = static_cast<LoadedBank*>(m_lent.lend(std::move(bank)));

    // The mixer has not given back enough of the old ones.
    if (lent == nullptr) {
        return false;
    }

    const auto slot = static_cast<std::uint32_t>(free - m_slot_taken.begin());

    *free = true;
    m_banks.emplace(handle, BankRecord{slot, lent});
    send(PutBank{slot, lent});

    return true;
}

void Registry::unload_bank(std::uint32_t bank) {
    const auto it = m_banks.find(bank);

    read_events();

    // The game may unload what it never got.
    if (it == m_banks.end()) {
        return;
    }

    // Its sounds are over at once, but for those the mixer has ended before: they are still heard.
    std::erase_if(m_sounds, [bank](const auto& entry) {
        return entry.second.bank == bank && !entry.second.mix_end;
    });
    m_slot_taken[it->second.slot] = false;
    send(PutBank{it->second.slot, nullptr});
    m_banks.erase(it);
}

// ---- Sounds ----

std::uint32_t Registry::play(
    std::uint32_t bank, std::int32_t sound, const SoundParams& params, const SoundPlace& place
) {
    const auto it = m_banks.find(bank);

    read_events();

    // No such bank, or no such sound in it.
    if (it == m_banks.end() || sound < 0
        || static_cast<std::size_t>(sound) >= it->second.bank->contents().sounds.size()) {
        return 0;
    }

    const auto number = static_cast<std::uint32_t>(sound);
    const assets::SfxSound& limits = it->second.bank->contents().sounds[number];

    // A sound without grains has nothing to play.
    if (limits.grain_count == 0) {
        return 0;
    }

    const std::int32_t volume = params.volume == kKeepVolume ? kFullVolume : params.volume;

    // A limit counts only with its flag.
    if (limits.instance_limit > 0 && (limits.flags & kLimited) != 0
        && !make_room(bank, number, limits, volume)) {
        return 0;
    }

    // Far more than any level has: the mixer has stood still for long, with no device to mix for.
    if (m_sounds.size() >= kMostSounds) {
        // Said once, until there is room again.
        if (!m_full) {
            m_log.add(
                log::Level::Warn,
                "sound: {} sounds have not ended, no more are started",
                kMostSounds
            );
            m_full = true;
        }

        return 0;
    }

    m_full = false;
    const std::uint32_t handle = m_next_sound;

    m_next_sound = next_handle(handle);
    m_sounds.insert_or_assign(handle, SoundRecord{bank, number, volume, std::nullopt});
    const auto& [right, up, front] = place.direction;

    send(
        PlaySound{
            .handle = handle,
            .slot = it->second.slot,
            .sound = number,
            .params = params,
            .distance = std::sqrt(right * right + up * up + front * front),
            .walls = place.walls,
            .blast = place.blast,
        }
    );

    return handle;
}

bool Registry::make_room(
    std::uint32_t bank, std::uint32_t sound, const assets::SfxSound& limits, std::int32_t volume
) {
    const bool quieter_yields = (limits.flags & kQuieterYields) != 0;
    const bool older_yields = (limits.flags & kOlderYields) != 0;
    std::optional<std::pair<std::uint32_t, std::int32_t>> weakest;  // Its handle and volume.
    int count = 0;

    // The copies the mix still has, the oldest first: of equal ones the first stays the weakest, and
    // the oldest is the weakest unless a quieter one may be.
    for (const auto& [handle, record] : m_sounds) {
        // Another sound, or one that is only still being heard.
        if (record.bank != bank || record.sound != sound || record.mix_end) {
            continue;
        }

        ++count;

        // The first, then any quieter one.
        if (!weakest || (quieter_yields && record.volume < weakest->second)) {
            weakest = {handle, record.volume};
        }
    }

    // There is room.
    if (count < limits.instance_limit) {
        return true;
    }

    const bool yields = weakest && ((quieter_yields && weakest->second < volume) || older_yields);

    // It is released, and plays on beside the new one until that is over.
    if (yields) {
        send(StopSound{.handle = weakest->first, .quiet = true});
    }

    return yields;
}

void Registry::place(const SoundPlace& place) {
    const auto it = m_sounds.find(place.handle);

    // Over, for the game or in the mix.
    if (it != m_sounds.end() && !it->second.mix_end) {
        send(PlaceSound{place.handle, place.direction, place.walls});
    }
}

std::uint32_t Registry::set_params(
    std::uint32_t sound, std::int32_t mask, const SoundParams& params
) {
    read_events();
    const auto it = m_sounds.find(sound);

    // Over: there is no such sound any more.
    if (it == m_sounds.end()) {
        return 0;
    }

    // Ended in the mix and still heard: it is the sound's handle, with nothing left to change.
    if (it->second.mix_end) {
        return sound;
    }

    std::int32_t parts = mask & kSetPitch;

    // A volume to keep is none to set. One below 0 is a share of 127ths, as the library has it.
    if ((mask & kSetVolume) != 0 && params.volume != kKeepVolume) {
        parts |= kSetVolume;
        it->second.volume = params.volume >= 0 ? params.volume : -kFullVolume * params.volume / 127;
    }

    // The same for a pan.
    if ((mask & kSetPan) != 0 && params.pan != kKeepPan) {
        parts |= mask & kSetPan;
    }

    // Nothing is left to say.
    if (parts != 0) {
        send(SetSound{sound, parts, params});
    }

    return sound;
}

bool Registry::playing(std::uint32_t sound) {
    read_events();

    return m_sounds.contains(sound);
}

void Registry::stop(std::uint32_t sound) {
    read_events();
    const auto it = m_sounds.find(sound);

    // The game may stop what is over.
    if (it == m_sounds.end()) {
        return;
    }

    // Over in the mix already: over for the game too, at its word.
    if (it->second.mix_end) {
        m_sounds.erase(it);
        return;
    }

    send(StopSound{sound});
}

void Registry::stop_all() {
    read_events();
    m_sounds.clear();
    m_unheard_ends.clear();
    send(StopAll{});
}

// ---- Groups and the reverb ----

void Registry::set_group_volume(std::size_t group, std::int32_t volume) {
    m_group_volumes[group] = volume;
    send(SetGroupVolume{static_cast<std::uint32_t>(group), volume});
}

void Registry::pause_groups(std::uint32_t mask) {
    send(PauseGroups{.pause = mask});
}

void Registry::continue_groups(std::uint32_t mask) {
    send(PauseGroups{.resume = mask});
}

void Registry::pause(std::uint32_t sound, bool paused) {
    read_events();
    const auto it = m_sounds.find(sound);

    // Over, for the game or in the mix.
    if (it != m_sounds.end() && !it->second.mix_end) {
        send(PauseSound{sound, paused});
    }
}

void Registry::set_register(std::int32_t number, std::int8_t value) {
    // The library's own check: it has no others.
    if (number >= 0 && number < kGlobalRegisters) {
        send(SetRegister{static_cast<std::uint32_t>(number), value});
    }
}

void Registry::set_mono(bool mono) {
    // The game may say it again and again.
    if (std::exchange(m_mono, mono) != mono) {
        send(SetMono{mono});
    }
}

void Registry::set_reverb(
    std::int32_t type, std::int32_t depth, std::int32_t delay, std::int32_t feedback
) {
    // The developer's switch: none is set then.
    const bool on = type >= 0 && type < kReverbTypes && m_reverb_on;
    const ReverbSetting before = m_reverb;

    // The delay and the feedback are 7-bit settings.
    m_reverb = {
        .type = on ? type : 0,
        .depth = depth,
        .delay = std::clamp(delay, 0, 127),
        .feedback = std::clamp(feedback, 0, 127),
    };
    send_reverb(
        m_reverb.type != before.type
        || (Reverb::has_delay(m_reverb.type) && m_reverb.delay != before.delay)
    );
}

void Registry::glide_reverb(std::int32_t depth, std::int32_t delta) {
    m_reverb.depth = depth;

    // The one that waits has the depth from its beginning.
    if (!m_reverb_waits) {
        send(GlideReverb{depth, delta});
    }
}

void Registry::set_ducker(std::size_t index, const DuckerSetting& setting) {
    m_duckers[index] = setting;
    send(SetDucker{static_cast<std::uint32_t>(index), setting});
}

void Registry::send_reverb(bool fresh) {
    // The one the mixer has, or is about to have, with new numbers.
    if (!fresh && !m_reverb_waits) {
        send(SetReverb{.keep = true, .depth = m_reverb.depth, .feedback = m_reverb.feedback});
        return;
    }

    std::unique_ptr<Reverb> effect;

    // Off needs none, and goes through whatever is out.
    if (m_reverb.type != 0) {
        m_reverb_waits = m_reverbs.size() >= kMostReverbs || m_lent.size() >= kMostLent;

        // The mixer stands still, and nobody hears which one it has.
        if (m_reverb_waits) {
            return;
        }

        effect = Reverb::make(m_reverb.type, m_reverb.delay);
    }

    LentObject* const lent = effect != nullptr ? m_lent.lend(std::move(effect)) : nullptr;

    // Counted until it comes back.
    if (lent != nullptr) {
        m_reverbs.insert(lent);
    }

    m_reverb_waits = false;
    send(SetReverb{.effect = lent, .depth = m_reverb.depth, .feedback = m_reverb.feedback});
}

// ---- The mixer's word ----

void Registry::set_unheard(UnheardFrames unheard, void* user) {
    // What has ended until now did so under the old output, and is over by its count.
    read_events();
    m_unheard = unheard;
    m_unheard_user = user;
    forget_heard();
}

void Registry::tick() {
    read_events();

    // The mixer may have given one back.
    if (m_reverb_waits) {
        send_reverb(true);
    }

    m_lent.free_late();
    m_lane.tick();
}

void Registry::send(const Action& action) {
    m_lane.send(action);

    // What was lent for commands it made needless.
    for (LentObject* const object : m_lane.take_dropped()) {
        take_back(object);
    }
}

void Registry::take_back(LentObject* object) {
    m_reverbs.erase(object);
    m_lent.take_back(object);
}

std::int64_t Registry::heard_to() const {
    // An output that mixes nothing ahead: all of it is heard.
    if (m_unheard == nullptr) {
        return std::numeric_limits<std::int64_t>::max();
    }

    // In this order: a quantum begun in between makes the count a little low, never high, so that no
    // sound is over for the game before its end is heard. For the same reason the output has to count
    // a quantum as unheard before the mixer begins it (AudioOutput::mix does).
    const std::int64_t mixed = m_lanes.mixed_to();

    return mixed - static_cast<std::int64_t>(m_unheard(m_unheard_user));
}

void Registry::read_events() {
    Event event;

    // Ends with the last event there is.
    while (m_events.read(event)) {
        // The mixer is done with a bank or an effect, whichever save state it is from.
        if (event.kind == EventKind::Retired) {
            take_back(event.object);
            continue;
        }

        // Once a kind.
        if (event.kind == EventKind::Unsupported) {
            m_log.add(
                log::Level::Verbose, "sound: sound {} has {}", event.handle, left_out(event.amount)
            );
            continue;
        }

        // As the plan has it: a recording that ran dry counts as a gap.
        if (event.kind == EventKind::Underrun) {
            m_log.add(
                log::Level::Warn,
                "sound: stream {:x} stood still for {} ms, its recording was not read in time",
                event.handle,
                event.amount / 48
            );
            continue;
        }

        // The recordings' part.
        if (event.kind == EventKind::StreamEnded) {
            m_ended_streams.push_back(event);
            continue;
        }

        // A sound's end, from before a save state was loaded.
        if (event.epoch != m_epoch) {
            continue;
        }

        const auto it = m_sounds.find(event.handle);

        // The game may have cut it meanwhile.
        if (it != m_sounds.end()) {
            it->second.mix_end = event.frame;
            m_unheard_ends.push_back(event.handle);
        }
    }

    forget_heard();
}

void Registry::forget_heard() {
    // Most calls find none: the output need not be asked.
    if (m_unheard_ends.empty()) {
        return;
    }

    const std::int64_t heard = heard_to();

    std::erase_if(m_unheard_ends, [&](std::uint32_t handle) {
        const auto it = m_sounds.find(handle);

        // Stopped by the game after its end.
        if (it == m_sounds.end()) {
            return true;
        }

        // Still to be heard.
        if (!it->second.mix_end || *it->second.mix_end > heard) {
            return false;
        }

        m_sounds.erase(it);

        return true;
    });
}

// ---- Save states ----

Snapshot Registry::snapshot() const {
    Snapshot saved{
        .next_bank = m_next_bank,
        .next_sound = m_next_sound,
        .group_volumes = m_group_volumes,
        .banks = {},
    };

    // Every bank's own file, as the game gave it.
    for (const auto& [handle, record] : m_banks) {
        saved.banks.push_back({handle, record.bank->file()});
    }

    return saved;
}

bool Registry::save_snapshot(std::span<std::uint8_t> output) {
    return write_snapshot(snapshot(), output);
}

bool Registry::load_snapshot(std::span<const std::uint8_t> input, const MakeBank& make_bank) {
    const std::optional<Snapshot> saved = read_snapshot(input);

    // Not when it is damaged.
    return saved && restore(*saved, make_bank);
}

Handles Registry::handles() const {
    Handles handles{
        .next_bank = m_next_bank,
        .next_sound = m_next_sound,
        .next_stream = 1,
        .playing = 0,
        .group_volumes = m_group_volumes,
        .banks = {},
    };

    for (const auto& [handle, record] : m_banks) {
        const std::span<const std::uint8_t> file = record.bank->file();

        handles.banks.push_back({handle, static_cast<std::uint32_t>(file.size()), checksum(file)});
    }

    return handles;
}

bool Registry::take_handles(const Handles& handles, const MakeBank& make_bank) {
    const Handles here = this->handles();
    Snapshot saved{
        .next_bank = handles.next_bank,
        .next_sound = handles.next_sound,
        .group_volumes = handles.group_volumes,
        .banks = {},
    };

    // As a save state of this program would have been with those handles.
    for (const BankHandle& bank : handles.banks) {
        const auto same = std::ranges::find_if(here.banks, [&bank](const BankHandle& own) {
            return own.size == bank.size && own.sum == bank.sum;
        });

        // The two programs are not at the same place of the game.
        if (same == here.banks.end()) {
            return false;
        }

        saved.banks.push_back({bank.handle, m_banks.at(same->handle).bank->file()});
    }

    return restore(saved, make_bank);
}

void Registry::start_afresh() {
    // Nothing of it can fail.
    (void)restore(
        {
            .next_bank = m_next_bank,
            .next_sound = m_next_sound,
            .group_volumes = m_group_volumes,
            .banks = {},
        },
        {}
    );
}

bool Registry::restore(const Snapshot& saved, const MakeBank& make_bank) {
    read_events();

    // More than there is room for beside what the mixer still has.
    if (saved.banks.size() > kBankSlots || saved.banks.size() > kMostLent - m_lent.size()) {
        return false;
    }

    std::vector<std::unique_ptr<LoadedBank>> banks;

    // Every bank is made before anything changes, so that one that is none leaves all as it was. In the
    // snapshot's order.
    for (const SnapshotBank& bank : saved.banks) {
        // The maker has said why.
        if (banks.emplace_back(make_bank(bank.file)) == nullptr) {
            return false;
        }
    }

    m_sounds.clear();
    m_unheard_ends.clear();
    m_banks.clear();
    m_slot_taken.fill(false);
    send(Reset{++m_epoch});

    // Each at its own handle: the game's memory holds it.
    for (std::size_t i = 0; i < banks.size(); ++i) {
        lend_bank(saved.banks[i].handle, std::move(banks[i]));
    }

    m_next_bank = saved.next_bank;
    m_next_sound = saved.next_sound;

    // The volumes as saved; mono, the reverb and the duckers as they are now, which a snapshot does not hold.
    for (std::size_t group = 0; group < kVolumeGroups; ++group) {
        set_group_volume(group, saved.group_volumes[group]);
    }

    // The mixer is not in mono after the Reset.
    if (m_mono) {
        send(SetMono{true});
    }

    // Nor has it a reverb or a ducker.
    send_reverb(true);

    for (std::size_t index = 0; index < kDuckers; ++index) {
        if (m_duckers[index].source >= 0) {
            send(SetDucker{static_cast<std::uint32_t>(index), m_duckers[index]});
        }
    }

    return true;
}

}  // namespace openrac::taunter
