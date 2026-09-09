#!/usr/bin/env python3
"""
Generates clean SVG charts from benchmark results for GitHub README display.
"""

import json
import os

def generate_svg_latency_chart(data, output_path):
    # Architecture, p50, p99
    labels = []
    p50_vals = []
    p99_vals = []
    colors = ["#e74c3c", "#f39c12", "#3498db", "#2ecc71"]

    for name in [
        "POSIX Socket (Kernel Path)",
        "io_uring SQPOLL (Fixed Buffers)",
        "AF_XDP (XSK UMEM Fast Path)",
        "Kernel-Bypass SPSC + PMD (DPDK/EF_VI)"
    ]:
        if name in data:
            short_name = name.split(" (")[0]
            labels.append(short_name)
            p50_vals.append(data[name]["p50"])
            p99_vals.append(data[name]["p99"])

    width = 820
    height = 360
    margin_left = 220
    margin_right = 60
    margin_top = 60
    margin_bottom = 50
    chart_width = width - margin_left - margin_right
    max_val = max(p99_vals) * 1.15

    svg = []
    svg.append(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {width} {height}" width="100%" height="100%">')
    svg.append('<style>')
    svg.append('text { font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Helvetica, Arial, sans-serif; }')
    svg.append('.title { font-size: 16px; font-weight: 700; fill: #1f2937; }')
    svg.append('.subtitle { font-size: 12px; fill: #6b7280; }')
    svg.append('.label { font-size: 12px; font-weight: 600; fill: #374151; }')
    svg.append('.val-text { font-size: 11px; font-weight: 700; fill: #ffffff; }')
    svg.append('.axis-text { font-size: 10px; fill: #9ca3af; }')
    svg.append('.grid { stroke: #e5e7eb; stroke-dasharray: 4,4; }')
    svg.append('</style>')

    # Background
    svg.append(f'<rect width="{width}" height="{height}" fill="#ffffff" rx="8" stroke="#e5e7eb"/>')

    # Title
    svg.append(f'<text x="24" y="32" class="title">I/O Latency Benchmark Comparison: Kernel vs Bypass</text>')
    svg.append(f'<text x="24" y="48" class="subtitle">Lower is better • Nanoseconds per packet (p50 median vs p99 tail)</text>')

    # Horizontal bars
    bar_height = 24
    group_spacing = 64

    for i, label in enumerate(labels):
        y_group = margin_top + i * group_spacing
        
        # Label
        svg.append(f'<text x="{margin_left - 12}" y="{y_group + 22}" text-anchor="end" class="label">{label}</text>')
        
        # p50 bar
        p50 = p50_vals[i]
        bar_w50 = max(20, (p50 / max_val) * chart_width)
        color = colors[i % len(colors)]
        svg.append(f'<rect x="{margin_left}" y="{y_group}" width="{bar_w50}" height="{bar_height}" fill="{color}" rx="4"/>')
        svg.append(f'<text x="{margin_left + bar_w50 + 8}" y="{y_group + 17}" font-size="11" font-weight="700" fill="{color}">{p50:.0f} ns (p50)</text>')

        # p99 bar
        p99 = p99_vals[i]
        bar_w99 = max(20, (p99 / max_val) * chart_width)
        svg.append(f'<rect x="{margin_left}" y="{y_group + 28}" width="{bar_w99}" height="14" fill="{color}" fill-opacity="0.35" rx="3"/>')
        svg.append(f'<text x="{margin_left + bar_w99 + 8}" y="{y_group + 40}" font-size="10" font-weight="600" fill="#6b7280">{p99:.0f} ns (p99)</text>')

    # Legend
    leg_x = width - 260
    svg.append(f'<rect x="{leg_x}" y="20" width="12" height="12" fill="#1f2937" rx="2"/>')
    svg.append(f'<text x="{leg_x + 18}" y="30" font-size="11" fill="#374151">Median (p50)</text>')
    svg.append(f'<rect x="{leg_x + 110}" y="20" width="12" height="12" fill="#1f2937" fill-opacity="0.35" rx="2"/>')
    svg.append(f'<text x="{leg_x + 128}" y="30" font-size="11" fill="#374151">Tail (p99)</text>')

    svg.append('</svg>')

    os.makedirs(os.path.dirname(output_path), exist_ok=True)
    with open(output_path, "w", encoding="utf-8") as f:
        f.write("\n".join(svg))
    print(f"[OK] Generated SVG chart: {output_path}")

def main():
    bench_json = os.path.join(os.path.dirname(__file__), "..", "docs", "benchmark_results.json")
    if not os.path.exists(bench_json):
        from run_benchmarks import run_benchmarks
        data = run_benchmarks(100000)
    else:
        with open(bench_json) as f:
            data = json.load(f)

    svg_path = os.path.join(os.path.dirname(__file__), "..", "docs", "assets", "latency_comparison.svg")
    generate_svg_latency_chart(data, svg_path)

if __name__ == "__main__":
    main()
