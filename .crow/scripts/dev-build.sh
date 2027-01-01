#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (c) 2026 the OpenRAC contributors
#
# The steps of a dev build on Crow CI (.crow/dev-build-*.yaml): the launcher's installer for one
# system, then uploaded to a draft release on Forgejo (tools/forge_release.py). Each Crow step is
# a new shell, so what one step learns goes to .crow-out/env.sh and the next step reads it back.
#
#   .crow/scripts/dev-build.sh COMMAND SYSTEM
#
# SYSTEM is linux, linux-arm64 (built on x86_64), windows, macos or android. COMMAND, in the
# order a workflow runs them:
#   setup      every tool and library, from pixi.toml at pixi.lock's versions (lib.sh, setup_pixi),
#              into an environment of this checkout that the other steps use (.crow-out/env.sh)
#   version    the build's version and number (see "The build number" below)
#   sources    the games' decomps at their pins, with OpenRAC's patches
#   game       the games and their copy in the launcher's resources (on Android, its project)
#   tests      the built games' own tests, in the folder they were built in
#   hand-over  the games to a draft release of their own, for another job's installer (GAMES_FROM_JOB)
#   installer  the installers around them, signed when the keys are in the environment
#   upload     the installers (and the games' archive) to a draft release
#   warnings   the compiler warnings game and installer saw in OpenRAC's own files; fails on one
#
# With GAMES_FROM_JOB=true the games are those that another job of this commit handed over (Windows:
# windows-games.yaml builds them where the build folder stays, dev-build-windows.yaml the installers).
#
# With STABLE_VERSION=X.Y.Z it builds a stable release instead (.crow/stable-release.yaml): the
# launcher of the last dev release's commit, around the very games that dev release built
# (openrac-games-SYSTEM.tar.zst on its release, tools/release_copy.py), with version X.Y.Z. Nothing is
# committed: the version goes into this checkout only (tools/launcher_version.py).
# ls | head picks the first match of a glob; the names it reads have no newlines.
# shellcheck disable=SC2012
set -euo pipefail

command=${1:?usage: dev-build.sh COMMAND SYSTEM}
system=${2:?usage: dev-build.sh COMMAND SYSTEM}
# shellcheck source=.crow/scripts/lib.sh
. "$(dirname "${BASH_SOURCE[0]}")/lib.sh"

# The discs the games' manifests ship on this system (games/*/game.json "ship", do_game).
games=""
copy=launcher/src-tauri/resources/openrac
stable=${STABLE_VERSION:-}
games_from_job=${GAMES_FROM_JOB:-false}
dev_channel=launcher-dev-develop
forge_url=${CI_FORGE_URL:-https://git.openrac.dev}
forge_repo=${CI_REPO:-OpenRAC/OpenRAC}
releases_url=https://git.openrac.dev/OpenRAC/OpenRAC/releases
# The system without its processor, as the games' manifests name it.
os=${system%-arm64}
# Linux: the processor the launcher is for, Tauri's output folder, and what starts its programs
# here (an emulator for arm64; a plain command, so the container needs no binfmt).
machine=$(uname -m)
bundle=launcher/target/release/bundle
runner=()

case $system in
    windows)
        python_target=x86_64-pc-windows-msvc
        python_sha256=11ed9f8a6ac64fb1b5a55e40e305a6744a3f77a70863c8f8197a6e4349abc64a
        tauri_args=(build)
        ;;
    linux)
        python_target=x86_64-unknown-linux-gnu
        python_sha256=ffa8f85f1b56e88b687f08d743d817015524b86a9365fd921243132b80f1a36d
        tauri_args=(build --bundles "deb,rpm,appimage")
        ;;
    linux-arm64)
        [ "$machine" = x86_64 ] || { echo "linux-arm64 is built on x86_64 Linux" >&2; exit 1; }
        machine=aarch64
        python_target=aarch64-unknown-linux-gnu
        python_sha256=2e1ba0e7f22e01c534caebf7f09e7820322bc0d055271d3434af671e8400f96f
        tauri_args=(build --target aarch64-unknown-linux-gnu --bundles "deb,rpm,appimage")
        bundle=launcher/target/aarch64-unknown-linux-gnu/release/bundle
        runner=(qemu-aarch64-static)
        ;;
    macos)
        python_target=aarch64-apple-darwin
        python_sha256=233f8e15255b3e1d1fd47ea5dd5230dfed803f371138e896e54d98c60ae19f6f
        # The dmg comes from make_dmg, not from Tauri.
        tauri_args=(build --target universal-apple-darwin --bundles app)
        ;;
    android)
        # The host's Python, for the tools; the APK carries Chaquopy's (tools/build_android.py).
        python_target=x86_64-unknown-linux-gnu
        python_sha256=ffa8f85f1b56e88b687f08d743d817015524b86a9365fd921243132b80f1a36d
        tauri_args=(android build --apk --target aarch64 --debug)
        ;;
    *)
        echo "unknown system: $system" >&2
        exit 2
        ;;
esac

# Every tool and library from pixi.toml at pixi.lock's versions (lib.sh, setup_pixi), on every
# system and backend; macOS and Windows also get the system compiler no package carries.
do_setup() {
    setup_system_compiler
    # Install curl with WebKit before pixi can pull a newer libnghttp2 from live mirrors.
    if [ "$os" = linux ]; then system_webkit; fi
    setup_pixi
    setup_corepack
    case $system in
        linux)
            # CMake reads these when it first configures: libc++ and the compiler's runtime built
            # into the game, from pixi's Clang (its own sysroot: glibc 2.28).
            remember CXXFLAGS "$CXXFLAGS -stdlib=libc++"
            remember LDFLAGS "$LDFLAGS -stdlib=libc++ -static-libstdc++ -static-libgcc -l:libc++abi.a"
            # The AppImage tools run without FUSE inside a container.
            remember APPIMAGE_EXTRACT_AND_RUN 1
            ;;
        linux-arm64)
            # The host's flags stay as they are, for the tools a build runs; the games' own are in
            # port/cmake/toolchains/linux-arm64.cmake.
            arm64_libcxx
            remember APPIMAGE_EXTRACT_AND_RUN 1
            ;;
        android)
            setup_android_sdk
            ;;
    esac
}

# The launcher's window libraries from Ubuntu, not from pixi: Tauri's AppImage packs WebKit's
# helper programs only from the system's folders, and pixi's WebKit names its helpers at the CI
# path, so the AppImage aborted on start everywhere. A fixed snapshot of the image's release.
system_webkit() {
    local log=$out/system-webkit.log list=$out/system-webkit.list codename apt packages
    codename=$(. /etc/os-release && echo "$VERSION_CODENAME")
    if [ "$(id -u)" != 0 ] || ! command -v apt-get > /dev/null; then
        echo "the launcher's WebKitGTK needs the job's Ubuntu container (root and apt-get)" >&2
        exit 1
    fi
    # The bare image needs a trust store to reach the HTTPS snapshot. Leave curl and
    # its libraries to the snapshot so the runtime and development packages match.
    export DEBIAN_FRONTEND=noninteractive
    if [ ! -s /etc/ssl/certs/ca-certificates.crt ]; then
        retry apt-get update -qq
        retry apt-get install -y -qq --no-install-recommends ca-certificates > /dev/null
    fi
    packages=(curl pkg-config gcc libwebkit2gtk-4.1-dev libgtk-3-dev librsvg2-dev libsoup-3.0-dev libc6-dev)
    if [ "$system" = linux-arm64 ]; then
        # Ubuntu's arm64 libraries beside its own, their cross compiler, what the games' window,
        # input and sound need (pixi's are x86_64's), and the emulator that tries the results.
        dpkg --add-architecture arm64
        packages=(curl pkg-config gcc libc6-dev gcc-aarch64-linux-gnu g++-aarch64-linux-gnu qemu-user-static wayland-protocols)
        local library
        for library in libwebkit2gtk-4.1 libgtk-3 librsvg2 libsoup-3.0 libc6 libgl libegl libx11 libxext \
            libxrandr libxcursor libxi libxtst libxss libxfixes libwayland libxkbcommon libdecor-0 \
            libasound2 libpulse libpipewire-0.3 libdbus-1 libudev libusb-1.0-0 libdrm libgbm; do
            packages+=("$library-dev:arm64")
        done
    fi
    # Only this list, given to apt here: the machine's own apt sources stay as they are.
    printf 'deb https://snapshot.ubuntu.com/ubuntu/%s %s main universe\n' \
        "$ubuntu_snapshot" "$codename" "$ubuntu_snapshot" "$codename-updates" \
        "$ubuntu_snapshot" "$codename-security" > "$list"
    apt=(apt-get -q -o "Dir::Etc::SourceList=$list" -o Dir::Etc::SourceParts=-)
    if ! { retry "${apt[@]}" -o APT::Update::Error-Mode=any update \
        && retry "${apt[@]}" install -y --no-install-recommends "${packages[@]}"; } > "$log" 2>&1; then
        tail -n 100 "$log" >&2
        exit 1
    fi
    echo "launcher window: Ubuntu's WebKitGTK $(dpkg-query -W -f '${Version}' 'libwebkit2gtk-4.1-0*')"
}

# The build number: minutes from 2025-01-01 00:00 UTC to the commit time of HEAD. The same commit
# gives the same number on any CI, and it is above the GitHub run numbers (1341 and lower) that
# installed APKs carry, so Android installs a newer build over them. 1735689600 is that date in
# Unix time.
do_version() {
    local base number commit_time
    if [ -n "$stable" ]; then
        stable_source
        return
    fi
    remember GAMES_FROM_JOB "$games_from_job" # the installer and upload steps read it too
    commit_time=$(git log -1 --format=%ct HEAD)
    number=$(( (commit_time - 1735689600) / 60 ))
    base=$(launcher/scripts/dev_version.sh launcher/src-tauri/tauri.conf.json OpenRAC/OpenRAC)
    remember OPENRAC_DEV_BASE "$base"
    remember OPENRAC_DEV_NUMBER "$number"
    remember OPENRAC_DEV_COMMIT "$(git rev-parse --short=9 HEAD)"
    remember OPENRAC_RELEASE_TAG "launcher-dev-$base-dev.$number"
    remember OPENRAC_STAGING_TAG "$(staging_tag)"
    remember OPENRAC_PACKAGE_VERSION "$base-dev.$number"
    echo "version $base-dev.$number from $(git rev-parse HEAD)"
}

# Whether this build is the dev release's (release/dev), whose games a stable release carries
# too: only those say "Official" on the player's card. Any other build stays "Custom".
official_build() {
    [ "${CI_COMMIT_BRANCH:-}" = release/dev ]
}

# The draft a dev build's files wait on (forge_release.py stage): one for the dev release
# (release/dev), one per branch for a build uploaded by hand, so that one never mixes into the
# other. Only letters, digits and "-": a "." would clash with the ".meta" drafts.
staging_tag() {
    local branch=${CI_COMMIT_BRANCH:-$(git rev-parse --abbrev-ref HEAD)}
    if [ "$branch" = release/dev ]; then
        echo launcher-staging
    else
        echo "launcher-staging-branch-$(printf '%s' "$branch" | tr -c 'A-Za-z0-9-' '-')"
    fi
}

# A stable release: the dev build the dev channel names (its latest.json) and that build's commit
# (its version's tag), checked out here.
stable_source() {
    local sha dev number
    [[ $stable =~ ^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$ ]] \
        || { echo "STABLE_VERSION '$stable' is not X.Y.Z" >&2; exit 1; }
    # The version's checks now, not after hours of building (ci.sh stable_checks runs them again).
    "$(python_tools)" tools/forge.py git fetch -q --depth 1 "$forge_url/$forge_repo.git" \
        '+refs/tags/launcher-v*:refs/tags/launcher-v*'
    git tag -d "launcher-v$stable" > /dev/null 2>&1 || true
    local skip=()
    [ "${ALLOW_SKIP:-false}" != true ] || skip=(--allow-skip)
    "$(python_tools)" tools/stable_release.py check "$stable" "${skip[@]}" > /dev/null
    "$(python_tools)" tools/forge_release.py file "$dev_channel" latest.json "$out/channel.json" \
        || { echo "$dev_channel has no latest.json: make a dev release first" >&2; exit 1; }
    dev=$("$(python_tools)" -c 'import json,sys; print(json.load(open(sys.argv[1]))["version"])' "$out/channel.json")
    number=${dev##*-dev.}
    [[ $number =~ ^[0-9]+$ ]] || { echo "$dev_channel's latest.json has no -dev.N version: $dev" >&2; exit 1; }
    sha=$("$(python_tools)" tools/forge.py git ls-remote "$forge_url/$forge_repo.git" "refs/tags/launcher-dev-$dev" | cut -f1)
    [ -n "$sha" ] || { echo "no tag launcher-dev-$dev: publish a dev release again" >&2; exit 1; }
    "$(python_tools)" tools/forge.py git fetch -q --depth 1 "$forge_url/$forge_repo.git" "$sha"
    git checkout -q --detach FETCH_HEAD
    if [ "$(( ($(git log -1 --format=%ct HEAD) - 1735689600) / 60 ))" != "$number" ]; then
        echo "the tag launcher-dev-$dev is not on the commit of $dev" >&2
        exit 1
    fi
    remember OPENRAC_DEV_BASE "$stable"
    remember OPENRAC_DEV_NUMBER "$number"
    remember OPENRAC_DEV_COMMIT "$(git rev-parse --short=9 HEAD)"
    remember OPENRAC_DEV_SHA "$sha"
    remember OPENRAC_DEV_VERSION "$dev"
    remember OPENRAC_RELEASE_TAG "launcher-v$stable"
    remember OPENRAC_PACKAGE_VERSION "$stable"
    stable_draft
    echo "stable $stable: the launcher of $sha with the games of $dev"
}

# The stable draft OPENRAC_RELEASE_TAG, which says the dev release the builds took: all must take
# the same, and stable-release.yaml publishes that one (the channel may move on while they build).
# Made when the builds start, so prune keeps that dev release while they run (forge_release.py).
stable_draft() {
    printf 'source %s %s\n' "$OPENRAC_DEV_SHA" "$OPENRAC_DEV_VERSION" > "$out/stable-source.txt"
    "$(python_tools)" tools/forge_release.py draft "$OPENRAC_RELEASE_TAG" --notes-file "$out/stable-source.txt"
    [ "$("$(python_tools)" tools/forge_release.py notes "$OPENRAC_RELEASE_TAG" | tr -d '\r' | head -1)" \
        = "$(cat "$out/stable-source.txt")" ] \
        || { echo "the draft $OPENRAC_RELEASE_TAG was built from another dev release: delete the draft by hand and run again" >&2; exit 1; }
}

do_sources() {
    # A stable release takes its games from the dev release, GAMES_FROM_JOB from the other job: no decomps.
    if [ -n "$stable" ] || [ "$games_from_job" = true ]; then return; fi
    if [ "$system" = windows ] && [ "$host_cache" = true ]; then
        echo "the decomps are kept on this agent: the game step brings them up to date"
        return
    fi
    decomp_sources
}

# The program as the launcher finds it: openrac-<id>, openrac-<id>.exe, or on macOS the program in
# its application bundle, apps/openrac-<id>/<title>.app (port/cmake/MacApp.cmake).
program() {
    local app
    app=$(ls -d "$(dirname "$1")/apps/$(basename "$1")"/*.app/Contents/MacOS/* 2> /dev/null | head -1)
    if [ -n "$app" ]; then echo "$app"; elif [ -f "$1" ]; then echo "$1"; else echo "$1.exe"; fi
}

# PROGRAM starts: its --help prints its usage (it exits non-zero for --help). Its output shows
# only when it did not start (a missing library, say).
starts() {
    local said
    said=$(${runner[@]+"${runner[@]}"} "$1" --help 2>&1) || true
    grep -q "usage:" <<< "$said" || { printf '%s\n' "$said" >&2; echo "$1 does not start" >&2; exit 1; }
}

# The copy, tried: every disc's program, the
# states program, the baker and the shaders are in the copy and start, with the runtime each
# system needs.
check_copy() {
    local release=$copy/port/build/release game us states baker shaders id disc need dll lib arches arch
    game=$(program "$release/openrac-rac1-pal")
    starts "$game"
    us=$(program "$release/openrac-rac1-ntsc")
    [ -f "$us" ] || { echo "the copy carries no openrac-rac1-ntsc" >&2; exit 1; }
    starts "$us"
    states=$release/openrac-rac1-pal-states; [ -f "$states" ] || states=$states.exe
    [ -f "$states" ] || { echo "the copy carries no openrac-rac1-pal-states" >&2; exit 1; }
    starts "$states"
    for id in $games; do
        disc=$(program "$release/openrac-$id")
        [ -f "$disc" ] || { echo "the copy carries no openrac-$id" >&2; exit 1; }
        starts "$disc"
    done
    baker=$release/openrac-enhanced-baker; [ -f "$baker" ] || baker=$baker.exe
    [ -f "$baker" ] || { echo "the copy carries no openrac-enhanced-baker" >&2; exit 1; }
    ${runner[@]+"${runner[@]}"} "$baker" --help > /dev/null || { echo "openrac-enhanced-baker does not start" >&2; exit 1; }
    ${runner[@]+"${runner[@]}"} "$baker" --print-interior-profile > /dev/null || { echo "interior inference does not start" >&2; exit 1; }
    ${runner[@]+"${runner[@]}"} "$baker" --print-water-profile > /dev/null || { echo "water baking does not start" >&2; exit 1; }
    shaders=$(ls "$release"/*openrac-shaders.* 2> /dev/null | head -1)
    [ -n "$shaders" ] || { echo "the copy carries no openrac-shaders library" >&2; exit 1; }
    # A new Windows has no Microsoft C++ runtime, so each program carries one.
    if [ "$system" = windows ]; then
        for dll in msvcp140.dll msvcp140_2.dll vcruntime140.dll vcruntime140_1.dll; do
            [ -f "$release/$dll" ] || { echo "the copy carries no $dll" >&2; exit 1; }
        done
    fi
    # On macOS each game carries MoltenVK for the Vulkan renderer, in every architecture it runs.
    if [ "$system" = macos ]; then
        "$(python_tools)" tools/check_macos_rpaths.py "$release"
        for id in $games; do
            game=$(program "$release/openrac-$id")
            lib="$(dirname "$game")/../Frameworks/libMoltenVK.dylib"
            [ -f "$lib" ] || { echo "$game's bundle carries no libMoltenVK.dylib" >&2; exit 1; }
            arches=$(lipo -archs "$game")
            for arch in $arches; do
                lipo "$lib" -verify_arch "$arch" || { echo "$game's MoltenVK has no $arch slice" >&2; exit 1; }
            done
        done
    fi
    # On Linux the game asks the system for libc and libm only, and for glibc 2.35 at most.
    case $os in linux)
        readelf -d "$game" | grep NEEDED
        # A RUNPATH is read after LD_LIBRARY_PATH, where another OpenRAC's shaders can be.
        for id in $games; do
            disc=$(program "$release/openrac-$id")
            if ! readelf -d "$disc" | grep -q '(RPATH)'; then
                echo "openrac-$id has no RPATH" >&2
                exit 1
            fi
        done
        local objdump=objdump
        [ "$system" = linux ] || objdump=aarch64-linux-gnu-objdump
        need=$("$objdump" -T "$game" | grep -oE 'GLIBC_2\.[0-9]+' | sort -t. -k2 -n | tail -1)
        echo "needs $need"
        if readelf -d "$game" "$shaders" | grep -q 'libstdc++'; then
            echo "the game needs the system's libstdc++" >&2
            exit 1
        fi
        case $need in GLIBC_2.3[6-9] | GLIBC_2.[4-9]*)
            echo "the game needs a newer glibc than 2.35" >&2
            exit 1
            ;;
        esac
        ;;
    esac
}

# The build folders of this system kept on the agent's disk (lib.sh, the cache folder), so the next
# build of it only redoes what changed: Ninja and hostgen's input digests (gen/inputs.sha256) decide.
# Embree's build carries a stamp of its version and options. The workspace path never changes, so
# CMake's absolute paths stay right. One build of a system at a time uses them.
keep_build_trees() {
    [ "$host_cache" = true ] || return 0
    local tree kept
    # Next to the pixi environment: other tools make a new tree, and an old one goes with its tools.
    local trees=$OPENRAC_PIXI_ENVS/build/$system
    lock "build-$system"
    [ "$system" != windows ] || keep_lock "build-$system"
    # Its last use, for make_room (lib.sh). Gone since the setup if another job needed the room.
    mkdir -p "$trees"
    touch "$trees"
    for tree in "$@"; do
        kept=$trees/$(echo "$tree" | tr / _)
        mkdir -p "$kept" "$(dirname "$tree")"
        rm -rf "$tree"
        link_folder "$kept" "$tree"
        echo "kept on this agent: $tree"
        [ "$system" != windows ] || fresh_options "$kept"
    done
    [ "$system" = windows ] || return 0
    keep_decomps "$trees/decomps"
    echo "decomps ready after ${SECONDS}s"
    # The clone is new at each run, and so are its files' times. Ninja goes by those, and would
    # compile everything again.
    "$(python_tools)" tools/source_times.py "$trees/source-times.json"
}

# The decomps' folders kept under FOLDER: Windows needs 10 minutes to write their 160,000 files, and
# from one build to the next few of them change. Each is git's own checkout of the pinned commit,
# with OpenRAC's patches put in again.
keep_decomps() {
    local mode sha _ path url kept now stamp
    while read -r mode sha _ path; do
        [ "$mode" = 160000 ] || continue
        url=$(git config -f .gitmodules "submodule.$path.url")
        kept=$1/$(echo "$path" | tr / _)
        # As the last build left it, when neither the pin nor a patch moved.
        now="$sha $(git ls-files -s -- "$path-patches" tools/sources.py | sha256sum)"
        stamp=$kept/.git/openrac-ready
        rm -rf "$path"
        if [ "$now" = "$(cat "$stamp" 2> /dev/null)" ]; then
            link_folder "$kept" "$path"
            continue
        fi
        echo "$path: to $sha"
        [ -d "$kept/.git" ] || git init -q "$kept"
        rm -f "$stamp"
        # Left by a run that was stopped, and by the last one's patches (tools/sources.py).
        rm -f "$kept/.git/index.lock" "$kept/.git/shallow.lock" "$kept/.git/openrac-patches.json"
        git -C "$kept" config core.autocrlf false
        git -C "$kept" cat-file -e "$sha^{commit}" 2> /dev/null ||
            retry git -C "$kept" fetch -q --depth 1 "$url" "$sha"
        git -C "$kept" -c advice.detachedHead=false -c checkout.workers=8 checkout -q -f --detach "$sha"
        git -C "$kept" clean -q -ffdx
        link_folder "$kept" "$path"
        "$(python_tools)" tools/sources.py apply "${path#games/}"
        echo "$now" > "$stamp"
    done < <(git ls-files -s games)
}

# CMakeCache.txt keeps an option's first value: a new default in the CMake files did not reach a kept
# folder. So our options go when a file that sets them changed. The rest stays: Windows needs 15
# minutes to find it out again.
fresh_options() {
    local now file stamp=$1/openrac-options.sha256
    now=$(git ls-files -s -- '*CMakeLists.txt' '*.cmake' '*CMakePresets.json' tools/build_port.py \
        tools/build_android.py .crow/scripts/dev-build.sh | sha256sum)
    # A run cancelled while it configured can leave build.ninja without its rules: configured again.
    [ -f "$1/CMakeFiles/rules.ninja" ] || rm -f "$1/build.ninja"
    if [ "$now" != "$(cat "$stamp" 2> /dev/null)" ]; then
        # The help lines too: CMake wants an entry after each. No braces: an argument with
        # them loses them between two MSYS installs.
        find "$1" -name CMakeCache.txt | while read -r file; do
            sed -i -E -e '/^OPENRAC_[A-Za-z0-9_]+(-ADVANCED)?:(BOOL|STRING|PATH|FILEPATH|UNINITIALIZED|STATIC)=/d' \
                -e '/^[/][/]/d' "$file"
        done
        rm -f "$1/build.ninja" # so that tools/build_port.py configures it from the preset
        echo "$now" > "$stamp"
    fi
}

# LINK is the folder TARGET. On Windows a junction: Git for Windows' ln -s would copy the folder.
link_folder() {
    if command -v cygpath > /dev/null; then
        MSYS2_ARG_CONV_EXCL='*' cmd /c mklink /J "$(cygpath -w "$2")" "$(cygpath -w "$1")" > /dev/null
        [ -d "$2" ]
    else
        ln -s "$1" "$2"
    fi
}

# A stable release's games: the dev release's archive, every file checked against its hash.
# Dev releases made before the archive was compressed have the plain .tar.
stable_games() {
    # The release of the dev build the stable is made from (unpack checks the commit).
    local tag=launcher-dev-$OPENRAC_DEV_VERSION
    rm -f "$out/copy.tar" "$out/copy.tar.zst"
    if "$(python_tools)" tools/forge_release.py file "$tag" "openrac-games-$system.tar.zst" "$out/copy.tar.zst"; then
        zstd -d -q --rm "$out/copy.tar.zst" -o "$out/copy.tar"
    else
        "$(python_tools)" tools/forge_release.py file "$tag" "openrac-games-$system.tar" "$out/copy.tar" \
            || { echo "$tag has no openrac-games-$system.tar.zst" >&2; exit 1; }
    fi
    "$(python_tools)" tools/release_copy.py unpack "$out/copy.tar" --commit "$OPENRAC_DEV_SHA" --system "$system"
}

# The games that windows-games.yaml built from this commit and handed over, every file checked.
handed_over_games() {
    rm -f "$out/copy.tar" "$out/copy.tar.zst"
    "$(python_tools)" tools/forge_release.py file "$OPENRAC_STAGING_TAG-games" "openrac-games-$system.tar.zst" "$out/copy.tar.zst" \
        || { echo "$OPENRAC_STAGING_TAG-games has no openrac-games-$system.tar.zst" >&2; exit 1; }
    zstd -d -q "$out/copy.tar.zst" -o "$out/copy.tar"
    "$(python_tools)" tools/release_copy.py unpack "$out/copy.tar" --commit "$(git rev-parse HEAD)" --system "$system"
}

# openrac-games-SYSTEM.tar.zst: the games in one archive with every file's hash.
pack_games() {
    # shellcheck disable=SC2046
    "$(python_tools)" tools/release_copy.py pack "$out/openrac-games-$system.tar" \
        --commit "$(git rev-parse HEAD)" --system "$system" $(copy_paths)
    # Compressed, about a third of the size: the upload is most of this step's time.
    zstd -q -f --rm -T0 -10 "$out/openrac-games-$system.tar" -o "$out/openrac-games-$system.tar.zst"
}

# The games on a draft of their own: the staging draft may hold only what gets published.
do_hand_over() {
    # Part of the games would make an installer that lacks the others.
    [ -z "${BUILD_GAMES:-}" ] || { echo "BUILD_GAMES is set: only all the games are handed over" >&2; exit 1; }
    pack_games
    "$(python_tools)" tools/forge_release.py stage "$OPENRAC_STAGING_TAG-games" "$system" \
        "$(git rev-parse HEAD)" "$OPENRAC_PACKAGE_VERSION" "$out/openrac-games-$system.tar.zst"
}

# The files of the games for the archive above (release_copy.py pack).
copy_paths() {
    if [ "$system" = android ]; then
        local app=launcher/src-tauri/gen/android/app/src/main
        echo "$app/jniLibs" "$app/sdl-java" "$app/assets/openrac.zip"
    else
        echo "$copy"
    fi
}

do_game() {
    local tools_python
    if [ -n "$stable" ]; then
        stable_games
        return
    fi
    if [ "$games_from_job" = true ]; then
        handed_over_games
        return
    fi
    # The runners have no disc: games whose code comes from it build with stubs on purpose
    # (port/trespasser/translator/mips/asmc.py).
    export OPENRAC_HOSTGEN_NO_DISC=1 OPENRAC_BUILD_JOBS=all OPENRAC_BUILD_LOG=brief
    if command -v ccache > /dev/null; then
        export CMAKE_C_COMPILER_LAUNCHER=ccache CMAKE_CXX_COMPILER_LAUNCHER=ccache
        use_ccache 5G
        remote_cache
    fi
    if [ "$system" = android ]; then
        keep_build_trees port/build/android-arm64 build/android/embree
        # The libraries, SDL's Java and the copy, in the launcher's Android project.
        local build_args=(--no-apk)
        if official_build; then build_args+=(--official); fi
        tools_python=$(python_tools)
        logged game "$tools_python" tools/build_android.py "${build_args[@]}" || {
            echo "building again with a fresh configuration"
            rm -rf port/build/android-arm64/CMakeCache.txt port/build/android-arm64/CMakeFiles
            logged game "$tools_python" tools/build_android.py "${build_args[@]}"
        }
    else
        keep_build_trees port/build/standalone port/build/embree
        # The copy's own Python (tools/bundle_standalone.py).
        standalone_python "$out/python"
        tools_python=$(python_tools)
        # BUILD_GAMES: only these (a trial of windows-games.yaml).
        games=${BUILD_GAMES:-$("$tools_python" tools/openrac.py shipped "$os")}
        # A VM keeps no build tree: the sources, CMake's configure results and hostgen's output
        # come from its runner's cache server instead, when it keeps them (tools/tar_cache.py).
        local tars=""
        if [ "$host_cache" != true ]; then tars=$(pixi_tar_server); fi
        if [ -n "$tars" ]; then
            "$tools_python" tools/tar_cache.py restore "$tars" dev --preset standalone > "$out/tar-cache.txt" || true
            cat "$out/tar-cache.txt"
            if grep -q '^sources=hit' "$out/tar-cache.txt"; then export OPENRAC_CI_DEPENDENCY_SOURCES=1; fi
        fi
        local build_args=(--preset standalone --require-baker --no-install-deps)
        if official_build; then build_args+=(--official); fi
        if [ "$system" = linux-arm64 ]; then
            build_args+=(--arm64)
            # A release may build this beside the x86_64 launcher on one machine, and each build
            # plans as if the free memory were its own (tools/openrac_common/resources.py).
            export OPENRAC_BUILD_MEMORY_MB=${OPENRAC_BUILD_MEMORY_MB:-24576}
        fi
        # A configuration the cache brought that CMake cannot use is made afresh, once.
        # $games is a word list on purpose.
        # shellcheck disable=SC2086
        logged game "$tools_python" tools/build_port.py $games "${build_args[@]}" || {
            # A step of the build failed, not CMake: that would only fail again, and the folder kept
            # for the next build would lose every object in it.
            if [ "$system" = windows ] && [ "$host_cache" = true ] &&
                grep -q '^ninja: build stopped' "$out/build-log/game.log"; then
                exit 1
            fi
            echo "building again with a fresh configuration"
            rm -rf port/build/standalone/CMakeCache.txt port/build/standalone/CMakeFiles
            # shellcheck disable=SC2086
            logged game "$tools_python" tools/build_port.py $games "${build_args[@]}"
        }
        local bundled=$out/python/python/bin/python3
        [ -x "$bundled" ] || bundled=$out/python/python/python.exe
        "$tools_python" tools/bundle_standalone.py "$copy" --game-build port/build/standalone \
            --python "$out/python/python"
        ${runner[@]+"${runner[@]}"} "$bundled" "$copy/tools/extractor.py" --help > /dev/null
        ${runner[@]+"${runner[@]}"} "$bundled" "$copy/extractor/extract.py" --help > /dev/null
        check_copy
        if [ -n "$tars" ] && [ "${CI_PIPELINE_EVENT:-}" != pull_request ]; then
            "$tools_python" tools/tar_cache.py save || true
        fi
    fi
    if command -v ccache > /dev/null; then
        ccache --show-log-stats
    fi
}

# The update key and the Android key come from the environment (the signed step of a workflow).
# Without the update key Tauri makes no updater archives, as in a fork's run on GitHub.
do_installer() {
    local version base=$OPENRAC_DEV_BASE number=$OPENRAC_DEV_NUMBER create_updater=false config sig
    local endpoint keydir
    # In the checkout's own output folder, not mktemp's: on Windows pixi's git brings another
    # mktemp whose /tmp is not this shell's /tmp, so the folder it names did not exist here.
    keydir=$out/keys
    rm -rf "$keydir"
    on_exit_remove "$keydir"
    (umask 077 && mkdir "$keydir")
    rm -rf "$bundle" launcher/target/universal-apple-darwin/release/bundle
    if [ -n "${TAURI_SIGNING_PRIVATE_KEY_RAW:-}" ]; then
        printf '%s' "$TAURI_SIGNING_PRIVATE_KEY_RAW" | sed -e 's/^[[:space:]]*//' -e 's/[[:space:]]*$//' \
            > "$keydir/updater.key"
        unset TAURI_SIGNING_PRIVATE_KEY_RAW
        if [ "$system" != android ]; then
            export TAURI_SIGNING_PRIVATE_KEY=$keydir/updater.key
            # Tauri is a Windows program there: give it a Windows path.
            if command -v cygpath > /dev/null; then
                TAURI_SIGNING_PRIVATE_KEY=$(cygpath -w "$TAURI_SIGNING_PRIVATE_KEY")
            fi
            create_updater=true
        fi
    fi
    # Desktop packages keep X.Y.Z (an MSI takes no "-dev", RPM no "-"); a dev build's number goes
    # into the program, which its updater compares with. Updates come from Forgejo's releases: a
    # dev build from launcher-dev-develop, a stable release from launcher-stable.
    version=$base
    if [ -n "$stable" ]; then
        # Its version in the launcher's four files, in this checkout only (Cargo's is the one the
        # launcher tells the games).
        "$(python_tools)" tools/launcher_version.py "$stable"
        endpoint=$releases_url/download/launcher-stable/latest.json
    else
        # The launcher shows the commit, not the number (updates.ts, versionLabel).
        export OPENRAC_LAUNCHER_BUILD=dev.$number OPENRAC_LAUNCHER_COMMIT=$OPENRAC_DEV_COMMIT
        endpoint=$releases_url/download/$dev_channel/latest.json
    fi
    if [ "$system" = android ]; then
        [ -n "$stable" ] || version=$base-dev.$number
        export CARGO_PROFILE_DEV_DEBUG=0
        if [ -n "${ANDROID_KEYSTORE:-}" ]; then
            printf '%s' "$ANDROID_KEYSTORE" | base64 -d > "$keydir/openrac.jks"
            export OPENRAC_ANDROID_KEYSTORE=$keydir/openrac.jks
        fi
        unset ANDROID_KEYSTORE
    fi
    # Every build a version code of its own, above every earlier one (see do_version); a stable
    # release's is its dev release's.
    export OPENRAC_ANDROID_VERSION_CODE=$((1000000000 + number))
    # The AppImage packs Ubuntu's libfontconfig too: linuxdeploy leaves it to the player's system, and
    # the packed Pango stops at start (undefined symbol) where that one is older than it needs.
    config=$(VERSION="$version" ENDPOINT="$endpoint" CREATE="$create_updater" RPM_RELEASE="$number" \
        FONTCONFIG="/usr/lib/$machine-linux-gnu/libfontconfig.so.1" node -e '
const c = { version: process.env.VERSION,
            bundle: { createUpdaterArtifacts: process.env.CREATE === "true",
                      linux: { appimage: { files: { "/usr/lib/libfontconfig.so.1": process.env.FONTCONFIG } },
                               rpm: { release: process.env.RPM_RELEASE } } },
            plugins: { updater: { endpoints: [process.env.ENDPOINT] } } };
process.stdout.write(JSON.stringify(c));')
    echo "version $version, updates from $endpoint"
    (
        cd launcher
        export COREPACK_ENABLE_DOWNLOAD_PROMPT=0 CARGO_TERM_QUIET=true
        yarn install --immutable
        # --verbose: without it a failing bundler tool (linuxdeploy) says nothing.
        # Without SIGN: the pipeline's SIGN (true or false) makes linuxdeploy's AppImage plugin
        # sign with GPG whatever its value, and it fails with no key.
        # On Linux the launcher links Ubuntu's GTK and WebKit (system_webkit) with Ubuntu's own
        # linker and glibc, found through the system's pkg-config files only, never pixi's.
        # linuxdeploy's GTK plugin stops on Ubuntu without dpkg-architecture (dpkg-dev, not in
        # pixi): give it a small stand-in.
        if [ "$os" = linux ]; then
            shim=$(mktemp -d)
            if [ "$system" = linux-arm64 ] || ! command -v dpkg-architecture > /dev/null; then
                printf '#!/bin/sh\necho %s-linux-gnu\n' "$machine" > "$shim/dpkg-architecture"
                chmod +x "$shim/dpkg-architecture"
            fi
            # pixi's relocatable pkg-config infers /usr/lib as the prefix of Ubuntu's
            # multiarch .pc files. linuxdeploy's GTK plugin asks pkgconf first.
            ln -s /usr/bin/pkg-config "$shim/pkg-config"
            ln -s /usr/bin/pkg-config "$shim/pkgconf"
            # The plugin writes the AppImage's GTK caches with the first of these on PATH. pixi's
            # list pixi's modules (its SVG loader has another name), and GTK aborts on the first
            # SVG icon, as in the folder dialog: use Ubuntu's, which match what it packs.
            local libs=/usr/lib/$machine-linux-gnu tools=()
            tools=("$libs"/gdk-pixbuf-2.0/gdk-pixbuf-query-loaders "$libs"/libgtk-3-0*/gtk-query-immodules-3.0 "$libs"/glib-2.0/glib-compile-schemas)
            # pixi's reads x86_64 modules only.
            if [ "$system" = linux-arm64 ]; then tools+=("$libs/glib-2.0/gio-querymodules"); fi
            for tool in "${tools[@]}"; do
                [ -x "$tool" ] || { echo "missing for the AppImage: $tool" >&2; exit 1; }
                printf '#!/bin/sh\nexec %s "%s" "$@"\n' "${runner[*]-}" "$tool" > "$shim/${tool##*/}"
                chmod +x "$shim/${tool##*/}"
            done
            PKG_CONFIG_LIBDIR=/usr/lib/$machine-linux-gnu/pkgconfig:/usr/share/pkgconfig
            export PATH="$shim:$PATH" PKG_CONFIG=/usr/bin/pkg-config PKG_CONFIG_LIBDIR PKG_CONFIG_PATH="" RUSTFLAGS=""
            test -d "$(pkgconf --variable=schemasdir gio-2.0)" || {
                echo "missing GLib schemas for the AppImage" >&2
                exit 1
            }
            export CARGO_TARGET_X86_64_UNKNOWN_LINUX_GNU_LINKER=/usr/bin/cc
            if [ "$system" = linux-arm64 ]; then appimage_arm64 "$shim"; fi
        fi
        # The universal macOS app needs pixi's x86_64 Rust library. Tauri takes the targets from
        # `rustup target list` (an empty list when that fails): a stand-in lists pixi's.
        if [ "$system" = macos ]; then
            shim=$(mktemp -d)
            for target in "$(rustc --print sysroot)"/lib/rustlib/*/lib; do
                target=${target%/lib}
                echo "${target##*/} (installed)"
            done > "$shim/targets"
            printf '#!/bin/sh\ncat %q\n' "$shim/targets" > "$shim/rustup"
            chmod +x "$shim/rustup"
            export PATH="$shim:$PATH"
        fi
        # The shell's own unset, not env -u: on Windows `env` is pixi's git's (a second MSYS), the
        # likely place where TAURI_SIGNING_PRIVATE_KEY got lost before Tauri.
        (
            unset SIGN
            # Not on Linux: linuxdeploy would pack pixi's libraries instead of the system's.
            if [ -n "${CONDA_PREFIX:-}" ] && [ "$os" != linux ]; then
                export LD_LIBRARY_PATH="$CONDA_PREFIX/lib"
            fi
            if [ "$create_updater" = true ] && [ -z "${TAURI_SIGNING_PRIVATE_KEY:-}" ]; then
                echo "the update key went missing before Tauri" >&2
                exit 1
            fi
            build_installer yarn tauri "${tauri_args[@]}" --config "$config" --verbose
        )
        # A desktop build of a branch is announced as X.Y.Z-dev.<number>, and the updater refuses an
        # update whose signature names another version: sign each archive again for that one.
        if [ "$create_updater" = true ] && [ -z "$stable" ]; then
            find target -path '*/bundle/*' -name '*.sig' -print0 | while IFS= read -r -d '' sig; do
                rm "$sig"
                (
                    unset TAURI_SIGNING_PRIVATE_KEY
                    yarn tauri signer sign -f "$keydir/updater.key" \
                        -p "${TAURI_SIGNING_PRIVATE_KEY_PASSWORD:-}" --app-version "$base-dev.$number" "${sig%.sig}"
                )
            done
        fi
    )
    if [ "$system" = macos ]; then
        make_dmg "$version"
    fi
    collect "$keydir"
    if [ -n "$stable" ] || [ "$games_from_job" = true ]; then
        # The launcher's build changed none of the games it was given.
        "$(python_tools)" tools/release_copy.py verify "$out/copy.tar"
    fi
}

# What the launcher for arm64 needs beside the above: Ubuntu's cross compiler, and an AppImage made
# with x86_64's linuxdeploy. Tauri would download arm64's, which cannot run here, unless its cache
# folder has a file of that name. SHIM is a folder first on PATH.
appimage_arm64() {
    local shim=$1 downloads=$out/tauri-cache/tauri name url
    export CARGO_TARGET_AARCH64_UNKNOWN_LINUX_GNU_LINKER=aarch64-linux-gnu-gcc
    export CC_aarch64_unknown_linux_gnu=aarch64-linux-gnu-gcc CXX_aarch64_unknown_linux_gnu=aarch64-linux-gnu-g++
    # Not the host's (pixi's x86_64 headers).
    export CFLAGS_aarch64_unknown_linux_gnu="" CXXFLAGS_aarch64_unknown_linux_gnu="" PKG_CONFIG_ALLOW_CROSS=1
    # linuxdeploy asks ldd for a program's libraries: arm64's own loader answers, in the emulator.
    printf '#!/bin/sh\nexec qemu-aarch64-static /lib/ld-linux-aarch64.so.1 --list "$@"\n' > "$shim/ldd"
    chmod +x "$shim/ldd"
    # Its strip knows x86_64 only; Ubuntu's libraries are stripped already.
    export NO_STRIP=1 XDG_CACHE_HOME=$out/tauri-cache
    # A newer Tauri may take another release, and would then download arm64's.
    grep -aq "$linuxdeploy_release" node_modules/@tauri-apps/cli-linux-x64-gnu/*.node \
        || { echo "this Tauri takes another linuxdeploy than $linuxdeploy_release: set linuxdeploy_release and its SHA-256" >&2; exit 1; }
    name=linuxdeploy-$linuxdeploy_release
    mkdir -p "$downloads/$name-aarch64" "$downloads/linuxdeploy-plugin-appimage-aarch64"
    url=https://github.com/tauri-apps/binary-releases/releases/download/$name/linuxdeploy-x86_64.AppImage
    fetch "$url" "$downloads/$name-aarch64/$name-aarch64.AppImage" "$linuxdeploy_sha256"
    url=https://github.com/linuxdeploy/linuxdeploy-plugin-appimage/releases/download/continuous/linuxdeploy-plugin-appimage-x86_64.AppImage
    # No fixed release to check, as when Tauri downloads it.
    curl -sSfL --retry 5 --retry-delay 5 -o "$downloads/linuxdeploy-plugin-appimage-aarch64/linuxdeploy-plugin-appimage.AppImage" "$url"
    chmod -R +x "$downloads"
}
# The linuxdeploy of @tauri-apps/cli (LINUXDEPLOY_COMMIT_HASH in its source), and its x86_64 AppImage's SHA-256.
linuxdeploy_release=07333c6
linuxdeploy_sha256=36a2d7e274d12e1050d0e9ecfe11d339ed54720b2bec464c286d53f8b07f5c62

# The macOS dmg, made without mounting anything: Tauri's bundle_dmg.sh runs hdiutil create, which
# mounts the image, and macOS refuses that to an agent with no user session ("Operation not
# permitted"). The app and a link to Applications, as Tauri's dmg holds.
make_dmg() {
    # LZMA (ULMO), much smaller than zlib (UDZO). macOS 10.15 and later open it; the games need 12.
    local bundle=launcher/target/universal-apple-darwin/release/bundle stage dmg format=ULMO
    stage=$(mktemp -d)
    dmg="$bundle/dmg/OpenRAC Launcher_$1_universal.dmg"
    ditto "$bundle/macos/OpenRAC Launcher.app" "$stage/OpenRAC Launcher.app"
    ln -s /Applications "$stage/Applications"
    mkdir -p "$bundle/dmg"
    # hdiutil create mounts the image, which a background agent (no login session) may not do.
    # makehybrid writes it without mounting; it has crashed on some Macs, once maybe on the
    # Applications link, so the last try leaves that link out.
    if hdiutil create -volname "OpenRAC Launcher" -srcfolder "$stage" -fs HFS+ -format "$format" -ov "$dmg"; then
        :
    elif echo "hdiutil create failed: making the dmg without mounting it" >&2 &&
        hdiutil makehybrid -hfs -hfs-volume-name "OpenRAC Launcher" -ov -o "$stage.raw.dmg" "$stage"; then
        hdiutil convert "$stage.raw.dmg" -format "$format" -ov -o "$dmg"
    else
        echo "hdiutil makehybrid failed: again without the Applications link" >&2
        rm -f "$stage/Applications" "$stage.raw.dmg"
        hdiutil makehybrid -hfs -hfs-volume-name "OpenRAC Launcher" -ov -o "$stage.raw.dmg" "$stage"
        hdiutil convert "$stage.raw.dmg" -format "$format" -ov -o "$dmg"
    fi
    rm -rf "$stage" "$stage.raw.dmg"
}

# The installers in .crow-out/installers, each name without spaces (GitHub turns them into
# dots, which latest.json must match), and on Android what the APK must carry.
collect() {
    local keydir=$1 dest=$out/installers file built apk signer cert
    rm -rf "$dest" && mkdir -p "$dest"
    case $system in
        windows) set -- launcher/target/release/bundle/nsis/*.exe launcher/target/release/bundle/msi/*.msi \
            launcher/target/release/bundle/nsis/*.zip launcher/target/release/bundle/nsis/*.sig \
            launcher/target/release/bundle/msi/*.sig ;;
        linux | linux-arm64) set -- "$bundle"/deb/*.deb "$bundle"/deb/*.sig "$bundle"/rpm/*.rpm "$bundle"/rpm/*.sig \
            "$bundle"/appimage/*.AppImage "$bundle"/appimage/*.tar.gz "$bundle"/appimage/*.sig ;;
        macos) set -- launcher/target/universal-apple-darwin/release/bundle/dmg/*.dmg \
            launcher/target/universal-apple-darwin/release/bundle/macos/*.tar.gz \
            launcher/target/universal-apple-darwin/release/bundle/macos/*.sig ;;
        android)
            built=$(ls launcher/src-tauri/gen/android/app/build/outputs/apk/*/debug/*.apk | head -1)
            apk=$dest/OpenRAC.Launcher_${OPENRAC_PACKAGE_VERSION}_android-arm64-debug.apk
            cp "$built" "$apk"
            check_apk "$apk"
            signer=$(ls "$ANDROID_HOME"/build-tools/*/apksigner | sort -V | tail -1)
            cert=$("$signer" verify --print-certs "$apk" | sed -n 's/.*certificate SHA-256 digest: //p' | head -1)
            echo "APK signing certificate (SHA-256): $cert"
            if [ -f "$keydir/updater.key" ] && [ -n "${OPENRAC_ANDROID_KEYSTORE:-}" ]; then
                (cd launcher && yarn tauri signer sign -f "$keydir/updater.key" "$apk")
            fi
            ls -l "$dest"
            return
            ;;
    esac
    for file in "$@"; do
        [ -f "$file" ] || continue
        cp "$file" "$dest/$(basename "$file" | tr ' ' '.')"
    done
    [ -n "$(ls -A "$dest")" ] || { echo "no installer was built" >&2; exit 1; }
    ls -l "$dest"
}

# The APK carries the game's activity, SDL's, every library the programs need, and no debug info.
check_apk() {
    local apk=$1 lib llvm libs
    unzip -p "$apk" 'classes*.dex' | grep -ac "dev/openrac/game/GameActivity"
    unzip -p "$apk" 'classes*.dex' | grep -ac "org/libsdl/app/SDLActivity"
    for lib in libopenrac-rac1-pal.so libopenrac-rac1-pal-cli.so libopenrac-rac1-ntsc.so \
               libopenrac-rac1-ntsc-cli.so libopenrac-rac1-pal1.so libopenrac-rac1-pal1-cli.so \
               libopenrac-rac1-jp.so libopenrac-rac1-jp-cli.so libopenrac-rac2-ntsc.so libopenrac-rac2-ntsc-cli.so \
               libopenrac-rac2-pal.so libopenrac-rac2-pal-cli.so libopenrac-rac2-ntsc2.so libopenrac-rac2-ntsc2-cli.so \
               libopenrac-shaders.so libSDL3.so libc++_shared.so libopenrac-python.so libpython3.13.so \
               libhook_impl.so libmain_hook.so libfile_redirect_hook.so libgsl_alloc_hook.so \
               libopenrac_launcher_lib.so; do
        unzip -l "$apk" "lib/arm64-v8a/$lib" > /dev/null || { echo "the APK has no $lib" >&2; exit 1; }
    done
    llvm=$(ls -d "$ANDROID_NDK_HOME"/toolchains/llvm/prebuilt/*/bin | head -1)
    libs=$(mktemp -d)
    unzip -q "$apk" 'lib/arm64-v8a/*.so' -d "$libs"
    for lib in "$libs"/lib/arm64-v8a/*.so; do
        if "$llvm/llvm-readelf" -S "$lib" | grep -q '\.debug_info'; then
            echo "$(basename "$lib") carries debug information" >&2
            exit 1
        fi
    done
    du -sh "$libs"/lib/arm64-v8a/*.so | sort -h
    rm -rf "$libs"
}

# The build's files on Forgejo. A dev build's go on the staging draft OPENRAC_STAGING_TAG in place
# of this system's files from an earlier run; dev-publish publishes them. A stable build's go on
# the draft OPENRAC_RELEASE_TAG (launcher-vX.Y.Z). A published release is never changed.
do_upload() {
    local files
    files=("$out"/installers/*)
    if [ -z "$stable" ]; then
        # The games too, for a stable release made from this build (stable_games).
        if [ "$games_from_job" = true ]; then
            mv -f "$out/copy.tar.zst" "$out/openrac-games-$system.tar.zst" # the very archive, already checked
        else
            pack_games
        fi
        files+=("$out/openrac-games-$system.tar.zst")
        "$(python_tools)" tools/forge_release.py stage "$OPENRAC_STAGING_TAG" "$system" \
            "$(git rev-parse HEAD)" "$OPENRAC_PACKAGE_VERSION" "${files[@]}"
        echo "the build: $releases_url (draft $OPENRAC_STAGING_TAG)"
        return
    fi
    stable_draft
    "$(python_tools)" tools/forge_release.py upload "$OPENRAC_RELEASE_TAG" "${files[@]}"
    echo "the build: $releases_url (draft $OPENRAC_RELEASE_TAG)"
}

# The built games' own tests (label game-<id>), in the build folder they were built in.
do_tests() {
    local id labels=""
    games=${BUILD_GAMES:-$("$(python_tools)" tools/openrac.py shipped "$os")}
    for id in $games; do labels+="${labels:+|}game-$id"; done
    # Checks of one process each, which only read what was built: one after another they took 17 min.
    SDL_VIDEO_DRIVER=offscreen ctest --test-dir port/build/standalone --output-on-failure \
        --parallel 12 --no-tests=error -L "^($labels)\$"
}

say "$command, $system"
case $command in
    setup) do_setup ;;
    version) do_version ;;
    sources) do_sources ;;
    game) do_game ;;
    tests) do_tests ;;
    hand-over) do_hand_over ;;
    installer) do_installer ;;
    upload) do_upload ;;
    warnings) build_warnings --fail ;;
    *)
        echo "unknown command: $command" >&2
        exit 2
        ;;
esac
