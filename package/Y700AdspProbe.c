#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <sys/types.h>
#include <sys/vnode.h>
#include <sys/fcntl.h>
#include <sys/uio.h>
#include <sys/errno.h>
#include <kern/thread.h>
#include <kern/clock.h>
#include <kern/sched_prim.h>
#include <machine/machine_routines.h>
#include <vm/vm_kern.h>
#include <libkern/libkern.h>
#include <pexpert/pexpert.h>
#include "SmmuBypass.h"

extern size_t qcom_usb_debug_write(const void *buf, size_t len) __attribute__((weak_import));
extern uint64_t kvtophys(vm_offset_t va);
extern vm_map_t kernel_map;
extern vm_offset_t ml_io_map(vm_offset_t phys_addr, vm_size_t size);
extern void bcopy_phys(addr64_t from, addr64_t to, vm_size_t bytes);
extern boolean_t ml_set_interrupts_enabled(boolean_t enable);
extern kern_return_t thread_terminate(thread_t thread);
extern int y700_audio_bridge_start(void **ctl_out, int16_t **ring_out, volatile uint32_t **want_out);
extern uint64_t y700_audio_now_ticks(void);
extern void y700_audio_bridge_stats(int32_t out[6]);

typedef struct {
    uint32_t magic, version;
    uint32_t rate, out_channels, in_channels, period_frames, ring_frames, lead_frames;
    volatile uint32_t state;
    volatile uint32_t effects_mode;
    uint64_t ticks_per_frame_q32;
    volatile uint64_t out_anchor_host, in_anchor_host;
    volatile uint64_t out_frames, in_frames;
    volatile uint32_t out_late, in_late;
    volatile uint32_t out_seq, in_seq;
    volatile uint64_t out_written;
    volatile uint64_t in_written;
    volatile uint64_t out_written_host;
    volatile uint32_t out_holes;
    volatile uint32_t volume_gain_q24;
} Y700AudioCtl;

#define Y700_SMEM_BASE      0x80900000ULL
#define Y700_SMEM_MAP_SIZE  0x00002000ULL
#define Y700_ADSP_BASE      0x8A100000ULL
#define Y700_ADSP_SIZE      0x01D00000ULL
#define Y700_ADSP_PAS_ID    1u
#define Y700_ADSP_FW_PATH   "/private/var/ngpu/firmware/audio/adsp.mbn"

#define QCOM_SCM_SVC_PIL          0x02u
#define QCOM_SCM_PAS_INIT_IMAGE   1u
#define QCOM_SCM_PAS_MEM_SETUP    2u
#define QCOM_SCM_PAS_AUTH_RESET   5u

#define QCOM_MDT_MAX_PHDRS  64u
#define PT_LOAD             1u
#define PF_MASKOS           0x0ff00000u
#define PF_TYPE_MASK        0x07000000u
#define PF_TYPE_HASH        0x02000000u

typedef struct {
    uint8_t  e_ident[16];
    uint16_t e_type;
    uint16_t e_machine;
    uint32_t e_version;
    uint32_t e_entry;
    uint32_t e_phoff;
    uint32_t e_shoff;
    uint32_t e_flags;
    uint16_t e_ehsize;
    uint16_t e_phentsize;
    uint16_t e_phnum;
    uint16_t e_shentsize;
    uint16_t e_shnum;
    uint16_t e_shstrndx;
} Y700Elf32Ehdr;

typedef struct {
    uint32_t p_type;
    uint32_t p_offset;
    uint32_t p_vaddr;
    uint32_t p_paddr;
    uint32_t p_filesz;
    uint32_t p_memsz;
    uint32_t p_flags;
    uint32_t p_align;
} Y700Elf32Phdr;

typedef struct {
    int64_t  a0;
    uint64_t a1;
} Y700ScmRes;

static int g_adsp_started = 0;

/* b396/b397: optional burn-in tone injected by the ring pump when CoreAudio is idle.
 * b397 default OFF (b396's 47% 440Hz tone was too loud for the user).
 * Runtime override: yb=<percent 1..100>, yhz=<hz>, ybs=<seconds>. */
static uint32_t g_y700_burn_pct = 0u;
static uint32_t g_y700_burn_hz = 440u;
static uint32_t g_y700_burn_secs = 20u;

#define Y700_SMEM_SIZE         0x00200000u
#define Y700_SMEM_TOC_MAGIC    0x434f5424u  /* "$TOC" */
#define Y700_SMEM_PART_MAGIC   0x54525024u  /* "$PRT" */
#define Y700_SMEM_CANARY       0xa5a5u
#define Y700_SMEM_TOC_HDR      32u
#define Y700_SMEM_TOC_ENT      48u
#define Y700_SMEM_PART_HDR     32u
#define Y700_SMEM_ENT          16u
#define Y700_SMEM_HOST_APPS    0u
#define Y700_SMEM_HOST_GLOBAL  0xfffeu
#define Y700_ADSP_REMOTE_PID   2u
#define Y700_SMEM_ITEM_IN      443u
#define Y700_SMEM_ITEM_OUT     429u
#define Y700_SMEM_ITEM_GDESC   478u
#define Y700_SMEM_ITEM_GTX     479u
#define Y700_SMEM_ITEM_GRX     480u
#define Y700_SMEM_ITEM_CRASH   423u
#define Y700_SMP2P_MAGIC       0x504d5324u  /* "$SMP" */
#define Y700_TCSR_MUTEX_BASE   0x01f43000ULL
#define Y700_IPCC_BASE         0x00408000ULL
#define Y700_IPCC_SEND_OFF     0x0cu
#define Y700_IPCC_LPASS_GLINK  ((3u << 16) | 0u)
#define Y700_IPCC_LPASS_SMP2P  ((3u << 16) | 2u)
#define Y700_SMP2P_ITEM_BYTES  340u
#define Y700_GLINK_FIFO_BYTES  0x4000u

typedef struct {
    uint32_t offset;
    uint32_t size;
    uint32_t cacheline;
    uint32_t free_uncached;
    uint32_t free_cached;
    uint16_t host0;
    uint16_t host1;
} Y700SmemPart;

static void adsp_log(const char *msg);
static void adsp_sleep_ms(uint32_t ms);

static int
smem_read_phys(vm_offset_t scratch_va, uint64_t scratch_pa, uint32_t smem_off, void *out, uint32_t len)
{
    if (!scratch_va || !scratch_pa || !out || len == 0 || len > 4096u) return -1;
    if (smem_off >= Y700_SMEM_SIZE || len > Y700_SMEM_SIZE - smem_off) return -2;
    /* bcopy_phys requires 64-byte aligned transfer on uncached/device memory */
    uint32_t base_off = smem_off & ~63u;
    uint32_t delta = smem_off - base_off;
    uint32_t xfer = (delta + len + 63u) & ~63u;
    if (xfer > 4096u) return -3;
    if (base_off + xfer > Y700_SMEM_SIZE) return -4;
    bcopy_phys((addr64_t)(Y700_SMEM_BASE + base_off), (addr64_t)scratch_pa, (vm_size_t)xfer);
    __asm__ volatile("dsb sy" ::: "memory");
    memcpy(out, (const uint8_t *)scratch_va + delta, len);
    return 0;
}

static uint32_t
smem_r32(vm_offset_t sva, uint64_t spa, uint32_t off)
{
    uint32_t v = 0xffffffffu;
    if (smem_read_phys(sva, spa, off, &v, 4u) != 0) return 0xffffffffu;
    return v;
}

static int
smem_find_part(vm_offset_t sva, uint64_t spa, uint16_t h_a, uint16_t h_b, uint32_t *ver_out, Y700SmemPart *out)
{
    uint32_t toc = Y700_SMEM_SIZE - 0x1000u;
    uint32_t magic = smem_r32(sva, spa, toc);
    uint32_t ver   = smem_r32(sva, spa, toc + 4u);
    uint32_t cnt   = smem_r32(sva, spa, toc + 8u);
    if (ver_out) *ver_out = ver;
    if (magic != Y700_SMEM_TOC_MAGIC || ver != 1u || cnt > (0x1000u - Y700_SMEM_TOC_HDR) / Y700_SMEM_TOC_ENT) {
        return -1;
    }
    for (uint32_t i = 0; i < cnt; i++) {
        uint32_t e = toc + Y700_SMEM_TOC_HDR + i * Y700_SMEM_TOC_ENT;
        uint32_t off = smem_r32(sva, spa, e);
        uint32_t sz  = smem_r32(sva, spa, e + 4u);
        uint32_t hosts = smem_r32(sva, spa, e + 12u);
        uint32_t cl  = smem_r32(sva, spa, e + 16u);
        uint16_t h0 = (uint16_t)(hosts & 0xffffu);
        uint16_t h1 = (uint16_t)(hosts >> 16);
        if (!off || !sz) continue;
        if (!((h0 == h_a && h1 == h_b) || (h0 == h_b && h1 == h_a))) continue;
        if (off >= toc || sz > toc - off || sz < Y700_SMEM_PART_HDR + 2u * Y700_SMEM_ENT || (off & 7u)) return -3;
        if (smem_r32(sva, spa, off) != Y700_SMEM_PART_MAGIC) return -3;
        uint32_t fu = smem_r32(sva, spa, off + 12u);
        uint32_t fc = smem_r32(sva, spa, off + 16u);
        out->offset = off;
        out->size = sz;
        out->cacheline = cl ? cl : 8u;
        out->free_uncached = fu;
        out->free_cached = fc;
        out->host0 = h0;
        out->host1 = h1;
        return 0;
    }
    return -2;
}

static int
smem_find_item(vm_offset_t sva, uint64_t spa, const Y700SmemPart *p, uint16_t item, uint32_t *off_out, uint32_t *sz_out)
{
    uint32_t end = smem_r32(sva, spa, p->offset + 12u);
    if (end < Y700_SMEM_PART_HDR || end > p->size) return -4;
    uint32_t at = Y700_SMEM_PART_HDR;
    for (unsigned guard = 0; guard < 256u && at + Y700_SMEM_ENT <= end; guard++) {
        uint32_t w0 = smem_r32(sva, spa, p->offset + at);
        uint32_t bytes = smem_r32(sva, spa, p->offset + at + 4u);
        uint32_t pads = smem_r32(sva, spa, p->offset + at + 8u);
        if ((w0 & 0xffffu) != Y700_SMEM_CANARY) return -4;
        uint32_t pad_hdr = pads >> 16;
        uint32_t pad_data = pads & 0xffffu;
        if ((uint64_t)at + Y700_SMEM_ENT + pad_hdr + bytes > end) return -4;
        if ((w0 >> 16) == item) {
            if (pad_data > bytes) return -4;
            *off_out = p->offset + at + Y700_SMEM_ENT + pad_hdr;
            *sz_out = bytes - pad_data;
            return 0;
        }
        at += Y700_SMEM_ENT + pad_hdr + bytes;
    }
    /* Search cached items growing down from end of partition */
    uint32_t cl = p->cacheline ? p->cacheline : 8u;
    uint32_t hdr = (Y700_SMEM_ENT + cl - 1u) & ~(cl - 1u);
    uint32_t last = smem_r32(sva, spa, p->offset + 16u);
    if (p->size >= hdr && last <= p->size) {
        uint32_t e = p->size - hdr;
        for (unsigned guard = 0; guard < 256u && e > last; guard++) {
            uint32_t w0 = smem_r32(sva, spa, p->offset + e);
            uint32_t bytes = smem_r32(sva, spa, p->offset + e + 4u);
            uint32_t pads = smem_r32(sva, spa, p->offset + e + 8u);
            if ((w0 & 0xffffu) != Y700_SMEM_CANARY || bytes > e || (pads & 0xffffu) > bytes) break;
            if ((w0 >> 16) == item) {
                *off_out = p->offset + e - bytes;
                *sz_out = bytes - (pads & 0xffffu);
                return 0;
            }
            if (bytes + hdr > e) break;
            e -= bytes + hdr;
        }
    }
    return -7;
}

static int
smem_alloc_part_va(volatile uint8_t *pva, uint32_t part_sz, uint16_t item, uint32_t req_bytes, uint32_t *rel_off_out)
{
    uint32_t aligned = (req_bytes + 7u) & ~7u;
    uint32_t end = *(volatile uint32_t *)(pva + 12u);
    uint32_t cached = *(volatile uint32_t *)(pva + 16u);
    uint32_t at = Y700_SMEM_PART_HDR;
    if (end < Y700_SMEM_PART_HDR || end > cached || cached > part_sz) return -3;
    for (unsigned g = 0; g < 256u && at + Y700_SMEM_ENT <= end; g++) {
        uint32_t w0 = *(volatile uint32_t *)(pva + at);
        uint32_t sz = *(volatile uint32_t *)(pva + at + 4u);
        uint32_t pads = *(volatile uint32_t *)(pva + at + 8u);
        if ((w0 & 0xffffu) != Y700_SMEM_CANARY) return -4;
        uint32_t pad_hdr = pads >> 16;
        if ((uint64_t)at + Y700_SMEM_ENT + pad_hdr + sz > end) return -4;
        if ((w0 >> 16) == item) {
            if (rel_off_out) *rel_off_out = at + Y700_SMEM_ENT + pad_hdr;
            return 1; /* already exists */
        }
        at += Y700_SMEM_ENT + pad_hdr + sz;
    }
    if (at != end) return -4;
    if (aligned > cached || end + Y700_SMEM_ENT + aligned > cached) return -6;
    /* Zero payload and write entry header */
    volatile uint32_t *dst = (volatile uint32_t *)(pva + at + Y700_SMEM_ENT);
    for (uint32_t i = 0; i < aligned / 4u; i++) dst[i] = 0;
    *(volatile uint32_t *)(pva + at + 0u) = (uint32_t)Y700_SMEM_CANARY | ((uint32_t)item << 16);
    *(volatile uint32_t *)(pva + at + 4u) = aligned;
    *(volatile uint32_t *)(pva + at + 8u) = (aligned - req_bytes) & 0xffffu;
    *(volatile uint32_t *)(pva + at + 12u) = 0u;
    __asm__ volatile("dmb sy" ::: "memory");
    *(volatile uint32_t *)(pva + 12u) = at + Y700_SMEM_ENT + aligned;
    __asm__ volatile("dmb sy" ::: "memory");
    if (rel_off_out) *rel_off_out = at + Y700_SMEM_ENT;
    return 0;
}

static void
ipcc_ring(uintptr_t ipcc_va, uint32_t id)
{
    if (ipcc_va) {
        __asm__ volatile("dmb sy" ::: "memory");
        *(volatile uint32_t *)(ipcc_va + Y700_IPCC_SEND_OFF) = id;
        __asm__ volatile("dsb sy" ::: "memory");
    }
}

static void
glink_tx_cmd(volatile uint8_t *pva, uint32_t tx_rel, uint32_t tx_sz, volatile uint32_t *d,
             uintptr_t ipcc_va, const void *bytes, uint32_t len)
{
    uint32_t aligned = (len + 7u) & ~7u;
    uint32_t head = d[1] % tx_sz;
    const uint8_t *src = (const uint8_t *)bytes;
    for (uint32_t i = 0; i < aligned; i++) {
        uint8_t b = (i < len) ? src[i] : 0u;
        pva[tx_rel + ((head + i) % tx_sz)] = b;
    }
    __asm__ volatile("dmb sy" ::: "memory");
    d[1] = (head + aligned) % tx_sz;
    ipcc_ring(ipcc_va, Y700_IPCC_LPASS_GLINK);
}

static void
glink_tx_u32x2(volatile uint8_t *pva, uint32_t tx_rel, uint32_t tx_sz, volatile uint32_t *d,
               uintptr_t ipcc_va, uint16_t cmd, uint16_t param1, uint32_t param2)
{
    uint32_t w[2];
    w[0] = (uint32_t)cmd | ((uint32_t)param1 << 16);
    w[1] = param2;
    glink_tx_cmd(pva, tx_rel, tx_sz, d, ipcc_va, w, 8u);
}

static void
glink_tx_open(volatile uint8_t *pva, uint32_t tx_rel, uint32_t tx_sz, volatile uint32_t *d,
              uintptr_t ipcc_va, uint16_t lcid, const char *name)
{
    uint32_t nlen = (uint32_t)strlen(name) + 1u; /* include NUL */
    if (nlen > 40u) nlen = 40u;
    uint8_t buf[64];
    memset(buf, 0, sizeof(buf));
    uint32_t w0 = 2u | ((uint32_t)lcid << 16); /* CMD_OPEN = 2 */
    memcpy(buf + 0, &w0, 4u);
    memcpy(buf + 4, &nlen, 4u);
    memcpy(buf + 8, name, nlen);
    glink_tx_cmd(pva, tx_rel, tx_sz, d, ipcc_va, buf, 8u + nlen);
}

static void
glink_tx_intent(volatile uint8_t *pva, uint32_t tx_rel, uint32_t tx_sz, volatile uint32_t *d,
                uintptr_t ipcc_va, uint16_t lcid, uint32_t count, uint32_t isz)
{
    uint32_t buf[2 + 8];
    if (count > 4u) count = 4u;
    buf[0] = 5u | ((uint32_t)lcid << 16); /* CMD_INTENT = 5 */
    buf[1] = count;
    for (uint32_t i = 0; i < count; i++) {
        buf[2 + i * 2] = isz;
        buf[3 + i * 2] = i + 1u; /* liid = 1..count */
    }
    glink_tx_cmd(pva, tx_rel, tx_sz, d, ipcc_va, buf, (2u + count * 2u) * 4u);
}

static void
glink_tx_apr_pkt(volatile uint8_t *pva, uint32_t tx_rel, uint32_t tx_sz, volatile uint32_t *d,
                 uintptr_t ipcc_va, uint16_t lcid, uint32_t riid,
                 uint8_t dest_svc, uint32_t opcode, uint32_t token,
                 const void *payload, uint32_t plen)
{
    if (plen > 220u) plen = 220u;
    uint32_t apr_sz = 20u + plen;
    uint8_t pkt[16u + 20u + 220u];
    memset(pkt, 0, 16u + apr_sz);
    uint32_t w0 = 9u | ((uint32_t)lcid << 16); /* CMD_TX_DATA = 9 */
    uint32_t zero = 0u;
    memcpy(pkt + 0,  &w0,     4u);
    memcpy(pkt + 4,  &riid,   4u);
    memcpy(pkt + 8,  &apr_sz, 4u);
    memcpy(pkt + 12, &zero,   4u);
    uint8_t *a = pkt + 16;
    a[0] = 0x50u; a[1] = 0x02u; /* SEQ_CMD, hdr_words=5, ver=0 */
    a[2] = (uint8_t)(apr_sz & 0xffu);
    a[3] = (uint8_t)((apr_sz >> 8) & 0xffu);
    a[4] = dest_svc; a[5] = 5u; a[6] = 0u; a[7] = 0u; /* src: APPS */
    a[8] = dest_svc; a[9] = 4u; a[10] = 0u; a[11] = 0u; /* dst: ADSP */
    memcpy(a + 12, &token,  4u);
    memcpy(a + 16, &opcode, 4u);
    if (plen && payload) memcpy(a + 20, payload, plen);
    glink_tx_cmd(pva, tx_rel, tx_sz, d, ipcc_va, pkt, 16u + apr_sz);
}

static void
glink_tx_apr_ping(volatile uint8_t *pva, uint32_t tx_rel, uint32_t tx_sz, volatile uint32_t *d,
                  uintptr_t ipcc_va, uint16_t lcid, uint32_t riid, uint32_t opcode, uint32_t token)
{
    glink_tx_apr_pkt(pva, tx_rel, tx_sz, d, ipcc_va, lcid, riid, 3u, opcode, token, NULL, 0u);
}

typedef struct {
    uintptr_t p0;
    uintptr_t cb_va;
    unsigned  cb_off;
} Y700SmmuCtx;

static uint32_t
y700_smmu_rd(void *ctx, unsigned off)
{
    Y700SmmuCtx *c = (Y700SmmuCtx *)ctx;
    if (off < 0x2000u) return *(volatile uint32_t *)(c->p0 + off);
    if (off >= c->cb_off && off < c->cb_off + 0x1000u && c->cb_va) {
        return *(volatile uint32_t *)(c->cb_va + (off - c->cb_off));
    }
    uintptr_t va = (uintptr_t)ml_io_map(0x15000000ULL + (off & ~0xfffu), 0x1000u);
    if (!va) return 0xffffffffu;
    c->cb_off = off & ~0xfffu;
    c->cb_va = va;
    return *(volatile uint32_t *)(va + (off & 0xfffu));
}

static void
y700_smmu_wr(void *ctx, unsigned off, uint32_t val)
{
    Y700SmmuCtx *c = (Y700SmmuCtx *)ctx;
    if (off < 0x2000u) {
        *(volatile uint32_t *)(c->p0 + off) = val;
    } else if (off >= c->cb_off && off < c->cb_off + 0x1000u && c->cb_va) {
        *(volatile uint32_t *)(c->cb_va + (off - c->cb_off)) = val;
    } else {
        uintptr_t va = (uintptr_t)ml_io_map(0x15000000ULL + (off & ~0xfffu), 0x1000u);
        if (va) {
            c->cb_off = off & ~0xfffu;
            c->cb_va = va;
            *(volatile uint32_t *)(va + (off & 0xfffu)) = val;
        }
    }
    __asm__ volatile("dsb sy" ::: "memory");
}

static int
y700_smmu_bypass_audio(uint64_t dma_pa, uint64_t bytes)
{
    /* Map only the first 8 KiB (IDR/SMR/S2CR/CBAR/CBA2R); cb page mapped lazily (4 KiB) to avoid IO submap exhaustion. */
    uintptr_t p0 = (uintptr_t)ml_io_map(0x15000000ULL, 0x2000u);
    if (!p0) {
        adsp_log("ADSP700 smmu_map_fail\n");
        return -1;
    }
    Y700SmmuCtx ctx = { p0, 0, 0xffffffffu };
    struct smmu_io io = { &ctx, y700_smmu_rd, y700_smmu_wr };
    static const uint16_t sids[1] = { 0x1801u };
    int ok = 0;
    for (unsigned i = 0; i < 1u; i++) {
        struct smmu_plan plan = smmu_plan_bypass(&io, sids[i], dma_pa, bytes);
        const char *err = plan.error ? plan.error : smmu_configure_bypass(&io, &plan, sids[i]);
        char b[160];
        snprintf(b, sizeof(b), "ADSP700 smmu sid=0x%04x slot=%u bank=%u reuse=%d err=%s\n",
                 sids[i], plan.slot, plan.bank, plan.reuse, err ? err : "OK");
        adsp_log(b);
        if (!err) ok |= (1 << i);
    }
    return ok;
}

static void
y700_send_tone_step(volatile uint8_t *pva, uint32_t tx_rel, uint32_t tx_sz,
                    volatile uint32_t *d, uintptr_t ipcc_va,
                    uint16_t lcid, uint32_t riid, unsigned step,
                    uint16_t copp_id, uint64_t pcm_pa, uint32_t pcm_bytes, uint32_t mm_handle)
{
    uint16_t sess_port = 0x0101u; /* session 1, stream 1 */
    if (step == 3u) {
        /* ADM_CMD_DEVICE_OPEN_V5 (0x00010326) -> PRI_MI2S_RX (0x1000), NULL_COPP (0x00010314) */
        uint8_t pl[28];
        memset(pl, 0, sizeof(pl));
        uint16_t flags = 0u, mode = 1u /* RX_PATH_COPP */, ep1 = 0x1000u, ep2 = 0u;
        uint32_t topo = 0x00010314u;
        uint16_t nch = 2u, bw = 16u;
        uint32_t sr = 48000u;
        memcpy(pl + 0,  &flags, 2u);
        memcpy(pl + 2,  &mode,  2u);
        memcpy(pl + 4,  &ep1,   2u);
        memcpy(pl + 6,  &ep2,   2u);
        memcpy(pl + 8,  &topo,  4u);
        memcpy(pl + 12, &nch,   2u);
        memcpy(pl + 14, &bw,    2u);
        memcpy(pl + 16, &sr,    4u);
        pl[20] = 1u; pl[21] = 2u; /* FL, FR */
        glink_tx_apr_pkt(pva, tx_rel, tx_sz, d, ipcc_va, lcid, riid,
                         8u /* ADM */, 0x00010326u, 0x41444d31u, pl, sizeof(pl));
        adsp_log("ADSP700 tone_tx[3] ADM_OPEN_V5 port=0x1000\n");
    } else if (step == 4u) {
        /* ASM_STREAM_CMD_OPEN_WRITE_V3 (0x00010DB3) -> session 1, stream 1, LPCM 16b */
        uint8_t pkt[16u + 20u + 16u];
        memset(pkt, 0, sizeof(pkt));
        uint32_t w0 = 9u | ((uint32_t)lcid << 16), apr_sz = 36u, zero = 0u;
        memcpy(pkt + 0, &w0, 4u); memcpy(pkt + 4, &riid, 4u);
        memcpy(pkt + 8, &apr_sz, 4u); memcpy(pkt + 12, &zero, 4u);
        uint8_t *a = pkt + 16u;
        a[0] = 0x50u; a[1] = 0x02u; a[2] = 36u; a[3] = 0u;
        a[4] = 7u; a[5] = 5u; memcpy(a + 6, &sess_port, 2u);
        a[8] = 7u; a[9] = 4u; memcpy(a + 10, &sess_port, 2u);
        uint32_t tok = 0x41534d31u, op = 0x00010db3u;
        memcpy(a + 12, &tok, 4u); memcpy(a + 16, &op, 4u);
        uint32_t mflags = 0u, topo = 0x00010c68u, fmt = 0x00010da5u;
        uint16_t sink = 0u, bits = 16u;
        memcpy(a + 20, &mflags, 4u);
        memcpy(a + 24, &sink,   2u);
        memcpy(a + 26, &bits,   2u);
        memcpy(a + 28, &topo,   4u);
        memcpy(a + 32, &fmt,    4u);
        glink_tx_cmd(pva, tx_rel, tx_sz, d, ipcc_va, pkt, sizeof(pkt));
        adsp_log("ADSP700 tone_tx[4] ASM_OPEN_WRITE_V3 sess=1\n");
    } else if (step == 5u) {
        /* ADM_CMD_MATRIX_MAP_ROUTINGS_V5 (0x00010325) */
        uint8_t pl[16];
        memset(pl, 0, sizeof(pl));
        uint32_t mid = 0u /* RX */, ns = 1u;
        uint16_t sid = 1u, nc = 1u;
        memcpy(pl + 0,  &mid,     4u);
        memcpy(pl + 4,  &ns,      4u);
        memcpy(pl + 8,  &sid,     2u);
        memcpy(pl + 10, &nc,      2u);
        memcpy(pl + 12, &copp_id, 2u);
        glink_tx_apr_pkt(pva, tx_rel, tx_sz, d, ipcc_va, lcid, riid,
                         8u /* ADM */, 0x00010325u, 0x41444d32u, pl, sizeof(pl));
        char b[96];
        snprintf(b, sizeof(b), "ADSP700 tone_tx[5] ADM_MAP sess=1->copp=%u\n", copp_id);
        adsp_log(b);
    } else if (step == 6u) {
        /* ASM_CMD_SHARED_MEM_MAP_REGIONS (0x00010D92) */
        uint8_t pl[20];
        memset(pl, 0, sizeof(pl));
        uint16_t pool = 3u /* SHMEM8_4K_POOL */, nreg = 1u;
        uint32_t pflag = 0u;
        uint32_t lsw = (uint32_t)(pcm_pa & 0xffffffffu);
        uint32_t msw = 1u; /* SM8250 q6asmdai stream index: 0x1801 & 0xf = 1 */
        memcpy(pl + 0,  &pool,      2u);
        memcpy(pl + 2,  &nreg,      2u);
        memcpy(pl + 4,  &pflag,     4u);
        memcpy(pl + 8,  &lsw,       4u);
        memcpy(pl + 12, &msw,       4u);
        memcpy(pl + 16, &pcm_bytes, 4u);
        glink_tx_apr_pkt(pva, tx_rel, tx_sz, d, ipcc_va, lcid, riid,
                         7u /* ASM */, 0x00010d92u, 0x41534d32u, pl, sizeof(pl));
        char b[96];
        snprintf(b, sizeof(b), "ADSP700 tone_tx[6] ASM_MEM_MAP pa=%08x sz=%u\n", lsw, pcm_bytes);
        adsp_log(b);
    } else if (step == 7u) {
        /* ASM_DATA_CMD_MEDIA_FMT_UPDATE_V2 (0x00010D98) -> 48k/16b/2ch signed */
        uint8_t pkt[16u + 20u + 24u];
        memset(pkt, 0, sizeof(pkt));
        uint32_t w0 = 9u | ((uint32_t)lcid << 16), apr_sz = 44u, zero = 0u;
        memcpy(pkt + 0, &w0, 4u); memcpy(pkt + 4, &riid, 4u);
        memcpy(pkt + 8, &apr_sz, 4u); memcpy(pkt + 12, &zero, 4u);
        uint8_t *a = pkt + 16u;
        a[0] = 0x50u; a[1] = 0x02u; a[2] = 44u; a[3] = 0u;
        a[4] = 7u; a[5] = 5u; memcpy(a + 6, &sess_port, 2u);
        a[8] = 7u; a[9] = 4u; memcpy(a + 10, &sess_port, 2u);
        uint32_t tok = 0x41534d33u, op = 0x00010d98u;
        memcpy(a + 12, &tok, 4u); memcpy(a + 16, &op, 4u);
        uint32_t fsz = 20u, sr = 48000u;
        uint16_t ch = 2u, bps = 16u, is_sig = 1u;
        memcpy(a + 20, &fsz, 4u);
        memcpy(a + 24, &ch,  2u);
        memcpy(a + 26, &bps, 2u);
        memcpy(a + 28, &sr,  4u);
        memcpy(a + 32, &is_sig, 2u);
        a[36] = 1u; a[37] = 2u; /* FL, FR */
        glink_tx_cmd(pva, tx_rel, tx_sz, d, ipcc_va, pkt, sizeof(pkt));
        adsp_log("ADSP700 tone_tx[7] ASM_MEDIA_FMT 48k/16b/2ch\n");
    } else if (step == 8u) {
        /* ASM_SESSION_CMD_RUN_V2 (0x00010DAA) */
        uint8_t pkt[16u + 20u + 12u];
        memset(pkt, 0, sizeof(pkt));
        uint32_t w0 = 9u | ((uint32_t)lcid << 16), apr_sz = 32u, zero = 0u;
        memcpy(pkt + 0, &w0, 4u); memcpy(pkt + 4, &riid, 4u);
        memcpy(pkt + 8, &apr_sz, 4u); memcpy(pkt + 12, &zero, 4u);
        uint8_t *a = pkt + 16u;
        a[0] = 0x50u; a[1] = 0x02u; a[2] = 32u; a[3] = 0u;
        a[4] = 7u; a[5] = 5u; memcpy(a + 6, &sess_port, 2u);
        a[8] = 7u; a[9] = 4u; memcpy(a + 10, &sess_port, 2u);
        uint32_t tok = 0x41534d34u, op = 0x00010daau;
        memcpy(a + 12, &tok, 4u); memcpy(a + 16, &op, 4u);
        glink_tx_cmd(pva, tx_rel, tx_sz, d, ipcc_va, pkt, sizeof(pkt));
        adsp_log("ADSP700 tone_tx[8] ASM_RUN_V2\n");
    } else if (step >= 9u && step <= 18u) {
        /* ASM_DATA_CMD_WRITE_V2 (0x00010DAB) -> ~0.34s chime per write */
        uint32_t wr_sz = 65536u;
        if (step == 9u) {
            char b0[128];
            snprintf(b0, sizeof(b0), "ADSP700 pre_write pa=00000001%08x h=%08x sz=%u\n",
                     (uint32_t)(pcm_pa & 0xffffffffu), mm_handle, wr_sz);
            adsp_log(b0);
            adsp_sleep_ms(500);
        }
        uint8_t pkt[16u + 20u + 32u];
        memset(pkt, 0, sizeof(pkt));
        uint32_t w0 = 9u | ((uint32_t)lcid << 16), apr_sz = 52u, zero = 0u;
        memcpy(pkt + 0, &w0, 4u); memcpy(pkt + 4, &riid, 4u);
        memcpy(pkt + 8, &apr_sz, 4u); memcpy(pkt + 12, &zero, 4u);
        uint8_t *a = pkt + 16u;
        a[0] = 0x50u; a[1] = 0x02u; a[2] = 52u; a[3] = 0u;
        a[4] = 7u; a[5] = 5u; memcpy(a + 6, &sess_port, 2u);
        a[8] = 7u; a[9] = 4u; memcpy(a + 10, &sess_port, 2u);
        uint32_t tok = 0x41534d40u + step, op = 0x00010dabu;
        memcpy(a + 12, &tok, 4u); memcpy(a + 16, &op, 4u);
        uint32_t lsw = (uint32_t)(pcm_pa & 0xffffffffu);
        uint32_t msw = 1u; /* SM8250 q6asmdai stream index: 0x1801 & 0xf = 1 (matches msm_audio_ion sid-mask 0xf) */
        uint32_t seq = step - 8u;
        memcpy(a + 20, &lsw,       4u);
        memcpy(a + 24, &msw,       4u);
        memcpy(a + 28, &mm_handle, 4u);
        memcpy(a + 32, &wr_sz,     4u);
        memcpy(a + 36, &seq,       4u);
        glink_tx_cmd(pva, tx_rel, tx_sz, d, ipcc_va, pkt, sizeof(pkt));
        char b[96];
        snprintf(b, sizeof(b), "ADSP700 tone_tx[%u] ASM_WRITE_V2 h=%08x sz=%u\n", step, mm_handle, wr_sz);
        adsp_log(b);
    }
}

static void
y700_fill_sine440_stereo(int16_t *pcm, uint32_t frames)
{
    /* 32-entry sine table, ~55% amplitude for clear audible chime */
    static const int16_t s32[32] = {
        0, 3510, 6884, 9992, 12719, 14957, 16622, 17648,
        17996, 17648, 16622, 14957, 12719, 9992, 6884, 3510,
        0, -3510, -6884, -9992, -12719, -14957, -16622, -17648,
        -17996, -17648, -16622, -14957, -12719, -9992, -6884, -3510
    };
    /* 660 Hz chime (very clear on small tablet speakers) */
    uint32_t phase = 0u, step = (uint32_t)((660ULL * (32ULL << 16)) / 48000ULL);
    (void)s32; (void)phase; (void)step;
    /* b447: boot beep silenced per user request; keep silent buffer for clean ADSP init */
    for (uint32_t i = 0; i < frames; i++) {
        pcm[i * 2u + 0u] = 0;
        pcm[i * 2u + 1u] = 0;
    }
}

static void
y700_send_afe_step(volatile uint8_t *pva, uint32_t tx_rel, uint32_t tx_sz,
                   volatile uint32_t *d, uintptr_t ipcc_va,
                   uint16_t lcid, uint32_t riid, unsigned step)
{
    if (step == 0u) {
        /* 1. AFE_SVC_CMD_SET_PARAM (0x000100f3) -> PRI_MI2S_IBIT = 1.536 MHz (48k x 16b x 2ch) */
        uint8_t clk_pl[16 + 12 + 20];
        memset(clk_pl, 0, sizeof(clk_pl));
        uint32_t psize = 12u + 20u;
        uint32_t mod_clk = 0x0001028fu, pid_clk = 0x00010290u, psz_clk = 20u;
        uint32_t c_ver = 1u, c_id = 0x100u /* PRI_MI2S_IBIT */, c_freq = 1536000u;
        uint16_t c_attr = 1u /* COUPLE_NO */, c_root = 0u;
        uint32_t c_en = 1u;
        memcpy(clk_pl + 0,  &psize, 4u);
        memcpy(clk_pl + 16, &mod_clk, 4u);
        memcpy(clk_pl + 20, &pid_clk, 4u);
        memcpy(clk_pl + 24, &psz_clk, 2u);
        memcpy(clk_pl + 28, &c_ver, 4u);
        memcpy(clk_pl + 32, &c_id, 4u);
        memcpy(clk_pl + 36, &c_freq, 4u);
        memcpy(clk_pl + 40, &c_attr, 2u);
        memcpy(clk_pl + 42, &c_root, 2u);
        memcpy(clk_pl + 44, &c_en, 4u);
        glink_tx_apr_pkt(pva, tx_rel, tx_sz, d, ipcc_va, lcid, riid,
                         4u /* AFE */, 0x000100f3u, 0x41464531u, clk_pl, sizeof(clk_pl));
        adsp_log("ADSP700 afe_tx[0] CLK_SET pri_mi2s_ibit=1536000\n");
    } else if (step == 1u) {
        /* 2. AFE_PORT_CMD_SET_PARAM_V2 (0x000100ef) -> PRI_MI2S_RX (0x1000) I2S cfg */
        uint8_t i2s_pl[16 + 12 + 20];
        memset(i2s_pl, 0, sizeof(i2s_pl));
        uint16_t port_id = 0x1000u, ip_sz = 12u + 20u;
        uint32_t mod_i2s = 0x0001020cu, pid_i2s = 0x0001020du, psz_i2s = 20u;
        uint32_t i_ver = 1u, i_sr = 48000u;
        uint16_t i_bw = 16u, i_chmode = 2u /* SD1 */, i_ms = 1u /* STEREO */, i_ws = 1u /* INTERNAL */, i_fmt = 0u /* LPCM */;
        memcpy(i2s_pl + 0,  &port_id, 2u);
        memcpy(i2s_pl + 2,  &ip_sz, 2u);
        memcpy(i2s_pl + 16, &mod_i2s, 4u);
        memcpy(i2s_pl + 20, &pid_i2s, 4u);
        memcpy(i2s_pl + 24, &psz_i2s, 2u);
        memcpy(i2s_pl + 28, &i_ver, 4u);
        memcpy(i2s_pl + 32, &i_bw, 2u);
        memcpy(i2s_pl + 34, &i_chmode, 2u);
        memcpy(i2s_pl + 36, &i_ms, 2u);
        memcpy(i2s_pl + 38, &i_ws, 2u);
        memcpy(i2s_pl + 40, &i_sr, 4u);
        memcpy(i2s_pl + 44, &i_fmt, 2u);
        glink_tx_apr_pkt(pva, tx_rel, tx_sz, d, ipcc_va, lcid, riid,
                         4u /* AFE */, 0x000100efu, 0x41464532u, i2s_pl, sizeof(i2s_pl));
        adsp_log("ADSP700 afe_tx[1] I2S_CFG port=0x1000 48k/16b/stereo/master/SD1\n");
    } else if (step == 2u) {
        /* 3. AFE_PORT_CMD_DEVICE_START (0x000100e5) -> PRI_MI2S_RX (0x1000) */
        uint8_t st_pl[4];
        st_pl[0] = 0x00u; st_pl[1] = 0x10u; st_pl[2] = 0u; st_pl[3] = 0u;
        glink_tx_apr_pkt(pva, tx_rel, tx_sz, d, ipcc_va, lcid, riid,
                         4u /* AFE */, 0x000100e5u, 0x41464533u, st_pl, sizeof(st_pl));
        adsp_log("ADSP700 afe_tx[2] DEVICE_START port=0x1000\n");
    }
}

static void
glink_rx_read(volatile uint8_t *pva, uint32_t rx_rel, uint32_t rx_sz, uint32_t off, void *out, uint32_t len)
{
    uint8_t *dst = (uint8_t *)out;
    for (uint32_t i = 0; i < len; i++) {
        dst[i] = pva[rx_rel + ((off + i) % rx_sz)];
    }
}

static inline uint32_t
bswap32_u(uint32_t v)
{
    return ((v & 0xffu) << 24) | ((v & 0xff00u) << 8) | ((v & 0xff0000u) >> 8) | ((v >> 24) & 0xffu);
}

static void y700_probe_haptics(uintptr_t gcc_va, uint32_t bl_clk, uint32_t bl_scl);

static int
geni_cs35_rd32(uintptr_t seva, uint8_t addr, uint32_t reg, uint32_t *val_out, uint32_t *irq_out)
{
    uint32_t st = *(volatile uint32_t *)(seva + 0x40u);
    uint32_t scl = *(volatile uint32_t *)(seva + 0x278u);
    if (!scl) return -5;
    if (st & 1u) {
        *(volatile uint32_t *)(seva + 0x604u) = 2u;
        adsp_sleep_ms(2);
        *(volatile uint32_t *)(seva + 0x618u) = 0xffffffffu;
        if (*(volatile uint32_t *)(seva + 0x40u) & 1u) return -1;
    }
    *(volatile uint32_t *)(seva + 0x258u) = 0u;
    *(volatile uint32_t *)(seva + 0x260u) = 0x7f8feu;
    *(volatile uint32_t *)(seva + 0x264u) = 0xffefeu;
    *(volatile uint32_t *)(seva + 0x284u) = 0x7f8feu;
    *(volatile uint32_t *)(seva + 0x288u) = 0xffefeu;
    *(volatile uint32_t *)(seva + 0x254u) = 0u;
    *(volatile uint32_t *)(seva + 0x80cu) = 0u;
    *(volatile uint32_t *)(seva + 0x618u) = 0xffffffffu;
    *(volatile uint32_t *)(seva + 0x614u) = 0xffffffffu;
    *(volatile uint32_t *)(seva + 0xe1cu) |= (1u << 2);
    *(volatile uint32_t *)(seva + 0x26cu) = 4u;
    *(volatile uint32_t *)(seva + 0x600u) = (1u << 27) | ((uint32_t)addr << 9) | (1u << 2);
    *(volatile uint32_t *)(seva + 0x700u) = bswap32_u(reg);
    uint32_t irq = 0;
    for (unsigned t = 0; t < 20u; t++) {
        irq = *(volatile uint32_t *)(seva + 0x610u);
        if (irq & 0x00008381u) break;
        adsp_sleep_ms(1);
    }
    if (irq_out) *irq_out = irq;
    if (!(irq & 1u)) {
        *(volatile uint32_t *)(seva + 0x618u) = irq;
        *(volatile uint32_t *)(seva + 0x604u) = 2u;
        adsp_sleep_ms(2);
        *(volatile uint32_t *)(seva + 0x618u) = 0xffffffffu;
        return -2;
    }
    *(volatile uint32_t *)(seva + 0x618u) = irq;
    *(volatile uint32_t *)(seva + 0x270u) = 4u;
    *(volatile uint32_t *)(seva + 0x600u) = (2u << 27) | ((uint32_t)addr << 9);
    irq = 0;
    for (unsigned t = 0; t < 20u; t++) {
        irq = *(volatile uint32_t *)(seva + 0x610u);
        if (irq & 0x00008381u) break;
        adsp_sleep_ms(1);
    }
    uint32_t w = 0;
    if ((*(volatile uint32_t *)(seva + 0x804u) & 0x01ffffffu) > 0) {
        w = *(volatile uint32_t *)(seva + 0x780u);
    }
    if (irq_out) *irq_out = irq;
    *(volatile uint32_t *)(seva + 0x618u) = irq;
    if (!(irq & 1u)) {
        *(volatile uint32_t *)(seva + 0x604u) = 2u;
        adsp_sleep_ms(2);
        *(volatile uint32_t *)(seva + 0x618u) = 0xffffffffu;
        return -3;
    }
    *val_out = bswap32_u(w);
    return 0;
}

static int
geni_cs35_wr32(uintptr_t seva, uint8_t addr, uint32_t reg, uint32_t val, uint32_t *irq_out)
{
    uint32_t st = *(volatile uint32_t *)(seva + 0x40u);
    if (st & 1u) {
        *(volatile uint32_t *)(seva + 0x604u) = 2u;
        adsp_sleep_ms(2);
        *(volatile uint32_t *)(seva + 0x618u) = 0xffffffffu;
        if (*(volatile uint32_t *)(seva + 0x40u) & 1u) return -1;
    }
    *(volatile uint32_t *)(seva + 0x258u) = 0u;
    *(volatile uint32_t *)(seva + 0x260u) = 0x7f8feu;
    *(volatile uint32_t *)(seva + 0x264u) = 0xffefeu;
    *(volatile uint32_t *)(seva + 0x254u) = 0u;
    *(volatile uint32_t *)(seva + 0x80cu) = 0u;
    *(volatile uint32_t *)(seva + 0x618u) = 0xffffffffu;
    *(volatile uint32_t *)(seva + 0x614u) = 0xffffffffu;
    *(volatile uint32_t *)(seva + 0xe1cu) |= (1u << 2);
    *(volatile uint32_t *)(seva + 0x26cu) = 8u; /* 4-byte reg + 4-byte val */
    *(volatile uint32_t *)(seva + 0x600u) = (1u << 27) | ((uint32_t)addr << 9);
    *(volatile uint32_t *)(seva + 0x700u) = bswap32_u(reg);
    *(volatile uint32_t *)(seva + 0x700u) = bswap32_u(val);
    uint32_t irq = 0;
    for (unsigned t = 0; t < 20u; t++) {
        irq = *(volatile uint32_t *)(seva + 0x610u);
        if (irq & 0x00008381u) break;
        adsp_sleep_ms(1);
    }
    if (irq_out) *irq_out = irq;
    *(volatile uint32_t *)(seva + 0x618u) = irq;
    if (!(irq & 1u)) {
        *(volatile uint32_t *)(seva + 0x604u) = 2u;
        adsp_sleep_ms(2);
        *(volatile uint32_t *)(seva + 0x618u) = 0xffffffffu;
        return -2;
    }
    return 0;
}

/* b396: CS35L45 protection diagnostics + robust recovery.
 * Latched IRQ1_EINT bits (from Linux cs35l45.h):
 *   EINT_1 : bit31 AMP_SHORT, bit29 UVLO_VDDBATT, bit17 TEMP, bit8 BST_SHORT, bit7 BST_UVP
 *   EINT_2 : bit4  DSP_WDT_EXPIRE, bit21 DSP_VIRT2_MBOX
 *   EINT_3 : bit25 AMP_CAL, bit4 PLL_UNLOCK rise, bit1 PLL_LOCK
 *   EINT_18: bit16 UVLO_VDDLV, bit15 GLOBAL_ERROR
 * Live IRQ1_STS_1: bit22 MSM_GLOBAL_EN_ASSERT, bits 24/12 indicate amp/boost running (normal 0x01401000). */
/* b398: Cirrus CS35L45 probe-time register patch, verbatim from Linux cs35l45-tables.c
 * (cs35l45_patch[]): unlock maintenance space (0x40/0x44), boost OV/CCM/DCM + LDPM + trim
 * writes, lock again, then strobe ERROR_RELEASE bit21 exactly like the vendor driver. */
static void
y700_cs35_apply_patch(uintptr_t seva, uint8_t ad)
{
    uint32_t irq = 0;
    geni_cs35_wr32(seva, ad, 0x0040u, 0x00000055u, &irq);
    geni_cs35_wr32(seva, ad, 0x0040u, 0x000000AAu, &irq);
    geni_cs35_wr32(seva, ad, 0x0044u, 0x00000055u, &irq);
    geni_cs35_wr32(seva, ad, 0x0044u, 0x000000AAu, &irq);
    geni_cs35_wr32(seva, ad, 0x6480u, 0x0830500Au, &irq);
    geni_cs35_wr32(seva, ad, 0x7C60u, 0x1000850Bu, &irq);
    geni_cs35_wr32(seva, ad, 0x382Cu, 0x007000D0u, &irq); /* BOOST_OV_CFG */
    geni_cs35_wr32(seva, ad, 0x6404u, 0x0001B636u, &irq); /* LDPM_CONFIG */
    geni_cs35_wr32(seva, ad, 0x2C08u, 0x00000009u, &irq);
    geni_cs35_wr32(seva, ad, 0x6850u, 0x0A30FFC4u, &irq);
    geni_cs35_wr32(seva, ad, 0x3820u, 0x00040100u, &irq);
    geni_cs35_wr32(seva, ad, 0x3824u, 0x00000000u, &irq);
    geni_cs35_wr32(seva, ad, 0x7CFCu, 0x62870004u, &irq);
    geni_cs35_wr32(seva, ad, 0x7C60u, 0x1001850Bu, &irq);
    geni_cs35_wr32(seva, ad, 0x0040u, 0x00000000u, &irq);
    geni_cs35_wr32(seva, ad, 0x0044u, 0x00000000u, &irq);
    geni_cs35_wr32(seva, ad, 0x3808u, 0xF0000003u, &irq); /* BOOST_CCM_CFG */
    geni_cs35_wr32(seva, ad, 0x380Cu, 0x08710220u, &irq); /* BOOST_DCM_CFG */
    geni_cs35_wr32(seva, ad, 0x2034u, 0x00200000u, &irq); /* ERROR_RELEASE strobe */
}

static void
y700_amp_dump_state(uintptr_t seva, const char *tag)
{
    static const uint8_t addrs[2] = { 0x30u, 0x31u };
    char b[256];
    for (unsigned i = 0; i < 2u; i++) {
        uint8_t ad = addrs[i];
        uint32_t ge = 0, bl1 = 0, bl2 = 0, e1 = 0, e2 = 0, e3 = 0, e18 = 0;
        uint32_t s1 = 0, s2 = 0, s3 = 0, s18 = 0, gn = 0, vol = 0, irq = 0;
        geni_cs35_rd32(seva, ad, 0x2014u, &ge,  &irq);
        geni_cs35_rd32(seva, ad, 0x2018u, &bl1, &irq);
        geni_cs35_rd32(seva, ad, 0x201cu, &bl2, &irq);
        geni_cs35_rd32(seva, ad, 0xe010u, &e1,  &irq);
        geni_cs35_rd32(seva, ad, 0xe014u, &e2,  &irq);
        geni_cs35_rd32(seva, ad, 0xe018u, &e3,  &irq);
        geni_cs35_rd32(seva, ad, 0xe054u, &e18, &irq);
        geni_cs35_rd32(seva, ad, 0xe090u, &s1,  &irq);
        geni_cs35_rd32(seva, ad, 0xe094u, &s2,  &irq);
        geni_cs35_rd32(seva, ad, 0xe098u, &s3,  &irq);
        geni_cs35_rd32(seva, ad, 0xe0d4u, &s18, &irq);
        geni_cs35_rd32(seva, ad, 0x7800u, &gn,  &irq);
        geni_cs35_rd32(seva, ad, 0x7000u, &vol, &irq);
        snprintf(b, sizeof(b),
                 "ADSP700 %s 0x%02x ge=%x bl=%08x/%08x e1=%08x e2=%08x e3=%08x e18=%08x s1=%08x s2=%08x s3=%08x s18=%08x gn=%08x vol=%08x\n",
                 tag, ad, ge, bl1, bl2, e1, e2, e3, e18, s1, s2, s3, s18, gn, vol);
        adsp_log(b);
    }
}

static void
y700_amp_recover(uintptr_t seva)
{
    static const uint8_t addrs[2] = { 0x30u, 0x31u };
    char b[192];
    for (unsigned i = 0; i < 2u; i++) {
        uint8_t ad = addrs[i];
        uint32_t irq = 0, bl1 = 0, bl2 = 0, ge = 0, s1 = 0;
        geni_cs35_wr32(seva, ad, 0xe010u, 0xffffffffu, &irq);
        geni_cs35_wr32(seva, ad, 0xe014u, 0xffffffffu, &irq);
        geni_cs35_wr32(seva, ad, 0xe018u, 0xffffffffu, &irq);
        geni_cs35_wr32(seva, ad, 0xe054u, 0xffffffffu, &irq);
        /* ERROR_RELEASE pulse: clear -> set bit11 -> clear (matches Linux cs35l45 resume path) */
        geni_cs35_wr32(seva, ad, 0x2034u, 0u,          &irq);
        geni_cs35_wr32(seva, ad, 0x2034u, (1u << 11),  &irq);
        geni_cs35_wr32(seva, ad, 0x2034u, 0u,          &irq);
        /* Re-arm boost + amp block enables, ASP enable, then global enable */
        geni_cs35_rd32(seva, ad, 0x2018u, &bl1, &irq);
        geni_cs35_wr32(seva, ad, 0x2018u, (bl1 & ~(3u << 4)) | (2u << 4) | 1u, &irq);
        geni_cs35_rd32(seva, ad, 0x201cu, &bl2, &irq);
        geni_cs35_wr32(seva, ad, 0x201cu, bl2 | (1u << 27), &irq);
        geni_cs35_wr32(seva, ad, 0x2014u, 1u, &irq);
        adsp_sleep_ms(2);
        geni_cs35_rd32(seva, ad, 0x2014u, &ge, &irq);
        geni_cs35_rd32(seva, ad, 0xe090u, &s1, &irq);
        snprintf(b, sizeof(b), "ADSP700 AMP_RECOVER 0x%02x ge=%x s1=%08x bl=%08x\n", ad, ge, s1, bl1);
        adsp_log(b);
    }
}

static int
geni_probe_cs35_id(uintptr_t seva, uint8_t addr, uint32_t *id_out, uint32_t *irq_out)
{
    return geni_cs35_rd32(seva, addr, 0x00000000u, id_out, irq_out);
}

static void
scan_known_i2c(uintptr_t gcc_va)
{
    char gbuf[160];
    /* Exact TB-9707F hardware from stock dtbo.img (fragment@54) & pinctrl-sm8250.c:
     *   qupv3_se4_i2c = 0x00990000 (GCC+0x52008 bit 14)
     *   SDA/SCL       = GPIO 8, GPIO 9 on TLMM NORTH (0x0f900000), func=1 (qup4)
     *   reset-gpios   = GPIO 131 (0x83) on TLMM SOUTH (0x0f500000), active-high
     *   cs35l45@30 (spk1-cs35l45), cs35l45@31 (spk2-cs35l45) */
    uint32_t bl_scl = 0x00503018u, bl_clk = 0x21u;
    uintptr_t bl_va = (uintptr_t)ml_io_map(0x00994000ULL, 0x1000u);
    if (bl_va) {
        uint32_t v = *(volatile uint32_t *)(bl_va + 0x278u);
        if (v) bl_scl = v;
        uint32_t c = *(volatile uint32_t *)(bl_va + 0x48u);
        if (c) bl_clk = c;
    }

    /* 1. Mux GPIO 8 & GPIO 9 (TLMM NORTH) to func=1 (qup4), pull-up (3) just in case / 2mA */
    uintptr_t g8_va = (uintptr_t)ml_io_map(0x0f900000ULL + 8u * 0x1000u, 0x1000u);
    uintptr_t g9_va = (uintptr_t)ml_io_map(0x0f900000ULL + 9u * 0x1000u, 0x1000u);
    if (g8_va && g9_va) {
        uint32_t old8 = *(volatile uint32_t *)g8_va;
        uint32_t old9 = *(volatile uint32_t *)g9_va;
        /* func=1 (qup4: bits 5:2 = 1 -> 0x4), drive=2mA (0), pull=no-pull (0) */
        *(volatile uint32_t *)g8_va = 0x00000004u;
        *(volatile uint32_t *)g9_va = 0x00000004u;
        __asm__ volatile("dsb sy" ::: "memory");
        snprintf(gbuf, sizeof(gbuf), "ADSP700 gpio8=%x->%x gpio9=%x->%x\n",
                 old8, *(volatile uint32_t *)g8_va, old9, *(volatile uint32_t *)g9_va);
        adsp_log(gbuf);
    }

    /* 2. Release CS35L45 shared reset: GPIO 131 (TLMM SOUTH) -> LOW 5ms -> HIGH 20ms */
    uintptr_t g131_va = (uintptr_t)ml_io_map(0x0f500000ULL + 131u * 0x1000u, 0x1000u);
    if (g131_va) {
        uint32_t old_cfg = *(volatile uint32_t *)g131_va;
        uint32_t old_io  = *(volatile uint32_t *)(g131_va + 4u);
        *(volatile uint32_t *)g131_va = (1u << 9); /* OE=1, func=0, 2mA */
        *(volatile uint32_t *)(g131_va + 4u) = 0u; /* assert reset LOW */
        __asm__ volatile("dsb sy" ::: "memory");
        adsp_sleep_ms(5);
        *(volatile uint32_t *)(g131_va + 4u) = (1u << 1); /* release reset HIGH */
        __asm__ volatile("dsb sy" ::: "memory");
        adsp_sleep_ms(20);
        snprintf(gbuf, sizeof(gbuf), "ADSP700 gpio131 cfg=%x->%x io=%x->%x\n",
                 old_cfg, *(volatile uint32_t *)g131_va, old_io, *(volatile uint32_t *)(g131_va + 4u));
        adsp_log(gbuf);
    }

    /* 3. Enable qupv3_se4_i2c (0x990000) clock (GCC+0x52008 bit 14) & configure SCL/CLK */
    uint32_t orig0 = *(volatile uint32_t *)(gcc_va + 0x08u);
    *(volatile uint32_t *)(gcc_va + 0x08u) = orig0 | (1u << 14);
    __asm__ volatile("dsb sy" ::: "memory");
    adsp_sleep_ms(2);

    uintptr_t seva = (uintptr_t)ml_io_map(0x00990000ULL, 0x1000u);
    if (!seva) {
        adsp_log("ADSP700 se4_map_fail\n");
        return;
    }
    *(volatile uint32_t *)(seva + 0x48u)  = bl_clk;
    *(volatile uint32_t *)(seva + 0x278u) = bl_scl;
    __asm__ volatile("dsb sy" ::: "memory");
    adsp_sleep_ms(2);

    uint32_t fwrev = *(volatile uint32_t *)(seva + 0x68u);
    uint32_t clkcfg = *(volatile uint32_t *)(seva + 0x48u);
    uint32_t ios = *(volatile uint32_t *)(seva + 0x908u);
    uint32_t scl = *(volatile uint32_t *)(seva + 0x278u);
    snprintf(gbuf, sizeof(gbuf), "ADSP700 se4 pa=990000 fw=%08x clk=%x ios=%x scl=%08x\n",
             fwrev, clkcfg, ios, scl);
    adsp_log(gbuf);

    /* 4. Configure PRI_MI2S pins (GPIO 138..141 on TLMM WEST 0x0f100000, func=1, 8mA) */
    for (uint32_t pin = 138u; pin <= 141u; pin++) {
        uintptr_t pva_pin = (uintptr_t)ml_io_map(0x0f100000ULL + pin * 0x1000u, 0x1000u);
        if (pva_pin) {
            uint32_t oldp = *(volatile uint32_t *)pva_pin;
            *(volatile uint32_t *)pva_pin = (3u << 6) | (1u << 2); /* 8mA, func=1 (mi2s0_*), no-pull */
            __asm__ volatile("dsb sy" ::: "memory");
            snprintf(gbuf, sizeof(gbuf), "ADSP700 mi2s_gpio%u=%x->%x\n",
                     pin, oldp, *(volatile uint32_t *)pva_pin);
            adsp_log(gbuf);
        }
    }

    /* 5. Probe & initialize real CS35L45 @ 0x30 (spk1/L) and @ 0x31 (spk2/R) in DSP-bypass ASP slave mode */
    static const uint8_t addrs[2] = {0x30u, 0x31u};
    for (unsigned a = 0; a < 2u; a++) {
        uint8_t ad = addrs[a];
        uint32_t id = 0, irq = 0;
        int rc = geni_probe_cs35_id(seva, ad, &id, &irq);
        if (rc == 0) {
            snprintf(gbuf, sizeof(gbuf), "ADSP700 AMP_HIT se4 addr=0x%02x id=%08x irq=%x\n",
                     ad, id, irq);
            adsp_log(gbuf);
            /* Read initial state */
            uint32_t r_ref = 0, r_sr = 0, r_bl1 = 0, r_bl2 = 0, r_e1 = 0, r_e2 = 0, r_e3 = 0, r_e18 = 0, r_gn = 0, r_vol = 0, r_hvlv = 0;
            geni_cs35_rd32(seva, ad, 0x2c04u, &r_ref, &irq);
            geni_cs35_rd32(seva, ad, 0x2c0cu, &r_sr,  &irq);
            geni_cs35_rd32(seva, ad, 0x2018u, &r_bl1, &irq);
            geni_cs35_rd32(seva, ad, 0x201cu, &r_bl2, &irq);
            geni_cs35_rd32(seva, ad, 0xe010u, &r_e1,  &irq);
            geni_cs35_rd32(seva, ad, 0xe014u, &r_e2,  &irq);
            geni_cs35_rd32(seva, ad, 0xe018u, &r_e3,  &irq);
            geni_cs35_rd32(seva, ad, 0xe054u, &r_e18, &irq);
            geni_cs35_rd32(seva, ad, 0x7800u, &r_gn,  &irq);
            geni_cs35_rd32(seva, ad, 0x7000u, &r_vol, &irq);
            geni_cs35_rd32(seva, ad, 0x6400u, &r_hvlv,&irq);
            snprintf(gbuf, sizeof(gbuf),
                     "ADSP700 AMP_PRE 0x%02x ref=%08x sr=%x bl=%08x/%08x gn=%08x vol=%08x hvlv=%08x\n",
                     ad, r_ref, r_sr, r_bl1, r_bl2, r_gn, r_vol, r_hvlv);
            adsp_log(gbuf);
            snprintf(gbuf, sizeof(gbuf),
                     "ADSP700 AMP_PREIRQ 0x%02x e1=%08x e2=%08x e3=%08x e18=%08x\n",
                     ad, r_e1, r_e2, r_e3, r_e18);
            adsp_log(gbuf);

            /* b398: apply the Cirrus probe-time register patch (same as Linux cs35l45 probe) */
            y700_cs35_apply_patch(seva, ad);

            /* Clear latched IRQs and release any latched global error */
            geni_cs35_wr32(seva, ad, 0xe010u, 0xffffffffu, &irq);
            geni_cs35_wr32(seva, ad, 0xe014u, 0xffffffffu, &irq);
            geni_cs35_wr32(seva, ad, 0xe018u, 0xffffffffu, &irq);
            geni_cs35_wr32(seva, ad, 0xe054u, 0xffffffffu, &irq);
            geni_cs35_wr32(seva, ad, 0x2034u, 0u,          &irq);
            geni_cs35_wr32(seva, ad, 0x2034u, (1u << 11),  &irq); /* ERROR_RELEASE */
            geni_cs35_wr32(seva, ad, 0x2034u, 0u,          &irq);

            /* Configure PLL refclk = 1.536 MHz (0x1B) from BCLK (sel=0), sample rate = 48 kHz (0x03) */
            uint32_t ref_ol = (r_ref & ~((0x3fu << 5) | (1u << 4))) | (1u << 11) | (0x1bu << 5);
            uint32_t ref_en = (ref_ol & ~(1u << 11)) | (1u << 4);
            geni_cs35_wr32(seva, ad, 0x2c04u, ref_ol, &irq);
            geni_cs35_wr32(seva, ad, 0x2c04u, ref_en, &irq);
            geni_cs35_wr32(seva, ad, 0x2c0cu, 0x03u, &irq); /* 48 kHz */

            /* ASP: 16-bit RX/TX, I2S format (2), SDOUT_HIZ_CTRL=3, slot 0 (0x30) / slot 1 (0x31), DSP-bypass */
            geni_cs35_wr32(seva, ad, 0x4808u, (16u << 24) | (16u << 16) | (2u << 8), &irq); /* ASP_CONTROL2 */
            geni_cs35_wr32(seva, ad, 0x480cu, 0x03u, &irq);                                 /* ASP_CONTROL3 */
            geni_cs35_wr32(seva, ad, 0x4840u, 16u, &irq);                                   /* ASP_DATA_CONTROL5 */
            geni_cs35_wr32(seva, ad, 0x4820u, (uint32_t)a, &irq);                           /* ASP_FRAME_CONTROL5: RX1 slot */
            geni_cs35_wr32(seva, ad, 0x4800u, (1u << 16), &irq);                            /* ASP_ENABLES1: ASP_RX1_EN */
            geni_cs35_wr32(seva, ad, 0x4c00u, 0x08u, &irq);                                 /* DACPCM1_INPUT: ASP_RX1 */
            /* Preserve upper factory bits of AMP_GAIN (0x2300) and set safe 10dBV (0<<8) while DSP-bypassed; clear digital vol to 0dB */
            geni_cs35_wr32(seva, ad, 0x7800u, (r_gn & ~(3u << 8)) | (0u << 8), &irq);
            geni_cs35_wr32(seva, ad, 0x7000u, (r_vol & ~0x7ffu), &irq);                     /* AMP_PCM_CONTROL: 0 dB */
            geni_cs35_wr32(seva, ad, 0x6400u, (r_hvlv & ~3u) | 3u, &irq);                   /* HVLV_CONFIG: HVLV_OPERATION */

            /* Enable ASP, Boost, Amp, Global (toggle AMP_EN & GLOBAL_EN cleanly) */
            geni_cs35_wr32(seva, ad, 0x201cu, r_bl2 | (1u << 27), &irq);                    /* BLOCK_ENABLES2: ASP_EN */
            geni_cs35_wr32(seva, ad, 0x2018u, (r_bl1 & ~((3u << 4) | 1u)) | (2u << 4), &irq);
            geni_cs35_wr32(seva, ad, 0x2018u, (r_bl1 & ~((3u << 4) | 1u)) | (2u << 4) | 1u, &irq);
            geni_cs35_wr32(seva, ad, 0x2014u, 1u, &irq);                                    /* GLOBAL_ENABLES */
            adsp_sleep_ms(30);

            uint32_t p_ge = 0, p_bl1 = 0, p_bl2 = 0, p_s1 = 0, p_s2 = 0, p_s3 = 0, p_s18 = 0, p_fs = 0, p_ac2 = 0, p_af5 = 0, p_ad5 = 0, p_ae1 = 0;
            geni_cs35_rd32(seva, ad, 0x2014u, &p_ge,  &irq);
            geni_cs35_rd32(seva, ad, 0x2018u, &p_bl1, &irq);
            geni_cs35_rd32(seva, ad, 0x201cu, &p_bl2, &irq);
            geni_cs35_rd32(seva, ad, 0xe090u, &p_s1,  &irq); /* IRQ1_STS_1 (live level) */
            geni_cs35_rd32(seva, ad, 0xe094u, &p_s2,  &irq); /* IRQ1_STS_2 */
            geni_cs35_rd32(seva, ad, 0xe098u, &p_s3,  &irq); /* IRQ1_STS_3 (bit1 = PLL_LOCK live) */
            geni_cs35_rd32(seva, ad, 0xe0d4u, &p_s18, &irq); /* IRQ1_STS_18 */
            geni_cs35_rd32(seva, ad, 0x2d10u, &p_fs,  &irq); /* FS_MON_0 */
            geni_cs35_rd32(seva, ad, 0x4808u, &p_ac2, &irq);
            geni_cs35_rd32(seva, ad, 0x4820u, &p_af5, &irq);
            geni_cs35_rd32(seva, ad, 0x4840u, &p_ad5, &irq);
            geni_cs35_rd32(seva, ad, 0x4800u, &p_ae1, &irq);
            snprintf(gbuf, sizeof(gbuf),
                     "ADSP700 AMP_STS 0x%02x ge=%x bl=%08x/%08x fs=%08x sts=%08x/%08x/%08x/%08x\n",
                     ad, p_ge, p_bl1, p_bl2, p_fs, p_s1, p_s2, p_s3, p_s18);
            adsp_log(gbuf);
            snprintf(gbuf, sizeof(gbuf),
                     "ADSP700 AMP_ASP 0x%02x ae1=%08x ac2=%08x af5=%08x ad5=%08x\n",
                     ad, p_ae1, p_ac2, p_af5, p_ad5);
            adsp_log(gbuf);
        } else {
            snprintf(gbuf, sizeof(gbuf), "ADSP700 amp_try se4 addr=0x%02x rc=%d irq=%x\n",
                     ad, rc, irq);
            adsp_log(gbuf);
        }
    }
    y700_probe_haptics(gcc_va, bl_clk, bl_scl);
}

static int
geni_i2c_rd8(uintptr_t seva, uint8_t addr, uint8_t reg, uint8_t *val_out, uint32_t *irq_out)
{
    uint32_t st = *(volatile uint32_t *)(seva + 0x40u);
    uint32_t scl = *(volatile uint32_t *)(seva + 0x278u);
    if (!scl) return -5;
    if (st & 1u) {
        *(volatile uint32_t *)(seva + 0x604u) = 2u;
        adsp_sleep_ms(2);
        *(volatile uint32_t *)(seva + 0x618u) = 0xffffffffu;
        if (*(volatile uint32_t *)(seva + 0x40u) & 1u) return -1;
    }
    *(volatile uint32_t *)(seva + 0x258u) = 0u;
    *(volatile uint32_t *)(seva + 0x260u) = 0x7f8feu;
    *(volatile uint32_t *)(seva + 0x264u) = 0xffefeu;
    *(volatile uint32_t *)(seva + 0x284u) = 0x7f8feu;
    *(volatile uint32_t *)(seva + 0x288u) = 0xffefeu;
    *(volatile uint32_t *)(seva + 0x254u) = 0u;
    *(volatile uint32_t *)(seva + 0x80cu) = 0u;
    *(volatile uint32_t *)(seva + 0x618u) = 0xffffffffu;
    *(volatile uint32_t *)(seva + 0x614u) = 0xffffffffu;
    *(volatile uint32_t *)(seva + 0xe1cu) |= (1u << 2);
    *(volatile uint32_t *)(seva + 0x26cu) = 1u;
    *(volatile uint32_t *)(seva + 0x600u) = (1u << 27) | ((uint32_t)addr << 9) | (1u << 2);
    *(volatile uint32_t *)(seva + 0x700u) = (uint32_t)reg;
    uint32_t irq = 0;
    for (unsigned t = 0; t < 20u; t++) {
        irq = *(volatile uint32_t *)(seva + 0x610u);
        if (irq & 0x00008381u) break;
        adsp_sleep_ms(1);
    }
    if (irq_out) *irq_out = irq;
    if (!(irq & 1u)) {
        *(volatile uint32_t *)(seva + 0x618u) = irq;
        *(volatile uint32_t *)(seva + 0x604u) = 2u;
        adsp_sleep_ms(2);
        *(volatile uint32_t *)(seva + 0x618u) = 0xffffffffu;
        return -2;
    }
    *(volatile uint32_t *)(seva + 0x618u) = irq;
    *(volatile uint32_t *)(seva + 0x270u) = 1u;
    *(volatile uint32_t *)(seva + 0x600u) = (2u << 27) | ((uint32_t)addr << 9);
    irq = 0;
    for (unsigned t = 0; t < 20u; t++) {
        irq = *(volatile uint32_t *)(seva + 0x610u);
        if (irq & 0x00008381u) break;
        adsp_sleep_ms(1);
    }
    uint32_t w = 0;
    if ((*(volatile uint32_t *)(seva + 0x804u) & 0x01ffffffu) > 0) {
        w = *(volatile uint32_t *)(seva + 0x780u);
    }
    if (irq_out) *irq_out = irq;
    *(volatile uint32_t *)(seva + 0x618u) = irq;
    if (!(irq & 1u)) {
        *(volatile uint32_t *)(seva + 0x604u) = 2u;
        adsp_sleep_ms(2);
        *(volatile uint32_t *)(seva + 0x618u) = 0xffffffffu;
        return -3;
    }
    *val_out = (uint8_t)(w & 0xffu);
    return 0;
}

/* Probe dual Awinic AW869xx X-axis LRA haptics from stock-9707f.dtb:
 *   Right haptic_hv_r@5A: qupv3_se16_i2c (0x00888000), GPIO 48/49 (TLMM SOUTH, func=1)
 *   Left  haptic_hv_l@5B: qupv3_se17_i2c (0x0088c000), GPIO 52/53 (TLMM SOUTH, func=1)
 *   Shared reset-gpio:    GPIO 61 (TLMM SOUTH, active-high)
 *   GCC wrap2 vote (0x52010): bits 0,1,2,3 (core/ahb) + bit 6 (s2/se16) + bit 7 (s3/se17) = 0xcf */
static void
y700_probe_haptics(uintptr_t gcc_va, uint32_t bl_clk, uint32_t bl_scl)
{
    char hbuf[160];
    /* 1. Enable QUPv3 wrap2 clocks (GCC + 0x52010) */
    uint32_t w2 = *(volatile uint32_t *)(gcc_va + 0x10u);
    *(volatile uint32_t *)(gcc_va + 0x10u) = w2 | 0xcfu;
    __asm__ volatile("dsb sy" ::: "memory");
    adsp_sleep_ms(2);

    /* 2. Mux GPIO 48/49 (qup16) & GPIO 52/53 (qup17) on TLMM SOUTH (0x0f500000) to func=1 */
    static const unsigned pins[4] = {48u, 49u, 52u, 53u};
    for (unsigned i = 0; i < 4u; ++i) {
        uintptr_t pva = (uintptr_t)ml_io_map(0x0f500000ULL + (uint64_t)pins[i] * 0x1000u, 0x1000u);
        if (pva) *(volatile uint32_t *)pva = 0x00000004u; /* func=1, 2mA, no-pull */
    }
    /* 3. Release shared reset GPIO 61 (TLMM SOUTH) */
    uintptr_t g61 = (uintptr_t)ml_io_map(0x0f500000ULL + 61u * 0x1000u, 0x1000u);
    if (g61) {
        *(volatile uint32_t *)g61 = (1u << 9);
        *(volatile uint32_t *)(g61 + 4u) = 0u;
        __asm__ volatile("dsb sy" ::: "memory");
        adsp_sleep_ms(5);
        *(volatile uint32_t *)(g61 + 4u) = (1u << 1);
        __asm__ volatile("dsb sy" ::: "memory");
        adsp_sleep_ms(10);
    }

    static const struct { const char *side; uint64_t pa; uint8_t addr; } devs[2] = {
        {"R", 0x00888000ULL, 0x5au},
        {"L", 0x0088c000ULL, 0x5bu},
    };
    for (unsigned i = 0; i < 2u; ++i) {
        uintptr_t sva = (uintptr_t)ml_io_map(devs[i].pa, 0x1000u);
        if (!sva) {
            snprintf(hbuf, sizeof(hbuf), "ADSP700 HAP869 %s map_fail\n", devs[i].side);
            adsp_log(hbuf);
            continue;
        }
        *(volatile uint32_t *)(sva + 0x48u)  = bl_clk;
        *(volatile uint32_t *)(sva + 0x278u) = bl_scl;
        __asm__ volatile("dsb sy" ::: "memory");
        adsp_sleep_ms(2);
        uint8_t id00 = 0, id64 = 0;
        uint32_t irq0 = 0, irq6 = 0;
        int rc0 = geni_i2c_rd8(sva, devs[i].addr, 0x00u, &id00, &irq0);
        int rc6 = geni_i2c_rd8(sva, devs[i].addr, 0x64u, &id64, &irq6);
        snprintf(hbuf, sizeof(hbuf), "ADSP700 HAP869 %s(0x%02x) rc=%d/%d id00=0x%02x id64=0x%02x irq=%x/%x\n",
                 devs[i].side, devs[i].addr, rc0, rc6, id00, id64, irq0, irq6);
        adsp_log(hbuf);
    }
}

static void
y700_probe_smem(uintptr_t smem_va)
{
    (void)smem_va;
    vm_offset_t sva = 0;
    if (kmem_alloc_contig(kernel_map, &sva, 4096u, 0xfffULL,
                          (ppnum_t)0x100000u, (ppnum_t)0u, KMA_NONE, VM_KERN_MEMORY_IOKIT) != KERN_SUCCESS || !sva) {
        adsp_log("ADSP700 smem alloc_fail\n");
        return;
    }
    uint64_t spa = kvtophys(sva);
    if (!spa) {
        kmem_free(kernel_map, sva, 4096u);
        adsp_log("ADSP700 smem pa_fail\n");
        return;
    }

    uint32_t ver = 0;
    Y700SmemPart part;
    memset(&part, 0, sizeof(part));
    int prc = smem_find_part(sva, spa, Y700_SMEM_HOST_APPS, Y700_ADSP_REMOTE_PID, &ver, &part);
    {
        char b[160];
        int n = snprintf(b, sizeof(b), "ADSP700 smem ver=%u part=%d off=%x sz=%x free=%u\n",
                         ver, prc, part.offset, part.size, part.free_uncached);
        if (n > 0) adsp_log(b);
    }

    if (prc != 0) {
        kmem_free(kernel_map, sva, 4096u);
        return;
    }

    /* Wait up to 5s for ADSP to create item 443 and 478/480 */
    uint32_t ioff = 0, isz = 0, doff = 0, dsz = 0, roff = 0, rsz = 0;
    for (unsigned t = 0; t < 5u; t++) {
        int irc = smem_find_item(sva, spa, &part, Y700_SMEM_ITEM_IN, &ioff, &isz);
        int drc = smem_find_item(sva, spa, &part, Y700_SMEM_ITEM_GDESC, &doff, &dsz);
        int rrc = smem_find_item(sva, spa, &part, Y700_SMEM_ITEM_GRX, &roff, &rsz);
        if (irc == 0 && drc == 0 && rrc == 0) break;
        adsp_sleep_ms(1000);
    }

    /* Map the APPS<->ADSP partition (192 KiB) + TCSR mutex + IPCC */
    uintptr_t pva_base = (uintptr_t)ml_io_map((vm_offset_t)(Y700_SMEM_BASE + part.offset), (vm_size_t)part.size);
    uintptr_t lock_va  = (uintptr_t)ml_io_map((vm_offset_t)Y700_TCSR_MUTEX_BASE, 0x1000u);
    uintptr_t ipcc_va  = (uintptr_t)ml_io_map((vm_offset_t)Y700_IPCC_BASE, 0x1000u);
    if (!pva_base || !lock_va || !ipcc_va) {
        adsp_log("ADSP700 ipc_map_fail\n");
        kmem_free(kernel_map, sva, 4096u);
        return;
    }
    volatile uint8_t *pva = (volatile uint8_t *)pva_base;

    /* Acquire TCSR hwlock 3 and allocate outbound SMP2P item 429 + GLINK TX FIFO item 479 */
    int locked = 0;
    for (unsigned i = 0; i < 1000u; i++) {
        *(volatile uint32_t *)lock_va = 1u;
        __asm__ volatile("dmb sy" ::: "memory");
        if (*(volatile uint32_t *)lock_va == 1u) { locked = 1; break; }
        adsp_sleep_ms(1);
    }
    uint32_t out429 = 0, tx479 = 0;
    int rc429 = -99, rc479 = -99;
    if (locked) {
        rc429 = smem_alloc_part_va(pva, part.size, Y700_SMEM_ITEM_OUT, Y700_SMP2P_ITEM_BYTES, &out429);
        rc479 = smem_alloc_part_va(pva, part.size, Y700_SMEM_ITEM_GTX, Y700_GLINK_FIFO_BYTES, &tx479);
        *(volatile uint32_t *)lock_va = 0u;
        __asm__ volatile("dmb sy" ::: "memory");
    }
    {
        char b[160];
        int n = snprintf(b, sizeof(b), "ADSP700 alloc lock=%d o429=%d/%x t479=%d/%x free=%u\n",
                         locked, rc429, out429, rc479, tx479, *(volatile uint32_t *)(pva + 12u));
        if (n > 0) adsp_log(b);
    }

    /* Initialize outbound SMP2P item 429 with "master-kernel" entry & ring SMP2P doorbell */
    if (rc429 == 0 && out429 && out429 + Y700_SMP2P_ITEM_BYTES <= part.size) {
        volatile uint32_t *o = (volatile uint32_t *)(pva + out429);
        o[0] = Y700_SMP2P_MAGIC;
        o[2] = (uint32_t)Y700_SMEM_HOST_APPS | ((uint32_t)Y700_ADSP_REMOTE_PID << 16);
        o[3] = 1u | (16u << 16);
        o[4] = 0u;
        volatile uint8_t *e0 = (volatile uint8_t *)(o + 5);
        const char *mk = "master-kernel";
        for (unsigned k = 0; k < 16u; k++) e0[k] = (k < 13u) ? (uint8_t)mk[k] : 0u;
        o[9] = 0u;
        __asm__ volatile("dmb sy" ::: "memory");
        o[1] = 1u | (1u << 16);
        ipcc_ring(ipcc_va, Y700_IPCC_LPASS_SMP2P);
    }

    uint32_t desc_rel = (doff >= part.offset && doff < part.offset + part.size) ? (doff - part.offset) : 0u;
    uint32_t rx_rel   = (roff >= part.offset && roff < part.offset + part.size) ? (roff - part.offset) : 0u;
    uint32_t tx_sz    = Y700_GLINK_FIFO_BYTES;
    if (!desc_rel || !rx_rel || (rc479 != 0 && rc479 != 1) || !tx479 || rsz < 64u) {
        adsp_log("ADSP700 glink_setup_fail\n");
        kmem_free(kernel_map, sva, 4096u);
        return;
    }

    volatile uint32_t *d = (volatile uint32_t *)(pva + desc_rel);
    /* Send GLINK CMD_VERSION(1, feat=1) */
    glink_tx_u32x2(pva, tx479, tx_sz, d, ipcc_va, 0u, 1u, 1u);
    adsp_log("ADSP700 glink_tx VER1\n");

    int ver_agreed = 0, apr_open_sent = 0, apr_seen = 0, apr_acked = 0, apr_ping_sent = 0, amps_init_done = 0;
    unsigned afe_step = 0, afe_next_tick = 40u;
    uint32_t afe_riid_512[24];
    memset(afe_riid_512, 0, sizeof(afe_riid_512));
    unsigned afe_riid_512_cnt = 0;
    uint16_t adm_copp_id = 0;
    uint32_t asm_mm_handle = 0;
    vm_offset_t pcm_va = 0;
    uint64_t pcm_pa = 0;
    uint32_t pcm_bytes = 128u * 1024u;
    if (kmem_alloc_contig(kernel_map, &pcm_va, pcm_bytes, 0xfffULL,
                          (ppnum_t)0x100000u, (ppnum_t)0u, KMA_NONE, VM_KERN_MEMORY_IOKIT) == KERN_SUCCESS && pcm_va) {
        y700_fill_sine440_stereo((int16_t *)pcm_va, pcm_bytes / 4u);
        for (uint32_t off = 0u; off < pcm_bytes; off += 64u) {
            __asm__ volatile("dc civac, %0" :: "r"((uintptr_t)pcm_va + off) : "memory");
        }
        __asm__ volatile("dsb sy" ::: "memory");
        pcm_pa = kvtophys(pcm_va);
        if (pcm_pa) {
            y700_smmu_bypass_audio(pcm_pa, pcm_bytes);
        }
    }
    uint16_t apr_rcid = 0, apr_lcid = 6u;
    uint32_t apr_riid = 0, apr_riid_sz = 0;
    uint32_t rx_tail = d[2] % rsz;
    uint32_t rx_cmds = 0;
    for (unsigned tick = 0; tick < 300u; tick++) { /* 30s @ 100ms */
        uint32_t rx_head = d[3];
        while (rx_head < rsz && rx_tail != rx_head && rx_cmds < 256u) {
            uint32_t hdr[2];
            glink_rx_read(pva, rx_rel, rsz, rx_tail, hdr, 8u);
            uint16_t cmd    = (uint16_t)(hdr[0] & 0xffffu);
            uint16_t param1 = (uint16_t)(hdr[0] >> 16);
            uint32_t param2 = hdr[1];
            uint32_t advance = 8u;
            rx_cmds++;

            char b[192];
            if (cmd == 0u) { /* VERSION */
                snprintf(b, sizeof(b), "ADSP700 rx VER v=%u f=%x\n", param1, param2);
                adsp_log(b);
                glink_tx_u32x2(pva, tx479, tx_sz, d, ipcc_va, 1u, 1u, 1u); /* VERSION_ACK */
                adsp_log("ADSP700 tx VER_ACK(1,1)\n");
            } else if (cmd == 1u) { /* VERSION_ACK */
                ver_agreed = 1;
                snprintf(b, sizeof(b), "ADSP700 rx VER_ACK v=%u f=%x\n", param1, param2);
                adsp_log(b);
            } else if (cmd == 2u) { /* OPEN */
                uint32_t nlen = param2;
                if (nlen > 64u) nlen = 64u;
                char nm[65];
                memset(nm, 0, sizeof(nm));
                glink_rx_read(pva, rx_rel, rsz, rx_tail + 8u, nm, nlen);
                for (uint32_t k = 0; k < nlen; k++) {
                    if ((uint8_t)nm[k] < 0x20u || (uint8_t)nm[k] > 0x7eu) nm[k] = '\0';
                }
                snprintf(b, sizeof(b), "ADSP700 glink_open rcid=%u name='%s'\n", param1, nm);
                adsp_log(b);
                glink_tx_u32x2(pva, tx479, tx_sz, d, ipcc_va, 4u, param1, 0u); /* OPEN_ACK */
                if (strcmp(nm, "apr_audio_svc") == 0) {
                    apr_seen = 1;
                    apr_rcid = param1;
                    apr_open_sent = 1;
                    /* Complete bidirectional open on apr_audio_svc + advertise RX intents + request TX intent */
                    glink_tx_open(pva, tx479, tx_sz, d, ipcc_va, apr_lcid, "apr_audio_svc");
                    glink_tx_intent(pva, tx479, tx_sz, d, ipcc_va, apr_lcid, 4u, 512u);
                    glink_tx_u32x2(pva, tx479, tx_sz, d, ipcc_va, 7u, apr_lcid, 64u); /* RX_INTENT_REQ */
                    adsp_log("ADSP700 apr_setup sent OPEN+4x512+REQ64\n");
                }
                advance = 8u + ((param2 + 7u) & ~7u);
            } else if (cmd == 4u) { /* OPEN_ACK */
                if (param1 == apr_lcid) apr_acked = 1;
                snprintf(b, sizeof(b), "ADSP700 glink_open_ack lcid=%u\n", param1);
                adsp_log(b);
            } else if (cmd == 5u) { /* INTENT */
                uint32_t icnt = param2;
                uint32_t first_sz = 0, first_id = 0;
                if (icnt > 0) {
                    uint32_t pair[2];
                    glink_rx_read(pva, rx_rel, rsz, rx_tail + 8u, pair, 8u);
                    first_sz = pair[0];
                    first_id = pair[1];
                    if (param1 == apr_rcid && first_sz >= 20u && !apr_riid) {
                        apr_riid = first_id;
                        apr_riid_sz = first_sz;
                    }
                    if (param1 == apr_rcid && first_sz >= 512u && afe_riid_512_cnt < 24u) {
                        afe_riid_512[afe_riid_512_cnt++] = first_id;
                    }
                }
                if (first_id == 0u || first_id == 64u || first_id == 96u || first_id == 112u) {
                    snprintf(b, sizeof(b), "ADSP700 glink_intent rcid=%u cnt=%u first=%u/%u\n",
                             param1, icnt, first_id, first_sz);
                    adsp_log(b);
                }
                advance = 8u + ((icnt * 8u + 7u) & ~7u);
            } else if (cmd == 7u) { /* RX_INTENT_REQ */
                snprintf(b, sizeof(b), "ADSP700 rx_intent_req rcid=%u sz=%u\n", param1, param2);
                adsp_log(b);
                glink_tx_u32x2(pva, tx479, tx_sz, d, ipcc_va, 8u, param1, 1u); /* GRANTED */
            } else if (cmd == 9u || cmd == 12u) { /* TX_DATA / TX_DATA_CONT */
                uint32_t extra[2];
                glink_rx_read(pva, rx_rel, rsz, rx_tail + 8u, extra, 8u);
                uint32_t chunk = extra[0], left = extra[1];
                uint32_t words[10];
                memset(words, 0, sizeof(words));
                uint32_t rlen = chunk < 40u ? chunk : 40u;
                glink_rx_read(pva, rx_rel, rsz, rx_tail + 16u, words, rlen);
                snprintf(b, sizeof(b),
                         "ADSP700 apr_rx rcid=%u liid=%u sz=%u/%u w=%08x %08x %08x %08x %08x %08x %08x\n",
                         param1, param2, chunk, left,
                         words[0], words[1], words[2], words[3], words[4], words[5], words[6]);
                adsp_log(b);
                uint32_t hdr_bytes = ((words[0] >> 4) & 0xfu) * 4u;
                if (words[4] == 0x00010329u && hdr_bytes >= 20u && chunk >= hdr_bytes + 8u) { /* ADM_CMDRSP_DEVICE_OPEN_V5 */
                    uint32_t pl[2] = {0, 0};
                    glink_rx_read(pva, rx_rel, rsz, rx_tail + 16u + hdr_bytes, pl, 8u);
                    if (pl[0] == 0u) adm_copp_id = (uint16_t)(pl[1] & 0xffffu);
                    snprintf(b, sizeof(b), "ADSP700 ADM_OPEN_RSP h=%u st=%x copp=%u raw=%08x\n",
                             hdr_bytes, pl[0], adm_copp_id, pl[1]);
                    adsp_log(b);
                } else if (words[4] == 0x00010d93u && hdr_bytes >= 20u && chunk >= hdr_bytes + 4u) { /* ASM_CMDRSP_SHARED_MEM_MAP_REGIONS */
                    uint32_t mh = 0;
                    glink_rx_read(pva, rx_rel, rsz, rx_tail + 16u + hdr_bytes, &mh, 4u);
                    asm_mm_handle = mh;
                    snprintf(b, sizeof(b), "ADSP700 ASM_MEM_MAP_RSP h=%u handle=%08x\n", hdr_bytes, asm_mm_handle);
                    adsp_log(b);
                }
                /* Dump remaining words of AVCS_GET_VERSIONS_RSP so we see full ADSP build/service table */
                if (chunk > 28u) {
                    uint32_t more[16];
                    memset(more, 0, sizeof(more));
                    uint32_t mlen = (chunk - 28u) < 64u ? (chunk - 28u) : 64u;
                    glink_rx_read(pva, rx_rel, rsz, rx_tail + 16u + 28u, more, mlen);
                    snprintf(b, sizeof(b),
                             "ADSP700 apr_rx2 %08x %08x %08x %08x %08x %08x %08x %08x\n",
                             more[0], more[1], more[2], more[3], more[4], more[5], more[6], more[7]);
                    adsp_log(b);
                    snprintf(b, sizeof(b),
                             "ADSP700 apr_rx3 %08x %08x %08x %08x %08x %08x %08x %08x\n",
                             more[8], more[9], more[10], more[11], more[12], more[13], more[14], more[15]);
                    adsp_log(b);
                }
                /* Return intent with RX_DONE_W_REUSE (14) */
                glink_tx_u32x2(pva, tx479, tx_sz, d, ipcc_va, 14u, param1, param2);
                advance = 16u + ((chunk + 7u) & ~7u);
            } else if (cmd == 6u || cmd == 14u) { /* RX_DONE / RX_DONE_W_REUSE */
                snprintf(b, sizeof(b), "ADSP700 rx_done rcid=%u riid=%u\n", param1, param2);
                adsp_log(b);
            } else {
                snprintf(b, sizeof(b), "ADSP700 rx cmd=%u p1=%u p2=%x off=%x\n",
                         cmd, param1, param2, rx_tail);
                adsp_log(b);
            }

            rx_tail = (rx_tail + advance) % rsz;
            __asm__ volatile("dmb sy" ::: "memory");
            d[2] = rx_tail;
            ipcc_ring(ipcc_va, Y700_IPCC_LPASS_GLINK);
        }

        /* Once apr_audio_svc is acked AND we have a remote intent, send AVCS_GET_VERSIONS (0x00012905)! */
        if (apr_acked && apr_riid && !apr_ping_sent) {
            apr_ping_sent = 1;
            glink_tx_apr_ping(pva, tx479, tx_sz, d, ipcc_va, apr_lcid, apr_riid, 0x00012905u, 0x59373030u);
            char b[128];
            snprintf(b, sizeof(b), "ADSP700 apr_tx AVCS_GET_VERSIONS riid=%u/%u\n", apr_riid, apr_riid_sz);
            adsp_log(b);
        }
        /* Start with 1 short 660Hz ready chime (step 9), then launch permanent ShengAudio ring pump! */
        if (apr_ping_sent && afe_step < 10u && afe_riid_512_cnt >= 16u && tick >= afe_next_tick) {
            if (afe_step == 0u) {
                for (uint32_t pin = 138u; pin <= 141u; pin++) {
                    uintptr_t pva_pin = (uintptr_t)ml_io_map(0x0f100000ULL + pin * 0x1000u, 0x1000u);
                    if (pva_pin) {
                        *(volatile uint32_t *)pva_pin = (3u << 6) | (1u << 2);
                        __asm__ volatile("dsb sy" ::: "memory");
                    }
                }
                adsp_log("ADSP700 mi2s_early_mux 138..141=c4\n");
            }
            if (afe_step == 3u && !amps_init_done) {
                amps_init_done = 1;
                uintptr_t gva = (uintptr_t)ml_io_map(0x00100000ULL + 0x52000ULL, 0x1000u);
                if (gva && (*(volatile uint32_t *)(gva + 0x08u) & ((1u << 6) | (1u << 7))) == ((1u << 6) | (1u << 7))) {
                    scan_known_i2c(gva);
                }
            }
            uint32_t ri = afe_riid_512[afe_step];
            if (afe_step < 3u) {
                y700_send_afe_step(pva, tx479, tx_sz, d, ipcc_va, apr_lcid, ri, afe_step);
                afe_next_tick = tick + 10u; /* 1s */
            } else {
                y700_send_tone_step(pva, tx479, tx_sz, d, ipcc_va, apr_lcid, ri, afe_step,
                                    adm_copp_id, pcm_pa, pcm_bytes, asm_mm_handle);
                afe_next_tick = tick + ((afe_step >= 9u) ? 8u : 10u);
            }
            afe_step++;
        }

        /* After version agreed & 2s settled, open apr_audio_svc if ADSP hasn't opened it */
        if (ver_agreed && !apr_open_sent && !apr_seen && tick == 20u) {
            apr_open_sent = 1;
            glink_tx_open(pva, tx479, tx_sz, d, ipcc_va, apr_lcid, "apr_audio_svc");
            adsp_log("ADSP700 tx OPEN lcid=6 name='apr_audio_svc'\n");
        }
        if ((tick % 50u) == 0u) {
            char b[160];
            snprintf(b, sizeof(b), "ADSP700 glink_stat t=%us ver=%d cmds=%u apr=%d/%d riid=%u ping=%d d=%08x/%08x/%08x/%08x\n",
                     tick / 10u, ver_agreed, rx_cmds, apr_seen, apr_acked, apr_riid, apr_ping_sent, d[0], d[1], d[2], d[3]);
            adsp_log(b);
        }
        if (afe_step >= 10u && asm_mm_handle && tick >= afe_next_tick + 10u) {
            break; /* ready chime done, enter Stage 4 ring pump immediately */
        }
        adsp_sleep_ms(100);
    }

    {
        char db[128];
        snprintf(db, sizeof(db), "ADSP700 pre_stage4 h=%08x riid512=%u pa=%llx\n",
                 asm_mm_handle, afe_riid_512_cnt, (unsigned long long)pcm_pa);
        adsp_log(db);
    }

    if (!amps_init_done) {
        uintptr_t gcc_va = (uintptr_t)ml_io_map(0x00100000ULL + 0x52000ULL, 0x1000u);
        if (gcc_va) {
            uint32_t v52008 = *(volatile uint32_t *)(gcc_va + 0x08u);
            uint32_t v5200c = *(volatile uint32_t *)(gcc_va + 0x0cu);
            uint32_t v52010 = *(volatile uint32_t *)(gcc_va + 0x10u);
            char gbuf[128];
            snprintf(gbuf, sizeof(gbuf), "ADSP700 gcc 52008=%08x 5200c=%08x 52010=%08x\n",
                     v52008, v5200c, v52010);
            adsp_log(gbuf);
            if ((v52008 & ((1u << 6) | (1u << 7))) == ((1u << 6) | (1u << 7))) {
                scan_known_i2c(gcc_va);
            }
        }
    }
    if (asm_mm_handle && pcm_va && pcm_pa && afe_riid_512_cnt >= 20u) {
        void *ctl_raw = NULL;
        int16_t *out_ring = NULL;
        volatile uint32_t *want_ptr = NULL;
        int brc = y700_audio_bridge_start(&ctl_raw, &out_ring, &want_ptr);
        Y700AudioCtl *ctl = (Y700AudioCtl *)ctl_raw;
        {
            char sb[160];
            int32_t st[6] = {0,0,0,0,0,0};
            y700_audio_bridge_stats(st);
            snprintf(sb, sizeof(sb), "ADSP700 stage4_start brc=%d svc=%d ctl=%p ring=%p\n",
                     brc, st[0], ctl_raw, (void *)out_ring);
            adsp_log(sb);
        }
        adsp_log("ADSP700 stage2_done apr_audio_svc=UP\n");

        if (brc == 0 && ctl && out_ring && want_ptr) {
            /* Reserve 10 x 512B intents (afe_riid_512[10..19]) for the streaming ring pump. */
            const uint32_t kPeriodFrames = 480u;
            const uint32_t kPeriodBytes  = 480u * 4u; /* 1920 B (64B aligned) */
            const uint32_t kSlots        = 8u;
            const uint32_t kInFlightMax  = 4u;
            const uint32_t kRingFrames   = 65536u;
            const uint32_t kPoolN        = 10u;
            uint32_t pool_riid[10];
            uint8_t  pool_busy[10];
            for (uint32_t i = 0; i < kPoolN; i++) {
                pool_riid[i] = afe_riid_512[10u + i];
                pool_busy[i] = 0u;
            }
            uint32_t next_slot = 0u, in_flight = 0u, sent = 0u, done_n = 0u, seq = 100u;
            uint32_t loops = 0u, prev_want = 0u;
            uint32_t last_fault_loop = 0u;
            uint64_t next_frame = 0u;
            uint32_t burn_frames = 0u, burn_phase = 0u, burn_step = 0u, burn_amp = 0u, burn_max = 0u;
            int burn_active = 0;
            if (g_y700_burn_pct) {
                burn_active = 1;
                burn_amp = (32767u * g_y700_burn_pct) / 100u;
                burn_step = (uint32_t)(((uint64_t)g_y700_burn_hz << 32) / 48000ULL);
                burn_max = 48000u * g_y700_burn_secs;
            }
            /* b398: 2nd-order Butterworth high-pass (fc=180 Hz, fs=48 kHz, Q20 fixed point) on the
             * DSP-bypass output path. Cuts the bass current that trips CS35L45 AMP_SHORT at high
             * volume; mids/highs pass untouched (-0.1 dB @440 Hz, -3 dB @180 Hz, -10.6 dB @100 Hz). */
#define Y700_HPF_B0  1031251LL
#define Y700_HPF_B1 (-2062501LL)
#define Y700_HPF_B2  1031251LL
#define Y700_HPF_A1 (-2062215LL)
#define Y700_HPF_A2  1014211LL
            int64_t hpf_l_s1 = 0, hpf_l_s2 = 0, hpf_r_s1 = 0, hpf_r_s2 = 0;
            uint16_t sess_port = 0x0101u;
            uintptr_t seva4 = (uintptr_t)ml_io_map(0x00990000ULL, 0x1000u);
            adsp_sleep_ms(400); /* let the single ready chime finish */

            for (;;) {
                uint32_t cur_want = (*want_ptr & 1u);
                if (cur_want && !prev_want) {
                    /* StartOutput already anchored out_anchor_host/out_seq synchronously in Y700AudioBridge.cpp. */
                    next_frame = 0u;
                    hpf_l_s1 = hpf_l_s2 = hpf_r_s1 = hpf_r_s2 = 0;
                }
                prev_want = cur_want;

                /* 1. Drain GLINK RX */
                uint32_t rx_head = d[3];
                uint32_t guard = 0u;
                while (rx_head < rsz && rx_tail != rx_head && guard++ < 64u) {
                    uint32_t hdr[2];
                    glink_rx_read(pva, rx_rel, rsz, rx_tail, hdr, 8u);
                    uint16_t cmd    = (uint16_t)(hdr[0] & 0xffffu);
                    uint16_t param1 = (uint16_t)(hdr[0] >> 16);
                    uint32_t param2 = hdr[1];
                    uint32_t advance = 8u;
                    if (cmd == 9u || cmd == 12u) {
                        uint32_t extra[2];
                        glink_rx_read(pva, rx_rel, rsz, rx_tail + 8u, extra, 8u);
                        uint32_t chunk = extra[0];
                        uint32_t words[6];
                        memset(words, 0, sizeof(words));
                        glink_rx_read(pva, rx_rel, rsz, rx_tail + 16u, words, chunk < 24u ? chunk : 24u);
                        if (words[4] == 0x00010d99u && words[3] != 0x41534d49u) {
                            if (in_flight > 0u) in_flight--;
                            done_n++;
                            if (cur_want) {
                                ctl->out_frames += kPeriodFrames;
                            }
                        }
                        glink_tx_u32x2(pva, tx479, tx_sz, d, ipcc_va, 14u, param1, param2);
                        advance = 16u + ((chunk + 7u) & ~7u);
                    } else if (cmd == 6u || cmd == 14u) {
                        for (uint32_t i = 0; i < kPoolN; i++) {
                            if (pool_riid[i] == param2) { pool_busy[i] = 0u; break; }
                        }
                    } else if (cmd == 5u) {
                        advance = 8u + ((param2 * 8u + 7u) & ~7u);
                    } else if (cmd == 2u) {
                        glink_tx_u32x2(pva, tx479, tx_sz, d, ipcc_va, 4u, param1, 0u);
                        advance = 8u + ((param2 + 7u) & ~7u);
                    } else if (cmd == 7u) {
                        glink_tx_u32x2(pva, tx479, tx_sz, d, ipcc_va, 8u, param1, 1u);
                    }
                    rx_tail = (rx_tail + advance) % rsz;
                    __asm__ volatile("dmb sy" ::: "memory");
                    d[2] = rx_tail;
                    ipcc_ring(ipcc_va, Y700_IPCC_LPASS_GLINK);
                    rx_head = d[3];
                }

                /* 2. Keep 4 x 10ms periods queued at ADSP */
                while (in_flight < kInFlightMax) {
                    uint32_t pi = kPoolN;
                    for (uint32_t i = 0; i < kPoolN; i++) {
                        if (!pool_busy[i]) { pi = i; break; }
                    }
                    if (pi >= kPoolN) break;
                    uint32_t slot_off = next_slot * kPeriodBytes;
                    int16_t *dst = (int16_t *)((uintptr_t)pcm_va + slot_off);
                    if (cur_want) {
                        uint64_t written = ctl->out_written;
                        if (written > next_frame && (written - next_frame) > (kRingFrames / 2u)) {
                            /* Never fall more than half a ring behind CoreAudio's write cursor. */
                            next_frame = written - (kPeriodFrames * 8u);
                        }
                        if (written >= next_frame + kPeriodFrames) {
                            uint32_t idx = (uint32_t)(next_frame % kRingFrames);
                            for (uint32_t f = 0; f < kPeriodFrames; f++) {
                                uint32_t s = (idx + f) % kRingFrames;
                                /* Safe DSP-bypass scaling (0.5x = -6 dB) + b398 180 Hz high-pass biquad */
                                int32_t xl = ((int32_t)out_ring[s * 2u + 0u]) >> 1;
                                int32_t xr = ((int32_t)out_ring[s * 2u + 1u]) >> 1;
                                int32_t yl = (int32_t)((Y700_HPF_B0 * (int64_t)xl + hpf_l_s1) >> 20);
                                hpf_l_s1 = Y700_HPF_B1 * (int64_t)xl - Y700_HPF_A1 * (int64_t)yl + hpf_l_s2;
                                hpf_l_s2 = Y700_HPF_B2 * (int64_t)xl - Y700_HPF_A2 * (int64_t)yl;
                                int32_t yr = (int32_t)((Y700_HPF_B0 * (int64_t)xr + hpf_r_s1) >> 20);
                                hpf_r_s1 = Y700_HPF_B1 * (int64_t)xr - Y700_HPF_A1 * (int64_t)yr + hpf_r_s2;
                                hpf_r_s2 = Y700_HPF_B2 * (int64_t)xr - Y700_HPF_A2 * (int64_t)yr;
                                dst[f * 2u + 0u] = (int16_t)yl;
                                dst[f * 2u + 1u] = (int16_t)yr;
                                out_ring[s * 2u + 0u] = 0;
                                out_ring[s * 2u + 1u] = 0;
                            }
                            next_frame += kPeriodFrames;
                        } else {
                            memset(dst, 0, kPeriodBytes);
                            ctl->out_late++;
                        }
                    } else if (burn_active && burn_frames < burn_max) {
                        /* b396 burn-in test tone (idle path only): known digital amplitude through the same ASP path. */
                        static const int16_t bsin32[32] = {
                            0, 6392, 12540, 18204, 23170, 27245, 30274, 32138,
                            32767, 32138, 30274, 27245, 23170, 18204, 12540, 6392,
                            0, -6392, -12540, -18204, -23170, -27245, -30274, -32138,
                            -32767, -32138, -30274, -27245, -23170, -18204, -12540, -6392
                        };
                        for (uint32_t f = 0; f < kPeriodFrames; f++) {
                            burn_phase += burn_step;
                            int32_t sv = ((int32_t)bsin32[(burn_phase >> 27) & 31u] * (int32_t)burn_amp) / 32767;
                            dst[f * 2u + 0u] = (int16_t)sv;
                            dst[f * 2u + 1u] = (int16_t)sv;
                        }
                        if (burn_frames == 0u) adsp_log("ADSP700 BURN start\n");
                        burn_frames += kPeriodFrames;
                        if (burn_frames >= burn_max) {
                            adsp_log("ADSP700 BURN done\n");
                            burn_active = 0;
                        }
                    } else {
                        memset(dst, 0, kPeriodBytes);
                    }
                    for (uint32_t off = 0u; off < kPeriodBytes; off += 64u) {
                        __asm__ volatile("dc civac, %0" :: "r"((uintptr_t)dst + off) : "memory");
                    }
                    __asm__ volatile("dsb sy" ::: "memory");

                    uint8_t pkt[16u + 20u + 32u];
                    memset(pkt, 0, sizeof(pkt));
                    uint32_t w0 = 9u | ((uint32_t)apr_lcid << 16), apr_sz = 52u, zero = 0u;
                    uint32_t ri = pool_riid[pi];
                    memcpy(pkt + 0, &w0, 4u); memcpy(pkt + 4, &ri, 4u);
                    memcpy(pkt + 8, &apr_sz, 4u); memcpy(pkt + 12, &zero, 4u);
                    uint8_t *a = pkt + 16u;
                    a[0] = 0x50u; a[1] = 0x02u; a[2] = 52u; a[3] = 0u;
                    a[4] = 7u; a[5] = 5u; memcpy(a + 6, &sess_port, 2u);
                    a[8] = 7u; a[9] = 4u; memcpy(a + 10, &sess_port, 2u);
                    uint32_t tok = 0x59534100u + (next_slot & 0xffu), op = 0x00010dabu;
                    memcpy(a + 12, &tok, 4u); memcpy(a + 16, &op, 4u);
                    uint32_t lsw = (uint32_t)((pcm_pa + slot_off) & 0xffffffffu);
                    uint32_t msw = 1u;
                    uint32_t cur_seq = seq++;
                    memcpy(a + 20, &lsw,           4u);
                    memcpy(a + 24, &msw,           4u);
                    memcpy(a + 28, &asm_mm_handle, 4u);
                    memcpy(a + 32, &kPeriodBytes,  4u);
                    memcpy(a + 36, &cur_seq,       4u);
                    pool_busy[pi] = 1u;
                    glink_tx_cmd(pva, tx479, tx_sz, d, ipcc_va, pkt, sizeof(pkt));
                    next_slot = (next_slot + 1u) % kSlots;
                    in_flight++;
                    sent++;
                }

                if ((++loops % 2500u) == 0u) {
                    int32_t st[6] = {0,0,0,0,0,0};
                    y700_audio_bridge_stats(st);
                    uint32_t a_ge = 0, a_bl = 0, a_s1 = 0, a_s3 = 0, a_irq = 0;
                    uint32_t b_ge = 0, b_s1 = 0;
                    if (seva4) {
                        geni_cs35_rd32(seva4, 0x30u, 0x2014u, &a_ge, &a_irq);
                        geni_cs35_rd32(seva4, 0x30u, 0x2018u, &a_bl, &a_irq);
                        geni_cs35_rd32(seva4, 0x30u, 0xe090u, &a_s1, &a_irq);
                        geni_cs35_rd32(seva4, 0x30u, 0xe098u, &a_s3, &a_irq);
                        geni_cs35_rd32(seva4, 0x31u, 0x2014u, &b_ge, &a_irq);
                        geni_cs35_rd32(seva4, 0x31u, 0xe090u, &b_s1, &a_irq);
                    }
                    volatile uint32_t *dg = (volatile uint32_t *)((uintptr_t)ctl + 2048u);
                    uint32_t d_vol = dg[66], d_pk = dg[68];
                    char sb[240];
                    snprintf(sb, sizeof(sb),
                             "ADSP700 srv rq=%d want=%x ow=%llu late=%u vol=%u pk=%u amp=%x/%08x/%08x/%08x amp1=%x/%08x\n",
                             st[3], (unsigned)*want_ptr, (unsigned long long)ctl->out_written, ctl->out_late,
                             d_vol, d_pk, a_ge, a_bl, a_s1, a_s3, b_ge, b_s1);
                    adsp_log(sb);
                }

                /* b399: protection poll (~every 64 loops) on BOTH amps, keyed on latched EINT error bits
                 * only (same set as Linux cs35l45 spk_safe_err). b398's STS_1 bit24/12 check false-fired
                 * at idle/small signal after the vendor patch (STS_1=00400000 with EINT=0).
                 *   EINT_1 : bit31 AMP_SHORT, bit29 UVLO_VDDBATT, bit17 TEMP, bit8 BST_SHORT, bit7 BST_UVP -> 0xA0020180
                 *   EINT_2 : bit4 DSP_WDT_EXPIRE -> 0x00000010
                 *   EINT_3 : bit25 AMP_CAL_ERR -> 0x02000000
                 *   EINT_18: bit16 UVLO_VDDLV, bit15 GLOBAL_ERROR -> 0x00018000
                 * On fault: dump latched EINT/STS/state of both amps BEFORE clearing, then release + re-arm. */
                if ((loops & 63u) == 0u && seva4 && (loops - last_fault_loop) >= 1500u) {
                    uint32_t cg0 = 0, cs0 = 0, cg1 = 0, cs1 = 0, cirq = 0;
                    uint32_t ce10 = 0, ce20 = 0, ce30 = 0, ce180 = 0;
                    uint32_t ce11 = 0, ce21 = 0, ce31 = 0, ce181 = 0;
                    geni_cs35_rd32(seva4, 0x30u, 0x2014u, &cg0, &cirq);
                    geni_cs35_rd32(seva4, 0x30u, 0xe010u, &ce10, &cirq);
                    geni_cs35_rd32(seva4, 0x30u, 0xe014u, &ce20, &cirq);
                    geni_cs35_rd32(seva4, 0x30u, 0xe018u, &ce30, &cirq);
                    geni_cs35_rd32(seva4, 0x30u, 0xe054u, &ce180, &cirq);
                    geni_cs35_rd32(seva4, 0x30u, 0xe090u, &cs0, &cirq);
                    geni_cs35_rd32(seva4, 0x31u, 0x2014u, &cg1, &cirq);
                    geni_cs35_rd32(seva4, 0x31u, 0xe010u, &ce11, &cirq);
                    geni_cs35_rd32(seva4, 0x31u, 0xe014u, &ce21, &cirq);
                    geni_cs35_rd32(seva4, 0x31u, 0xe018u, &ce31, &cirq);
                    geni_cs35_rd32(seva4, 0x31u, 0xe054u, &ce181, &cirq);
                    geni_cs35_rd32(seva4, 0x31u, 0xe090u, &cs1, &cirq);
                    uint32_t pf0 = (ce10 & 0xA0020180u) | (ce20 & 0x00000010u) | (ce30 & 0x02000000u) | (ce180 & 0x00018000u);
                    uint32_t pf1 = (ce11 & 0xA0020180u) | (ce21 & 0x00000010u) | (ce31 & 0x02000000u) | (ce181 & 0x00018000u);
                    if (cg0 == 0u || cg1 == 0u || pf0 != 0u || pf1 != 0u) {
                        last_fault_loop = loops;
                        int32_t fst[6] = {0,0,0,0,0,0};
                        y700_audio_bridge_stats(fst);
                        volatile uint32_t *fdg = (volatile uint32_t *)((uintptr_t)ctl + 2048u);
                        char fb[256];
                        snprintf(fb, sizeof(fb),
                                 "ADSP700 AMP_FAULT ctx rq=%d want=%x ow=%llu late=%u vol=%u pk=%u loops=%u burn=%u g30=%x s30=%08x pf30=%08x g31=%x s31=%08x pf31=%08x\n",
                                 fst[3], (unsigned)*want_ptr, (unsigned long long)ctl->out_written, ctl->out_late,
                                 fdg[66], fdg[68], loops, burn_frames, cg0, cs0, pf0, cg1, cs1, pf1);
                        adsp_log(fb);
                        y700_amp_dump_state(seva4, "AMP_FAULT");
                        y700_amp_recover(seva4);
                    }
                }
                adsp_sleep_ms(2);
            }
        }
    }
    if (pcm_va) kmem_free(kernel_map, pcm_va, pcm_bytes);
    adsp_log("ADSP700 stage2_done apr_audio_svc=UP\n");
    kmem_free(kernel_map, sva, 4096u);
}

static void
adsp_log(const char *msg)
{
    if (&qcom_usb_debug_write && msg) {
        size_t len = strlen(msg);
        if (len > 0) {
            qcom_usb_debug_write(msg, len);
        }
    }
}

static void
adsp_sleep_ms(uint32_t ms)
{
    uint64_t deadline = 0;
    clock_interval_to_deadline(ms, NSEC_PER_MSEC, &deadline);
    assert_wait_deadline((event_t)&g_adsp_started, THREAD_UNINT, deadline);
    thread_block(THREAD_CONTINUE_NULL);
}

static void
adsp_clean_to_poc(const void *start, size_t len)
{
    if (!start || !len) {
        return;
    }
    uint64_t ctr = 0;
    __asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
    size_t line = (size_t)4u << ((ctr >> 16) & 0xfu);
    if (line < 16u || line > 256u) {
        line = 64u;
    }
    uintptr_t p = (uintptr_t)start & ~(uintptr_t)(line - 1u);
    uintptr_t end = (uintptr_t)start + len;
    while (p < end) {
        __asm__ volatile("dc cvac, %0" :: "r"(p) : "memory");
        p += line;
    }
    __asm__ volatile("dsb sy" ::: "memory");
}

static inline uint64_t
adsp_scm_pil_fn(uint32_t cmd)
{
    return 0x42000000ULL | ((uint64_t)QCOM_SCM_SVC_PIL << 8) | (uint64_t)cmd;
}

static Y700ScmRes
adsp_scm_call(uint64_t fn, uint64_t arginfo, uint64_t p0, uint64_t p1, uint64_t p2)
{
    boolean_t was = ml_set_interrupts_enabled(FALSE);
    Y700ScmRes out = { -1000, 0 };
    uint64_t first = fn;
    uint64_t a6 = 0;
    unsigned resume = 0;
    unsigned busy = 0;

    while (resume < 1000u) {
        register uint64_t x0 __asm__("x0") = first;
        register uint64_t x1 __asm__("x1") = arginfo;
        register uint64_t x2 __asm__("x2") = p0;
        register uint64_t x3 __asm__("x3") = p1;
        register uint64_t x4 __asm__("x4") = p2;
        register uint64_t x5 __asm__("x5") = 0;
        register uint64_t x6 __asm__("x6") = a6;
        register uint64_t x7 __asm__("x7") = 0;

        __asm__ volatile(
            "smc #0"
            : "+r"(x0), "+r"(x1), "+r"(x2), "+r"(x3), "+r"(x4), "+r"(x5), "+r"(x6), "+r"(x7)
            :
            : "x8", "x9", "x10", "x11", "x12", "x13", "x14", "x15", "x16", "x17", "memory"
        );

        if (x0 == 1ULL) {
            first = 1ULL;
            a6 = x6;
            resume++;
            continue;
        }
        if ((int64_t)x0 == -12 && busy++ < 20u) {
            first = fn;
            a6 = 0;
            ml_set_interrupts_enabled(was);
            adsp_sleep_ms(10);
            was = ml_set_interrupts_enabled(FALSE);
            continue;
        }
        out.a0 = (int64_t)x0;
        out.a1 = x1;
        break;
    }

    ml_set_interrupts_enabled(was);
    return out;
}

static int
adsp_file_read(vnode_t vp, uint64_t file_size, uint64_t off, void *dst, size_t len)
{
    if (!vp || !dst || off > file_size || len > (size_t)(file_size - off)) {
        return -1;
    }
    uio_t u = uio_create(1, (off_t)off, UIO_SYSSPACE, UIO_READ);
    if (!u) {
        return -2;
    }
    int rc = uio_addiov(u, CAST_USER_ADDR_T(dst), len);
    if (!rc) {
        rc = VNOP_READ(vp, u, 0, vfs_context_kernel());
    }
    if (!rc && uio_resid(u) != 0) {
        rc = -3;
    }
    uio_free(u);
    return rc;
}

static void
adsp_read_words(uintptr_t va, uint32_t *w0, uint32_t *w1)
{
    if (va) {
        volatile uint32_t *p = (volatile uint32_t *)va;
        *w0 = p[0];
        *w1 = p[1];
    } else {
        *w0 = 0xdeadbeefu;
        *w1 = 0xdeadbeefu;
    }
}

static void
adsp_emit_status(int st, const Y700ScmRes *r_init, const Y700ScmRes *r_mem, const Y700ScmRes *r_auth,
                 uint32_t fw_size, uintptr_t smem_va, uintptr_t adsp_va)
{
    uint32_t s0 = 0, s1 = 0, a0 = 0, a1 = 0;
    adsp_read_words(smem_va, &s0, &s1);
    adsp_read_words(adsp_va, &a0, &a1);

    char line[192];
    int n = snprintf(line, sizeof(line),
                     "ADSP700 st=%d init=%lld/%llx mem=%lld/%llx auth=%lld/%llx fw=%u smem=%08x/%08x adsp=%08x/%08x\n",
                     st,
                     (long long)r_init->a0, (unsigned long long)r_init->a1,
                     (long long)r_mem->a0, (unsigned long long)r_mem->a1,
                     (long long)r_auth->a0, (unsigned long long)r_auth->a1,
                     fw_size, s0, s1, a0, a1);
    if (n > 0) {
        adsp_log(line);
    }
}

static int
adsp_is_hash_seg(const Y700Elf32Phdr *p)
{
    return ((p->p_flags & PF_TYPE_MASK) == PF_TYPE_HASH);
}

static void
y700_adsp_thread(void *param, wait_result_t wr)
{
    (void)param;
    (void)wr;

    int st = 0;
    Y700ScmRes r_init = { -99, 0 };
    Y700ScmRes r_mem  = { -99, 0 };
    Y700ScmRes r_auth = { -99, 0 };
    uint32_t fw_size = 0;

    /* Wait so USB CDC ACM serial is ready before mapping or logging */
    adsp_sleep_ms(12000);
    adsp_log("ADSP700 start base=8a100000 size=01d00000\n");

    /* Only map 1 page (4 KiB) each for status reads; never ml_io_map 29 MiB at once! */
    uintptr_t smem_va = (uintptr_t)ml_io_map((vm_offset_t)Y700_SMEM_BASE, (vm_size_t)0x1000u);
    uintptr_t adsp_va = (uintptr_t)ml_io_map((vm_offset_t)Y700_ADSP_BASE, (vm_size_t)0x1000u);

    if (!smem_va || !adsp_va) {
        st = -1;
        goto report_loop;
    }

    adsp_emit_status(st, &r_init, &r_mem, &r_auth, fw_size, smem_va, adsp_va);

    /* 1. Wait for /private/var/ngpu/firmware/audio/adsp.mbn */
    vnode_t vp = NULLVP;
    vfs_context_t ctx = vfs_context_kernel();
    for (unsigned attempt = 0; attempt < 30u; attempt++) {
        if (vnode_open(Y700_ADSP_FW_PATH, FREAD, 0, 0, &vp, ctx) == 0 && vp != NULLVP) {
            break;
        }
        vp = NULLVP;
        st = 1; /* waiting for file */
        if ((attempt % 3u) == 0u) {
            adsp_emit_status(st, &r_init, &r_mem, &r_auth, fw_size, smem_va, adsp_va);
        }
        adsp_sleep_ms(2000);
    }

    if (vp == NULLVP) {
        st = -2; /* file open timeout */
        goto report_loop;
    }

    struct vnode_attr va;
    VATTR_INIT(&va);
    VATTR_WANTED(&va, va_data_size);
    if (vnode_getattr(vp, &va, ctx) != 0 || va.va_data_size < sizeof(Y700Elf32Ehdr) || va.va_data_size > 0x02000000ULL) {
        vnode_close(vp, FREAD, ctx);
        st = -3; /* bad file size */
        goto report_loop;
    }

    uint64_t fsz = va.va_data_size;
    fw_size = (uint32_t)fsz;
    st = 2; /* file opened */

    /* 2. Parse ELF32 header & program headers */
    Y700Elf32Ehdr ehdr;
    if (adsp_file_read(vp, fsz, 0, &ehdr, sizeof(ehdr)) != 0 ||
        ehdr.e_ident[0] != 0x7f || ehdr.e_ident[1] != 'E' ||
        ehdr.e_ident[2] != 'L'  || ehdr.e_ident[3] != 'F' ||
        ehdr.e_ident[4] != 1    || ehdr.e_ident[5] != 1   ||
        ehdr.e_phentsize != sizeof(Y700Elf32Phdr) ||
        ehdr.e_phnum == 0 || ehdr.e_phnum > QCOM_MDT_MAX_PHDRS) {
        vnode_close(vp, FREAD, ctx);
        st = -4; /* bad elf header */
        goto report_loop;
    }

    uint32_t hdr_size = ehdr.e_phoff + (uint32_t)ehdr.e_phnum * (uint32_t)sizeof(Y700Elf32Phdr);
    if (hdr_size > fsz || hdr_size > 0x10000u) {
        vnode_close(vp, FREAD, ctx);
        st = -5; /* bad phdr bounds */
        goto report_loop;
    }

    Y700Elf32Phdr phdrs[QCOM_MDT_MAX_PHDRS];
    memset(phdrs, 0, sizeof(phdrs));
    if (adsp_file_read(vp, fsz, ehdr.e_phoff, phdrs, (size_t)ehdr.e_phnum * sizeof(Y700Elf32Phdr)) != 0) {
        vnode_close(vp, FREAD, ctx);
        st = -6; /* phdr read failed */
        goto report_loop;
    }

    uint64_t min_pa = ~0ULL;
    uint64_t max_pa = 0ULL;
    int hash_idx = -1;
    unsigned load_cnt = 0;

    for (unsigned i = 0; i < ehdr.e_phnum; i++) {
        const Y700Elf32Phdr *p = &phdrs[i];
        if (adsp_is_hash_seg(p)) {
            hash_idx = (int)i;
        }
        if (p->p_type != PT_LOAD || p->p_memsz == 0 || (p->p_flags & PF_TYPE_MASK) == PF_TYPE_HASH) {
            continue;
        }
        if (p->p_filesz > p->p_memsz) {
            vnode_close(vp, FREAD, ctx);
            st = -7;
            goto report_loop;
        }
        uint64_t seg_start = (uint64_t)p->p_paddr;
        uint64_t seg_end = seg_start + (uint64_t)p->p_memsz;
        if (seg_start < min_pa) min_pa = seg_start;
        if (seg_end > max_pa) max_pa = seg_end;
        load_cnt++;
    }

    if (hash_idx < 0 || load_cnt == 0 || max_pa <= min_pa) {
        vnode_close(vp, FREAD, ctx);
        st = -8; /* missing hash or load segments */
        goto report_loop;
    }

    uint64_t span = ((max_pa + 0xfffULL) & ~0xfffULL) - min_pa;
    const Y700Elf32Phdr *hp = &phdrs[hash_idx];
    uint64_t hash_off = (hdr_size + hp->p_filesz == fsz) ? hdr_size : (uint64_t)hp->p_offset;
    uint32_t meta_size = hdr_size + hp->p_filesz;

    if (span == 0 || span > Y700_ADSP_SIZE || hp->p_filesz == 0 || hash_off + hp->p_filesz > fsz || meta_size > 0x100000u) {
        vnode_close(vp, FREAD, ctx);
        st = -9; /* span or hash out of bounds */
        goto report_loop;
    }

    {
        char info[160];
        int n = snprintf(info, sizeof(info),
                         "ADSP700 elf fw=%u loads=%u min=%08llx span=%08llx meta=%u hidx=%d\n",
                         fw_size, load_cnt,
                         (unsigned long long)min_pa, (unsigned long long)span,
                         meta_size, hash_idx);
        if (n > 0) adsp_log(info);
    }

    /* 3. Allocate physically contiguous MDT metadata buffer (below 4 GiB, 4 KiB aligned) */
    vm_offset_t meta_va = 0;
    vm_size_t meta_alloc = (vm_size_t)((meta_size + 0xfffu) & ~0xfffu);
    kern_return_t kr = kmem_alloc_contig(kernel_map, &meta_va, meta_alloc, 0xfffULL,
                                         (ppnum_t)0x100000u, (ppnum_t)0u, KMA_NONE, VM_KERN_MEMORY_IOKIT);
    if (kr != KERN_SUCCESS || !meta_va) {
        char ebuf[96];
        snprintf(ebuf, sizeof(ebuf), "ADSP700 meta_fail kr=%d sz=%u\n", (int)kr, (unsigned)meta_alloc);
        adsp_log(ebuf);
        vnode_close(vp, FREAD, ctx);
        st = -10; /* contig alloc failed */
        goto report_loop;
    }

    uint64_t meta_pa = kvtophys(meta_va);
    {
        char mbuf[96];
        snprintf(mbuf, sizeof(mbuf), "ADSP700 meta_ok pa=%llx sz=%u\n", (unsigned long long)meta_pa, (unsigned)meta_alloc);
        adsp_log(mbuf);
    }
    if (!meta_pa) {
        kmem_free(kernel_map, meta_va, meta_alloc);
        vnode_close(vp, FREAD, ctx);
        st = -11; /* kvtophys failed */
        goto report_loop;
    }

    memset((void *)meta_va, 0, meta_alloc);
    if (adsp_file_read(vp, fsz, 0, (void *)meta_va, hdr_size) != 0 ||
        adsp_file_read(vp, fsz, hash_off, (uint8_t *)meta_va + hdr_size, hp->p_filesz) != 0) {
        kmem_free(kernel_map, meta_va, meta_alloc);
        vnode_close(vp, FREAD, ctx);
        st = -12; /* meta read failed */
        goto report_loop;
    }
    adsp_clean_to_poc((const void *)meta_va, meta_size);

    /* 4. PAS init_image(pas_id=1, meta_pa) */
    st = 3;
    r_init = adsp_scm_call(adsp_scm_pil_fn(QCOM_SCM_PAS_INIT_IMAGE),
                           2ULL | (2ULL << 6),
                           Y700_ADSP_PAS_ID, meta_pa, 0ULL);
    {
        char sbuf[96];
        snprintf(sbuf, sizeof(sbuf), "ADSP700 init rc=%lld/%llx\n", (long long)r_init.a0, (unsigned long long)r_init.a1);
        adsp_log(sbuf);
    }
    if (r_init.a0 != 0 || r_init.a1 != 0) {
        kmem_free(kernel_map, meta_va, meta_alloc);
        vnode_close(vp, FREAD, ctx);
        st = -13; /* PAS init_image failed */
        goto report_loop;
    }

    /* 5. PAS mem_setup(pas_id=1, 0x8A100000, span) */
    st = 4;
    r_mem = adsp_scm_call(adsp_scm_pil_fn(QCOM_SCM_PAS_MEM_SETUP),
                          3ULL,
                          Y700_ADSP_PAS_ID, Y700_ADSP_BASE, span);
    {
        char sbuf[96];
        snprintf(sbuf, sizeof(sbuf), "ADSP700 mem rc=%lld/%llx\n", (long long)r_mem.a0, (unsigned long long)r_mem.a1);
        adsp_log(sbuf);
    }
    if (r_mem.a0 != 0 || r_mem.a1 != 0) {
        kmem_free(kernel_map, meta_va, meta_alloc);
        vnode_close(vp, FREAD, ctx);
        st = -14; /* PAS mem_setup failed */
        goto report_loop;
    }

    /* 6. Relocate ELF32 PT_LOAD segments into 0x8A100000 via bcopy_phys (0 IO submap usage!) */
    st = 5;
    vm_offset_t bounce_va = 0;
    const size_t bounce_sz = 16384u;
    kern_return_t bkr = kmem_alloc_contig(kernel_map, &bounce_va, bounce_sz, 0xfffULL,
                                          (ppnum_t)0x100000u, (ppnum_t)0u, KMA_NONE, VM_KERN_MEMORY_IOKIT);
    {
        char bbuf[96];
        snprintf(bbuf, sizeof(bbuf), "ADSP700 bnc kr=%d va=%llx\n", (int)bkr, (unsigned long long)bounce_va);
        adsp_log(bbuf);
    }
    if (bkr != KERN_SUCCESS || !bounce_va) {
        kmem_free(kernel_map, meta_va, meta_alloc);
        vnode_close(vp, FREAD, ctx);
        st = -15;
        goto report_loop;
    }
    uint64_t bounce_pa = kvtophys(bounce_va);
    {
        char bbuf[96];
        snprintf(bbuf, sizeof(bbuf), "ADSP700 bnc_pa=%llx\n", (unsigned long long)bounce_pa);
        adsp_log(bbuf);
    }
    if (!bounce_pa) {
        kmem_free(kernel_map, bounce_va, bounce_sz);
        kmem_free(kernel_map, meta_va, meta_alloc);
        vnode_close(vp, FREAD, ctx);
        st = -15;
        goto report_loop;
    }

    for (unsigned i = 0; i < ehdr.e_phnum; i++) {
        const Y700Elf32Phdr *p = &phdrs[i];
        if (p->p_type != PT_LOAD || p->p_memsz == 0 || (p->p_flags & PF_TYPE_MASK) == PF_TYPE_HASH) {
            continue;
        }
        uint64_t pos = (uint64_t)p->p_paddr - min_pa;
        {
            char sbuf[128];
            snprintf(sbuf, sizeof(sbuf), "ADSP700 seg=%u pos=%llx f=%u m=%u\n",
                     i, (unsigned long long)pos, (unsigned)p->p_filesz, (unsigned)p->p_memsz);
            adsp_log(sbuf);
        }
        if (pos + (uint64_t)p->p_memsz > Y700_ADSP_SIZE) {
            kmem_free(kernel_map, bounce_va, bounce_sz);
            kmem_free(kernel_map, meta_va, meta_alloc);
            vnode_close(vp, FREAD, ctx);
            st = -16;
            goto report_loop;
        }
        for (uint32_t off = 0; off < p->p_memsz; ) {
            uint32_t rem = p->p_memsz - off;
            uint32_t chunk = rem < bounce_sz ? rem : (uint32_t)bounce_sz;
            if (off < p->p_filesz) {
                uint32_t copy_n = p->p_filesz - off;
                if (copy_n > chunk) copy_n = chunk;
                if (adsp_file_read(vp, fsz, (uint64_t)p->p_offset + off, (void *)bounce_va, copy_n) != 0) {
                    kmem_free(kernel_map, bounce_va, bounce_sz);
                    kmem_free(kernel_map, meta_va, meta_alloc);
                    vnode_close(vp, FREAD, ctx);
                    st = -17;
                    goto report_loop;
                }
                if (chunk > copy_n) {
                    memset((uint8_t *)bounce_va + copy_n, 0, chunk - copy_n);
                }
            } else {
                memset((void *)bounce_va, 0, chunk);
            }
            uint32_t copy_chunk = (chunk + 63u) & ~63u;
            if (copy_chunk > (uint32_t)bounce_sz) copy_chunk = (uint32_t)bounce_sz;
            if (pos + off + copy_chunk <= Y700_ADSP_SIZE && copy_chunk > chunk) {
                memset((uint8_t *)bounce_va + chunk, 0, copy_chunk - chunk);
            } else {
                copy_chunk = chunk;
            }
            adsp_clean_to_poc((const void *)bounce_va, copy_chunk);
            bcopy_phys((addr64_t)bounce_pa, (addr64_t)(Y700_ADSP_BASE + pos + off), (vm_size_t)copy_chunk);
            off += chunk;
        }
        {
            char sbuf[64];
            snprintf(sbuf, sizeof(sbuf), "ADSP700 seg_ok=%u\n", i);
            adsp_log(sbuf);
        }
    }
    adsp_log("ADSP700 copy_ok\n");

    kmem_free(kernel_map, bounce_va, bounce_sz);
    kmem_free(kernel_map, meta_va, meta_alloc);
    vnode_close(vp, FREAD, ctx);
    __asm__ volatile("dsb sy" ::: "memory");

    /* 7. PAS auth_and_reset(pas_id=1) */
    st = 6;
    r_auth = adsp_scm_call(adsp_scm_pil_fn(QCOM_SCM_PAS_AUTH_RESET),
                           1ULL,
                           Y700_ADSP_PAS_ID, 0ULL, 0ULL);
    {
        char sbuf[96];
        snprintf(sbuf, sizeof(sbuf), "ADSP700 auth rc=%lld/%llx\n", (long long)r_auth.a0, (unsigned long long)r_auth.a1);
        adsp_log(sbuf);
    }
    if (r_auth.a0 != 0 || r_auth.a1 != 0) {
        st = -18; /* PAS auth_and_reset failed */
        goto report_loop;
    }

    st = 7; /* PAS boot succeeded! */
    y700_probe_smem(smem_va);

report_loop:
    for (unsigned i = 0; i < 30u; i++) {
        adsp_emit_status(st, &r_init, &r_mem, &r_auth, fw_size, smem_va, adsp_va);
        adsp_sleep_ms(2000);
    }
    thread_terminate(current_thread());
}

void
y700_adsp_probe(void)
{
    if (__atomic_exchange_n(&g_adsp_started, 1, __ATOMIC_SEQ_CST) != 0) {
        return;
    }
    {
        uint32_t bv = 0;
        if (PE_parse_boot_argn("yb", &bv, sizeof bv) && bv >= 1u && bv <= 100u) g_y700_burn_pct = bv;
        if (PE_parse_boot_argn("yhz", &bv, sizeof bv) && bv >= 50u && bv <= 8000u) g_y700_burn_hz = bv;
        if (PE_parse_boot_argn("ybs", &bv, sizeof bv) && bv >= 1u && bv <= 120u) g_y700_burn_secs = bv;
        if (g_y700_burn_pct) {
            char bb[128];
            snprintf(bb, sizeof(bb), "ADSP700 BURN cfg pct=%u hz=%u secs=%u\n",
                     g_y700_burn_pct, g_y700_burn_hz, g_y700_burn_secs);
            adsp_log(bb);
        }
    }
    thread_t t = THREAD_NULL;
    if (kernel_thread_start(y700_adsp_thread, NULL, &t) == KERN_SUCCESS && t != THREAD_NULL) {
        thread_deallocate(t);
    }
}
