// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The port's environment variables: one table of every OPENRAC_* variable the port reads, with
// what kind of value it takes, what holds when it is unset and a line on what it does, and the
// typed reads of them. docs/port/DEBUGGING.md documents each one, and tests/env_test.cpp checks
// that the page and the table name the same variables.
//
// The variables are read once, all together, the first time any of them is asked for, and kept
// for the life of the program: they are for development, debugging and tests, and are set before
// the program starts (a player's choice is a setting, section 16 of docs/CODING_CONVENTIONS.md).
// Each kind of value is read as the code that called getenv for it read it, which env_test pins.
// Any thread may call these functions.
//
// A variable the port does not own (DISPLAY, VULKAN_SDK) is read through system_variable, at each
// call, and is not kept.

#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace openrac::env {

// What a variable's value is.
enum class Kind : std::uint8_t {
    Flag,     // on or off: its Truth says which values turn it on
    Integer,  // a whole number in decimal
    Hex,      // a whole number in hexadecimal, with or without 0x
    Number,   // a decimal number that may have a fraction
    Text,     // a word, a list or a small script of its own syntax, which its reader parses
    Path,     // a file or a folder
};

// Which values turn a flag on. The flags were added one at a time and do not all agree: each
// keeps what its reader has always taken.
enum class Truth : std::uint8_t {
    NotAFlag,        // a variable of another kind
    Set,             // set to anything, the empty string included
    LeadingOne,      // a value that starts with 1
    One,             // the value 1 and nothing else
    NotEmpty,        // any value but the empty string
    NotEmptyOrZero,  // any value but the empty string and 0
    UnlessZero,      // anything but the value 0, unset included: on by default
};

// The variables, one per name: each enumerator is the name without OPENRAC_, in PascalCase
// (OPENRAC_GPU_BAKE is GpuBake), in the table's order, which is alphabetical by name.
enum class Var : std::uint16_t {
    AdpfOff,
    Anim,
    AnimTrace,
    AsrQuality,
    AudioBufferMs,
    AudioDump,
    AudioEffects,
    AudioFilter,
    AudioOutput,
    AudioReverb,
    AudioStats,
    AudioTicked,
    BlackClear,
    Camera,
    CameraInstanceCullOff,
    CameraLatchLog,
    CamLog,
    Clock,
    CloudShadowsOff,
    CollCheck,
    CollCheckPrint,
    CollTrace,
    ControlFrames,
    ControlMovies,
    CoopRoom,
    CoopTest,
    CrashTest,
    Data,
    Debug,
    DebugDump,
    DebugMenu,
    Denormals,
    DepthReuseOff,
    Developer,
    Direct,
    Drawer,
    DrawCoverage,
    DumpDraws,
    DumpRam,
    DumpSnapshot,
    DumpTexture,
    DumpTextures,
    EarlyLightingOff,
    EarlyUpscale,
    EffectPairsOff,
    EffectQuadsOff,
    EmbreeMaxIsa,
    Enhanced,
    FocusedPacing,
    Fps,
    FrameCost,
    FrameLog,
    Freecam,
    FurView,
    FxDump,
    GamesRoot,
    GameLightShadersOff,
    Give,
    GlApi,
    Gpu,
    GpuBake,
    GpuBakeCheck,
    GpuBreadcrumbs,
    GpuDrivenOff,
    GpuDriverDir,
    GpuDriverLibrary,
    GpuMarkers,
    GpuMaterialsOff,
    GpuPassTiming,
    Guard,
    HazeLog,
    Hdr,
    HdrFrame,
    HeroShadow,
    Hidden,
    HideFormats,
    HidePasses,
    HidePassesEvery,
    Hitch,
    HitLog,
    IdentityKey,
    InputLatency,
    Invincible,
    ItemsDebug,
    Keys,
    LauncherPid,
    LauncherVersion,
    ListStream,
    LiveGuest,
    LiveHome,
    LiveLeave,
    LiveLog,
    LivePads,
    LiveSign,
    LiveSleep,
    LiveTalk,
    Log,
    MapWatch,
    MeatProxyReview,
    MemorySums,
    Menu,
    MobyExtra,
    MobyLog,
    MobySphereCullOff,
    MotionLog,
    NativeLibraryDir,
    NoBlend,
    NoPumpFiber,
    NoRender,
    OpaqueColourBatchOff,
    OpaqueEffectsOff,
    OpaqueSpecialiseOff,
    Overlay,
    OverlayShot,
    Pacing,
    PassTape,
    PauseAt,
    Pcsx2TexturePack,
    PerfCapture,
    PickTrace,
    PlainServer,
    PlayerName,
    PlayTrace,
    PlayTraceSave,
    Press,
    Press2,
    Press3,
    Press4,
    ProbeBacklight,
    ProbeBricks,
    ProbeBrickDebug,
    ProbeDense,
    ProbeFastOff,
    ProbeGi,
    ProbeRays,
    ProbeRegions,
    ProbeSky,
    ProbeSkyIntensity,
    ProbeSpheres,
    ProbeView,
    ProfileMobyColour,
    PvsOff,
    Rac2DeathTrace,
    Rac3Backdrop,
    Rac3Bot,
    Rac3Bots,
    Rac3Chains,
    Rac3FlightLog,
    Rac3FrontDemo,
    Rac3Hero,
    Rac3LoadSeconds,
    Rac3MaxPlayers,
    Rac3MenuLog,
    Rac3Mobys,
    Rac3MpFixesLog,
    Rac3MpHostTrusted,
    Rac3MpInvitation,
    Rac3MpProbe,
    Rac3MpProbeArm,
    Rac3MpProbeDuel,
    Rac3MpProbeEvents,
    Rac3MpProbeFlags,
    Rac3MpProbeRide,
    Rac3MpProbeSpawns,
    Rac3MpProbeWarp,
    Rac3MpScreens,
    Rac3MpStock,
    Rac3MpUi,
    Rac3NetLog,
    Rac3Next,
    Rac3Profile,
    Rac4Backdrop,
    Rac4Coop,
    Rac4CoopDemo,
    Rac4CoopHeroes,
    Rac4FrontDemo,
    Rac4Language,
    Rac4LoadSeconds,
    Rac4MenuLog,
    Rac4MpDuel,
    Rac4MpPlay,
    Rac4MpRules,
    Rac4MpScript,
    Rac4NetLog,
    Rac4Next,
    Rac4Show,
    Rac4Steps,
    Rac4Texts,
    Reach,
    Record,
    RenderGraphDump,
    RenderOptOff,
    RenderThread,
    Replay,
    RoundNearest,
    SceneryLog,
    ScriptBudgetMs,
    ScrollingShadows,
    Server,
    Session,
    ShaderPackageStrict,
    ShadowAtlasOff,
    ShadowBatchOff,
    ShadowFilterReference,
    ShadowGatherOff,
    ShadowLayerReference,
    ShadowScissorOff,
    ShadowSolidOff,
    Shot,
    ShotBetween,
    ShotFrom,
    ShowMissing,
    Signer,
    SkipScenes,
    SkySpriteOrderOff,
    SlowFrame,
    SoftwareGl,
    SoftFaults,
    SoundLog,
    StateDump,
    StaticTranslucentCullOff,
    Strict,
    Stuck,
    SunDepthClamp,
    SunInstanceCullOff,
    SunReceiverCullOff,
    SunShadows,
    SunTimingDetail,
    Teleport,
    TemporalUpscaler,
    TileBased,
    TimeScale,
    Trace,
    TraceCd,
    TraceInput,
    TraceMc,
    TraceMissing,
    TraceRelocation,
    TraceSif,
    TraceThreads,
    TraceWad,
    UiColors,
    UiLog,
    Uncapped,
    UncappedUntil,
    VkBulkTextureUploadOff,
    VkPalettePartialOff,
    VkParticleTextureReuseOff,
    VkPipelineStats,
    VkRingTrimOff,
    VkSurfaceScratchOff,
    VkSurfaceScratchStats,
    VkUniformReuseOff,
    VoiceTone,
    VulkanLibrary,
    VulkanPipelineCache,
    VulkanRenderPasses,
    VulkanValidation,
    VulkanVersion,
    Walk,
    Watch,
    WaterOff,
    WaterView,
    Write,
};

// One row of the table: a variable and what a person needs to know to set it.
struct Variable {
    Var var;                       // Its enumerator, which is also its place in the table.
    std::string_view name;         // Its whole name, OPENRAC_ and the rest.
    Kind kind;                     // What its value is.
    Truth truth;                   // For a flag, which values turn it on; NotAFlag otherwise.
    std::string_view when_unset;   // What holds when it is unset, in words ("off", "1024").
    std::string_view description;  // What it does, in one line.
    // The games that read it, by their short names with a space between ("rac2 rac3"); empty when
    // the port's shared code reads it, or when it is set for every game whether read or not.
    std::string_view games = {};
};

// Returns every variable, in the table's order, for listing them and checking the table.
[[nodiscard]] std::span<const Variable> all();

// Returns the table's row of `var`.
[[nodiscard]] const Variable& variable(Var var);

// Returns the variable whose whole name (OPENRAC_ and the rest) is `name`, or nothing when the
// table has no such variable. For the C entry point (openrac/host_env.h), which names variables by
// their strings; C++ names them by their Var.
[[nodiscard]] std::optional<Var> find(std::string_view name);

// Switch only (a no-op elsewhere): puts the KEY=VALUE lines of sdmc:/switch/openrac/env.txt into
// the environment once, writing what it applied to env-applied.log. Called before the variables
// are first read, also when that first read happens in a static constructor before main.
void load_switch_file();

// Returns whether the game `game` (its short name, "rac2") reads the variable of `row`: always when
// the row names no games.
[[nodiscard]] bool read_by(const Variable& row, std::string_view game);

// Returns the variables that are set, to more than the empty string, and that `game` does not read
// (read_by), in the table's order: they do nothing in this run, which its log says.
[[nodiscard]] std::vector<Var> ignored_by(std::string_view game);

// Returns the value `var` was set to, or nothing when it is unset. The view stays valid for the
// life of the program, and its data() ends in a NUL, so it can be handed to C as a string.
[[nodiscard]] std::optional<std::string_view> value(Var var);

// Returns the Kind::Path `var` in the filesystem's native encoding, from the same startup snapshot
// as value(), or nothing when it is unset. Windows paths retain characters outside the process's
// narrow code page.
[[nodiscard]] std::optional<std::filesystem::path> path(Var var);

// Returns whether the flag `var` is on, by its row's Truth. `var` is a Kind::Flag.
[[nodiscard]] bool flag(Var var);

// Returns `var` read as a whole number, in hexadecimal for a Kind::Hex, as read_integer reads it;
// `fallback` when it is unset. `var` is a Kind::Integer or a Kind::Hex.
[[nodiscard]] std::int64_t integer(Var var, std::int64_t fallback);

// Returns `var` read as a number, as read_number reads it; `fallback` when it is unset. `var` is a
// Kind::Number.
[[nodiscard]] double number(Var var, double fallback);

// Returns the value of a variable the port does not own (DISPLAY, VULKAN_SDK), or nothing when it
// is unset. Read at each call and not kept, since the port sets some of them itself (DRI_PRIME).
[[nodiscard]] std::optional<std::string> system_variable(const char* name);

// Returns whether `value` (nothing for an unset variable) turns on a flag read by `truth`; a
// NotAFlag is never on. The reading behind flag, declared for the tests that pin it.
[[nodiscard]] bool reads_as_on(Truth truth, std::optional<std::string_view> value);

// Returns `value` read as std::strtoll reads it in `base` (10 or 16): leading spaces and a sign
// allowed, the digits up to the first other character, 0 when there are none, held to the range of
// std::int64_t. `fallback` when `value` is nothing. The reading behind integer.
[[nodiscard]] std::int64_t read_integer(
    std::optional<std::string_view> value, int base, std::int64_t fallback
);

// Returns `value` read as std::strtod reads it: leading spaces allowed, the number up to the first
// character that cannot continue it, 0 when there is none. `fallback` when `value` is nothing. The
// reading behind number.
[[nodiscard]] double read_number(std::optional<std::string_view> value, double fallback);

}  // namespace openrac::env
