// SPDX-License-Identifier: BSD-2-Clause-Patent
// Default-off CPU frequency control for this board's EPSS frequency domains (kona).
// Adapted from the reference board's CpuFreqProbe (UniXNU-sheng, SM8550): the EPSS register
// layout is the same qcom-cpufreq-hw-epss interface, and the SM8250 addresses and domain CPU
// counts come from this board's own device tree (kona.dtsi:325-330) and the same SoC's pipa
// port, which votes the identical hardware. This board's device tree declares no EPSS L3, so
// the L3 window the SM8550 version maps is absent here. `cpufreq=<n>`:
//   1  read-only: report each domain's enable bit, current/requested level and its highest LUT entry
//   2  additionally request that highest non-turbo level in domain 0 (the boot CPU's cluster)
//   3  the same in every domain once it reads enabled, and the highest L3 level
// Optional `alioth-cpufreq-cap=<MHz>`: mode 3 requests the highest non-turbo level at or below it (domains and L3).
// Register layout is the qcom-cpufreq-hw "epss" data of the pinned mainline tree (reg_enable 0x0, reg_domain_state 0x20,
// reg_dcvs_ctrl 0xb0, reg_freq_lut 0x100 with 4-byte rows, reg_perf_state 0x320, per-core perf_state rows +4*i for the
// policy's other CPUs when dcvs_ctrl bit 0 is set); the three domain windows come from the cpufreq@17d91000 node of
// sm8550.dtsi, their CPU counts from the cpus' qcom,freq-domain (3, 4, 1). The L3 is osm-l3.c "qcom,epss-l3" (the sm8550
// node interconnect@17d90000): REG_ENABLE 0x0, LUT 0x100 with 4-byte rows, vote EPSS_REG_L3_VOTE 0x90; only those three
// offsets are touched there. LUT row: bits 31:30 source, 18:16 core count (1 = turbo), 7:0 L value; an L value is a
// multiple of the 19.2 MHz bi_tcxo_div2 clock, source 0 is GPLL0/2.
// A cluster whose cores are all off reads enable 0 and state 0 (int-143 read at 7 s, before the secondary cores ran), so the
// probe maps the windows once and sheng_cpufreq_poll(), called every log round, votes each domain the first time it reads
// enabled and refreshes the row. Nothing here is validated on the device until a boot has shown it.
#include <IOKit/IOService.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <pexpert/pexpert.h>
#include <kern/thread.h>
extern "C" {
#include <mach/machine.h>
#include <mach/processor_info.h>
#include <machine/machine_routines.h>
extern processor_t processor_array[64];
extern void processor_cpu_load_info(processor_t processor, natural_t *ticks);
}

extern "C" {
char native_cpufreq_row[120];
volatile uint32_t native_cpufreq_stage;
}

namespace {
constexpr uint64_t kDomainBase[3] = {0x18591000, 0x18592000, 0x18593000};
constexpr unsigned kDomainCpus[3] = {4, 3, 1};
constexpr uint64_t kWindowSize = 0x1000;
constexpr uint32_t kRegEnable = 0x0, kRegDomainState = 0x20, kRegDcvsCtrl = 0xb0, kRegFreqLut = 0x100, kRegPerfState = 0x320;
constexpr unsigned kLutEntries = 40;
constexpr uint32_t kXoKHz = 19200;        // bi_tcxo_div2
constexpr uint32_t kGpllHalfKHz = 300000; // GPLL0 600 MHz / CLK_HW_DIV 2

struct Window {
    IOMemoryMap *map;
    uintptr_t va;
    int voted;          // level written, -1 none
    uint32_t votedKHz;
    uint32_t preKHz;    // domain state the first time it read enabled, before the vote
};
Window gDomain[3];
unsigned gMode;
uint32_t gCapKHz;
bool standby254;
bool gIdleLow = false;
IOLock *gLock;

// SM8250 (kona) TSENS v2 (qcom,tsens24xx) from 9707f.dtb:
//   tsens0: SROT 0x0c222000, TM 0x0c263000
//   tsens1: SROT 0x0c223000, TM 0x0c265000
// TM Sn_STATUS at 0xa0 + 4*n: bits 11:0 signed tenths of deg C, bit 21 valid.
constexpr uint64_t kTsensSrot[2] = {0x0c222000, 0x0c223000};
constexpr uint64_t kTsensTm[2] = {0x0c263000, 0x0c265000};
constexpr uint32_t kTsensCtrl = 0x4, kTsensStatus = 0xa0, kTsensValid = 1u << 21;
IOMemoryMap *gTsensSrotMap[2], *gTsensTmMap[2];
uintptr_t gTsensSrotVa[2], gTsensTmVa[2];
int32_t gMaxDeciC = -9999;   // tenths of deg C
int gThermTier = 0;          // 0=normal, 1=warm(>=82C -> d1/d2 1800MHz), 2=hot(>=90C -> all 1200MHz)
uint32_t gThermValidCnt = 0;

uint32_t rd32(uintptr_t base, uint32_t reg) {return *reinterpret_cast<volatile uint32_t *>(base + reg);}
void initTsens() {
    for (unsigned c = 0; c < 2; ++c) {
        IODeviceMemory *ms = IODeviceMemory::withRange(kTsensSrot[c], kWindowSize);
        gTsensSrotMap[c] = ms ? ms->map(kIOMapAnywhere | kIOMapInhibitCache) : nullptr;
        if (ms) ms->release();
        gTsensSrotVa[c] = gTsensSrotMap[c] ? static_cast<uintptr_t>(gTsensSrotMap[c]->getVirtualAddress()) : 0;
        IODeviceMemory *mt = IODeviceMemory::withRange(kTsensTm[c], kWindowSize);
        gTsensTmMap[c] = mt ? mt->map(kIOMapAnywhere | kIOMapInhibitCache) : nullptr;
        if (mt) mt->release();
        gTsensTmVa[c] = gTsensTmMap[c] ? static_cast<uintptr_t>(gTsensTmMap[c]->getVirtualAddress()) : 0;
    }
}

void pollTsens() {
    int32_t maxT = -9999;
    uint32_t validCnt = 0;
    for (unsigned c = 0; c < 2; ++c) {
        if (!gTsensSrotVa[c] || !gTsensTmVa[c]) continue;
        uint32_t ctrl = rd32(gTsensSrotVa[c], kTsensCtrl);
        if (!(ctrl & 1u)) continue;
        for (unsigned s = 0; s < 16; ++s) {
            if (!((ctrl >> (3 + s)) & 1u)) continue;
            uint32_t st = rd32(gTsensTmVa[c], kTsensStatus + s * 4);
            if (!(st & kTsensValid)) continue;
            int32_t raw = static_cast<int32_t>(st & 0xfffu);
            if (raw & 0x800) raw |= ~0xfff;
            if (raw < -200 || raw > 1300) continue;
            ++validCnt;
            if (raw > maxT) maxT = raw;
        }
    }
    gThermValidCnt = validCnt;
    if (validCnt) {
        gMaxDeciC = maxT;
        int prev = gThermTier;
        if (gThermTier == 0) {
            if (maxT >= 900) gThermTier = 2;
            else if (maxT >= 820) gThermTier = 1;
        } else if (gThermTier == 1) {
            if (maxT >= 900) gThermTier = 2;
            else if (maxT <= 760) gThermTier = 0;
        } else {
            if (maxT <= 840) gThermTier = (maxT <= 760) ? 0 : 1;
        }
        (void)prev;
    }
}


void wr32(uintptr_t base, uint32_t reg, uint32_t value) {
    *reinterpret_cast<volatile uint32_t *>(base + reg) = value;
    __asm__ volatile("dsb sy" ::: "memory");
}
uint32_t lutKHz(uint32_t row) {return (row >> 30) ? kXoKHz * (row & 0xff) : kGpllHalfKHz;}

// Highest non-turbo LUT level (at or below the cap when one is set); the table ends at two equal frequencies.
int pickLevel(uintptr_t va, bool turboMatters, uint32_t *khzOut, unsigned *rowsOut) {
    int best = -1; uint32_t bestKHz = 0, prev = 0; unsigned rows = 0;
    for (unsigned i = 0; i < kLutEntries; ++i) {
        uint32_t row = rd32(va, kRegFreqLut + i * 4);
        uint32_t khz = lutKHz(row);
        if (i > 0 && khz == prev) break;
        rows = i + 1;
        prev = khz;
        if (turboMatters && ((row >> 16) & 7) == 1) continue;
        if (gCapKHz && khz > gCapKHz) continue;
        if (khz >= bestKHz) {best = (int)i; bestKHz = khz;}
    }
    if (best < 0 && rows > 0) {
        best = 0;
        bestKHz = lutKHz(rd32(va, kRegFreqLut));
    }
    if (khzOut) *khzOut = bestKHz;
    if (rowsOut) *rowsOut = rows;
    return best;
}

bool mapWindow(Window &w, uint64_t base) {
    IODeviceMemory *memory = IODeviceMemory::withRange(base, kWindowSize);
    w.map = memory ? memory->map(kIOMapAnywhere | kIOMapInhibitCache) : nullptr;
    if (memory) memory->release();
    w.va = w.map ? static_cast<uintptr_t>(w.map->getVirtualAddress()) : 0;
    w.voted = -1;
    return w.va != 0;
}

// Per-cluster state for true load-based DVFS (d0: cores 0-3, d1: cores 4-6, d2: core 7)
constexpr unsigned kClusterFirstCpu[3] = {0, 4, 7};
constexpr uint32_t kClusterFloorKHz[3] = {576000u, 710400u, 844800u};
constexpr uint32_t kClusterBoostKHz[3] = {1804800u, 2419200u, 3187200u}; // snappy touch boost (SM8250-AC 3.19GHz Prime)
uint32_t gClusterTargetKHz[3] = {1804800u, 2419200u, 3187200u};
uint32_t gClusterMaxKHz[3] = {1804800u, 2419200u, 3187200u};
unsigned gClusterDownCnt[3] = {0, 0, 0};
volatile uint32_t gTouchBoostWindows = 0;
uint8_t gLastBusyPct[3] = {0, 0, 0};
bool gDvfsThreadStarted = false;

void voteDomainCap(unsigned d, uint32_t capKHz) {
    Window &w = gDomain[d];
    if (!w.va || !(rd32(w.va, kRegEnable) & 1)) return;
    uint32_t khz = 0;
    const uint32_t saved = gCapKHz;
    uint32_t eff = saved;
    if (capKHz && (!eff || eff > capKHz)) eff = capKHz;
    if (standby254) {
        uint32_t sb = (d == 0) ? 350000u : 750000u;
        if (!eff || eff > sb) eff = sb;
    }
    if (gThermTier == 2 && (!eff || eff > 1200000u)) eff = 1200000u;
    else if (gThermTier == 1 && d >= 1 && (!eff || eff > 1800000u)) eff = 1800000u;
    gCapKHz = eff;
    int level = pickLevel(w.va, d != 2, &khz, nullptr);
    gCapKHz = saved;
    if (level < 0) return;
    if (w.voted < 0) {
        w.preKHz = (rd32(w.va, kRegDomainState) & 0xff) * kXoKHz;
        uint32_t maxK = 0;
        const uint32_t sv2 = gCapKHz; gCapKHz = 0;
        (void)pickLevel(w.va, d != 2, &maxK, nullptr);
        gCapKHz = sv2;
        if (maxK) gClusterMaxKHz[d] = maxK;
    }
    if (w.voted == level) return;
    wr32(w.va, kRegPerfState, (uint32_t)level);
    if (rd32(w.va, kRegDcvsCtrl) & 1)
        for (unsigned c = 1; c < kDomainCpus[d]; ++c) wr32(w.va, kRegPerfState + c * 4, (uint32_t)level);
    w.voted = level;
    w.votedKHz = khz;
}

void voteDomain(unsigned d) {
    voteDomainCap(d, gClusterTargetKHz[d]);
}

void refreshRow() {
    char *out = native_cpufreq_row;
    const size_t cap = sizeof(native_cpufreq_row);
    unsigned n = (unsigned)snprintf(out, cap, "CPUFREQ");
    for (unsigned d = 0; d < 3 && n < cap; ++d) {
        Window &w = gDomain[d];
        if (!w.va) {n += (unsigned)snprintf(out + n, cap - n, " d%u:-", d); continue;}
        uint32_t enable = rd32(w.va, kRegEnable) & 1, state = (rd32(w.va, kRegDomainState) & 0xff) * kXoKHz / 1000;
        if (w.voted >= 0)
            n += (unsigned)snprintf(out + n, cap - n, " d%u:%u/%u(%u%%)", d, state, w.votedKHz / 1000, gLastBusyPct[d]);
        else
            n += (unsigned)snprintf(out + n, cap - n, " d%u:e%u/%u", d, enable, state);
    }
    if (gThermValidCnt && n < cap)
        n += (unsigned)snprintf(out + n, cap - n, " t%d.%d th%d %s",
                                gMaxDeciC / 10, (gMaxDeciC < 0 ? -gMaxDeciC : gMaxDeciC) % 10,
                                gThermTier, standby254 ? "sb" : (gIdleLow ? "idle" : "act"));
}

static void dvfsLoop(void *, wait_result_t) {
    IOSleep(45000); // boot guard: keep full speed until SpringBoard is live
    natural_t prevTicks[8][CPU_STATE_MAX] = {};
    bool havePrev = false;
    for (;;) {
        IOSleep(25);
        if (gMode != 3 || !gLock) { IOSleep(200); continue; }

        uint64_t clBusy[3] = {0, 0, 0}, clTot[3] = {0, 0, 0};
        unsigned clMaxPct[3] = {0, 0, 0};
        int maxc = ml_get_max_cpu_number();
        if (maxc > 7) maxc = 7;
        for (unsigned d = 0; d < 3; ++d) {
            unsigned c0 = kClusterFirstCpu[d];
            for (unsigned c = 0; c < kDomainCpus[d]; ++c) {
                int cpu = (int)(c0 + c);
                if (cpu > maxc) continue;
                processor_t pr = processor_array[cpu];
                if (!pr) continue;
                natural_t cur[CPU_STATE_MAX] = {};
                processor_cpu_load_info(pr, cur);
                if (havePrev) {
                    uint32_t du = (uint32_t)(cur[CPU_STATE_USER]   - prevTicks[cpu][CPU_STATE_USER]);
                    uint32_t ds = (uint32_t)(cur[CPU_STATE_SYSTEM] - prevTicks[cpu][CPU_STATE_SYSTEM]);
                    uint32_t dn = (uint32_t)(cur[CPU_STATE_NICE]   - prevTicks[cpu][CPU_STATE_NICE]);
                    uint32_t di = (uint32_t)(cur[CPU_STATE_IDLE]   - prevTicks[cpu][CPU_STATE_IDLE]);
                    uint64_t cb = (uint64_t)du + ds + dn;
                    uint64_t ct = cb + di;
                    clBusy[d] += cb;
                    clTot[d] += ct;
                    if (ct) {
                        unsigned cpct = (unsigned)((cb * 100ull) / ct);
                        if (cpct > clMaxPct[d]) clMaxPct[d] = cpct;
                    }
                }
                for (unsigned k = 0; k < CPU_STATE_MAX; ++k) prevTicks[cpu][k] = cur[k];
            }
        }
        if (!havePrev) { havePrev = true; continue; }

        uint32_t tb = __atomic_load_n(&gTouchBoostWindows, __ATOMIC_ACQUIRE);
        if (tb > 0) __atomic_sub_fetch(&gTouchBoostWindows, 1u, __ATOMIC_RELAXED);

        IOLockLock(gLock);
        bool allIdle = true;
        for (unsigned d = 0; d < 3; ++d) {
            Window &w = gDomain[d];
            if (!w.va || !(rd32(w.va, kRegEnable) & 1)) continue;
            unsigned avgPct = clTot[d] ? (unsigned)((clBusy[d] * 100ull) / clTot[d]) : 0u;
            unsigned pct = clMaxPct[d] > avgPct ? clMaxPct[d] : avgPct;
            gLastBusyPct[d] = (uint8_t)pct;
            if (pct >= 15u) allIdle = false;

            uint32_t cur = w.votedKHz ? w.votedKHz : gClusterMaxKHz[d];
            uint32_t want = cur;
            if (standby254) {
                want = (d == 0) ? 350000u : 750000u;
                gClusterDownCnt[d] = 0;
            } else if (pct >= 60u) {
                want = gClusterMaxKHz[d];
                gClusterDownCnt[d] = 0;
            } else if (pct >= 15u) {
                uint32_t scaled = (uint32_t)((uint64_t)cur * pct / 70u);
                if (scaled > gClusterMaxKHz[d]) scaled = gClusterMaxKHz[d];
                if (scaled < kClusterFloorKHz[d]) scaled = kClusterFloorKHz[d];
                if (scaled >= cur) {
                    want = scaled;
                    gClusterDownCnt[d] = 0;
                } else if (++gClusterDownCnt[d] >= 6u) {
                    want = scaled;
                    gClusterDownCnt[d] = 0;
                }
            } else {
                if (++gClusterDownCnt[d] >= 6u) {
                    // smooth step down toward floor
                    uint32_t step = (cur > kClusterFloorKHz[d] + 350000u) ? (cur - 350000u) : kClusterFloorKHz[d];
                    want = step;
                    gClusterDownCnt[d] = 0;
                }
            }
            if (!standby254 && tb > 0 && kClusterBoostKHz[d] && want < kClusterBoostKHz[d]) {
                want = kClusterBoostKHz[d];
                gClusterDownCnt[d] = 0;
            }
            gClusterTargetKHz[d] = want;
            voteDomainCap(d, want);
        }
        gIdleLow = allIdle && (tb == 0);
        refreshRow();
        IOLockUnlock(gLock);
    }
}
}

extern "C" void sheng_cpufreq_poll(void) {
    if (!gMode || !gLock) return;
    IOLockLock(gLock);
    int oldTier = gThermTier;
    pollTsens();
    bool tierChanged = (gThermTier != oldTier);
    if (gMode == 3 && !gDvfsThreadStarted) {
        gDvfsThreadStarted = true;
        thread_t th = nullptr;
        if (kernel_thread_start(dvfsLoop, nullptr, &th) == KERN_SUCCESS) thread_deallocate(th);
    }
    for (unsigned d = 0; d < 3; ++d) {
        Window &w = gDomain[d];
        bool wanted = gMode >= 3 || (gMode == 2 && d == 0);
        if (w.va && wanted && (w.voted < 0 || tierChanged) && (rd32(w.va, kRegEnable) & 1)) voteDomain(d);
    }
    refreshRow();
    native_cpufreq_stage = 2;
    IOLockUnlock(gLock);
}

extern "C" void y700_cpufreq_touch_boost(void) {
    uint32_t prev = __atomic_exchange_n(&gTouchBoostWindows, 8u, __ATOMIC_ACQ_REL); // 8 * 25ms = 200ms
    if (prev == 0 && gMode == 3 && gLock && !standby254) {
        if (IOLockTryLock(gLock)) {
            for (unsigned d = 0; d < 3; ++d) {
                if (gDomain[d].va && kClusterBoostKHz[d] > gClusterTargetKHz[d]) {
                    gClusterTargetKHz[d] = kClusterBoostKHz[d];
                    gClusterDownCnt[d] = 0;
                    voteDomainCap(d, kClusterBoostKHz[d]);
                }
            }
            gIdleLow = false;
            IOLockUnlock(gLock);
        }
    }
}
extern "C" void y700_cpufreq_set_tier(int tier) {
    if (tier >= 3) y700_cpufreq_touch_boost();
}
extern "C" void y700_cpufreq_set_idle(bool idle) {
    if (!idle) y700_cpufreq_touch_boost();
}
extern "C" void y700_standby254(bool low) {
    if(gMode!=3 || !gLock)return;
    IOLockLock(gLock);
    standby254=low;
    for(unsigned d=0;d<3;++d){
        Window &w=gDomain[d];
        if(!w.va || w.voted<0)continue;
        if(rd32(w.va,kRegEnable)&1)voteDomain(d);
        else w.voted=-1;
    }
    refreshRow();
    IOLockUnlock(gLock);
}
extern "C" void sheng_cpufreq_probe(void) {
    unsigned mode = 0, capMHz = 0;
    PE_parse_boot_argn("cpufreq", &mode, sizeof(mode));
    PE_parse_boot_argn("alioth-cpufreq-cap", &capMHz, sizeof(capMHz));
    if (!mode || gLock) return;
    gLock = IOLockAlloc();
    if (!gLock) return;
    native_cpufreq_stage = 1;
    gCapKHz = capMHz * 1000;
    for (unsigned d = 0; d < 3; ++d) mapWindow(gDomain[d], kDomainBase[d]);
    initTsens();
    gMode = mode;
    sheng_cpufreq_poll();
}