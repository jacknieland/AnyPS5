#include "prx/libwebrtc/libwebrtc.hpp"
#include "prx/libkernel/include/Api.hpp"
#include "prx/libc/include/Api.hpp"
#include "prx/libc/include/ApplicationHeap.hpp"

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <sys/mman.h>
#include <unistd.h>
#endif
#include <source_location>
#include <stdexcept>
#include <initializer_list>
#include <thread>
#include <unordered_map>

namespace {

constexpr int Ebusy = 16;
constexpr std::int32_t StatusActive = 0;
constexpr std::int32_t StatusDead = 2;

std::unordered_map<void*, std::size_t> allocations;

void Require(bool condition, std::source_location location = std::source_location::current()) {
    if (condition) return;
    std::fprintf(stderr, "libwebrtc AsyncDnsResolver check failed at line %u\n", location.line());
    std::abort();
}

void* APS5_VABI Allocate_nid_no_patch(std::size_t size) {
    auto* pointer = std::malloc(size);
    allocations.emplace(pointer, size);
    return pointer;
}

void APS5_VABI Free_nid_no_patch(void* pointer) {
    Require(allocations.erase(pointer) == 1);
    std::free(pointer);
}

void* APS5_VABI Calloc_nid_no_patch(std::size_t count, std::size_t size) { return std::calloc(count, size); }
void* APS5_VABI Reallocate_nid_no_patch(void* pointer, std::size_t size) { return std::realloc(pointer, size); }
void* APS5_VABI Align_nid_no_patch(std::size_t, std::size_t size) { return Allocate_nid_no_patch(size); }
void* APS5_VABI Realign_nid_no_patch(void* pointer, std::size_t size, std::size_t) { return Reallocate_nid_no_patch(pointer, size); }
int APS5_VABI PosixAlign_nid_no_patch(void** pointer, std::size_t alignment, std::size_t size) {
    *pointer = Align_nid_no_patch(alignment, size);
    return *pointer ? 0 : 12;
}

template<typename TAction> void RequireInvalidArgument(TAction action, std::source_location location = std::source_location::current()) {
    try {
        action();
    } catch (const std::invalid_argument&) {
        return;
    }
    Require(false, location);
}

template<typename TAction> void RequireNotImplemented(TAction action, std::source_location location = std::source_location::current()) {
    try {
        action();
    } catch (const std::invalid_argument&) {
        Require(false, location);
    } catch (const std::runtime_error&) {
        return;
    }
    Require(false, location);
}

class ReadOnlyPage {
public:
    explicit ReadOnlyPage(const void* initial, std::size_t size) {
#ifdef _WIN32
        SYSTEM_INFO info{};
        GetSystemInfo(&info);
        _size = info.dwPageSize != 0 ? info.dwPageSize : 4096u;
        _page = VirtualAlloc(nullptr, _size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        Require(_page != nullptr);
        if (initial && size > 0) std::memcpy(_page, initial, size);
        DWORD oldProtect = 0;
        Require(VirtualProtect(_page, _size, PAGE_READONLY, &oldProtect) != 0);
#else
        const long pageSize = sysconf(_SC_PAGESIZE);
        _size = pageSize > 0 ? static_cast<std::size_t>(pageSize) : 4096u;
        _page = mmap(nullptr, _size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        Require(_page != MAP_FAILED);
        if (initial && size > 0) std::memcpy(_page, initial, size);
        Require(mprotect(_page, _size, PROT_READ) == 0);
#endif
    }

    ~ReadOnlyPage() {
        if (!_page) return;
#ifdef _WIN32
        VirtualFree(_page, 0, MEM_RELEASE);
#else
        munmap(_page, _size);
#endif
    }

    ReadOnlyPage(const ReadOnlyPage&) = delete;
    ReadOnlyPage& operator=(const ReadOnlyPage&) = delete;

    template<typename T> T* As() const { return static_cast<T*>(_page); }

private:
    void* _page = nullptr;
    std::size_t _size = 0;
};

using DestroyFunction = void (APS5_VABI*)(void* object);
using StartFunction = void (APS5_VABI*)(WebRtcAsyncDnsResolver* resolver, const WebRtcSocketAddress* addr, WebRtcAnyInvocable* callback);
using StartForFamilyFunction = void (APS5_VABI*)(WebRtcAsyncDnsResolver* resolver, const WebRtcSocketAddress* addr, std::int32_t family, WebRtcAnyInvocable* callback);
using ResultFunction = const WebRtcAsyncDnsResolverResultImpl* (APS5_VABI*)(const WebRtcAsyncDnsResolver* resolver);
using GetResolvedAddressFunction = bool (APS5_VABI*)(const WebRtcAsyncDnsResolverResultImpl* result, std::int32_t family, WebRtcSocketAddress* addr);
using GetErrorFunction = std::int32_t (APS5_VABI*)(const WebRtcAsyncDnsResolverResultImpl* result);

template<typename TFunction> TFunction Slot(void* const* vtable, std::size_t index) {
    return reinterpret_cast<TFunction>(vtable[index]);
}

struct alignas(16) Storage {
    unsigned char bytes[sizeof(WebRtcAsyncDnsResolver)];
};

WebRtcAsyncDnsResolver* Construct(Storage& storage) {
    std::memset(storage.bytes, 0xA5, sizeof(storage.bytes));
    auto* resolver = reinterpret_cast<WebRtcAsyncDnsResolver*>(storage.bytes);
    _ZN6webrtc16AsyncDnsResolverC1Ev_nid_postfix(resolver);
    return resolver;
}

void Destroy(WebRtcAsyncDnsResolver* resolver) {
    Slot<DestroyFunction>(resolver->vtable, 0)(resolver);
}

int TryLockFromAnotherThread(WebRtcAsyncDnsResolverState* state) {
    int result = -1;
    std::thread probe([&] {
        result = pthread_mutex_trylock_nid_postfix(&state->mutex);
        if (result == 0)
            pthread_mutex_unlock_nid_postfix(&state->mutex);
    });
    probe.join();
    return result;
}

WebRtcIpAddress Address(std::int32_t family, std::uint8_t seed) {
    WebRtcIpAddress address{};
    address.family = family;
    for (std::size_t index = 0; index < sizeof(address.address.ip6.bytes); ++index)
        address.address.ip6.bytes[index] = static_cast<std::uint8_t>(seed + index);
    return address;
}

void SetAddresses(WebRtcAsyncDnsResolver* resolver, std::initializer_list<WebRtcIpAddress> addresses) {
    auto* begin = static_cast<WebRtcIpAddress*>(_Znwm_nid_postfix((addresses.size() + 1) * sizeof(WebRtcIpAddress)));
    std::size_t count = 0;
    for (const WebRtcIpAddress& address : addresses)
        begin[count++] = address;
    resolver->result.addresses = {begin, begin + count, begin + count + 1};
}

void TestConstruct() {
    Storage storage;
    WebRtcAsyncDnsResolver* resolver = Construct(storage);
    Require(allocations.size() == 2);
    Require(allocations.at(resolver->safetyFlag) == sizeof(WebRtcPendingTaskSafetyFlag));
    Require(allocations.at(resolver->state) == sizeof(WebRtcAsyncDnsResolverState));
    Require(resolver->vtable != nullptr);
    Require(resolver->safetyFlag != nullptr);
    Require(resolver->safetyFlag->refCount == 1);
    Require(_ZNK6webrtc21PendingTaskSafetyFlag5aliveEv_nid_postfix(resolver->safetyFlag));
    Require(resolver->state != nullptr);
    Require(resolver->state->vtable != nullptr);
    Require(resolver->state->refCount == 1);
    Require(resolver->state->status == StatusActive);
    Require(resolver->result.vtable != nullptr);
    Require(resolver->result.vtable != resolver->vtable);
    Require(_ZNK3rtc13SocketAddress5IsNilEv_nid_postfix(&resolver->result.addr));
    Require(resolver->result.addr.hostname.capacity == 15);
    Require(resolver->result.addr.scopeId == 0);
    Require(!resolver->result.addr.literal);
    Require(resolver->result.addresses.begin == nullptr);
    Require(resolver->result.addresses.end == nullptr);
    Require(resolver->result.addresses.capacityEnd == nullptr);
    Require(resolver->result.error == 0);
    Require(resolver->callback.manager != nullptr);
    Require(resolver->callback.invoker == nullptr);
    Destroy(resolver);
    Require(allocations.empty());
}

void TestStateLock() {
    Storage storage;
    WebRtcAsyncDnsResolver* resolver = Construct(storage);
    WebRtcAsyncDnsResolverState* state = resolver->state;
    Require(TryLockFromAnotherThread(state) == 0);
    Require(pthread_mutex_lock_nid_postfix(&state->mutex) == 0);
    Require(TryLockFromAnotherThread(state) == Ebusy);
    Require(pthread_mutex_unlock_nid_postfix(&state->mutex) == 0);
    Destroy(resolver);
}

void TestDistinctResolvers() {
    Storage first;
    Storage second;
    WebRtcAsyncDnsResolver* a = Construct(first);
    WebRtcAsyncDnsResolver* b = Construct(second);
    Require(a->vtable == b->vtable);
    Require(a->result.vtable == b->result.vtable);
    Require(a->state != b->state);
    Require(a->safetyFlag != b->safetyFlag);
    Destroy(a);
    Destroy(b);
}

void TestDestroyKillsStateAndFlag() {
    Storage storage;
    WebRtcAsyncDnsResolver* resolver = Construct(storage);
    WebRtcPendingTaskSafetyFlag* flag = resolver->safetyFlag;
    WebRtcAsyncDnsResolverState* state = resolver->state;
    ++flag->refCount;
    ++state->refCount;
    Destroy(resolver);
    Require(flag->refCount == 1);
    Require(!_ZNK6webrtc21PendingTaskSafetyFlag5aliveEv_nid_postfix(flag));
    Require(state->refCount == 1);
    Require(state->status == StatusDead);
    Require(TryLockFromAnotherThread(state) == 0);
    Slot<DestroyFunction>(state->vtable, 1)(state);
    _ZdlPv_nid_postfix(flag);
}

void TestDestroyReleasesStorage() {
    Storage storage;
    WebRtcAsyncDnsResolver* resolver = Construct(storage);
    SetAddresses(resolver, {Address(2, 1), Address(28, 2)});
    WebRtcSocketAddress named{};
    _ZN3rtc13SocketAddressC1Ev_nid_postfix(&named);
    named.hostname.pointer = static_cast<char*>(_Znwm_nid_postfix(32));
    std::memcpy(named.hostname.pointer, "a-hostname-longer-than-fifteen", 31);
    named.hostname.size = 30;
    named.hostname.capacity = 31;
    _ZN3rtc13SocketAddressaSERKS0__nid_postfix(&resolver->result.addr, &named);
    _ZdlPv_nid_postfix(named.hostname.pointer);
    Require(resolver->result.addr.hostname.capacity > 15);
    Destroy(resolver);
}

void TestDeletingDestructor() {
    void* memory = _Znwm_nid_postfix(sizeof(WebRtcAsyncDnsResolver));
    Require(memory != nullptr);
    Require(reinterpret_cast<std::uintptr_t>(memory) % alignof(WebRtcAsyncDnsResolver) == 0);
    auto* resolver = static_cast<WebRtcAsyncDnsResolver*>(memory);
    _ZN6webrtc16AsyncDnsResolverC1Ev_nid_postfix(resolver);
    Slot<DestroyFunction>(resolver->vtable, 1)(resolver);
}

void TestResult() {
    Storage storage;
    WebRtcAsyncDnsResolver* resolver = Construct(storage);
    const WebRtcAsyncDnsResolverResultImpl* result = Slot<ResultFunction>(resolver->vtable, 4)(resolver);
    Require(result == &resolver->result);
    Require(Slot<GetErrorFunction>(result->vtable, 3)(result) == 0);
    resolver->result.error = -7;
    Require(Slot<GetErrorFunction>(result->vtable, 3)(result) == -7);
    resolver->result.error = 0;
    WebRtcSocketAddress out{};
    _ZN3rtc13SocketAddressC1Ev_nid_postfix(&out);
    out.port = 99;
    Require(!Slot<GetResolvedAddressFunction>(result->vtable, 2)(result, 2, &out));
    Require(out.port == 99);
    RequireInvalidArgument([&] { Slot<ResultFunction>(resolver->vtable, 4)(nullptr); });
    RequireInvalidArgument([&] { Slot<GetErrorFunction>(result->vtable, 3)(nullptr); });
    RequireInvalidArgument([&] { Slot<GetResolvedAddressFunction>(result->vtable, 2)(result, 2, nullptr); });
    Destroy(resolver);
}

void TestGetResolvedAddress() {
    Storage storage;
    WebRtcAsyncDnsResolver* resolver = Construct(storage);
    const WebRtcIpAddress v6 = Address(28, 0x10);
    const WebRtcIpAddress v4 = Address(2, 0x40);
    SetAddresses(resolver, {v6, v4});
    resolver->result.addr.port = 443;
    resolver->result.addr.scopeId = 5;
    auto get = Slot<GetResolvedAddressFunction>(resolver->result.vtable, 2);

    WebRtcSocketAddress out{};
    _ZN3rtc13SocketAddressC1Ev_nid_postfix(&out);
    out.ip.vtable = &out;
    Require(get(&resolver->result, 2, &out));
    Require(out.ip.vtable == &out);
    Require(out.ip.family == 2);
    Require(std::memcmp(&out.ip.address, &v4.address, sizeof(v4.address)) == 0);
    Require(out.port == 443);
    Require(out.scopeId == 0);

    Require(get(&resolver->result, 28, &out));
    Require(out.ip.family == 28);
    Require(std::memcmp(&out.ip.address, &v6.address, sizeof(v6.address)) == 0);

    WebRtcSocketAddress missing{};
    _ZN3rtc13SocketAddressC1Ev_nid_postfix(&missing);
    Require(!get(&resolver->result, 30, &missing));
    Require(missing.port == 443);
    Require(missing.scopeId == 5);
    Require(missing.ip.family == 0);

    resolver->result.error = 11;
    WebRtcSocketAddress failed{};
    _ZN3rtc13SocketAddressC1Ev_nid_postfix(&failed);
    Require(!get(&resolver->result, 2, &failed));
    Require(failed.port == 0);
    Destroy(resolver);
}

void TestStartNotImplemented() {
    Storage storage;
    WebRtcAsyncDnsResolver* resolver = Construct(storage);
    WebRtcSocketAddress addr{};
    _ZN3rtc13SocketAddressC1Ev_nid_postfix(&addr);
    WebRtcAnyInvocable callback = resolver->callback;
    RequireNotImplemented([&] { Slot<StartFunction>(resolver->vtable, 2)(resolver, &addr, &callback); });
    RequireNotImplemented([&] { Slot<StartForFamilyFunction>(resolver->vtable, 3)(resolver, &addr, 2, &callback); });
    Destroy(resolver);
}

void TestNull() {
    errno = EDOM;
    RequireInvalidArgument([] { _ZN6webrtc16AsyncDnsResolverC1Ev_nid_postfix(nullptr); });
    Require(errno == EDOM);
}

void TestUnwritable() {
    Storage sentinel;
    std::memset(sentinel.bytes, 0xA5, sizeof(sentinel.bytes));
    const ReadOnlyPage page(sentinel.bytes, sizeof(sentinel.bytes));
    errno = EDOM;
    RequireInvalidArgument([&] { _ZN6webrtc16AsyncDnsResolverC1Ev_nid_postfix(page.As<WebRtcAsyncDnsResolver>()); });
    Require(errno == EDOM);
    Require(std::memcmp(page.As<void>(), sentinel.bytes, sizeof(sentinel.bytes)) == 0);
}

}

int main() {
    void* api[10] = {reinterpret_cast<void*>(&Allocate_nid_no_patch), reinterpret_cast<void*>(&Free_nid_no_patch),
        reinterpret_cast<void*>(&Calloc_nid_no_patch), reinterpret_cast<void*>(&Reallocate_nid_no_patch),
        reinterpret_cast<void*>(&Align_nid_no_patch), reinterpret_cast<void*>(&Realign_nid_no_patch), reinterpret_cast<void*>(&PosixAlign_nid_no_patch)};
    ApplicationHeapRegister_nid_no_patch(api);
    TestConstruct();
    TestStateLock();
    TestDistinctResolvers();
    TestDestroyKillsStateAndFlag();
    TestDestroyReleasesStorage();
    TestDeletingDestructor();
    TestResult();
    TestGetResolvedAddress();
    TestStartNotImplemented();
    TestNull();
    TestUnwritable();
    Require(allocations.empty());
    std::puts("webrtc::AsyncDnsResolver tests passed");
    return 0;
}
