# Bare-Metal OS & Hardware Tuning Guide for Kernel-Bypass I/O

To achieve sub-microsecond determinism in High-Frequency Trading (HFT) and ultra-low latency packet processing, standard Linux server installations must be tuned at the BIOS, kernel, and NIC levels.

---

## 1. Linux Kernel Boot Parameters (`/etc/default/grub`)

Configure the kernel bootloader command line with the following parameters:

```bash
GRUB_CMDLINE_LINUX="isolcpus=2-7 nohz_full=2-7 rcu_nocbs=2-7 processor.max_cstate=0 intel_idle.max_cstate=0 intel_pstate=disable clocksource=tsc tsc=reliable audit=0 nosoftlockup mce=ignore_ce hugepagesz=1G hugepages=8 default_hugepagesz=1G"
```

### Parameter Explanations:
* `isolcpus=2-7`: Excludes CPU cores 2 to 7 from the Linux OS task scheduler. No general processes will be scheduled on these cores.
* `nohz_full=2-7`: Eliminates the OS timer tick (jiffies) on isolated cores whenever only one thread is running.
* `rcu_nocbs=2-7`: Offloads RCU (Read-Copy Update) callbacks to non-isolated cores (Cores 0-1).
* `intel_idle.max_cstate=0`: Disables CPU power saving idle states (prevents CPU core spin-down latency penalties).
* `intel_pstate=disable`: Disables dynamic clock scaling; locks the CPU core to base maximum frequency.
* `clocksource=tsc tsc=reliable`: Enforces the Time Stamp Counter (TSC) as the primary wall clock, enabling single-cycle `rdtsc` readings.

---

## 2. Hugepage Configuration

Pre-allocate 1GB hugepages at boot time:

```bash
# Verify hugepages allocated
cat /proc/meminfo | grep -i huge

# Mount hugepages filesystem
mkdir -p /mnt/huge
mount -t hugetlbfs nodev /mnt/huge
```

---

## 3. Network Interface Card (NIC) Tuning

Disable interrupt moderation and maximize hardware descriptors:

```bash
# Disable adaptive interrupt throttling
sudo ethtool -C eth0 adaptive-rx off adaptive-tx off rx-usecs 0 tx-usecs 0

# Maximize hardware descriptor ring sizes
sudo ethtool -G eth0 rx 4096 tx 4096

# Disable Ethernet pause frames (flow control) to avoid head-of-line blocking
sudo ethtool -A eth0 autoneg off rx off tx off

# Enable hardware timestamping on NIC
sudo ethtool -T eth0
```

---

## 4. NUMA Node Alignment

Always pin your PMD packet worker threads and allocate your memory pools on the **same NUMA node** where the PCIe NIC is physically attached:

```bash
# Identify which NUMA node your NIC is attached to:
cat /sys/class/net/eth0/device/numa_node

# Example: If NUMA node is 0, launch your process pinned to Cores on Node 0:
numactl --cpunodebind=0 --membind=0 ./build/kernel_bypass_demo
```
