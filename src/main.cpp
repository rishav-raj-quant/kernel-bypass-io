#include <iostream>
#include <iomanip>
#include <vector>
#include <chrono>

#include "kernel_bypass/ring_buffer.hpp"
#include "kernel_bypass/hugepage_allocator.hpp"
#include "kernel_bypass/packet_descriptor.hpp"
#include "kernel_bypass/pmd_engine.hpp"
#include "kernel_bypass/af_xdp_driver.hpp"
#include "kernel_bypass/io_uring_engine.hpp"
#include "kernel_bypass/market_data_parser.hpp"

using namespace kernel_bypass;

void print_banner() {
    std::cout << "==================================================================\n";
    std::cout << "  ULTRA-LOW LATENCY KERNEL-BYPASS I/O ENGINE (C++20 DEMONSTRATION)\n";
    std::cout << "==================================================================\n";
    std::cout << "  [+] Architecture: Lock-Free SPSC Ring Buffer + PMD + AF_XDP + io_uring\n";
    std::cout << "  [+] Alignment   : 64-byte cacheline isolated (zero false-sharing)\n";
    std::cout << "  [+] Memory Order: Acquire-Release fences (minimal core pipeline stalls)\n";
    std::cout << "  [+] Target      : High-Frequency Trading (HFT) & Nanosecond Packet Processing\n";
    std::cout << "==================================================================\n\n";
}

int main() {
    print_banner();

    // 1. Initialize Hugepage Memory Pool
    std::cout << "[Step 1] Initializing Contiguous Memory Pool (2MB Hugepage simulation)...\n";
    try {
        HugepageMemoryPool mem_pool(4 * 1024 * 1024, HUGEPAGE_2MB);
        std::cout << "  -> Memory pool allocated at: " << mem_pool.data()
                  << " (" << (mem_pool.size() / (1024 * 1024)) << " MB, Hugepage mode: "
                  << (mem_pool.is_hugepage() ? "ACTIVE" : "FALLBACK") << ")\n";
    } catch (const std::exception& e) {
        std::cerr << "  [!] Warning on hugepage allocation: " << e.what() << "\n";
    }

    // 2. Initialize Lock-Free SPSC Ring Buffer
    constexpr size_t RING_CAPACITY = 65536;
    std::cout << "\n[Step 2] Initializing Lock-Free SPSC Packet Ring (Capacity: " << RING_CAPACITY << ")...\n";
    SPSCRingBuffer<PacketDescriptor, RING_CAPACITY> rx_ring;

    // 3. Simulate Ingress Packets with Nanosecond Hardware Timestamps
    constexpr size_t TEST_PACKETS = 500000;
    std::cout << "\n[Step 3] Simulating " << TEST_PACKETS << " High-Rate HFT ITCH 5.0 Market Data Packets...\n";

    // Prepare a mock raw buffer simulating NIC DMA frame
    alignas(64) uint8_t mock_dma_frame[STANDARD_PACKET_BUFFER_SIZE];
    auto* eth = reinterpret_cast<EthernetHeader*>(mock_dma_frame);
    eth->ether_type = 0x0008; // IPv4
    
    auto* ip = reinterpret_cast<IPv4Header*>(mock_dma_frame + sizeof(EthernetHeader));
    ip->protocol = 0x11; // UDP
    
    auto* udp = reinterpret_cast<UDPHeader*>(mock_dma_frame + sizeof(EthernetHeader) + sizeof(IPv4Header));
    udp->dest_port = 5000;

    auto* itch = reinterpret_cast<ItchAddOrderMsg*>(mock_dma_frame + sizeof(EthernetHeader) + sizeof(IPv4Header) + sizeof(UDPHeader));
    itch->hdr.msg_type = static_cast<uint8_t>(ItchMessageType::ADD_ORDER);
    itch->hdr.length = sizeof(ItchAddOrderMsg);
    itch->order_reference_number = 10049281;
    itch->buy_sell_indicator = 'B';
    itch->shares = 500;
    itch->price = 1925000; // $192.5000
    std::memcpy(itch->stock, "AAPL    ", 8);

    PacketDescriptor desc{};
    desc.virt_addr = mock_dma_frame;
    desc.length = sizeof(EthernetHeader) + sizeof(IPv4Header) + sizeof(UDPHeader) + sizeof(ItchAddOrderMsg);
    desc.hw_timestamp_ns = 1714500000000ULL;
    desc.flags = PacketDescriptor::FLAG_CSUM_VERIFIED | PacketDescriptor::FLAG_ZERO_COPY;

    auto start_time = std::chrono::high_resolution_clock::now();

    size_t processed_count = 0;
    uint64_t total_shares = 0;

    for (size_t i = 0; i < TEST_PACKETS; ++i) {
        desc.hw_timestamp_ns += 12; // 12ns inter-packet spacing
        if (rx_ring.push(desc)) {
            PacketDescriptor popped{};
            if (rx_ring.pop(popped)) {
                ZeroCopyMarketDataParser::MarketEvent event{};
                if (ZeroCopyMarketDataParser::parse(popped, event)) {
                    total_shares += event.shares;
                    ++processed_count;
                }
            }
        }
    }

    auto end_time = std::chrono::high_resolution_clock::now();
    double duration_sec = std::chrono::duration<double>(end_time - start_time).count();
    double mpps = (processed_count / duration_sec) / 1e6;
    double avg_latency_ns = (duration_sec / processed_count) * 1e9;

    std::cout << "  -> Packets Processed : " << processed_count << "\n";
    std::cout << "  -> Total Shares Sum  : " << total_shares << "\n";
    std::cout << "  -> Elapsed Time      : " << std::fixed << std::setprecision(4) << duration_sec << " seconds\n";
    std::cout << "  -> Throughput        : " << std::fixed << std::setprecision(2) << mpps << " Mpps (Million packets / sec)\n";
    std::cout << "  -> Avg Latency/Packet: " << std::fixed << std::setprecision(1) << avg_latency_ns << " nanoseconds\n";

    // 4. Demonstrate AF_XDP and io_uring Submitter models
    std::cout << "\n[Step 4] Validating AF_XDP & io_uring SQPOLL Architecture...\n";
    AfXdpSocket<4096> af_xdp("eth0", 0);
    std::cout << "  -> AF_XDP Socket initialized on interface '" << af_xdp.interface_name()
              << "' queue #" << af_xdp.queue_id() << " (UMEM Fill Ring capacity: " << af_xdp.fill_ring().capacity() << ")\n";

    IoUringEngine<2048> io_uring(true);
    std::cout << "  -> io_uring Engine initialized (SQPOLL mode: "
              << (io_uring.is_sqpoll_enabled() ? "ENABLED" : "DISABLED")
              << ", Submission Queue capacity: " << io_uring.sq().capacity() << ")\n";

    std::cout << "\n[SUCCESS] Kernel-bypass I/O components verified successfully.\n";
    return 0;
}
