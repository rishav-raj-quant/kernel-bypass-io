#pragma once

#include <cstdint>
#include <cstring>
#include <chrono>
#include <string_view>

namespace kernel_bypass {

/**
 * @brief Zero-Copy Network Packet Descriptor.
 * 
 * In kernel-bypass frameworks (DPDK rte_mbuf, Solarflare pkt_buf, AF_XDP xdp_desc),
 * packets are directly DMA-transferred by the NIC into pre-allocated memory buffers.
 * The application receives a lightweight 32/64-byte descriptor holding:
 * - Direct memory address (DMA pointer)
 * - Ingress hardware timestamp (sub-nanosecond precision)
 * - Frame length and flags (checksum offload, VLAN, etc.)
 */

#pragma pack(push, 1)

struct EthernetHeader {
    uint8_t  dest_mac[6];
    uint8_t  src_mac[6];
    uint16_t ether_type; // 0x0800 for IPv4
};

struct IPv4Header {
    uint8_t  version_ihl;      // Version (4 bits) + IHL (4 bits)
    uint8_t  type_of_service;
    uint16_t total_length;
    uint16_t packet_id;
    uint16_t flags_fragment_offset;
    uint8_t  time_to_live;
    uint8_t  protocol;          // 0x11 for UDP, 0x06 for TCP
    uint16_t header_checksum;
    uint32_t src_ip;
    uint32_t dest_ip;
};

struct UDPHeader {
    uint16_t src_port;
    uint16_t dest_port;
    uint16_t length;
    uint16_t checksum;
};

#pragma pack(pop)

constexpr size_t STANDARD_PACKET_BUFFER_SIZE = 2048; // Standard 2KB mbuf payload slot

struct PacketDescriptor {
    uint64_t dma_addr;          ///< Physical / IOMMU DMA address
    uint8_t* virt_addr;         ///< Userspace virtual memory mapping pointer
    uint32_t length;            ///< Packet payload length in bytes
    uint32_t buffer_id;         ///< Pool index for O(1) buffer recycling
    uint64_t hw_timestamp_ns;   ///< NIC hardware ingress timestamp (PTP/PHC)
    uint16_t flags;             ///< Offload flags (RX_CSUM_GOOD, TX_NO_CRC, etc.)
    uint16_t queue_id;          ///< Ingress hardware RX queue ID

    enum Flags : uint16_t {
        FLAG_CSUM_VERIFIED = 1 << 0,
        FLAG_VLAN_STRIPPED = 1 << 1,
        FLAG_HW_TIMESTAMP  = 1 << 2,
        FLAG_ZERO_COPY     = 1 << 3,
        FLAG_DROP_CANDIDATE= 1 << 4
    };

    /**
     * @brief Zero-copy inspect the Ethernet header.
     */
    [[nodiscard]] const EthernetHeader* eth_hdr() const noexcept {
        return reinterpret_cast<const EthernetHeader*>(virt_addr);
    }

    /**
     * @brief Zero-copy inspect the IPv4 header.
     */
    [[nodiscard]] const IPv4Header* ip_hdr() const noexcept {
        return reinterpret_cast<const IPv4Header*>(virt_addr + sizeof(EthernetHeader));
    }

    /**
     * @brief Zero-copy inspect the UDP header.
     */
    [[nodiscard]] const UDPHeader* udp_hdr() const noexcept {
        return reinterpret_cast<const UDPHeader*>(virt_addr + sizeof(EthernetHeader) + sizeof(IPv4Header));
    }

    /**
     * @brief Zero-copy pointer to application payload (e.g. Market Data / Trading Order).
     */
    [[nodiscard]] const uint8_t* payload() const noexcept {
        return virt_addr + sizeof(EthernetHeader) + sizeof(IPv4Header) + sizeof(UDPHeader);
    }

    /**
     * @brief Length of the application payload.
     */
    [[nodiscard]] size_t payload_len() const noexcept {
        constexpr size_t hdr_len = sizeof(EthernetHeader) + sizeof(IPv4Header) + sizeof(UDPHeader);
        return (length >= hdr_len) ? (length - hdr_len) : 0;
    }
};

} // namespace kernel_bypass
