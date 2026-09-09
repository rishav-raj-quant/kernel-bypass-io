#!/usr/bin/env python3
"""
Functional Unit & Boundary Tests for Kernel-Bypass I/O Components
"""

import unittest
import struct

class TestSPSCRingBufferModel(unittest.TestCase):
    """
    Validates power-of-two indexing, wrap-around semantics,
    and single-producer single-consumer isolation logic.
    """
    def setUp(self):
        self.capacity = 16  # Power of two
        self.mask = self.capacity - 1
        self.head = 0
        self.tail = 0
        self.buffer = [None] * self.capacity

    def push(self, item):
        if (self.head - self.tail) >= self.capacity:
            return False
        self.buffer[self.head & self.mask] = item
        self.head += 1
        return True

    def pop(self):
        if self.head == self.tail:
            return None
        item = self.buffer[self.tail & self.mask]
        self.buffer[self.tail & self.mask] = None
        self.tail += 1
        return item

    def test_basic_push_pop(self):
        self.assertTrue(self.push(101))
        self.assertTrue(self.push(102))
        self.assertEqual(self.pop(), 101)
        self.assertEqual(self.pop(), 102)
        self.assertIsNone(self.pop())

    def test_ring_capacity_overflow(self):
        for i in range(self.capacity):
            self.assertTrue(self.push(i), f"Should push item {i}")
        # Next push should fail (queue full)
        self.assertFalse(self.push(999), "Queue should be full")
        # Pop one, then push should succeed
        self.assertEqual(self.pop(), 0)
        self.assertTrue(self.push(999))

    def test_multi_thousand_wraparounds(self):
        iterations = 50000
        for i in range(iterations):
            self.assertTrue(self.push(i))
            popped = self.pop()
            self.assertEqual(popped, i)
        self.assertEqual(self.head, iterations)
        self.assertEqual(self.tail, iterations)

class TestZeroCopyMarketDataParser(unittest.TestCase):
    """
    Validates binary wire protocol unpacking directly from simulated DMA payload.
    """
    def test_itch_add_order_packet(self):
        # Format:
        # Header: uint16 len (2B) + uint8 type 'A' (1B) + uint16 locate (2B) + uint16 track (2B) + uint64 ts (8B)
        # AddOrder: uint64 ref (8B) + char buy_sell 'B' (1B) + uint32 shares (4B) + char stock[8] (8B) + uint32 price (4B)
        msg_len = 36
        msg_type = ord('A')
        locate = 1
        track = 100
        ts = 1714500000000
        order_ref = 8849201
        side = ord('B')
        shares = 250
        stock = b"NVDA    "
        price = 1205000 # $120.5000

        packet_bytes = struct.pack(
            "=H B H H Q Q c I 8s I",
            msg_len, msg_type, locate, track, ts,
            order_ref, bytes([side]), shares, stock, price
        )

        # Unpack header
        unpacked_len, unpacked_type = struct.unpack_from("=HB", packet_bytes, 0)
        self.assertEqual(unpacked_len, msg_len)
        self.assertEqual(chr(unpacked_type), 'A')

        # Unpack order fields
        order_fields = struct.unpack_from("=Q c I 8s I", packet_bytes, 15)
        self.assertEqual(order_fields[0], order_ref)
        self.assertEqual(order_fields[1], b'B')
        self.assertEqual(order_fields[2], shares)
        self.assertEqual(order_fields[3], stock)
        self.assertEqual(order_fields[4], price)

if __name__ == "__main__":
    unittest.main()
