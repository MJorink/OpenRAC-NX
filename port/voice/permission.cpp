// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (c) 2026 the OpenRAC contributors
//
// The microphone's lease and permission (permission.h); on Apple's systems the latter is permission.mm's.

#include "permission.h"

#ifdef _WIN32
#include <windows.h>
#elif defined(__ANDROID__)
#include <jni.h>

#include <SDL3/SDL_system.h>
#else
#include <fcntl.h>
#include <string>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace openrac::voice {

CaptureLease::CaptureLease() {
#ifdef _WIN32
    m_lock = CreateMutexW(nullptr, FALSE, L"Local\\OpenRACVoiceCapture");
    m_owned = m_lock != nullptr && GetLastError() != ERROR_ALREADY_EXISTS;
#elif defined(__ANDROID__) || defined(__ENVIRONMENT_IPHONE_OS_VERSION_MIN_REQUIRED__)
    // A phone runs one game at a time.
    m_owned = true;
#else
    const std::string path = "/tmp/openrac-voice-" + std::to_string(getuid()) + ".lock";

    // Read and write for the user alone.
    m_lock = ::open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
    m_owned = m_lock >= 0 && flock(m_lock, LOCK_EX | LOCK_NB) == 0;
#endif
}

CaptureLease::~CaptureLease() {
#ifdef _WIN32
    if (m_lock != nullptr) {
        CloseHandle(m_lock);
    }
#elif !defined(__ANDROID__)
    if (m_lock >= 0) {
        ::close(m_lock);
    }
#endif
}

#ifndef __APPLE__
Permission microphone_permission(bool request) {
#ifdef __ANDROID__
    auto* const env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
    auto* const activity = static_cast<jobject>(SDL_GetAndroidActivity());

    // The activity is not there while the app is in the background.
    if (env == nullptr || activity == nullptr) {
        return Permission::Paused;
    }

    jclass type = env->GetObjectClass(activity);
    auto* const method = env->GetMethodID(type, "voicePermission", "(Z)I");
    // 0 pending, 1 allowed, 2 denied, 3 paused.
    const int result = method != nullptr
                           ? env->CallIntMethod(activity, method, request ? JNI_TRUE : JNI_FALSE)
                           : 2;

    if (env->ExceptionCheck() != 0) {
        env->ExceptionClear();
    }

    env->DeleteLocalRef(type);
    env->DeleteLocalRef(activity);

    return result == 1   ? Permission::Allowed
           : result == 0 ? Permission::Pending
           : result == 3 ? Permission::Paused
                         : Permission::Denied;
#else
    // No question to ask here; a microphone Windows keeps back does not open.
    (void)request;

    return Permission::Allowed;
#endif
}
#endif

}  // namespace openrac::voice
