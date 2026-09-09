#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <new>
#include <optional>
#include <type_traits>
#include <vector>

namespace kernel_bypass {

#ifndef HARDWARE_DESTRUCTIVE_INTERFERENCE_SIZE
constexpr size_t CACHELINE_SIZE = 64;
#else
constexpr size_t CACHELINE_SIZE = HARDWARE_DESTRUCTIVE_INTERFERENCE_SIZE;
#endif

/**
 * @brief Lock-Free Single-Producer Single-Consumer (SPSC) Ring Buffer.
 * 
 * Specifically designed for ultra-low latency kernel-bypass I/O architectures
 * (such as DPDK rte_ring, Solarflare EF_VI descriptor rings, and io_uring).
 * 
 * Key Performance Design Principles:
 * 1. Cacheline Alignment: Head and tail indices are isolated on separate 64-byte
 *    cachelines to eliminate false sharing between producer and consumer cores.
 * 2. Power-of-Two Sizing: Bitwise masking (index & mask) replaces expensive modulo division.
 * 3. Memory Ordering: Strict acquire-release semantics without heavy full memory fences (mfence).
 * 4. Zero Heap Allocations on Fast Path: In-place slot construction.
 */
template <typename T, size_t Capacity>
class SPSCRingBuffer {
    static_assert((Capacity != 0) && ((Capacity & (Capacity - 1)) == 0),
                  "Ring buffer capacity must be a power of two.");
    static_assert(std::is_trivially_copyable_v<T> || std::is_nothrow_move_constructible_v<T>,
                  "Element type must be trivially copyable or nothrow move constructible.");

public:
    static constexpr size_t MASK = Capacity - 1;

    SPSCRingBuffer() : head_(0), tail_(0), cached_tail_(0), cached_head_(0) {
        // Pre-allocate slots array to prevent heap calls in hot paths
        slots_ = reinterpret_cast<StorageType*>(new alignas(CACHELINE_SIZE) uint8_t[sizeof(StorageType) * Capacity]);
    }

    ~SPSCRingBuffer() {
        // Destruct remaining elements
        if constexpr (!std::is_trivially_destructible_v<T>) {
            size_t head = head_.load(std::memory_order_relaxed);
            size_t tail = tail_.load(std::memory_order_relaxed);
            while (tail != head) {
                reinterpret_cast<T*>(&slots_[tail & MASK])->~T();
                ++tail;
            }
        }
        delete[] reinterpret_cast<uint8_t*>(slots_);
    }

    // Non-copyable, non-movable to ensure core affinity and pointer stability
    SPSCRingBuffer(const SPSCRingBuffer&) = delete;
    SPSCRingBuffer& operator=(const SPSCRingBuffer&) = delete;
    SPSCRingBuffer(SPSCRingBuffer&&) = delete;
    SPSCRingBuffer& operator=(SPSCRingBuffer&&) = delete;

    /**
     * @brief Producer: Push a single item into the ring buffer (Copy).
     * @return true if successfully pushed, false if buffer is full.
     */
    bool push(const T& item) noexcept {
        const size_t head = head_.load(std::memory_order_relaxed);
        
        // Fast-path check using cached tail to avoid cross-core cache invalidation
        if (head - cached_tail_ >= Capacity) {
            cached_tail_ = tail_.load(std::memory_order_acquire);
            if (head - cached_tail_ >= Capacity) {
                return false; // Queue full
            }
        }

        new (&slots_[head & MASK]) T(item);
        head_.store(head + 1, std::memory_order_release);
        return true;
    }

    /**
     * @brief Producer: Push a single item into the ring buffer (Move).
     * @return true if successfully pushed, false if buffer is full.
     */
    bool push(T&& item) noexcept {
        const size_t head = head_.load(std::memory_order_relaxed);

        if (head - cached_tail_ >= Capacity) {
            cached_tail_ = tail_.load(std::memory_order_acquire);
            if (head - cached_tail_ >= Capacity) {
                return false;
            }
        }

        new (&slots_[head & MASK]) T(std::move(item));
        head_.store(head + 1, std::memory_order_release);
        return true;
    }

    /**
     * @brief Producer: Emplace construct directly in slot (Zero-Copy).
     */
    template <typename... Args>
    bool emplace(Args&&... args) noexcept {
        const size_t head = head_.load(std::memory_order_relaxed);

        if (head - cached_tail_ >= Capacity) {
            cached_tail_ = tail_.load(std::memory_order_acquire);
            if (head - cached_tail_ >= Capacity) {
                return false;
            }
        }

        new (&slots_[head & MASK]) T(std::forward<Args>(args)...);
        head_.store(head + 1, std::memory_order_release);
        return true;
    }

    /**
     * @brief Consumer: Pop a single item from the ring buffer.
     * @param[out] item Destination for popped item.
     * @return true if popped successfully, false if queue was empty.
     */
    bool pop(T& item) noexcept {
        const size_t tail = tail_.load(std::memory_order_relaxed);

        // Fast-path check using cached head
        if (cached_head_ == tail) {
            cached_head_ = head_.load(std::memory_order_acquire);
            if (cached_head_ == tail) {
                return false; // Queue empty
            }
        }

        T* slot_ptr = reinterpret_cast<T*>(&slots_[tail & MASK]);
        item = std::move(*slot_ptr);
        slot_ptr->~T();

        tail_.store(tail + 1, std::memory_order_release);
        return true;
    }

    /**
     * @brief Zero-copy peek at the head element without removing it.
     */
    [[nodiscard]] const T* peek() const noexcept {
        const size_t tail = tail_.load(std::memory_order_relaxed);
        const size_t head = head_.load(std::memory_order_acquire);
        if (head == tail) {
            return nullptr;
        }
        return reinterpret_cast<const T*>(&slots_[tail & MASK]);
    }

    /**
     * @brief Burst Producer: Write up to 'count' items in batch.
     */
    size_t push_burst(const T* items, size_t count) noexcept {
        const size_t head = head_.load(std::memory_order_relaxed);
        size_t available = Capacity - (head - cached_tail_);

        if (available < count) {
            cached_tail_ = tail_.load(std::memory_order_acquire);
            available = Capacity - (head - cached_tail_);
            if (available == 0) return 0;
            count = std::min(count, available);
        }

        for (size_t i = 0; i < count; ++i) {
            new (&slots_[(head + i) & MASK]) T(items[i]);
        }
        head_.store(head + count, std::memory_order_release);
        return count;
    }

    /**
     * @brief Burst Consumer: Read up to 'count' items in batch.
     */
    size_t pop_burst(T* items, size_t count) noexcept {
        const size_t tail = tail_.load(std::memory_order_relaxed);
        size_t available = cached_head_ - tail;

        if (available < count) {
            cached_head_ = head_.load(std::memory_order_acquire);
            available = cached_head_ - tail;
            if (available == 0) return 0;
            count = std::min(count, available);
        }

        for (size_t i = 0; i < count; ++i) {
            T* slot_ptr = reinterpret_cast<T*>(&slots_[(tail + i) & MASK]);
            items[i] = std::move(*slot_ptr);
            slot_ptr->~T();
        }
        tail_.store(tail + count, std::memory_order_release);
        return count;
    }

    [[nodiscard]] size_t size() const noexcept {
        const size_t head = head_.load(std::memory_order_relaxed);
        const size_t tail = tail_.load(std::memory_order_relaxed);
        return (head >= tail) ? (head - tail) : 0;
    }

    [[nodiscard]] bool empty() const noexcept {
        return head_.load(std::memory_order_relaxed) == tail_.load(std::memory_order_relaxed);
    }

    [[nodiscard]] static constexpr size_t capacity() noexcept {
        return Capacity;
    }

private:
    using StorageType = typename std::aligned_storage<sizeof(T), alignof(T)>::type;

    // Cacheline 1: Producer State
    alignas(CACHELINE_SIZE) std::atomic<size_t> head_;
    size_t cached_tail_;

    // Cacheline 2: Consumer State
    alignas(CACHELINE_SIZE) std::atomic<size_t> tail_;
    size_t cached_head_;

    // Cacheline 3: Storage Pointer
    alignas(CACHELINE_SIZE) StorageType* slots_;
};

} // namespace kernel_bypass
