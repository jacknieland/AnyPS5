/*
 *  Copyright 2023 The WebRTC Project Authors. All rights reserved.
 *  Copyright 2021 The WebRTC Project Authors. All rights reserved.
 *  Copyright 2020 The WebRTC Project Authors. All rights reserved.
 *  Copyright 2017 The WebRTC Project Authors. All rights reserved.
 *  Copyright 2004 The WebRTC Project Authors. All rights reserved.
 *
 *  Use of this source code is governed by a BSD-style license
 *  that can be found in the LICENSE file in the root of the source
 *  tree. An additional intellectual property rights grant can be found
 *  in the file PATENTS.  All contributing project authors may
 *  be found in the AUTHORS file in the root of the source tree.
 */

/*
 * Copyright (c) 2011, The WebRTC project authors. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *
 *   * Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 *
 *   * Redistributions in binary form must reproduce the above copyright
 *     notice, this list of conditions and the following disclaimer in
 *     the documentation and/or other materials provided with the
 *     distribution.
 *
 *   * Neither the name of Google nor the names of its contributors may
 *     be used to endorse or promote products derived from this software
 *     without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 * "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 * LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR
 * A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT
 * HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
 * SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE,
 * DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY
 * THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
 * (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
 * OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

/* https://webrtc.googlesource.com/src/+/8d78f5de6c27b2c793039989ea381f1428fb0100/rtc_base/async_dns_resolver.cc */
/* https://webrtc.googlesource.com/src/+/8d78f5de6c27b2c793039989ea381f1428fb0100/rtc_base/async_dns_resolver.h */
/* https://webrtc.googlesource.com/src/+/8d78f5de6c27b2c793039989ea381f1428fb0100/api/async_dns_resolver.h */
/* https://webrtc.googlesource.com/src/+/8d78f5de6c27b2c793039989ea381f1428fb0100/api/task_queue/pending_task_safety_flag.h */
/* https://webrtc.googlesource.com/src/+/8d78f5de6c27b2c793039989ea381f1428fb0100/api/ref_counted_base.h */
/* https://webrtc.googlesource.com/src/+/8d78f5de6c27b2c793039989ea381f1428fb0100/rtc_base/synchronization/mutex_pthread.h */
/* https://webrtc.googlesource.com/src/+/8d78f5de6c27b2c793039989ea381f1428fb0100/rtc_base/socket_address.cc */

#include "prx/libwebrtc/libwebrtc.hpp"
#include "prx/libc/GuestStringStorage.hpp"
#include "prx/libc/include/Api.hpp"
#include "prx/libc/include/General.hpp"
#include "prx/libc/include/GuestPtr.hpp"
#include "prx/libkernel/include/Api.hpp"

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>

namespace {

constexpr std::int32_t StatusActive = 0;
constexpr std::int32_t StatusDead = 2;
constexpr std::uint8_t AnyInvocableDispose = 1;

struct ErrnoGuard {
    int savedErrno = errno;
    ~ErrnoGuard() { errno = savedErrno; }
};

void Check(int result, const char* call) {
    if (result != 0)
        throw std::runtime_error(std::string("AsyncDnsResolver: ") + call + " failed with " + std::to_string(result));
}

template<typename T> T Read(const T* pointer, const char* caller) {
    T value;
    ErrnoGuard guard;
    if (!pointer || !GuestPtr<const T>(pointer).CopyIn(value))
        throw std::invalid_argument(std::string(caller) + " requires a readable object");
    return value;
}

template<typename T> void Write(T* pointer, const T& value, const char* caller) {
    ErrnoGuard guard;
    if (!pointer || !GuestPtr<T>(pointer).CopyOut(value))
        throw std::invalid_argument(std::string(caller) + " requires a writable object");
}

void RequireWritable(void* pointer, std::size_t bytes, const char* caller) {
    ErrnoGuard guard;
    if (!pointer || !GuestWritable_nid_no_patch(pointer, bytes))
        throw std::invalid_argument(std::string(caller) + " requires a writable object");
}

void APS5_VABI EmptyManager(std::uint8_t, WebRtcAnyInvocableState*, WebRtcAnyInvocableState*) {
}

void ReleaseHostname(WebRtcGuestString& hostname) {
    if (hostname.capacity > WebRtcGuestStringInlineCapacity)
        GuestStringStorage::Deallocate(hostname.pointer, hostname.capacity + 1);
}

void DestroyResultFields(WebRtcAsyncDnsResolverResultImpl* result, const char* caller) {
    WebRtcAsyncDnsResolverResultImpl fields = Read(result, caller);
    if (fields.addresses.end < fields.addresses.begin || fields.addresses.capacityEnd < fields.addresses.end)
        throw std::invalid_argument(std::string(caller) + " requires a consistent address vector");
    if (fields.addresses.begin)
        GuestStringStorage::Deallocate(fields.addresses.begin, static_cast<std::size_t>(fields.addresses.capacityEnd - fields.addresses.begin) * sizeof(WebRtcIpAddress));
    ReleaseHostname(fields.addr.hostname);
}

void APS5_VABI DestroyResult_nid_no_patch(WebRtcAsyncDnsResolverResultImpl* result) {
    DestroyResultFields(result, "AsyncDnsResolverResultImpl::~AsyncDnsResolverResultImpl");
}

void APS5_VABI DeleteResult_nid_no_patch(WebRtcAsyncDnsResolverResultImpl* result) {
    DestroyResult_nid_no_patch(result);
    _ZdlPv_nid_postfix(result);
}

bool APS5_VABI GetResolvedAddress_nid_no_patch(const WebRtcAsyncDnsResolverResultImpl* result, std::int32_t family, WebRtcSocketAddress* addr) {
    constexpr const char* Caller = "AsyncDnsResolverResultImpl::GetResolvedAddress";
    const WebRtcAsyncDnsResolverResultImpl fields = Read(result, Caller);
    if (!addr)
        throw std::invalid_argument(std::string(Caller) + " requires an address");
    if (fields.addresses.end < fields.addresses.begin)
        throw std::invalid_argument(std::string(Caller) + " requires a consistent address vector");
    if (fields.error != 0 || fields.addresses.begin == fields.addresses.end)
        return false;
    _ZN3rtc13SocketAddressaSERKS0__nid_postfix(addr, &result->addr);
    for (const WebRtcIpAddress* address = fields.addresses.begin; address != fields.addresses.end; ++address) {
        const WebRtcIpAddress candidate = Read(address, Caller);
        if (candidate.family != family)
            continue;
        WebRtcSocketAddress resolved = Read(addr, Caller);
        resolved.ip.family = candidate.family;
        resolved.ip.address = candidate.address;
        resolved.scopeId = 0;
        Write(&addr->ip.family, resolved.ip.family, Caller);
        Write(&addr->ip.address, resolved.ip.address, Caller);
        Write(&addr->scopeId, resolved.scopeId, Caller);
        return true;
    }
    return false;
}

std::int32_t APS5_VABI GetError_nid_no_patch(const WebRtcAsyncDnsResolverResultImpl* result) {
    return Read(result, "AsyncDnsResolverResultImpl::GetError").error;
}

void* const ResultVtable[] = {
    nullptr, nullptr,
    reinterpret_cast<void*>(&DestroyResult_nid_no_patch),
    reinterpret_cast<void*>(&DeleteResult_nid_no_patch),
    reinterpret_cast<void*>(&GetResolvedAddress_nid_no_patch),
    reinterpret_cast<void*>(&GetError_nid_no_patch),
};

void APS5_VABI DestroyState_nid_no_patch(WebRtcAsyncDnsResolverState* state) {
    RequireWritable(state, sizeof(*state), "AsyncDnsResolver::State::~State");
    Check(pthread_mutex_destroy_nid_postfix(&state->mutex), "pthread_mutex_destroy");
}

void APS5_VABI DeleteState_nid_no_patch(WebRtcAsyncDnsResolverState* state) {
    DestroyState_nid_no_patch(state);
    _ZdlPv_nid_postfix(state);
}

void* const StateVtable[] = {
    nullptr, nullptr,
    reinterpret_cast<void*>(&DestroyState_nid_no_patch),
    reinterpret_cast<void*>(&DeleteState_nid_no_patch),
};

WebRtcAsyncDnsResolverState* CreateState() {
    PthreadMutexattr attribute = nullptr;
    Check(pthread_mutexattr_init_nid_postfix(&attribute), "pthread_mutexattr_init");
    WebRtcAsyncDnsResolverState hostState{StateVtable + 2, 1, nullptr, StatusActive};
    const int initialized = pthread_mutex_init_nid_postfix(&hostState.mutex, &attribute);
    const int destroyed = pthread_mutexattr_destroy_nid_postfix(&attribute);
    if (initialized == 0 && destroyed != 0)
        pthread_mutex_destroy_nid_postfix(&hostState.mutex);
    Check(initialized, "pthread_mutex_init");
    Check(destroyed, "pthread_mutexattr_destroy");
    auto* state = static_cast<WebRtcAsyncDnsResolverState*>(_Znwm_nid_postfix(sizeof(WebRtcAsyncDnsResolverState)));
    ErrnoGuard guard;
    if (!state || !GuestPtr<WebRtcAsyncDnsResolverState>(state).CopyOut(hostState)) {
        pthread_mutex_destroy_nid_postfix(&hostState.mutex);
        if (state)
            _ZdlPv_nid_postfix(state);
        throw std::invalid_argument("AsyncDnsResolver::AsyncDnsResolver could not create its state");
    }
    return state;
}

void KillState(WebRtcAsyncDnsResolverState* state) {
    RequireWritable(state, sizeof(*state), "AsyncDnsResolver::State::Kill");
    Check(pthread_mutex_lock_nid_postfix(&state->mutex), "pthread_mutex_lock");
    const bool written = GuestPtr<std::int32_t>(&state->status).CopyOut(StatusDead);
    Check(pthread_mutex_unlock_nid_postfix(&state->mutex), "pthread_mutex_unlock");
    if (!written)
        throw std::invalid_argument("AsyncDnsResolver::State::Kill requires a writable state");
}

void ReleaseState(WebRtcAsyncDnsResolverState* state) {
    RequireWritable(state, sizeof(*state), "AsyncDnsResolver::State::Release");
    if (__atomic_sub_fetch(&state->refCount, 1, __ATOMIC_ACQ_REL) != 0)
        return;
    const auto vtable = Read(&state->vtable, "AsyncDnsResolver::State::Release");
    if (vtable != StateVtable + 2)
        throw std::invalid_argument("AsyncDnsResolver::State::Release requires a state made by AsyncDnsResolver");
    DeleteState_nid_no_patch(state);
}

void ReleaseSafetyFlag(WebRtcPendingTaskSafetyFlag* flag) {
    RequireWritable(flag, sizeof(*flag), "ScopedTaskSafety::~ScopedTaskSafety");
    if (__atomic_sub_fetch(&flag->refCount, 1, __ATOMIC_ACQ_REL) == 0)
        _ZdlPv_nid_postfix(flag);
}

void APS5_VABI DestroyResolver_nid_no_patch(WebRtcAsyncDnsResolver* resolver) {
    constexpr const char* Caller = "AsyncDnsResolver::~AsyncDnsResolver";
    RequireWritable(resolver, sizeof(*resolver), Caller);
    const WebRtcAsyncDnsResolver fields = Read(resolver, Caller);
    if (!fields.state || !fields.safetyFlag || !fields.callback.manager)
        throw std::invalid_argument(std::string(Caller) + " requires a constructed resolver");
    KillState(fields.state);
    fields.callback.manager(AnyInvocableDispose, &resolver->callback.state, &resolver->callback.state);
    DestroyResultFields(&resolver->result, Caller);
    ReleaseState(fields.state);
    _ZN6webrtc21PendingTaskSafetyFlag11SetNotAliveEv_nid_postfix(fields.safetyFlag);
    ReleaseSafetyFlag(fields.safetyFlag);
}

void APS5_VABI DeleteResolver_nid_no_patch(WebRtcAsyncDnsResolver* resolver) {
    DestroyResolver_nid_no_patch(resolver);
    _ZdlPv_nid_postfix(resolver);
}

void APS5_VABI StartResolver_nid_no_patch(WebRtcAsyncDnsResolver*, const WebRtcSocketAddress*, WebRtcAnyInvocable*) {
    NotImplemented_nid_no_patch(__func__);
}

void APS5_VABI StartResolverForFamily_nid_no_patch(WebRtcAsyncDnsResolver*, const WebRtcSocketAddress*, std::int32_t, WebRtcAnyInvocable*) {
    NotImplemented_nid_no_patch(__func__);
}

const WebRtcAsyncDnsResolverResultImpl* APS5_VABI ResolverResult_nid_no_patch(const WebRtcAsyncDnsResolver* resolver) {
    if (!resolver)
        throw std::invalid_argument("AsyncDnsResolver::result requires a resolver");
    return &resolver->result;
}

void* const ResolverVtable[] = {
    nullptr, nullptr,
    reinterpret_cast<void*>(&DestroyResolver_nid_no_patch),
    reinterpret_cast<void*>(&DeleteResolver_nid_no_patch),
    reinterpret_cast<void*>(&StartResolver_nid_no_patch),
    reinterpret_cast<void*>(&StartResolverForFamily_nid_no_patch),
    reinterpret_cast<void*>(&ResolverResult_nid_no_patch),
};

}

extern "C" {

void APS5_VABI _ZN6webrtc16AsyncDnsResolverC1Ev_nid_postfix(WebRtcAsyncDnsResolver* resolver) {
    constexpr const char* Caller = "AsyncDnsResolver::AsyncDnsResolver";
    RequireWritable(resolver, sizeof(*resolver), Caller);
    WebRtcPendingTaskSafetyFlag* flag = nullptr;
    _ZN6webrtc21PendingTaskSafetyFlag6CreateEv_nid_postfix(&flag);
    WebRtcAsyncDnsResolverState* state = nullptr;
    try {
        state = CreateState();
    } catch (...) {
        _ZdlPv_nid_postfix(flag);
        throw;
    }
    WebRtcAsyncDnsResolver hostResolver{};
    hostResolver.vtable = ResolverVtable + 2;
    hostResolver.safetyFlag = flag;
    hostResolver.state = state;
    hostResolver.result.vtable = ResultVtable + 2;
    hostResolver.result.addr.hostname.capacity = WebRtcGuestStringInlineCapacity;
    hostResolver.callback.manager = &EmptyManager;
    ErrnoGuard guard;
    if (!GuestPtr<WebRtcAsyncDnsResolver>(resolver).CopyOut(hostResolver)) {
        DeleteState_nid_no_patch(state);
        _ZdlPv_nid_postfix(flag);
        throw std::invalid_argument(std::string(Caller) + " requires a writable object");
    }
}

}
