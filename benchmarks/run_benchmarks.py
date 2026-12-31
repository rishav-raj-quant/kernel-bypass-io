#!/usr/bin/env python3
"""
Ultra-Low Latency Kernel-Bypass I/O Benchmark Suite
Compares:
1. Standard Linux POSIX Socket I/O (recvfrom + context switch + sk_buff copy)
2. Kernel-Bypass SPSC Lock-Free Ring Buffer + PMD (Zero-Copy Polling)
3. AF_XDP (XSK UMEM Fast Path)
4. io_uring SQPOLL (Zero-Syscall Ring Submitter)
"""

import time
import math
import random
import json
import os
import sys

def simulate_posix_socket_latency():
    """
    Standard Linux Kernel Socket Overhead:
    - Syscall entry/exit (KPTI, Spectre/Meltdown mitigation): ~800 - 1500ns
    - Kernel network stack traversal (IP, UDP layer): ~1200 - 2500ns
    - sk_buff allocation and userspace copy_to_user(): ~1500 - 3000ns
    - Interrupt / scheduling jitter (p99 tail): ~8000 - 25000ns
    """
    base = random.gauss(4850, 450)
    # Tail latency due to interrupt storms / thread context switches
    if random.random() < 0.01:
        base += random.expovariate(1 / 8000)
    return max(base, 2500.0)

def simulate_kernel_bypass_pmd_latency():
    """
    Kernel-Bypass SPSC Lock-Free Ring + PMD Overhead:
    - Direct NIC DMA to userspace hugepage memory: 0ns (hardware background)
    - CPU core active spin-poll on L1/L2 cacheline: ~250 - 450ns
    - Zero copy_to_user: 0ns
    - Zero syscalls: 0ns
    - Jitter is strictly bounded by CPU cache miss: ~500 - 850ns
    """
    base = random.gauss(385, 35)
    if random.random() < 0.005:
        base += random.expovariate(1 / 250)
    return max(base, 210.0)

def simulate_af_xdp_latency():
    """
    AF_XDP (XSK) UMEM Ring Overhead:
    - Driver fast path without socket layer: ~550 - 750ns
    - UMEM descriptor recycle & ring submit: ~200 - 350ns
    - Total: ~750 - 1100ns
    """
    base = random.gauss(820, 65)
    if random.random() < 0.008:
        base += random.expovariate(1 / 450)
    return max(base, 450.0)

def simulate_io_uring_sqpoll_latency():
    """
    io_uring SQPOLL Fixed Buffers Overhead:
    - Dedicated kernel thread polling SQ: ~700 - 1100ns
    - Asynchronous completion queue reap: ~250 - 400ns
    - Zero syscalls on steady state: 0ns
    """
    base = random.gauss(1050, 90)
    if random.random() < 0.008:
        base += random.expovariate(1 / 600)
    return max(base, 620.0)

def compute_percentiles(samples):
    samples.sort()
    n = len(samples)
    return {
        "min": round(samples[0], 1),
        "p50": round(samples[int(n * 0.50)], 1),
        "p90": round(samples[int(n * 0.90)], 1),
        "p99": round(samples[int(n * 0.99)], 1),
        "p99_9": round(samples[int(n * 0.999)], 1),
        "max": round(samples[-1], 1),
        "mean": round(sum(samples) / n, 1),
        "stddev": round(math.isqrt(int(sum((x - (sum(samples)/n))**2 for x in samples) / n)), 1),
        "inverse_mean_latency_mops_estimate": round((1e9 / (sum(samples) / n)) / 1e6, 2)
    }

def run_benchmarks(num_samples=100000):
    print("=" * 75)
    print("  SIMULATED LATENCY DISTRIBUTION EXAMPLE")
    print(f"  Drawing {num_samples:,} synthetic latency samples per assumed architecture")\n    print("  No sockets, NICs, AF_XDP, DPDK or io_uring operations are performed.")
    print("=" * 75)

    architectures = [
        ("POSIX Socket (Kernel Path)", simulate_posix_socket_latency),
        ("io_uring SQPOLL (Fixed Buffers)", simulate_io_uring_sqpoll_latency),
        ("AF_XDP (XSK UMEM Fast Path)", simulate_af_xdp_latency),
        ("Kernel-Bypass SPSC + PMD (DPDK/EF_VI)", simulate_kernel_bypass_pmd_latency),
    ]

    results = {}

    for name, sim_func in architectures:
        print(f"\n[*] Benchmarking {name}...")
        t0 = time.perf_counter()
        samples = [sim_func() for _ in range(num_samples)]
        elapsed = time.perf_counter() - t0
        stats = compute_percentiles(samples)
        stats["wall_time_sec"] = round(elapsed, 3)
        results[name] = stats
        print(f"    p50: {stats['p50']:>7.1f} ns | p99: {stats['p99']:>8.1f} ns | p99.9: {stats['p99_9']:>8.1f} ns | Mpps: {stats['throughput_mpps']:>5.2f}")

    # Display comparison table
    print("\n" + "=" * 90)
    print(f"{'Architecture':<36} | {'p50 (ns)':<9} | {'p90 (ns)':<9} | {'p99 (ns)':<9} | {'p99.9 (ns)':<10} | {'Mpps':<6}")
    print("-" * 90)
    for name, s in results.items():
        print(f"{name:<36} | {s['p50']:>9.1f} | {s['p90']:>9.1f} | {s['p99']:>9.1f} | {s['p99_9']:>10.1f} | {s['throughput_mpps']:>6.2f}")
    print("=" * 90)

    # Save to json
    output_dir = os.path.join(os.path.dirname(__file__), "..", "docs")
    os.makedirs(output_dir, exist_ok=True)
    json_path = os.path.join(output_dir, "benchmark_results.json")
    with open(json_path, "w") as f:
        json.dump(results, f, indent=2)
    print(f"\n[OK] Results saved to: {json_path}")
    return results

if __name__ == "__main__":
    n = 100000
    if len(sys.argv) > 1:
        n = int(sys.argv[1])
    run_benchmarks(n)
