/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (c) 2026 the OpenRAC contributors
 *
 * The port's sound engine (port/taunter) as the sound library's replacement
 * (lib/snd.c) and each game's command-batch flush call it: banks, sounds, volumes. The
 * window's audio output pulls openrac_sound_render. Handles are the engine's; 0 is none.
 * Thread-safe: the output renders on its own thread. */
#ifndef OPENRAC_SOUND_ENGINE_H
#define OPENRAC_SOUND_ENGINE_H

#define OPENRAC_SOUND_SNAPSHOT_SIZE (8u * 1024u * 1024u)

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 989snd's IOP commands that the port answers from a batch (the numbers the EE library sends). */
enum {
    OPENRAC_SND_PLAY_VOL_PAN_PMPB = 0x11,
    OPENRAC_SND_SET_SOUND_PARAMS = 0x21,
    OPENRAC_SND_SET_REVERB_EX = 0x50,
};

/* A bank file in host memory, or read from the disc image at sector + offset. */
uint32_t openrac_sound_load_bank(const void* bytes, size_t size);
uint32_t openrac_sound_load_bank_from_disc(uint32_t sector, uint32_t offset);
void openrac_sound_unload_bank(uint32_t bank);

uint32_t openrac_sound_play(
    uint32_t bank, int32_t sound, int32_t volume, int32_t pan, int32_t pitch_mod, int32_t pitch_bend
);
/* snd_SetSoundParams: bit 0 volume, bits 1-2 pan, bit 3 pitch modifier, bit 4 pitch bend.
 * Returns the handle while the sound plays, else 0. */
uint32_t openrac_sound_set_params(
    uint32_t sound, int32_t mask, int32_t volume, int32_t pan, int32_t pitch_mod, int32_t pitch_bend
);
int openrac_sound_playing(uint32_t sound);
/* The reverb the tones flagged for it go through (taunter/effects/reverb.h): snd_SetReverbEx(core,
 * type, depth, delay, feedback), libsd's effect types (0 off), depth 0..0x7fff; snd_AutoReverb's
 * glide of the depth over `delta` ticks. One effect serves both of the console's cores.
 * OPENRAC_AUDIO_REVERB=0 keeps it silent. */
void openrac_sound_set_reverb(
    int32_t core, int32_t type, int32_t depth, int32_t delay, int32_t feedback
);
void openrac_sound_auto_reverb(int32_t core, int32_t depth, int32_t delta);
/* The library's command 0x60, in every game's but the first's: ducker `index` (0 to 3) turns the volume groups of the
 * mask `targets` down to `level`, squared as their volumes are, while a sound or a stream of group `source` plays. The
 * way down takes `down`, the way back `up`. Numbers are 16.16; a time of 1 is 30 of the library's steps of 1/60 of a
 * second. A `source` of -1 takes the ducker away; another index changes nothing. */
void openrac_sound_set_ducker(
    uint32_t index, int32_t source, uint32_t targets, int32_t level, int32_t down, int32_t up
);
void openrac_sound_stop(uint32_t sound);
void openrac_sound_stop_all(void);
/* Pauses or continues one sound or stream, whoever paused it: a sound that is continued plays,
 * though its group was paused (snd_PauseSound, snd_ContinueSound). */
void openrac_sound_pause(uint32_t sound, int paused);
/* A register that every sound's script can read (snd_SetSFXGlobalReg): 0 to 31, a signed byte. */
void openrac_sound_set_global_register(int32_t number, int32_t value);
/* snd_SetPlaybackMode: 1 is mono, both sides alike, for the sounds and the streams; 0 (for a
 * surround decoder) and 2 (stereo) place them by their pans, as at the start. Only for the games
 * whose library is the third (rac4's and rac5's): it changes nothing in the others. */
void openrac_sound_set_playback_mode(int32_t mode);
void openrac_sound_set_master_volume(int32_t group, int32_t volume);
/* Ends the sounds and streams of the groups in `mask` (command 0x61). */
void openrac_sound_stop_groups(uint32_t mask);
void openrac_sound_pause_groups(uint32_t mask);
void openrac_sound_continue_groups(uint32_t mask);
/* A gain of the port's own on the streams of volume group `group` (0 to 1; a mod's scene ducking
 * the music, openrac_api.music_volume), over the game's volumes, eased over a tenth of a second. */
void openrac_sound_set_stream_gain(int32_t group, float gain);

/* One 989snd command from the EE's batch (u16 command, u16 size, then `size` bytes); returns the
 * IOP's reply word. Commands the port does not take yet answer 0. */
uint32_t openrac_sound_command(uint32_t command, const void* data, uint32_t size);

/* VAG streams (music, speech): a mono VAG file at a disc sector, read and decoded on a thread of
 * its own, mixed after the sounds. Handles have bit 30 set, so they are never a sound's.
 * `queue_on`: a live stream's handle to play this one after (the same stream: either handle
 * names it). Flags: 1 start paused, 4 loop, 0x20 on two voices,
 * one a side, where one in the middle would be quieter. `group`: the master volume group (1 music). */
#define OPENRAC_STREAM_TAG 0x40000000u
uint32_t openrac_stream_play(
    uint32_t sector, int32_t volume, int32_t group, uint32_t queue_on, uint32_t flags
);
/* The same in stereo from two mono VAG files of one length, the right channel's and the left's;
 * a left sector of 0 is openrac_stream_play. */
uint32_t openrac_stream_play_stereo(
    uint32_t sector,
    uint32_t left_sector,
    int32_t volume,
    int32_t group,
    uint32_t queue_on,
    uint32_t flags
);
int openrac_stream_live(uint32_t stream);
int openrac_stream_buffered(uint32_t stream);
/* Milliseconds left in the part playing (a loop: in this pass), 0 once ended; while the part is
 * still being decoded, its whole length from the VAG header. */
int32_t openrac_stream_remaining_ms(uint32_t stream);
/* The tracks a stream holds: the one playing and those queued after it (two mono files played as
 * stereo are one track); 0 once ended. */
int32_t openrac_stream_track_count(uint32_t stream);
void openrac_stream_stop(uint32_t stream); /* 0: every stream */
void openrac_stream_pause(uint32_t stream, int paused);
/* Hold background music at its current sample through a reward presentation. */
void openrac_music_hold(int held);
void openrac_stream_set_volume(uint32_t stream, int32_t volume);

/* One stream as it is now, for logs and measurements: nothing the game does may depend on it. */
typedef struct openrac_stream_state {
    uint32_t handle; /* the stream's first handle, the same for its life */
    uint32_t newest; /* its newest handle: another one once a recording is queued on it */
    int32_t group;   /* its volume group */
    uint32_t rate;   /* the newest recording's rate in hertz */
    int32_t paused;  /* nonzero while it, its group or held music waits */
    uint64_t heard;  /* the output frames (48,000 a second) it has moved on in, as heard */
} openrac_stream_state;

/* Writes the first `max` streams there are to `states`; returns how many it wrote. */
int openrac_stream_states(openrac_stream_state* states, int max);

/* Interleaved stereo, 48 kHz: the sounds and the streams, mixed in float. _float writes them to
 * `interleaved` (1 = full scale, not limited: the caller's output has the one limiter,
 * taunter/mix/limiter.h); the 16-bit form mixes, limits and converts (OPENRAC_AUDIO_TICKED,
 * tests). */
void openrac_sound_render_float(float* interleaved, size_t frames);
void openrac_sound_render(int16_t* interleaved, size_t frames);
/* While held (the port's menu holds the game), the sounds and the streams stop where they are and
 * the mix is silence: no voice, envelope or stream moves on, so they stay in step with the game. */
void openrac_sound_hold(int held);
/* Nobody hears this program: its banks load without their samples and nothing plays. Called before the
 * first of them. */
void openrac_sound_silent(void);
/* The game ran a tick. While no tick has come for a while (a level or a scene loading, any long
 * hitch), the mix is held as openrac_sound_hold holds it, so the sound waits for the picture and
 * stays in step with it. Before the first tick nothing is held. */
void openrac_sound_ticked(void);
/* How long, in nanoseconds, the mix plays on after the game's last tick before it holds: 50 ms, or
 * two ticks when the game runs slower than that, so a slow game's sound does not stop between
 * ticks. The tick clock catches up a lateness up to this. */
int64_t openrac_sound_stall_ns(void);
/* The silence, in nanoseconds, the mix played since the last call because the game stood (a stall
 * or the port's menu). The tick clock drops the same time, so the picture and the sound stay in
 * step after any stall. */
int64_t openrac_sound_take_held_ns(void);
/* The output's limiter turned `limited` frames down since its last word, to `lowest` at most: for
 * OPENRAC_AUDIO_STATS's report of the mix. */
void openrac_sound_limited(size_t limited, float lowest);

/* An output that mixes ahead of its device (taunter/output/output.h) says how many of the frames
 * rendered the device has not taken yet. The game then reads the sound back as it is heard, as it
 * does from an output that plays each frame as it is rendered: a sound or stream that ended in
 * frames not heard yet still plays, and a stream's time left counts them. NULL (the default): every
 * frame is heard as it is rendered. Called from the game's thread; `unheard` may be called from
 * any. */
void openrac_sound_set_unheard(size_t (*unheard)(void* user), void* user);

/* What a mix can be made for. The sides of the surround ones are in the order FL, FR, FC, LFE, back left
 * and right, then side left and right. */
enum {
    OPENRAC_SOUND_STEREO,
    OPENRAC_SOUND_HEADPHONES,
    OPENRAC_SOUND_SURROUND_51,
    OPENRAC_SOUND_SURROUND_71
};

/* The player's settings of the sound engine (docs/port/SETTINGS.md): the volume of each kind of sound,
 * 0 to 1, over the game's own, whether recordings are read as the console does it, and what the mix is made
 * for. The volume of everything is the caller's. */
typedef struct openrac_sound_settings {
    float effects; /* the game's sounds, and the mods' */
    float music;
    float speech;        /* and the recordings of its scenes */
    int original_filter; /* 0: the clean one */
    float movies;        /* the movies on the disc */
    float menu;          /* the port's menu */
    float chat;          /* the other players' voices */
    int output;          /* OPENRAC_SOUND_STEREO and the others */
    uint32_t effects_on; /* the effects that are on, a bit each (taunter/api/effects.h) */
} openrac_sound_settings;

void openrac_sound_apply_settings(const openrac_sound_settings* settings);

/* The mods' own sounds (openrac_mod.h, interface 1.12), mixed after the streams at the sound
 * effects' master volume (group 0, which follows the Options page's Sound volume): a sound's
 * samples (interleaved, `channels` 1 or 2, at `rate`) kept, its id returned (-1: refused); a voice
 * of it played at `volume` (1 its own) and `pitch` (1 its own speed), looped or once, its handle
 * returned (0: none free); a voice's volume and pitch changed (a volume below 0 changes nothing),
 * 1 while it plays, 0 once it has ended; a voice stopped. */
int openrac_sound_mod_add(const int16_t* samples, size_t frames, int channels, uint32_t rate);
uint32_t openrac_sound_mod_play(int sound, float volume, float pitch, int loop);
int openrac_sound_mod_set(uint32_t voice, float volume, float pitch);
void openrac_sound_mod_stop(uint32_t voice);

/* The sound of a movie that the game's own player decodes (Size Matters' Bink), for the game's
 * thread: the engine's sound of movies (taunter/api/engine.h, MovieSound), which the port's player
 * uses too. The five calls are those a movie player makes: begin, push as it decodes, ask what is
 * heard to choose the picture, stop. It has the player's volume for movies. */

/* Begins a movie: what is left of the one before is not heard any more. */
void openrac_movie_sound_begin(void);
/* Adds the movie's next `frames` frames, interleaved stereo at 48 kHz. Returns how many there
 * was room for: a third of a second when all of it is free. */
size_t openrac_movie_sound_push(const int16_t* interleaved, size_t frames);
/* The frames pushed and not mixed yet; a movie that lets them run out has a gap. In a program that
 * nobody hears there is never room for more. */
size_t openrac_movie_sound_queued(void);
/* Which second of the movie's sound is heard `ahead_ns` from now, when a picture chosen now is on
 * the screen (openrac_game_picture_delay_ns); it never goes back. In a run whose ticks make the
 * sound (OPENRAC_AUDIO_TICKED) it is what they have made. Below 0 when nothing plays the sound, or
 * the game is not run at its own pace (OPENRAC_UNCAPPED): the picture then keeps the game's
 * time. */
double openrac_movie_sound_heard(int64_t ahead_ns);
/* Ends it: what was pushed fades out at once. */
void openrac_movie_sound_stop(void);

/* Nonzero: a stream's file is read before openrac_stream_play returns, not on a thread of its own,
 * so it is ready at the same tick on every run (OPENRAC_AUDIO_TICKED, main.cpp). */
void openrac_stream_read_at_once(int at_once);

/* Stops the threads reading a track and waits for them: called before the program exits, so that
 * the globals the readers use are not taken away under them (a crash at quit, when the player
 * closed the window while a track was being read). */
void openrac_sound_stop_readers(void);

/* Fixed-size opaque payload for rebuilding loaded banks and volume groups. */
size_t openrac_sound_snapshot_size(void);
int openrac_sound_snapshot_save(void* output, size_t capacity);
int openrac_sound_snapshot_load(const void* input, size_t size);

/* Nonzero: the game is played in step with another computer (openrac/in_step.h, whose program calls
 * this with the output closed). Its ticks render the sound, openrac_sound_render_float on the
 * game's thread, and no answer to the game goes by the time; streams are read as they start. The
 * sound moves on however long a tick took, and while the port's menu is open, as it does on the
 * other computer. Said before the first bank is loaded, it begins in both programs alike. */
void openrac_sound_in_step(int in_step);
/* Two programs that play one game in step (rac4's campaign online, a match of rac5) must give the
 * game the same answers about its sounds. `save` writes the handles in use and the next ones, with a
 * checksum of each loaded bank and, while the ticks render the sound, one of what plays: the same
 * bytes in two programs mean the same answers. `load` gives this program's own banks those handles.
 * Both programs load it, the one that saved it too: it stops every sound and stream. `save` returns
 * the size, 0 when `capacity` is too small (4 KB hold the banks of any level); `load` -1, with
 * nothing changed, when a bank is not loaded here. */
size_t openrac_sound_handles_save(void* output, size_t capacity);
int openrac_sound_handles_load(const void* input, size_t size);

/* How loud a playing sound is heard here (0 to 1024), whatever volume the game gives it: a co-op game
 * online has one simulation, but each player hears it from his own hero. -1: as the game says. */
void openrac_sound_heard(uint32_t sound, int32_t volume);

#ifdef __cplusplus
}
#endif

#endif
