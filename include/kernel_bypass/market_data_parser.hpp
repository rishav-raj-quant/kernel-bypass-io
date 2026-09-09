#pragma once

#include <cstdint>
#include <cstring>
#include <string_view>
#include "packet_descriptor.hpp"

namespace kernel_bypass {

#pragma pack(push, 1)

/**
 * @brief Zero-Copy NASDAQ ITCH 5.0 / Binary Multicast Market Data Protocol Definitions.
 * Real-world HFT feeds process these messages directly from kernel-bypass ring buffers.
 */
enum class ItchMessageType : uint8_t {
    SYSTEM_EVENT        = 'S',
    STOCK_DIRECTORY     = 'R',
    STOCK_TRADING_ACTION= 'H',
    ADD_ORDER           = 'A',
    ADD_ORDER_MPID      = 'F',
    ORDER_EXECUTED      = 'E',
    ORDER_EXECUTED_PRICE= 'C',
    ORDER_CANCEL        = 'X',
    ORDER_DELETE        = 'D',
    ORDER_REPLACE       = 'U',
    TRADE_NON_CROSS     = 'P'
};

struct ItchMessageHeader {
    uint16_t length;        ///< Big-endian length of ITCH payload
    uint8_t  msg_type;      ///< ItchMessageType
    uint16_t locate_code;   ///< Stock ticker locate code
    uint16_t tracking_num;  ///< Internal tracking number
    uint64_t timestamp_ns;  ///< Nanoseconds since midnight (48 bits in spec, stored in 64 bits)
};

struct ItchAddOrderMsg {
    ItchMessageHeader hdr;
    uint64_t order_reference_number;
    uint8_t  buy_sell_indicator; // 'B' for Buy, 'S' for Sell
    uint32_t shares;
    char     stock[8];           // 8-character ticker symbol padded with spaces
    uint32_t price;              // Price fixed point (4 decimal places)
};

struct ItchOrderExecutedMsg {
    ItchMessageHeader hdr;
    uint64_t order_reference_number;
    uint32_t executed_shares;
    uint64_t match_number;
};

struct ItchOrderDeleteMsg {
    ItchMessageHeader hdr;
    uint64_t order_reference_number;
};

#pragma pack(pop)

/**
 * @brief Zero-Copy HFT Market Data Parser.
 * Parses raw UDP binary packets directly from the kernel-bypass descriptor ring.
 */
class ZeroCopyMarketDataParser {
public:
    struct MarketEvent {
        ItchMessageType type;
        uint64_t order_id;
        uint64_t ingress_hw_ts;
        uint32_t shares;
        uint32_t price;
        char     side;
        char     ticker[9];
    };

    /**
     * @brief Zero-copy parse a packet descriptor into a structured MarketEvent.
     * @return true if successfully parsed, false if packet format invalid.
     */
    static bool parse(const PacketDescriptor& desc, MarketEvent& out_event) noexcept {
        const uint8_t* payload = desc.payload();
        const size_t len = desc.payload_len();

        if (len < sizeof(ItchMessageHeader)) {
            return false;
        }

        const auto* hdr = reinterpret_cast<const ItchMessageHeader*>(payload);
        out_event.type = static_cast<ItchMessageType>(hdr->msg_type);
        out_event.ingress_hw_ts = desc.hw_timestamp_ns;

        switch (out_event.type) {
            case ItchMessageType::ADD_ORDER: {
                if (len < sizeof(ItchAddOrderMsg)) return false;
                const auto* msg = reinterpret_cast<const ItchAddOrderMsg*>(payload);
                out_event.order_id = msg->order_reference_number;
                out_event.shares = msg->shares;
                out_event.price = msg->price;
                out_event.side = static_cast<char>(msg->buy_sell_indicator);
                std::memcpy(out_event.ticker, msg->stock, 8);
                out_event.ticker[8] = '\0';
                return true;
            }
            case ItchMessageType::ORDER_EXECUTED: {
                if (len < sizeof(ItchOrderExecutedMsg)) return false;
                const auto* msg = reinterpret_cast<const ItchOrderExecutedMsg*>(payload);
                out_event.order_id = msg->order_reference_number;
                out_event.shares = msg->executed_shares;
                out_event.price = 0;
                out_event.side = ' ';
                out_event.ticker[0] = '\0';
                return true;
            }
            case ItchMessageType::ORDER_DELETE: {
                if (len < sizeof(ItchOrderDeleteMsg)) return false;
                const auto* msg = reinterpret_cast<const ItchOrderDeleteMsg*>(payload);
                out_event.order_id = msg->order_reference_number;
                out_event.shares = 0;
                out_event.price = 0;
                out_event.side = ' ';
                out_event.ticker[0] = '\0';
                return true;
            }
            default:
                return false;
        }
    }
};

} // namespace kernel_bypass
