extern "C" int y700_off_supported(void);
// SPDX-License-Identifier: BSD-2-Clause-Patent
// Lenovo Legion Y700 Gen 1 (TB-9707F, SM8250) Novatek NT36523 SPI touchscreen driver.
// Hardware facts from 9707f.dts, gcc-kona.c, pinctrl-kona.c, and NT36523 memory map.
#include <IOKit/IOService.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <libkern/c++/OSSharedPtr.h>
#include <kern/thread.h>
extern "C" boolean_t ml_set_interrupts_enabled(boolean_t);
#include <sys/vnode.h>
#include <sys/uio.h>
#include <sys/fcntl.h>
/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* Qualcomm signed firmware images (.mbn, an ELF32 or ELF64 whose program headers carry the segment types in p_flags) as the peripheral
 * authentication service takes them: the metadata handed to the secure world (the ELF and program headers followed by the hash
 * segment), the extent of the loadable segments and where each one goes in the carveout. Pure parsing over a read callback: no
 * allocation, no hardware, so the same code runs in the kernel and in the host tests. */
#ifndef QCOM_MDT_H
#define QCOM_MDT_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
extern volatile uint32_t native_data_write_back;
extern volatile uint64_t native_data_io_read_bytes, native_data_io_read_ticks,
                         native_data_io_write_bytes, native_data_io_write_ticks,
                         native_data_flushes, native_data_flush_ticks, native_data_flush_blocks;
}
extern "C" {
#endif

#define QCOM_MDT_MAX_SEGMENTS 64u
#define QCOM_MDT_TYPE_MASK (7u << 24)
#define QCOM_MDT_TYPE_HASH (2u << 24)
#define QCOM_MDT_RELOCATABLE (1u << 27)

/* Reads length bytes at offset of the image file into to; returns 0 on success. */
typedef int (*QcomMdtRead)(void *context, uint64_t offset, void *to, size_t length);

typedef struct {
    uint64_t file_offset, file_size, memory_size, address;  /* address: p_paddr */
    uint32_t flags;
    uint8_t load;  /* a loadable segment (PT_LOAD, not the hash, memory size not zero) */
} QcomMdtSegment;

typedef struct {
    uint8_t elf64;
    uint32_t count;
    QcomMdtSegment segment[QCOM_MDT_MAX_SEGMENTS];
    int hash;                        /* index of the hash segment */
    uint64_t header_size;            /* p_filesz of the first program header: ELF header plus program headers */
    uint64_t min_address, max_address;  /* of the loadable segments */
    uint8_t relocatable;
    uint64_t file_size;
} QcomMdtImage;

enum {
    QcomMdtOk = 0,
    QcomMdtReadError = -1,
    QcomMdtNotElf = -2,
    QcomMdtBadHeaders = -3,
    QcomMdtNoHash = -4,
    QcomMdtTooMany = -5,
    QcomMdtNoSegments = -6,
    QcomMdtOutside = -7,
    QcomMdtTooSmall = -8,
};

/* Parses the ELF and program headers of an image of file_size bytes. */
int qcom_mdt_parse(QcomMdtImage *image, uint64_t file_size, QcomMdtRead read, void *context);

/* Bytes of the metadata blob for the authentication service: the header part and the hash segment. */
uint64_t qcom_mdt_metadata_size(const QcomMdtImage *image);

/* Writes the metadata blob (qcom_mdt_metadata_size bytes) to to. The hash segment must lie inside the file: images split into .bNN
 * files are joined into one .mbn on the host before they are installed. */
int qcom_mdt_metadata(const QcomMdtImage *image, QcomMdtRead read, void *context, uint8_t *to, uint64_t capacity);

/* Bytes the loadable segments span (the end rounded up to 4 KiB, minus the lowest address): the size to hand to the memory setup call
 * of a relocatable image. */
uint64_t qcom_mdt_span(const QcomMdtImage *image);

/* Offset of a loadable segment inside a carveout of region_size bytes at region_base: relocatable images are placed by their offset from
 * the lowest segment, fixed ones by their address. Returns QcomMdtOutside if the segment does not fit. */
int qcom_mdt_place(const QcomMdtImage *image, unsigned index, uint64_t region_base, uint64_t region_size, uint64_t *offset);

/* A split image (NAME.b00, NAME.b01, ... as found on the device's firmware partition) read as the joined image: the bytes of program
 * header i's segment come from piece i (NAME.bNN) at the segment's file offset, piece 0 being the ELF and program headers; whatever
 * lies between the pieces reads as zero. The pieces are the caller's files. */
typedef int (*QcomMdtPieceRead)(void *context, unsigned piece, uint64_t offset, void *to, size_t length);
typedef struct {
    uint32_t count;
    struct {uint64_t offset, size;} piece[QCOM_MDT_MAX_SEGMENTS];  /* size 0: no piece file for this header */
    uint64_t size;                                                  /* bytes of the joined image */
} QcomMdtSplit;

/* Lays out the pieces from the headers (the bytes of NAME.b00, or the start of NAME.mdt). */
int qcom_mdt_split(QcomMdtSplit *split, const uint8_t *headers, size_t length);
/* Reads a range of the joined image. */
int qcom_mdt_split_read(const QcomMdtSplit *split, QcomMdtPieceRead read, void *context, uint64_t offset, void *to, size_t length);

#ifdef __cplusplus
}
#endif
#endif

#include <pexpert/pexpert.h>
#include <string.h>
#include "SmmuBypass.h"

extern "C" {
extern uint64_t y700Stop[12]; extern uint32_t y700Late;
extern uint64_t y700FirstIO[5];
extern volatile uint64_t native_ufs_block_reads,native_data_persist_present,native_data_persist_errors,native_data_persist_writes;
extern volatile uint32_t native_data_persist_gpt_after,native_data_persist_state,native_data_persist_header;
extern volatile uint32_t native_hid_input_events[8],native_legacy_transfer_calls;
extern volatile uint64_t yHomeStart,yHomeSent,yFrameStats[32];
extern volatile uint32_t native_touch_hid_multi[3],edge145[4];
extern volatile uint32_t native_touch_edge_stats[4];
extern volatile int32_t native_buttons_stats[16] __attribute__((weak_import));
extern char native_battery_row[120] __attribute__((weak_import));
extern volatile int native_battery_error __attribute__((weak_import));
extern volatile unsigned native_battery_published __attribute__((weak_import));
extern volatile unsigned native_battery_match __attribute__((weak_import));
extern volatile int32_t native_backlight_stats[16] __attribute__((weak_import));
extern volatile uint32_t y700_pcie_stats[4] __attribute__((weak_import));
static volatile uint32_t bottom144[5];
volatile uint64_t yDrag135[16];
extern volatile uint64_t armcpu_ipi_sent;
volatile uint64_t yStart136[6];
static uint64_t firstTouch,lastTouch;
static unsigned contactStarts;
// NT36523 history buffer: board firmware table at 0x2de8c; 128 bytes per NT36523 Linux driver.
// Single writer on SPI thread. USB heartbeat releases the slot after printing.
static struct {
    unsigned ready,seq,us,irq,preIrq,normal,age,wait;
    int historyRc,stateRc;
    uint8_t bytes[128],reset[5];
} hist229;
static volatile unsigned low230,high230,edge230;
static volatile unsigned full228,partial228,fast228,slow228,wait228,load228,irq228;
static volatile unsigned fwTries,fwOK,fwMarker,fwFailures,fwBackoffs;
static volatile unsigned tStage,invalidFrames,staleUps,loopMax,spiMax,hidMax,longest;
static uint64_t tNow(){uint64_t t; __asm__ volatile("mrs %0, cntvct_el0" : "=r"(t));return t;}
static unsigned lifts, repolls, polledLifts, readErrors, heldMs, releaseFailures;
struct proc;
extern char *proc_best_name(struct proc *);
extern int proc_pid(struct proc *);
extern void proc_iterate(unsigned, int (*)(struct proc *,void *), void *, int (*)(struct proc *,void *), void *);
#include "GeniSpi.h"
#include "NvtProtocol.h"
extern const uint8_t y700_nvt_fw_data[];
extern const size_t y700_nvt_fw_size;
extern void boot_progress_hud(const char *text);
extern volatile int native_hid_input_results[8];
extern void boot_progress_hud_row(unsigned rowIdx, const char *text);
extern char native_gpu_rows[32][256];
extern char native_adreno_metal_rows[48][96];
extern volatile uint32_t native_gpu_step;
extern volatile uint32_t y700_gpu_live[5];
extern volatile uint64_t native_adreno_submit_phase[7] __attribute__((weak_import));
extern volatile uint32_t native_adreno_method_stats[20][4] __attribute__((weak_import));
extern volatile int32_t armcpu_smp_psci_rc[8];
extern volatile uint32_t armcpu_smp_mpidr[8],armcpu_smp_fail[8],armcpu_smp_conduit,armcpu_boot_mpidr;
extern volatile uint32_t y130_stage[16];

extern volatile uint32_t y129_init[8],y129_check[8];
extern volatile uint32_t armcpu_quiesce_calls,armcpu_halt_calls;
extern volatile uint32_t armcpu_smp_step[8],armcpu_core_timer[8],armcpu_core_sgi[8],armcpu_smp_seen_mpidr[8],armcpu_cpu_init_completed,armcpu_smp_running;
extern volatile uint64_t y126calls[4][16] __attribute__((weak_import));
extern volatile uint64_t native_adreno_wait_outer[5] __attribute__((weak_import));
extern volatile uint32_t native_adreno_lock_max[4] __attribute__((weak_import));
extern char native_adreno_lock_holder[20] __attribute__((weak_import));
extern volatile uint32_t native_adreno_wait_diag[4] __attribute__((weak_import));
extern char native_adreno_wait_who[20] __attribute__((weak_import));
extern volatile uint32_t native_gpu_idle_max_us __attribute__((weak_import));
extern volatile uint32_t native_gpu_irq_live[3] __attribute__((weak_import));
extern volatile uint32_t native_adreno_unstick[14] __attribute__((weak_import));
extern volatile uint32_t native_adreno_stall[24] __attribute__((weak_import));
extern volatile uint32_t native_adreno_stall_mem[59] __attribute__((weak_import));
extern volatile uint32_t native_adreno_io_coherent __attribute__((weak_import));
extern volatile uint32_t native_adreno_coherent_skips[4] __attribute__((weak_import));
extern volatile uint64_t native_adreno_maint_phase[8][2] __attribute__((weak_import));
extern volatile uint64_t native_gpu_idle_sleeps __attribute__((weak_import));
extern volatile uint64_t native_gpu_idle_spins __attribute__((weak_import));
extern volatile uint32_t native_adreno_fence_pending[8] __attribute__((weak_import));
extern volatile uint32_t native_adreno_wc_distrusted __attribute__((weak_import));
extern volatile uint32_t native_adreno_wc_audit[6] __attribute__((weak_import));
extern "C" {
extern volatile uint32_t native_gop_ready __attribute__((weak));
extern volatile uint64_t native_gop_gpu_offers __attribute__((weak)),native_gop_gpu_completions __attribute__((weak)),native_gop_gpu_failures __attribute__((weak)),native_gop_gpu_abandoned __attribute__((weak));
extern volatile uint32_t native_gop_wait_reasons[4] __attribute__((weak));
extern volatile uint64_t native_adreno_import_diag[10] __attribute__((weak));
extern volatile uint64_t y700_scanout_import[3] __attribute__((weak));
}
extern volatile int native_gpu_addon_stage, native_gpu_addon_status, native_gpu_addon_files, native_gpu_addon_written, native_gpu_addon_failed, native_gpu_addon_error;
extern volatile int native_gpu_addon2_stage, native_gpu_addon2_status;
extern volatile int native_appsync_enabled, native_appsync_lib_stage, native_appsync_lib_status;
extern volatile int native_appsync_exec_stage, native_appsync_exec_status, native_appsync_helper_stage, native_appsync_helper_status;
extern volatile int native_appsync_sb_stage, native_appsync_sb_status;
extern volatile int native_appsync_exec_count[8];
extern volatile int native_appsync_sh_count[2];
extern volatile int native_appsync_exec_trace_head;
extern char native_appsync_exec_trace[128][32];
extern volatile uint32_t native_adreno_metal_marks[17];
extern char native_adreno_metal_rows[48][96];
extern volatile uint32_t native_adreno_view_diag[6];
extern volatile uint32_t native_legacy_swap_accepted_count, native_legacy_swap_rejected_count, native_legacy_rej_reason;
extern volatile uint64_t native_legacy_copy_n, native_legacy_copy_last, native_legacy_copy_max, native_legacy_copy_sum;
extern volatile uint32_t native_legacy_formats[10] __attribute__((weak_import));
extern volatile uint32_t native_ufs_dpu_state __attribute__((weak_import));
extern volatile uint32_t yRed247[13],yLock238[12],yFence232[6],yDisplay231[12],native_legacy_scan_return[3];
extern volatile uint32_t native_legacy_direct[14] __attribute__((weak_import));
extern char native_cpufreq_row[120] __attribute__((weak_import));
extern void sheng_cpufreq_poll(void) __attribute__((weak_import));
extern void y700_cpufreq_set_idle(bool idle) __attribute__((weak_import));
extern void y700_cpufreq_set_tier(int tier) __attribute__((weak_import));

extern int qcom_usb_debug_init(void) __attribute__((weak_import));
extern void qcom_usb_debug_poll(void) __attribute__((weak_import));
extern size_t qcom_usb_debug_write(const void *, size_t) __attribute__((weak_import));
extern int qcom_usb_debug_control_start(void) __attribute__((weak_import));
extern int qcom_usb_debug_control_take_reboot(void) __attribute__((weak_import));
extern int qcom_usb_debug_control_arm_reboot(void) __attribute__((weak_import));
extern void qcom_usb_debug_control_reset_now(void) __attribute__((weak_import));
extern int qcom_usb_debug_wait_drained(unsigned int) __attribute__((weak_import));
struct QudStatusHud {
    uint32_t phase, error; int32_t core_result;
    uint32_t qcom_result, restore_result, dma_mode, dma_lease_active;
    uint32_t vbus_owned, vbus_saved;
    uint32_t phy_owned, phy_saved, phy_applied, phy_restoring, stop_failed;
    uint32_t dma_address_width, hwparams0;
    uint32_t last_trace, trace_a, trace_b, traces;
    uint32_t poll_calls, last_poll_events, io_failed;
    uint64_t dma_pa, counter_frequency, cache_line, dropped;
    uint32_t domain_result, domain_stage, domain_bank, domain_slot, domain_asid;
    uint64_t tables_pa, dma_iova, domain_last_address, domain_last_expected, domain_last_readback;
    uint32_t diag_enabled, diag_checkpoint;
    uint64_t buffer_capacity, buffer_pending, buffer_high_water, buffer_accepted;
    uint64_t buffer_overflow, buffer_contended, buffer_replayed, transport_pending;
    uint64_t rx_overflow, control_replies;
    uint32_t rx_pending, rx_generation;
    uint32_t control_enabled, control_hook_owned, control_reboot_state, control_rejected;
};
extern void qcom_usb_debug_get_status(struct QudStatusHud *) __attribute__((weak_import));
extern volatile uint32_t dwc3_dbg[6] __attribute__((weak_import));
extern volatile uint32_t qud_recoveries __attribute__((weak_import));
extern int master_cpu;
extern processor_t cpu_to_processor(int cpu);
extern processor_t thread_bind(processor_t processor);
extern wait_result_t thread_block(thread_continue_t continuation);
extern volatile uint32_t native_adreno_bo_memory[8];
struct NativeAdrenoMetalDiagHud {
    uint32_t opens, busy, bad, closes, reports, property_reads, foreign_opens, foreign_type, name_reads, calls, last_selector, last_status, ext_entries, ext_selector, ext_status, ext_in, ext_out, tunnel_calls, probes, sel_bits[8], mb_maps, mb_calls, marks_total, marks[16], chk_macf, chk_res, chk_type, type_pass_lo, type_pass_hi, attach_status, inflight, inflight_since_calls, forced_unmaps;
    char opener[3][17];
    char reader[3][17];
    char name_reader[17];
    char starter[3][17];
    char report[64];
    char report2[64];
};
extern NativeAdrenoMetalDiagHud native_adreno_metal_diag;
struct NativeAdrenoClientTextHud { char name[20]; char text[64]; };
extern NativeAdrenoClientTextHud native_adreno_client_text[8];
struct NativeAdrenoOpenRecordHud { char name[20]; uint32_t type, macf, res, attach, foreign; };
struct NativeAdrenoClientRecordHud { char name[20]; uint32_t opens, refused, closes, slot, peak_mib, last_refusal; };
extern "C" {
extern NativeAdrenoOpenRecordHud native_adreno_open_log[8] __attribute__((weak_import));
extern NativeAdrenoClientRecordHud native_adreno_client_log[16] __attribute__((weak_import));
extern volatile uint32_t native_adreno_mount_fail[4] __attribute__((weak_import));
extern volatile uint32_t native_adreno_vm_fail[4] __attribute__((weak_import));
extern volatile uint32_t native_adreno_map_fail[7][2] __attribute__((weak_import));
extern volatile uint32_t native_adreno_global_fault[4] __attribute__((weak_import));
}

// Exported to NativeHidInput.cpp (ShengHidInput)
volatile uint32_t native_touch_seq = 0;
volatile uint32_t native_touch_count = 0;
volatile uint32_t native_touch_hid_reports = 0;
volatile int native_touch_xs[12] = {};
volatile int native_touch_ys[12] = {};
volatile int native_touch_ids[12] = {};
volatile uint32_t y700_touch_stage = 0;
volatile int y700_touch_err = 0;
volatile uint32_t y700_touch_frames = 0;
}

static int (*motionSink277)(void *,int16_t *);
static void *motionCtx277;
extern "C" void y700_motion_set_sink(int (*fn)(void *,int16_t *),void *ctx){
    motionCtx277=ctx;
    __atomic_store_n(&motionSink277,fn,__ATOMIC_RELEASE);
}
static void (*gTouchSink)(void *) = nullptr;
static void *gTouchSinkCtx = nullptr;
extern "C" void native_touch_set_sink(void (*sink)(void *), void *ctx) {
    gTouchSinkCtx = ctx;
    __atomic_store_n(&gTouchSink, sink, __ATOMIC_RELEASE);
}

extern "C" int armcpu_spi_attach(uint32_t, bool, void (*)(void *), void *, uint32_t *, uint64_t *) __attribute__((weak_import));
extern "C" int armcpu_spi_share(uint32_t, void (*)(void *), void *) __attribute__((weak_import));
static volatile uint32_t y700_touch_irq_stats[4]; // [0]=armed(1)/fail(2), [1]=irqs, [2]=spurious, [3]=rc
static volatile uint32_t gY700IrqSeq;
static volatile uint32_t *gY700TouchPin;
static void y700TouchIrq(void *) {
    if (!gY700TouchPin || !(gY700TouchPin[0xc / 4] & 1u)) {
        y700_touch_irq_stats[2] = y700_touch_irq_stats[2] + 1;
        return;
    }
    gY700TouchPin[0xc / 4] = 0;
    __asm__ volatile("dsb sy" ::: "memory");
    y700_touch_irq_stats[1] = y700_touch_irq_stats[1] + 1;
    __atomic_fetch_add(&gY700IrqSeq, 1u, __ATOMIC_RELEASE);
    thread_wakeup((event_t)&gY700IrqSeq);
}
static bool armY700TouchIrq(uintptr_t tlmmIrqVa) {
    gY700TouchPin = reinterpret_cast<volatile uint32_t *>(tlmmIrqVa);
    uint32_t cfg = gY700TouchPin[0x8 / 4];
    cfg &= ~((7u << 5) | (3u << 2) | (1u << 1) | 1u);
    // SM8250 TLMM GPIO 39 (NT36523 INT active-low): APPS target(3), falling edge(2), polarity low(0), raw status(1).
    cfg |= (3u << 5) | (2u << 2) | (1u << 4);
    gY700TouchPin[0x8 / 4] = cfg;
    gY700TouchPin[0xc / 4] = 0;
    __asm__ volatile("dsb sy" ::: "memory");
    if (!armcpu_spi_share && !armcpu_spi_attach) {
        y700_touch_irq_stats[0] = 2; y700_touch_irq_stats[3] = 0xffffu;
        return false;
    }
    const int rc = armcpu_spi_share
        ? armcpu_spi_share(32u + 208u, y700TouchIrq, nullptr)
        : armcpu_spi_attach(32u + 208u, false, y700TouchIrq, nullptr, nullptr, nullptr);
    y700_touch_irq_stats[3] = static_cast<uint32_t>(rc);
    if (rc) { y700_touch_irq_stats[0] = 2; return false; }
    gY700TouchPin[0x8 / 4] = cfg | 1u;
    __asm__ volatile("dsb sy" ::: "memory");
    y700_touch_irq_stats[0] = 1;
    return true;
}
extern "C" void yremote_register(int (*)(int),void (*)(int,const uint16_t *,uint32_t));
extern "C" volatile uint32_t native_hid_input_command;
extern "C" {
extern volatile uint32_t yPower248[4];
volatile uint32_t yPanel251[6];
volatile uint32_t ySwitch256=2,yPulse258=0;
void y700_panel251(bool);
bool y700_os_blank();
void y700_standby254(bool);
extern volatile uint32_t yBoot253[6];
extern volatile uint32_t native_legacy_swapstat[16],native_legacy_pm_callbacks,native_legacy_pm_ordinal;

extern volatile int32_t native_backlight_request[6];
struct sleep_read248 {uint32_t phase,entries,spurious,id,reason,fail;uint64_t ticks;uint32_t masked,pings,unarmed;};
extern volatile struct sleep_read248 armcpu_sleep_stats;
}
static uint32_t yPending,yDone,yFailed;
static uint16_t yArgs[5];
extern "C" int yremote_ready(int home){
    // DPU direct scanout can leave GOP copy count at one indefinitely.
    const bool directReady = &native_legacy_direct && native_legacy_direct[0]>=32 &&
        native_legacy_swap_accepted_count>=32 && native_legacy_pm_ordinal==1;
    if(native_hid_input_results[3]<=0 || (native_legacy_transfer_calls<2 && !directReady))return 0;
    if(home==2)return !native_touch_count && !native_hid_input_command && !yPower248[1] && !yPower248[0];
    if(__atomic_load_n(&yPanel251[0],__ATOMIC_ACQUIRE))return 0;
    if(home==3)return !y700_os_blank() && !native_touch_count && !native_hid_input_command && !__atomic_load_n(&yPulse258,__ATOMIC_ACQUIRE);
    if(home)return !native_hid_input_command;
    return !__atomic_load_n(&yPending,__ATOMIC_ACQUIRE) && !native_touch_count && __atomic_load_n(&gTouchSink,__ATOMIC_ACQUIRE);
}
extern "C" void yremote_queue(int home,const uint16_t *args,uint32_t seq){
    if(home==3){__atomic_store_n(&yPulse258,1u,__ATOMIC_RELEASE);return;}
    if(home==2){__atomic_store_n(&yPower248[0],1u,__ATOMIC_RELEASE);return;}
    if(home){__atomic_store_n(&native_hid_input_command,1u,__ATOMIC_RELEASE);return;}
    memcpy(yArgs,args,sizeof(yArgs));
    __atomic_store_n(&yPending,seq,__ATOMIC_RELEASE); thread_wakeup((event_t)&gY700IrqSeq);
}
namespace {
// SM8250 / TB-9707F board constants
constexpr uint64_t kQupWrapperBase = 0x008c0000ULL;
constexpr uint64_t kSeBase         = 0x00880000ULL;
constexpr uint64_t kSeSize         = 0x4000ULL;
constexpr uint32_t kQupSmmuSid     = 0x63u;
constexpr uint64_t kAppsSmmuBase   = 0x15000000ULL;
constexpr uint64_t kAppsSmmuSize   = 0xd0000ULL;

// SM8250 GCC QUPv3 wrapper 2 SE0 (gcc-kona.c)
constexpr uint64_t kGccBase        = 0x00100000ULL;
constexpr uint32_t kGccVoteReg     = 0x52010u;
constexpr uint32_t kGccGpll0Vote   = 0x52018u;
constexpr uint32_t kGccGpll0Mode   = 0x0u;
constexpr uint32_t kVoteCore       = (1u << 0);
constexpr uint32_t kVoteSAhb       = (1u << 1);
constexpr uint32_t kVoteMAhb       = (1u << 2);
constexpr uint32_t kVoteCore2x     = (1u << 3);
constexpr uint32_t kVoteS0         = (1u << 4);
constexpr uint32_t kVoteAll        = kVoteCore | kVoteSAhb | kVoteMAhb | kVoteCore2x | kVoteS0;
constexpr uint32_t kHaltCore       = 0x23270u;
constexpr uint32_t kHaltCore2x     = 0x23278u;
constexpr uint32_t kHaltMAhb       = 0x1e004u;
constexpr uint32_t kHaltSAhb       = 0x1e008u;
constexpr uint32_t kHaltS0         = 0x1e00cu;
constexpr uint32_t kS0Rcg          = 0x1e010u;
constexpr uint32_t kCbcrClkOff     = (1u << 31);

// SM8250 TLMM SOUTH tile (0x0f000000 + 0x00500000)
constexpr uint64_t kTlmmSouthBase  = 0x0f500000ULL;
constexpr uint32_t kGpioStride     = 0x1000u;
constexpr uint32_t kGpioIrq        = 39u;
constexpr uint32_t kGpioSpi0       = 40u; // 40..43 = qup14 (func 1)
constexpr uint32_t kFuncQup14      = 1u;
constexpr uint32_t kDrive6mA       = 2u;  // (6/2)-1

constexpr size_t kDmaBytes = 64 * 1024;
constexpr unsigned kSpiTargetHz = 15000000u;

static const struct nvt_map kNt36523Map = {
    .name            = "NT36523",
    .event_buf       = 0x2FE00u,
    .boot_rdy        = 0x3F10Du,
    .tx_auto_copy_en = 0x3F7E8u,
    .spi_dma_tx_info = 0x3F7F1u,
    .ilm_des         = 0x3F128u,
    .ilm_length      = 0x3F118u,
    .dlm_des         = 0x3F12Cu,
    .dlm_length      = 0x3F130u,
    .g_ilm_checksum  = 0x3F100u,
    .g_dlm_checksum  = 0x3F104u,
    .r_ilm_checksum  = 0x3F120u,
    .r_dlm_checksum  = 0x3F124u,
    .bld_ilm_dlm_crc = 0x3F133u,
    .enb_casc        = { 0, 0 },
};

struct Region {
    OSSharedPtr<IOMemoryMap> keep;
    uintptr_t va = 0;
};

bool mapRegion(uint64_t phys, uint64_t len, Region &r) {
    IODeviceMemory *m = IODeviceMemory::withRange(phys, len);
    if (!m) return false;
    r.keep = OSSharedPtr<IOMemoryMap>(m->map(kIOMapAnywhere | kIOMapInhibitCache), OSNoRetain);
    m->release();
    r.va = r.keep ? static_cast<uintptr_t>(r.keep->getVirtualAddress()) : 0;
    return r.va != 0;
}

inline uint32_t rd32(uintptr_t base, uint32_t off) {
    return *reinterpret_cast<volatile uint32_t *>(base + off);
}
inline void wr32(uintptr_t base, uint32_t off, uint32_t v) {
    *reinterpret_cast<volatile uint32_t *>(base + off) = v;
    __asm__ volatile("dsb sy" ::: "memory");
}

void cacheRange(void *p, size_t len, int op) {
    uint64_t ctr;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
    size_t line = 4u << ((ctr >> 16) & 15);
    uintptr_t a = reinterpret_cast<uintptr_t>(p) & ~(line - 1);
    uintptr_t end = reinterpret_cast<uintptr_t>(p) + len;
    for (; a < end; a += line) {
        if (op == 0)      __asm__ volatile("dc cvac, %0" :: "r"(a) : "memory");
        else if (op == 1) __asm__ volatile("dc civac, %0" :: "r"(a) : "memory");
        else              __asm__ volatile("dc ivac, %0" :: "r"(a) : "memory");
    }
    __asm__ volatile("dsb sy" ::: "memory");
}

void dmaClean(void *, void *p, size_t n)      { cacheRange(p, n, 0); }
void dmaCleanInval(void *, void *p, size_t n) { cacheRange(p, n, 1); }
void dmaInval(void *, void *p, size_t n)      { cacheRange(p, n, 2); }
uint32_t smmuRd(void *c, unsigned o)          { return rd32(reinterpret_cast<uintptr_t>(c), o); }
void smmuWr(void *c, unsigned o, uint32_t v)  { wr32(reinterpret_cast<uintptr_t>(c), o, v); }
uint32_t ioRd(void *c, uint32_t r)            { return rd32(reinterpret_cast<uintptr_t>(c), r); }
void ioWr(void *c, uint32_t r, uint32_t v)    { wr32(reinterpret_cast<uintptr_t>(c), r, v); }
void ioDelayUs(void *, unsigned us)           { IODelay(us); }

uint64_t srcHz(unsigned sel) {
    return sel == 0 ? 19200000ULL : sel == 1 ? 600000000ULL : sel == 6 ? 300000000ULL : 0;
}
uint64_t dfsLevelHz(uint32_t cfg, uint32_t mreg, uint32_t nreg) {
    unsigned src = (cfg >> 8) & 7u, mode = (cfg >> 12) & 3u, hid = cfg & 0x1fu;
    uint64_t prate = srcHz(src);
    if (!prate) return 0;
    if (hid) { prate *= 2; prate /= (hid + 1); }
    uint32_t m = mreg & 0xffffu;
    uint32_t n = ((~nreg) & 0xffffu) + m;
    if (mode && n) { prate *= m; prate /= n; }
    return prate;
}

static uint32_t raw255=2, stable255=2, edges255=0, samples255=0, cfg255=0;
// Read once. Report metadata only, no allocations in SMEM and no remoteproc writes.
static uint32_t motion259[12],db260[7],ldo272,io272; static int on272=-99,off272=-99;
namespace mot262 {
static int loc291;
namespace libSmem {
/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* Qualcomm shared memory (SMEM): the partition table at the end of the region, the private partitions two processors share, and the
 * items in them (uncached ones growing up from the partition header, cached ones down from its end). Every access is an aligned 32-bit
 * one, so the code works on a device mapping. Allocation must run with the hardware mutex held (the caller takes it); nothing here
 * waits. */
#ifndef QCOM_SMEM_H
#define QCOM_SMEM_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define QCOM_SMEM_HOST_APPS 0u
#define QCOM_SMEM_HOST_GLOBAL 0xfffeu

typedef struct {
    volatile uint8_t *base;
    uint32_t size;
} QcomSmem;

typedef struct {
    uint32_t offset, size, cacheline;  /* offset of the partition header from the SMEM base */
    uint16_t host0, host1;
} QcomSmemPartition;

enum {
    QcomSmemOk = 0,
    QcomSmemNoTable = -1,
    QcomSmemNoPartition = -2,
    QcomSmemBadPartition = -3,
    QcomSmemCorrupt = -4,
    QcomSmemExists = -5,
    QcomSmemNoSpace = -6,
    QcomSmemMissing = -7,
};

/* The partition shared by the two hosts (QCOM_SMEM_HOST_GLOBAL twice for the global one). */
int y7_smem_partition(const QcomSmem *smem, uint16_t host, uint16_t remote, QcomSmemPartition *out);
/* Offset of the item's data from the SMEM base and its size; QcomSmemMissing when the item is not there. */
int y7_smem_find(const QcomSmem *smem, const QcomSmemPartition *part, uint16_t item, uint32_t *offset, uint32_t *size);
/* Allocates an uncached item of size bytes (rounded up to 8). QcomSmemExists if it is there already (not an error for callers that
 * only need it to exist). Hardware mutex held by the caller. */
int y7_smem_alloc(const QcomSmem *smem, const QcomSmemPartition *part, uint16_t item, uint32_t size);

uint32_t y7_smem_read32(const QcomSmem *smem, uint32_t offset);
void y7_smem_write32(const QcomSmem *smem, uint32_t offset, uint32_t value);

#ifdef __cplusplus
}
#endif
#endif

/* SPDX-License-Identifier: BSD-2-Clause-Patent */


#define TOC_MAGIC 0x434f5424u   /* "$TOC" */
#define PART_MAGIC 0x54525024u  /* "$PRT" */
#define CANARY 0xa5a5u
#define TOC_HEADER 32u
#define TOC_ENTRY 48u
#define PART_HEADER 32u
#define ENTRY 16u

uint32_t y7_smem_read32(const QcomSmem *smem, uint32_t offset) {return *(volatile uint32_t *)(smem->base + offset);}
void y7_smem_write32(const QcomSmem *smem, uint32_t offset, uint32_t value)
{
    *(volatile uint32_t *)(smem->base + offset) = value;
#if defined(__aarch64__) && defined(KERNEL)
    __asm__ volatile("dmb oshst" ::: "memory");
#endif
}
static uint32_t rd(const QcomSmem *s, uint32_t at) {return y7_smem_read32(s, at);}
static int fits(uint64_t at, uint64_t length, uint64_t size) {return at <= size && length <= size - at;}
static uint32_t align_up(uint32_t value, uint32_t to) {return (value + to - 1) & ~(to - 1);}

int y7_smem_partition(const QcomSmem *smem, uint16_t host, uint16_t remote, QcomSmemPartition *out)
{
    if (!smem || !smem->base || smem->size < 0x2000 || (smem->size & 0xfff)) return QcomSmemNoTable;
    const uint32_t toc = smem->size - 0x1000;
    if (rd(smem, toc) != TOC_MAGIC || rd(smem, toc + 4) != 1) return QcomSmemNoTable;
    const uint32_t count = rd(smem, toc + 8);
    if (count > (0x1000 - TOC_HEADER) / TOC_ENTRY) return QcomSmemNoTable;
    for (uint32_t i = 0; i < count; ++i) {
        const uint32_t e = toc + TOC_HEADER + i * TOC_ENTRY;
        const uint32_t offset = rd(smem, e), size = rd(smem, e + 4), hosts = rd(smem, e + 12), cacheline = rd(smem, e + 16);
        const uint16_t h0 = (uint16_t)hosts, h1 = (uint16_t)(hosts >> 16);
        if (!offset || !size) continue;
        if (!((h0 == host && h1 == remote) || (h0 == remote && h1 == host))) continue;
        if (!fits(offset, size, toc) || size < PART_HEADER + 2 * ENTRY || (offset & 7)) return QcomSmemBadPartition;
        if (cacheline & (cacheline - 1)) return QcomSmemBadPartition;
        if (rd(smem, offset) != PART_MAGIC || rd(smem, offset + 4) != hosts || rd(smem, offset + 8) != size) return QcomSmemBadPartition;
        const uint32_t free_uncached = rd(smem, offset + 12), free_cached = rd(smem, offset + 16);
        if (free_uncached < PART_HEADER || free_uncached > free_cached || free_cached > size) return QcomSmemBadPartition;
        *out = (QcomSmemPartition){offset, size, cacheline ? cacheline : 8u, h0, h1};
        return QcomSmemOk;
    }
    return QcomSmemNoPartition;
}

/* Walks the uncached list; returns the offset (relative to the partition) where it ends, or the item's entry when found. */
static int walk_uncached(const QcomSmem *smem, const QcomSmemPartition *p, uint16_t item, uint32_t *at_out, int *found)
{
    const uint32_t end = rd(smem, p->offset + 12);
    uint32_t at = PART_HEADER;
    *found = 0;
    while (at < end) {
        if (!fits(at, ENTRY, end)) return QcomSmemCorrupt;
        const uint32_t w0 = rd(smem, p->offset + at), size = rd(smem, p->offset + at + 4), pads = rd(smem, p->offset + at + 8);
        if ((w0 & 0xffff) != CANARY) return QcomSmemCorrupt;
        const uint32_t padding_header = pads >> 16;
        if ((uint64_t)at + ENTRY + padding_header + size > end) return QcomSmemCorrupt;
        if ((w0 >> 16) == item) {*found = 1; *at_out = at; return QcomSmemOk;}
        at += ENTRY + padding_header + size;
    }
    if (at != end) return QcomSmemCorrupt;
    *at_out = at;
    return QcomSmemOk;
}

int y7_smem_find(const QcomSmem *smem, const QcomSmemPartition *p, uint16_t item, uint32_t *offset, uint32_t *size)
{
    uint32_t at;
    int found, rc = walk_uncached(smem, p, item, &at, &found);
    if (rc) return rc;
    if (found) {
        const uint32_t bytes = rd(smem, p->offset + at + 4), pads = rd(smem, p->offset + at + 8);
        if ((pads & 0xffff) > bytes) return QcomSmemCorrupt;
        *offset = p->offset + at + ENTRY + (pads >> 16);
        *size = bytes - (pads & 0xffff);
        return QcomSmemOk;
    }
    /* Cached items: each entry sits at the end of its cache line slot, its data right below it. */
    const uint32_t header = align_up(ENTRY, p->cacheline), last = rd(smem, p->offset + 16);
    if (p->size < header) return QcomSmemCorrupt;
    uint32_t e = p->size - header;
    while (e > last) {
        const uint32_t w0 = rd(smem, p->offset + e), bytes = rd(smem, p->offset + e + 4), pads = rd(smem, p->offset + e + 8);
        if ((w0 & 0xffff) != CANARY || bytes > e || (pads & 0xffff) > bytes) return QcomSmemCorrupt;
        if ((w0 >> 16) == item) {*offset = p->offset + e - bytes; *size = bytes - (pads & 0xffff); return QcomSmemOk;}
        if (e < bytes + header) return QcomSmemCorrupt;
        e -= bytes + header;
    }
    return QcomSmemMissing;
}

int y7_smem_alloc(const QcomSmem *smem, const QcomSmemPartition *p, uint16_t item, uint32_t size)
{
    uint32_t at;
    int found, rc = walk_uncached(smem, p, item, &at, &found);
    if (rc) return rc;
    if (found) return QcomSmemExists;
    uint32_t offset, bytes;
    if (y7_smem_find(smem, p, item, &offset, &bytes) == QcomSmemOk) return QcomSmemExists;
    const uint32_t aligned = align_up(size, 8), need = ENTRY + aligned;
    if (!size || aligned < size || (uint64_t)at + need > rd(smem, p->offset + 16)) return QcomSmemNoSpace;
    y7_smem_write32(smem, p->offset + at, CANARY | (uint32_t)item << 16);
    y7_smem_write32(smem, p->offset + at + 4, aligned);
    y7_smem_write32(smem, p->offset + at + 8, aligned - size);  /* padding_data, padding_header 0 */
    y7_smem_write32(smem, p->offset + at + 12, 0);
    for (uint32_t i = 0; i < aligned; i += 4) y7_smem_write32(smem, p->offset + at + ENTRY + i, 0);
    /* The entry is complete before the free mark moves over it. */
    y7_smem_write32(smem, p->offset + 12, at + need);
    return QcomSmemOk;
}

#undef TOC_MAGIC
#undef PART_MAGIC
#undef CANARY
#undef TOC_HEADER
#undef TOC_ENTRY
#undef PART_HEADER
#undef ENTRY
}
using namespace libSmem;
namespace libSmp2p {
/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* Shared memory point-to-point state (SMP2P): each side owns one SMEM item holding named 32-bit entries the other side watches; a change
 * is signalled with a doorbell. This is the item layout and the bookkeeping for both directions: our outbound item (entries we set bits
 * in) and the remote's inbound item (entries whose bit changes become events). Doorbells and SMEM placement belong to the caller. */
#ifndef QCOM_SMP2P_H
#define QCOM_SMP2P_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define QCOM_SMP2P_MAGIC 0x504d5324u  /* "$SMP" */
#define QCOM_SMP2P_VERSION 1u
#define QCOM_SMP2P_FEATURE_SSR_ACK 1u
#define QCOM_SMP2P_FLAG_RESTART_DONE 1u
#define QCOM_SMP2P_FLAG_RESTART_ACK 2u
#define QCOM_SMP2P_MAX_ENTRIES 16u
#define QCOM_SMP2P_ITEM_BYTES (20u + 20u * QCOM_SMP2P_MAX_ENTRIES)

/* The two items' storage: 32-bit aligned, possibly device memory. */
typedef struct {
    volatile uint32_t *out, *in;  /* in may be null until the remote has made it */
    uint16_t local_pid, remote_pid;
    uint8_t negotiated, ssr_ack_enabled, ssr_acked;
    uint32_t last[QCOM_SMP2P_MAX_ENTRIES];  /* inbound values last seen, by inbound entry index */
    uint32_t seen_entries;
} QcomSmp2p;

/* Writes a fresh outbound item (zeroes, header, then the version word last so the remote never sees a half-made item). */
void y7_smp2p_init_out(QcomSmp2p *s, volatile uint32_t *out, uint16_t local_pid, uint16_t remote_pid);
/* Adds a named outbound entry and returns its index, or -1 when full. */
int y7_smp2p_add_entry(QcomSmp2p *s, const char *name);
/* Sets the bits in mask of outbound entry index to value; returns 1 when the value changed (ring the doorbell). */
int y7_smp2p_update(QcomSmp2p *s, int index, uint32_t mask, uint32_t value);
uint32_t y7_smp2p_out_value(const QcomSmp2p *s, int index);

/* Validates an inbound item (magic, version, the pids seen from the other side); 0 when usable. */
int y7_smp2p_check_in(const volatile uint32_t *in, uint16_t local_pid, uint16_t remote_pid);
/* Index of the named inbound entry, -1 when the remote has not added it. */
int y7_smp2p_find_in(const QcomSmp2p *s, const char *name);
uint32_t y7_smp2p_in_value(const QcomSmp2p *s, int index);

/* Called on every doorbell from the remote. Agrees on the features once, answers a restart with the restart ack flag, and reports the
 * bits of the named inbound entry that changed since the last call (changed) and its current value (value). Returns 1 when our item
 * changed so the remote has to be rung. */
int y7_smp2p_service(QcomSmp2p *s, const char *entry, uint32_t *value, uint32_t *changed);

#ifdef __cplusplus
}
#endif
#endif

/* SPDX-License-Identifier: BSD-2-Clause-Patent */


/* Word offsets: 0 magic, 1 version (bits 7:0) and features (31:8), 2 local pid (15:0) and remote pid (31:16), 3 total entries (15:0)
 * and valid entries (31:16), 4 flags, then 5 words per entry: a 16-byte name and the value. */
#define W_VERSION 1
#define W_PIDS 2
#define W_COUNTS 3
#define W_FLAGS 4
#define W_ENTRY(i) (5 + 5 * (i))

static void barrier(void)
{
#if defined(__aarch64__) && defined(KERNEL)
    __asm__ volatile("dmb oshst" ::: "memory");
#endif
}
static int same_name(const volatile uint32_t *entry, const char *name)
{
    for (unsigned i = 0; i < 16; ++i) {
        const char c = (char)(entry[i / 4] >> (8 * (i % 4)));
        if (c != name[i]) return 0;
        if (!c) return 1;
    }
    return name[16] == 0;
}

void y7_smp2p_init_out(QcomSmp2p *s, volatile uint32_t *out, uint16_t local_pid, uint16_t remote_pid)
{
    *s = QcomSmp2p{};
    s->out = out;
    s->local_pid = local_pid;
    s->remote_pid = remote_pid;
    for (unsigned i = 0; i < QCOM_SMP2P_ITEM_BYTES / 4; ++i) out[i] = 0;
    barrier();
    out[0] = QCOM_SMP2P_MAGIC;
    out[W_PIDS] = local_pid | (uint32_t)remote_pid << 16;
    out[W_COUNTS] = QCOM_SMP2P_MAX_ENTRIES;
    barrier();
    out[W_VERSION] = QCOM_SMP2P_VERSION | QCOM_SMP2P_FEATURE_SSR_ACK << 8;
    barrier();
}

int y7_smp2p_add_entry(QcomSmp2p *s, const char *name)
{
    const uint32_t valid = s->out[W_COUNTS] >> 16;
    if (valid >= QCOM_SMP2P_MAX_ENTRIES) return -1;
    uint32_t words[4] = {0};
    for (unsigned i = 0; i < 16 && name[i]; ++i) words[i / 4] |= (uint32_t)(uint8_t)name[i] << (8 * (i % 4));
    for (unsigned i = 0; i < 4; ++i) s->out[W_ENTRY(valid) + i] = words[i];
    s->out[W_ENTRY(valid) + 4] = 0;
    barrier();
    s->out[W_COUNTS] = QCOM_SMP2P_MAX_ENTRIES | (valid + 1) << 16;
    barrier();
    return (int)valid;
}

int y7_smp2p_update(QcomSmp2p *s, int index, uint32_t mask, uint32_t value)
{
    volatile uint32_t *v = &s->out[W_ENTRY(index) + 4];
    const uint32_t old = *v, next = (old & ~mask) | (value & mask);
    if (next == old) return 0;
    *v = next;
    barrier();
    return 1;
}

uint32_t y7_smp2p_out_value(const QcomSmp2p *s, int index) {return s->out[W_ENTRY(index) + 4];}

int y7_smp2p_check_in(const volatile uint32_t *in, uint16_t local_pid, uint16_t remote_pid)
{
    if (!in || in[0] != QCOM_SMP2P_MAGIC) return -1;
    if ((in[W_VERSION] & 0xff) != QCOM_SMP2P_VERSION) return -2;
    /* The remote writes its own pid as local. */
    if (in[W_PIDS] != (remote_pid | (uint32_t)local_pid << 16)) return -3;
    const uint32_t counts = in[W_COUNTS];
    if ((counts & 0xffff) > QCOM_SMP2P_MAX_ENTRIES || (counts >> 16) > (counts & 0xffff)) return -4;
    return 0;
}

int y7_smp2p_find_in(const QcomSmp2p *s, const char *name)
{
    if (!s->in) return -1;
    const uint32_t valid = s->in[W_COUNTS] >> 16;
    for (uint32_t i = 0; i < valid && i < QCOM_SMP2P_MAX_ENTRIES; ++i)
        if (same_name(&s->in[W_ENTRY(i)], name)) return (int)i;
    return -1;
}

uint32_t y7_smp2p_in_value(const QcomSmp2p *s, int index) {return s->in[W_ENTRY(index) + 4];}

int y7_smp2p_service(QcomSmp2p *s, const char *entry, uint32_t *value, uint32_t *changed)
{
    int ring = 0;
    *value = 0;
    *changed = 0;
    if (y7_smp2p_check_in(s->in, s->local_pid, s->remote_pid)) return 0;
    if (!s->negotiated) {
        const uint32_t ours = s->out[W_VERSION], theirs = s->in[W_VERSION];
        if ((ours & 0xff) == (theirs & 0xff)) {
            const uint32_t features = (ours >> 8) & (theirs >> 8);
            if (features != ours >> 8) {s->out[W_VERSION] = (ours & 0xff) | features << 8; barrier(); ring = 1;}
            s->ssr_ack_enabled = (features & QCOM_SMP2P_FEATURE_SSR_ACK) != 0;
            s->negotiated = 1;
        }
    }
    if (s->ssr_ack_enabled) {
        const uint8_t done = (s->in[W_FLAGS] & QCOM_SMP2P_FLAG_RESTART_DONE) != 0;
        if (done != s->ssr_acked) {
            s->ssr_acked = done;
            const uint32_t flags = s->out[W_FLAGS];
            s->out[W_FLAGS] = done ? flags | QCOM_SMP2P_FLAG_RESTART_ACK : flags & ~QCOM_SMP2P_FLAG_RESTART_ACK;
            barrier();
            ring = 1;
        }
    }
    const int index = y7_smp2p_find_in(s, entry);
    if (index >= 0) {
        const uint32_t now = y7_smp2p_in_value(s, index);
        *value = now;
        *changed = now ^ s->last[index];
        s->last[index] = now;
    }
    return ring;
}

#undef W_VERSION
#undef W_PIDS
#undef W_COUNTS
#undef W_FLAGS
#undef W_ENTRY
}
using namespace libSmp2p;
namespace libQmp {
/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* The AOSS QMP mailbox: a message RAM shared with the always-on processor, a link and channel handshake, then one text message at a
 * time ("{class: image, res: load_state, name: adsp, val: on}"). Written as a state machine stepped on each doorbell from the AOP (or a
 * timer): y7_qmp_step never waits, it returns what it is waiting for and the owner calls it again when the AOP rings or the deadline
 * passes. Ringing the AOP is the owner's kick callback. */
#ifndef QCOM_QMP_H
#define QCOM_QMP_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define QCOM_QMP_MESSAGE 0x64u  /* message length the AOP takes (padded with zeroes) */

enum {
    QcomQmpIdle = 0,         /* closed, nothing started */
    QcomQmpLinkWait = 1,     /* our link is up, waiting for the AOP's ack */
    QcomQmpChannelWait = 2,  /* our channel is up, waiting for the AOP's channel */
    QcomQmpAckWait = 3,      /* the AOP's channel acked, waiting for its ack of ours */
    QcomQmpOpen = 4,
    QcomQmpSending = 5,      /* a message is in the mailbox, waiting for the AOP to take it */
    QcomQmpBadDescriptor = -1,
    QcomQmpBusy = -2,
    QcomQmpTooLong = -3,
};

typedef struct {
    volatile uint32_t *ram;  /* the message RAM (0x400 bytes on SM8550) */
    uint32_t ram_bytes;
    uint32_t box, box_size;  /* our mailbox inside it */
    int state;
    void (*kick)(void *context);
    void *context;
} QcomQmp;

void y7_qmp_init(QcomQmp *q, volatile uint32_t *ram, uint32_t ram_bytes, void (*kick)(void *), void *context);
/* Advances the handshake or the pending send; returns the state reached. */
int y7_qmp_step(QcomQmp *q);
/* Puts a message in the mailbox once the channel is open (QcomQmpSending), QcomQmpBusy otherwise. */
int y7_qmp_send(QcomQmp *q, const char *text);
/* Gives up a send the AOP did not take before the owner's deadline: the mailbox is cleared. */
void y7_qmp_abandon(QcomQmp *q);

#ifdef __cplusplus
}
#endif
#endif

/* SPDX-License-Identifier: BSD-2-Clause-Patent */


/* Descriptor words (byte offset / 4): magic, version, features; the AOP's link state, its ack, channel state, its ack, mailbox size and
 * offset; then the same six for our side. */
#define MAGIC 0x4d41494cu
#define D_MAGIC 0
#define D_VERSION 1
#define D_UCORE_LINK 3
#define D_UCORE_LINK_ACK 4
#define D_UCORE_CH 5
#define D_UCORE_CH_ACK 6
#define D_MCORE_LINK 9
#define D_MCORE_LINK_ACK 10
#define D_MCORE_CH 11
#define D_MCORE_CH_ACK 12
#define D_MCORE_SIZE 13
#define D_MCORE_OFFSET 14
#define UP 0x0000ffffu

static void barrier(void)
{
#if defined(__aarch64__) && defined(KERNEL)
    __asm__ volatile("dsb sy" ::: "memory");
#endif
}
static void kick(QcomQmp *q) {barrier(); if (q->kick) q->kick(q->context);}

void y7_qmp_init(QcomQmp *q, volatile uint32_t *ram, uint32_t ram_bytes, void (*k)(void *), void *context)
{
    *q = (QcomQmp){ram, ram_bytes, 0, 0, QcomQmpIdle, k, context};
}

int y7_qmp_step(QcomQmp *q)
{
    volatile uint32_t *r = q->ram;
    switch (q->state) {
    case QcomQmpIdle: {
        if (r[D_MAGIC] != MAGIC || r[D_VERSION] != 1) return q->state = QcomQmpBadDescriptor;
        const uint32_t box = r[D_MCORE_OFFSET], size = r[D_MCORE_SIZE];
        if ((box & 3) || size < QCOM_QMP_MESSAGE + 4 || box < 0x3c || box > q->ram_bytes || size > q->ram_bytes - box)
            return q->state = QcomQmpBadDescriptor;
        q->box = box;
        q->box_size = size;
        /* A channel a boot stage left open is used as it is. */
        if (r[D_MCORE_LINK] == UP && r[D_MCORE_LINK_ACK] == UP && r[D_MCORE_CH] == UP && r[D_UCORE_CH] == UP && r[D_MCORE_CH_ACK] == UP)
            return q->state = QcomQmpOpen;
        r[D_UCORE_LINK_ACK] = r[D_UCORE_LINK];
        r[D_MCORE_LINK] = UP;
        kick(q);
        q->state = QcomQmpLinkWait;
    }
        /* fall through: the ack may already be there */
    case QcomQmpLinkWait:
        if (r[D_MCORE_LINK_ACK] != UP) return q->state;
        r[D_MCORE_CH] = UP;
        kick(q);
        q->state = QcomQmpChannelWait;
        /* fall through */
    case QcomQmpChannelWait:
        if (r[D_UCORE_CH] != UP) return q->state;
        r[D_UCORE_CH_ACK] = UP;
        kick(q);
        q->state = QcomQmpAckWait;
        /* fall through */
    case QcomQmpAckWait:
        if (r[D_MCORE_CH_ACK] != UP) return q->state;
        return q->state = QcomQmpOpen;
    case QcomQmpSending:
        if (r[q->box / 4] != 0) return q->state;
        return q->state = QcomQmpOpen;
    default:
        return q->state;
    }
}

int y7_qmp_send(QcomQmp *q, const char *text)
{
    if (q->state != QcomQmpOpen) return QcomQmpBusy;
    uint32_t words[QCOM_QMP_MESSAGE / 4] = {0};
    unsigned n = 0;
    while (text[n]) {
        if (n >= QCOM_QMP_MESSAGE - 1) return QcomQmpTooLong;
        words[n / 4] |= (uint32_t)(uint8_t)text[n] << (8 * (n % 4));
        ++n;
    }
    volatile uint32_t *r = q->ram;
    if (r[q->box / 4] != 0) return QcomQmpBusy;
    for (unsigned i = 0; i < QCOM_QMP_MESSAGE / 4; ++i) r[q->box / 4 + 1 + i] = words[i];
    barrier();
    r[q->box / 4] = QCOM_QMP_MESSAGE;
    kick(q);
    return q->state = QcomQmpSending;
}

void y7_qmp_abandon(QcomQmp *q)
{
    if (q->state != QcomQmpSending) return;
    q->ram[q->box / 4] = 0;
    barrier();
    q->state = QcomQmpOpen;
}

#undef MAGIC
#undef D_MAGIC
#undef D_VERSION
#undef D_UCORE_LINK
#undef D_UCORE_LINK_ACK
#undef D_UCORE_CH
#undef D_UCORE_CH_ACK
#undef D_MCORE_LINK
#undef D_MCORE_LINK_ACK
#undef D_MCORE_CH
#undef D_MCORE_CH_ACK
#undef D_MCORE_SIZE
#undef D_MCORE_OFFSET
#undef UP
}
using namespace libQmp;
static int result262;
static uint32_t box262,size262,free262,at262;
static void kick262(void *p){
    wr32((uintptr_t)p,0x0c,0);
}
static int vote263(uintptr_t va,bool enable){
    // DRV2 active TCS 1. GPU and PCIe use the first idle TCS at boot.
    const uint32_t cfg=rd32(va,12);
    const unsigned t=0xd00+672;
    if(((cfg>>12)&63)<2||((cfg>>27)&31)<2||cfg==0xffffffffu)return -1;
    if(!rd32(va,t+24)||rd32(va,t+28)||(rd32(va,t+20)&0x1000000))return -2;
    const uint32_t irq=rd32(va,0xd00);
    if((irq|rd32(va,0xd04))&2)return -3;
    wr32(va,0xd00,irq|2);
    for(unsigned i=0;i<2;i++){
        const unsigned cmd=t+0x30+i*20;
        wr32(va,cmd,0x10108);
        wr32(va,cmd+4,i?0x30040:0x30030);
        wr32(va,cmd+8,enable?(i?4:6):0);
    }
    wr32(va,t+16,3);
    wr32(va,t+28,3);
    wr32(va,t+20,0);
    wr32(va,t+20,1u<<16);
    wr32(va,t+20,0x1010000);
    for(unsigned i=0;i<100 && !(rd32(va,0xd04)&2);i++)IOSleep(1);
    const uint32_t status=rd32(va,t+0x3c)&rd32(va,t+0x50);
    const bool done=(rd32(va,0xd04)&2)!=0;
    if(!done&&!rd32(va,t+24))return -4;
    wr32(va,t+20,0);
    wr32(va,t+28,0);
    wr32(va,t+16,0);
    wr32(va,0xd08,2);
    wr32(va,0xd00,rd32(va,0xd00)&~2u);
    return done && status!=0xffffffffu && (status&0x10100)==0x10100?0:-5;
}
static int sensorVote272(uintptr_t va,bool enable){
    // DRV2 active TCS 1. GPU and PCIe use the first idle TCS at boot.
    const uint32_t cfg=rd32(va,12);
    const unsigned t=0xd00+672;
    if(((cfg>>12)&63)<2||((cfg>>27)&31)<5||cfg==0xffffffffu)return -1;
    if(!rd32(va,t+24)||rd32(va,t+28)||(rd32(va,t+20)&0x1000000))return -2;
    const uint32_t irq=rd32(va,0xd00);
    if((irq|rd32(va,0xd04))&2)return -3;
    wr32(va,0xd00,irq|2);
    for(unsigned i=0;i<5;i++){
        const unsigned cmd=t+0x30+i*20;
        wr32(va,cmd,0x10108);
        wr32(va,cmd+4,i<3?ldo272+(i==0?0:i==1?8:4):io272+(i==3?0:4));
        wr32(va,cmd+8,enable?(i==0?3008u:i==1?7u:i==3?1800u:1u):0);
    }
    wr32(va,t+16,31);
    wr32(va,t+28,31);
    wr32(va,t+20,0);
    wr32(va,t+20,1u<<16);
    wr32(va,t+20,0x1010000);
    for(unsigned i=0;i<100 && !(rd32(va,0xd04)&2);i++)IOSleep(1);
    const uint32_t status=rd32(va,t+0x3c)&rd32(va,t+0x50)&rd32(va,t+0x64)&rd32(va,t+0x78)&rd32(va,t+0x8c);
    const bool done=(rd32(va,0xd04)&2)!=0;
    if(!done&&!rd32(va,t+24))return -4;
    wr32(va,t+20,0);
    wr32(va,t+28,0);
    wr32(va,t+16,0);
    wr32(va,0xd08,2);
    wr32(va,0xd00,rd32(va,0xd00)&~2u);
    return done && status!=0xffffffffu && (status&0x10100)==0x10100?0:-5;
}

static int voteOn263=-99,voteOff263=-99,aopOn263=-99,aopOff263=-99;
static int msg263(QcomQmp &q,bool on){
    int rc=y7_qmp_send(&q,on?"{class: image, res: load_state, name: slpi, val: on}":"{class: image, res: load_state, name: slpi, val: off}");
    if(rc!=QcomQmpSending)return -1;
    for(unsigned t=0;t<500;t++){
        if(y7_qmp_step(&q)==QcomQmpOpen)return 0;
        IOSleep(2);
    }
    return -2;
}
struct ScmRes {int64_t a0; uint64_t a1;};
uint32_t gScmResumes;
ScmRes scmCall(uint64_t fn, uint64_t arginfo, uint64_t p0, uint64_t p1, uint64_t p2) {
    const boolean_t was = ml_set_interrupts_enabled(FALSE);
    ScmRes out{-1000, 0};
    uint64_t first = fn, a6 = 0;
    gScmResumes = 0;
    for (unsigned resume = 0, busy = 0; resume < 1000; gScmResumes = resume) {
        register uint64_t x0 asm("x0") = first, x1 asm("x1") = arginfo, x2 asm("x2") = p0, x3 asm("x3") = p1;
        register uint64_t x4 asm("x4") = p2, x5 asm("x5") = 0, x6 asm("x6") = a6, x7 asm("x7") = 0;
        asm volatile("smc #0" : "+r"(x0), "+r"(x1), "+r"(x2), "+r"(x3), "+r"(x4), "+r"(x5), "+r"(x6), "+r"(x7)
                     :: "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15", "x16", "x17", "memory");
        if (x0 == 1) {first = 1; a6 = x6; ++resume; continue;}
        if (int64_t(x0) == -12 && busy++ < 20) {first = fn; a6 = 0; IODelay(100); continue;}
        out = ScmRes{int64_t(x0), x1};
        break;
    }
    ml_set_interrupts_enabled(was);
    return out;
}
// ARM_SMCCC_CALL_VAL(STD, SMC_64, OWNER_SIP, svc << 8 | cmd): PIL is service 2 (qcom_scm.h).
constexpr uint64_t kScmPil(uint32_t cmd) {return 0x42000000u | (0x02u << 8) | cmd;}
static uint32_t bytes265,counts265,valid265;
static void dump265(uintptr_t base,uint32_t end){
    if(end>0x30000)return;
    for(unsigned at=32,i=0;i<20 && at+16<=end;i++){
        const uint32_t tag=rd32(base,at),len=rd32(base,at+4),pad=rd32(base,at+8);
        const uint32_t data=at+16+(pad>>16);
        if((tag&65535)!=0xa5a5 || data>end || (data&3)||len>end-data||(len&3))break;
        char line[128];
        int n=snprintf(line,sizeof line,"ITEM265 id=%u len=%u pad=%x start=%x first=%x/%x/%x/%x\n",tag>>16,len,pad,data,
            len>=4?rd32(base,data):0,len>=8?rd32(base,data+4):0,len>=12?rd32(base,data+8):0,len>=16?rd32(base,data+12):0);
        if(n>0 && (size_t)n<sizeof line && &qcom_usb_debug_write)(void)qcom_usb_debug_write(line,(size_t)n);
        at=data+len;
    }
}
static int boot264=-99,shutdown264=-99;
static uint32_t slave264,items264;
static void note264(const char*msg){
    if(&qcom_usb_debug_write)(void)qcom_usb_debug_write(msg,strlen(msg));
}
namespace libGlink {
/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* GLINK over shared memory: the native GLINK protocol (version handshake, channel open/close, receive intents, data, done) on a pair of
 * SMEM FIFOs. Event driven and allocation free: the owner calls y7_glink_poll whenever the remote rings the GLINK doorbell (and after
 * sending), every call does a bounded amount of work, and nothing here waits. A send that cannot go out yet (no remote intent, no FIFO
 * room) returns QcomGlinkAgain and the owner tries again on the next event; an intent is asked for once per pending send. */
#ifndef QCOM_GLINK_H
#define QCOM_GLINK_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define QCOM_GLINK_MAX_CHANNELS 6u
#define QCOM_GLINK_MAX_REMOTE_INTENTS 48u   /* the audio DSP offers 24 small intents on adsp_apps before granting a larger one */
#define QCOM_GLINK_MAX_LOCAL_INTENTS 24u
#define QCOM_GLINK_NAME 32u
#define QCOM_GLINK_FEATURE_INTENT_REUSE 1u

enum {
    QCOM_GLINK_VERSION = 0, QCOM_GLINK_VERSION_ACK = 1, QCOM_GLINK_OPEN = 2, QCOM_GLINK_CLOSE = 3, QCOM_GLINK_OPEN_ACK = 4,
    QCOM_GLINK_INTENT = 5, QCOM_GLINK_RX_DONE = 6, QCOM_GLINK_RX_INTENT_REQ = 7, QCOM_GLINK_RX_INTENT_REQ_ACK = 8,
    QCOM_GLINK_TX_DATA = 9, QCOM_GLINK_CLOSE_ACK = 11, QCOM_GLINK_TX_DATA_CONT = 12, QCOM_GLINK_READ_NOTIF = 13,
    QCOM_GLINK_RX_DONE_W_REUSE = 14, QCOM_GLINK_SIGNALS = 15,
};

enum {
    QcomGlinkOk = 0,
    QcomGlinkAgain = -1,    /* not now: no intent or no FIFO room yet */
    QcomGlinkNotOpen = -2,
    QcomGlinkTooBig = -3,
    QcomGlinkFull = -4,     /* no channel slot */
    QcomGlinkCorrupt = -5,  /* the receive FIFO holds something that cannot be a message: the link is stopped */
    QcomGlinkArgument = -6,
};

/* One direction's FIFO in SMEM: indices are byte offsets into data. */
typedef struct {
    volatile uint32_t *head, *tail;
    volatile uint8_t *data;
    uint32_t length;
} QcomGlinkFifo;

typedef struct QcomGlinkChannel QcomGlinkChannel;
typedef struct {
    void (*state)(void *context, QcomGlinkChannel *channel, int up);
    /* A complete message; data stays valid for the duration of the call only. */
    void (*receive)(void *context, QcomGlinkChannel *channel, const uint8_t *data, uint32_t length);
} QcomGlinkClient;

struct QcomGlinkChannel {
    char name[QCOM_GLINK_NAME];
    uint16_t lcid, rcid;
    uint8_t used, initiator, open_sent, open_acked, remote_open, up, intent_asked;
    QcomGlinkClient client;
    void *context;
    /* Our receive intents: count buffers of size bytes in storage (count * size). */
    uint8_t *storage;
    uint32_t intent_size, intent_count;
    struct {uint32_t fill; uint8_t advertised, busy;} local[QCOM_GLINK_MAX_LOCAL_INTENTS];
    /* The remote's intents we may send into. */
    struct {uint32_t id, size; uint8_t valid, busy;} remote[QCOM_GLINK_MAX_REMOTE_INTENTS];
};

typedef struct {
    QcomGlinkFifo tx, rx;
    void (*kick)(void *context);
    void *kick_context;
    uint32_t features;
    uint8_t version_sent, version_agreed, broken, kick_pending, notify_sent;
    uint16_t next_lcid;
    QcomGlinkChannel channel[QCOM_GLINK_MAX_CHANNELS];
    /* Counters for the log. */
    uint32_t rx_messages, tx_messages, rx_data, unknown_opens, dropped;
    char last_unknown[QCOM_GLINK_NAME];
    char unknown_names[96];  /* the distinct names of those opens, space separated, as many as fit */
} QcomGlink;

/* Sets up the link on its FIFOs (rx may have no data yet: the remote makes its FIFO later) and resets the indices we own. */
void y7_glink_init(QcomGlink *g, QcomGlinkFifo tx, QcomGlinkFifo rx, void (*kick)(void *), void *kick_context);
/* The remote's FIFO once it exists. */
void y7_glink_set_rx(QcomGlink *g, volatile uint8_t *data, uint32_t length);
/* Registers a channel by name with intent_count receive buffers of intent_size bytes in storage. open_now: we send OPEN ourselves;
 * otherwise we answer when the remote opens it. */
QcomGlinkChannel *y7_glink_channel(QcomGlink *g, const char *name, uint32_t intent_size, uint32_t intent_count, uint8_t *storage,
                                     const QcomGlinkClient *client, void *context, int open_now);
/* Sends VERSION (once) and any channel OPEN that is due, then handles every complete message in the receive FIFO. Returns the number of
 * messages handled or QcomGlinkCorrupt. Rings the remote when anything was written. */
int y7_glink_poll(QcomGlink *g);
/* Queues one message on an open channel (single chunk, up to the remote intent size). */
int y7_glink_send(QcomGlink *g, QcomGlinkChannel *channel, const void *data, uint32_t length);

/* FIFO primitives, exposed for the tests. */
uint32_t y7_glink_rx_avail(const QcomGlinkFifo *f);
uint32_t y7_glink_tx_avail(const QcomGlinkFifo *f);

#ifdef __cplusplus
}
#endif
#endif

/* SPDX-License-Identifier: BSD-2-Clause-Patent */


/* The sender keeps 8 bytes so a full FIFO never looks empty, and 16 more for a READ_NOTIF when it runs out of room. */
#define FULL_RESERVE 8u
#define BLOCKED_RESERVE 16u
#define GLINK_VERSION_1 1u

static void barrier(void)
{
#if defined(__aarch64__) && defined(KERNEL)
    __asm__ volatile("dmb osh" ::: "memory");
#endif
}
static uint32_t align8(uint32_t v) {return (v + 7u) & ~7u;}
static uint32_t le32(const uint8_t *p) {return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;}
static void put32(uint8_t *p, uint32_t v) {p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24);}
static size_t name_length(const char *s) {size_t n = 0; while (n < QCOM_GLINK_NAME - 1 && s[n]) ++n; return n;}

uint32_t y7_glink_rx_avail(const QcomGlinkFifo *f)
{
    if (!f->data || !f->length) return 0;
    const uint32_t head = *f->head, tail = *f->tail;
    if (head >= f->length || tail >= f->length) return 0;
    return head >= tail ? head - tail : f->length - tail + head;
}

uint32_t y7_glink_tx_avail(const QcomGlinkFifo *f)
{
    const uint32_t head = *f->head, tail = *f->tail;
    if (head >= f->length || tail >= f->length) return 0;
    const uint32_t avail = tail <= head ? f->length - head + tail : tail - head;
    return avail < FULL_RESERVE + BLOCKED_RESERVE ? 0 : avail - FULL_RESERVE - BLOCKED_RESERVE;
}

static void rx_peek(const QcomGlinkFifo *f, uint32_t offset, uint8_t *to, uint32_t count)
{
    uint32_t at = *f->tail + offset;
    if (at >= f->length) at -= f->length;
    for (uint32_t i = 0; i < count; ++i) {
        to[i] = f->data[at];
        if (++at == f->length) at = 0;
    }
}

static void rx_advance(QcomGlinkFifo *f, uint32_t count)
{
    uint32_t tail = *f->tail + count;
    if (tail >= f->length) tail -= f->length;
    barrier();
    *f->tail = tail;
}

/* Writes header and payload as one message (padded to 8 bytes); the caller checked the room. */
static void tx_write(QcomGlink *g, const uint8_t *header, uint32_t header_length, const uint8_t *data, uint32_t data_length)
{
    QcomGlinkFifo *f = &g->tx;
    uint32_t head = *f->head;
    for (uint32_t i = 0; i < header_length; ++i) {f->data[head] = header[i]; if (++head == f->length) head = 0;}
    for (uint32_t i = 0; i < data_length; ++i) {f->data[head] = data[i]; if (++head == f->length) head = 0;}
    head = align8(head);
    if (head >= f->length) head -= f->length;
    barrier();
    *f->head = head;
    g->tx_messages++;
    g->kick_pending = 1;
}

static int tx(QcomGlink *g, const uint8_t *header, uint32_t header_length, const uint8_t *data, uint32_t data_length)
{
    if (align8(header_length + data_length) > y7_glink_tx_avail(&g->tx)) return QcomGlinkAgain;
    tx_write(g, header, header_length, data, data_length);
    return QcomGlinkOk;
}

static int command(QcomGlink *g, uint16_t cmd, uint16_t param1, uint32_t param2)
{
    uint8_t m[8];
    m[0] = (uint8_t)cmd; m[1] = (uint8_t)(cmd >> 8); m[2] = (uint8_t)param1; m[3] = (uint8_t)(param1 >> 8);
    put32(m + 4, param2);
    return tx(g, m, 8, 0, 0);
}

void y7_glink_init(QcomGlink *g, QcomGlinkFifo txf, QcomGlinkFifo rxf, void (*kick)(void *), void *kick_context)
{
    for (size_t i = 0; i < sizeof *g; ++i) ((uint8_t *)g)[i] = 0;
    g->tx = txf;
    g->rx = rxf;
    g->kick = kick;
    g->kick_context = kick_context;
    g->features = QCOM_GLINK_FEATURE_INTENT_REUSE;
    g->next_lcid = 1;
    *g->tx.head = 0;
    *g->rx.tail = 0;
    barrier();
}

void y7_glink_set_rx(QcomGlink *g, volatile uint8_t *data, uint32_t length)
{
    g->rx.data = data;
    g->rx.length = length;
}

QcomGlinkChannel *y7_glink_channel(QcomGlink *g, const char *name, uint32_t intent_size, uint32_t intent_count, uint8_t *storage,
                                     const QcomGlinkClient *client, void *context, int open_now)
{
    if (!name || !client || intent_count > QCOM_GLINK_MAX_LOCAL_INTENTS || (intent_count && (!storage || !intent_size))) return 0;
    for (unsigned i = 0; i < QCOM_GLINK_MAX_CHANNELS; ++i) {
        QcomGlinkChannel *c = &g->channel[i];
        if (c->used) continue;
        for (size_t b = 0; b < sizeof *c; ++b) ((uint8_t *)c)[b] = 0;
        const size_t n = name_length(name);
        for (size_t b = 0; b < n; ++b) c->name[b] = name[b];
        c->used = 1;
        c->lcid = g->next_lcid++;
        c->client = *client;
        c->context = context;
        c->storage = storage;
        c->intent_size = intent_size;
        c->intent_count = intent_count;
        c->initiator = open_now != 0;
        c->open_sent = open_now ? 0 : 2;  /* 2: wait for the remote's OPEN before sending ours */
        return c;
    }
    return 0;
}

static QcomGlinkChannel *by_lcid(QcomGlink *g, uint32_t lcid)
{
    for (unsigned i = 0; i < QCOM_GLINK_MAX_CHANNELS; ++i)
        if (g->channel[i].used && g->channel[i].lcid == lcid) return &g->channel[i];
    return 0;
}
static QcomGlinkChannel *by_rcid(QcomGlink *g, uint32_t rcid)
{
    for (unsigned i = 0; i < QCOM_GLINK_MAX_CHANNELS; ++i)
        if (g->channel[i].used && g->channel[i].remote_open && g->channel[i].rcid == rcid) return &g->channel[i];
    return 0;
}

static int send_open(QcomGlink *g, QcomGlinkChannel *c)
{
    uint8_t m[8];
    const uint32_t n = (uint32_t)name_length(c->name) + 1;
    m[0] = QCOM_GLINK_OPEN; m[1] = 0; m[2] = (uint8_t)c->lcid; m[3] = (uint8_t)(c->lcid >> 8);
    put32(m + 4, n);
    if (align8(8 + n) > y7_glink_tx_avail(&g->tx)) return QcomGlinkAgain;
    tx_write(g, m, 8, (const uint8_t *)c->name, n);
    c->open_sent = 1;
    return QcomGlinkOk;
}

static int advertise(QcomGlink *g, QcomGlinkChannel *c, unsigned index)
{
    uint8_t m[16];
    m[0] = QCOM_GLINK_INTENT; m[1] = 0; m[2] = (uint8_t)c->lcid; m[3] = (uint8_t)(c->lcid >> 8);
    put32(m + 4, 1);
    put32(m + 8, c->intent_size);
    put32(m + 12, index + 1);
    const int rc = tx(g, m, 16, 0, 0);
    if (!rc) {c->local[index].advertised = 1; c->local[index].fill = 0;}
    return rc;
}

static void reset_channel(QcomGlinkChannel *c)
{
    c->open_acked = c->remote_open = c->up = c->intent_asked = 0;
    c->open_sent = c->initiator ? 0 : 2;
    for (unsigned i = 0; i < QCOM_GLINK_MAX_LOCAL_INTENTS; ++i) c->local[i].advertised = c->local[i].busy = 0, c->local[i].fill = 0;
    for (unsigned i = 0; i < QCOM_GLINK_MAX_REMOTE_INTENTS; ++i) c->remote[i].valid = 0;
}

/* Channel bring-up and our intents: whatever is due and fits in the FIFO now. */
static void progress(QcomGlink *g)
{
    if (!g->version_sent) {
        if (command(g, QCOM_GLINK_VERSION, GLINK_VERSION_1, g->features)) return;
        g->version_sent = 1;
    }
    if (!g->version_agreed) return;
    for (unsigned i = 0; i < QCOM_GLINK_MAX_CHANNELS; ++i) {
        QcomGlinkChannel *c = &g->channel[i];
        if (!c->used) continue;
        if (c->open_sent == 0 || (c->open_sent == 2 && c->remote_open)) {
            if (send_open(g, c)) return;
        }
        if (c->open_sent == 1 && c->open_acked && c->remote_open && !c->up) {
            for (unsigned k = 0; k < c->intent_count; ++k)
                if (!c->local[k].advertised && advertise(g, c, k)) return;
            c->up = 1;
            if (c->client.state) c->client.state(c->context, c, 1);
        }
        if (c->up)
            for (unsigned k = 0; k < c->intent_count; ++k)
                if (!c->local[k].advertised && !c->local[k].busy && advertise(g, c, k)) return;
    }
}

static int handle_data(QcomGlink *g, uint16_t cmd, uint32_t rcid, uint32_t liid, uint32_t avail)
{
    uint8_t h[16];
    if (avail < 16) return 0;
    rx_peek(&g->rx, 0, h, 16);
    const uint32_t chunk = le32(h + 8), left = le32(h + 12);
    if (chunk > g->rx.length || align8(16 + chunk) < chunk) return QcomGlinkCorrupt;
    if (avail < 16 + chunk) return 0;  /* not all there yet */
    QcomGlinkChannel *c = by_rcid(g, rcid);
    const unsigned index = liid - 1;
    if (!c || !liid || index >= c->intent_count || !c->local[index].advertised) {
        g->dropped++;
    } else {
        uint32_t fill = cmd == QCOM_GLINK_TX_DATA ? 0 : c->local[index].fill;
        if ((uint64_t)fill + chunk + left > c->intent_size) {
            g->dropped++;
            fill = 0;
        } else {
            rx_peek(&g->rx, 16, c->storage + (size_t)index * c->intent_size + fill, chunk);
            fill += chunk;
            if (!left) {
                c->local[index].busy = 1;
                g->rx_data++;
                if (c->client.receive) c->client.receive(c->context, c, c->storage + (size_t)index * c->intent_size, fill);
                c->local[index].busy = 0;
                fill = 0;
                /* The intent is ours again once the remote knows it is done; with reuse it stays advertised. */
                const int reuse = (g->features & QCOM_GLINK_FEATURE_INTENT_REUSE) != 0;
                if (command(g, reuse ? QCOM_GLINK_RX_DONE_W_REUSE : QCOM_GLINK_RX_DONE, c->lcid, liid) == QcomGlinkOk && !reuse)
                    c->local[index].advertised = 0;
            }
        }
        c->local[index].fill = fill;
    }
    rx_advance(&g->rx, align8(16 + chunk));
    return 1;
}

/* One message at the FIFO tail: 1 handled, 0 incomplete (wait for more), negative on a broken stream. */

/* Adds name to the list of opens nobody serves unless it is there already or does not fit. */
static void note_unknown(QcomGlink *g, const char *name)
{
    char *list = g->unknown_names;
    const unsigned cap = sizeof g->unknown_names;
    unsigned n = 0, used = 0;
    while (n < QCOM_GLINK_NAME && name[n]) ++n;
    while (used < cap && list[used]) ++used;
    for (unsigned at = 0; at < used;) {
        unsigned end = at;
        while (end < used && list[end] != ' ') ++end;
        unsigned same = end - at == n;
        for (unsigned b = 0; same && b < n; ++b) same = list[at + b] == name[b];
        if (same) return;
        at = end + 1;
    }
    if (!n || used + (used ? 1 : 0) + n + 1 > cap) return;
    if (used) list[used++] = ' ';
    for (unsigned b = 0; b < n; ++b) list[used++] = name[b];
    list[used] = 0;
}
static int receive_one(QcomGlink *g)
{
    const uint32_t avail = y7_glink_rx_avail(&g->rx);
    uint8_t m[8];
    if (avail < 8) return 0;
    rx_peek(&g->rx, 0, m, 8);
    const uint16_t cmd = (uint16_t)(m[0] | m[1] << 8), param1 = (uint16_t)(m[2] | m[3] << 8);
    const uint32_t param2 = le32(m + 4);
    QcomGlinkChannel *c;
    switch (cmd) {
    case QCOM_GLINK_VERSION:
        if (param1 == GLINK_VERSION_1) g->features &= param2;
        if (param1 && command(g, QCOM_GLINK_VERSION_ACK, GLINK_VERSION_1, g->features)) return 0;
        g->version_agreed = param1 != 0;
        break;
    case QCOM_GLINK_VERSION_ACK:
        if (param1 == GLINK_VERSION_1 && param2 != g->features) {
            g->features &= param2;
            if (command(g, QCOM_GLINK_VERSION, GLINK_VERSION_1, g->features)) return 0;
        }
        g->version_agreed = param1 != 0;
        break;
    case QCOM_GLINK_OPEN: {
        const uint32_t n = param2 & 0xffff;
        if (n > g->rx.length || n == 0) return QcomGlinkCorrupt;
        if (avail < 8 + n) return 0;
        char name[QCOM_GLINK_NAME] = {0};
        rx_peek(&g->rx, 8, (uint8_t *)name, n < QCOM_GLINK_NAME ? n : QCOM_GLINK_NAME - 1);
        name[QCOM_GLINK_NAME - 1] = 0;
        c = 0;
        for (unsigned i = 0; i < QCOM_GLINK_MAX_CHANNELS && !c; ++i) {
            QcomGlinkChannel *k = &g->channel[i];
            unsigned same = k->used;
            for (unsigned b = 0; same && b < QCOM_GLINK_NAME; ++b) {
                if (k->name[b] != name[b]) same = 0;
                if (!name[b]) break;
            }
            if (same) c = k;
        }
        if (!c) {
            g->unknown_opens++;
            for (unsigned b = 0; b < QCOM_GLINK_NAME; ++b) g->last_unknown[b] = name[b];
            note_unknown(g, name);
        } else {
            if (c->remote_open && c->up && c->client.state) c->client.state(c->context, c, 0);
            if (c->remote_open) reset_channel(c);
            if (command(g, QCOM_GLINK_OPEN_ACK, param1, 0)) return 0;
            c->rcid = param1;
            c->remote_open = 1;
        }
        rx_advance(&g->rx, align8(8 + n));
        g->rx_messages++;
        return 1;
    }
    case QCOM_GLINK_OPEN_ACK:
        if ((c = by_lcid(g, param1)) && c->open_sent == 1) c->open_acked = 1;
        break;
    case QCOM_GLINK_CLOSE:
        if (command(g, QCOM_GLINK_CLOSE_ACK, param1, 0)) return 0;
        if ((c = by_rcid(g, param1))) {
            const int was = c->up;
            if (c->open_sent == 1 && command(g, QCOM_GLINK_CLOSE, c->lcid, 0)) return 0;
            reset_channel(c);
            if (was && c->client.state) c->client.state(c->context, c, 0);
        }
        break;
    case QCOM_GLINK_CLOSE_ACK:
        break;
    case QCOM_GLINK_INTENT: {
        if (param2 > (g->rx.length - 8) / 8) return QcomGlinkCorrupt;
        const uint32_t bytes = 8 + 8 * param2;
        if (avail < bytes) return 0;
        c = by_rcid(g, param1);
        for (uint32_t i = 0; i < param2; ++i) {
            uint8_t pair[8];
            rx_peek(&g->rx, 8 + 8 * i, pair, 8);
            if (!c) continue;
            unsigned slot = QCOM_GLINK_MAX_REMOTE_INTENTS;
            for (unsigned k = 0; k < QCOM_GLINK_MAX_REMOTE_INTENTS; ++k)
                if (!c->remote[k].valid) {slot = k; break;}
            /* Full: a larger intent (the one a send asked for) replaces the smallest idle one, so it is never lost. */
            if (slot == QCOM_GLINK_MAX_REMOTE_INTENTS)
                for (unsigned k = 0; k < QCOM_GLINK_MAX_REMOTE_INTENTS; ++k)
                    if (!c->remote[k].busy && c->remote[k].size < le32(pair) &&
                        (slot == QCOM_GLINK_MAX_REMOTE_INTENTS || c->remote[k].size < c->remote[slot].size)) slot = k;
            if (slot == QCOM_GLINK_MAX_REMOTE_INTENTS) {g->dropped++; continue;}
            c->remote[slot].size = le32(pair);
            c->remote[slot].id = le32(pair + 4);
            c->remote[slot].valid = 1;
            c->remote[slot].busy = 0;
        }
        if (c) c->intent_asked = 0;
        rx_advance(&g->rx, align8(bytes));
        g->rx_messages++;
        return 1;
    }
    case QCOM_GLINK_RX_DONE:
    case QCOM_GLINK_RX_DONE_W_REUSE:
        if ((c = by_rcid(g, param1)))
            for (unsigned k = 0; k < QCOM_GLINK_MAX_REMOTE_INTENTS; ++k)
                if (c->remote[k].valid && c->remote[k].id == param2) {
                    c->remote[k].busy = 0;
                    if (cmd == QCOM_GLINK_RX_DONE) c->remote[k].valid = 0;
                    break;
                }
        break;
    case QCOM_GLINK_RX_INTENT_REQ: {
        /* Grant it if a buffer of ours that is big enough is not advertised (all are, normally: then refuse). */
        int granted = 0;
        if ((c = by_rcid(g, param1)) && c->up && param2 <= c->intent_size)
            for (unsigned k = 0; k < c->intent_count; ++k)
                if (!c->local[k].advertised && !c->local[k].busy) {
                    if (advertise(g, c, k)) return 0;
                    granted = 1;
                    break;
                }
        if (command(g, QCOM_GLINK_RX_INTENT_REQ_ACK, c ? c->lcid : param1, (uint32_t)granted)) return 0;
        break;
    }
    case QCOM_GLINK_RX_INTENT_REQ_ACK:
        if ((c = by_rcid(g, param1)) && !param2) c->intent_asked = 0;
        break;
    case QCOM_GLINK_TX_DATA:
    case QCOM_GLINK_TX_DATA_CONT: {
        const int rc = handle_data(g, cmd, param1, param2, avail);
        if (rc == 1) g->rx_messages++;
        return rc;
    }
    case QCOM_GLINK_READ_NOTIF:
        g->kick_pending = 1;
        break;
    case QCOM_GLINK_SIGNALS:
        break;
    default:
        return QcomGlinkCorrupt;
    }
    rx_advance(&g->rx, 8);
    g->rx_messages++;
    return 1;
}

int y7_glink_poll(QcomGlink *g)
{
    if (g->broken) return QcomGlinkCorrupt;
    int handled = 0;
    g->notify_sent = 0;
    progress(g);
    /* Bounded: at most one FIFO's worth of minimal messages per call. */
    for (uint32_t budget = g->rx.length / 8 + 1; g->rx.data && budget; --budget) {
        const int rc = receive_one(g);
        if (rc < 0) {g->broken = 1; handled = rc; break;}
        if (!rc) break;
        ++handled;
    }
    if (!g->broken) progress(g);
    if (g->kick_pending && g->kick) {g->kick_pending = 0; g->kick(g->kick_context);}
    return handled;
}

int y7_glink_send(QcomGlink *g, QcomGlinkChannel *c, const void *data, uint32_t length)
{
    if (!g || !c || (!data && length)) return QcomGlinkArgument;
    if (g->broken || !c->up) return QcomGlinkNotOpen;
    if (align8(16 + length) > g->tx.length / 2) return QcomGlinkTooBig;
    unsigned best = QCOM_GLINK_MAX_REMOTE_INTENTS;
    for (unsigned k = 0; k < QCOM_GLINK_MAX_REMOTE_INTENTS; ++k)
        if (c->remote[k].valid && !c->remote[k].busy && c->remote[k].size >= length &&
            (best == QCOM_GLINK_MAX_REMOTE_INTENTS || c->remote[k].size < c->remote[best].size))
            best = k;
    if (best == QCOM_GLINK_MAX_REMOTE_INTENTS) {
        if (!c->intent_asked && command(g, QCOM_GLINK_RX_INTENT_REQ, c->lcid, length) == QcomGlinkOk) c->intent_asked = 1;
        if (g->kick_pending && g->kick) {g->kick_pending = 0; g->kick(g->kick_context);}
        return QcomGlinkAgain;
    }
    uint8_t h[16];
    h[0] = QCOM_GLINK_TX_DATA; h[1] = 0; h[2] = (uint8_t)c->lcid; h[3] = (uint8_t)(c->lcid >> 8);
    put32(h + 4, c->remote[best].id);
    put32(h + 8, length);
    put32(h + 12, 0);
    if (tx(g, h, 16, (const uint8_t *)data, length)) {
        /* Ask the remote to ring us once it has read, so the owner retries then. */
        const uint32_t head = *g->tx.head, tail = *g->tx.tail;
        if (!g->notify_sent && head < g->tx.length && tail < g->tx.length) {
            uint8_t m[8] = {QCOM_GLINK_READ_NOTIF, 0, 0, 0, 0, 0, 0, 0};
            const uint32_t raw = tail <= head ? g->tx.length - head + tail : tail - head;
            if (raw >= FULL_RESERVE + 8) {tx_write(g, m, 8, 0, 0); g->notify_sent = 1;}
        }
        if (g->kick_pending && g->kick) {g->kick_pending = 0; g->kick(g->kick_context);}
        return QcomGlinkAgain;
    }
    c->remote[best].busy = 1;
    if (g->kick) {g->kick_pending = 0; g->kick(g->kick_context);}
    return QcomGlinkOk;
}

#undef FULL_RESERVE
#undef BLOCKED_RESERVE
#undef GLINK_VERSION_1
}
using namespace libGlink;
namespace libQrtr {
/* SPDX-License-Identifier: BSD-2-Clause-Patent */
/* The IPC router (QRTR, version 1 headers) on one link to one remote node, with the name service duties of this side: say hello, announce
 * our services to the remote once it has said hello, answer flow control, and keep the list of the services the remote announces. Our
 * services are ports with a receive callback. No allocation and no waiting: the owner feeds every received packet in and gives a send
 * callback that queues one packet (it may refuse; the counters show it). */
#ifndef QCOM_QRTR_H
#define QCOM_QRTR_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define QCOM_QRTR_HEADER 32u
#define QCOM_QRTR_PORT_CTRL 0xfffffffeu
#define QCOM_QRTR_NODE_BROADCAST 0xffffffffu
#define QCOM_QRTR_MAX_LOCAL 4u
#define QCOM_QRTR_MAX_REMOTE 32u

enum {
    QCOM_QRTR_DATA = 1, QCOM_QRTR_HELLO = 2, QCOM_QRTR_BYE = 3, QCOM_QRTR_NEW_SERVER = 4, QCOM_QRTR_DEL_SERVER = 5,
    QCOM_QRTR_DEL_CLIENT = 6, QCOM_QRTR_RESUME_TX = 7, QCOM_QRTR_EXIT = 8, QCOM_QRTR_PING = 9, QCOM_QRTR_NEW_LOOKUP = 10,
    QCOM_QRTR_DEL_LOOKUP = 11,
};

typedef struct QcomQrtr QcomQrtr;
/* One packet of length bytes (header included); returns 0 when queued. */
typedef int (*QcomQrtrSend)(void *context, const uint8_t *packet, uint32_t length);
/* A data packet for one of our ports from node:port. */
typedef void (*QcomQrtrReceive)(void *context, QcomQrtr *q, uint32_t port, uint32_t node, uint32_t from_port, const uint8_t *data,
                                uint32_t length);

struct QcomQrtr {
    uint32_t local_node, remote_node;  /* remote_node: QCOM_QRTR_NODE_BROADCAST until the remote's hello */
    uint8_t hello_sent, hello_received;
    QcomQrtrSend send;
    void *send_context;
    struct {uint32_t service, instance, port; QcomQrtrReceive receive; void *context;} local[QCOM_QRTR_MAX_LOCAL];
    uint32_t local_count;
    struct {uint32_t service, instance, node, port;} remote[QCOM_QRTR_MAX_REMOTE];
    uint32_t remote_count;
    /* counters for the log */
    uint32_t rx_packets, rx_data, rx_bad, rx_unrouted, tx_packets, tx_refused, resumes_sent;
};

void y7_qrtr_init(QcomQrtr *q, uint32_t local_node, QcomQrtrSend send, void *send_context);
/* Adds one of our services (instance as announced: version | instance << 8) on port; announced to the remote after its hello, or at
 * once when that has been. Returns 0, or -1 when full. */
int y7_qrtr_add_service(QcomQrtr *q, uint32_t service, uint32_t instance, uint32_t port, QcomQrtrReceive receive, void *context);
/* The link is up: says hello. */
void y7_qrtr_start(QcomQrtr *q);
/* One received packet. Returns 0, or -1 when it was not a valid packet. */
int y7_qrtr_receive(QcomQrtr *q, const uint8_t *packet, uint32_t length);
/* A data packet from our port to the remote's node:port. capacity bounds the packet built on the stack. Returns 0 when queued. */
int y7_qrtr_send_data(QcomQrtr *q, uint32_t from_port, uint32_t node, uint32_t port, const uint8_t *data, uint32_t length);
/* Index of a remote service in the list, -1 when not announced. */
int y7_qrtr_find_remote(const QcomQrtr *q, uint32_t service);

/* ---- QMI messages carried in data packets: a 7-byte header (type, transaction, message id, length) and TLVs ---- */
#define QCOM_QMI_HEADER 7u
enum {QCOM_QMI_REQUEST = 0, QCOM_QMI_RESPONSE = 2, QCOM_QMI_INDICATION = 4};
typedef struct {uint8_t type; uint16_t transaction, message; const uint8_t *tlvs; uint32_t length;} QcomQmiMessage;
int y7_qmi_parse(const uint8_t *data, uint32_t length, QcomQmiMessage *m);
/* The value of TLV type in m (length in *size), or null. */
const uint8_t *y7_qmi_tlv(const QcomQmiMessage *m, uint8_t type, uint32_t *size);

/* ---- the service locator (service 64): which protection domains provide a service ---- */
#define QCOM_SERVLOC_SERVICE 0x40u
#define QCOM_SERVLOC_INSTANCE 0x101u  /* as announced: version 0x101, instance 0 */
#define QCOM_SERVLOC_GET_DOMAIN_LIST 0x21u
typedef struct {const char *domain; uint32_t instance; const char *const *services;} QcomPdDomain;
/* Answers a locator request (a whole QMI message) into out; returns the answer's length, 0 when the request is not one to answer. Every
 * domain provides "tms/servreg"; services lists the others. */
uint32_t y7_servloc_answer(const QcomPdDomain *domains, unsigned count, const uint8_t *request, uint32_t length, uint8_t *out,
                             uint32_t capacity);

#ifdef __cplusplus
}
#endif
#endif

/* SPDX-License-Identifier: BSD-2-Clause-Patent */


static uint16_t le16(const uint8_t *p) {return (uint16_t)(p[0] | (uint16_t)p[1] << 8);}
static uint32_t le32(const uint8_t *p) {return (uint32_t)le16(p) | (uint32_t)le16(p + 2) << 16;}
static void put16(uint8_t *p, uint32_t v) {p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8);}
static void put32(uint8_t *p, uint32_t v) {put16(p, v); put16(p + 2, v >> 16);}

#define CTRL_BYTES 20u  /* command and four words */
#define MAX_PACKET 512u

void y7_qrtr_init(QcomQrtr *q, uint32_t local_node, QcomQrtrSend send, void *send_context)
{
    *q = QcomQrtr{};
    q->local_node = local_node;
    q->remote_node = QCOM_QRTR_NODE_BROADCAST;
    q->send = send;
    q->send_context = send_context;
}

static int emit(QcomQrtr *q, uint32_t type, uint32_t from_port, uint32_t node, uint32_t port, const uint8_t *data, uint32_t length)
{
    uint8_t packet[MAX_PACKET];
    const uint32_t padded = (length + 3) & ~3u;
    if (QCOM_QRTR_HEADER + padded > sizeof packet) return -1;
    put32(packet, 1);
    put32(packet + 4, type);
    put32(packet + 8, q->local_node);
    put32(packet + 12, from_port);
    put32(packet + 16, 0);  /* confirm_rx: we never ask for flow control acks */
    put32(packet + 20, length);
    put32(packet + 24, node);
    put32(packet + 28, port);
    for (uint32_t i = 0; i < padded; ++i) packet[QCOM_QRTR_HEADER + i] = i < length ? data[i] : 0;
    if (q->send(q->send_context, packet, QCOM_QRTR_HEADER + padded)) {q->tx_refused++; return -1;}
    q->tx_packets++;
    return 0;
}

static int control(QcomQrtr *q, uint32_t command, const uint32_t words[4])
{
    uint8_t pkt[CTRL_BYTES] = {0};
    put32(pkt, command);
    for (unsigned i = 0; words && i < 4; ++i) put32(pkt + 4 + 4 * i, words[i]);
    return emit(q, command, QCOM_QRTR_PORT_CTRL, q->remote_node, QCOM_QRTR_PORT_CTRL, pkt, sizeof pkt);
}

static void announce(QcomQrtr *q, unsigned i)
{
    const uint32_t words[4] = {q->local[i].service, q->local[i].instance, q->local_node, q->local[i].port};
    control(q, QCOM_QRTR_NEW_SERVER, words);
}

int y7_qrtr_add_service(QcomQrtr *q, uint32_t service, uint32_t instance, uint32_t port, QcomQrtrReceive receive, void *context)
{
    if (q->local_count == QCOM_QRTR_MAX_LOCAL || port == QCOM_QRTR_PORT_CTRL) return -1;
    const unsigned i = q->local_count++;
    q->local[i].service = service; q->local[i].instance = instance; q->local[i].port = port;
    q->local[i].receive = receive; q->local[i].context = context;
    if (q->hello_received) announce(q, i);
    return 0;
}

void y7_qrtr_start(QcomQrtr *q)
{
    if (!control(q, QCOM_QRTR_HELLO, 0)) q->hello_sent = 1;
}

int y7_qrtr_find_remote(const QcomQrtr *q, uint32_t service)
{
    for (uint32_t i = 0; i < q->remote_count; ++i) if (q->remote[i].service == service) return (int)i;
    return -1;
}

static void remote_server(QcomQrtr *q, const uint8_t *w, int add)
{
    const uint32_t service = le32(w), instance = le32(w + 4), node = le32(w + 8), port = le32(w + 12);
    if (!service && !instance && !node && !port) return;  /* the end of a listing */
    for (uint32_t i = 0; i < q->remote_count; ++i) {
        if (q->remote[i].node != node || q->remote[i].port != port) continue;
        if (add) {q->remote[i].service = service; q->remote[i].instance = instance; return;}
        q->remote[i] = q->remote[--q->remote_count];
        return;
    }
    if (!add || q->remote_count == QCOM_QRTR_MAX_REMOTE) return;
    q->remote[q->remote_count].service = service; q->remote[q->remote_count].instance = instance;
    q->remote[q->remote_count].node = node; q->remote[q->remote_count].port = port;
    q->remote_count++;
}

int y7_qrtr_receive(QcomQrtr *q, const uint8_t *packet, uint32_t length)
{
    if (length < QCOM_QRTR_HEADER || le32(packet) != 1) {q->rx_bad++; return -1;}
    const uint32_t type = le32(packet + 4), src_node = le32(packet + 8), src_port = le32(packet + 12);
    const uint32_t confirm = le32(packet + 16), size = le32(packet + 20), dst_port = le32(packet + 28);
    if (size > length - QCOM_QRTR_HEADER) {q->rx_bad++; return -1;}
    const uint8_t *data = packet + QCOM_QRTR_HEADER;
    q->rx_packets++;
    if (type == QCOM_QRTR_DATA) {
        q->rx_data++;
        unsigned i = 0;
        while (i < q->local_count && q->local[i].port != dst_port) ++i;
        if (i < q->local_count) q->local[i].receive(q->local[i].context, q, dst_port, src_node, src_port, data, size);
        else q->rx_unrouted++;
        if (confirm) {  /* the sender waits for this before it sends more to the port */
            uint8_t ack[CTRL_BYTES] = {};
            put32(ack, QCOM_QRTR_RESUME_TX);
            put32(ack + 4, le32(packet + 24));
            put32(ack + 8, dst_port);
            if (!emit(q, QCOM_QRTR_RESUME_TX, dst_port, src_node, src_port, ack, sizeof ack)) q->resumes_sent++;
        }
        return 0;
    }
    /* control packets carry their command again in the payload */
    if (size < 4) {q->rx_bad++; return -1;}
    switch (type) {
    case QCOM_QRTR_HELLO:
        q->remote_node = src_node;
        if (!q->hello_sent) y7_qrtr_start(q);
        q->hello_received = 1;
        for (unsigned i = 0; i < q->local_count; ++i) announce(q, i);
        break;
    case QCOM_QRTR_NEW_SERVER:
    case QCOM_QRTR_DEL_SERVER:
        if (size >= CTRL_BYTES) remote_server(q, data + 4, type == QCOM_QRTR_NEW_SERVER);
        break;
    case QCOM_QRTR_BYE:
        q->remote_count = 0;
        q->hello_received = 0;
        break;
    default:  /* DEL_CLIENT, RESUME_TX (we never ask), PING, lookups (the remote keeps its own name service) */
        break;
    }
    return 0;
}

int y7_qrtr_send_data(QcomQrtr *q, uint32_t from_port, uint32_t node, uint32_t port, const uint8_t *data, uint32_t length)
{
    return emit(q, QCOM_QRTR_DATA, from_port, node, port, data, length);
}

/* ---- QMI ---- */
int y7_qmi_parse(const uint8_t *data, uint32_t length, QcomQmiMessage *m)
{
    if (length < QCOM_QMI_HEADER) return -1;
    m->type = data[0];
    m->transaction = le16(data + 1);
    m->message = le16(data + 3);
    m->length = le16(data + 5);
    if (m->length > length - QCOM_QMI_HEADER) return -1;
    m->tlvs = data + QCOM_QMI_HEADER;
    return 0;
}

const uint8_t *y7_qmi_tlv(const QcomQmiMessage *m, uint8_t type, uint32_t *size)
{
    for (uint32_t at = 0; at + 3 <= m->length;) {
        const uint32_t n = le16(m->tlvs + at + 1);
        if (n > m->length - at - 3) return 0;
        if (m->tlvs[at] == type) {*size = n; return m->tlvs + at + 3;}
        at += 3 + n;
    }
    return 0;
}

/* ---- the service locator ---- */
#define NAME_MAX_ 64u
#define LIST_MAX 32u

static int same(const char *a, const uint8_t *b, uint32_t n)
{
    uint32_t i = 0;
    for (; i < n && a[i]; ++i) if ((uint8_t)a[i] != b[i]) return 0;
    return i == n && !a[i];
}

static int provides(const QcomPdDomain *d, const uint8_t *name, uint32_t n)
{
    if (same("tms/servreg", name, n)) return 1;
    for (unsigned i = 0; d->services && d->services[i]; ++i) if (same(d->services[i], name, n)) return 1;
    return 0;
}

uint32_t y7_servloc_answer(const QcomPdDomain *domains, unsigned count, const uint8_t *request, uint32_t length, uint8_t *out,
                             uint32_t capacity)
{
    QcomQmiMessage m;
    uint32_t name_size = 0, offset_size = 0;
    if (y7_qmi_parse(request, length, &m) || m.type != QCOM_QMI_REQUEST || m.message != QCOM_SERVLOC_GET_DOMAIN_LIST) return 0;
    const uint8_t *name = y7_qmi_tlv(&m, 0x01, &name_size);
    const uint8_t *skip = y7_qmi_tlv(&m, 0x10, &offset_size);
    if (!name || name_size > NAME_MAX_ || (skip && offset_size != 4)) return 0;
    while (name_size && !name[name_size - 1]) --name_size;  /* a sender may count the terminating zero */
    const uint32_t first = skip ? le32(skip) : 0;
    if (capacity < QCOM_QMI_HEADER + 7 + 5 + 5 + 4) return 0;
    uint8_t *p = out + QCOM_QMI_HEADER;
    /* result: success, no error */
    p[0] = 0x02; put16(p + 1, 4); put32(p + 3, 0); p += 7;
    uint32_t total = 0, listed = 0;
    uint8_t *list = p + 5 + 5, *entry = list + 4;
    for (unsigned i = 0; i < count; ++i) {
        if (!provides(&domains[i], name, name_size)) continue;
        const uint32_t index = total++;
        if (index < first || listed == LIST_MAX) continue;
        uint32_t n = 0;
        while (domains[i].domain[n] && n < NAME_MAX_) ++n;
        if ((uint32_t)(entry - out) + 1 + n + 9 > capacity) return 0;
        entry[0] = (uint8_t)n;
        for (uint32_t b = 0; b < n; ++b) entry[1 + b] = (uint8_t)domains[i].domain[b];
        entry += 1 + n;
        put32(entry, domains[i].instance);  /* instance, then service data valid (no) and service data */
        entry[4] = 0;
        put32(entry + 5, 0);
        entry += 9;
        listed++;
    }
    /* total domains, the database revision, then the list (a one-byte count before its entries) */
    p[0] = 0x10; put16(p + 1, 2); put16(p + 3, total); p += 5;
    p[0] = 0x11; put16(p + 1, 2); put16(p + 3, 1); p += 5;
    if (listed) {
        p[0] = 0x12; put16(p + 1, (uint32_t)(entry - p - 3)); p[3] = (uint8_t)listed;
        p = entry;
    }
    out[0] = QCOM_QMI_RESPONSE;
    put16(out + 1, m.transaction);
    put16(out + 3, m.message);
    put16(out + 5, (uint32_t)(p - out - QCOM_QMI_HEADER));
    return (uint32_t)(p - out);
}

#undef CTRL_BYTES
#undef MAX_PACKET
#undef NAME_MAX_
#undef LIST_MAX
}
using namespace libQrtr;

struct SscReader {
    const uint8_t *p;
    unsigned left;
    bool var(unsigned &x){
        x=0;
        for(unsigned shift=0;shift<=28&&left;shift+=7){
            unsigned b=*p++;--left;
            if(shift==28 && b>=16)return false;
            x|=(b&127)<<shift;
            if(b<128)return true;
        }
        return false;
    }
    bool next(unsigned &key,SscReader &v){
        unsigned n=0;
        if(!var(key)||key<8)return false;
        switch(key&7){
        case 0:{unsigned x=0;const auto *b=p;if(!var(x))return false;v={b,(unsigned)(p-b)};return true;}
        case 1:n=8;break;
        case 2:if(!var(n))return false;break;
        case 5:n=4;break;
        default:return false;
        }
        if(n>left)return false;
        v={p,n};p+=n;left-=n;return true;
    }
    unsigned u32() const {return left==4?p[0]|(unsigned)p[1]<<8|(unsigned)p[2]<<16|(unsigned)p[3]<<24:0;}
};
struct Y700BusReply {
    unsigned count=0,errors=0,address=0,length=0,operation=0;
    uint8_t bytes[32]={};
    void readVector(SscReader body){
        SscReader v={},vec={},data={};
        unsigned k,n=0,op=2,reg=256,len=33;
        while(body.left){
            if(!body.next(k,v))return;
            if(k==13)n=v.u32();
            if(k==18){if(vec.left)return;vec=v;}
        }
        if(n!=1)return;
        while(vec.left){
            if(!vec.next(k,v))return;
            if(k==8 && v.left==1)op=*v.p;
            if(k==21)reg=v.u32();
            if(k==29)len=v.u32();
            if(k==34)data=v;
        }
        if(op>1||reg>255||len>64||!len||(!op&&(len>sizeof bytes||data.left!=len)))return;
        memset(bytes,0,sizeof bytes);
        if(!op)memcpy(bytes,data.p,len);
        operation=op; address=reg; length=len; ++count;
    }
};

static Y700BusReply bus273;
static const uint8_t cfg275[]={200,46,0,46,128,46,182,176,200,46,0,46,128,46,237,0,128,46,106,1,128,46,173,1,200,46,0,46,128,46,1,176,80,50,33,46,89,245,16,48,33,46,106,245,128,46,233,0,0,0,0,0,13,33,1,0,34,0,127,0,0,12,255,15,188,0,120,175,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,172,162,0,0,0,0,0,0,0,0,0,0,0,0,3,0,50,1,230,120,132,0,156,108,7,0,100,117,170,126,95,5,190,10,95,5,150,232,239,65,1,0,12,0,12,0,74,0,160,0,0,0,12,0,240,60,0,1,0,0,0,0,0,0,0,0,136,0,0,0,0,0,0,0,0,0,1,0,0,2,4,0,0,0,0,0,0,0,0,0,0,0,193,74,0,0,109,87,0,0,119,142,0,0,224,255,255,255,211,255,255,255,229,255,255,255,238,225,255,255,124,19,0,0,70,230,255,255,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,26,36,34,0,128,46,72,2,16,80,247,127,0,46,15,46,105,245,255,191,255,187,192,145,2,47,55,48,47,46,105,245,247,111,240,95,200,46,128,46,0,193,128,46,0,193,193,0,170,170,208,7,192,245,219,0,30,242,105,245,25,244,102,245,0,4,255,0,100,245,197,0,8,2,200,0,162,0,164,0,135,0,217,0,255,63,255,251,0,24,0,16,253,245,225,0,172,0,225,0,228,0,52,67,52,75,255,253,154,241,153,81,154,249,193,245,141,241,128,0,0,64,77,1,235,0,127,255,194,245,104,247,186,0,174,0,180,0,192,0,96,1,97,247,91,247,99,1,120,247,119,247,0,128,255,127,134,0,82,1,101,1,179,241,95,1,108,247,185,241,198,241,0,224,0,255,209,245,103,1,106,1,255,3,0,252,240,63,13,2,16,2,18,2,185,0,45,245,202,245,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,160,80,128,127,145,127,215,127,197,127,179,127,162,127,228,127,246,127,123,127,0,46,13,80,0,46,1,64,159,188,159,184,64,144,2,47,49,48,35,46,105,245,55,128,0,46,0,64,96,127,152,46,220,1,98,111,1,50,145,8,128,178,13,47,0,178,3,47,5,46,24,0,128,144,5,47,23,86,2,48,193,66,194,134,0,46,194,66,35,46,96,245,0,144,0,48,6,47,33,46,129,0,21,80,33,46,90,242,152,46,240,1,246,111,228,111,128,111,145,111,162,111,179,111,197,111,215,111,123,111,96,95,200,46,48,80,229,127,246,127,215,127,0,46,13,90,0,46,70,65,111,191,111,187,128,145,2,47,54,48,45,46,105,245,70,48,15,46,164,241,190,9,119,139,128,179,6,47,13,46,168,0,132,175,2,47,22,48,45,46,132,0,134,48,70,67,0,46,246,111,229,111,215,111,208,95,200,46,3,46,167,0,22,184,2,52,74,12,33,46,45,245,192,46,35,46,167,0,47,82,0,46,96,64,65,64,13,188,152,188,192,46,1,10,15,184,67,134,37,64,4,64,216,190,44,11,34,17,84,66,3,128,75,14,246,47,184,46,16,80,251,127,152,46,86,199,251,111,240,95,128,46,73,195,33,46,89,245,16,48,192,46,33,46,74,241,128,46,0,193,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,2,7,13,33,0,0,136,0,0,0,0,0,0,0,5,224,170,56,5,224,144,48,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,37,80,16,80,49,82,5,46,167,0,251,127,0,46,19,64,147,66,65,14,251,47,152,46,210,1,152,46,135,207,1,46,173,0,0,178,8,47,1,46,105,247,177,63,1,8,1,48,35,46,173,0,33,46,105,247,251,111,240,95,184,46,68,71,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,64,80,152,46,238,181,0,48,240,127,224,127,33,46,105,245,0,46,0,46,208,46,0,46,1,128,8,162,251,47,1,46,196,0,0,178,26,47,5,46,12,2,1,82,152,46,199,193,3,46,24,0,64,178,240,127,16,47,1,46,12,2,6,188,15,184,0,144,10,47,1,80,152,46,77,195,1,80,152,46,90,199,152,46,58,177,16,48,33,46,25,0,1,46,12,2,6,188,15,184,0,178,14,47,224,111,0,144,11,47,7,82,0,46,80,64,65,64,33,46,231,0,35,46,232,0,152,46,145,3,16,48,224,127,152,46,211,177,1,46,168,0,4,174,11,47,1,46,196,0,0,178,7,47,1,82,152,46,165,181,0,178,2,47,16,48,33,46,134,0,1,46,134,0,0,144,54,47,1,46,171,0,0,178,4,47,152,46,242,3,0,48,33,46,132,0,1,46,132,0,0,178,11,47,1,46,168,0,0,144,2,47,152,46,63,181,2,45,152,46,151,180,0,48,33,46,132,0,1,46,133,0,0,178,49,47,1,46,133,0,1,49,1,8,0,178,4,47,152,46,71,203,16,48,33,46,25,0,129,48,1,46,133,0,1,8,0,178,4,47,152,46,79,181,0,48,33,46,168,0,0,48,33,46,133,0,24,45,1,46,168,0,3,170,1,47,152,46,92,181,1,46,168,0,63,128,3,162,1,47,0,46,2,45,152,46,114,181,48,48,152,46,191,3,0,48,33,46,134,0,80,50,152,46,248,1,1,46,25,0,0,178,31,47,152,46,245,203,3,46,169,0,1,10,33,46,219,0,9,82,126,130,11,80,65,64,24,185,17,66,2,130,2,66,209,127,240,49,65,64,242,111,37,189,8,8,2,10,192,127,152,46,168,207,6,188,193,111,210,111,8,10,128,66,152,46,32,2,0,48,3,46,168,0,33,46,25,0,33,46,196,0,68,144,144,46,78,2,3,46,253,245,66,48,138,8,128,178,5,47,5,46,192,245,40,189,47,185,128,144,11,47,34,48,74,8,64,178,144,46,78,2,3,46,194,245,152,188,159,184,64,178,144,46,78,2,3,82,5,84,3,48,35,46,0,176,65,22,193,134,35,46,255,183,90,14,247,47,128,46,78,2,17,48,129,8,1,46,106,247,113,63,35,189,1,8,2,10,192,46,33,46,106,247,128,46,0,193,1,0,0,0,0,0,0,0,0,0,0,0,154,1,52,3,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,47,80,65,48,2,64,81,10,1,66,65,60,1,0,49,48,2,64,81,10,33,66,113,63,51,84,2,66,144,49,5,46,237,244,81,8,35,46,237,244,33,46,192,0,1,48,192,46,35,46,170,0,3,188,33,46,169,0,3,46,169,0,64,178,16,48,33,46,25,0,1,48,5,47,5,46,172,0,128,144,1,47,35,46,111,245,192,46,33,46,173,0,48,37,0,48,33,46,90,245,16,80,33,46,132,0,33,46,133,0,251,127,152,46,67,3,64,48,33,46,168,0,251,111,240,95,3,37,128,46,171,3,1,46,93,247,8,188,128,172,14,187,2,47,0,48,65,4,130,6,192,164,0,48,17,47,64,169,3,47,64,145,13,47,0,167,11,47,128,179,75,88,2,47,144,161,38,19,32,35,128,144,16,48,1,47,204,14,0,47,0,48,184,46,1,46,171,0,3,46,170,0,72,14,1,47,128,46,63,181,184,46,128,46,0,193,128,46,0,193,253,45,0,0,160,80,130,127,144,127,161,127,215,127,197,127,179,127,228,127,246,127,123,127,0,46,13,84,0,46,128,64,15,188,15,184,0,144,2,47,48,48,33,46,105,245,240,62,3,46,235,240,72,8,1,46,168,0,183,132,35,46,235,240,4,144,98,127,5,47,242,59,1,46,194,245,130,8,37,46,194,245,152,46,220,1,0,178,99,47,5,46,17,2,1,46,19,2,143,184,7,46,8,2,47,185,145,10,179,189,1,46,8,2,191,184,4,188,145,10,15,184,144,10,37,46,24,0,5,46,193,245,46,188,5,46,168,0,132,162,14,184,49,48,136,4,7,47,1,46,24,0,0,144,3,47,1,46,130,0,0,178,25,47,15,80,1,82,152,46,229,1,5,46,129,0,37,46,196,0,5,46,129,0,128,144,2,47,18,48,37,46,129,0,1,46,130,0,0,178,16,48,5,46,24,0,1,47,33,46,24,0,37,46,130,0,5,46,24,0,128,178,32,47,1,46,192,245,242,48,2,8,7,170,115,48,3,46,131,0,24,34,65,26,5,47,3,46,102,245,159,188,159,184,64,144,12,47,17,82,3,48,83,66,43,48,144,4,91,66,33,46,131,0,36,189,126,128,129,132,67,66,2,66,2,50,37,46,98,245,5,46,170,0,129,128,33,46,170,0,98,111,0,49,128,66,0,46,5,46,12,2,19,80,144,8,128,178,11,47,5,46,202,245,240,62,144,8,37,46,202,245,5,46,89,245,224,63,144,8,37,46,89,245,246,111,228,111,144,111,161,111,179,111,197,111,215,111,123,111,130,111,96,95,200,46,208,80,128,127,145,127,215,127,197,127,179,127,162,127,228,127,246,127,123,127,0,46,13,80,0,46,1,64,159,188,159,184,64,144,2,47,49,48,35,46,105,245,56,130,97,127,32,48,65,64,35,46,133,0,3,46,133,0,8,8,0,178,17,47,25,80,26,37,18,64,50,127,115,130,18,64,66,127,0,46,0,64,80,127,152,46,106,214,1,46,97,247,1,49,1,10,33,46,97,247,128,48,3,46,133,0,8,8,0,178,60,47,3,46,11,2,1,46,11,2,151,188,6,188,159,184,15,184,0,144,35,46,172,0,16,48,1,48,36,47,3,46,168,0,68,178,5,47,71,178,0,48,39,47,33,46,133,0,37,45,3,46,253,245,158,188,159,184,64,144,14,47,3,46,252,245,153,188,159,184,64,144,8,47,152,46,220,1,0,178,16,48,3,47,80,48,33,46,168,0,16,45,152,46,171,3,0,48,33,46,133,0,10,45,5,46,105,247,45,189,47,185,128,178,1,47,33,46,134,0,35,46,133,0,96,111,225,49,1,66,0,46,246,111,228,111,128,111,145,111,162,111,179,111,197,111,215,111,123,111,48,95,200,46,27,80,224,80,18,64,6,64,26,37,108,190,119,138,117,128,251,127,11,48,43,86,211,8,76,186,104,187,11,66,208,127,107,127,75,67,192,178,45,46,140,0,196,127,229,127,179,127,116,47,1,46,166,0,0,178,11,47,29,82,1,46,161,0,162,127,152,46,187,204,1,48,35,46,166,0,162,111,179,111,26,37,38,188,134,186,37,188,15,184,84,177,0,178,166,127,12,47,31,80,33,84,11,48,11,46,8,2,41,88,27,66,155,66,108,9,11,66,43,46,8,2,139,66,114,132,45,80,88,9,39,82,1,80,146,127,133,127,152,46,194,192,1,46,161,0,229,111,212,111,131,111,146,111,29,82,35,92,152,46,6,205,179,111,31,80,114,111,180,188,20,64,128,178,159,186,2,64,1,48,224,127,5,47,64,179,3,47,33,92,17,48,148,67,130,67,179,189,191,185,192,178,28,47,83,111,35,1,99,111,147,2,2,66,64,145,41,46,162,0,33,80,18,47,33,86,0,46,213,64,195,64,101,5,211,6,192,170,4,47,192,144,8,47,163,111,93,15,5,47,165,111,64,179,2,47,20,66,2,66,17,48,192,111,152,46,149,207,226,111,37,82,1,46,162,0,130,64,80,66,8,44,66,66,17,48,35,46,166,0,1,48,192,111,152,46,149,207,0,46,251,111,32,95,184,46,1,46,192,0,25,178,144,46,132,178,26,178,118,47,27,178,37,47,29,144,144,46,155,178,3,46,170,0,65,162,144,46,155,178,2,48,37,46,170,0,69,82,5,46,232,0,98,66,210,51,7,46,231,0,67,66,74,0,66,48,67,64,154,10,66,66,17,48,73,86,3,10,5,46,12,2,61,88,33,46,192,0,35,46,25,0,148,8,192,46,37,46,12,2,1,46,170,0,3,162,144,46,155,178,0,48,33,46,170,0,71,82,5,46,193,245,102,64,174,189,68,64,190,185,53,48,67,130,104,191,235,4,98,64,116,11,40,191,67,132,68,64,167,64,52,11,134,64,171,16,248,191,53,82,126,11,86,64,35,17,178,5,63,94,235,16,183,1,57,90,87,64,117,14,188,5,65,94,183,1,33,46,237,244,23,48,56,34,117,14,55,90,65,64,82,67,139,4,33,48,65,10,72,34,67,80,84,67,16,0,59,84,67,67,66,14,67,48,139,10,192,51,69,86,24,0,81,34,2,64,145,188,179,63,147,8,65,130,212,49,41,46,192,0,2,66,35,46,220,0,184,46,1,46,170,0,3,162,69,47,0,48,33,46,170,0,71,84,3,46,193,245,160,64,131,138,131,64,8,190,96,65,66,65,67,139,8,191,96,65,227,10,68,65,178,10,11,46,237,244,182,63,110,9,158,188,8,188,4,11,158,184,54,48,113,4,43,46,237,244,53,80,89,17,21,66,145,16,7,46,237,244,22,48,18,66,97,16,222,10,181,49,43,46,192,0,1,66,39,46,237,244,184,46,1,46,170,0,1,162,18,47,0,48,33,46,170,0,1,46,237,244,65,48,1,10,33,46,237,244,1,46,237,244,17,48,1,10,33,46,237,244,161,49,192,46,35,46,192,0,184,46,83,86,77,84,208,64,196,64,11,46,253,243,83,82,144,66,148,66,149,66,5,48,85,80,15,136,6,64,4,65,150,66,197,66,72,190,115,48,13,46,172,0,79,186,132,66,3,66,129,179,2,47,43,46,111,245,6,45,5,46,119,247,81,86,147,8,37,46,119,247,79,84,37,46,194,245,7,46,253,243,66,48,180,51,218,10,76,0,39,46,253,243,67,64,212,63,220,8,67,66,0,46,0,46,67,64,36,48,220,10,67,66,4,128,3,46,253,243,74,10,35,46,253,243,97,52,192,46,1,66,0,46,240,82,251,127,152,46,9,181,152,46,48,181,95,88,225,127,50,131,129,127,58,37,87,84,229,138,194,127,235,134,89,82,180,127,81,127,115,127,101,127,208,127,163,127,149,127,20,48,91,84,129,111,66,127,0,46,83,64,69,140,66,64,144,65,187,131,134,65,216,4,22,6,0,172,129,127,2,47,2,48,211,4,16,6,193,132,1,48,193,2,11,22,4,9,20,1,153,2,193,185,175,188,89,10,196,111,81,67,161,180,18,65,19,65,65,67,53,127,196,127,38,49,229,111,212,111,152,46,55,202,50,111,101,111,131,64,66,65,35,127,18,127,246,48,64,37,81,37,152,46,55,202,20,111,32,5,96,111,37,111,105,7,114,111,49,111,11,48,4,66,155,66,139,66,85,66,50,127,64,169,179,111,97,127,2,48,208,64,179,127,3,47,64,145,21,47,0,167,19,47,0,164,17,47,132,189,152,46,121,202,85,111,107,84,84,65,130,0,243,63,69,65,203,2,246,48,152,46,55,202,51,111,116,111,193,66,3,44,0,67,116,111,51,111,0,46,66,111,85,111,145,64,66,139,0,65,65,0,1,67,85,127,20,48,193,64,149,64,77,2,181,111,101,80,104,14,101,111,209,66,115,127,138,47,9,46,172,0,1,179,35,47,95,88,144,111,23,48,19,65,166,111,228,127,0,46,145,65,20,64,146,65,21,64,23,46,111,245,166,127,208,127,203,127,152,46,211,3,7,21,194,111,20,11,41,46,111,245,195,163,193,143,228,111,208,111,230,47,20,48,5,46,111,245,20,11,41,46,111,245,128,46,147,180,97,84,52,48,133,64,171,132,236,8,145,64,184,189,217,0,54,188,193,48,233,8,134,182,37,126,152,138,129,64,105,133,182,189,89,0,69,65,144,50,208,0,108,9,130,64,216,190,150,188,106,1,22,181,50,126,26,37,112,61,136,0,86,188,11,48,6,180,123,125,98,130,64,126,139,125,253,138,209,127,155,125,226,127,225,48,195,64,105,80,156,9,177,21,238,183,86,65,248,191,183,11,66,190,126,130,104,14,150,66,244,47,74,37,162,61,34,1,42,37,160,130,180,127,196,127,129,127,5,48,103,84,183,128,21,86,107,88,160,140,96,127,114,127,0,46,128,65,195,8,184,189,56,183,230,189,130,64,28,1,41,189,206,22,41,181,106,187,182,189,160,111,82,127,222,10,93,3,18,64,84,66,69,66,65,127,246,48,19,64,160,127,152,46,55,202,26,189,22,182,134,186,0,169,170,10,109,82,15,47,0,145,109,82,3,47,109,90,85,15,109,82,8,47,63,161,4,47,63,145,3,47,107,88,212,15,0,47,107,84,18,37,242,51,152,46,217,192,116,111,242,55,66,9,5,67,33,133,84,111,217,190,114,127,140,22,217,181,102,111,38,188,202,186,161,65,139,22,69,11,58,184,86,127,38,189,144,10,152,191,134,65,128,111,254,11,65,111,6,64,182,189,96,64,243,0,70,190,130,2,52,1,47,191,71,127,129,127,177,184,63,189,207,23,69,3,241,10,55,127,152,46,121,202,180,111,53,111,16,67,17,67,180,127,246,48,68,111,32,37,49,37,152,46,55,202,98,111,136,182,133,66,2,50,84,111,117,111,99,82,0,67,105,14,3,129,170,0,129,111,21,86,107,88,5,48,130,47,225,111,243,48,212,111,209,127,34,48,21,65,65,64,180,127,161,127,133,127,152,46,15,202,193,111,130,111,84,64,144,0,85,64,202,22,193,127,130,127,246,48,152,46,55,202,132,111,96,4,34,48,243,48,152,46,90,202,164,111,160,0,209,111,180,111,149,111,101,14,82,66,243,48,220,47,105,88,13,46,119,247,61,133,229,111,49,48,3,48,48,48,192,23,183,9,93,94,183,11,87,65,151,66,248,187,249,9,251,21,2,188,194,134,84,14,183,11,241,47,134,66,0,46,251,111,16,93,184,46,16,80,1,46,168,0,0,178,251,127,93,47,1,178,84,47,2,178,78,47,3,144,99,47,115,80,57,130,2,64,129,136,117,84,65,64,123,86,4,66,0,46,148,64,149,64,216,190,44,11,69,64,108,1,85,66,12,23,69,64,44,3,84,66,83,14,242,47,125,86,62,130,226,64,195,64,40,189,147,10,67,64,218,0,83,66,138,22,67,64,154,2,82,66,0,46,65,64,73,84,74,14,59,47,58,130,0,48,65,64,33,46,101,1,64,178,10,47,152,46,222,178,152,46,92,181,152,46,114,181,251,111,240,95,0,48,128,46,191,3,121,84,111,86,131,66,143,134,116,48,119,84,196,66,17,48,35,46,168,0,161,66,35,48,39,46,171,0,33,46,170,0,186,130,24,44,129,66,48,48,33,46,168,0,19,45,33,48,0,48,35,46,168,0,33,46,123,247,12,45,119,48,152,46,156,178,113,80,12,130,18,48,64,66,37,46,168,0,47,46,123,247,251,111,240,95,184,46,112,80,10,37,57,134,251,127,225,50,98,48,152,46,194,196,21,86,165,111,171,8,145,111,75,8,127,86,196,111,35,9,77,186,147,188,140,11,209,111,11,9,95,82,129,94,86,66,175,9,77,186,35,189,148,10,229,111,104,187,235,8,189,185,99,190,251,111,82,66,227,10,192,46,67,66,144,95,101,80,3,46,37,243,18,64,0,64,40,186,155,188,136,189,147,180,227,10,137,22,8,182,192,46,25,0,98,2,16,80,251,127,152,46,151,180,1,46,168,0,49,48,8,4,251,111,1,48,240,95,35,46,170,0,33,46,171,0,184,46,131,80,33,52,1,66,130,48,193,50,37,46,98,245,1,0,34,48,1,64,74,10,1,66,184,46,131,84,240,59,131,64,216,8,133,82,131,66,0,48,131,48,80,66,196,50,39,46,100,245,148,0,80,66,64,66,211,63,132,64,125,130,227,8,64,66,131,66,184,46,121,82,0,48,64,66,124,134,77,82,9,46,80,1,83,84,196,66,211,134,84,64,85,64,148,66,133,66,33,46,171,0,66,64,37,46,253,243,192,66,126,130,5,46,134,0,128,178,20,47,5,46,11,2,39,189,47,185,128,144,2,47,33,46,111,245,12,45,7,46,81,1,20,48,28,9,5,46,119,247,81,86,71,190,147,8,148,10,37,46,119,247,135,84,80,66,74,14,252,47,184,46,80,80,2,48,67,134,133,80,251,127,227,127,210,127,192,127,177,127,0,46,65,64,0,64,72,4,152,46,116,192,30,170,211,111,20,48,177,111,227,34,192,111,82,64,228,111,76,14,18,66,211,127,235,47,3,46,102,1,64,144,17,48,3,47,35,46,102,1,2,44,0,48,208,111,251,111,176,95,184,46,64,80,241,127,10,37,60,134,235,127,65,51,34,48,152,46,194,196,211,111,244,48,220,9,139,88,194,111,148,9,141,88,106,187,220,8,180,185,177,189,137,90,149,8,33,189,246,191,119,11,81,190,241,111,235,111,82,66,84,66,192,46,67,66,192,95,80,80,151,80,145,48,17,66,251,127,59,48,11,66,17,48,2,128,35,51,1,66,3,0,7,46,128,3,5,46,167,0,25,82,226,127,211,127,192,127,152,46,205,181,209,111,8,10,26,37,123,134,208,127,1,51,18,48,152,46,194,196,209,111,8,10,0,178,13,47,227,111,1,46,128,3,81,48,199,134,35,46,33,242,8,188,192,66,152,46,210,1,0,46,0,46,208,46,176,111,11,184,3,46,27,0,8,26,176,127,112,48,4,47,33,46,33,242,0,46,0,46,208,46,152,46,109,192,152,46,93,192,143,80,152,46,68,203,145,80,152,46,70,195,147,80,152,46,83,199,32,38,192,111,2,49,18,66,171,49,11,66,55,128,1,48,1,66,35,51,153,82,240,55,68,64,162,10,66,66,75,0,7,46,94,247,24,8,33,46,223,0,225,127,152,46,32,2,224,111,129,48,1,66,1,48,251,111,149,86,2,48,0,46,0,46,129,132,83,14,250,47,1,66,16,48,176,95,33,46,33,242,184,46,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,0,0,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193,128,46,0,193};
struct Y700Ssc {
    uint8_t suid[18]={};
    bool found=false;
    bool foundAls=false, alsSubSent=false;
    uint8_t alsSuid[18]={};
    uint32_t alsEvents=0;
    int32_t alsLux10=0;
    unsigned samples=0,events=0,last=0;
    int mg[3]={};
    static int convert(uint32_t bits){
        unsigned e=(bits>>23)&255;
        if(e>132)return 32767;
        if(e<110)return 0;
        uint64_t mantissa=(bits&0x7fffffu)|0x800000u;
        int v=(int)((mantissa*101972u>>(150-e))+500)/1000;
        return bits>>31?-v:v;
    }
    void event(SscReader r){
        SscReader v={},body={};unsigned key,id=0;
        while(r.next(key,v)){if(key==13)id=v.u32();if(key==26)body=v;}
        if(r.left||!body.left)return;
        ++events;last=id;
        if(id==768){
            bool accel=false, isAls=false;
            SscReader uid={};
            const uint8_t *tstr=nullptr; unsigned tlen=0;
            while(body.next(key,v)){
                if(key==10){tstr=v.p;tlen=v.left;if(v.left==14&&!memcmp(v.p,"async_com_port",14))accel=true;if(v.left==13&&!memcmp(v.p,"ambient_light",13))isAls=true;}
                if(key==18&&v.left==18&&v.p[0]==9&&v.p[9]==17)uid=v;
            }
            if(accel&&!found&&uid.left){memcpy(suid,uid.p,18);found=true;}
            if(isAls){
                char amsg[128];
                if(uid.left){
                    memcpy(alsSuid,uid.p,18);foundAls=true;
                    snprintf(amsg,sizeof amsg,"ALS768 FOUND suid=%02x%02x%02x%02x%02x%02x%02x%02x\n",
                             alsSuid[1],alsSuid[2],alsSuid[3],alsSuid[4],alsSuid[10],alsSuid[11],alsSuid[12],alsSuid[13]);
                }else{
                    snprintf(amsg,sizeof amsg,"ALS768 EMPTY type_len=%u (no ambient_light SUID)\n",tlen);
                }
                note264(amsg);
            }else if(tstr && !accel){
                char tbuf[32]={}; unsigned cp=tlen<31?tlen:31; memcpy(tbuf,tstr,cp);
                char amsg[96]; snprintf(amsg,sizeof amsg,"SSC768 type=%s uid=%u\n",tbuf,uid.left);
                note264(amsg);
            }
        }
        if(id==1025&&foundAls){
            // SNS_STD_SENSOR_EVENT: first float32 in field 1 (key 13 fixed32 or key 10 packed) is lux
            uint32_t rawf=0; bool gotf=false;
            SscReader b2=body;
            while(b2.next(key,v)){
                if(key==13&&!gotf){rawf=v.u32();gotf=true;}
                else if(key==10&&v.left>=4&&!gotf){rawf=SscReader{v.p,4}.u32();gotf=true;}
            }
            if(gotf){
                unsigned exp=(rawf>>23)&0xffu;
                int32_t lx10=0;
                if(exp>=124 && exp<=146){
                    uint64_t m=(rawf&0x7fffffu)|0x800000u;
                    int sh=150-(int)exp;
                    lx10=(sh>=0)?(int32_t)((m*10ull)>>sh):(int32_t)((m*10ull)<<(-sh));
                }
                alsLux10=lx10;
                ++alsEvents;
                if(alsEvents<=5 || (alsEvents%10)==0){
                    char amsg[96];
                    snprintf(amsg,sizeof amsg,"ALS_LUX n=%u lux=%d.%d raw=%08x\n",alsEvents,lx10/10,lx10%10,rawf);
                    note264(amsg);
                }
            }
        }
        if(id==1024&&found)bus273.readVector(body);
        if(id==1025&&found)++bus273.errors;
        if(false&&id==1025&&found){
            unsigned count=0;int a[3]={};
            while(body.next(key,v)){
                if(key==13&&count<3)a[count++]=convert(v.u32());
                if(key==10&&v.left==12&&!count){
                    for(unsigned j=0;j<3;j++){
                        a[count++]=convert(SscReader{v.p+j*4,4}.u32());
                    }
                }
            }
            if(count==3&&!body.left){memcpy(mg,a,sizeof a);++samples;}
        }
    }
    void report(const uint8_t *b,unsigned n){
        if(n<7||b[0]!=4||(b[3]!=33&&b[3]!=34)||b[4])return;
        unsigned size=b[5]+256u*b[6];if(size>n-7)return;
        for(b+=7;size>=3;){
            unsigned tag=b[0],len=b[1]+256u*b[2];b+=3;size-=3;
            if(len>size)return;
            if(tag==2&&len>=2&&b[0]+256u*b[1]==len-2){
                SscReader r={b+2,len-2},v={};unsigned k;
                while(r.next(k,v))if(k==18)event(v);
            }
            b+=len;size-=len;
        }
    }
};

struct Y700Gravity {
    enum Pose { Unknown, TopUp, RightUp, TopDown, LeftUp };
    Pose current = Unknown, candidate = Unknown;
    uint64_t since = 0, last = 0;
    void reset() { *this=Y700Gravity{}; }
    bool update(int32_t x, int32_t y, int32_t z, uint64_t ms) {
        // Stock BMI220 delivers ~200 ms samples at 5 Hz. Allow jitter,
        // but require a fresh candidate after a missed 5 Hz sample.
        if(ms<last || ms-last>250) candidate=Unknown;
        last=ms;
        if(x>1300||x< -1300||y>1300||y< -1300||z>1300||z< -1300){
            candidate=Unknown; return false;
        }
        const int32_t ax=x<0?-x:x, ay=y<0?-y:y;
        const int32_t g2=x*x+y*y+z*z;
        if(g2<750*750 || g2>1250*1250 || x*x+y*y<600*600 ||
           (ax>ay ? ax-ay : ay-ax)<200){
            candidate=Unknown; return false;
        }
        const Pose p=ax>ay ? (x>0?RightUp:LeftUp) : (y>0?TopUp:TopDown);
        if(candidate!=p){candidate=p;since=ms;return false;}
        if(p==current || ms-since<300)return false;
        current=p;
        return true;
    }
};

static Y700Gravity grav277;
static Y700Ssc sensor268;
static int sub268=-99;
static QcomGlink gl;
static QcomQrtr qr;
static QcomGlinkChannel *ch;
static uint8_t intent[8*8192];
static const uint8_t lookup266[]={0,1,0,32,0,51,0,1,48,0,46,0,10,18,9,171,171,171,171,171,171,171,171,17,171,171,171,171,171,171,171,171,21,0,2,0,0,26,4,8,1,16,0,34,13,18,11,10,5,97,99,99,101,108,16,1,24,0};
static int req266=-99;
static int linkRc=-99;
static volatile uint32_t motDbg[10];
static void ring265(void *p){wr32((uintptr_t)p,12,0x40000);}
static int send265(void*,const uint8_t *b,uint32_t n){return y7_glink_send(&gl,ch,b,n);}
static void recv265(void*,QcomGlinkChannel*,const uint8_t *b,uint32_t n){
    if(n>=39 && b[4]==1 && b[28]==0x41 && b[29]==0x41){
        sensor268.report(b+32,n-32);
        if(bus273.count>1034 || (bus273.count>7 && bus273.count<1029 && !bus273.errors)){y7_qrtr_receive(&qr,b,n);return;}
        char text[336];
        int len=snprintf(text,sizeof text,"SSC266 len=%u ",n);
        for(unsigned j=32;j<n && j<180 && len>0 && len<322;j++)len+=snprintf(text+len,3,"%02x",b[j]);
        if(len>0 && len<322){text[len++]='\n';text[len]=0;note264(text);}
    }
    y7_qrtr_receive(&qr,b,n);
}
static void up265(void*,QcomGlinkChannel*,int){}
static unsigned stopMotion,activeMotion,dimMotion;
static int link266(QcomSmem &mem,QcomSmemPartition &part,uintptr_t lock,uintptr_t ipcc,QcomSmp2p &p){
    uint32_t at[3]={},size[3]={};
    bool held=false;
    for(unsigned i=0;i<1000;i++){
        wr32(lock,0,1);
        if(rd32(lock,0)==1){held=true;break;}
        IODelay(10);
    }
    if(!held)return -1;
    int rc=0;
    for(unsigned i=0;i<3;++i){
        if(i!=2){
            rc=y7_smem_alloc(&mem,&part,(uint16_t)(478+i),i?16384:32);
            if(rc&&rc!=QcomSmemExists)break;
        }
        rc=y7_smem_find(&mem,&part,(uint16_t)(478+i),&at[i],&size[i]);
        if(rc||at[i]<part.offset||(at[i]&3)||size[i]>part.size||at[i]>part.offset+part.size-size[i]||
           (i==0?size[i]<16:(size[i]<256||(size[i]&7)))){rc=-10-(int)i;break;}
    }
    wr32(lock,0,0);
    if(rc)return rc;
    volatile uint32_t *d=(volatile uint32_t*)(mem.base+at[0]);
    QcomGlinkFifo tx={d+1,d,mem.base+at[1],size[1]},rx={d+3,d+2,mem.base+at[2],size[2]};
    y7_glink_init(&gl,tx,rx,ring265,(void*)ipcc);
    QcomGlinkClient client={up265,recv265};
    ch=y7_glink_channel(&gl,"IPCRTR",8192,8,intent,&client,nullptr,1);
    if(!ch)return -14;
    y7_qrtr_init(&qr,1,send265,nullptr);
    unsigned sent=0,reported=0,failures=0,gyroRange=7;
    unsigned wire=0,stalled=0,lastCount=0;
    uint64_t readySince=0;
    bool streaming=false;
    for(unsigned i=0;;i++){
        if(bus273.count!=lastCount){lastCount=bus273.count;stalled=0;}
        ++stalled;
        if(sent<1036 && (stalled>2000 || bus273.errors || i>40000))return -18;
        motDbg[0]=i; motDbg[1]=sent; motDbg[2]=wire; motDbg[3]=bus273.count;
        motDbg[4]=reported; motDbg[5]=bus273.errors; motDbg[6]=(uint32_t)sub268;
        motDbg[7]=(streaming?1u:0u)|((uint32_t)(bus273.address&0xff)<<8)|((uint32_t)(bus273.length&0xff)<<16)|(__atomic_load_n(&dimMotion,__ATOMIC_RELAXED)?4u:0u);
        motDbg[8]=(uint32_t)linkRc;
        // b896: self-heal any transient SLPI bus273.errors or dropped reply during streaming (sent==1036)
        if(sent==1036 && (bus273.errors || (stalled>150 && bus273.count!=wire-2))){
            bus273.errors=0;
            wire=bus273.count+2;
            stalled=0;
            motDbg[9]=motDbg[9]+1;
        }
        // b890: keep accelerometer streaming alive forever (do not tear down sensor stream on stopMotion)
        uint32_t v=0,c=0;
        if(y7_smp2p_service(&p,"slave-kernel",&v,&c))wr32(ipcc,12,0x40002);
        if(v&1)return -15;
        if(y7_glink_poll(&gl)<0)return -16;
        if(ch->up&&!qr.hello_sent)y7_qrtr_start(&qr);
        int idx=y7_qrtr_find_remote(&qr,400);
        if(sent>=1036 && sent<=9036 && bus273.count!=reported && bus273.address==0x8c && bus273.length==13){
            reported=bus273.count;
            int v[3];
            for(unsigned j=0;j<3;j++)v[j]=((int16_t)(bus273.bytes[1+2*j]|(bus273.bytes[2+2*j]<<8)))*1000/4096;
            int16_t xyz[20]={(int16_t)-v[1],(int16_t)v[0],(int16_t)v[2]};
            uint64_t stamp;
            __asm__ volatile("mrs %0, cntpct_el0":"=r"(stamp));
            bool change=grav277.update(xyz[0],xyz[1],xyz[2],stamp/19200);
            xyz[3]=(int16_t)grav277.current;
            xyz[4]=(change||reported%50==0)?1:0;
            if(gyroRange<=4){
                for(unsigned j=0;j<3;j++){
                    int g=(int16_t)(bus273.bytes[7+2*j]|(bus273.bytes[8+2*j]<<8));
                    int dps10=g*(20000>>gyroRange)/32768;
                    xyz[17+(j==2?2:1-j)]=(int16_t)(j==1?-dps10:dps10);
                }
            }
            if(reported%100==0){
                char msg[110];
                snprintf(msg,sizeof msg,"GYR301 n=%u range=%u dps10=%d,%d,%d loc=%d\n",reported,gyroRange,xyz[17],xyz[18],xyz[19],__atomic_load_n(&loc291,__ATOMIC_RELAXED));
                note264(msg);
            }
            // b893: Wait until SpringBoard is drawing (swap>=32) & locationd (loc291>0) & sink registered
            // so initial stationary orientation is never lost before SpringBoard starts, while keeping b890
            // permanent streaming (no 12-min stopMotion/9039 teardown).
            auto fn=__atomic_load_n(&motionSink277,__ATOMIC_ACQUIRE);
            if(!streaming){
                if(fn && native_legacy_swap_accepted_count>=32 && __atomic_load_n(&loc291,__ATOMIC_RELAXED)>0){
                    if(!readySince)readySince=stamp;
                    if(stamp-readySince>=38400000ull){
                        streaming=true;
                        change=true;
                        xyz[4]=1;
                        note264("MOT301 consumer ready\n");
                    }
                }else readySince=0;
            }
            int rc=streaming?(fn?fn(motionCtx277,xyz):-1):0;
            if(rc)++failures;
            if(change||reported%50==0){
                char log280[200];
                snprintf(log280,sizeof log280,"HID301 n=%u tag=%x event=%x/%x/%x parent=%x/%x/%x top=%x/%x/%x self=%x/%x/%x rc=%x\n",reported,xyz[4],xyz[5],xyz[6],xyz[7],xyz[8],xyz[9],xyz[10],xyz[11],xyz[12],xyz[13],xyz[14],xyz[15],xyz[16],rc);
                note264(log280);
            }
            if(change||reported%100==0||reported==1034){
                char msg[140];
                snprintf(msg,sizeof msg,"ACC301 n=%u mg=%d,%d,%d pose=%u hid=%x fail=%u\n",reported,xyz[0],xyz[1],xyz[2],(unsigned)xyz[3],rc,failures);
                note264(msg);
            }
        }
        if(sent>=9039 && bus273.count==wire-2){ sent=1036; reported=bus273.count; readySince=0; }
        if(idx>=0 && (i%2==0)){
            if(sent>=9039 || (sent && !sensor268.found) || (sent>=3 && bus273.count!=wire-2) ||
               bus273.errors || ((sent<=6||(sent>=1032&&sent<1035))&&i%50!=0)){IOSleep(2);continue;}
            auto &b=bus273;
            if(sent==3 && !(b.count==1 && b.address==128 && b.length==5 && b.bytes[1]==0x26 && b.bytes[2]==0x21)){IOSleep(2);continue;}
            if(sent==4 && !(b.count==2 && b.address==0xc0 && b.length==5 && b.bytes[1]==0xa8 && b.bytes[2]==2)){IOSleep(2);continue;}
            if(sent==4)gyroRange=b.bytes[4]&7;
            if(sent==5 && !(b.count==3 && b.address==0xfc && b.length==3 && b.bytes[1]==3 && b.bytes[2]==0 && !b.errors)){IOSleep(2);continue;}
            if(sent==1033 && !(b.address==0xa1 && b.length==3 && (b.bytes[1]&15)==1)){IOSleep(2);continue;}
            uint8_t tmp[144]={};
            memcpy(tmp,lookup266,47);
            unsigned txn=wire%65535u+1u;tmp[1]=(uint8_t)txn;tmp[2]=(uint8_t)(txn>>8);
            const uint8_t lookup[]={10,14,'a','s','y','n','c','_','c','o','m','_','p','o','r','t',16,1,24,0};
            const uint8_t config[]={8,1,21,0,0,0,0,24,0,37,0,0,0,0,45,128,37,0,0,53,3,0,0,0};
            uint8_t data[85]={13,1,0,0,0,18,12,8,0,21,0x8c,0,0,0,29,13,0,0,0,34,1,4};
            if(sent==2||sent==3||sent==1035){data[10]=sent==3?0xc0:0x80;data[15]=5;}
            if(sent==4||sent==1034||sent==9038){data[10]=0xfc;data[15]=3;}
            if(sent==1032){data[10]=0xa1;data[15]=3;}
            bool wr=(sent>=5&&sent<=1031)||sent==1033||sent==9036||sent==9037;
            if(wr){
                unsigned size=1;
                if(sent==5||sent==9037){data[10]=0x7c;data[21]=sent==5?2:3;}
                else if(sent==6||sent==1031){data[10]=0x59;data[21]=sent==1031?1:0;}
                else if(sent>=7&&sent<1031){
                    unsigned j=(sent-7)/2;
                    if(sent&1){data[10]=0x5b;size=2;data[21]=(uint8_t)((j&1)*8);data[22]=(uint8_t)(j/2);}
                    else{data[10]=0x5e;size=16;memcpy(data+21,cfg275+j*16,16);}
                }else{data[10]=0x7d;data[21]=sent==1033?6:0;}
                data[6]=(uint8_t)(14+size);data[8]=1;data[15]=data[20]=(uint8_t)size;
            }
            unsigned k=sent==0?sizeof lookup:sent==1?sizeof config:wr?21+data[15]:19;
            if(sent)memcpy(tmp+14,sensor268.suid,18);
            if(sent>=2)tmp[34]=4;
            tmp[5]=(uint8_t)(40+k);tmp[8]=(uint8_t)(37+k);tmp[10]=(uint8_t)(35+k);
            tmp[44]=(uint8_t)(2+k);tmp[46]=(uint8_t)k;
            memcpy(tmp+47,sent==0?lookup:sent==1?config:data,k);
            auto &srv=qr.remote[idx];
            int result=y7_qrtr_send_data(&qr,0x4141,srv.node,srv.port,tmp,47+k);
            if(!sent)req266=result;else sub268=result;
            if(!result){++wire;if(sent!=1036)++sent;}
        }
        IOSleep(sent==1036 && __atomic_load_n(&dimMotion,__ATOMIC_RELAXED)?60:(streaming && sent==1036)?20:sent>=1035?10:2);
    }
    for(unsigned i=0;i<qr.remote_count;i++){
        char line[96];
        snprintf(line,sizeof line,"QR266 id=%x inst=%x node=%u port=%u\n",qr.remote[i].service,qr.remote[i].instance,qr.remote[i].node,qr.remote[i].port);
        note264(line);
    }
    return qr.hello_received?1:-17;
}


static int pas264(uint32_t cmd,uint32_t args,uint64_t x,uint64_t y){
    ScmRes r=scmCall(kScmPil(cmd),args,12,x,y);
    char m[112];
    int len=snprintf(m,sizeof m,"SLPI264 PAS cmd=%u rc=%llx/%llx\n",cmd,(unsigned long long)r.a0,(unsigned long long)r.a1);
    if(len>0 && (size_t)len<sizeof m)note264(m);
    return r.a0||r.a1?-1:0;
}
static int load264(vnode_t vp,const QcomMdtImage &im,QcomMdtRead read,uint64_t pa,uintptr_t ipcc,QcomSmem &mem,QcomSmemPartition &part,QcomSmp2p &p,uint8_t *bounce){
    constexpr unsigned base=0x88c00000,bytes=0x1500000;
    IODeviceMemory *d=IODeviceMemory::withRange(base,bytes);
    if(!d)return -2;
    OSSharedPtr<IOMemoryMap> map(d->map(kIOMapAnywhere|kIOMapWriteCombineCache),OSNoRetain);
    d->release();
    if(!map)return -3;
    uint8_t *to=(uint8_t*)map->getVirtualAddress();
    if(!to)return -4;
    wr32(ipcc,12,0x40002);
    note264("SLPI264 init\n");
    if(pas264(1,2|(2u<<6),pa,0))return -5;
    if(pas264(2,3,base,bytes))return -6;
    note264("SLPI264 copy\n");
    for(unsigned i=0;i<im.count;i++){
        const auto &s=im.segment[i];
        if(!s.load)continue;
        if(s.address<im.min_address)return -7;
        uint64_t pos=s.address-im.min_address;
        if(pos>=bytes || s.memory_size>bytes-pos || s.file_size>s.memory_size)return -7;
        for(uint64_t off=0;off<s.file_size;){
            const size_t n=s.file_size-off<65536?s.file_size-off:65536;
            if(read(vp,s.file_offset+off,bounce,n))return -8;
            memcpy(to+pos+off,bounce,n);
            off+=n;
        }
        if(s.memory_size>s.file_size)bzero(to+pos+s.file_size,s.memory_size-s.file_size);
    }
    __asm__ volatile("dsb sy" ::: "memory");
    note264("SLPI264 auth\n");
    if(pas264(5,1,0,0))return -9;
    for(unsigned i=0;i<2500;++i){
        items264=rd32((uintptr_t)mem.base,part.offset+12);
        uint32_t at=0,size=0;
        if(i==150)dump265((uintptr_t)mem.base+part.offset,items264);
        if(!p.in&&!y7_smem_find(&mem,&part,481,&at,&size)&&size>=20 && !(at&3)&&at>=part.offset&&size<=part.size && at<=part.offset+part.size-size){
            auto in=(volatile uint32_t*)(mem.base+at);
            bytes265=size;counts265=in[3];
            if(in[0]==QCOM_SMP2P_MAGIC && (counts265&65535)>0 && (counts265&65535)<=(size-20)/20 &&
               !y7_smp2p_check_in(in,0,3)){p.in=in;valid265=1;}
        }
        if(p.in){
            uint32_t value=0,changed=0;
            if(y7_smp2p_service(&p,"slave-kernel",&value,&changed))wr32(ipcc,12,0x40002);
            slave264=value;
            if(value&1)return -10;
            if((value&2)!=0){dump265((uintptr_t)mem.base+part.offset,items264);return 1;}
        }
        IOSleep(2);
    }
    return -11;
}

static int setup262(vnode_t vp,const QcomMdtImage &im,QcomMdtRead read,uint64_t pa,uint8_t *bounce){
    Region mail,ipcc,sm,lock;
    if(!mapRegion(0xc300000,4096,mail)||!mapRegion(0x408000,4096,ipcc)||
       !mapRegion(0x80900000,0x200000,sm)||!mapRegion(0x1f43000,4096,lock))return -30;
    QcomSmem mem={(volatile uint8_t*)sm.va,0x200000};
    QcomSmemPartition part={};
    if(y7_smem_partition(&mem,0,3,&part)||part.offset!=0x17f000||part.size!=0x30000)return -31;
    if(rd32(sm.va,part.offset+12)!=32||rd32(sm.va,part.offset+16)!=part.size)return -32;
    QcomQmp q={};
    y7_qmp_init(&q,(volatile uint32_t*)mail.va,4096,kick262,(void*)ipcc.va);
    for(unsigned t=0;t<500;t++){
        int s=y7_qmp_step(&q);
        if(s<=0||s==QcomQmpOpen)break;
        IOSleep(2);
    }
    box262=q.box;size262=q.box_size;
    if(q.state!=QcomQmpOpen)return -40-(int)q.state;
    for(unsigned i=0;i<1000;i++){
        wr32(lock.va,0,1);
        if(rd32(lock.va,0)!=1){IODelay(10);continue;}
        int rc=-33;
        if(rd32(sm.va,part.offset+12)==32 && rd32(sm.va,part.offset+16)==part.size){
            rc=y7_smem_alloc(&mem,&part,430,QCOM_SMP2P_ITEM_BYTES);
        }
        wr32(lock.va,0,0);
        if(rc)return -60+rc;
        uint32_t bytes=0;
        free262=rd32(sm.va,part.offset+12);
        if(y7_smem_find(&mem,&part,430,&at262,&bytes)||bytes!=QCOM_SMP2P_ITEM_BYTES||at262!=part.offset+48)return -34;
        QcomSmp2p p={};
        y7_smp2p_init_out(&p,(volatile uint32_t*)(sm.va+at262),0,3);
        if(y7_smp2p_add_entry(&p,"master-kernel")!=0||y7_smp2p_add_entry(&p,"sleepstate")!=1)return -35;
        Region drv;
        if(!mapRegion(0x18220000,0x10000,drv))return -70;
        aopOn263=msg263(q,true);
        if(aopOn263)return -71;
        voteOn263=vote263(drv.va,true);
        if(!voteOn263){
            // b903: auto-restart SLPI/GLINK on any transient link266 drop (-15/-16/-18) so motion streaming never dies permanently.
            for(unsigned retry=0; retry<20 && !__atomic_load_n(&stopMotion,__ATOMIC_ACQUIRE); ++retry){
                boot264=load264(vp,im,read,pa,ipcc.va,mem,part,p,bounce);
                if(boot264==1 && ldo272 && io272 && io272!=ldo272){
                    on272=sensorVote272(drv.va,true);
                    if(!on272){
                        IOSleep(25);
                        linkRc=link266(mem,part,lock.va,ipcc.va,p);
                        motDbg[8]=(uint32_t)linkRc;
                        motDbg[9]=motDbg[9]+1000u;
                    }
                    if(!on272||on272==-5)off272=sensorVote272(drv.va,false);
                }
                if(boot264==1||boot264<=-6)shutdown264=pas264(6,1,0,0);
                if(__atomic_load_n(&stopMotion,__ATOMIC_ACQUIRE))break;
                IOSleep(1500);
            }
        }
        if(!voteOn263||voteOn263==-5)voteOff263=vote263(drv.va,false);
        aopOff263=msg263(q,false);
        return voteOn263||voteOff263||aopOff263?-72:1;
    }
    return -36;
}

}
namespace mot261 {
/* SPDX-License-Identifier: BSD-2-Clause-Patent */


#define PT_LOAD_ 1u

static uint16_t le16(const uint8_t *p) {return (uint16_t)(p[0] | (uint16_t)p[1] << 8);}
static uint32_t le32(const uint8_t *p) {return (uint32_t)le16(p) | (uint32_t)le16(p + 2) << 16;}
static uint64_t le64(const uint8_t *p) {return (uint64_t)le32(p) | (uint64_t)le32(p + 4) << 32;}
static int fits(uint64_t at, uint64_t length, uint64_t size) {return at <= size && length <= size - at;}

int y700_mdt_parse(QcomMdtImage *image, uint64_t file_size, QcomMdtRead read, void *context)
{
    uint8_t e[64];
    if (!image || !read) return QcomMdtReadError;
    *image = QcomMdtImage{};
    image->hash = -1;
    image->file_size = file_size;
    if (file_size < 52 || read(context, 0, e, file_size < 64 ? 52 : 64)) return file_size < 52 ? QcomMdtTooSmall : QcomMdtReadError;
    if (e[0] != 0x7f || e[1] != 'E' || e[2] != 'L' || e[3] != 'F' || e[5] != 1 /* little endian */) return QcomMdtNotElf;
    const int elf64 = e[4] == 2;
    if (!elf64 && e[4] != 1) return QcomMdtNotElf;
    if (elf64 && file_size < 64) return QcomMdtTooSmall;
    const uint64_t phoff = elf64 ? le64(e + 32) : le32(e + 28);
    const unsigned phentsize = elf64 ? le16(e + 54) : le16(e + 42), phnum = elf64 ? le16(e + 56) : le16(e + 44);
    if (phentsize != (elf64 ? 56u : 32u) || !phnum) return QcomMdtBadHeaders;
    if (phnum > QCOM_MDT_MAX_SEGMENTS) return QcomMdtTooMany;
    if (!fits(phoff, (uint64_t)phentsize * phnum, file_size)) return QcomMdtBadHeaders;
    image->elf64 = (uint8_t)elf64;
    image->count = phnum;
    uint64_t lo = UINT64_MAX, hi = 0;
    for (unsigned i = 0; i < phnum; ++i) {
        uint8_t p[56];
        if (read(context, phoff + (uint64_t)i * phentsize, p, phentsize)) return QcomMdtReadError;
        QcomMdtSegment *s = &image->segment[i];
        const uint32_t type = le32(p);
        if (elf64) {
            s->flags = le32(p + 4); s->file_offset = le64(p + 8); s->address = le64(p + 24);
            s->file_size = le64(p + 32); s->memory_size = le64(p + 40);
        } else {
            s->file_offset = le32(p + 4); s->address = le32(p + 12); s->file_size = le32(p + 16);
            s->memory_size = le32(p + 20); s->flags = le32(p + 24);
        }
        if ((s->flags & QCOM_MDT_TYPE_MASK) == QCOM_MDT_TYPE_HASH) {
            if (image->hash < 0) image->hash = (int)i;
            continue;
        }
        if (type != PT_LOAD_ || !s->memory_size) continue;
        if (s->file_size > s->memory_size) return QcomMdtBadHeaders;
        if (s->address + s->memory_size < s->address) return QcomMdtBadHeaders;
        s->load = 1;
        if (s->flags & QCOM_MDT_RELOCATABLE) image->relocatable = 1;
        if (s->address < lo) lo = s->address;
        if (s->address + s->memory_size > hi) hi = s->address + s->memory_size;
    }
    if (image->hash < 0) return QcomMdtNoHash;
    if (hi == 0) return QcomMdtNoSegments;
    image->header_size = image->segment[0].file_size;
    /* The first program header (PT_NULL) covers the ELF header and the program headers themselves. */
    if (!image->header_size || !fits(0, image->header_size, file_size) || image->header_size < phoff + (uint64_t)phentsize * phnum)
        return QcomMdtBadHeaders;
    image->min_address = lo;
    image->max_address = hi;
    return QcomMdtOk;
}

uint64_t y700_mdt_metadata_size(const QcomMdtImage *image)
{
    return image->header_size + image->segment[image->hash].file_size;
}

int y700_mdt_metadata(const QcomMdtImage *image, QcomMdtRead read, void *context, uint8_t *to, uint64_t capacity)
{
    const QcomMdtSegment *hash = &image->segment[image->hash];
    if (capacity < y700_mdt_metadata_size(image)) return QcomMdtTooSmall;
    uint64_t hash_offset;
    /* A hash packed right behind the headers (the split .mdt form) or a hash segment inside the file. */
    if (image->header_size + hash->file_size == image->file_size) hash_offset = image->header_size;
    else if (fits(hash->file_offset, hash->file_size, image->file_size)) hash_offset = hash->file_offset;
    else return QcomMdtOutside;
    if (read(context, 0, to, (size_t)image->header_size)) return QcomMdtReadError;
    if (read(context, hash_offset, to + image->header_size, (size_t)hash->file_size)) return QcomMdtReadError;
    return QcomMdtOk;
}

/* The secure world takes the span with its end rounded up to a 4 KiB page and refuses an unaligned one. */
uint64_t y700_mdt_span(const QcomMdtImage *image) {return ((image->max_address + 0xfff) & ~0xfffull) - image->min_address;}

int y700_mdt_place(const QcomMdtImage *image, unsigned index, uint64_t region_base, uint64_t region_size, uint64_t *offset)
{
    if (index >= image->count || !image->segment[index].load) return QcomMdtOutside;
    const QcomMdtSegment *s = &image->segment[index];
    uint64_t at;
    if (image->relocatable) at = s->address - image->min_address;
    else if (s->address >= region_base) at = s->address - region_base;
    else return QcomMdtOutside;
    if (!fits(at, s->memory_size, region_size)) return QcomMdtOutside;
    if (s->file_size && !fits(s->file_offset, s->file_size, image->file_size)) return QcomMdtOutside;
    *offset = at;
    return QcomMdtOk;
}


static int motRead261(void *ctx,uint64_t off,void *dst,size_t len){
    if(off>7313828 || len>7313828-off)return -1;
    uio_t u=uio_create(1,(off_t)off,UIO_SYSSPACE,UIO_READ);
    if(!u)return -1;
    int rc=uio_addiov(u,CAST_USER_ADDR_T(dst),len);
    if(!rc)rc=VNOP_READ((vnode_t)ctx,u,0,vfs_context_kernel());
    if(uio_resid(u))rc=-1;
    uio_free(u);
    return rc;
}
static int state261;
static uint32_t count261,span261,meta261,mail261;
static QcomMdtImage image261;
static int inspect261(vnode_t vp){
    struct vnode_attr attr;
    VATTR_INIT(&attr);
    VATTR_WANTED(&attr,va_data_size);
    if(vnode_getattr(vp,&attr,vfs_context_kernel())||attr.va_data_size!=7313828)return -20;
    int rc=y700_mdt_parse(&image261,7313828,motRead261,vp);
    if(rc)return rc;
    span261=(uint32_t)y700_mdt_span(&image261);
    meta261=(uint32_t)y700_mdt_metadata_size(&image261);
    if(!image261.relocatable||image261.count!=22||span261!=0x1500000||meta261!=8380)return -21;
    uint64_t end=0;
    for(unsigned i=0;i<image261.count;i++){
        if(!image261.segment[i].load)continue;
        uint64_t pos;
        if(y700_mdt_place(&image261,i,0x88c00000,0x1500000,&pos)||pos<end)return -22;
        end=pos+image261.segment[i].memory_size;
        ++count261;
    }
    if(count261!=20||end!=0x1500000)return -23;
    uint8_t *meta=(uint8_t*)IOMalloc(meta261);
    if(!meta)return -24;
    rc=y700_mdt_metadata(&image261,motRead261,vp,meta,meta261);
    IOFree(meta,meta261);
    return rc?rc:1;
}
static void motion261(void *,wait_result_t){
    IOSleep(25000);
    int rc=-25;
    {
        Region mail;
        if(mapRegion(0x0c300000ULL,4096,mail))mail261=rd32(mail.va,0);
    }
    for(unsigned i=0;i<60;i++){
        vnode_t vp=NULLVP;
        vfs_context_t ctx=vfs_context_kernel();
        if(!vnode_open("/private/var/ngpu/firmware/slpi/slpi.mbn",FREAD,0,0,&vp,ctx)){
            rc=inspect261(vp);
    if(rc==1 && mail261==0x4d41494c && __atomic_load_n(&motion259[0],__ATOMIC_ACQUIRE)==0x434f5424 &&
       db260[0]==0xc0330db && db260[1]==0x30030 && db260[2]==6 && db260[3]==0x180 &&
       db260[4]==0x30040 && db260[5]==4 && db260[6]==0x180){
            static const uint8_t expected[] = {127,69,76,70,1,1,1,0,0,0,0,0,0,0,0,0,2,0,164,0,1,0,0,0,0,0,0,136,52,0,0,0,0,0,0,0,102,0,0,0,52,0,32,0,22,0,40,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,244,2,0,0,0,0,0,0,0,0,0,7,0,0,0,0,0,0,0,0,0,16,0,0,0,0,80,137,0,0,80,137,200,29,0,0,0,32,0,0,0,0,32,2,0,16,0,0,1,0,0,0,0,48,0,0,0,0,16,176,0,0,0,136,120,67,1,0,0,80,1,0,5,0,0,8,0,0,16,0,1,0,0,0,0,128,1,0,0,80,17,176,0,80,1,136,192,197,3,0,0,208,3,0,6,0,0,8,0,16,0,0,1,0,0,0,0,80,5,0,0,32,21,176,0,32,5,136,108,181,31,0,0,192,31,0,5,0,0,8,0,16,0,0,1,0,0,0,0,16,37,0,0,224,52,176,0,224,36,136,168,113,26,0,0,16,92,0,6,0,0,8,0,16,0,0,1,0,0,0,0,144,63,0,0,240,144,176,0,240,128,136,146,248,0,0,0,0,1,0,4,0,0,8,0,16,0,0,1,0,0,0,0,144,64,0,0,0,0,176,0,240,129,136,44,113,0,0,64,113,0,0,5,0,0,8,0,16,0,0,1,0,0,0,64,1,65,0,64,113,0,176,64,97,130,136,244,142,2,0,192,158,2,0,6,0,0,8,0,16,0,0,1,0,0,0,0,160,67,0,0,16,3,176,0,0,133,136,28,179,1,0,0,192,1,0,5,0,0,8,0,16,0,0,1,0,0,0,0,96,69,0,0,0,47,229,0,192,134,136,120,229,0,0,120,229,0,0,4,0,0,8,0,16,0,0,1,0,0,0,0,80,70,0,0,80,143,224,0,176,135,136,180,107,0,0,180,107,0,0,4,0,0,8,0,16,0,0,1,0,0,0,0,192,70,0,0,240,47,229,0,32,136,136,82,0,0,0,82,0,0,0,4,0,0,8,0,16,0,0,1,0,0,0,0,208,70,0,0,48,234,228,0,48,136,136,148,1,2,0,148,1,2,0,4,0,0,8,0,16,0,0,1,0,0,0,0,224,72,0,0,16,234,228,0,64,138,136,180,0,0,0,180,0,0,0,4,0,0,8,0,16,0,0,1,0,0,0,0,240,72,0,0,0,16,178,0,0,144,136,60,195,28,0,0,208,28,0,5,0,0,8,0,16,0,0,1,0,0,0,0,192,101,0,0,208,44,178,0,208,172,136,4,112,0,0,0,160,96,0,6,0,0,8,0,16,0,0,1,0,0,0,0,64,102,0,0,112,141,178,0,112,13,137,224,57,0,0,0,64,0,0,4,0,0,8,0,16,0,0,1,0,0,0,0,128,102,0,0,0,0,178,0,176,13,137,248,200,0,0,160,34,3,0,6,0,0,8,0,16,0,0,1,0,0,0,160,82,103,0,160,34,3,178,160,210,16,137,236,219,0,0,240,219,0,0,6,0,0,8,0,16,0,0,1,0,0,0,144,46,104,0,144,254,3,178,144,174,17,137,20,107,7,0,112,113,7,0,5,0,0,8,0,16,0,0,1,0,0,0,0,160,111,0,0,112,11,178,0,32,25,137,0,0,0,0,0,224,54,0,5,0,0,8,0,16,0,0,12,0,0,0,6,0,0,0,0,0,0,0,0,0,0,0,32,29,0,0,32,4,0,0,232,2,80,137,0,1,0,0,232,2,80,137,0,24,0,0,0,0,0,0,120,0,0,0,0,0,0,0,0,0,0,0,24,0,0,0,0,0,0,0,64,0,0,0,0,0,0,0,0,0,0,0,2,1,0,0,8,96,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,130,16,187,187,76,124,70,162,165,241,155,164,137,110,24,62,55,56,60,15,192,239,245,193,235,241,186,61,161,140,147,122,65,216,125,220,228,82,251,185,86,69,218,137,169,184,116,98,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,170,195,225,66,1,71,17,97,128,102,71,29,69,246,99,18,154,83,119,70,1,211,103,174,219,98,242,87,220,66,218,30,7,157,166,90,135,173,199,151,135,47,211,76,242,79,15,153,181,125,94,185,103,130,227,206,115,150,108,190,20,79,215,26,37,42,227,12,122,85,43,212,219,188,41,50,171,56,200,183,185,31,138,100,121,177,173,145,191,20,154,76,11,86,210,34,42,212,253,189,17,158,210,234,12,95,111,57,111,67,74,49,5,71,149,202,125,206,139,179,245,47,134,233,16,16,81,17,18,95,152,238,157,97,37,197,143,22,252,195,124,139,182,104,181,186,143,175,251,217,73,70,110,147,205,165,86,8,109,30,199,37,73,42,6,160,75,55,85,60,164,36,67,195,213,233,136,197,253,36,206,50,225,109,82,119,211,53,200,202,8,29,9,236,243,25,11,20,115,120,130,162,254,196,158,45,196,205,105,80,91,77,44,85,171,95,185,35,167,210,189,219,225,60,173,161,25,212,81,120,30,85,168,103,185,218,94,152,38,212,58,238,99,14,12,153,150,2,180,252,96,165,209,249,39,207,7,6,172,171,216,166,133,132,138,158,209,221,212,75,72,85,243,199,3,71,233,25,109,200,216,108,175,212,151,115,170,109,208,59,91,193,11,239,89,97,88,19,42,133,70,208,244,226,4,158,44,253,43,140,242,154,179,213,98,138,247,126,168,37,209,249,36,232,158,210,244,110,50,112,173,151,155,100,66,110,56,163,248,22,117,22,16,193,244,71,110,121,144,1,186,38,178,126,229,5,125,9,98,120,233,220,207,30,185,180,198,9,141,199,86,20,83,157,87,172,240,106,190,167,249,176,205,187,55,195,178,94,245,219,134,254,177,94,14,89,118,209,170,56,32,56,228,176,86,205,75,239,42,95,81,152,222,108,150,98,176,185,229,135,47,80,199,44,223,6,170,58,107,121,142,33,40,85,245,65,196,21,86,8,202,243,239,236,36,229,3,175,159,173,51,149,8,217,196,154,17,124,248,131,0,174,180,68,189,246,119,45,158,255,210,12,206,231,79,3,254,203,92,221,224,46,199,69,73,200,202,76,22,201,155,12,105,234,140,238,225,112,191,183,251,91,102,0,155,98,205,246,20,168,131,147,228,55,255,100,178,87,166,243,240,150,131,162,131,254,27,81,246,98,233,6,103,146,100,166,248,158,143,142,2,169,105,87,82,54,128,190,183,255,213,148,12,210,65,180,173,73,42,53,252,76,0,156,236,137,162,26,164,5,162,11,97,254,183,105,36,149,137,216,47,83,148,5,78,233,181,202,55,106,165,30,197,252,51,78,149,255,146,43,92,127,190,182,151,120,160,171,60,95,135,199,202,53,231,124,24,136,46,102,138,14,80,253,187,214,182,252,150,188,181,94,232,236,109,29,90,22,66,158,101,33,211,91,78,141,173,206,251,98,105,11,197,237,176,237,186,127,163,133,33,239,4,35,116,4,130,130,179,231,103,145,116,168,175,216,95,197,19,67,42,51,109,163,56,115,18,38,73,66,49,197,40,150,145,100,249,14,144,85,207,35,206,6,3,153,168,164,74,224,51,9,103,127,166,179,71,2,43,29,61,186,241,204,131,61,39,7,197,28,79,245,133,152,208,120,217,96,217,185,6,137,236,161,91,180,168,198,7,24,112,160,60,70,238,250,251,23,237,154,36,207,215,181,98,90,120,10,77,197,242,213,25,81,98,9,166,7,37,196,145,146,193,53,29,136,252,132,7,191,234,56,247,94,192,171,29,220,73,154,91,110,153,143,73,189,49,115,51,163,1,124,81,134,8,60,69,41,164,114,245,37,249,86,187,245,215,212,120,232,88,69,228,69,5,30,152,193,50,5,42,222,36,181,113,210,81,159,129,179,134,200,149,146,154,175,82,92,78,230,160,169,37,10,239,97,46,48,25,53,100,94,166,125,236,50,168,234,118,85,48,243,237,57,206,42,162,59,59,44,250,241,132,155,239,179,237,78,37,53,192,240,7,63,240,233,243,153,104,222,208,89,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,53,89,241,178,115,130,111,94,107,105,206,224,105,255,53,101,142,171,150,102,144,249,214,154,33,125,195,66,203,202,158,194,2,85,188,202,166,162,241,136,158,78,209,61,195,211,26,28,118,92,115,141,119,158,89,89,147,98,225,122,241,25,152,175,56,52,229,10,175,225,9,123,250,45,231,222,134,223,173,158,216,200,56,31,31,73,247,22,150,27,178,225,101,229,105,99,135,105,75,126,166,63,42,146,122,5,38,23,46,79,186,199,213,38,103,101,71,14,21,52,74,109,130,101,220,236,180,111,230,96,15,240,42,138,196,0,178,20,214,107,148,30,253,24,134,78,33,225,178,67,236,182,38,227,80,117,81,170,173,226,225,118,130,193,160,89,69,142,116,216,128,226,250,246,90,27,28,146,37,136,150,90,48,230,66,57,91,104,133,57,72,24,162,154,251,185,104,20,61,195,124,27,209,90,88,110,12,178,62,53,55,113,73,242,112,174,195,206,90,170,57,220,92,243,251,190,212,215,38,187,134,40,41,142,33,39,218,29,211,169,101,29,32,156,176,164,45,28,127,156,230,123,138,175,133,229,48,130,4,27,48,130,2,211,160,3,2,1,2,2,1,1,48,61,6,9,42,134,72,134,247,13,1,1,10,48,48,160,13,48,11,6,9,96,134,72,1,101,3,4,2,1,161,26,48,24,6,9,42,134,72,134,247,13,1,1,8,48,11,6,9,96,134,72,1,101,3,4,2,1,162,3,2,1,32,48,126,49,11,48,9,6,3,85,4,6,19,2,67,78,49,11,48,9,6,3,85,4,8,19,2,66,74,49,16,48,14,6,3,85,4,7,19,7,66,69,73,74,73,78,71,49,31,48,29,6,3,85,4,11,19,22,71,101,110,101,114,97,108,32,65,116,116,101,115,116,97,116,105,111,110,32,67,65,49,15,48,13,6,3,85,4,10,19,6,76,69,78,79,86,79,49,30,48,28,6,3,85,4,3,19,21,76,101,110,111,118,111,32,65,116,116,101,115,116,97,116,105,111,110,32,67,65,48,30,23,13,50,52,48,49,49,53,50,50,51,54,49,55,90,23,13,52,52,48,49,49,48,50,50,51,54,49,55,90,48,111,49,11,48,9,6,3,85,4,6,19,2,67,78,49,11,48,9,6,3,85,4,8,19,2,66,74,49,48,48,46,6,3,85,4,3,19,39,76,101,110,111,118,111,32,65,116,116,101,115,116,97,116,105,111,110,32,67,101,114,116,40,102,111,114,32,115,109,56,50,53,48,32,112,97,100,41,49,15,48,13,6,3,85,4,10,19,6,76,69,78,79,86,79,49,16,48,14,6,3,85,4,7,19,7,66,69,73,74,73,78,71,48,130,1,34,48,13,6,9,42,134,72,134,247,13,1,1,1,5,0,3,130,1,15,0,48,130,1,10,2,130,1,1,0,185,124,236,73,21,172,194,79,183,230,82,101,94,166,75,243,128,13,251,149,52,129,126,249,14,11,224,224,21,221,98,94,159,86,243,180,137,86,121,171,150,134,139,247,153,141,21,128,4,62,118,123,125,5,215,214,131,163,62,147,94,40,47,126,13,128,225,2,154,2,136,151,140,239,66,242,64,106,148,121,229,17,192,28,180,57,118,242,7,73,186,67,216,166,21,203,179,144,227,118,134,214,58,207,81,210,125,164,135,19,109,5,88,124,39,184,135,171,139,20,165,4,126,151,11,208,64,98,157,204,222,182,90,225,147,38,124,168,209,72,147,129,31,215,207,136,68,183,232,168,200,47,119,254,165,137,66,158,20,109,114,117,239,164,52,14,153,135,85,109,175,137,235,104,132,162,31,151,179,159,130,243,214,79,190,92,104,248,28,100,125,64,30,11,225,237,26,231,247,33,163,27,85,88,17,160,149,35,209,188,143,72,152,55,140,100,214,138,175,230,236,21,201,155,134,78,49,186,133,198,121,103,197,199,38,147,69,94,72,125,248,240,174,179,52,186,252,250,243,83,230,75,23,96,81,89,2,3,1,0,1,163,83,48,81,48,31,6,3,85,29,35,4,24,48,22,128,20,185,73,152,114,25,111,4,217,134,203,232,208,60,35,206,235,152,59,126,254,48,12,6,3,85,29,19,4,5,48,3,2,1,0,48,11,6,3,85,29,15,4,4,3,2,7,128,48,19,6,3,85,29,37,4,12,48,10,6,8,43,6,1,5,5,7,3,3,48,61,6,9,42,134,72,134,247,13,1,1,10,48,48,160,13,48,11,6,9,96,134,72,1,101,3,4,2,1,161,26,48,24,6,9,42,134,72,134,247,13,1,1,8,48,11,6,9,96,134,72,1,101,3,4,2,1,162,3,2,1,32,3,130,1,1,0,118,21,55,57,177,199,153,65,147,207,194,246,15,197,89,246,112,81,252,147,38,25,185,245,126,199,14,219,55,81,194,73,30,152,159,187,151,138,242,196,191,123,172,80,203,214,134,146,18,243,206,84,243,21,181,59,247,51,209,13,252,67,157,160,117,172,100,227,55,58,162,206,147,32,186,67,113,35,6,244,22,122,255,197,148,130,69,43,34,240,117,68,197,13,87,97,75,103,88,98,102,8,34,26,133,101,208,60,38,182,160,231,30,122,174,31,244,136,75,203,170,65,187,124,251,184,89,105,254,43,191,27,214,67,191,244,210,177,58,160,30,162,3,188,212,221,31,51,234,88,152,251,138,125,232,128,89,132,25,193,171,224,65,77,209,14,165,132,201,246,112,79,255,251,74,95,243,219,210,180,175,239,140,192,241,28,104,63,155,47,48,88,90,89,171,172,19,223,186,14,105,200,180,149,248,100,124,73,168,70,105,90,42,155,161,244,223,23,123,98,132,155,124,2,122,81,93,168,184,69,254,148,75,207,42,34,81,232,128,242,140,104,251,249,98,119,171,31,217,95,153,85,234,252,161,120,48,130,4,67,48,130,2,251,160,3,2,1,2,2,1,5,48,61,6,9,42,134,72,134,247,13,1,1,10,48,48,160,13,48,11,6,9,96,134,72,1,101,3,4,2,1,161,26,48,24,6,9,42,134,72,134,247,13,1,1,8,48,11,6,9,96,134,72,1,101,3,4,2,1,162,3,2,1,32,48,129,137,49,11,48,9,6,3,85,4,6,19,2,67,78,49,11,48,9,6,3,85,4,8,19,2,66,74,49,16,48,14,6,3,85,4,7,19,7,66,69,73,74,73,78,71,49,24,48,22,6,3,85,4,11,19,15,71,101,110,101,114,97,108,32,82,111,111,116,32,67,65,49,23,48,21,6,3,85,4,11,19,14,76,101,110,111,118,111,32,67,111,109,112,97,110,121,49,15,48,13,6,3,85,4,10,19,6,76,69,78,79,86,79,49,23,48,21,6,3,85,4,3,19,14,76,101,110,111,118,111,32,82,111,111,116,32,67,65,48,30,23,13,50,49,48,49,50,50,48,55,49,50,50,54,90,23,13,52,49,48,49,49,55,48,55,49,50,50,54,90,48,126,49,11,48,9,6,3,85,4,6,19,2,67,78,49,11,48,9,6,3,85,4,8,19,2,66,74,49,16,48,14,6,3,85,4,7,19,7,66,69,73,74,73,78,71,49,31,48,29,6,3,85,4,11,19,22,71,101,110,101,114,97,108,32,65,116,116,101,115,116,97,116,105,111,110,32,67,65,49,15,48,13,6,3,85,4,10,19,6,76,69,78,79,86,79,49,30,48,28,6,3,85,4,3,19,21,76,101,110,111,118,111,32,65,116,116,101,115,116,97,116,105,111,110,32,67,65,48,130,1,34,48,13,6,9,42,134,72,134,247,13,1,1,1,5,0,3,130,1,15,0,48,130,1,10,2,130,1,1,0,154,85,20,141,78,136,18,201,96,164,115,11,7,46,239,83,176,125,205,223,15,228,141,93,202,92,74,116,167,186,127,146,56,9,198,120,150,197,230,253,102,203,200,201,63,153,218,204,221,36,208,162,47,55,178,119,230,63,122,167,188,130,66,52,76,174,65,172,77,21,127,180,14,59,128,250,172,209,210,102,137,2,238,30,119,192,238,43,85,193,158,220,173,18,0,217,89,60,122,59,3,146,2,109,47,129,165,89,235,88,219,48,158,68,53,12,54,20,65,204,65,28,60,21,129,193,57,138,231,72,51,103,23,108,213,28,176,30,105,103,121,11,10,43,234,241,67,10,240,80,227,190,56,177,123,209,172,205,178,191,48,227,31,103,18,193,109,42,143,220,65,221,130,237,188,41,57,109,91,141,130,9,74,75,127,202,116,139,140,114,113,211,233,141,222,236,14,58,99,46,51,28,197,231,135,222,145,88,137,138,15,48,58,104,23,246,104,209,209,255,205,250,8,164,98,10,12,215,231,171,196,5,241,33,79,63,233,109,51,23,32,128,119,56,178,113,201,181,221,229,220,15,34,193,238,45,2,3,1,0,1,163,96,48,94,48,31,6,3,85,29,35,4,24,48,22,128,20,124,173,175,47,24,216,210,14,174,208,143,197,4,144,4,10,18,123,13,141,48,29,6,3,85,29,14,4,22,4,20,185,73,152,114,25,111,4,217,134,203,232,208,60,35,206,235,152,59,126,254,48,15,6,3,85,29,19,4,8,48,6,1,1,255,2,1,0,48,11,6,3,85,29,15,4,4,3,2,2,4,48,61,6,9,42,134,72,134,247,13,1,1,10,48,48,160,13,48,11,6,9,96,134,72,1,101,3,4,2,1,161,26,48,24,6,9,42,134,72,134,247,13,1,1,8,48,11,6,9,96,134,72,1,101,3,4,2,1,162,3,2,1,32,3,130,1,1,0,169,21,221,181,204,203,126,198,101,31,75,141,82,204,69,234,179,96,37,113,61,90,6,250,93,208,41,153,174,194,91,43,202,77,37,178,29,146,200,192,181,88,180,140,69,154,225,192,247,116,83,181,117,13,223,47,124,91,116,13,24,89,255,48,45,212,191,199,171,40,13,185,102,150,33,146,27,100,105,95,82,141,222,52,169,41,50,129,49,124,60,25,24,32,235,112,61,66,111,236,165,40,166,89,135,214,27,67,90,190,155,218,33,88,0,40,25,166,43,180,219,205,224,113,120,58,206,74,110,155,247,147,107,106,19,47,167,155,252,194,225,185,50,242,166,243,154,245,9,198,28,157,92,2,250,121,9,137,236,136,221,242,149,253,72,221,87,20,55,77,27,249,77,161,107,72,190,94,203,192,75,150,108,150,61,248,48,122,49,3,216,29,39,57,29,0,129,18,141,155,82,185,12,158,58,63,154,168,81,68,124,152,98,146,183,26,249,159,198,156,122,159,111,225,26,210,187,50,146,87,124,155,100,111,18,216,132,246,34,179,159,133,195,11,201,123,200,182,55,244,16,32,137,247,127,191,48,130,4,43,48,130,2,227,160,3,2,1,2,2,1,1,48,61,6,9,42,134,72,134,247,13,1,1,10,48,48,160,13,48,11,6,9,96,134,72,1,101,3,4,2,1,161,26,48,24,6,9,42,134,72,134,247,13,1,1,8,48,11,6,9,96,134,72,1,101,3,4,2,1,162,3,2,1,32,48,129,137,49,11,48,9,6,3,85,4,6,19,2,67,78,49,11,48,9,6,3,85,4,8,19,2,66,74,49,16,48,14,6,3,85,4,7,19,7,66,69,73,74,73,78,71,49,24,48,22,6,3,85,4,11,19,15,71,101,110,101,114,97,108,32,82,111,111,116,32,67,65,49,23,48,21,6,3,85,4,11,19,14,76,101,110,111,118,111,32,67,111,109,112,97,110,121,49,15,48,13,6,3,85,4,10,19,6,76,69,78,79,86,79,49,23,48,21,6,3,85,4,3,19,14,76,101,110,111,118,111,32,82,111,111,116,32,67,65,48,30,23,13,50,49,48,49,50,50,48,55,49,49,49,56,90,23,13,52,49,48,49,49,55,48,55,49,49,49,56,90,48,129,137,49,11,48,9,6,3,85,4,6,19,2,67,78,49,11,48,9,6,3,85,4,8,19,2,66,74,49,16,48,14,6,3,85,4,7,19,7,66,69,73,74,73,78,71,49,24,48,22,6,3,85,4,11,19,15,71,101,110,101,114,97,108,32,82,111,111,116,32,67,65,49,23,48,21,6,3,85,4,11,19,14,76,101,110,111,118,111,32,67,111,109,112,97,110,121,49,15,48,13,6,3,85,4,10,19,6,76,69,78,79,86,79,49,23,48,21,6,3,85,4,3,19,14,76,101,110,111,118,111,32,82,111,111,116,32,67,65,48,130,1,34,48,13,6,9,42,134,72,134,247,13,1,1,1,5,0,3,130,1,15,0,48,130,1,10,2,130,1,1,0,190,15,183,122,148,241,71,222,121,64,141,106,22,113,81,241,251,238,205,20,135,176,192,226,244,155,180,154,133,171,80,4,95,172,146,184,124,59,91,141,245,2,78,129,184,255,219,104,68,219,135,115,20,82,57,21,108,167,25,140,34,120,241,39,183,7,51,138,103,52,26,198,64,114,35,27,3,200,209,165,24,8,118,42,173,39,84,211,130,81,206,2,5,231,110,46,168,86,103,17,251,136,1,250,32,221,145,121,21,237,89,169,36,34,37,175,51,245,181,248,181,1,189,55,5,155,105,214,132,57,51,208,94,85,232,222,237,197,43,182,150,44,78,88,225,121,25,228,30,131,56,37,56,143,23,31,150,217,6,221,28,3,153,115,0,66,171,76,130,208,39,121,221,255,19,63,88,197,254,3,55,88,112,88,115,67,42,95,192,196,224,246,60,103,116,199,205,37,60,220,214,37,156,247,0,189,181,168,158,1,213,84,189,34,146,67,236,36,201,6,226,113,75,172,177,50,5,159,38,72,192,31,58,127,205,109,244,163,193,71,217,130,36,162,44,126,124,194,176,13,40,116,99,196,0,129,2,3,1,0,1,163,60,48,58,48,29,6,3,85,29,14,4,22,4,20,124,173,175,47,24,216,210,14,174,208,143,197,4,144,4,10,18,123,13,141,48,12,6,3,85,29,19,4,5,48,3,1,1,255,48,11,6,3,85,29,15,4,4,3,2,1,6,48,61,6,9,42,134,72,134,247,13,1,1,10,48,48,160,13,48,11,6,9,96,134,72,1,101,3,4,2,1,161,26,48,24,6,9,42,134,72,134,247,13,1,1,8,48,11,6,9,96,134,72,1,101,3,4,2,1,162,3,2,1,32,3,130,1,1,0,97,180,118,189,214,87,44,71,104,213,166,124,56,146,245,32,10,103,124,129,77,232,151,37,27,2,248,67,198,218,220,33,26,170,167,205,200,130,147,14,127,135,29,93,147,42,169,99,85,243,117,226,168,102,110,19,82,97,38,159,116,239,185,140,181,225,51,22,186,174,238,213,36,207,81,253,189,220,223,218,15,36,43,104,239,163,121,219,19,152,57,52,176,93,205,205,152,185,226,28,89,207,105,21,81,209,195,228,131,210,84,4,197,207,244,64,67,253,102,224,147,29,87,160,253,57,180,208,237,207,82,171,54,171,171,84,153,69,185,37,177,68,122,105,144,105,102,78,180,112,236,231,72,190,16,82,74,63,5,0,166,235,144,194,171,232,84,95,127,7,203,174,59,128,143,222,62,23,35,65,146,220,116,93,111,73,204,5,190,26,42,53,183,129,71,23,200,125,8,58,71,1,48,199,86,237,155,158,249,103,199,216,59,56,216,13,147,24,167,108,17,30,156,226,50,116,103,82,176,166,128,0,92,111,15,107,49,191,122,25,20,24,84,151,246,228,26,69,74,169,127,187,88,45,242,213,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255,255};
            auto *buf=IOBufferMemoryDescriptor::inTaskWithPhysicalMask(kernel_task,static_cast<IOOptionBits>(kIODirectionInOut)|static_cast<IOOptionBits>(kIOMemoryPhysicallyContiguous),12288,0xfffffff000ULL);
            if(buf && buf->prepare()==kIOReturnSuccess){
                uint8_t *meta=(uint8_t*)buf->getBytesNoCopy();
                const uint64_t pa=buf->getPhysicalSegment(0,nullptr);
                uint8_t *bounce=(uint8_t*)IOMalloc(65536);
                if(pa && meta && bounce && !y700_mdt_metadata(&image261,motRead261,vp,meta,8380) && !memcmp(meta,expected,8380)){
                    cacheRange(meta,8380,1);
                    __atomic_store_n(&mot262::activeMotion,1u,__ATOMIC_RELEASE);
                    if(!__atomic_load_n(&mot262::stopMotion,__ATOMIC_ACQUIRE))
                        mot262::result262=mot262::setup262(vp,image261,motRead261,pa,bounce);
                    __atomic_store_n(&mot262::activeMotion,0u,__ATOMIC_RELEASE);
                }else rc=-26;
                if(bounce)IOFree(bounce,65536);
                buf->complete();
            }else rc=-27;
            if(buf)buf->release();
            }
            vnode_close(vp,FREAD,ctx);
            break;
        }
        IOSleep(1000);
    }
    __atomic_store_n(&state261,rc,__ATOMIC_RELEASE);
    thread_terminate(current_thread());
}

}

static void survey260(uintptr_t va,uint32_t *out){
    out[0]=rd32(va,4);
    if(out[0]!=0x0c0330dbu)return;
    for(unsigned s=8;s<136;s+=16){
        const uint32_t first=rd32(va,s),second=rd32(va,s+4);
        if(!(first&65535))break;
        const unsigned headers=144+(first>>16),data=144+(second&65535),count=second>>16;
        if((headers&3)||count>(0x20000-headers)/24)return;
        for(unsigned j=0;j<count;++j){
            const unsigned ent=headers+24*j;
            const uint32_t name=rd32(va,ent);
            if(name==0x636f646c && (first&65535)==4){
                const unsigned suffix=rd32(va,ent+4),base=rd32(va,ent+16);
                if((base&0xffff000fu)==0x40000u){
                    if(suffix==0x3031)ldo272=base;
                    if(suffix==0x38)io272=base;
                }
            }
            if((name!=0x2e78636cu && name!=0x2e786d6cu)||rd32(va,ent+4)!=0x6c766cu)continue;
            const uint32_t aux=rd32(va,ent+20);
            const unsigned at=data+(aux>>16),len=aux&65535;
            if((at&1)||at>=0x20000||len>0x20000-at||len>32||(len&1))return;
            const unsigned i=name==0x2e78636cu?1:4;
            out[i]=rd32(va,ent+16);
            for(unsigned k=0;k<len;k+=2){
                const unsigned off=at+k;
                const unsigned level=(rd32(va,off&~3u)>>((off&2)*8))&65535;
                if(level>=0x180){out[i+1]=k/2;out[i+2]=level;break;}
            }
        }
    }
}
static void survey259(uintptr_t va,uint32_t *out){
    constexpr uint32_t toc=0x1ff000;
    out[0]=rd32(va,toc);
    if(out[0]!=0x434f5424u)return;
    const uint32_t count=rd32(va,toc+8);
    out[1]=count;
    if(count>(4096-32)/48)return;
    for(uint32_t i=0;i<count;i++){
        const uint32_t e=toc+32+48*i,hosts=rd32(va,e+12);
        const bool global=hosts==0xfffefffeu;
        if(!global && hosts!=0x30000u && hosts!=3u)continue;
        const uint32_t base=rd32(va,e),len=rd32(va,e+4);
        if((base&3u)||base>=toc||len<32||len>toc-base)continue;
        if(!global){out[2]=base;out[3]=len;}
        if(rd32(va,base)!=0x54525024u || rd32(va,base+8)!=len)continue;
        const uint32_t end=rd32(va,base+12);
        if(end<32||end>len)continue;
        if(!global)out[4]=end;
        for(uint32_t pos=32,j=0;j<512 && pos<=end && end-pos>=16;++j){
            const uint32_t ent=base+pos,tag=rd32(va,ent),size=rd32(va,ent+4),pad=rd32(va,ent+8);
            const uint32_t hdr=16+(pad>>16),id=tag>>16;
            if((tag&65535)!=0xa5a5 || (hdr&3) || (size&3) || hdr>end-pos || size>end-pos-hdr || (pad&65535)>size)break;
            const uint32_t bytes=size-(pad&65535),data=ent+hdr;
            if(global && id==137 && bytes>=48){out[8]=rd32(va,data+4);out[9]=rd32(va,data+44);}
            if(!global){
                ++out[5];
                if(id==481 && bytes>=20){out[6]=rd32(va,data);out[10]=rd32(va,data+12);}
                if(id==430 && bytes>=20)out[7]=rd32(va,data);
                if(id>=478 && id<=480)out[11]|=1u<<(id-478);
            }
            pos+=hdr+size;
        }
    }
}
struct TouchCtx {
    Region slider255;
    uint64_t next255=0, changed255=0;
    Region gccLow, gccVote, gccHaltCore, gccHaltS0, tlmmIrq, tlmmSpi, wrapper, se, smmu;
    uint32_t haltSnap[5] = {};
    IOBufferMemoryDescriptor *dmaMem = nullptr;
    uint64_t dmaPhys = 0;
    struct geni_spi spi = {};
    struct nvt_chip chip = {};
    struct nvt_bus bus = {};
    uint8_t *scratch = nullptr;
    uint8_t *rxbuf = nullptr;
    uint64_t levelHz[8] = {};
    uint16_t absX = 1600, absY = 2560;
    uint8_t lastPt[6] = {};
};

int nvtBusXfer(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len) {
    auto *tc = static_cast<TouchCtx *>(ctx);
    return geni_spi_transfer(&tc->spi, tx, rx, len, 0);
}
void nvtBusDelayMs(void *, unsigned ms) {
    IOSleep(ms);
}

bool initHardware(TouchCtx &tc) {
    y700_touch_stage = 1;
    if (!mapRegion(kGccBase, 0x1000, tc.gccLow) ||
        !mapRegion(kGccBase + (kGccVoteReg & ~0xfffu), 0x1000, tc.gccVote) ||
        !mapRegion(kGccBase + (kHaltCore & ~0xfffu), 0x1000, tc.gccHaltCore) ||
        !mapRegion(kGccBase + (kHaltMAhb & ~0xfffu), 0x1000, tc.gccHaltS0) ||
        !mapRegion(kTlmmSouthBase + kGpioIrq * kGpioStride, 0x1000, tc.tlmmIrq) ||
        !mapRegion(kTlmmSouthBase + kGpioSpi0 * kGpioStride, 4 * kGpioStride, tc.tlmmSpi) ||
        !mapRegion(kQupWrapperBase, 0x1000, tc.wrapper) ||
        !mapRegion(kSeBase, kSeSize, tc.se)) {
        y700_touch_err = -12;
        return false;
    }

    // 1. Vote GPLL0 on, then enable QUPv3 wrapper 2 + SE0 clocks (HWCG-aware for AHB branches)
    y700_touch_stage = 2;
    wr32(tc.gccVote.va, kGccGpll0Vote & 0xfffu, rd32(tc.gccVote.va, kGccGpll0Vote & 0xfffu) | 1u);
    for (unsigned i = 0; i < 10000 && !(rd32(tc.gccLow.va, kGccGpll0Mode) & (1u << 31)); ++i) IODelay(10);
    wr32(tc.gccVote.va, kGccVoteReg & 0xfffu, rd32(tc.gccVote.va, kGccVoteReg & 0xfffu) | kVoteAll);
    auto running = [](uint32_t cbcr) { return !(cbcr & kCbcrClkOff) || (cbcr & 2u); };
    bool clkOk = false;
    for (unsigned i = 0; i < 2000 && !clkOk; ++i) {
        tc.haltSnap[0] = rd32(tc.gccHaltCore.va, kHaltCore & 0xfffu);
        tc.haltSnap[1] = rd32(tc.gccHaltCore.va, kHaltCore2x & 0xfffu);
        tc.haltSnap[2] = rd32(tc.gccHaltS0.va, kHaltMAhb & 0xfffu);
        tc.haltSnap[3] = rd32(tc.gccHaltS0.va, kHaltSAhb & 0xfffu);
        tc.haltSnap[4] = rd32(tc.gccHaltS0.va, kHaltS0 & 0xfffu);
        clkOk = !(tc.haltSnap[0] & kCbcrClkOff) && !(tc.haltSnap[1] & kCbcrClkOff) &&
                running(tc.haltSnap[2]) && running(tc.haltSnap[3]) &&
                !(tc.haltSnap[4] & kCbcrClkOff);
        if (!clkOk) IODelay(10);
    }
    if (!clkOk) {
        y700_touch_err = -110;
        return false;
    }

    // Read DFS levels on S0 RCG
    uint32_t rcgOff = kS0Rcg & 0xfffu;
    for (unsigned l = 0; l < 8; ++l) {
        uint32_t cfg = rd32(tc.gccHaltS0.va, rcgOff + 0x1cu + 4u * l);
        uint32_t m   = rd32(tc.gccHaltS0.va, rcgOff + 0x5cu + 4u * l);
        uint32_t n   = rd32(tc.gccHaltS0.va, rcgOff + 0x9cu + 4u * l);
        tc.levelHz[l] = dfsLevelHz(cfg, m, n);
    }

    // 2. Configure TLMM GPIO 40..43 (qup14, 6mA) and GPIO 39 (IRQ input)
    y700_touch_stage = 3;
    uint32_t spiCfg = ((kFuncQup14 & 15u) << 2) | ((kDrive6mA & 7u) << 6);
    for (unsigned i = 0; i < 4; ++i) {
        wr32(tc.tlmmSpi.va, i * kGpioStride, spiCfg);
    }
    // GPIO 39: func 0, input, pull-up (bits 1:0 = 3)
    wr32(tc.tlmmIrq.va, 0, 3u);

    // 3. Init GENI SPI (auto-select DMA if FIFO disabled)
    y700_touch_stage = 4;
    tc.spi.se      = { reinterpret_cast<void *>(tc.se.va), ioRd, ioWr, ioDelayUs };
    tc.spi.wrapper = { reinterpret_cast<void *>(tc.wrapper.va), ioRd, ioWr, ioDelayUs };
    tc.spi.poll_only = 1;
    tc.spi.poll_limit = 500000;
    int r = geni_spi_read_info(&tc.spi);
    if (r) { y700_touch_err = r; return false; }

    if (tc.spi.info.fifo_disabled) {
        y700_touch_stage = 5;
        tc.dmaMem = IOBufferMemoryDescriptor::inTaskWithPhysicalMask(
            kernel_task,
            static_cast<IOOptionBits>(kIODirectionInOut) | static_cast<IOOptionBits>(kIOMemoryPhysicallyContiguous),
            2 * kDmaBytes, 0xfffffff000ULL);
        if (!tc.dmaMem || tc.dmaMem->prepare() != kIOReturnSuccess) { y700_touch_err = -12; return false; }
        addr64_t segLen = 0;
        tc.dmaPhys = tc.dmaMem->getPhysicalSegment(0, &segLen);
        uint8_t *virt = static_cast<uint8_t *>(tc.dmaMem->getBytesNoCopy());
        if (!virt || !tc.dmaPhys || segLen < 2 * kDmaBytes) { y700_touch_err = -14; return false; }
        memset(virt, 0, 2 * kDmaBytes);
        cacheRange(virt, 2 * kDmaBytes, 1);
        if (!mapRegion(kAppsSmmuBase, kAppsSmmuSize, tc.smmu)) { y700_touch_err = -12; return false; }
        struct smmu_io sio = { reinterpret_cast<void *>(tc.smmu.va), smmuRd, smmuWr };
        struct smmu_plan plan = smmu_plan_bypass(&sio, kQupSmmuSid, tc.dmaPhys, 2 * kDmaBytes);
        if (plan.error || smmu_configure_bypass(&sio, &plan, kQupSmmuSid) != nullptr) { y700_touch_err = -5; return false; }
        tc.spi.use_dma = 1;
        tc.spi.dma = { nullptr, dmaClean, dmaCleanInval, dmaInval, virt, virt + kDmaBytes, tc.dmaPhys, tc.dmaPhys + kDmaBytes, kDmaBytes };
    }

    y700_touch_stage = 6;
    r = geni_spi_init(&tc.spi);
    if (r) { y700_touch_err = r; return false; }

    // Choose best DFS level >= targetHz (fallback to highest available, or 19.2 MHz)
    unsigned bestL = 0;
    uint64_t bestHz = 0;
    for (unsigned l = 0; l < 8; ++l) {
        if (tc.levelHz[l] == 0) continue;
        if (tc.levelHz[l] >= kSpiTargetHz && (bestHz < kSpiTargetHz || tc.levelHz[l] < bestHz)) {
            bestL = l; bestHz = tc.levelHz[l];
        } else if (bestHz < kSpiTargetHz && tc.levelHz[l] > bestHz) {
            bestL = l; bestHz = tc.levelHz[l];
        }
    }
    if (bestHz == 0) { bestL = 0; bestHz = 19200000ULL; }
    r = geni_spi_set_clock(&tc.spi, kSpiTargetHz, static_cast<unsigned>(bestHz), bestL);
    if (r) { y700_touch_err = r; return false; }
    r = geni_spi_setup(&tc.spi, 0, 0);
    if (r) { y700_touch_err = r; return false; }
    return true;
}


static int write3(struct nvt_chip *c, uint32_t addr, uint32_t v) {
    uint8_t b[3] = { static_cast<uint8_t>(v), static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v >> 16) };
    return nvt_write(c, addr, b, 3);
}
static int write4(struct nvt_chip *c, uint32_t addr, uint32_t v) {
    uint8_t b[4] = { static_cast<uint8_t>(v), static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v >> 16), static_cast<uint8_t>(v >> 24) };
    return nvt_write(c, addr, b, 4);
}
static int downloadNt36523Firmware(struct nvt_chip *c, const struct nvt_fw *fw) {
    const struct nvt_map *m = c->map;
    int r = 0;
    for (unsigned attempt = 0; attempt < 3; ++attempt) {
        c->dl_attempt = attempt + 1;
        // Stage 1: bootloader reset
        c->dl_stage = 1;
        r = nvt_write_byte(c, c->swrst_sif, 0x69u);
        if (r) { c->dl_rc = r; continue; }
        IOSleep(5);

        // Stage 2: set BLD HW CRC banks
        c->dl_stage = 2;
        if ((r = write3(c, m->ilm_des, fw->part[0].sram_addr)) ||
            (r = write3(c, m->ilm_length, fw->part[0].size)) ||
            (r = write4(c, m->g_ilm_checksum, fw->part[0].crc)) ||
            (r = write3(c, m->dlm_des, fw->part[1].sram_addr)) ||
            (r = write3(c, m->dlm_length, fw->part[1].size)) ||
            (r = write4(c, m->g_dlm_checksum, fw->part[1].crc))) {
            c->dl_rc = r; continue;
        }

        // Stage 3: NT36523 TX auto copy mode (0x69, NOT 0x56!)
        if (fw->cascade_2nd_header) {
            c->dl_stage = 3;
            r = nvt_write_byte(c, m->tx_auto_copy_en, 0x69u);
            if (r) { c->dl_rc = r; continue; }
        }

        // Stage 4: write all firmware partitions to SRAM
        c->dl_stage = 4;
        for (unsigned i = 0; i < fw->count; ++i) {
            const struct nvt_fw_partition *part = &fw->part[i];
            if (!part->size) continue;
            uint32_t rem = part->size + 1;
            if (static_cast<uint64_t>(part->bin_addr) + rem > fw->size) rem = part->size;
            uint32_t sram = part->sram_addr, bin = part->bin_addr;
            while (rem > 0) {
                uint32_t chunk = rem < NVT_TRANSFER_LEN ? rem : NVT_TRANSFER_LEN;
                r = nvt_write(c, sram, fw->data + bin, chunk);
                if (r) break;
                sram += chunk; bin += chunk; rem -= chunk;
            }
            if (r) break;
        }
        if (r) { c->dl_rc = r; continue; }

        // Stage 5: NT36523 wait SPI_DMA_TX_INFO (0x3F7F1) == 0x00
        if (fw->cascade_2nd_header) {
            c->dl_stage = 5;
            r = NVT_ERR_TIMEOUT;
            for (unsigned i = 0; i < 200; ++i) {
                uint8_t st = 0xff;
                int rr = nvt_read(c, m->spi_dma_tx_info, &st, 1);
                if (rr) { r = rr; break; }
                c->dl_wait_value = st;
                if (st == 0x00) { r = 0; break; }
                IOSleep(1);
            }
            if (r) { c->dl_rc = r; continue; }
        }

        // Stage 6: BLD CRC enable (0x3F30E |= 0x80) + FW CRC enable (0x2FE60=0, 0x2FE50=0xAE)
        c->dl_stage = 6;
        uint8_t bldEn = 0;
        r = nvt_read(c, 0x3F30Eu, &bldEn, 1);
        if (!r) r = nvt_write_byte(c, 0x3F30Eu, bldEn | 0x80u);
        if (!r) r = nvt_write_byte(c, m->event_buf + 0x60u, 0x00u);
        if (!r) r = nvt_write_byte(c, m->event_buf + 0x50u, 0xAEu);
        if (r) { c->dl_rc = r; continue; }

        // Stage 7: Boot Ready
        c->dl_stage = 7;
        r = nvt_write_byte(c, m->boot_rdy, 1u);
        if (r) { c->dl_rc = r; continue; }
        IOSleep(5);

        // Stage 8: check reset state (0xA0..0xAF)
        c->dl_stage = 8;
        r = NVT_ERR_TIMEOUT;
        for (unsigned i = 0; i < 50; ++i) {
            uint8_t b[5] = {0};
            int rr = nvt_read(c, m->event_buf + 0x60u, b, 5);
            if (rr) { r = rr; break; }
            memcpy(c->dl_reset_state, b, 5);
            if (b[0] >= 0xA0u && b[0] <= 0xAFu) { r = 0; break; }
            IOSleep(10);
        }
        if (r) { c->dl_rc = r; continue; }

        c->dl_stage = 0;
        c->dl_rc = 0;
        return 0;
    }
    return r ? r : NVT_ERR_TIMEOUT;
}

bool initNt36523(TouchCtx &tc) {
    y700_touch_stage = 7;
    if (!tc.scratch) tc.scratch = static_cast<uint8_t *>(IOMalloc(NVT_TRANSFER_LEN + 16));
    if (!tc.rxbuf) tc.rxbuf   = static_cast<uint8_t *>(IOMalloc(NVT_READ_MAX + 16));
    if (!tc.scratch || !tc.rxbuf) { y700_touch_err = -12; return false; }

    tc.bus = { &tc, nvtBusXfer, nvtBusDelayMs };
    memset(&tc.chip, 0, sizeof(tc.chip));
    tc.chip.bus           = &tc.bus;
    tc.chip.scratch       = tc.scratch;
    tc.chip.rxbuf         = tc.rxbuf;
    tc.chip.map           = &kNt36523Map;
    tc.chip.chip_ver_trim = 0x3F004u;
    tc.chip.swrst_sif     = 0x3F0FEu;
    tc.chip.hw_crc_len    = 2;
    tc.chip.reset_retries = 30;

    // Engine reset + identify NT36523
    int r = nvt_write_byte(&tc.chip, 0x7FFF80u, 0x5Au);
    if (r) { y700_touch_err = r; return false; }
    IOSleep(15);

    bool matched = false;
    for (unsigned retry = 0; retry < 5 && !matched; ++retry) {
        nvt_write_byte(&tc.chip, tc.chip.swrst_sif, 0x69u);
        IOSleep(5);
        uint8_t zeros[6] = {0};
        nvt_write(&tc.chip, tc.chip.chip_ver_trim, zeros, 6);
        uint8_t id[6] = {0};
        r = nvt_read(&tc.chip, tc.chip.chip_ver_trim, id, 6);
        if (r == 0) {
            memcpy(tc.chip.id, id, 6);
            if (id[3] == 0x23 && id[4] == 0x65 && id[5] == 0x03) matched = true;
        }
        if (!matched) IOSleep(10);
    }
    kprintf("[y700-touch] id=%02x %02x %02x %02x %02x %02x matched=%d\n",
        tc.chip.id[0], tc.chip.id[1], tc.chip.id[2], tc.chip.id[3], tc.chip.id[4], tc.chip.id[5], matched ? 1 : 0);
    if (!matched) { y700_touch_err = -19; return false; }

    // Parse and host-download novatek_ts_fw.bin
    y700_touch_stage = 8;
    struct nvt_fw fw = {};
    r = nvt_fw_parse(&fw, y700_nvt_fw_data, y700_nvt_fw_size);
    if (r) { y700_touch_err = r; return false; }
    // NT36523 hw_crc=2 uses the golden ILM/DLM CRCs stored directly in header bytes 0x18 and 0x1C
    fw.part[0].crc = static_cast<uint32_t>(y700_nvt_fw_data[0x18]) |
                     (static_cast<uint32_t>(y700_nvt_fw_data[0x19]) << 8) |
                     (static_cast<uint32_t>(y700_nvt_fw_data[0x1a]) << 16) |
                     (static_cast<uint32_t>(y700_nvt_fw_data[0x1b]) << 24);
    fw.part[1].crc = static_cast<uint32_t>(y700_nvt_fw_data[0x1c]) |
                     (static_cast<uint32_t>(y700_nvt_fw_data[0x1d]) << 8) |
                     (static_cast<uint32_t>(y700_nvt_fw_data[0x1e]) << 16) |
                     (static_cast<uint32_t>(y700_nvt_fw_data[0x1f]) << 24);

    y700_touch_stage = 9;
    r = downloadNt36523Firmware(&tc.chip, &fw);
    kprintf("[y700-touch] dl=%d stage=%u att=%u rc=%d\n", r, tc.chip.dl_stage, tc.chip.dl_attempt, tc.chip.dl_rc);
    if (r) { y700_touch_err = r; return false; }

    // Read fw_info (resolution)
    y700_touch_stage = 10;
    struct nvt_fw_info info = {};
    if (nvt_get_fw_info(&tc.chip, &info) == 0 && info.abs_x_max > 100 && info.abs_y_max > 100) {
        tc.absX = info.abs_x_max;
        tc.absY = info.abs_y_max;
    }
    kprintf("[y700-touch] fw=0x%02x res=%ux%u\n", info.fw_ver, tc.absX, tc.absY);
    y700_touch_stage = 11;
    return true;
}

// Coalesce only moves, tracking absolute deadlines to avoid drift on 8/9 ms samples.
struct MovePacer {
    uint64_t due=0;
    bool admit(uint64_t now,uint64_t hz) {
        const uint64_t interval=hz/120, slack=hz/500;
        if(due && now+slack<due)return false;
        due=(!due || now>due+interval/2 ? now : due)+interval;
        return true;
    }
};
void publishContacts(unsigned count, const int *ids, const int *xs, const int *ys) {
    // Record the start of each continuous contact in the physical timer domain.
    uint64_t stamp135;
    __asm__ volatile("mrs %0, cntpct_el0":"=r"(stamp135));
    if (!count) __atomic_store_n(&yDrag135[0],0ull,__ATOMIC_RELEASE);
    else if (!__atomic_load_n(&yDrag135[0],__ATOMIC_RELAXED))
        __atomic_store_n(&yDrag135[0],stamp135,__ATOMIC_RELEASE);
    uint32_t seq = native_touch_seq;
    native_touch_seq = seq + 1;
    __asm__ volatile("dmb ishst" ::: "memory");
    native_touch_count = count;
    for (unsigned i = 0; i < count && i < 10; ++i) {
        native_touch_ids[i] = ids[i];
        native_touch_xs[i]  = xs[i];
        native_touch_ys[i]  = ys[i];
    }
    __asm__ volatile("dmb ishst" ::: "memory");
    native_touch_seq = seq + 2;
    void (*sink)(void *) = __atomic_load_n(&gTouchSink, __ATOMIC_ACQUIRE);
    if (sink) sink(gTouchSinkCtx);
}

static void drawHud(TouchCtx &tc, int lastX, int lastY, unsigned cnt, uint32_t pin) {
    static unsigned cpufreqTick = 0;
    ++cpufreqTick;
    if ((cpufreqTick % 5u) == 1u && &sheng_cpufreq_poll) sheng_cpufreq_poll();
    if (&y700_cpufreq_set_tier && cnt > 0) {
        y700_cpufreq_set_tier(3);
    }

    static int hudEnabled = -1;
    if (hudEnabled < 0) { unsigned v = 0; PE_parse_boot_argn("y700-hud", &v, sizeof v); hudEnabled = v ? 1 : 0; }
    if (!hudEnabled) return;
    char buf[120];
    snprintf(buf, sizeof(buf),
        "T s=%u p=%u fr=%u pt=%02x%02x%02x%02x c=%u %d,%d h=%u hr=%d/%d",
        y700_touch_stage, pin, y700_touch_frames,
        tc.lastPt[0], tc.lastPt[1], tc.lastPt[2], tc.lastPt[3],
        cnt, lastX, lastY, native_touch_hid_reports,
        native_hid_input_results[3], native_hid_input_results[4]);
    boot_progress_hud_row(0, buf);
    char gbuf[120];
    snprintf(gbuf, sizeof(gbuf), "G0 st=%u %.95s", native_gpu_step, native_gpu_rows[21][0] ? native_gpu_rows[21] : native_gpu_rows[0]);
    boot_progress_hud_row(1, gbuf);
    snprintf(gbuf, sizeof(gbuf), "G1 ADDON=%d/%d SW ok=%u rej=%u r=%u",
        native_gpu_addon_written, native_gpu_addon_files,
        native_legacy_swap_accepted_count, native_legacy_swap_rejected_count, native_legacy_rej_reason);
    boot_progress_hud_row(2, gbuf);
    snprintf(gbuf, sizeof(gbuf), "G2 MK %x %x %x %x %x %x %x %x",
        native_adreno_metal_marks[0], native_adreno_metal_marks[1], native_adreno_metal_marks[2], native_adreno_metal_marks[3],
        native_adreno_metal_marks[4], native_adreno_metal_marks[5], native_adreno_metal_marks[6], native_adreno_metal_marks[7]);
    boot_progress_hud_row(3, gbuf);
    snprintf(gbuf, sizeof(gbuf), "G3 ABI c=%u sel=%u st=%x bo=%u/%u vm=%u/%u/%x op=%.12s",
        native_adreno_metal_diag.calls, native_adreno_metal_diag.last_selector, native_adreno_metal_diag.last_status,
        native_adreno_bo_memory[4], native_adreno_bo_memory[5],
        native_adreno_view_diag[0], native_adreno_view_diag[3], native_adreno_view_diag[4],
        native_adreno_metal_diag.opener[0]);
    boot_progress_hud_row(4, gbuf);
    const char *r2 = native_adreno_metal_diag.report2[0] ? native_adreno_metal_diag.report2 :
                     (native_adreno_metal_diag.report[0] ? native_adreno_metal_diag.report :
                     (native_adreno_client_text[0].text[0] ? native_adreno_client_text[0].text : "(no report)"));
    snprintf(gbuf, sizeof(gbuf), "G4 RPT %.63s", r2);
    boot_progress_hud_row(5, gbuf);
    snprintf(gbuf, sizeof(gbuf), "G5 %.105s", native_gpu_rows[25][0] ? native_gpu_rows[25] : native_gpu_rows[28]);
    boot_progress_hud_row(6, gbuf);
    uint64_t frq = 19200000; __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(frq));
    if (!frq) frq = 19200000;
    uint64_t cn = native_legacy_copy_n;
    uint64_t last_ms = (native_legacy_copy_last * 1000ULL) / frq;
    uint64_t max_ms = (native_legacy_copy_max * 1000ULL) / frq;
    uint64_t avg_ms = cn ? ((native_legacy_copy_sum / cn) * 1000ULL) / frq : 0;
    const volatile uint32_t *f = &native_legacy_formats ? native_legacy_formats : nullptr;
    snprintf(gbuf, sizeof(gbuf), "P0 copy=%llums avg=%llums max=%llums n=%llu fmt=%u/%u/%u cpu=%u/%u",
        (unsigned long long)last_ms, (unsigned long long)avg_ms, (unsigned long long)max_ms, (unsigned long long)cn,
        f ? f[0] : 0, f ? f[1] : 0, f ? f[2] : 0, f ? f[8] : 0, f ? f[9] : 0);
    boot_progress_hud_row(7, gbuf);
    snprintf(gbuf, sizeof(gbuf), "P1 CLK %.105s", (&native_cpufreq_row && native_cpufreq_row[0]) ? native_cpufreq_row : "(none)");
    boot_progress_hud_row(8, gbuf);
    static char dpuInfo[120] = "";
    if (!dpuInfo[0]) {
        IODeviceMemory *dm = IODeviceMemory::withRange(0xae01000ULL, 0x83208ULL);
        IOMemoryMap *mp = dm ? dm->map(kIOMapAnywhere | kIOMapInhibitCache) : nullptr;
        if (dm) dm->release();
        if (mp) {
            volatile uint32_t *m = (volatile uint32_t *)mp->getVirtualAddress();
            static const uint32_t offs[] = {0x4000,0x6000,0x8000,0xa000,0x24000,0x26000,0x28000,0x2a000};
            static const char *names[] = {"V0","V1","V2","V3","D0","D1","D2","D3"};
            int pos = snprintf(dpuInfo, sizeof(dpuInfo), "DPU st=%x", &native_ufs_dpu_state ? native_ufs_dpu_state : 0);
            for (unsigned i = 0; i < 8 && pos < 90; ++i) {
                uint32_t a = m[(offs[i] + 0x14)/4];
                if (a) pos += snprintf(dpuInfo + pos, sizeof(dpuInfo) - pos, " %s:%x/%x", names[i], a, m[(offs[i] + 0x24)/4] & 0xffff);
            }
            for (unsigned c = 0; c < 3 && pos < 115; ++c) {
                uint32_t base = 0x1000 + c * 0x200;
                uint32_t top = m[(base + 0x14)/4], act = m[(base + 0xf4)/4];
                if (top || act) pos += snprintf(dpuInfo + pos, sizeof(dpuInfo) - pos, " C%u:%x/%x", c, top, act);
            }
            mp->release();
        } else {
            snprintf(dpuInfo, sizeof(dpuInfo), "DPU nomap st=%x", &native_ufs_dpu_state ? native_ufs_dpu_state : 0);
        }
    }
    if (&qcom_usb_debug_get_status) {
        struct QudStatusHud us = {};
        qcom_usb_debug_get_status(&us);
        snprintf(gbuf, sizeof(gbuf), "USB ph=%u e=%u ta=%x st=%x ev=%u le=%x f=%x tx=%u dsts=%x r=%u",
            us.phase, us.error, us.trace_a,
            &dwc3_dbg ? dwc3_dbg[0] : 0, &dwc3_dbg ? dwc3_dbg[1] : 0,
            &dwc3_dbg ? dwc3_dbg[2] : 0, &dwc3_dbg ? dwc3_dbg[3] : 0,
            &dwc3_dbg ? dwc3_dbg[4] : 0, &dwc3_dbg ? dwc3_dbg[5] : 0,
            &qud_recoveries ? qud_recoveries : 0);
        boot_progress_hud_row(9, gbuf);
    } else {
        boot_progress_hud_row(9, dpuInfo);
    }

}


// Keep the USB poll loop independent of process traversal.
extern "C" {extern unsigned int vm_page_free_count __attribute__((weak));}
static unsigned ui342[4];

extern "C" {
struct ring346 { int magic,size,x,r; char *data; };
extern struct ring346 *msgbufp;
}
static void read346(){
    static int last=-1,sz=0;
    static const char *base=nullptr;
    static char line[512],event[550];
    static unsigned len=0, kills=0, events=0, bytes=0, tick=0;
    auto m=msgbufp;
    if(!m)return;
    int n=m->size,x=m->x;
    const char *b=m->data;
    if(!b||n<=0||n>16777216||x<0||x>=n)return;
    if(base!=b||sz!=n){base=b;sz=n;last=x;len=0;}
    int count=(x+n-last)%n;
    if(count>65536){last=(x+n-65536)%n;count=65536;len=0;}
    bytes+=count;
    bool fresh=false;
    for(int j=0;j<count;j++){
        unsigned char c=b[last];
        if(++last==n)last=0;
        if(c!='\n'&&c){if(c>=32&&c<127&&len<sizeof(line)-1)line[len++]=c;continue;}
        line[len]=0;
        auto has=[](const char *s){
            unsigned k=(unsigned)strlen(s);
            for(unsigned i=0;i+k<=len;i++)if(line[i]==s[0]&&!memcmp(line+i,s,k))return true;
            return false;
        };
        if(has("memorystatus")&&has("killing_"))kills++;
        if(has("SpringBoard")&&(has("memorystatus")||has("kill")||has("exit")||has("watchdog")||has("exception")||has("jetsam")||has("corpse")||has("EXC_"))){
            int l=snprintf(event,sizeof(event),"EXIT346 %u %s\n",++events,line);
            if(l>0&&(size_t)l<sizeof(event)){qcom_usb_debug_write(event,l);fresh=true;}
        }
        len=0;
    }
    if((++tick%5)==1||fresh){
        char out[120];
        int l=snprintf(out,sizeof(out),"MEM346 bytes=%u kills=%u events=%u ring=%d\n",bytes,kills,events,n);
        if(l>0&&(size_t)l<sizeof(out))qcom_usb_debug_write(out,l);
        if(events&&!fresh)qcom_usb_debug_write(event,strlen(event));
    }
}
extern "C" task_t proc_task(struct proc *);
extern "C" uint64_t get_task_phys_footprint(task_t);
static unsigned foot347[2];
struct BootSample { unsigned count, mask, high, sb342, bb342; };
static unsigned yBootSample[4];
static int countBootProc(struct proc *p, void *ctx) {
    BootSample *a = static_cast<BootSample *>(ctx);
    static const char *const names[] = {"launchd","logd","keybagd","containermanagerd","lsd","runningboardd","backboardd","SpringBoard","PreBoard","PosterBoard"};
    ++a->count;
    int pid = proc_pid(p);
    if (pid > 0 && (unsigned)pid > a->high) a->high = (unsigned)pid;
    const char *name = proc_best_name(p);


    if(name && !strcmp(name,"SpringBoard"))a->sb342=pid;
    if(name && !strcmp(name,"backboardd"))a->bb342=pid;
    if(name && (!strcmp(name,"SpringBoard")||!strcmp(name,"backboardd"))){
        task_t t347=proc_task(p);
        if(t347)__atomic_store_n(foot347+(!strcmp(name,"backboardd")?1:0),(unsigned)(get_task_phys_footprint(t347)>>10),__ATOMIC_RELEASE);
    }
    if(name && !strcmp(name,"locationd"))__atomic_store_n(&mot262::loc291,pid,__ATOMIC_RELAXED);
    if (name) for (unsigned j=0;j<10;++j) if (!strcmp(name,names[j])) a->mask |= 1u<<j;
    return 0;
}
static void sampleBoot(void *,wait_result_t) {
    for (unsigned pass=1;pass!=0;++pass) {
        IOSleep(pass<=420 ? 1000 : 5000);

        BootSample a = {};
        __atomic_store_n(&mot262::loc291,0,__ATOMIC_RELAXED);
        proc_iterate(5u,countBootProc,&a,nullptr,nullptr);

        unsigned v342[2]={a.sb342,a.bb342};
        for(int j=0;j<2;j++){
            unsigned prior=__atomic_load_n(&ui342[j],__ATOMIC_RELAXED);
            if(v342[j] && prior && v342[j]!=prior)__atomic_fetch_add(&ui342[j+2],1u,__ATOMIC_RELAXED);
            if(v342[j])__atomic_store_n(&ui342[j],v342[j],__ATOMIC_RELEASE);
        }
        __atomic_store_n(yBootSample+1,a.count,__ATOMIC_RELAXED);
        __atomic_store_n(yBootSample+2,a.mask,__ATOMIC_RELAXED);
        __atomic_store_n(yBootSample+3,a.high,__ATOMIC_RELAXED);
        __atomic_store_n(yBootSample,pass,__ATOMIC_RELEASE);
    }
    thread_terminate(current_thread());
}
void qcomUsbThread(void *, wait_result_t) {
    thread_bind(cpu_to_processor(master_cpu));
    thread_block(THREAD_CONTINUE_NULL);
    IOSleep(1500);
    if (!&qcom_usb_debug_init) return;
    int rc = qcom_usb_debug_init();
    if (rc <= 0) return;
    if (&qcom_usb_debug_control_start) (void)qcom_usb_debug_control_start();
    if (&qcom_usb_debug_write) {
        static const char hello[] = "=== Y700 QCOM USB DEBUG ONLINE ===\n";
        (void)qcom_usb_debug_write(hello, sizeof(hello) - 1);
    }
    thread_t sampler = nullptr;
    if (kernel_thread_start(sampleBoot,nullptr,&sampler)==KERN_SUCCESS) thread_deallocate(sampler);
    unsigned hb = 0;
    for (;;) {
        if (&qcom_usb_debug_poll) qcom_usb_debug_poll();
        if (&qcom_usb_debug_control_take_reboot && qcom_usb_debug_control_take_reboot()) {
            __atomic_store_n(&mot262::stopMotion,1u,__ATOMIC_RELEASE);
            for(unsigned i=0;i<200 && __atomic_load_n(&mot262::activeMotion,__ATOMIC_ACQUIRE);i++)IOSleep(10);
            if (&qcom_usb_debug_control_arm_reboot) (void)qcom_usb_debug_control_arm_reboot();
            if (&qcom_usb_debug_wait_drained) (void)qcom_usb_debug_wait_drained(200);
            if (&qcom_usb_debug_control_reset_now) qcom_usb_debug_control_reset_now();
        }
        if ((++hb % 250u) == 0u && (hb<=250u*800u || hb%2000u==0u) && &qcom_usb_debug_write) {
            char line[384];
            unsigned long long ys[10];
            {
                int asLen = snprintf(line, sizeof(line), "AS430 en=%d lib=%d/%d exe=%d/%d hlp=%d/%d sb=%d/%d | appinst=%d/%d installd=%d/%d springboard=%d/%d helper=%d/%d | daemons=%d/%d\n",
                    (int)native_appsync_enabled,
                    (int)native_appsync_lib_stage, (int)native_appsync_lib_status,
                    (int)native_appsync_exec_stage, (int)native_appsync_exec_status,
                    (int)native_appsync_helper_stage, (int)native_appsync_helper_status,
                    (int)native_appsync_sb_stage, (int)native_appsync_sb_status,
                    (int)native_appsync_exec_count[0], (int)native_appsync_exec_count[1],
                    (int)native_appsync_exec_count[2], (int)native_appsync_exec_count[3],
                    (int)native_appsync_exec_count[4], (int)native_appsync_exec_count[5],
                    (int)native_appsync_exec_count[6], (int)native_appsync_exec_count[7],
                    (int)native_gpu_addon2_stage, (int)native_gpu_addon2_status);
                if (asLen > 0 && (size_t)asLen < sizeof(line)) (void)qcom_usb_debug_write(line, (size_t)asLen);
            }
            {
                static int as433_printed = -1;
                int hh = __atomic_load_n(&native_appsync_exec_trace_head, __ATOMIC_ACQUIRE);
                if (hh != as433_printed) {
                as433_printed = hh;
                int sn = snprintf(line, sizeof(line), "AS433 h=%d sh=%d/%d", hh,
                    (int)native_appsync_sh_count[0], (int)native_appsync_sh_count[1]);
                if (sn > 0 && (size_t)sn < sizeof(line)) (void)qcom_usb_debug_write(line, (size_t)sn);
                int tn = hh < 128 ? hh : 128;
                int tstart = hh - tn;
                for (int ti = 0; ti < tn; ++ti) {
                    int idx = (tstart + ti) % 128;
                    char tb[40];
                    int tl = snprintf(tb, sizeof(tb), " %s", native_appsync_exec_trace[idx]);
                    if (tl > 0) (void)qcom_usb_debug_write(tb, (size_t)tl);
                }
                (void)qcom_usb_debug_write("\n", 1);
                }
            }
            for(unsigned j=0;j<10;++j)ys[j]=__atomic_load_n(&yFrameStats[j],__ATOMIC_RELAXED);
            uint64_t hz66;
            __asm__ volatile("mrs %0, cntfrq_el0":"=r"(hz66));
            int perfLen=snprintf(line,sizeof(line),"PERF66 hz=%llu last=%llu gaps=%llu/%llu/%llu/%llu/%llu/%llu ticks=%llu bytes=%llu n=%llu\n",
                (unsigned long long)hz66,ys[0],ys[1],ys[2],ys[3],ys[4],ys[5],ys[6],ys[7],ys[8],ys[9]);
            if(perfLen>0 && (size_t)perfLen<sizeof(line)) (void)qcom_usb_debug_write(line,(size_t)perfLen);
            unsigned long long cost[16];
            for(unsigned i=0;i<16;i++)cost[i]=__atomic_load_n(&yFrameStats[16+i],__ATOMIC_RELAXED);
            int cl=snprintf(line,sizeof(line),"COST110 normal=%llu/%llu/%llu/%llu/%llu/%llu/%llu/%llu long=%llu/%llu/%llu/%llu/%llu/%llu/%llu/%llu\n",
                cost[0],cost[1],cost[2],cost[3],cost[4],cost[5],cost[6],cost[7],
                cost[8],cost[9],cost[10],cost[11],cost[12],cost[13],cost[14],cost[15]);
            if(cl>0 && (size_t)cl<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)cl);
            {
                unsigned long long h[16];
                for(unsigned i=0;i<16;i++)h[i]=__atomic_load_n(&yDrag135[i],__ATOMIC_RELAXED);
                int l=snprintf(line,sizeof(line),"DRAG135 active=%llu/%llu/%llu/%llu/%llu/%llu/%llu/%llu edge=%llu/%llu/%llu up=%llu/%llu/%llu sent=%llu\n",
                    h[1],h[2],h[3],h[4],h[5],h[6],h[7],h[8],h[9],h[10],h[11],h[12],h[13],h[14],(unsigned long long)armcpu_ipi_sent);
                if(l>0 && (size_t)l<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)l);
            }
            {
                static int power226=-1;
                if(power226<0)power226=y700_off_supported();
                int n226=snprintf(line,sizeof(line),"POWER226 psci_off=%d\n",power226);
                if(n226>0 && (size_t)n226<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)n226);
                unsigned long long h[6];
                for(unsigned i=0;i<6;i++)h[i]=__atomic_load_n(&yStart136[i],__ATOMIC_RELAXED);
                int l=snprintf(line,sizeof(line),"FIRST136 samples=%llu us=%llu over25=%llu over50=%llu over100=%llu\n",h[1],h[2],h[3],h[4],h[5]);
                if(l>0 && (size_t)l<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)l);
            }
            static unsigned rotDiagTick;
            if((rotDiagTick++%4)==0){
                for(unsigned ri=0;ri<48;ri++){
                    const char *rr=native_adreno_metal_rows[ri];
                    if(!rr[0])continue;
                    int rn=snprintf(line,sizeof(line),"METALROW %u %.94s\n",ri,rr);
                    if(rn>0 && (size_t)rn<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)rn);
                }
                int rn=snprintf(line,sizeof(line),"METALRPT %.63s | %.63s\n",native_adreno_metal_diag.report,native_adreno_metal_diag.report2);
                if(rn>0 && (size_t)rn<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)rn);
            }
            int metalLen=snprintf(line,sizeof(line),"METAL calls=%u sel=%u rc=%x inflight=%u unmaps=%u\n",
                native_adreno_metal_diag.calls,native_adreno_metal_diag.last_selector,native_adreno_metal_diag.last_status,
                native_adreno_metal_diag.inflight,native_adreno_metal_diag.forced_unmaps);
            if(metalLen>0 && (size_t)metalLen<sizeof(line)) (void)qcom_usb_debug_write(line,(size_t)metalLen);
            if ((&native_adreno_vm_fail && native_adreno_vm_fail[0]) ||
                (&native_adreno_map_fail && native_adreno_map_fail[0][1]) ||
                (&native_adreno_global_fault && native_adreno_global_fault[0])) {
                int vLen = snprintf(line, sizeof(line),
                    "VMFAIL n=%u st=%u line=%u det=%u | MAPFAIL err=%x/%u %x/%u sp=%u obj=%u pfn=%x h=%u | GF=%u/%x\n",
                    (&native_adreno_vm_fail ? native_adreno_vm_fail[0] : 0u),
                    (&native_adreno_vm_fail ? native_adreno_vm_fail[1] : 0u),
                    (&native_adreno_vm_fail ? native_adreno_vm_fail[2] : 0u),
                    (&native_adreno_vm_fail ? native_adreno_vm_fail[3] : 0u),
                    (&native_adreno_map_fail ? native_adreno_map_fail[0][0] : 0u),
                    (&native_adreno_map_fail ? native_adreno_map_fail[0][1] : 0u),
                    (&native_adreno_map_fail ? native_adreno_map_fail[1][0] : 0u),
                    (&native_adreno_map_fail ? native_adreno_map_fail[1][1] : 0u),
                    (&native_adreno_map_fail ? native_adreno_map_fail[5][0] : 0u),
                    (&native_adreno_map_fail ? native_adreno_map_fail[5][1] : 0u),
                    (&native_adreno_map_fail ? native_adreno_map_fail[6][0] : 0u),
                    (&native_adreno_map_fail ? native_adreno_map_fail[6][1] : 0u),
                    (&native_adreno_global_fault ? native_adreno_global_fault[0] : 0u),
                    (&native_adreno_global_fault ? native_adreno_global_fault[1] : 0u));
                if (vLen > 0 && (size_t)vLen < sizeof(line)) (void)qcom_usb_debug_write(line, (size_t)vLen);
            }
            if(__atomic_load_n(&hist229.ready,__ATOMIC_ACQUIRE)){
                auto &h=hist229;
                int n=snprintf(line,sizeof(line),"HIST229 seq=%u rc=%d/%d us=%u pre=%u irq=%u good=%u age_ms=%u wait_ms=%u reset=%02x%02x%02x%02x%02x\n",
                  h.seq,h.historyRc,h.stateRc,h.us,h.preIrq,h.irq,h.normal,h.age,h.wait,h.reset[0],h.reset[1],h.reset[2],h.reset[3],h.reset[4]);
                if(n>0 && (size_t)n<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)n);
                if(!h.historyRc){
                    const char *hex="0123456789abcdef";
                    for(unsigned j=0;j<2;j++){
                        n=snprintf(line,sizeof(line),"RAW229 seq=%u half=%u ",h.seq,j);
                        if(n<=0 || (size_t)n+129>sizeof(line))break;
                        for(unsigned i=0;i<64;i++){
                            uint8_t v=h.bytes[j*64+i];line[n++]=hex[v>>4];line[n++]=hex[v&15];
                        }
                        line[n++]='\n';(void)qcom_usb_debug_write(line,(size_t)n);
                    }
                }
                __atomic_store_n(&h.ready,0u,__ATOMIC_RELEASE);
            }
            {
                volatile uint32_t *q=yDisplay231;
                const int n=snprintf(line,sizeof(line),"DPU231 samples=%u first=%x now=%x underFirst=%u rises=%u same=%u unknown=%u busy=%u pitch=%u addrErr=%u pitchErr=%u returns=%u overlap=%u slow=%u waits8=%u\n",
                    q[0],q[1],q[2],q[3],q[4],q[5],q[6],q[7],q[9],q[10],q[11],native_legacy_scan_return[0],native_legacy_scan_return[2],
                    &native_legacy_direct?native_legacy_direct[12]:0,&native_legacy_direct?native_legacy_direct[13]:0);
                if(n>0 && (size_t)n<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)n);
            }
            {
                volatile uint32_t *f=yFence232;
                const int n=snprintf(line,sizeof(line),"FENCE232 over30=%u atFlip=%u pending=%u recovered=%u max_us=%u unknownTimeout=%u\n",
                                     f[0],f[1],f[2],f[3],f[4],f[5]);
                if(n>0 && (size_t)n<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)n);
            }
            {
                volatile uint32_t *s=yLock238;
                const int n=snprintf(line,sizeof(line),"LOCK238 checked=%u lit=%u first=%u lines=%u len16x=%u aligned=%u hit=%u incomplete=%u max_us=%u len=%u last=%u black=%u\n",
                                   s[0],s[1],s[2],s[3],s[4],s[5],s[6],s[7],s[8],s[9],s[10],s[11]);
                if(n>0 && (size_t)n<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)n);
            }
            {
                volatile uint32_t *t=yRed247;
                const int n=snprintf(line,sizeof(line),"RED247 checked=%u fail=%u hits=%u first=%u last=%u full=%u run=%u sample=%u rgb=%08x/%08x/%08x\n",
                    t[0],t[1],t[2],t[3],t[4],t[5],t[7],t[12],t[9],t[10],t[11]);
                if(n>0 && (size_t)n<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)n);
            }
            {
                const uint32_t t259=__atomic_load_n(&motion259[0],__ATOMIC_ACQUIRE);
                if(t259){
                    {
                        using namespace mot261;
                        int rc=__atomic_load_n(&state261,__ATOMIC_ACQUIRE);
                        if(rc){
                            using namespace mot262;
                            int n8=snprintf(line,sizeof(line),"MOT301 vectors=%u errors=%u vdd=%x io=%x on=%d off=%d req=%d found=%d sub=%d events=%u last=%u samples=%u mg=%d/%d/%d\n",bus273.count,bus273.errors,ldo272,io272,on272,off272,req266,sensor268.found,sub268,sensor268.events,sensor268.last,sensor268.samples,sensor268.mg[0],sensor268.mg[1],sensor268.mg[2]);
                            if(n8>0 && (size_t)n8<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)n8);
                            int n6=snprintf(line,sizeof(line),"MOT267 rc=%d ver=%u up=%u rx=%u tx=%u qr=%u bad=%u svc=%u names=%.60s\n",linkRc,gl.version_agreed,ch?ch->up:0,gl.rx_messages,gl.tx_messages,qr.rx_packets,qr.rx_bad,qr.remote_count,gl.unknown_names);
                            if(n6>0 && (size_t)n6<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)n6);
                            int n5=snprintf(line,sizeof(line),"MOT265 bytes=%u counts=%x valid=%u\n",bytes265,counts265,valid265);
                            if(n5>0 && (size_t)n5<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)n5);
                            int n4=snprintf(line,sizeof(line),"MOT264 boot=%d stop=%d slave=%x free=%x\n",boot264,shutdown264,slave264,items264);
                            if(n4>0 && (size_t)n4<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)n4);
                            int n3=snprintf(line,sizeof(line),"MOT263 aop=%d/%d rails=%d/%d\n",aopOn263,aopOff263,voteOn263,voteOff263);
                            if(n3>0 && (size_t)n3<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)n3);
                            int n2=snprintf(line,sizeof(line),"MOT262 rc=%d box=%x size=%x free=%x at=%x\n",result262,box262,size262,free262,at262);
                            if(n2>0 && (size_t)n2<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)n2);
                            int n=snprintf(line,sizeof(line),"MOT261 rc=%d count=%u span=%x meta=%u mail=%x\n",rc,count261,span261,meta261,mail261);
                            if(n>0 && (size_t)n<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)n);
                        }
                    }
                    int n260=snprintf(line,sizeof(line),"MOT260 magic=%x lcx=%x/%u/%x lmx=%x/%u/%x\n",
                        db260[0],db260[1],db260[2],db260[3],db260[4],db260[5],db260[6]);
                    if(n260>0 && (size_t)n260<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)n260);
                    {
                        using namespace mot262;
                        int nd=snprintf(line,sizeof(line),"MOTDBG i=%u sent=%u wire=%u cnt=%u rep=%u err=%u sub=%d st=%x lrc=%d heal=%u sw=%llu loc=%d\n",
                            motDbg[0],motDbg[1],motDbg[2],motDbg[3],motDbg[4],motDbg[5],(int)motDbg[6],motDbg[7],(int)motDbg[8],motDbg[9],
                            (unsigned long long)native_legacy_swap_accepted_count,__atomic_load_n(&loc291,__ATOMIC_RELAXED));
                        if(nd>0 && (size_t)nd<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)nd);
                    }
                    const uint32_t *s259=motion259;
                    int n259=snprintf(line,sizeof(line),"MOT259 toc=%x n=%u base=%x size=%x free=%x items=%u in=%x out=%x soc=%u hw=%u entries=%x glink=%x\n",
                        t259,s259[1],s259[2],s259[3],s259[4],s259[5],s259[6],s259[7],s259[8],s259[9],s259[10],s259[11]);
                    if(n259>0 && (size_t)n259<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)n259);
                }
                int len255=snprintf(line,sizeof(line),"SIDE255 cfg=%x raw=%u stable=%u edges=%u samples=%u\n",
                    __atomic_load_n(&cfg255,__ATOMIC_ACQUIRE),__atomic_load_n(&raw255,__ATOMIC_ACQUIRE),__atomic_load_n(&stable255,__ATOMIC_ACQUIRE),__atomic_load_n(&edges255,__ATOMIC_ACQUIRE),__atomic_load_n(&samples255,__ATOMIC_ACQUIRE));
                if(len255>0 && (size_t)len255<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)len255);
                const volatile sleep_read248 &pm=armcpu_sleep_stats;
                uint32_t timers=0;
                for(int i=0;i<8;++i)timers+=armcpu_core_timer[i];
                int len248=snprintf(line,sizeof(line),"PM248 key=%u drop=%u req=%d applied=%d phase=%u entries=%u reason=%u fail=%u ticks=%llu timers=%u gpuIdle=%llu\n",
                     yPower248[2],yPower248[3],native_backlight_request[0],native_backlight_request[3],pm.phase,pm.entries,pm.reason,pm.fail,
                     (unsigned long long)pm.ticks,timers,&native_gpu_idle_sleeps?(unsigned long long)native_gpu_idle_sleeps:0ull);
                if(len248>0 && (size_t)len248<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)len248);
            }
            {
                int nn=snprintf(line,sizeof(line),"PM249 hid=%u/%x pm=%u/%u blank=%u swaps=%u reject=%u/%u\n",
                   native_hid_input_events[4],(unsigned)native_hid_input_results[4],native_legacy_pm_callbacks,native_legacy_pm_ordinal,
                   native_legacy_swapstat[8],native_legacy_swap_accepted_count,native_legacy_swap_rejected_count,native_legacy_rej_reason);
                if(nn>0 && (size_t)nn<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)nn);
            }
            {
                int nn=snprintf(line,sizeof(line),"PM251 dark=%u keys=%u off=%u wake=%u timer=%u blocked=%u nativeOff=%u bootCheck=%u goals=%u/%u/%u/%u restore=%u key336\n",
                 yPanel251[0],yPanel251[1],yPanel251[2],yPanel251[3],yPanel251[4],yPanel251[5],(unsigned)y700_os_blank(),yBoot253[0],yBoot253[1],yBoot253[2],yBoot253[3],yBoot253[4],yBoot253[5]);
                if(nn>0 && (size_t)nn<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)nn);
            }
            int n230=snprintf(line,sizeof(line),"POLL230 edge=%u low=%u high=%u frames=%u\n",edge230,low230,high230,y700_touch_frames);
            if(n230>0 && (size_t)n230<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)n230);
            int n228=snprintf(line,sizeof(line),"WDT228 full=%u partial=%u fast=%u slow=%u wait_ms=%u load_ms=%u irq_delta=%u\n",full228,partial228,fast228,slow228,wait228,load228,irq228);
            if(n228>0 && (size_t)n228<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)n228);
            read346();
            int f347=snprintf(line,sizeof(line),"MEM347 sbKB=%u bbKB=%u\n",__atomic_load_n(foot347,__ATOMIC_ACQUIRE),__atomic_load_n(foot347+1,__ATOMIC_ACQUIRE));
            if(f347>0 && (size_t)f347<sizeof(line))qcom_usb_debug_write(line,f347);
            int n342=snprintf(line,sizeof(line),"UI342 sb=%u bb=%u sbChanges=%u bbChanges=%u freePages=%u mask=%x\n",
                __atomic_load_n(ui342,__ATOMIC_ACQUIRE),__atomic_load_n(ui342+1,__ATOMIC_ACQUIRE),
                __atomic_load_n(ui342+2,__ATOMIC_RELAXED),__atomic_load_n(ui342+3,__ATOMIC_RELAXED),
                &vm_page_free_count?vm_page_free_count:0u,__atomic_load_n(yBootSample+2,__ATOMIC_RELAXED));
            if(n342>0 && (size_t)n342<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)n342);
            int pm336=snprintf(line,sizeof(line),"PM336 qz=%u halt=%u btPoll=%d pending=%u cool=%u home=%u ponrc=%d gpiorc=%d\n",
                armcpu_quiesce_calls,armcpu_halt_calls,native_buttons_stats[7],yPower248[0],yPower248[1],native_hid_input_command,native_buttons_stats[12],native_buttons_stats[13]);
            if(pm336>0 && (size_t)pm336<sizeof(line)) (void)qcom_usb_debug_write(line,(size_t)pm336);
            int diagLen=snprintf(line,sizeof(line),"TP63 done=%u pending=%u failed=%u stage=%u invalid=%u recover=%u maxLoop=%u maxSPI=%u maxHID=%u longest=%u fwtry=%u fwok=%u marker=%x streak=%u backoffs=%u\n",
                __atomic_load_n(&yDone,__ATOMIC_ACQUIRE),__atomic_load_n(&yPending,__ATOMIC_ACQUIRE),__atomic_load_n(&yFailed,__ATOMIC_ACQUIRE),tStage,invalidFrames,staleUps,loopMax,spiMax,hidMax,longest,fwTries,fwOK,fwMarker,fwFailures,fwBackoffs);
            if(diagLen>0 && (size_t)diagLen<sizeof(line)) (void)qcom_usb_debug_write(line,(size_t)diagLen);
            int touchLen=snprintf(line,sizeof(line),"TOUCH active=%u up=%u ms=%u poll=%u pollup=%u readerr=%u hid=%u rc=%d upfail=%u\n",
                (unsigned)native_touch_count,__atomic_load_n(&lifts,__ATOMIC_RELAXED),
                __atomic_load_n(&heldMs,__ATOMIC_RELAXED),__atomic_load_n(&repolls,__ATOMIC_RELAXED),
                __atomic_load_n(&polledLifts,__ATOMIC_RELAXED),__atomic_load_n(&readErrors,__ATOMIC_RELAXED),
                (unsigned)native_touch_hid_reports,(int)native_hid_input_results[6],__atomic_load_n(&releaseFailures,__ATOMIC_RELAXED));
            if(touchLen>0 && (size_t)touchLen<sizeof(line)) (void)qcom_usb_debug_write(line,(size_t)touchLen);
            if(bottom144[0]) {
                int len=snprintf(line,sizeof(line),"BOTTOM144 n=%u total_ms=%u settle_ms=%u rise_pct=%u side_pct=%u\n",
                    bottom144[0],bottom144[1],bottom144[2],bottom144[3],bottom144[4]);
                if(len>0 && (size_t)len<sizeof(line)) (void)qcom_usb_debug_write(line,(size_t)len);
            }
            int glen=snprintf(line,sizeof(line),"GEST145 multi=%u max=%u state=%u pos=%u other=%u mask=%x\n",
                native_touch_hid_multi[0],native_touch_hid_multi[1],edge145[0],edge145[1],edge145[2],edge145[3]);
            if(glen>0 && (size_t)glen<sizeof(line)) (void)qcom_usb_debug_write(line,(size_t)glen);
            if (&y700_pcie_stats) {
                int plen=snprintf(line,sizeof(line),"PCIE700 done=%u cur=%u id=%08x elbi=%x\n",
                    y700_pcie_stats[0],y700_pcie_stats[3],y700_pcie_stats[1],y700_pcie_stats[2]);
                if(plen>0 && (size_t)plen<sizeof(line)) (void)qcom_usb_debug_write(line,(size_t)plen);
            }
            if (&native_backlight_stats) {
                int bllen=snprintf(line,sizeof(line),"BL700 st=%d req=%d lvl=%d rd=%d err=%d/%x cfg=%x irq=%d im=%d done=%d\n",
                    native_backlight_stats[0],native_backlight_stats[1],native_backlight_stats[2],native_backlight_stats[3],
                    native_backlight_stats[5],(unsigned)native_backlight_stats[9],(unsigned)native_backlight_stats[7],
                    native_backlight_stats[10],native_backlight_stats[12],native_backlight_stats[15]);
                if(bllen>0 && (size_t)bllen<sizeof(line)) (void)qcom_usb_debug_write(line,(size_t)bllen);
            }
            if (&native_battery_published) {
                int batlen=snprintf(line,sizeof(line),"BAT700 pub=%u match=%u err=%d %s\n",
                    native_battery_published,native_battery_match,native_battery_error,native_battery_row);
                if(batlen>0 && (size_t)batlen<sizeof(line)) (void)qcom_usb_debug_write(line,(size_t)batlen);
            }
            if (&native_buttons_stats) {
                int blen=snprintf(line,sizeof(line),"BTN700 st=%d irq=%d rep=%d mask=%x pon=%d gpio=%d err=%d\n",
                    native_buttons_stats[0],native_buttons_stats[1],native_buttons_stats[2],native_buttons_stats[3],
                    native_buttons_stats[4],native_buttons_stats[5],native_buttons_stats[8]);
                if(blen>0 && (size_t)blen<sizeof(line)) (void)qcom_usb_debug_write(line,(size_t)blen);
            }
            int tirqLen=snprintf(line,sizeof(line),"TIRQ700 armed=%u irqs=%u spur=%u rc=%x\n",
                y700_touch_irq_stats[0],y700_touch_irq_stats[1],y700_touch_irq_stats[2],y700_touch_irq_stats[3]);
            if(tirqLen>0 && (size_t)tirqLen<sizeof(line)) (void)qcom_usb_debug_write(line,(size_t)tirqLen);
            int edgeLen=snprintf(line,sizeof(line),"EDGE140 installed=%u starts=%u edges=%u skipped=%u\n",
                native_touch_edge_stats[0],native_touch_edge_stats[1],native_touch_edge_stats[2],native_touch_edge_stats[3]);
            if(edgeLen>0 && (size_t)edgeLen<sizeof(line)) (void)qcom_usb_debug_write(line,(size_t)edgeLen);
            unsigned pass=__atomic_load_n(yBootSample,__ATOMIC_ACQUIRE);
            uint64_t ticks;
            __asm__ volatile("mrs %0, cntvct_el0" : "=r"(ticks));
            volatile uint32_t *ld = &native_legacy_direct ? native_legacy_direct : nullptr;
            int n = snprintf(line, sizeof(line),
                "[Y700 hb=%u] ticks=%llu pass=%u procs=%u mask=%x pid=%u sw=%u/%u copy_n=%llu dpu_st=%x dir=%u/%u/%u/%u/%u/%u/%u/%u/%u/%u/%u/%u\n",
                hb / 250u, (unsigned long long)ticks, pass,
                __atomic_load_n(yBootSample+1,__ATOMIC_RELAXED),
                __atomic_load_n(yBootSample+2,__ATOMIC_RELAXED),
                __atomic_load_n(yBootSample+3,__ATOMIC_RELAXED),
                (unsigned)native_legacy_swap_accepted_count,
                (unsigned)native_legacy_swap_rejected_count,
                (unsigned long long)native_legacy_copy_n,
                &native_ufs_dpu_state ? (unsigned)native_ufs_dpu_state : 0u,
                ld ? ld[0] : 0u, ld ? ld[1] : 0u, ld ? ld[2] : 0u, ld ? ld[3] : 0u,
                ld ? ld[4] : 0u, ld ? ld[5] : 0u, ld ? ld[6] : 0u, ld ? ld[7] : 0u,
                ld ? ld[8] : 0u, ld ? ld[9] : 0u, ld ? ld[10] : 0u, ld ? ld[12] : 0u);
            if (n > 0 && (size_t)n < sizeof(line)) (void)qcom_usb_debug_write(line, (size_t)n);
            {
                const char *p7 = native_adreno_metal_diag.report;
                const char *p8 = native_adreno_metal_diag.report2;
                n = snprintf(line, sizeof(line), "HO ready=%u off=%llu ok=%llu fail=%llu ab=%llu wr=%u/%u/%u/%u | r1=%.48s | r2=%.48s | mk=%x/%x/%x/%x\n",
                    &native_gop_ready ? native_gop_ready : 9u,
                    &native_gop_gpu_offers ? (unsigned long long)native_gop_gpu_offers : 0ull,
                    &native_gop_gpu_completions ? (unsigned long long)native_gop_gpu_completions : 0ull,
                    &native_gop_gpu_failures ? (unsigned long long)native_gop_gpu_failures : 0ull,
                    &native_gop_gpu_abandoned ? (unsigned long long)native_gop_gpu_abandoned : 0ull,
                    native_gop_wait_reasons ? native_gop_wait_reasons[0] : 0u, native_gop_wait_reasons ? native_gop_wait_reasons[1] : 0u,
                    native_gop_wait_reasons ? native_gop_wait_reasons[2] : 0u, native_gop_wait_reasons ? native_gop_wait_reasons[3] : 0u, p7, p8, native_adreno_metal_diag.marks[0], native_adreno_metal_diag.marks[1], native_adreno_metal_diag.marks[2], native_adreno_metal_diag.marks[3]);
                if (n > 0 && (size_t)n < sizeof(line)) (void)qcom_usb_debug_write(line, (size_t)n);
                n = snprintf(line, sizeof(line), "IMP n=%llu rej=%llu st=%x stg=%llu sz=%llu | sc=%llu/%llu/%llx\n",
                    native_adreno_import_diag ? (unsigned long long)native_adreno_import_diag[0] : 0ull,
                    native_adreno_import_diag ? (unsigned long long)native_adreno_import_diag[1] : 0ull,
                    native_adreno_import_diag ? (unsigned)native_adreno_import_diag[2] : 0u,
                    native_adreno_import_diag ? (unsigned long long)native_adreno_import_diag[3] : 0ull,
                    native_adreno_import_diag ? (unsigned long long)native_adreno_import_diag[4] : 0ull,
                    y700_scanout_import ? (unsigned long long)y700_scanout_import[0] : 0ull,
                    y700_scanout_import ? (unsigned long long)y700_scanout_import[1] : 0ull,
                    y700_scanout_import ? (unsigned long long)y700_scanout_import[2] : 0ull);
                if (n > 0 && (size_t)n < sizeof(line)) (void)qcom_usb_debug_write(line, (size_t)n);
            }
            for (unsigned ci = 0; ci < 8; ++ci) {
                if (native_adreno_client_text[ci].name[0]) {
                    int cn = snprintf(line, sizeof(line), "CTXT%u %.19s: %.63s\n", ci,
                        native_adreno_client_text[ci].name, native_adreno_client_text[ci].text);
                    if (cn > 0 && (size_t)cn < sizeof(line)) (void)qcom_usb_debug_write(line, (size_t)cn);
                }
            }
            if (&native_adreno_mount_fail && native_adreno_mount_fail[3]) {
                int mn = snprintf(line, sizeof(line), "MFAIL st=%u err=%x base=%x n=%u\n",
                    native_adreno_mount_fail[0], native_adreno_mount_fail[1], native_adreno_mount_fail[2], native_adreno_mount_fail[3]);
                if (mn > 0 && (size_t)mn < sizeof(line)) (void)qcom_usb_debug_write(line, (size_t)mn);
            }
            if (&native_adreno_client_log) {
                for (unsigned ci = 0; ci < 16 && native_adreno_client_log[ci].name[0]; ++ci) {
                    const auto &r = native_adreno_client_log[ci];
                    int cn = snprintf(line, sizeof(line), "CLOG%u %.19s o=%u r=%u c=%u s=%u pk=%u lr=%x\n",
                        ci, r.name, r.opens, r.refused, r.closes, r.slot, r.peak_mib, r.last_refusal);
                    if (cn > 0 && (size_t)cn < sizeof(line)) (void)qcom_usb_debug_write(line, (size_t)cn);
                }
            }
            if (&native_adreno_open_log) {
                for (unsigned ci = 0; ci < 8 && native_adreno_open_log[ci].name[0]; ++ci) {
                    const auto &r = native_adreno_open_log[ci];
                    int cn = snprintf(line, sizeof(line), "OLOG%u %.19s t=%x m=%x res=%x a=%u f=%u\n",
                        ci, r.name, r.type, r.macf, r.res, r.attach, r.foreign);
                    if (cn > 0 && (size_t)cn < sizeof(line)) (void)qcom_usb_debug_write(line, (size_t)cn);
                }
            }
            n = snprintf(line, sizeof(line), "GPU sub=%u ret=%u timeouts=%u opener=%u poison=%u\n",
                y700_gpu_live[0], y700_gpu_live[1], y700_gpu_live[2], y700_gpu_live[3], y700_gpu_live[4]);
            if (n > 0 && (size_t)n < sizeof(line)) (void)qcom_usb_debug_write(line, (size_t)n);
            n = snprintf(line, sizeof(line), "CLK %.119s | HITCH n=%llu last_ms=%llu fw_us=%llu dir0=%llu\n",
                (&native_cpufreq_row && native_cpufreq_row[0]) ? native_cpufreq_row : "(none)",
                (unsigned long long)__atomic_load_n(&yFrameStats[10], __ATOMIC_RELAXED),
                (unsigned long long)__atomic_load_n(&yFrameStats[11], __ATOMIC_RELAXED),
                (unsigned long long)__atomic_load_n(&yFrameStats[12], __ATOMIC_RELAXED),
                (unsigned long long)__atomic_load_n(&yFrameStats[14], __ATOMIC_RELAXED));
            if (n > 0 && (size_t)n < sizeof(line)) (void)qcom_usb_debug_write(line, (size_t)n);
            if (&native_adreno_submit_phase && &native_adreno_fence_pending) {
                n = snprintf(line, sizeof(line),
                    "GPUPROF n=%llu ph=%llu/%llu/%llu/%llu/%llu pend=%u/%u/%u/%u/%u/%u/%u/%u wc=%u/%u/%u\n",
                    (unsigned long long)native_adreno_submit_phase[6],
                    (unsigned long long)native_adreno_submit_phase[1],
                    (unsigned long long)native_adreno_submit_phase[2],
                    (unsigned long long)native_adreno_submit_phase[3],
                    (unsigned long long)native_adreno_submit_phase[4],
                    (unsigned long long)native_adreno_submit_phase[5],
                    native_adreno_fence_pending[0], native_adreno_fence_pending[1],
                    native_adreno_fence_pending[2], native_adreno_fence_pending[3],
                    native_adreno_fence_pending[4], native_adreno_fence_pending[5],
                    native_adreno_fence_pending[6], native_adreno_fence_pending[7],
                    &native_adreno_wc_distrusted ? native_adreno_wc_distrusted : 0u,
                    &native_adreno_wc_audit ? native_adreno_wc_audit[0] : 0u,
                    &native_adreno_wc_audit ? native_adreno_wc_audit[5] : 0u);
                if (n > 0 && (size_t)n < sizeof(line)) (void)qcom_usb_debug_write(line, (size_t)n);
            }
            if (&native_adreno_method_stats) {
                n = snprintf(line, sizeof(line),
                    "GPUMETH al=%u/%u mp=%u/%u fr=%u/%u sb=%u/%u wf=%u/%u cm=%u/%u cu=%u/%u im=%u/%u\n",
                    native_adreno_method_stats[2][0], native_adreno_method_stats[2][3]/1000u,
                    native_adreno_method_stats[3][0], native_adreno_method_stats[3][3]/1000u,
                    native_adreno_method_stats[4][0], native_adreno_method_stats[4][3]/1000u,
                    native_adreno_method_stats[5][0], native_adreno_method_stats[5][3]/1000u,
                    native_adreno_method_stats[6][0], native_adreno_method_stats[6][3]/1000u,
                    native_adreno_method_stats[13][0], native_adreno_method_stats[13][3]/1000u,
                    native_adreno_method_stats[14][0], native_adreno_method_stats[14][3]/1000u,
                    native_adreno_method_stats[16][0], native_adreno_method_stats[16][3]/1000u);
                if (n > 0 && (size_t)n < sizeof(line)) (void)qcom_usb_debug_write(line, (size_t)n);
            }
            {
                const volatile uint32_t *a=armcpu_smp_step,*b=armcpu_core_timer,*c=armcpu_core_sgi,*m=armcpu_smp_seen_mpidr;
                n=snprintf(line,sizeof(line),"SMP127 run=%u edge=%u step=%u%u%u%u%u%u%u%u mp=%x/%x/%x/%x/%x/%x/%x/%x timer=%u/%u/%u/%u/%u/%u/%u/%u ipi=%u/%u/%u/%u/%u/%u/%u/%u\n",
                    armcpu_smp_running,armcpu_cpu_init_completed,a[0],a[1],a[2],a[3],a[4],a[5],a[6],a[7],
                    m[0],m[1],m[2],m[3],m[4],m[5],m[6],m[7],b[0],b[1],b[2],b[3],b[4],b[5],b[6],b[7],c[0],c[1],c[2],c[3],c[4],c[5],c[6],c[7]);
                if(n>0 && (size_t)n<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)n);
            }
            {
                const volatile uint32_t *a=armcpu_smp_mpidr,*b=armcpu_smp_fail;
                const volatile int32_t *r=armcpu_smp_psci_rc;
                n=snprintf(line,sizeof(line),"PSCI128 boot=%x conduit=%u target=%x/%x/%x/%x/%x/%x/%x rc=%d/%d/%d/%d/%d/%d/%d fail=%u/%u/%u/%u/%u/%u/%u\n",
                    armcpu_boot_mpidr,armcpu_smp_conduit,a[1],a[2],a[3],a[4],a[5],a[6],a[7],r[1],r[2],r[3],r[4],r[5],r[6],r[7],b[1],b[2],b[3],b[4],b[5],b[6],b[7]);
                if(n>0 && (size_t)n<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)n);
            }
            {
                const volatile uint32_t *a=y129_check,*b=y129_init;
                n=snprintf(line,sizeof(line),"INIT129 check=%x/%x/%x/%x/%x/%x/%x init=%u/%u/%u/%u/%u/%u/%u/%u\n",
                    a[1],a[2],a[3],a[4],a[5],a[6],a[7],b[0],b[1],b[2],b[3],b[4],b[5],b[6],b[7]);
                if(n>0 && (size_t)n<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)n);
            }
            {
                const volatile uint32_t *a=y130_stage;
                n=snprintf(line,sizeof(line),"RESET130 stage=%u/%u/%u/%u/%u/%u/%u/%u\n",a[0],a[1],a[2],a[3],a[4],a[5],a[6],a[7]);
                if(n>0 && (size_t)n<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)n);
            }
            if(&y126calls)for(unsigned k=0;k<4;++k) {
                unsigned long long c[16];
                for(unsigned j=0;j<16;++j)c[j]=__atomic_load_n(&y126calls[k][j],__ATOMIC_RELAXED);
                n=snprintf(line,sizeof(line),"CPU126 id=%u cpu=%llu/%llu/%llu/%llu/%llu/%llu/%llu/%llu/%llu us=%llu slow=%llu/%llu submit=%llu/%llu wait=%llu/%llu\n",k,c[0],c[1],c[2],c[3],c[4],c[5],c[6],c[7],c[8],c[9],c[10],c[11],c[12],c[13],c[14],c[15]);
                if(n>0 && (size_t)n<sizeof(line))(void)qcom_usb_debug_write(line,(size_t)n);
            }
            if (&native_adreno_wait_outer) {
                n = snprintf(line, sizeof(line),
                    "GPUWAIT n=%llu ms=%llu polls=%llu max_us=%llu lf=%llu slp=%llu spn=%llu\n",
                    (unsigned long long)native_adreno_wait_outer[0],
                    (unsigned long long)(native_adreno_wait_outer[1]/1000ull),
                    (unsigned long long)native_adreno_wait_outer[2],
                    (unsigned long long)native_adreno_wait_outer[3],
                    (unsigned long long)native_adreno_wait_outer[4],
                    &native_gpu_idle_sleeps ? (unsigned long long)native_gpu_idle_sleeps : 0ull,
                    &native_gpu_idle_spins ? (unsigned long long)native_gpu_idle_spins : 0ull);
                if (n > 0 && (size_t)n < sizeof(line)) (void)qcom_usb_debug_write(line, (size_t)n);
                n = snprintf(line, sizeof(line),
                    "WDIAG idle_max=%u p=%u to=%u f=%u who=%.15s irq=%u/%u/%u uns=%u/%u\n",
                    &native_gpu_idle_max_us ? (unsigned)native_gpu_idle_max_us : 0u,
                    &native_adreno_wait_diag ? (unsigned)native_adreno_wait_diag[1] : 0u,
                    &native_adreno_wait_diag ? (unsigned)native_adreno_wait_diag[2] : 0u,
                    &native_adreno_wait_diag ? (unsigned)native_adreno_wait_diag[3] : 0u,
                    (&native_adreno_wait_who && native_adreno_wait_who[0]) ? native_adreno_wait_who : "-",
                    &native_gpu_irq_live ? (unsigned)native_gpu_irq_live[0] : 0u,
                    &native_gpu_irq_live ? (unsigned)native_gpu_irq_live[1] : 0u,
                    &native_gpu_irq_live ? (unsigned)native_gpu_irq_live[2] : 0u,
                    &native_adreno_unstick ? (unsigned)native_adreno_unstick[0] : 0u,
                    &native_adreno_unstick ? (unsigned)native_adreno_unstick[4] : 0u);
                if (n > 0 && (size_t)n < sizeof(line)) (void)qcom_usb_debug_write(line, (size_t)n);
                if (&native_adreno_stall && native_adreno_stall[0]) {
                    n = snprintf(line, sizeof(line),
                        "GPUSTALL f=%u to=%u rbbm=%x int0=%x hw=%x cp1=%x prot=%x rb=%x/%x ib1=%x:%x rem=%x ib2=%x:%x\n",
                        native_adreno_stall[0], native_adreno_stall[1],
                        native_adreno_stall[2], native_adreno_stall[3], native_adreno_stall[4],
                        native_adreno_stall[5], native_adreno_stall[6], native_adreno_stall[7],
                        native_adreno_stall[8], native_adreno_stall[11], native_adreno_stall[10],
                        native_adreno_stall[12], native_adreno_stall[14], native_adreno_stall[13]);
                    if (n > 0 && (size_t)n < sizeof(line)) (void)qcom_usb_debug_write(line, (size_t)n);
                    if (&native_adreno_stall_mem) {
                        n = snprintf(line, sizeof(line),
                            "GPUMEM flt=%x/%x/%x/%x ib=%x %x %x %x %x %x %x %x\n",
                            native_adreno_stall_mem[0], native_adreno_stall_mem[1],
                            native_adreno_stall_mem[2], native_adreno_stall_mem[3],
                            native_adreno_stall_mem[4], native_adreno_stall_mem[5],
                            native_adreno_stall_mem[6], native_adreno_stall_mem[7],
                            native_adreno_stall_mem[8], native_adreno_stall_mem[9],
                            native_adreno_stall_mem[10], native_adreno_stall_mem[11]);
                        if (n > 0 && (size_t)n < sizeof(line)) (void)qcom_usb_debug_write(line, (size_t)n);
                    }
                }
            }
            if (&native_adreno_lock_max) {
                n = snprintf(line, sizeof(line), "GLOCK hold_us=%u m=%u wait_us=%u close_us=%u who=%.19s\n",
                    native_adreno_lock_max[0], native_adreno_lock_max[1],
                    native_adreno_lock_max[2], native_adreno_lock_max[3],
                    (&native_adreno_lock_holder && native_adreno_lock_holder[0]) ? native_adreno_lock_holder : "-");
                if (n > 0 && (size_t)n < sizeof(line)) (void)qcom_usb_debug_write(line, (size_t)n);
            }
            if (&native_adreno_maint_phase) {
                n = snprintf(line, sizeof(line),
                    "MAINT ioc=%u sk=%u/%u/%u/%u al=%llu/%lluK mp=%llu/%lluK sb=%llu/%lluK un=%llu/%lluK cm=%llu/%lluK\n",
                    &native_adreno_io_coherent ? (unsigned)native_adreno_io_coherent : 0u,
                    &native_adreno_coherent_skips ? (unsigned)native_adreno_coherent_skips[0] : 0u,
                    &native_adreno_coherent_skips ? (unsigned)native_adreno_coherent_skips[1] : 0u,
                    &native_adreno_coherent_skips ? (unsigned)native_adreno_coherent_skips[2] : 0u,
                    &native_adreno_coherent_skips ? (unsigned)native_adreno_coherent_skips[3] : 0u,
                    (unsigned long long)native_adreno_maint_phase[1][0], (unsigned long long)native_adreno_maint_phase[1][1],
                    (unsigned long long)native_adreno_maint_phase[2][0], (unsigned long long)native_adreno_maint_phase[2][1],
                    (unsigned long long)native_adreno_maint_phase[3][0], (unsigned long long)native_adreno_maint_phase[3][1],
                    (unsigned long long)native_adreno_maint_phase[4][0], (unsigned long long)native_adreno_maint_phase[4][1],
                    (unsigned long long)native_adreno_maint_phase[5][0], (unsigned long long)native_adreno_maint_phase[5][1]);
                if (n > 0 && (size_t)n < sizeof(line)) (void)qcom_usb_debug_write(line, (size_t)n);
            }
            if ((hb & 15u) == 0u) {
                for (unsigned r = 0; r < 48u; ++r) {
                    const char *mr = native_adreno_metal_rows[r];
                    if (mr[0] == 'T' || mr[0] == 'J' || mr[0] == 'S' || mr[0] == 'V') {
                        n = snprintf(line, sizeof(line), "MROW[%u] %s\n", r, mr);
                        if (n > 0 && (size_t)n < sizeof(line)) (void)qcom_usb_debug_write(line, (size_t)n);
                    }
                }
            }
            n=snprintf(line,sizeof(line),"UFS_LATE count=%u\n",__atomic_load_n(&y700Late,__ATOMIC_RELAXED));
            if(n>0 && (size_t)n<sizeof(line)) (void)qcom_usb_debug_write(line,(size_t)n);
            if (__atomic_load_n(y700Stop, __ATOMIC_ACQUIRE)==2) {
                const auto *p=y700Stop;
                n=snprintf(line,sizeof(line),"UFS_STOP site=%u rc=%08x ocs=%x cmd=%llu opcode=%x lba=%llu proto=%u lastdb=%x lastis=%x lastpolls=%u ticks=%llu\n",
                    (unsigned)p[1],(unsigned)p[2],(unsigned)p[3],(unsigned long long)p[4],
                    (unsigned)p[5],(unsigned long long)p[6],(unsigned)p[7],(unsigned)p[8],
                    (unsigned)p[9],(unsigned)p[10],(unsigned long long)p[11]);
                if(n>0 && (size_t)n<sizeof(line)) (void)qcom_usb_debug_write(line,(size_t)n);
            }
            if (__atomic_load_n(y700FirstIO, __ATOMIC_ACQUIRE)==2) {
                n=snprintf(line,sizeof(line),"FIRST_IO op=%u rel=%llu blocks=%u rc=0x%08x\n",
                    (unsigned)y700FirstIO[1], (unsigned long long)y700FirstIO[2],
                    (unsigned)y700FirstIO[3], (unsigned)y700FirstIO[4]);
                if(n>0 && (size_t)n<sizeof(line)) (void)qcom_usb_debug_write(line,(size_t)n);
            }
            n=snprintf(line,sizeof(line),"INPUT gpt=%u store=%u/%u pages=%llu writes=%llu errors=%llu reads=%llu transfer=%u ready=%d home=%llu/%llu down=%u/%d up=%u/%d touches=%u first=%llu last=%llu\n",
                native_data_persist_gpt_after,native_data_persist_state,native_data_persist_header,(unsigned long long)native_data_persist_present,(unsigned long long)native_data_persist_writes,(unsigned long long)native_data_persist_errors,(unsigned long long)native_ufs_block_reads,(unsigned)native_legacy_transfer_calls,native_hid_input_results[3],
                (unsigned long long)yHomeStart,(unsigned long long)yHomeSent,
                native_hid_input_events[4],native_hid_input_results[4],native_hid_input_events[5],native_hid_input_results[5],
                __atomic_load_n(&contactStarts,__ATOMIC_RELAXED),
                (unsigned long long)__atomic_load_n(&firstTouch,__ATOMIC_RELAXED),
                (unsigned long long)__atomic_load_n(&lastTouch,__ATOMIC_RELAXED));
            if(n>0 && (size_t)n<sizeof(line)) (void)qcom_usb_debug_write(line,(size_t)n);
            n=snprintf(line,sizeof(line),"DISK wb=%u r=%lluKB/%llums w=%lluKB/%llums fl=%llu/%llums/%llu\n",
                native_data_write_back,
                (unsigned long long)(native_data_io_read_bytes >> 10),
                (unsigned long long)(native_data_io_read_ticks / 19200ULL),
                (unsigned long long)(native_data_io_write_bytes >> 10),
                (unsigned long long)(native_data_io_write_ticks / 19200ULL),
                (unsigned long long)native_data_flushes,
                (unsigned long long)(native_data_flush_ticks / 19200ULL),
                (unsigned long long)native_data_flush_blocks);
            if(n>0 && (size_t)n<sizeof(line)) (void)qcom_usb_debug_write(line,(size_t)n);
        }
        IOSleep(2);
    }
}

void touchThread(void *, wait_result_t) {
    IOSleep(2000);
    static TouchCtx tc;
    bool ok = initHardware(tc) && initNt36523(tc);
    if (!ok) {
        kprintf("[y700-touch] init failed stage=%u err=%d\n", y700_touch_stage, y700_touch_err);
        for (;;) {
            drawHud(tc, -1, -1, 0, tc.tlmmIrq.va ? (rd32(tc.tlmmIrq.va, 4u) & 1u) : 9u);
            IOSleep(500);
        }
    }

    uint8_t pt[66] = {0};
    yremote_register(yremote_ready,yremote_queue);
    bool hadContacts = false;
    uint64_t previous=0,badSince=0; unsigned badRun=0;
    unsigned releaseRetries=0;
    unsigned markerRun=0, fullRun=0, startIrq228=0;
    uint64_t first228=0,lastGood229=0;
    unsigned good229=0;
    uint64_t nextReload=0, lastReload=0;
    unsigned burst=0;
    uint64_t freq;
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(freq));
    if(!freq) freq=19200000;
    unsigned hudTick = 0;
    int lastX = -1, lastY = -1;
    unsigned lastCnt = 0;
    uint64_t lastIrqTs = 0, lastHidTs = 0;
    uint64_t lastMotion144=0;
    int x144=0,y144=0,ax144=0,ay144=0;
    bool bottom141=false, bottomLocked=false;
    int lockX=0, lockY=0;
    uint64_t bottomStart141=0;
    bool firstMove=true;
    bool deferred=false;
    int deferredId=0,deferredX=0,deferredY=0;
    unsigned pubCnt = 0, glitchSkip = 0;
    int pubIds[10] = {}, pubXs[10] = {}, pubYs[10] = {};
    // Admit regular 120 Hz moves even when a preceding HID dispatch was slow.
    // Contact changes and releases continue to bypass the move limit.
    const uint64_t minHidTicks = (freq * 3ull) / 1000ull;
    // Stock 9707f.dts game_mode_switcher: TLMM GPIO24, SM8250 SOUTH. No pin writes.
    {
        Region dbMap260;
        if(mapRegion(0x80860000ULL,0x20000u,dbMap260))survey260(dbMap260.va,db260);
        Region sm259;
        uint32_t data259[12]={};
        if(mapRegion(0x80900000ULL,0x200000u,sm259))survey259(sm259.va,data259);
        for(unsigned i=1;i<12;++i)motion259[i]=data259[i];
        __atomic_store_n(&motion259[0],data259[0]?data259[0]:1u,__ATOMIC_RELEASE);
    }
    if(mapRegion(kTlmmSouthBase+24u*kGpioStride,kGpioStride,tc.slider255)){
        wr32(tc.slider255.va,0,3u); // FUNC_SEL=0 (GPIO), OE=0 (input), PULL_UP=3 for active-low switch
        __atomic_store_n(&cfg255,rd32(tc.slider255.va,0),__ATOMIC_RELEASE);
    }
    const bool irqArmed = armY700TouchIrq(tc.tlmmIrq.va);
    uint32_t seenIrq = __atomic_load_n(&gY700IrqSeq, __ATOMIC_ACQUIRE);
    bool irqFired = false;
    // A steady low level is not a new edge. Retain lost-IRQ and lift polling,
    // with immediate sequence-based wakeups before and after wait registration.
    uint64_t since254=0,verify254=0;
    bool low254=false;
    uint32_t seen251=0;
    bool heldDark333=false; uint64_t quiet251=0;
    bool swallow251=false;
    auto touchSleep = [&](bool active) {
        if (irqArmed) {
            uint32_t curIrq = __atomic_load_n(&gY700IrqSeq, __ATOMIC_ACQUIRE);
            if (curIrq != seenIrq) { seenIrq = curIrq; irqFired = true; return; }
            if ((!active && __atomic_load_n(&yPending, __ATOMIC_ACQUIRE))) return;
            assert_wait_timeout((event_t)&gY700IrqSeq, THREAD_UNINT, releaseRetries ? 2u : (active ? 6u : ((heldDark333 || y700_os_blank())?120u:20u)), 1000u * NSEC_PER_USEC);
            curIrq = __atomic_load_n(&gY700IrqSeq, __ATOMIC_ACQUIRE);
            if (curIrq != seenIrq || (!active && __atomic_load_n(&yPending, __ATOMIC_ACQUIRE))) {
                clear_wait(current_thread(), THREAD_AWAKENED);
                if (curIrq != seenIrq) { seenIrq = curIrq; irqFired = true; }
                return;
            }
            thread_block(THREAD_CONTINUE_NULL);
            curIrq = __atomic_load_n(&gY700IrqSeq, __ATOMIC_ACQUIRE);
            if (curIrq != seenIrq) { seenIrq = curIrq; irqFired = true; }
            return;
        }
        if (active) {
            assert_wait_timeout((event_t)&yPending, THREAD_UNINT, 300, NSEC_PER_USEC);
            thread_block(THREAD_CONTINUE_NULL);
        } else {
            IOSleep(2);
        }
    };
    const uint64_t pollFallbackTicks = (freq * 6ull) / 1000ull; // Active contacts only.
    for (;;) {
        tStage=1;
        uint64_t begin=tNow();
        if(previous && hadContacts){
            unsigned gap=(unsigned)((begin-previous)*1000/freq);
            if(gap>loopMax)loopMax=gap;
        }
        previous=begin;
        uint32_t keys251=__atomic_load_n(&yPanel251[1],__ATOMIC_ACQUIRE);
        bool pulse251=keys251!=seen251;
        seen251=keys251;
        if(tc.slider255.va && begin>=tc.next255){
            tc.next255=begin+freq/40;
            const uint32_t raw=rd32(tc.slider255.va,4u)&1u;
            __atomic_fetch_add(&samples255,1u,__ATOMIC_RELAXED);
            if(raw!=raw255){__atomic_store_n(&raw255,raw,__ATOMIC_RELEASE);tc.changed255=begin;}
            else if(raw!=stable255 && begin-tc.changed255>=freq/20){
                if(stable255<2)__atomic_fetch_add(&edges255,1u,__ATOMIC_RELAXED);
                __atomic_store_n(&stable255,raw,__ATOMIC_RELEASE);
                __atomic_store_n(&ySwitch256,raw,__ATOMIC_RELEASE);
            }
        }
        const bool blank252=y700_os_blank();
        const bool dark254=(blank252 || heldDark333) && !pulse251 &&
            native_backlight_stats[0]>=3 && !native_backlight_stats[2] &&
            native_legacy_swap_accepted_count>32;
        if(!dark254)since254=0;
        else if(!since254)since254=begin;
        const bool want254=since254 && begin-since254>=3ull*freq;
        if(want254!=low254){
            low254=want254;
            __atomic_store_n(&mot262::dimMotion,low254?1u:0u,__ATOMIC_RELAXED);
            // b336 isolate EPSS standby votes; keep normal cpufreq and sensor policy.
            verify254=begin+freq/4;
        }
        if(verify254 && begin>=verify254){
            verify254=0;
            if(&sheng_cpufreq_poll)sheng_cpufreq_poll();
        }
        if(pulse251 && blank252){
            uint32_t empty=0;
            (void)__atomic_compare_exchange_n(&native_hid_input_command,&empty,2u,false,__ATOMIC_RELEASE,__ATOMIC_RELAXED);
        }
        if(heldDark333 && (pulse251 || blank252)){
            // End the local blank on another press or on a native display-off handoff.
            heldDark333=false;
            y700_panel251(false);
            quiet251=begin+freq/4;
            yPanel251[3]=yPanel251[3]+1;
        }else if(pulse251 && !blank252 && !heldDark333 && !hadContacts && !releaseRetries && !quiet251 &&
                 !__atomic_load_n(&yPending,__ATOMIC_ACQUIRE) && native_legacy_swap_accepted_count>32 &&
                 native_backlight_stats[0]>=3 && native_backlight_stats[2]>0){
            __atomic_store_n(&yPanel251[0],1u,__ATOMIC_RELEASE);
            heldDark333=true;
            yPanel251[2]=yPanel251[2]+1;
            y700_panel251(true);
        }
        if(quiet251 && begin>=quiet251 && !swallow251){
            quiet251=0;
            __atomic_store_n(&yPanel251[0],0u,__ATOMIC_RELEASE);
        }
        uint32_t pin = rd32(tc.tlmmIrq.va, 4u) & 1u;
        if ((++hudTick & 31u) == 1u) {
            drawHud(tc, lastX, lastY, lastCnt, pin);
        }
        if (!hadContacts && releaseRetries) {
            --releaseRetries;
            void (*sink)(void *) = __atomic_load_n(&gTouchSink, __ATOMIC_ACQUIRE);
            if (sink) sink(gTouchSinkCtx);
        }
        // An IRQ can be missed. Only inspect the event buffer while tracking a real contact.
        // Never turn silence alone into an up event: a stationary hold must survive.
        uint32_t requested=__atomic_load_n(&yPending,__ATOMIC_ACQUIRE);
        if(requested && (heldDark333 || quiet251)){
            __atomic_store_n(&yFailed,requested,__ATOMIC_RELEASE);
            __atomic_store_n(&yPending,0u,__ATOMIC_RELEASE);
            requested=0;
        }
        if(requested && !hadContacts && !releaseRetries){
            int id=0; bool ok=true;
            // Match the display cadence for moving drags only. Preserve taps.
            const bool moving=(yArgs[0]!=yArgs[2] || yArgs[1]!=yArgs[3]);
            // Only the reserved USB test packet uses this bounded gesture generator.
            // Fields: contact count / profile, travel in permyriad, move ms, hold ms, 1179.
            if(yArgs[4]==1179 && yArgs[0]>=9100 && yArgs[0]<9200) {
                unsigned n=(yArgs[0]/10)%10, style=yArgs[0]%10;
                if(n<1 || n>5)n=1;
                unsigned move=yArgs[2]<80?80:(yArgs[2]>1500?1500:yArgs[2]);
                unsigned hold=yArgs[3]>3500?3500:yArgs[3];
                unsigned travel=yArgs[1]>8500?8500:yArgs[1];
                int ids[5]={0,1,2,3,4},xs[5],ys[5];
                unsigned total=move+hold;
                for(unsigned ms=0;ms<=total;ms+=8) {
                    unsigned phase=ms>move?10000:ms*10000/move;
                    if(style!=1)phase=10000-(10000-phase)*(10000-phase)/10000;
                    for(unsigned k=0;k<n;k++) {
                        int off=(int)k*2-(int)n+1;
                        int x=15240+off*2250;
                        int y=n==1?20300:15500+off*off*95;
                        int dy=(int)((uint64_t)travel*phase*20319/100000000);
                        if(style==2 || style==3) {
                            x-=off*1700*(int)phase/10000;
                            y=11000+(k==0?4200:-2000)*(10000-(int)phase*8/10)/10000-dy/4;
                        } else y-=dy;
                        if(ms>move) {
                            unsigned p=ms-move;
                            if(style==4)x+=(int)(p<180?p:180)*25;
                            if(style==5)y+=(int)(p<140?p:140)*4;
                            if(style==6)y-=(int)(p<140?p:140)*4;
                            if(style==7)x+=((p/8)%2)*30;
                            if(style==8)x+=(int)(p<300?p:300)*16;
                        }
                        xs[k]=x>30479?30479:x;
                        ys[k]=y<1?1:y;
                    }
                    publishContacts(n,ids,xs,ys);
                    IOSleep(8);
                }
            } else {
            unsigned steps=moving ? (yArgs[4]*120u+999u)/1000u : (yArgs[4]+15u)/16u;
            if(steps<2)steps=2;
            MovePacer dragPacer;
            uint64_t start=tNow();
            for(unsigned j=0;j<steps;j++){
                unsigned span=steps-1;
                int x=(int)(((uint64_t)yArgs[0]*(span-j)+(uint64_t)yArgs[2]*j)*30479/(9999*span));
                int y=(int)(((uint64_t)yArgs[1]*(span-j)+(uint64_t)yArgs[3]*j)*20319/(9999*span));
                if(!moving || !j || j+1==steps || dragPacer.admit(tNow(),freq))
                    publishContacts(1,&id,&x,&y);
                (void)ok;
                uint64_t due=start+freq*yArgs[4]*(j+1)/(1000u*steps);
                uint64_t now=tNow();
                if(due>now)IOSleep((unsigned)(((due-now)*1000+freq-1)/freq));
                // Skip expired intermediate positions instead of dispatching a burst.
                const uint64_t elapsed=tNow()-start;
                const uint64_t spanTicks=freq*yArgs[4]/1000u;
                if(moving && spanTicks && j+2<steps) {
                    const uint64_t next=elapsed>=spanTicks ? steps-1 : elapsed*steps/spanTicks;
                    if(next>j+1)j=(unsigned)next-1;
                }
            }
            }
            publishContacts(0,&id,&id,&id);
            releaseRetries=3;
            __atomic_store_n(&yFailed,0u,__ATOMIC_RELEASE);
            __atomic_store_n(&yDone,requested,__ATOMIC_RELEASE);
            __atomic_store_n(&yPending,0u,__ATOMIC_RELEASE);
            continue;
        }
        uint32_t curIrqCheck = __atomic_load_n(&gY700IrqSeq, __ATOMIC_ACQUIRE);
        if (curIrqCheck != seenIrq) { seenIrq = curIrqCheck; irqFired = true; }
        const bool edgeSeen230=irqFired;
        if (pin != 0 && !irqFired) {
            if (!hadContacts || (tNow() - lastIrqTs) < pollFallbackTicks) {
                touchSleep(hadContacts);
                continue;
            }
            lastIrqTs=tNow(); // Bound SPI reads while the IRQ remains high.
            __atomic_fetch_add(&repolls, 1u, __ATOMIC_RELAXED);
        } else {
            irqFired = false;
            lastIrqTs = tNow();
        }
        tStage=2;
        if(edgeSeen230)edge230=edge230+1;
        else if(pin)high230=high230+1;
        else low230=low230+1;
        uint64_t spiStart=tNow();
        bool failed=nvt_read(&tc.chip, tc.chip.map->event_buf, pt, 65)!=0;
        unsigned elapsed=(unsigned)((tNow()-spiStart)*1000/freq);
        if(elapsed>spiMax)spiMax=elapsed;
        tStage=3;
        // Only explicit controller recovery markers, never IRQ silence or a bus error.
        const bool marker=!failed && (pt[0]==0xFD || pt[0]==0xFE);
        markerRun=marker ? (markerRun<64 ? markerRun+1 : 64) : 0;
        // NT36523 WDT: all six event bytes must be FD or FE for 11 reads.
        // Keep the old slow path for persistent partial markers on this board.
        bool complete=marker;
        for(unsigned i=1;complete && i<6;i++)complete=pt[i]==0xfd || pt[i]==0xfe;
        if(!failed && !marker){lastGood229=spiStart;good229++;}
        if(markerRun==1){first228=spiStart;startIrq228=y700_touch_irq_stats[1];}
        fullRun=complete ? (fullRun<11 ? fullRun+1 : 11) : 0;
        if(complete)full228=full228+1;else if(marker)partial228=partial228+1;
        if((fullRun==11 || markerRun==64) && !hadContacts && !releaseRetries && !requested &&
           fwFailures<3 && tNow()>=nextReload) {
            // Run on the existing SPI owner. Reuse the boot buffers and RAM firmware.
            const uint64_t download228=tNow();
            wait228=(unsigned)((download228-first228)*1000/freq);
            irq228=y700_touch_irq_stats[1]-startIrq228;
            if(fullRun==11)fast228=fast228+1;else slow228=slow228+1;
            if(fullRun==11 && pt[0]==0xfd && !__atomic_load_n(&hist229.ready,__ATOMIC_ACQUIRE)){
                auto &h=hist229;
                h.seq=fwTries+1;
                h.normal=good229;
                h.age=lastGood229?(unsigned)((first228-lastGood229)*1000/freq):0;
                h.preIrq=startIrq228;
                h.irq=irq228;
                h.wait=wait228;
                memset(h.bytes,0,sizeof(h.bytes));
                memset(h.reset,0,sizeof(h.reset));
                h.historyRc=nvt_read(&tc.chip,0x38d54u,h.bytes,sizeof(h.bytes));
                h.stateRc=nvt_read(&tc.chip,tc.chip.map->event_buf+0x60u,h.reset,sizeof(h.reset));
                h.us=(unsigned)((tNow()-download228)*1000000/freq);
                __atomic_store_n(&h.ready,1u,__ATOMIC_RELEASE);
            }
            good229=0;lastGood229=0;
            fwMarker=pt[0];
            fwTries=fwTries+1;
            tStage=4;
            if(initNt36523(tc)) {
                fwOK=fwOK+1;
                fwFailures=0;
            } else {
                fwFailures=fwFailures+1;
            }
            // A successful download alone does not prove the controller stays healthy.
            const uint64_t completed=tNow();
            burst=(lastReload && completed-lastReload<120ull*freq) ? burst+1 : 1;
            lastReload=completed;
            if(burst>=3)fwBackoffs=fwBackoffs+1;
            nextReload=completed+(burst>=3 ? 300ull : 30ull)*freq;
            load228=(unsigned)((completed-download228)*1000/freq);
            badRun=markerRun=fullRun=0;
            IOSleep(20);
            continue;
        }
        if(failed || marker) {
            if(failed)__atomic_fetch_add(&readErrors,1u,__ATOMIC_RELAXED);
            else invalidFrames=invalidFrames+1;
            if(!badRun)badSince=tNow();
            ++badRun;
            // End a lost stream only after repeated explicit transport errors or recovery markers.
            // A high IRQ line or a stationary valid finger never triggers cancellation.
            if(!hadContacts || badRun<4 || tNow()-badSince<freq/8){IOSleep(10);continue;}
            staleUps=staleUps+1;
            memset(pt,0,sizeof(pt));
        }
        badRun=0;
        if(!failed && !marker && fwFailures)fwFailures=0;
        memcpy(tc.lastPt, pt, 6);
        int ids[10], xs[10], ys[10];
        unsigned cnt = 0;
        for (unsigned i = 0; i < 10; ++i) {
            unsigned pos = i * 6u;
            uint8_t id = pt[pos] >> 3;
            uint8_t st = pt[pos] & 0x07u;
            if (id == 0 || id > 10) continue;
            if (st != 1 && st != 2) continue;
            uint32_t x = (static_cast<uint32_t>(pt[pos + 1]) << 4) | (pt[pos + 3] >> 4);
            uint32_t y = (static_cast<uint32_t>(pt[pos + 2]) << 4) | (pt[pos + 3] & 0x0Fu);
            if (x > tc.absX || y > tc.absY) continue;
            int nx = static_cast<int>((static_cast<uint64_t>(x) * 30479u) / tc.absX);
            int ny = static_cast<int>((static_cast<uint64_t>(y) * 20319u) / tc.absY);
            if (nx < 0) nx = 0; else if (nx > 30479) nx = 30479;
            if (ny < 0) ny = 0; else if (ny > 20319) ny = 20319;
            ids[cnt] = static_cast<int>(id - 1);
            xs[cnt]  = nx;
            ys[cnt]  = ny;
            ++cnt;
        }
        y700_touch_frames = y700_touch_frames + 1;
        if(heldDark333 || quiet251 || swallow251){
            if(cnt)yPanel251[5]=yPanel251[5]+1;
            swallow251=cnt!=0;
            cnt=0;
        }
        if (cnt > 0 || hadContacts) {
            if (cnt && !hadContacts) {
                uint64_t now;
                __asm__ volatile("mrs %0, cntvct_el0" : "=r"(now));
                if (!__atomic_fetch_add(&contactStarts,1u,__ATOMIC_RELAXED)) __atomic_store_n(&firstTouch,now,__ATOMIC_RELAXED);
                __atomic_store_n(&lastTouch,now,__ATOMIC_RELAXED);
            }
            if(!cnt) {
                uint64_t end;
                __asm__ volatile("mrs %0, cntvct_el0" : "=r"(end));
                __atomic_store_n(&heldMs,(unsigned)((end-__atomic_load_n(&lastTouch,__ATOMIC_RELAXED))*1000/freq),__ATOMIC_RELAXED);
                __atomic_fetch_add(&lifts,1u,__ATOMIC_RELAXED);
                if(pin) __atomic_fetch_add(&polledLifts,1u,__ATOMIC_RELAXED);
            }
            if(!cnt && heldMs>longest)longest=heldMs;
            bool stateChanged = (cnt != pubCnt) || (cnt == 0) || !hadContacts;
            if (!stateChanged && cnt == 1 && ids[0] == pubIds[0] && (tNow() - lastHidTs) < (freq * 25ull) / 1000ull) {
                int jdx = xs[0] - pubXs[0]; if (jdx < 0) jdx = -jdx;
                int jdy = ys[0] - pubYs[0]; if (jdy < 0) jdy = -jdy;
                if ((jdx > 12000 || jdy > 8000) && glitchSkip == 0) {
                    glitchSkip = 1;
                    IOSleep(1);
                    continue;
                }
            }
            glitchSkip = 0;
            bool moved = false;
            if (!stateChanged) {
                for (unsigned i = 0; i < cnt; ++i) {
                    if (ids[i] != pubIds[i]) { stateChanged = true; break; }
                    int dx = xs[i] - pubXs[i]; if (dx < 0) dx = -dx;
                    int dy = ys[i] - pubYs[i]; if (dy < 0) dy = -dy;
                    if (dx > 8 || dy > 8) moved = true;
                }
            }
            uint64_t nowTs = tNow();
            if(stateChanged) {
                if(!cnt && deferred && !failed && !marker && !bottomLocked)
                    publishContacts(1,&deferredId,&deferredX,&deferredY);
                firstMove=true;
                deferred=false;
            }
            if(bottom141 && cnt==0 && !failed && !marker && y144-ay144>3000) {
                bottom144[1]=(unsigned)((nowTs-bottomStart141)*1000/freq);
                bottom144[2]=(unsigned)((nowTs-lastMotion144)*1000/freq);
                bottom144[3]=(unsigned)((y144-ay144)*100/20320);
                bottom144[4]=(unsigned)((x144>ax144?x144-ax144:ax144-x144)*100/30480);
                bottom144[0]=bottom144[0]+1;
            }
            if(bottom141 && cnt==1) {
                // b154: Tuned for 240Hz hardware IRQ (~1.0mm enter after 50ms, ~1.4mm hold hysteresis, no slow-drag false lock).
                const int thrX = bottomLocked ? 240 : 160;
                const int thrY = bottomLocked ? 170 : 120;
                const int refX = bottomLocked ? lockX : ax144;
                const int refY = bottomLocked ? lockY : ay144;
                if(xs[0]-refX>thrX || refX-xs[0]>thrX || ys[0]-refY>thrY || refY-ys[0]>thrY) {
                    ax144=xs[0]; ay144=ys[0]; lastMotion144=nowTs;
                    bottomLocked=false;
                }
            }
            if(cnt!=1 || stateChanged) {
                bottom141=!hadContacts && cnt==1 && ys[0]>=19840;
                bottomLocked=false;
                if(bottom141){x144=ax144=xs[0];y144=ay144=ys[0];lastMotion144=nowTs;}
                bottomStart141=nowTs;
            }
            // b150: Lock to current published (pubXs[0], pubYs[0]) with zero snap-back jump
            // once the finger pauses within +-1.5mm for >=45ms, emitting pure mask=0 hold frames.
            if(!stateChanged && cnt==1 && bottom141 && !failed && !marker &&
               ay144 < 18500 && (nowTs - bottomStart141) < freq * 3) {
                if(!bottomLocked && (nowTs - lastMotion144) >= (freq * 50ull) / 1000ull) {
                    bottomLocked = true;
                    lockX = pubXs[0];
                    lockY = pubYs[0];
                }
                if(bottomLocked) {
                    xs[0] = lockX;
                    ys[0] = lockY;
                    moved = false;
                }
            } else {
                bottomLocked = false;
            }
            bool shouldSend=stateChanged;
            if(!stateChanged && cnt==1) {
                // Start a drag immediately, then accept moves at the panel cadence.
                // Allow 1 ms of timestamp jitter at 120 Hz. Never wait for a flip.
                shouldSend=moved && (firstMove || nowTs-lastHidTs >= minHidTicks);
                // Preserve real samples while a bottom-edge swipe slows to a stop.
                // Never generate a touch without a fresh, valid controller report.
                if(bottom141 && !failed && !marker && ys[0]<18500 &&
                   nowTs-bottomStart141<freq*3 && nowTs-lastHidTs>=(bottomLocked ? freq/120 : freq/60))
                    shouldSend=true;
                if(shouldSend)firstMove=false;
                deferred=moved && !shouldSend;
                if(deferred){deferredId=ids[0];deferredX=xs[0];deferredY=ys[0];}
            } else if(!stateChanged && moved) {
                shouldSend=(nowTs-lastHidTs)>=minHidTicks;
            }
            if (shouldSend) {
                tStage = 4;
                uint64_t hidStart = nowTs;
                publishContacts(cnt, ids, xs, ys);
                uint64_t hidDone = tNow();
                unsigned hidMs = (unsigned)((hidDone - hidStart) * 1000 / freq);
                if (hidMs > hidMax) hidMax = hidMs;
                lastHidTs = hidStart;
                pubCnt = cnt;
                for (unsigned i = 0; i < cnt && i < 10; ++i) {
                    pubIds[i] = ids[i]; pubXs[i] = xs[i]; pubYs[i] = ys[i];
                }
                tStage = 5;
            }
            releaseRetries = cnt ? 0 : 3;
            if (!cnt && native_hid_input_results[6] != 0) __atomic_fetch_add(&releaseFailures, 1u, __ATOMIC_RELAXED);
            hadContacts = (cnt > 0);
            lastCnt = cnt;
            if (cnt > 0) { lastX = xs[0]; lastY = ys[0]; }
            if (pin != 0 && hadContacts) lastIrqTs = tNow();
        }
        touchSleep(hadContacts);
    }
}
} // namespace

extern "C" void y700_touch_start(void) {
    unsigned enable = 0;
    if (!PE_parse_boot_argn("touch", &enable, sizeof(enable)) || enable == 0) return;
    static volatile uint32_t started = 0;
    if (__atomic_exchange_n(&started, 1u, __ATOMIC_ACQ_REL) != 0) return;
    unsigned usbEn = 0;
    if (PE_parse_boot_argn("qcom-usb-debug", &usbEn, sizeof(usbEn)) && usbEn != 0 && &qcom_usb_debug_init) {
        thread_t uth = nullptr;
        if (kernel_thread_start(qcomUsbThread, nullptr, &uth) == KERN_SUCCESS) {
            thread_deallocate(uth);
        }
    }
    thread_t th = nullptr;
    thread_t mt=nullptr;
    if(kernel_thread_start(mot261::motion261,nullptr,&mt)==KERN_SUCCESS)thread_deallocate(mt);
    if (kernel_thread_start(touchThread, nullptr, &th) == KERN_SUCCESS) {
        thread_deallocate(th);
    }
}
