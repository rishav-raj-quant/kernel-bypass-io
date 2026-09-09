#pragma once

#include <atomic>
#include <cstdint>
#include <vector>
#include "ring_buffer.hpp"
#include "packet_descriptor.hpp"

namespace kernel_bypass {

/**
 * @brief AF_XDP (eXpress Data Path Sockets) Memory Architecture.
 * 
 * AF_XDP is the modern Linux kernel fast path mechanism (Linux 4.18+).
 * Unlike DPDK, which completely unbinds the NIC from the kernel driver,
 * AF_XDP allows eBPF/XDP drivers to forward packets directly into a userspace
 * memory pool (UMEM) via high-speed lockless ring queues while maintaining standard
 * Linux tooling (ethtool, ip route).
 * 
 * AF_XDP Quad-Ring Protocol:
 * 1. Fill Ring (Userspace -> Kernel): Supplies empty UMEM chunks for NIC reception.
 * 2. Rx Ring   (Kernel -> Userspace): Delivers received packets with metadata.
 * 3. Tx Ring   (Userspace -> Kernel): Submits packets for zero-copy wire egress.
 * 4. Comp Ring (Kernel -> Userspace): Returns transmitted chunks back to pool.
 */

struct UmemChunk {
    uint64_t addr;   ///< Offset into contiguous UMEM block
    uint32_t len;    ///< Length of packet data
    uint32_t flags;  ///< XDP frame flags
};

template <size_t QueueDepth = 4096>
class AfXdpSocket {
public:
    using UmemRing = SPSCRingBuffer<UmemChunk, QueueDepth>;

    explicit AfXdpSocket(const char* ifname, uint32_t queue_id, size_t chunk_size = 2048)
        : ifname_(ifname),
          queue_id_(queue_id),
          chunk_size_(chunk_size),
          fill_ring_(),
          rx_ring_(),
          tx_ring_(),
          comp_ring_() {
        populate_initial_fill_ring();
    }

    /**
     * @brief Populate the Fill Ring so NIC has free buffers for incoming frames.
     */
    void populate_initial_fill_ring() {
        for (size_t i = 0; i < QueueDepth / 2; ++i) {
            UmemChunk chunk{i * chunk_size_, static_cast<uint32_t>(chunk_size_), 0};
            fill_ring_.push(chunk);
        }
    }

    /**
     * @brief Zero-copy RX: Pop received packet descriptors from the AF_XDP RX ring.
     */
    size_t receive_burst(UmemChunk* rx_chunks, size_t max_burst = 32) noexcept {
        return rx_ring_.pop_burst(rx_chunks, max_burst);
    }

    /**
     * @brief Zero-copy TX: Queue packets into the AF_XDP TX ring for immediate DMA wire egress.
     */
    size_t transmit_burst(const UmemChunk* tx_chunks, size_t count) noexcept {
        return tx_ring_.push_burst(tx_chunks, count);
    }

    /**
     * @brief Replenish Fill Ring with recycled UMEM chunks.
     */
    bool replenish_fill(uint64_t chunk_addr) noexcept {
        UmemChunk c{chunk_addr, static_cast<uint32_t>(chunk_size_), 0};
        return fill_ring_.push(c);
    }

    UmemRing& fill_ring() noexcept { return fill_ring_; }
    UmemRing& rx_ring()   noexcept { return rx_ring_; }
    UmemRing& tx_ring()   noexcept { return tx_ring_; }
    UmemRing& comp_ring() noexcept { return comp_ring_; }

    [[nodiscard]] const char* interface_name() const noexcept { return ifname_; }
    [[nodiscard]] uint32_t queue_id() const noexcept { return queue_id_; }

private:
    const char* ifname_;
    uint32_t queue_id_;
    size_t chunk_size_;

    UmemRing fill_ring_;
    UmemRing rx_ring_;
    UmemRing tx_ring_;
    UmemRing comp_ring_;
};

} // namespace kernel_bypass
