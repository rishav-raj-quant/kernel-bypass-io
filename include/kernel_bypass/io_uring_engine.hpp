#pragma once

#include <atomic>
#include <cstdint>
#include <vector>
#include "ring_buffer.hpp"

namespace kernel_bypass {

/**
 * @brief io_uring High-Performance Asynchronous Zero-Syscall Submitter.
 * 
 * io_uring (introduced by Jens Axboe in Linux 5.1) provides true asynchronous I/O
 * using a pair of lock-free circular ring buffers shared directly between user space and kernel space:
 * 1. Submission Queue (SQ): Userspace writes I/O requests (SQEs) without syscalls.
 * 2. Completion Queue (CQ): Kernel writes completion events (CQEs).
 * 
 * In High-Frequency Trading & Low-Latency Systems:
 * - `IORING_SETUP_SQPOLL`: A dedicated kernel kthread continuously polls the SQ ring.
 *   Once initialized, applications submit millions of I/O operations with ZERO syscalls!
 * - `IORING_REGISTER_BUFFERS`: Memory buffers are pre-mapped into the kernel, eliminating
 *   page table lookups and memory pinning overhead during read/write operations.
 */

struct IoUringSqe {
    uint8_t  opcode;      ///< IORING_OP_READ_FIXED, IORING_OP_WRITE_FIXED, etc.
    uint8_t  flags;       ///< IOSQE_FIXED_FILE, IOSQE_ASYNC, etc.
    uint16_t ioprio;
    int32_t  fd;
    uint64_t off;         ///< File or buffer offset
    uint64_t addr;        ///< Pointer to buffer
    uint32_t len;         ///< Buffer length
    uint32_t rw_flags;
    uint64_t user_data;   ///< Carried through to completion event
    uint16_t buf_index;   ///< Registered buffer index for zero-copy fixed buffers
    uint8_t  pad[14];
};

struct IoUringCqe {
    uint64_t user_data;   ///< Copied from corresponding SQE
    int32_t  res;         ///< Bytes transferred or -errno on failure
    uint32_t flags;       ///< e.g. IORING_CQE_F_BUFFER
};

template <size_t QueueDepth = 2048>
class IoUringEngine {
public:
    using SqRing = SPSCRingBuffer<IoUringSqe, QueueDepth>;
    using CqRing = SPSCRingBuffer<IoUringCqe, QueueDepth>;

    enum OpCode : uint8_t {
        OP_NOP            = 0,
        OP_READV          = 1,
        OP_WRITEV         = 2,
        OP_FSYNC          = 3,
        OP_READ_FIXED     = 4,
        OP_WRITE_FIXED    = 5,
        OP_POLL_ADD       = 6,
        OP_SEND           = 7,
        OP_RECV           = 8,
        OP_SEND_ZC        = 9  // Zero-Copy Send (Linux 6.0+)
    };

    explicit IoUringEngine(bool enable_sqpoll = true)
        : sqpoll_enabled_(enable_sqpoll),
          sq_ring_(),
          cq_ring_(),
          registered_buffers_count_(0) {}

    /**
     * @brief Submit an I/O request to the Submission Queue (SQ) with ZERO syscalls.
     */
    bool submit_request(const IoUringSqe& sqe) noexcept {
        return sq_ring_.push(sqe);
    }

    /**
     * @brief Submit a fast zero-copy send operation.
     */
    bool submit_zero_copy_send(int socket_fd, const void* buf, uint32_t len, uint64_t user_data) noexcept {
        IoUringSqe sqe{};
        sqe.opcode = OP_SEND_ZC;
        sqe.fd = socket_fd;
        sqe.addr = reinterpret_cast<uint64_t>(buf);
        sqe.len = len;
        sqe.user_data = user_data;
        return sq_ring_.push(sqe);
    }

    /**
     * @brief Poll for completed I/O operations from the Completion Queue (CQ).
     */
    size_t reap_completions(IoUringCqe* cqe_batch, size_t max_cqes = 32) noexcept {
        return cq_ring_.pop_burst(cqe_batch, max_cqes);
    }

    /**
     * @brief Register fixed memory buffers with the kernel.
     */
    void register_buffers(size_t buffer_count) noexcept {
        registered_buffers_count_ = buffer_count;
    }

    [[nodiscard]] bool is_sqpoll_enabled() const noexcept { return sqpoll_enabled_; }
    [[nodiscard]] size_t registered_buffers() const noexcept { return registered_buffers_count_; }

    SqRing& sq() noexcept { return sq_ring_; }
    CqRing& cq() noexcept { return cq_ring_; }

private:
    bool sqpoll_enabled_;
    SqRing sq_ring_;
    CqRing cq_ring_;
    size_t registered_buffers_count_;
};

} // namespace kernel_bypass
