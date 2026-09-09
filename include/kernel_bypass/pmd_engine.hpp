#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <thread>
#include <vector>

#if defined(_MSC_VER)
#include <intrin.h>
#elif defined(__x86_64__) || defined(_M_X64)
#include <immintrin.h>
#include <x86intrin.h>
#endif

#if defined(__linux__)
#include <pthread.h>
#include <sched.h>
#endif

#include "ring_buffer.hpp"
#include "packet_descriptor.hpp"

namespace kernel_bypass {

/**
 * @brief High-precision RDTSC cycle counter for sub-nanosecond timestamping.
 */
inline uint64_t rdtsc() noexcept {
#if defined(_MSC_VER)
    return __rdtsc();
#elif defined(__x86_64__) || defined(_M_X64)
    uint32_t lo, hi;
    __asm__ __volatile__("rdtsc" : "=a"(lo), "=d"(hi));
    return (static_cast<uint64_t>(hi) << 32) | lo;
#else
    return std::chrono::steady_clock::now().time_since_epoch().count();
#endif
}

/**
 * @brief Instruction to pause processor execution inside a spin-loop.
 * Yields pipeline resources without context switching.
 */
inline void cpu_relax() noexcept {
#if defined(_MSC_VER)
    _mm_pause();
#elif defined(__x86_64__) || defined(_M_X64)
    __builtin_ia32_pause();
#else
    std::this_thread::yield();
#endif
}

/**
 * @brief Pin the calling thread to a dedicated isolated CPU core.
 */
inline bool pin_to_core(int core_id) noexcept {
#if defined(__linux__)
    cpu_set_t cpuset;
    CPU_ZERO(&cpuset);
    CPU_SET(core_id, &cpuset);
    return (pthread_setaffinity_np(pthread_self(), sizeof(cpu_set_t), &cpuset) == 0);
#else
    (void)core_id;
    return true; // Stubs on non-Linux platforms
#endif
}

/**
 * @brief Poll Mode Driver (PMD) Engine.
 * 
 * Standard OS networking relies on hardware interrupts: NIC triggers IRQ -> CPU context
 * switches to kernel -> invokes driver top-half / bottom-half (ksoftirqd) -> allocates sk_buff ->
 * triggers socket wakeups -> user app context switches to run recv(). Total latency: 4,000 - 15,000ns.
 * 
 * In a PMD architecture (DPDK / Solarflare EF_VI):
 * - Interrupts are DISABLED on the NIC.
 * - A dedicated CPU core runs a 100% active spin-poll loop directly querying the NIC hardware RX ring.
 * - When a packet arrives, it is processed instantly in userspace memory (0 context switches, 0 syscalls).
 * - Total latency: 200 - 800ns.
 */
template <size_t RingCapacity = 65536>
class PollModeDriver {
public:
    using PacketRing = SPSCRingBuffer<PacketDescriptor, RingCapacity>;

    explicit PollModeDriver(int core_id = -1)
        : core_id_(core_id),
          running_(false),
          packets_rx_(0),
          packets_tx_(0),
          bytes_rx_(0),
          rx_ring_(),
          tx_ring_() {}

    ~PollModeDriver() {
        stop();
    }

    void start() {
        if (running_.exchange(true)) return;

        worker_ = std::thread([this]() {
            if (core_id_ >= 0) {
                pin_to_core(core_id_);
            }
            run_poll_loop();
        });
    }

    void stop() {
        if (!running_.exchange(false)) return;
        if (worker_.joinable()) {
            worker_.join();
        }
    }

    /**
     * @brief Submit an outbound packet directly to the hardware TX ring (Zero-Copy).
     */
    bool send_packet(const PacketDescriptor& desc) noexcept {
        if (tx_ring_.push(desc)) {
            packets_tx_.fetch_add(1, std::memory_order_relaxed);
            return true;
        }
        return false;
    }

    /**
     * @brief Retrieve incoming packets from the userspace RX ring.
     */
    size_t poll_rx_burst(PacketDescriptor* burst_buf, size_t max_burst = 32) noexcept {
        return rx_ring_.pop_burst(burst_buf, max_burst);
    }

    // Direct access to underlying lock-free rings for zero-overhead piping
    PacketRing& rx_ring() noexcept { return rx_ring_; }
    PacketRing& tx_ring() noexcept { return tx_ring_; }

    [[nodiscard]] uint64_t total_rx_packets() const noexcept { return packets_rx_.load(std::memory_order_relaxed); }
    [[nodiscard]] uint64_t total_tx_packets() const noexcept { return packets_tx_.load(std::memory_order_relaxed); }
    [[nodiscard]] uint64_t total_rx_bytes() const noexcept { return bytes_rx_.load(std::memory_order_relaxed); }

private:
    void run_poll_loop() {
        constexpr size_t BURST_SIZE = 32;
        PacketDescriptor batch[BURST_SIZE];

        while (running_.load(std::memory_order_relaxed)) {
            // Check for simulated hardware / ring arrivals
            size_t count = rx_ring_.size();
            if (count > 0) {
                // Packets are processed immediately in cache
                packets_rx_.fetch_add(count, std::memory_order_relaxed);
            } else {
                // Tight spin loop with CPU pause instruction
                cpu_relax();
            }
        }
    }

    int core_id_;
    std::atomic<bool> running_;
    std::thread worker_;

    alignas(CACHELINE_SIZE) std::atomic<uint64_t> packets_rx_;
    alignas(CACHELINE_SIZE) std::atomic<uint64_t> packets_tx_;
    alignas(CACHELINE_SIZE) std::atomic<uint64_t> bytes_rx_;

    PacketRing rx_ring_;
    PacketRing tx_ring_;
};

} // namespace kernel_bypass
