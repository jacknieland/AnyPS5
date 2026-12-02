#pragma once

#include "SceTypes.hpp"
#include "prx/libwebrtc/include/IpAddress.hpp"
#include "prx/libwebrtc/include/PendingTaskSafetyFlag.hpp"
#include "prx/libwebrtc/include/SocketAddress.hpp"
#include "prx/libwebrtc/include/Thread.hpp"

#include <cstddef>
#include <cstdint>

struct WebRtcAsyncDnsResolverState {
    void* const* vtable;
    std::int32_t refCount;
    PthreadMutex mutex;
    std::int32_t status;
};

static_assert(sizeof(WebRtcAsyncDnsResolverState) == 32);
static_assert(offsetof(WebRtcAsyncDnsResolverState, refCount) == 8);
static_assert(offsetof(WebRtcAsyncDnsResolverState, mutex) == 16);
static_assert(offsetof(WebRtcAsyncDnsResolverState, status) == 24);

struct WebRtcIpAddressVector {
    WebRtcIpAddress* begin;
    WebRtcIpAddress* end;
    WebRtcIpAddress* capacityEnd;
};

static_assert(sizeof(WebRtcIpAddressVector) == 24);
static_assert(offsetof(WebRtcIpAddressVector, end) == 8);
static_assert(offsetof(WebRtcIpAddressVector, capacityEnd) == 16);

struct WebRtcAsyncDnsResolverResultImpl {
    void* const* vtable;
    WebRtcSocketAddress addr;
    WebRtcIpAddressVector addresses;
    std::int32_t error;
};

static_assert(sizeof(WebRtcAsyncDnsResolverResultImpl) == 128);
static_assert(offsetof(WebRtcAsyncDnsResolverResultImpl, addr) == 8);
static_assert(offsetof(WebRtcAsyncDnsResolverResultImpl, addresses) == 96);
static_assert(offsetof(WebRtcAsyncDnsResolverResultImpl, error) == 120);

struct WebRtcAsyncDnsResolver {
    void* const* vtable;
    WebRtcPendingTaskSafetyFlag* safetyFlag;
    WebRtcAsyncDnsResolverState* state;
    WebRtcAsyncDnsResolverResultImpl result;
    WebRtcAnyInvocable callback;
};

static_assert(sizeof(WebRtcAsyncDnsResolver) == 192);
static_assert(alignof(WebRtcAsyncDnsResolver) == 16);
static_assert(offsetof(WebRtcAsyncDnsResolver, safetyFlag) == 8);
static_assert(offsetof(WebRtcAsyncDnsResolver, state) == 16);
static_assert(offsetof(WebRtcAsyncDnsResolver, result) == 24);
static_assert(offsetof(WebRtcAsyncDnsResolver, callback) == 160);
