// SPDX-License-Identifier: BSD-2-Clause-Patent
// Lenovo Legion Y700 Gen 1 (TB-9707F, SM8250/kona) QCA6390 Bluetooth bring-up.
//
// Hardware (stock 9707f.dts): BT UART = QUPv3_0 SE6 qcom,qup_uart@998000 (GIC SPI 607 ->
// INTID 639), pins CTS16/RTS17/TX18/RX19 function "qup6" (mux 1), BT_EN = GPIO21,
// SW_CTRL = GPIO124 (north TLMM tile 0x0f900000), WCN rails through sheng_wcn_power_get.
//
// Flow: power the WCN rails, enable GPLL0 + QUPv3_0 GCC clocks (kona layout), program the
// SE6 RCG to 7.3728 MHz, prepare the GENI UART DMA engine, release BT_EN, then let the
// QcaBluetooth core (btqca) download the QCA6390 firmware/NVM and switch to 3.2 Mbaud.
// After qbt_boot() the controller is driven by a tiny in-kernel HCI host: three LE
// advertising commands make it a connectable BLE peripheral named "Y700-UniXNU".
#include <IOKit/IOService.h>
#include <IOKit/IOPlatformExpert.h>
#include <IOKit/IOLib.h>
#include <IOKit/IOLocks.h>
#include <IOKit/IODeviceMemory.h>
#include <IOKit/IOMemoryDescriptor.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <libkern/c++/OSSharedPtr.h>
#include <kern/thread.h>
#include <kern/task.h>
#include <pexpert/pexpert.h>
#include <sys/errno.h>
#include <sys/param.h>
#include <sys/conf.h>
#include <sys/fcntl.h>
#include <sys/uio.h>
#include <sys/proc.h>
#include <sys/select.h>
#include <sys/vnode.h>
#include <sys/vfs_context.h>
#include <kern/locks.h>
#include <miscfs/devfs/devfs.h>
#include <stdarg.h>
#include <stdint.h>
#include <string.h>

#include "qbt.h"
#include "qbt_geni.h"
#include "qbt_geni_regs.h"
#include "qbt_transport.h"
#include "QcomRpmh.h"
#include "SmmuBypass.h"
#include "WcnPower.h"
#include "BluetoothFirmware.h"

extern "C" IOReturn armcpu_spi_attach(uint32_t intid, bool edge, void (*handler)(void *), void *context,
                                      uint32_t *readback, uint64_t *router);
extern "C" IOReturn armcpu_spi_mask(uint32_t intid, bool masked);
extern "C" size_t qcom_usb_debug_write(const void *, size_t) __attribute__((weak_import));
extern "C" size_t qcom_usb_debug_enqueue(const void *, size_t) __attribute__((weak_import));
extern "C" { volatile uint32_t native_wifi_stats[29]; }

namespace {

// ---- kona register map (SM8250 GCC, QUPv3_0 SE6, north TLMM, apps SMMU) ----
constexpr uint64_t kGccBase = 0x100000, kGccSize = 0x80000;
constexpr uint64_t kUartBase = 0x998000, kUartSize = 0x4000;
constexpr uint64_t kWrapperBase = 0x9c0000, kWrapperSize = 0x2000;
constexpr uint64_t kTlmmBase = 0x0f900000, kTlmmSize = 0x100000;
constexpr uint64_t kSmmuBase = 0x15000000, kSmmuSize = 0xd0000;

constexpr uint32_t kGccGpll0Vote = 0x52018, kGccGpll0Mode = 0x0;
constexpr uint32_t kGccQupVote = 0x52008;
constexpr uint32_t kVoteQupAll = (1u << 6) | (1u << 7) | (1u << 8) | (1u << 9) | (1u << 16);
constexpr uint32_t kHaltMAhb = 0x17004, kHaltSAhb = 0x17008, kHaltS6 = 0x1772c;
constexpr uint32_t kHaltCore = 0x23000, kHaltCore2x = 0x23008;
constexpr uint32_t kRcgS6 = 0x17730;          // gcc_qupv3_wrap0_s6_clk_src, parent GPLL0 even (cfg 6, 300 MHz)
constexpr uint32_t kClkOff = 1u << 31, kHwcgOn = 1u << 1;

constexpr uint16_t kQupSmmuSid = 0x5a3;
constexpr uint32_t kBtIntid = 32u + 607u;
constexpr uint32_t kDmaBytes = 32768;
constexpr uint32_t kBootBaud = 3200000;

constexpr uint32_t kPinCts = 16, kPinRts = 17, kPinTx = 18, kPinRx = 19;
constexpr uint32_t kPinBtEn = 21, kPinSwCtrl = 124;
constexpr uint32_t kFuncQup6 = 1;
constexpr uint32_t kPullDisable = 0, kPullDown = 1, kPullUp = 3;
constexpr uint32_t kGpioOe = 1u << 9;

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

struct Bt {
    Region gcc, uart, wrapper, tlmm, smmu;
    IOBufferMemoryDescriptor *dma = nullptr;
    uint64_t dmaPhys = 0;
    uint8_t *dmaVirt = nullptr;
    struct qbt *core = nullptr;
    struct qbt_geni geni = {};
    uint64_t pending = 0;
    bool resources = false, powered = false, serialIrq = false;
    uint8_t address[6] = {};
    bool reenable = false;      // advertising was terminated (e.g. a link came and went)
    uint32_t linkEvents = 0;
    bool connUp = false;
    uint16_t connHandle = 0;
    uint32_t attRx = 0, attTx = 0, aclTx = 0, aclRxLog = 0, nocpLog = 0;
    uint32_t attRxLog = 0, attTxLog = 0, aclTxLog = 0;
    uint32_t otherEvtLog = 0, smpLog = 0, otherLog = 0, otherLog2 = 0;
};
Bt bt;

// Diagnostic progress markers for the watcher thread (the boot console is not attached until late in boot,
// so anything logged before that is lost; the watcher re-prints the state once the host is listening).
volatile uint32_t btStage;
volatile int32_t btError;
volatile uint32_t btEnabled = 0xeeee;   // 0xeeee = probe entry not reached, 0xdead = parse failed
char btLast[120];                       // most recent [bt] message, re-printed by the watcher
char btTrail[640];                      // the recent [bt] messages back to back, re-printed by the watcher

void btTrailAdd(const char *line, size_t len) {
    size_t used = strlen(btTrail);
    if (len >= sizeof btTrail) { line += len - (sizeof btTrail - 1); len = sizeof btTrail - 1; }
    if (used + len > sizeof btTrail - 1) {
        size_t drop = used + len - (sizeof btTrail - 1), i = drop;
        while (i < used && btTrail[i] != '\n') ++i;
        if (i < used) ++i;
        memmove(btTrail, btTrail + i, used - i);
        used -= i;
        btTrail[used] = 0;
    }
    memcpy(btTrail + used, line, len);
    btTrail[used + len] = 0;
}

void btPrint(const char *line, size_t len) {
    // Backlog-only path: no controller poll and no USB lock, so it is safe from any kernel thread.
    if (qcom_usb_debug_enqueue) qcom_usb_debug_enqueue(line, len);
}

void btLog(const char *fmt, ...) {
    if (!qcom_usb_debug_enqueue) return;
    char line[256];
    int n = snprintf(line, sizeof line, "[bt] ");
    if (n < 0) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line + n, sizeof line - (size_t)n - 1, fmt, ap);
    va_end(ap);
    size_t len = strlen(line);
    if (len > sizeof line - 2) len = sizeof line - 2;
    line[len++] = '\n';
    unsigned c = 0;
    while (c + 1 < sizeof btLast && c < len && line[c] != '\n') { btLast[c] = line[c]; ++c; }
    btLast[c] = 0;
    btTrailAdd(line, len);
    btPrint(line, len);
}

#define BT_STAGE(n) do { btStage = (uint32_t)(n); } while (0)

// ---- /dev/cu.bluetooth: H4 UART transport character device for iPadOS bluetoothd ----
// iPadOS 17's bluetoothd H4 transport opens /dev/cu.bluetooth (fallback /dev/uart.bluetooth) and
// exchanges raw H4 packets over read()/write() with termios/select.  The QCA6390 is driven by the
// worker thread, so this cdev is a pair of byte FIFOs: bytes written by bluetoothd are drained
// from tx by the worker into qbt_transmit(); controller bytes returned by qbt_step() are queued
// in rx by the worker (through hostReceive) and read by bluetoothd.  While the device is open the
// built-in minimal HCI host is bypassed and bluetoothd owns the controller.
constexpr unsigned kTtyFifo = 8192;
void wake(void *chan);   // defined below (time section)
constexpr const char *kTtyCuName = "cu.bluetooth";
constexpr const char *kTtyUartName = "uart.bluetooth";
struct BtTermios64 { uint64_t iflag, oflag, cflag, lflag; uint8_t cc[20]; uint32_t pad; uint64_t ispeed, ospeed; };
struct BtTtyState {
    int major = -1;
    void *node = nullptr;
    void *alias = nullptr;
    bool open = false, closing = false, nodeStarted = false;
    bool rselUsed = false, wselUsed = false;
    struct selinfo rsel = {};
    struct selinfo wsel = {};
    BtTermios64 termios = {};
    uint32_t speed = kBootBaud;
    uint32_t rxHead = 0, rxLen = 0, txHead = 0, txLen = 0;
    uint8_t rx[kTtyFifo] = {};
    uint8_t tx[kTtyFifo] = {};
    uint64_t rxDropped = 0, rxBytes = 0, txBytes = 0, rxTaken = 0;
    uint32_t opens = 0, closes = 0, txLogs = 0, nodeTries = 0;
};
BtTtyState tty;
lck_mtx_t *gTtyLock = nullptr;
lck_grp_t *gTtyGrp = nullptr;
struct cdevsw gTtyCdevsw = {};

// 64-bit client ioctls (sys/ttycom.h, sys/filio.h, IOKit/serial/ioss.h), as in QcaBluetooth qbt_tty.c.
constexpr uint32_t kTtTiocgeta = 0x40487413u, kTtTiocseta = 0x80487414u, kTtTiocsetaw = 0x80487415u, kTtTiocsetaf = 0x80487416u;
constexpr uint32_t kTtTiocexcl = 0x2000740du, kTtTiocnxcl = 0x2000740eu, kTtTiocflush = 0x80047410u, kTtTiocdrain = 0x2000745eu;
constexpr uint32_t kTtTiocoutq = 0x40047473u, kTtTiocmget = 0x4004746au, kTtTiocmset = 0x8004746du, kTtTiocmbis = 0x8004746cu;
constexpr uint32_t kTtTiocmbic = 0x8004746bu, kTtTiocsdtr = 0x20007479u, kTtTioccdtr = 0x20007478u;
constexpr uint32_t kTtFionread = 0x4004667fu, kTtFionbio = 0x8004667eu, kTtFioasync = 0x8004667du, kTtIossiospeed = 0x80085402u;

bool ttyLockInit() {
    if (gTtyLock) return true;
    lck_grp_t *grp = lck_grp_alloc_init("unixnu.bt.tty", LCK_GRP_ATTR_NULL);
    if (!grp) return false;
    lck_mtx_t *mtx = lck_mtx_alloc_init(grp, LCK_ATTR_NULL);
    if (!mtx) { lck_grp_free(grp); return false; }
    gTtyGrp = grp;
    gTtyLock = mtx;
    return true;
}
void ttyFifoPut(uint8_t *fifo, uint32_t head, uint32_t *len, const uint8_t *data, uint32_t n) {
    uint32_t at = (head + *len) % kTtyFifo;
    uint32_t first = n < kTtyFifo - at ? n : kTtyFifo - at;
    memcpy(fifo + at, data, first);
    if (n > first) memcpy(fifo, data + first, n - first);
    *len += n;
}
void ttyFifoGet(const uint8_t *fifo, uint32_t *head, uint32_t *len, uint8_t *data, uint32_t n) {
    uint32_t first = n < kTtyFifo - *head ? n : kTtyFifo - *head;
    memcpy(data, fifo + *head, first);
    if (n > first) memcpy(data + first, fifo, n - first);
    *head = (*head + n) % kTtyFifo;
    *len -= n;
}
void ttyWakeReaders() { wakeup(&tty.rxLen); if (tty.rselUsed) { tty.rselUsed = false; selwakeup(&tty.rsel); } }
void ttyWakeWriters() { wakeup(&tty.txLen); if (tty.wselUsed) { tty.wselUsed = false; selwakeup(&tty.wsel); } }
void ttyTermiosDefault() {
    memset(&tty.termios, 0, sizeof tty.termios);
    tty.termios.cflag = 0x300 | 0x800 | 0x8000 | 0x10000 | 0x20000;   // CS8|CREAD|CRTSCTS|CLOCAL
    tty.termios.ispeed = tty.termios.ospeed = tty.speed;
}
int ttyStatus() {   // called with the lock held
    if (!tty.open || tty.closing) return ENXIO;
    return 0;
}
int ttyOpen(dev_t dev, int flags, int devtype, struct proc *p) {
    (void)dev; (void)devtype;
    if (!gTtyLock) return ENXIO;
    lck_mtx_lock(gTtyLock);
    if (tty.open) { lck_mtx_unlock(gTtyLock); return EBUSY; }
    tty.open = true;
    tty.closing = false;
    tty.rxHead = tty.rxLen = tty.txHead = tty.txLen = 0;
    ttyTermiosDefault();
    ++tty.opens;
    lck_mtx_unlock(gTtyLock);
    btLog("tty open pid=%d flags=%x opens=%u", proc_pid(p), flags, tty.opens);
    wake(nullptr);
    return 0;
}
int ttyClose(dev_t dev, int flags, int devtype, struct proc *p) {
    (void)dev; (void)flags; (void)devtype; (void)p;
    if (!gTtyLock) return 0;
    lck_mtx_lock(gTtyLock);
    tty.closing = true;
    ttyWakeReaders();
    ttyWakeWriters();
    uint64_t rx = tty.rxBytes, tx = tty.txBytes, drop = tty.rxDropped, taken = tty.rxTaken;
    uint32_t opens = tty.opens, closes = tty.closes + 1;
    tty.closes = closes;
    tty.open = false;
    tty.closing = false;
    tty.rxHead = tty.rxLen = tty.txHead = tty.txLen = 0;
    lck_mtx_unlock(gTtyLock);
    btLog("tty close opens=%u closes=%u rx=%llu tx=%llu rx_taken=%llu drop=%llu", opens, closes, rx, tx, taken, drop);
    wake(nullptr);
    return 0;
}
int ttyRead(dev_t dev, struct uio *uio, int ioflag) {
    (void)dev;
    if (!gTtyLock) return ENXIO;
    uint8_t chunk[512];
    int error = 0;
    lck_mtx_lock(gTtyLock);
    while (!tty.rxLen) {
        error = ttyStatus();
        if (error) break;
        if (ioflag & IO_NDELAY) { error = EAGAIN; break; }
        error = msleep(&tty.rxLen, gTtyLock, PZERO | PCATCH, "bttty", nullptr);
        if (error) break;
    }
    if (error) { lck_mtx_unlock(gTtyLock); return error; }
    bool taken = false;
    while (tty.rxLen && uio_resid(uio) > 0) {
        uint32_t n = tty.rxLen < sizeof chunk ? tty.rxLen : (uint32_t)sizeof chunk;
        if ((user_ssize_t)n > uio_resid(uio)) n = (uint32_t)uio_resid(uio);
        ttyFifoGet(tty.rx, &tty.rxHead, &tty.rxLen, chunk, n);
        tty.rxTaken += n;
        taken = true;
        lck_mtx_unlock(gTtyLock);
        error = uiomove((const char *)chunk, (int)n, uio);
        lck_mtx_lock(gTtyLock);
        if (error) break;
    }
    lck_mtx_unlock(gTtyLock);
    if (taken) wake(nullptr);   // room in rx: qbt flush() can deliver whatever was held back
    return error;
}
int ttyWrite(dev_t dev, struct uio *uio, int ioflag) {
    (void)dev;
    if (!gTtyLock) return ENXIO;
    uint8_t chunk[512];
    int error = 0;
    while (uio_resid(uio) > 0 && !error) {
        uint32_t n = uio_resid(uio) < (user_ssize_t)sizeof chunk ? (uint32_t)uio_resid(uio) : (uint32_t)sizeof chunk;
        lck_mtx_lock(gTtyLock);
        while (!(error = ttyStatus()) && n > kTtyFifo - tty.txLen) {
            if (ioflag & IO_NDELAY) { error = EAGAIN; break; }
            error = msleep(&tty.txLen, gTtyLock, PZERO | PCATCH, "btttyw", nullptr);
            if (error) break;
        }
        lck_mtx_unlock(gTtyLock);
        if (error) break;
        error = uiomove((char *)chunk, (int)n, uio);
        if (error) break;
        bool doLog = false;
        lck_mtx_lock(gTtyLock);
        error = ttyStatus();
        if (!error && n > kTtyFifo - tty.txLen) error = EIO;
        if (!error) {
            ttyFifoPut(tty.tx, tty.txHead, &tty.txLen, chunk, n);
            if (tty.txLogs < 24) { ++tty.txLogs; doLog = true; }
        }
        lck_mtx_unlock(gTtyLock);
        if (error) break;
        if (doLog) {
            char hex[64];
            unsigned o = 0;
            uint32_t show = n < 12 ? n : 12;
            for (uint32_t i = 0; i < show && o + 4 < sizeof hex; ++i) o += (unsigned)snprintf(hex + o, sizeof hex - o, "%02x ", chunk[i]);
            hex[o] = 0;
            btLog("tty tx n=%u [%s]", n, hex);
        }
        wake(nullptr);
    }
    return error;
}
int ttySelect(dev_t dev, int which, void *wql, struct proc *p) {
    (void)dev;
    if (!gTtyLock) return 0;
    int ready = 0;
    lck_mtx_lock(gTtyLock);
    int status = ttyStatus();
    if (which == FREAD) {
        if (tty.rxLen || status) ready = 1;
        else { tty.rselUsed = true; selrecord(p, &tty.rsel, wql); }
    } else if (which == FWRITE) {
        if (tty.txLen < kTtyFifo || status) ready = 1;
        else { tty.wselUsed = true; selrecord(p, &tty.wsel, wql); }
    }
    lck_mtx_unlock(gTtyLock);
    return ready;
}
int ttyIoctl(dev_t dev, u_long cmd, caddr_t data, int fflag, struct proc *p) {
    (void)dev; (void)fflag; (void)p;
    if (!gTtyLock) return ENOTTY;
    int error = 0;
    lck_mtx_lock(gTtyLock);
    switch ((uint32_t)cmd) {
    case kTtTiocgeta:
        memcpy(data, &tty.termios, sizeof tty.termios);
        break;
    case kTtTiocseta: case kTtTiocsetaw: case kTtTiocsetaf:
        memcpy(&tty.termios, data, sizeof tty.termios);
        break;
    case kTtIossiospeed: {
        uint64_t speed = 0;
        memcpy(&speed, data, sizeof speed);
        tty.termios.ispeed = tty.termios.ospeed = speed;
        break;
    }
    case kTtTiocflush: {
        int what = 0;
        memcpy(&what, data, sizeof what);
        if (!what || (what & FREAD)) tty.rxHead = tty.rxLen = 0;
        break;
    }
    case kTtTiocoutq: { int n = (int)tty.txLen; memcpy(data, &n, sizeof n); break; }
    case kTtFionread: { int n = (int)tty.rxLen; memcpy(data, &n, sizeof n); break; }
    case kTtTiocmget: { int lines = 0x002 | 0x004 | 0x020 | 0x040 | 0x100; memcpy(data, &lines, sizeof lines); break; }
    case kTtTiocdrain: {
        struct timespec ts = {1, 0};
        while (tty.txLen && !error && !ttyStatus()) error = msleep(&tty.txLen, gTtyLock, PZERO | PCATCH, "btttyd", &ts);
        if (error == EWOULDBLOCK) error = 0;
        break;
    }
    case kTtTiocexcl: case kTtTiocnxcl: case kTtTiocmset: case kTtTiocmbis: case kTtTiocmbic:
    case kTtTiocsdtr: case kTtTioccdtr: case kTtFionbio: case kTtFioasync:
        break;
    default:
        error = ENOTTY;
    }
    lck_mtx_unlock(gTtyLock);
    return error;
}
bool ttyMakeNode() {
    if (!gTtyLock) return false;
    lck_mtx_lock(gTtyLock);
    if (tty.major < 0) {
        gTtyCdevsw.d_open = ttyOpen;
        gTtyCdevsw.d_close = ttyClose;
        gTtyCdevsw.d_read = ttyRead;
        gTtyCdevsw.d_write = ttyWrite;
        gTtyCdevsw.d_ioctl = ttyIoctl;
        gTtyCdevsw.d_select = ttySelect;
        gTtyCdevsw.d_type = 0;
        tty.major = cdevsw_add(-1, &gTtyCdevsw);
        if (tty.major >= 0) (void)cdevsw_setkqueueok(tty.major, &gTtyCdevsw, 0);
    }
    if (tty.major >= 0 && !tty.node)
        tty.node = devfs_make_node(makedev(tty.major, 0), DEVFS_CHAR, UID_ROOT, GID_WHEEL, 0666, kTtyCuName);
    if (tty.major >= 0 && !tty.alias)
        tty.alias = devfs_make_node(makedev(tty.major, 0), DEVFS_CHAR, UID_ROOT, GID_WHEEL, 0666, kTtyUartName);
    bool made = tty.node != nullptr;
    lck_mtx_unlock(gTtyLock);
    return made;
}
void ttyNodeThread(void *, wait_result_t) {
    thread_set_thread_name(current_thread(), "y700-bt-tty");
    unsigned tries = 0;
    while (!ttyMakeNode() && ++tries < 600) IOSleep(100);
    tty.nodeTries = tries;
    tty.nodeStarted = tty.node != nullptr;
    btLog("tty node %s tries=%u major=%d alias=%d", tty.node ? "made" : "failed", tries, tty.major, tty.alias ? 1 : 0);
    thread_terminate(current_thread());
}
void ttyInit() {
    if (!ttyLockInit()) { btLog("tty lock init failed"); return; }
    if (ttyMakeNode()) {
        btLog("tty node made major=%d alias=%d", tty.major, tty.alias ? 1 : 0);
    } else if (!tty.nodeStarted) {
        tty.nodeStarted = true;
        thread_t th = nullptr;
        if (kernel_thread_start(ttyNodeThread, nullptr, &th) == KERN_SUCCESS) thread_deallocate(th);
        else btLog("tty node thread start failed");
    }
}
// Controller -> host bytes, called on the worker thread through the platform receive callback.
size_t ttyReceive(const uint8_t *data, size_t n) {
    if (!gTtyLock) return n;
    lck_mtx_lock(gTtyLock);
    if (!tty.open || tty.closing) {
        tty.rxDropped += n;
        lck_mtx_unlock(gTtyLock);
        return n;
    }
    uint32_t room = kTtyFifo - tty.rxLen;
    uint32_t take = n < room ? (uint32_t)n : room;
    if (!take) { lck_mtx_unlock(gTtyLock); return 0; }   // full: qbt keeps the rest for a later flush
    ttyFifoPut(tty.rx, tty.rxHead, &tty.rxLen, data, take);
    tty.rxBytes += take;
    ttyWakeReaders();
    lck_mtx_unlock(gTtyLock);
    return take;
}
// Host -> controller bytes written by bluetoothd, drained on the worker thread.
void ttyPumpTx() {
    if (!gTtyLock || !bt.core) return;
    uint8_t buf[128];
    for (;;) {
        lck_mtx_lock(gTtyLock);
        if (!tty.open || tty.closing || !tty.txLen) { lck_mtx_unlock(gTtyLock); break; }
        uint32_t cap = (uint32_t)qbt_transmit_capacity(bt.core);
        if (!cap) { lck_mtx_unlock(gTtyLock); break; }
        uint32_t n = tty.txLen < sizeof buf ? tty.txLen : (uint32_t)sizeof buf;
        if (n > cap) n = cap;
        ttyFifoGet(tty.tx, &tty.txHead, &tty.txLen, buf, n);
        ttyWakeWriters();
        lck_mtx_unlock(gTtyLock);
        int e = qbt_transmit(bt.core, buf, n);
        if (e) { btLog("tty tx -> %d n=%u", e, n); break; }
        tty.txBytes += n;
    }
}

// ---- Skywalk kernel control transport (com.apple.uart.sk.bluetooth) for bluetoothd ----
volatile int gSkPowerReq = 0;   // 0=none, 1=on, -1=off
char gSkFw[64];
uint32_t gSkBaud = kBootBaud;
bool gSkReady = false;
uint64_t gSkTxBytes = 0, gSkRxBytes = 0;


int skPowerCb(void *, bool enabled) {
    __atomic_store_n(&gSkPowerReq, enabled ? 1 : -1, __ATOMIC_RELEASE);
    wake(nullptr);
    return 0;
}

void skPumpTx() {
    if (!bt.core || !gSkReady) return;
    uint8_t buf[128];
    for (;;) {
        if (!qbt_transport_tx_pending()) break;
        uint32_t cap = (uint32_t)qbt_transmit_capacity(bt.core);
        if (!cap) break;
        uint32_t want = cap < sizeof buf ? cap : (uint32_t)sizeof buf;
        uint32_t n = qbt_transport_tx_take(buf, want);
        if (!n) break;
        int e = qbt_transmit(bt.core, buf, n);
        if (e) { btLog("sk tx -> %d n=%u", e, n); break; }
        if (gSkTxBytes < 900) btLog("sk tx n=%u %02x %02x %02x %02x %02x", n, buf[0], n>1?buf[1]:0, n>2?buf[2]:0, n>3?buf[3]:0, n>4?buf[4]:0);
        gSkTxBytes += n;
    }
}

// ---- time ----
uint64_t nowNs(void *) {
    uint64_t ns = 0;
    absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
    return ns;
}
void wake(void *) {
    __atomic_store_n(&bt.pending, 1u, __ATOMIC_RELEASE);
    thread_wakeup((event_t)&bt.pending);
}
void waitUntil(void *, uint64_t deadline) {
    uint64_t now = nowNs(nullptr);
    if (deadline <= now) return;
    uint64_t delta = 0;
    nanoseconds_to_absolutetime(deadline - now, &delta);
    uint64_t absolute = mach_absolute_time() + delta;
    if (__atomic_exchange_n(&bt.pending, 0u, __ATOMIC_ACQ_REL)) return;
    assert_wait_deadline((event_t)&bt.pending, THREAD_UNINT, absolute);
    if (__atomic_exchange_n(&bt.pending, 0u, __ATOMIC_ACQ_REL)) thread_wakeup((event_t)&bt.pending);
    thread_block(THREAD_CONTINUE_NULL);
}

// ---- cache maintenance for the GENI DMA window ----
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
void dmaSync(void *, const struct qbt_dma_buffer *buffer, size_t bytes, bool device, bool tx) {
    if (bytes && (device || !tx)) cacheRange(buffer->bytes, bytes, tx ? 0 : (device ? 1 : 2));
}

// ---- GENI SE6 access + kona GCC clocks ----
uint32_t urd(uint32_t r) { return rd32(bt.uart.va, r); }
void uwr(uint32_t r, uint32_t v) { wr32(bt.uart.va, r, v); }
uint32_t ioRead(void *, uint32_t r) { return urd(r); }
void ioWrite(void *, uint32_t r, uint32_t v) { uwr(r, v); }
void ioBarrier(void *) { __asm__ volatile("dsb sy" ::: "memory"); }

void pinCfg(uint32_t gpio, uint32_t cfg) { wr32(bt.tlmm.va, gpio * 0x1000u, cfg); }
void pinOut(uint32_t gpio, uint32_t cfgNoOe, bool high) {
    uintptr_t p = bt.tlmm.va + gpio * 0x1000u;
    uint32_t io = rd32(p, 4);
    io = high ? (io | 2u) : (io & ~2u);
    wr32(p, 4, io);
    wr32(p, 0, cfgNoOe | kGpioOe);
}

bool qupClockRunning(void) {
    uint32_t core = rd32(bt.gcc.va, kHaltCore), core2 = rd32(bt.gcc.va, kHaltCore2x);
    uint32_t mahb = rd32(bt.gcc.va, kHaltMAhb), sahb = rd32(bt.gcc.va, kHaltSAhb), s6 = rd32(bt.gcc.va, kHaltS6);
    auto running = [](uint32_t v) { return !(v & kClkOff) || (v & kHwcgOn); };
    return !(core & kClkOff) && !(core2 & kClkOff) && running(mahb) && running(sahb) && !(s6 & kClkOff);
}
int clockInit(void) {
    wr32(bt.gcc.va, kGccGpll0Vote, rd32(bt.gcc.va, kGccGpll0Vote) | 1u);
    for (unsigned i = 0; i < 10000 && !(rd32(bt.gcc.va, kGccGpll0Mode) & (1u << 31)); ++i) IODelay(10);
    wr32(bt.gcc.va, kGccQupVote, rd32(bt.gcc.va, kGccQupVote) | kVoteQupAll);
    bool ok = false;
    for (unsigned i = 0; i < 2000 && !ok; ++i) { ok = qupClockRunning(); if (!ok) IODelay(10); }
    if (!ok) return -ETIMEDOUT;
    return 0;
}

// Program gcc_qupv3_wrap0_s6_clk_src: DFS off, parent GPLL0 even (6), dual-edge MND mode.
int clockSource(uint32_t baud, uint32_t *hzOut) {
    uint32_t m, n, hz;
    switch (baud) {
        case 115200: m = 384; n = 15625; hz = 7372800; break;
        case 3000000: m = 4; n = 25; hz = 48000000; break;
        case 3200000: m = 64; n = 375; hz = 51200000; break;
        case 4000000: m = 16; n = 75; hz = 64000000; break;
        default: return -EINVAL;
    }
    uintptr_t g = bt.gcc.va;
    uint32_t dfs = rd32(g, kRcgS6 + 0x14);
    wr32(g, kRcgS6 + 0x14, dfs & ~1u);
    if (rd32(g, kRcgS6 + 0x14) & 1u) return -EIO;
    wr32(g, kRcgS6 + 0x08, (rd32(g, kRcgS6 + 0x08) & ~0xffffu) | m);
    wr32(g, kRcgS6 + 0x0c, (rd32(g, kRcgS6 + 0x0c) & ~0xffffu) | (~(n - m) & 0xffffu));
    wr32(g, kRcgS6 + 0x10, (rd32(g, kRcgS6 + 0x10) & ~0xffffu) | (~n & 0xffffu));
    uint32_t cfg = rd32(g, kRcgS6 + 0x04);
    cfg = (cfg & ~(0x1fu | 0x700u | 0x3000u | 0x100000u)) | 1u | (6u << 8) | (2u << 12);
    wr32(g, kRcgS6 + 0x04, cfg);
    wr32(g, kRcgS6, rd32(g, kRcgS6) | 1u);
    for (unsigned i = 0; i < 1000; ++i) {
        if (!(rd32(g, kRcgS6) & 1u)) { *hzOut = hz; return 0; }
        IODelay(1);
    }
    return -ETIMEDOUT;
}

// ---- GENI engine bring-up ----
void irqMask(void *, bool masked);
size_t rxBytes(void *, const uint8_t *bytes, size_t n);
int stopEngine(void) {
    irqMask(nullptr, true);
    uwr(G_IRQ_EN, 0);
    if (urd(G_STATUS) & (G_M_ACTIVE | G_S_ACTIVE)) {
        uwr(G_M_CTRL, G_ABORT);
        uwr(G_S_CTRL, G_ABORT);
        unsigned i = 0;
        for (; i < 1000; ++i) {
            if (!(urd(G_STATUS) & (G_M_ACTIVE | G_S_ACTIVE))) break;
            IODelay(1);
        }
        if (i == 1000) { btLog("engine abort timeout status=%x", urd(G_STATUS)); return -ETIMEDOUT; }
    }
    uwr(0xc58, 1);          // SE_DMA_TX_FSM_RST
    uwr(0xd58, 1);          // SE_DMA_RX_FSM_RST
    bool cleared = false;
    for (unsigned i = 0; i < 1000; ++i) {
        if (!(urd(0xc58) & 1u) && !(urd(0xd58) & 1u)) { cleared = true; break; }
        IODelay(1);
    }
    if (!cleared) btLog("dma fsm reset bits tx=%x rx=%x", urd(0xc58), urd(0xd58));
    uwr(G_M_CLEAR, UINT32_MAX);
    uwr(G_S_CLEAR, UINT32_MAX);
    uwr(G_TX_CLEAR, UINT32_MAX);
    uwr(G_RX_CLEAR, UINT32_MAX);
    return 0;
}

int prepareEngine(void) {
    struct qbt_dma_buffer tx, rx[QBT_GENI_RX_COUNT];
    memset(&tx, 0, sizeof tx);
    memset(rx, 0, sizeof rx);
    tx.bytes = bt.dmaVirt;
    tx.address = bt.dmaPhys;
    tx.capacity = QBT_GENI_TX_SIZE;
    for (unsigned i = 0; i < QBT_GENI_RX_COUNT; ++i) {
        rx[i].bytes = bt.dmaVirt + QBT_GENI_TX_SIZE + i * QBT_GENI_RX_SIZE;
        rx[i].address = bt.dmaPhys + QBT_GENI_TX_SIZE + i * QBT_GENI_RX_SIZE;
        rx[i].capacity = QBT_GENI_RX_SIZE;
    }
    static const struct qbt_geni_ops geniOps = {
        nullptr, ioRead, ioWrite, ioBarrier, dmaSync, nowNs, irqMask, wake, rxBytes
    };
    BT_STAGE(161);
    int e = qbt_geni_prepare(&bt.geni, &geniOps, &tx, rx);
    if (e) { btLog("geni_prepare %d", e); return e; }
    uint32_t hz = 0;
    BT_STAGE(162);
    e = clockSource(115200, &hz);
    if (e) { btLog("clock 115200 -> %d", e); return e; }
    BT_STAGE(163);
    e = qbt_geni_set_rate(&bt.geni, 115200, hz, 16);
    if (e) { btLog("geni_set_rate 115200 -> %d", e); return e; }
    BT_STAGE(164);
    return 0;
}

void serialIrq(void *) { qbt_geni_irq(&bt.geni); }

void irqMask(void *, bool masked) {
    if (bt.serialIrq) (void)armcpu_spi_mask(kBtIntid, masked);
}
size_t rxBytes(void *, const uint8_t *bytes, size_t n) {
    return bt.core ? qbt_receive(bt.core, bytes, n) : n;
}

// ---- qbt platform ops ----
void *platAllocate(void *, size_t n) { return IOMallocData(n); }
void platRelease(void *, void *p, size_t n) { IOFreeData(p, n); }
size_t writeUart(void *, const uint8_t *bytes, size_t n) { return qbt_geni_write(&bt.geni, bytes, n); }
bool drained(void *) { return qbt_geni_drained(&bt.geni); }
int flow(void *, bool enabled) { qbt_geni_set_flow(&bt.geni, enabled); return 0; }
int clockVote(void *, bool on) {
    // The SE6 clock never gates: refuse the sleep request so qbt keeps the UART clocked.
    return on ? 0 : -1;
}
void pump(void *) {
    if (qbt_geni_service(&bt.geni)) wake(nullptr);
    if (bt.geni.state == QBT_GENI_FAILED && bt.core) qbt_fail(bt.core, bt.geni.error);
}
int quiesce(void) {
    uint64_t end = nowNs(nullptr) + 40000000ull;
    for (;;) {
        int e = qbt_geni_quiesce(&bt.geni);
        if (!e) return 0;
        if (e != -EINPROGRESS && e != -EBUSY) return e;
        pump(nullptr);
        if (bt.geni.state == QBT_GENI_STOPPED) return 0;
        if (nowNs(nullptr) >= end) return -ETIMEDOUT;
        uint64_t next = qbt_geni_deadline(&bt.geni);
        if (next > end) next = end;
        waitUntil(nullptr, next);
    }
}
int setRate(void *, uint32_t baud) {
    if (bt.geni.state == QBT_GENI_FAILED) return bt.geni.error;
    int e = quiesce();
    if (e) { btLog("quiesce %d", e); return e; }
    uint32_t hz = 0;
    e = clockSource(baud, &hz);
    if (!e) e = qbt_geni_set_rate(&bt.geni, baud, hz, 16);
    if (!e) e = qbt_geni_resume(&bt.geni);
    btLog("setRate %u -> %d (hz=%u)", baud, e, hz);
    return e;
}

// ---- controller -> host HCI packets (after qbt_set_service) ----
uint8_t hciRx[1024];
unsigned hciRxLen = 0;
uint8_t aclAssemble[512];          // ACL payload reassembly (L2CAP PDU across fragments)
unsigned aclAssembleLen = 0;
uint16_t aclAssembleHandle = 0;
bool cmdDone = false;
uint16_t cmdOpcode = 0;
uint8_t cmdStatus = 0xff;
uint8_t cmdReply[64];
unsigned cmdReplyLen = 0;

size_t hostReceive(void *, const uint8_t *bytes, size_t n) {
    if (qbt_transport_active()) {
        uint8_t patched[8];
        const uint8_t *outb = bytes;
        if (n >= 3 && bytes[0] == 0x04) {
            uint8_t ev = bytes[1];
            if (ev == 0x03 && n >= 14) btLog("sk EV ConnComplete st=%02x h=%02x%02x type=%02x", bytes[3], bytes[5], bytes[4], bytes[12]);
            else if (ev == 0x05 && n >= 7) btLog("sk EV Disconn st=%02x h=%02x%02x rsn=%02x", bytes[3], bytes[5], bytes[4], bytes[6]);
            else if (ev == 0x08 && n >= 7) btLog("sk EV EncChg st=%02x h=%02x%02x en=%02x", bytes[3], bytes[5], bytes[4], bytes[6]);
            else if (ev == 0x0f && n >= 7 && bytes[3] != 0) btLog("sk EV CmdStatus st=%02x op=%02x%02x", bytes[3], bytes[6], bytes[5]);
            else if (ev == 0x3e && n >= 7 && (bytes[3] == 0x01 || bytes[3] == 0x0a)) btLog("sk EV LEConn sub=%02x st=%02x h=%02x%02x", bytes[3], bytes[4], bytes[6], bytes[5]);
        } else if (n >= 5 && bytes[0] == 0x02) {
            static uint32_t skAclRx = 0;
            ++skAclRx;
            if (skAclRx <= 12 || (skAclRx % 20) == 0)
                btLog("sk ACL rx #%u n=%u h=%02x%02x", skAclRx, (unsigned)n, bytes[2], bytes[1]);
        }
        if (n >= 7 && bytes[0] == 0x04 && bytes[1] == 0x0e && bytes[6] != 0x00) {
            btLog("sk rx ERR n=%u %02x %02x %02x %02x %02x %02x %02x",
                  (unsigned)n, bytes[0], bytes[1], bytes[2], bytes[3], bytes[4], bytes[5], bytes[6]);
            if (n <= 8 && bytes[5] == 0x20 && bytes[4] >= 0x06 && bytes[4] <= 0x0c && bytes[6] == 0x0c) {
                memcpy(patched, bytes, n);
                patched[6] = 0x00;
                if (n == 8) patched[7] = 0x00;
                outb = patched;
                btLog("sk rx patched 0x20%02x status 0c -> 00", bytes[4]);
            }
        }
        uint32_t taken = qbt_transport_receive(outb, (uint32_t)n);
        if (gSkRxBytes < 600) btLog("sk rx n=%u %02x %02x %02x %02x %02x %02x %02x", taken, bytes[0], n>1?bytes[1]:0, n>2?bytes[2]:0, n>3?bytes[3]:0, n>4?bytes[4]:0, n>5?bytes[5]:0, n>6?bytes[6]:0);
        gSkRxBytes += taken;
        return taken;
    }
    if (tty.open) return ttyReceive(bytes, n);   // bluetoothd owns the transport while /dev/cu.bluetooth is open
    size_t room = sizeof hciRx - hciRxLen;
    if (room) {
        size_t take = n < room ? n : room;
        memcpy(hciRx + hciRxLen, bytes, take);
        hciRxLen += (unsigned)take;
    }
    return n;
}

// ---- minimal GATT server + ATT responder (so a central such as Windows/Bleak can connect) ----
constexpr unsigned kAttLocalMtu = 100;
struct GattAttr {
    uint16_t handle;
    uint16_t type;
    uint8_t len;
    uint8_t writable;
    uint8_t val[40];
};
GattAttr gAttrs[16];
unsigned gAttrCount = 0;
unsigned gAttMtu = 23;

void gattAdd(uint16_t handle, uint16_t type, const void *val, unsigned len, uint8_t writable) {
    if (gAttrCount >= sizeof gAttrs / sizeof gAttrs[0]) return;
    GattAttr &a = gAttrs[gAttrCount++];
    memset(&a, 0, sizeof a);
    a.handle = handle; a.type = type; a.writable = writable;
    if (len > sizeof a.val) len = sizeof a.val;
    a.len = (uint8_t)len;
    if (val && len) memcpy(a.val, val, len);
}

// Handles: GAP 0x1800 (1..5), GATT 0x1801 (6..9), custom 0xFFF0 (10..15).
void gattInit(void) {
    if (gAttrCount) return;
    static const uint8_t uGap[2] = {0x00, 0x18}, uGatt[2] = {0x01, 0x18}, uCus[2] = {0xf0, 0xff};
    static const uint8_t zero2[2] = {0, 0};
    static const uint8_t cName[5] = {0x02, 0x03, 0x00, 0x00, 0x2a};   // read, value handle 3, 0x2A00
    static const uint8_t cApp[5] = {0x02, 0x05, 0x00, 0x01, 0x2a};    // read, value handle 5, 0x2A01
    static const uint8_t appVal[2] = {0x80, 0x01};
    static const uint8_t cSvcChg[5] = {0x20, 0x08, 0x00, 0x05, 0x2a}; // indicate, value handle 8, 0x2A05
    static const uint8_t svcChgVal[4] = {0x01, 0x00, 0xff, 0xff};
    static const uint8_t cStatus[5] = {0x1a, 0x0c, 0x00, 0xf1, 0xff}; // read|write|notify, value handle 12, 0xFFF1
    static const uint8_t cEcho[5] = {0x0a, 0x0f, 0x00, 0xf2, 0xff};   // read|write, value handle 15, 0xFFF2
    gattAdd(0x0001, 0x2800, uGap, 2, 0);
    gattAdd(0x0002, 0x2803, cName, 5, 0);
    gattAdd(0x0003, 0x2a00, "Y700-UniXNU", 11, 0);
    gattAdd(0x0004, 0x2803, cApp, 5, 0);
    gattAdd(0x0005, 0x2a01, appVal, 2, 0);
    gattAdd(0x0006, 0x2800, uGatt, 2, 0);
    gattAdd(0x0007, 0x2803, cSvcChg, 5, 0);
    gattAdd(0x0008, 0x2a05, svcChgVal, 4, 0);
    gattAdd(0x0009, 0x2902, zero2, 2, 1);
    gattAdd(0x000a, 0x2800, uCus, 2, 0);
    gattAdd(0x000b, 0x2803, cStatus, 5, 0);
    gattAdd(0x000c, 0xfff1, "Y700-UniXNU b417", 16, 1);
    gattAdd(0x000d, 0x2902, zero2, 2, 1);
    gattAdd(0x000e, 0x2803, cEcho, 5, 0);
    gattAdd(0x000f, 0xfff2, "hello from Y700", 15, 1);
}

struct GattSvc { uint16_t start, end, uuid; };
const GattSvc kSvcs[3] = {{0x0001, 0x0005, 0x1800}, {0x0006, 0x0009, 0x1801}, {0x000a, 0x000f, 0xfff0}};

GattAttr *gattFind(uint16_t h) {
    for (unsigned i = 0; i < gAttrCount; ++i) if (gAttrs[i].handle == h) return &gAttrs[i];
    return nullptr;
}

void aclSend(uint16_t handle, const uint8_t *l2, unsigned l2len) {
    if (!bt.core || l2len > 256) return;
    uint8_t pkt[5 + 256];
    pkt[0] = 0x02;                                    // H4 ACL
    pkt[1] = (uint8_t)(handle & 0xff);
    pkt[2] = (uint8_t)(((handle >> 8) & 0x0f) | 0x20); // PB=0b10: complete L2CAP PDU on LE-U
    pkt[3] = (uint8_t)(l2len & 0xff);
    pkt[4] = (uint8_t)(l2len >> 8);
    memcpy(pkt + 5, l2, l2len);
    int e = qbt_transmit(bt.core, pkt, 5 + l2len);
    if (e) btLog("acl tx -> %d len=%u", e, l2len);
    else {
        bt.aclTx++;
        if (bt.aclTxLog < 60) {
            ++bt.aclTxLog;
            btLog("acl tx h=%x pb=%x len=%u l2=%x %x %x %x", handle, (pkt[2] >> 4) & 3, l2len,
                  l2len > 0 ? l2[0] : 0, l2len > 1 ? l2[1] : 0, l2len > 2 ? l2[2] : 0, l2len > 3 ? l2[3] : 0);
        }
    }
}

void attSend(uint16_t handle, const uint8_t *att, unsigned n) {
    uint8_t l2[4 + 120];
    if (n > 120) n = 120;
    uint16_t l2len = (uint16_t)(n + 4);
    l2[0] = (uint8_t)(n & 0xff); l2[1] = (uint8_t)(n >> 8); // L2CAP Length = payload (ATT PDU) only, header excluded
    l2[2] = 0x04; l2[3] = 0x00;                        // L2CAP CID 4 (ATT)
    memcpy(l2 + 4, att, n);
    aclSend(handle, l2, l2len);
    bt.attTx++;
    if (bt.attTxLog < 200) {
        ++bt.attTxLog;
        btLog("att tx t=%llu op=%x n=%u h=%x b1=%x b2=%x", (unsigned long long)(nowNs(nullptr) / 1000000ull), att[0], n, handle, n > 1 ? att[1] : 0, n > 2 ? att[2] : 0);
    }
}

void attErr(uint16_t handle, uint8_t op, uint16_t h, uint8_t code) {
    uint8_t r[5] = {0x01, op, (uint8_t)(h & 0xff), (uint8_t)(h >> 8), code};
    attSend(handle, r, 5);
}

void attInput(uint16_t handle, const uint8_t *p, unsigned n) {
    if (!n) return;
    uint8_t op = p[0];
    ++bt.attRx;
    if (bt.attRxLog < 200) {
        ++bt.attRxLog;
        btLog("att rx t=%llu op=%x len=%u h=%x b1=%x b2=%x", (unsigned long long)(nowNs(nullptr) / 1000000ull), op, n, handle, n > 1 ? p[1] : 0, n > 2 ? p[2] : 0);
    }
    if (op >= 0x1b && op <= 0x1f) return;              // server->client PDUs: ignore silently
    uint8_t r[120];
    if (op == 0x02) {                                  // Exchange MTU Request
        if (n < 3) { attErr(handle, op, 0, 0x04); return; }
        unsigned cli = p[1] | ((unsigned)p[2] << 8);
        if (cli < 23) cli = 23;
        gAttMtu = cli < kAttLocalMtu ? cli : kAttLocalMtu;
        uint8_t m[3] = {0x03, (uint8_t)(kAttLocalMtu & 0xff), (uint8_t)(kAttLocalMtu >> 8)};
        attSend(handle, m, 3);
        btLog("att mtu -> %u (client %u)", gAttMtu, cli);
        return;
    }
    if (op == 0x10) {                                  // Read By Group Type (primary services)
        if (n < 7) { attErr(handle, op, 0, 0x04); return; }
        uint16_t s = (uint16_t)(p[1] | (p[2] << 8)), e = (uint16_t)(p[3] | (p[4] << 8));
        uint16_t uuid = (uint16_t)(p[5] | (p[6] << 8));
        btLog("rbg s=%x e=%x u=%x", s, e, uuid);
        if (n != 7 || uuid != 0x2800) { attErr(handle, op, s, 0x0a); return; }
        unsigned maxE = (gAttMtu - 3) / 6, cnt = 0;
        for (unsigned i = 0; i < 3 && cnt < maxE; ++i) {
            const GattSvc &sv = kSvcs[i];
            if (sv.start < s || sv.start > e) continue;
            uint8_t *q = r + 2 + cnt * 6;
            q[0] = (uint8_t)(sv.start & 0xff); q[1] = (uint8_t)(sv.start >> 8);
            q[2] = (uint8_t)(sv.end & 0xff); q[3] = (uint8_t)(sv.end >> 8);
            q[4] = (uint8_t)(sv.uuid & 0xff); q[5] = (uint8_t)(sv.uuid >> 8);
            ++cnt;
        }
        if (!cnt) { attErr(handle, op, s, 0x0a); return; }
        r[0] = 0x11; r[1] = 6; /* Length = size of EACH entry (2+2+2), not cnt*6 */
        attSend(handle, r, 2 + cnt * 6);
        return;
    }
    if (op == 0x06) {                                  // Find By Type Value
        if (n < 9) { attErr(handle, op, 0, 0x04); return; }
        uint16_t s = (uint16_t)(p[1] | (p[2] << 8)), e = (uint16_t)(p[3] | (p[4] << 8));
        uint16_t type = (uint16_t)(p[5] | (p[6] << 8));
        const uint8_t *v = p + 7; unsigned vlen = n - 7;
        btLog("find type=%x val=%x %x sh=%x eh=%x", type, vlen > 0 ? v[0] : 0, vlen > 1 ? v[1] : 0, s, e);
        unsigned maxE = (gAttMtu - 1) / 4;
        unsigned cnt = 0; uint8_t *q = r + 1;
        for (unsigned i = 0; i < gAttrCount && cnt < maxE; ++i) {
            GattAttr &a = gAttrs[i];
            if (a.handle < s || a.handle > e || a.type != type) continue;
            if (a.len < vlen || memcmp(a.val, v, vlen) != 0) continue;
            uint16_t end = a.handle;
            if (type == 0x2800 || type == 0x2801) {
                for (unsigned j = 0; j < 3; ++j) if (kSvcs[j].start == a.handle) end = kSvcs[j].end;
            } else if (type == 0x2803) {
                for (unsigned j = i + 1; j < gAttrCount; ++j) {
                    if (gAttrs[j].type == 0x2800 || gAttrs[j].type == 0x2801 || gAttrs[j].type == 0x2803) break;
                    end = gAttrs[j].handle;
                }
            }
            q[cnt * 4 + 0] = (uint8_t)(a.handle & 0xff); q[cnt * 4 + 1] = (uint8_t)(a.handle >> 8);
            q[cnt * 4 + 2] = (uint8_t)(end & 0xff); q[cnt * 4 + 3] = (uint8_t)(end >> 8);
            ++cnt;
        }
        if (!cnt) { attErr(handle, op, s, 0x0a); return; }
        r[0] = 0x07;
        attSend(handle, r, 1 + cnt * 4);
        return;
    }
    if (op == 0x08) {                                  // Read By Type
        if (n < 7) { attErr(handle, op, 0, 0x04); return; }
        uint16_t s = (uint16_t)(p[1] | (p[2] << 8)), e = (uint16_t)(p[3] | (p[4] << 8));
        if (n != 7) { attErr(handle, op, s, 0x0a); return; }
        uint16_t uuid = (uint16_t)(p[5] | (p[6] << 8));
        btLog("rbt s=%x e=%x t=%x", s, e, uuid);
        unsigned elen = 0;
        for (unsigned i = 0; i < gAttrCount; ++i)
            if (gAttrs[i].handle >= s && gAttrs[i].handle <= e && gAttrs[i].type == uuid) { elen = 2u + gAttrs[i].len; break; }
        if (!elen) { attErr(handle, op, s, 0x0a); return; }
        unsigned maxE = (gAttMtu - 2) / elen;
        if (!maxE) { attErr(handle, op, s, 0x0a); return; }
        uint8_t *q = r + 2; unsigned cnt = 0;
        for (unsigned i = 0; i < gAttrCount && cnt < maxE; ++i) {
            GattAttr &a = gAttrs[i];
            if (a.handle < s || a.handle > e || a.type != uuid) continue;
            if (2u + a.len != elen) continue;
            q[0] = (uint8_t)(a.handle & 0xff); q[1] = (uint8_t)(a.handle >> 8);
            memcpy(q + 2, a.val, a.len);
            q += elen; ++cnt;
        }
        r[0] = 0x09; r[1] = (uint8_t)elen;
        attSend(handle, r, 2 + cnt * elen);
        return;
    }
    if (op == 0x04) {                                  // Find Information
        if (n < 5) { attErr(handle, op, 0, 0x04); return; }
        uint16_t s = (uint16_t)(p[1] | (p[2] << 8)), e = (uint16_t)(p[3] | (p[4] << 8));
        unsigned maxE = (gAttMtu - 2) / 4;
        uint8_t *q = r + 2; unsigned cnt = 0;
        for (unsigned i = 0; i < gAttrCount && cnt < maxE; ++i) {
            GattAttr &a = gAttrs[i];
            if (a.handle < s || a.handle > e) continue;
            q[0] = (uint8_t)(a.handle & 0xff); q[1] = (uint8_t)(a.handle >> 8);
            q[2] = (uint8_t)(a.type & 0xff); q[3] = (uint8_t)(a.type >> 8);
            q += 4; ++cnt;
        }
        if (!cnt) { attErr(handle, op, s, 0x0a); return; }
        r[0] = 0x05; r[1] = 0x01;
        attSend(handle, r, 2 + cnt * 4);
        return;
    }
    if (op == 0x0a) {                                  // Read Request
        if (n < 3) { attErr(handle, op, 0, 0x04); return; }
        uint16_t h = (uint16_t)(p[1] | (p[2] << 8));
        GattAttr *a = gattFind(h);
        if (!a) { attErr(handle, op, h, 0x0a); return; }
        unsigned len = a->len > gAttMtu - 1 ? gAttMtu - 1 : a->len;
        r[0] = 0x0b; memcpy(r + 1, a->val, len);
        attSend(handle, r, 1 + len);
        return;
    }
    if (op == 0x0c) {                                  // Read Blob Request
        if (n < 5) { attErr(handle, op, 0, 0x04); return; }
        uint16_t h = (uint16_t)(p[1] | (p[2] << 8));
        unsigned off = p[3] | ((unsigned)p[4] << 8);
        GattAttr *a = gattFind(h);
        if (!a) { attErr(handle, op, h, 0x0a); return; }
        if (off >= a->len) { attErr(handle, op, h, 0x07); return; }
        unsigned len = a->len - off; if (len > gAttMtu - 1) len = gAttMtu - 1;
        r[0] = 0x0d; memcpy(r + 1, a->val + off, len);
        attSend(handle, r, 1 + len);
        return;
    }
    if (op == 0x12 || op == 0x52) {                    // Write Request / Write Command
        if (n < 3) { if (op == 0x12) attErr(handle, op, 0, 0x04); return; }
        uint16_t h = (uint16_t)(p[1] | (p[2] << 8));
        GattAttr *a = gattFind(h);
        if (!a || !a->writable) { if (op == 0x12) attErr(handle, op, h, a ? 0x03 : 0x0a); return; }
        unsigned vlen = n - 3;
        if (a->type == 0x2902) {
            a->val[0] = vlen > 0 ? p[3] : 0; a->val[1] = vlen > 1 ? p[4] : 0; a->len = 2;
            btLog("att cccd h=%x -> %02x%02x", h, a->val[1], a->val[0]);
        } else {
            if (vlen > sizeof a->val) vlen = sizeof a->val;
            memcpy(a->val, p + 3, vlen); a->len = (uint8_t)vlen;
            btLog("att write h=%x len=%u", h, vlen);
        }
        if (op == 0x12) { r[0] = 0x13; attSend(handle, r, 1); }
        return;
    }
    attErr(handle, op, 0, 0x06);                       // Request Not Supported
}

void handleEvent(uint8_t evt, const uint8_t *p, unsigned len) {
    if (evt == 0x0e && len >= 3) {                       // Command Complete
        uint16_t op = (uint16_t)p[1] | ((uint16_t)p[2] << 8);
        if (op == cmdOpcode) {
            cmdStatus = len >= 4 ? p[3] : 0xff;
            cmdReplyLen = 0;
            if (len > 4) {
                cmdReplyLen = len - 4;
                if (cmdReplyLen > sizeof cmdReply) cmdReplyLen = sizeof cmdReply;
                memcpy(cmdReply, p + 4, cmdReplyLen);
            }
            cmdDone = true;
        } else if (bt.otherEvtLog < 12) {
            ++bt.otherEvtLog;
            btLog("evt 0e op=%x len=%u st=%x", op, len, len >= 4 ? p[3] : 0xff);
        }
    } else if (evt == 0x0f && len >= 4) {                // Command Status
        uint16_t op = (uint16_t)p[2] | ((uint16_t)p[3] << 8);
        if (op == cmdOpcode) { cmdStatus = p[0]; cmdReplyLen = 0; cmdDone = true; }
        else if (bt.otherEvtLog < 12) {
            ++bt.otherEvtLog;
            btLog("evt 0f op=%x st=%x", op, p[0]);
        }
    } else if (evt == 0x3e && len >= 2) {                // LE Meta
        uint8_t sub = p[0];
        if (sub == 0x01 || sub == 0x0a) {                // LE (Enhanced) Connection Complete
            uint8_t status = len >= 3 ? p[1] : 0xff;
            uint16_t h = len >= 4 ? (uint16_t)(p[2] | ((uint16_t)p[3] << 8)) : 0;
            bt.linkEvents++;
            btLog("LE conn complete sub=%x status=%x handle=%x role=%x", sub, status, h, len >= 5 ? p[4] : 0xff);
            if (!status) {
                bt.connUp = true; bt.connHandle = h;
                gAttMtu = 23; aclAssembleLen = 0;
            }
        } else {
            btLog("LE meta sub=%x len=%u %x %x %x %x", sub, len, len > 1 ? p[1] : 0, len > 2 ? p[2] : 0,
                  len > 3 ? p[3] : 0, len > 4 ? p[4] : 0);
        }
    } else if (evt == 0x05 && len >= 4) {                // Disconnection Complete
        uint16_t h = (uint16_t)(p[1] | ((uint16_t)p[2] << 8));
        btLog("disconnected t=%llu status=%x handle=%x reason=%x", (unsigned long long)(nowNs(nullptr) / 1000000ull), p[0], h, p[3]);
        if (h == bt.connHandle) bt.connUp = false;
        bt.reenable = true;
    } else if (evt == 0x10 && len >= 2) {                // Hardware Error
        btLog("hardware error code=%x", (unsigned)p[1] | ((unsigned)(len > 2 ? p[2] : 0) << 8));
    } else if (evt == 0x13 && len >= 3) {                // Number Of Completed Packets
        if (bt.nocpLog < 300) {
            ++bt.nocpLog;
            btLog("nocp t=%llu n=%u h=%x", (unsigned long long)(nowNs(nullptr) / 1000000ull), p[0], (unsigned)p[1] | ((unsigned)p[2] << 8));
        }
    } else if (evt != 0x13 && bt.otherEvtLog < 24) {     // other events: log the first few
        ++bt.otherEvtLog;
        btLog("evt %x len=%u %x %x %x %x", evt, len, len > 0 ? p[0] : 0, len > 1 ? p[1] : 0,
              len > 2 ? p[2] : 0, len > 3 ? p[3] : 0);
    }
}

void hciDrain(void) {
    unsigned off = 0;
    while (hciRxLen - off >= 1) {
        uint8_t type = hciRx[off];
        if (type == 0x04) {                              // event
            if (hciRxLen - off < 3) break;
            unsigned len = hciRx[off + 2];
            if (hciRxLen - off < 3 + len) break;
            handleEvent(hciRx[off + 1], hciRx + off + 3, len);
            off += 3 + len;
        } else if (type == 0x02) {                       // ACL data -> L2CAP -> ATT
            if (hciRxLen - off < 5) break;
            unsigned len = hciRx[off + 3] | ((unsigned)hciRx[off + 4] << 8);
            if (hciRxLen - off < 5 + len) break;
            unsigned hdr = hciRx[off + 1] | ((unsigned)hciRx[off + 2] << 8);
            uint16_t h = (uint16_t)(hdr & 0x0fff);
            unsigned pb = (hdr >> 12) & 3;
            const uint8_t *d = hciRx + off + 5;
            if (bt.aclRxLog < 400) {
                ++bt.aclRxLog;
                btLog("acl rx t=%llu h=%x pb=%u len=%u d=%x %x %x %x", (unsigned long long)(nowNs(nullptr) / 1000000ull), h, pb, len,
                      len > 0 ? d[0] : 0, len > 1 ? d[1] : 0, len > 2 ? d[2] : 0, len > 3 ? d[3] : 0);
            }
            if (pb & 1) {                                // continuation fragment
                if (h == aclAssembleHandle && aclAssembleLen + len <= sizeof aclAssemble) {
                    memcpy(aclAssemble + aclAssembleLen, d, len); aclAssembleLen += len;
                }
            } else {
                aclAssembleHandle = h;
                aclAssembleLen = len <= sizeof aclAssemble ? len : 0;
                if (aclAssembleLen) memcpy(aclAssemble, d, aclAssembleLen);
            }
            unsigned c = 0;
            while (aclAssembleLen - c >= 4) {
                unsigned l2 = aclAssemble[c] | ((unsigned)aclAssemble[c + 1] << 8);
                if (aclAssembleLen - c < 4 + l2) break;
                uint16_t cid = (uint16_t)(aclAssemble[c + 2] | (aclAssemble[c + 3] << 8));
                if (cid == 0x0004) attInput(aclAssembleHandle, aclAssemble + c + 4, l2);
                else if (cid == 0x0006) {
                    if (bt.smpLog < 100) { ++bt.smpLog; btLog("smp rx code=%x len=%u", l2 ? aclAssemble[c + 4] : 0, l2); }
                } else if (bt.otherLog < 100) {
                    ++bt.otherLog; btLog("l2cap rx cid=%x len=%u", cid, l2);
                }
                c += 4 + l2;
            }
            if (c) { memmove(aclAssemble, aclAssemble + c, aclAssembleLen - c); aclAssembleLen -= c; }
            off += 5 + len;
        } else if (type == 0x01) {                       // stray command bytes
            if (hciRxLen - off < 4) break;
            unsigned len = hciRx[off + 3];
            if (hciRxLen - off < 4 + len) break;
            off += 4 + len;
        } else {
            if (bt.otherLog2 < 20) { ++bt.otherLog2; btLog("hci skip type=%x", type); }
            off += 1;
        }
    }
    if (off) {
        memmove(hciRx, hciRx + off, hciRxLen - off);
        hciRxLen -= off;
    }
}

int btCommand(uint16_t opcode, const uint8_t *params, unsigned plen, uint32_t timeoutMs) {
    uint8_t pkt[4 + 255];
    if (plen > 255) return -EINVAL;
    pkt[0] = 0x01;
    pkt[1] = (uint8_t)(opcode & 0xff);
    pkt[2] = (uint8_t)(opcode >> 8);
    pkt[3] = (uint8_t)plen;
    if (plen) memcpy(pkt + 4, params, plen);
    cmdOpcode = opcode;
    cmdDone = false;
    cmdStatus = 0xff;
    cmdReplyLen = 0;
    int e = qbt_transmit(bt.core, pkt, 4 + plen);
    if (e) return e;
    uint64_t deadline = nowNs(nullptr) + (uint64_t)timeoutMs * 1000000ull;
    while (!cmdDone) {
        pump(nullptr);
        qbt_step(bt.core);
        ttyPumpTx();
        hciDrain();
        if (cmdDone) break;
        if (nowNs(nullptr) >= deadline) return -ETIMEDOUT;
        uint64_t next = qbt_deadline(bt.core);
        uint64_t g = qbt_geni_deadline(&bt.geni);
        if (g < next) next = g;
        uint64_t cap = nowNs(nullptr) + 2000000ull;
        if (next > cap) next = cap;
        waitUntil(nullptr, next);
    }
    return cmdStatus ? -EIO : 0;
}

// Standard host-side HCI initialization that Linux/BlueZ performs after the firmware download:
// report-buffer reads, event masks (all events) and LE host support. Without these the controller's
// event reporting for connections was observed to stay silent.
void hostInit(void) {
    uint8_t v[8];
    int e;
    e = btCommand(0x1005, nullptr, 0, 2000);   // Read Buffer Size
    btLog("rd buf size -> %d st=%x acl_mtu=%u acl_num=%u", e, cmdStatus,
          cmdReplyLen >= 3 ? (unsigned)(cmdReply[0] | (cmdReply[1] << 8)) : 0u,
          cmdReplyLen >= 5 ? (unsigned)(cmdReply[3] | (cmdReply[4] << 8)) : 0u);
    e = btCommand(0x2002, nullptr, 0, 2000);   // LE Read Buffer Size
    btLog("le rd buf size -> %d st=%x len=%u num=%u", e, cmdStatus,
          cmdReplyLen >= 3 ? (unsigned)(cmdReply[0] | (cmdReply[1] << 8)) : 0u,
          cmdReplyLen >= 4 ? (unsigned)cmdReply[2] : 0u);
    e = btCommand(0x2003, nullptr, 0, 2000);   // LE Read Local Supported Features
    btLog("le rd features -> %d st=%x n=%u f0=%x f1=%x", e, cmdStatus, cmdReplyLen,
          cmdReplyLen > 0 ? cmdReply[0] : 0, cmdReplyLen > 1 ? cmdReply[1] : 0);
    memset(v, 0xff, 8);
    e = btCommand(0x0c01, v, 8, 2000);         // Set Event Mask: everything
    btLog("set event mask -> %d st=%x", e, cmdStatus);
    e = btCommand(0x2001, v, 8, 2000);         // LE Set Event Mask: everything
    btLog("le set event mask -> %d st=%x", e, cmdStatus);
    v[0] = 1; v[1] = 0;
    e = btCommand(0x0c6d, v, 2, 2000);         // Write LE Host Supported: enabled
    btLog("write le host supp -> %d st=%x", e, cmdStatus);
}

int advertise(void) {
    static const char kName[] = "Y700-UniXNU";
    constexpr unsigned kNameLen = sizeof kName - 1;
    static_assert(kNameLen == 11, "name length");
    uint8_t p[32];
    int e;

    gattInit();

    // HCI_LE_Set_Advertising_Parameters: connectable undirected ADV_IND, public address,
    // 100 ms interval, all three primary advertising channels, no filter.
    memset(p, 0, 15);
    p[0] = 0xa0; p[1] = 0x00;
    p[2] = 0xa0; p[3] = 0x00;
    p[4] = 0x00;
    p[5] = 0x00;
    p[6] = 0x00;
    p[13] = 0x07;
    p[14] = 0x00;
    e = btCommand(0x2006, p, 15, 2000);
    btLog("LE Set Adv Params -> %d status=%x", e, cmdStatus);
    if (e) return e;

    // HCI_LE_Set_Advertising_Data: the first parameter byte is the significant length of the AD structures.
    // Advertising data: Flags (LE General Discoverable, BR/EDR unsupported) + full name.
    memset(p, 0, 32);
    unsigned o = 1;
    p[o++] = 0x02; p[o++] = 0x01; p[o++] = 0x06;
    p[o++] = (uint8_t)(1 + kNameLen); p[o++] = 0x09;
    memcpy(p + o, kName, kNameLen);
    o += kNameLen;
    p[0] = (uint8_t)(o - 1);
    e = btCommand(0x2008, p, 32, 2000);
    btLog("LE Set Adv Data -> %d status=%x", e, cmdStatus);
    if (e) return e;

    // Scan response carries the name as well for active scanners.
    memset(p, 0, 32);
    p[1] = (uint8_t)(1 + kNameLen); p[2] = 0x09;
    memcpy(p + 3, kName, kNameLen);
    p[0] = (uint8_t)(2 + kNameLen);
    e = btCommand(0x2009, p, 32, 2000);
    btLog("LE Set Scan Resp -> %d status=%x", e, cmdStatus);
    if (e) return e;

    uint8_t en = 1;
    e = btCommand(0x200a, &en, 1, 2000);
    btLog("LE Set Adv Enable -> %d status=%x", e, cmdStatus);
    return e;
}

// ---- resources / power ----
uint32_t smmuRd(void *c, unsigned o) { return rd32(reinterpret_cast<uintptr_t>(c), o); }
void smmuWr(void *c, unsigned o, uint32_t v) { wr32(reinterpret_cast<uintptr_t>(c), o, v); }

void nvmemAddress(void) {
    // FNV-1a over the board identity; locally administered unicast address.
    static const char seed[] = "unixnu-bluetooth-tb9707f";
    uint64_t h = 0xcbf29ce484222325ull;
    for (const char *c = seed; *c; ++c) { h ^= (uint8_t)*c; h *= 0x100000001b3ull; }
    for (unsigned i = 0; i < 6; ++i) bt.address[i] = (uint8_t)(h >> (8 * i));
    bt.address[0] = (uint8_t)((bt.address[0] & 0xfe) | 0x02);
}

// Publish an IOService named "bluetooth" carrying the properties bluetoothd looks up.
// bluetoothd matches IOServiceNameMatching("bluetooth") and reads transport-encoding /
// transport-speed / local-mac-address from it; a bare device-tree node is not an IOService.
// Same shape as sheng's BluetoothProbe.cpp, which does this after the DT properties exist.
static IOService *gBluetoothRadio = nullptr;
void publishRadio(void) {
    if (gBluetoothRadio) return;
    IOService *radio = new IOService;
    if (!radio || !radio->init()) { if (radio) radio->release(); return; }
    radio->setName("bluetooth");
    uint32_t wire = 1, speed = kBootBaud;
    bool ok = radio->setProperty("device_type", "bluetooth")
        && radio->setProperty("transport", &wire, sizeof(wire))
        && radio->setProperty("transport-encoding", &wire, sizeof(wire))
        && radio->setProperty("transport-speed", &speed, sizeof(speed))
        && radio->setProperty("local-mac-address", bt.address, 6);
    IOService *provider = IOService::getPlatform();
    if (ok && provider && radio->attach(provider)) {
        radio->registerService();
        gBluetoothRadio = radio;
        btLog("published IOService bluetooth enc=%u speed=%u addr=%02x:%02x:%02x:%02x:%02x:%02x",
              wire, speed, bt.address[0], bt.address[1], bt.address[2], bt.address[3], bt.address[4], bt.address[5]);
    } else {
        btLog("publishRadio failed ok=%d", ok ? 1 : 0);
        radio->release();
    }
}

int resources(void) {
    if (bt.resources) return 0;
    BT_STAGE(101);
    if (!mapRegion(kGccBase, kGccSize, bt.gcc) || !mapRegion(kUartBase, kUartSize, bt.uart) ||
        !mapRegion(kWrapperBase, kWrapperSize, bt.wrapper) || !mapRegion(kTlmmBase, kTlmmSize, bt.tlmm))
        return -ENOMEM;
    BT_STAGE(102);
    bt.dma = IOBufferMemoryDescriptor::inTaskWithPhysicalMask(
        kernel_task,
        static_cast<IOOptionBits>(kIODirectionInOut) | static_cast<IOOptionBits>(kIOMemoryPhysicallyContiguous),
        kDmaBytes, 0xfffffff000ULL);
    if (!bt.dma || bt.dma->prepare() != kIOReturnSuccess) return -ENOMEM;
    BT_STAGE(103);
    addr64_t segLen = 0;
    uint64_t phys = bt.dma->getPhysicalSegment(0, &segLen);
    uint8_t *virt = static_cast<uint8_t *>(bt.dma->getBytesNoCopy());
    if (!phys || !virt || segLen < kDmaBytes || (phys & 0xfffu) != 0) return -ENOMEM;
    bt.dmaPhys = phys;
    bt.dmaVirt = virt;
    memset(virt, 0, kDmaBytes);
    cacheRange(virt, kDmaBytes, 1);
    if (!mapRegion(kSmmuBase, kSmmuSize, bt.smmu)) return -ENOMEM;
    BT_STAGE(104);
    struct smmu_io sio = { reinterpret_cast<void *>(bt.smmu.va), smmuRd, smmuWr };
    struct smmu_plan plan = smmu_plan_bypass(&sio, kQupSmmuSid, bt.dmaPhys, kDmaBytes);
    if (plan.error) { btLog("smmu plan: %s", plan.error); return -EIO; }
    BT_STAGE(105);
    const char *err = smmu_configure_bypass(&sio, &plan, kQupSmmuSid);
    if (err) { btLog("smmu cfg: %s", err); return -EIO; }
    nvmemAddress();
    publishRadio();
    bt.resources = true;
    BT_STAGE(106);
    return 0;
}

// ---- WCN power (ported from the sheng WcnPower): PMK8550 sleep clock pin + the six RPMh rails of the WCN PMU ----
struct MapW { IOMemoryMap *map = nullptr; volatile uint32_t *va = nullptr; };
bool mapW(MapW &w, uint64_t base, uint64_t size) {
    IODeviceMemory *m = IODeviceMemory::withRange(base, size);
    w.map = m ? m->map(kIOMapAnywhere | kIOMapInhibitCache) : nullptr;
    if (m) m->release();
    w.va = w.map ? reinterpret_cast<volatile uint32_t *>(w.map->getVirtualAddress()) : nullptr;
    return w.va != nullptr;
}
void unmapW(MapW &w) { if (w.map) w.map->release(); w.map = nullptr; w.va = nullptr; }

// SPMI PMIC arbiter as described by 9707f.dts (qcom,spmi@c440000): core 0xc440000, chnls 0xc600000, obsrvr 0xe600000,
// cnfg 0xc40a000, EE 0. The register layout follows the hardware version word (drivers/spmi/spmi-pmic-arb.c):
//   v5 (kona): apid map core+0x900+4n, owner cnfg+0x700+4n, obs 0x10000*ee+0x80*apid, rw 0x10000*apid
//   v7 (sheng): apid map core+0x2000+4n, owner cnfg+4n, obs 0x8000*ee+0x20*apid, rw 0x1000*apid
constexpr uint64_t kSpmiCoreBase = 0xc440000, kSpmiChnBase = 0xc600000, kSpmiObsBase = 0xe600000, kSpmiCnfgBase = 0xc40a000;
constexpr uint64_t kSpmiCoreSize = 0x4000, kSpmiCnfgSize = 0x26000, kSpmiObsSize = 0x100000;
constexpr uint32_t kSleepClkPpid = 0x0ba;

struct Arb { volatile uint32_t *core; volatile uint32_t *cnfg; uint8_t ee; };
struct PmicW { MapW core, cnfg, obs, chn; Arb arb; uint32_t apids; bool v7; };
PmicW gPmic;
IOLock *gWcnLock;
unsigned gWcnOwners;

constexpr uint32_t kBrVersionV5Min = 0x50000000u, kBrVersionV7Min = 0x70000000u, kBrVersionV8Min = 0x80000000u;
constexpr uint32_t kBrFeatures = 0x04, kBrApidsMask = 0x7ffu;
constexpr uint32_t kBrApidMapV7 = 0x2000, kBrCnfgOwnerV7 = 0x00;
constexpr uint32_t kBrApidMapV5 = 0x900, kBrCnfgOwnerV5 = 0x700;
constexpr uint32_t kBrObsEeStride = 0x8000, kBrObsApidStride = 0x20, kBrChnlApidStride = 0x1000;
constexpr uint32_t kBrObsEeStrideV5 = 0x10000, kBrObsApidStrideV5 = 0x80, kBrChnlApidStrideV5 = 0x10000;
constexpr uint32_t kBrCmdOff = 0x00, kBrStatusOff = 0x08, kBrWdata0 = 0x10, kBrRdata0 = 0x18;
constexpr uint32_t kBrOpExtWritel = 0, kBrOpExtReadl = 1;
constexpr uint32_t kBrStatusDone = 1u << 0, kBrStatusErrors = 0xeu;
constexpr unsigned kBrPolls = 100000;

inline uint32_t brApidMapOff(const PmicW &p, uint32_t i) { return (p.v7 ? kBrApidMapV7 : kBrApidMapV5) + 4 * i; }
inline uint32_t brOwnerOff(const PmicW &p, uint32_t i) { return (p.v7 ? kBrCnfgOwnerV7 : kBrCnfgOwnerV5) + 4 * i; }
inline uint32_t brObsOff(const PmicW &p, uint8_t ee, uint32_t apid) {
    return (p.v7 ? kBrObsEeStride : kBrObsEeStrideV5) * ee + (p.v7 ? kBrObsApidStride : kBrObsApidStrideV5) * apid;
}
inline uint32_t brChnOff(const PmicW &p, uint32_t apid) { return (p.v7 ? kBrChnlApidStride : kBrChnlApidStrideV5) * apid; }

inline uint32_t brCmd(uint8_t op, uint8_t byteAddr, uint8_t bc) { return ((uint32_t)op << 27) | ((uint32_t)byteAddr << 4) | (bc & 7u); }
int brWait(volatile uint32_t *base) {
    for (unsigned n = 0; n < kBrPolls; ++n) {
        const uint32_t s = base[kBrStatusOff / 4];
        if (s & kBrStatusDone) return (s & kBrStatusErrors) ? 2 : 0;
    }
    return 1;
}
int brRead8(PmicW &p, int apid, uint8_t byteAddr, uint8_t *value) {
    volatile uint32_t *ch = p.obs.va + brObsOff(p, p.arb.ee, (uint32_t)apid) / 4;
    ch[kBrCmdOff / 4] = brCmd(kBrOpExtReadl, byteAddr, 0);
    const int rc = brWait(ch);
    if (rc) return rc;
    *value = (uint8_t)ch[kBrRdata0 / 4];
    return 0;
}
int brWrite8(PmicW &p, int apid, uint8_t byteAddr, uint8_t value) {
    volatile uint32_t *ch = p.chn.va + brChnOff(p, (uint32_t)apid) / 4;
    ch[kBrWdata0 / 4] = value;
    ch[kBrCmdOff / 4] = brCmd(kBrOpExtWritel, byteAddr, 0);
    return brWait(ch);
}

bool pmicOpen(PmicW &p) {
    if (p.core.va && p.cnfg.va && p.obs.va && p.chn.va) return true;
    unmapW(p.core); unmapW(p.cnfg); unmapW(p.obs); unmapW(p.chn);
    p.arb.ee = 0;
    if (!mapW(p.core, kSpmiCoreBase, kSpmiCoreSize) || !mapW(p.cnfg, kSpmiCnfgBase, kSpmiCnfgSize)) return false;
    p.arb.core = p.core.va; p.arb.cnfg = p.cnfg.va;
    const uint32_t ver = p.core.va[0];
    if (ver < kBrVersionV5Min || ver >= kBrVersionV8Min) { btLog("wcn: spmi version %x", ver); return false; }
    p.v7 = ver >= kBrVersionV7Min;
    const uint32_t features = p.core.va[kBrFeatures / 4];
    p.apids = features & kBrApidsMask;
    if (!p.apids || p.apids > (p.v7 ? 1024u : 512u)) { btLog("wcn: spmi features %x", features); return false; }
    if (!mapW(p.obs, kSpmiObsBase, kSpmiObsSize)) { btLog("wcn: spmi obs map failed"); return false; }
    if (!mapW(p.chn, kSpmiChnBase, (uint64_t)brChnOff(p, p.apids))) { btLog("wcn: spmi chn map failed"); return false; }
    btLog("wcn: spmi v%d ver=%x apids=%u", p.v7 ? 7 : 5, ver, p.apids);
    return true;
}

int pmicApid(PmicW &p, uint32_t ppid, int *owner) {
    int found = -1;
    for (uint32_t i = 0; i < p.apids; ++i) {
        const uint32_t map = p.core.va[brApidMapOff(p, i) / 4];
        if (!map || ((map >> 8) & 0xfff) != ppid) continue;
        const int o = (int)(p.cnfg.va[brOwnerOff(p, i) / 4] & 7u);
        if (found < 0 || o == p.arb.ee) { found = (int)i; *owner = o; }
    }
    return found;
}

// PMK8550 gpio3 is the WCN PMU sleep clock: function 1 (func1), output, no bias, power source 0.
int wcnSleepClock(void) {
    BT_STAGE(121);
    PmicW &p = gPmic;
    if (!pmicOpen(p)) { btLog("wcn: pmic arbiter not found"); return -ENODEV; }
    BT_STAGE(122);
    int owner = -1;
    const int apid = pmicApid(p, kSleepClkPpid, &owner);
    if (apid < 0) { btLog("wcn: sleep clk pin %03x not mapped", kSleepClkPpid); return -ENOENT; }
    BT_STAGE(123);
    static const uint8_t regs[10] = {0x04, 0x05, 0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x4a};
    uint8_t r[10] = {};
    for (unsigned i = 0; i < 10; ++i) {
        if (brRead8(p, apid, regs[i], &r[i])) { btLog("wcn: sleep clk read %x failed", regs[i]); return -EIO; }
    }
    BT_STAGE(124);
    const uint8_t mode = r[2], source = r[6], enable = r[8];
    if ((enable & 0x80) && (mode & 3) == 1 && (source & 0xf) == 2) { btLog("wcn: sleep clk already on (type=%x)", r[1]); return 0; }
    if (owner != 0) { btLog("wcn: sleep clk owned by ee %d", owner); return -EACCES; }
    if (r[3] < 0x10 || r[3] > 0x13) { btLog("wcn: sleep clk pin type %x", r[3]); return -EINVAL; }
    // pull disabled, power source 0, function 1, output mode, master enable (the order pinctrl applies them).
    int rc = brWrite8(p, apid, 0x42, 5);
    if (!rc) rc = brWrite8(p, apid, 0x41, 0);
    if (!rc) rc = brWrite8(p, apid, 0x44, 2);
    if (!rc) rc = brWrite8(p, apid, 0x40, 1);
    if (!rc) rc = brWrite8(p, apid, 0x46, 0x80);
    if (rc) { btLog("wcn: sleep clk write %d", rc); return -EIO; }
    uint8_t verify = 0;
    if (brRead8(p, apid, 0x46, &verify) || !(verify & 0x80)) { btLog("wcn: sleep clk verify %x", verify); return -EIO; }
    BT_STAGE(125);
    btLog("wcn: sleep clk configured (type=%x)", r[3]);
    return 0;
}

struct WcnRail { const char *name; uint32_t millivolts; uint32_t ppid; };
// Y700 (kona / SM8250-AC) supplies of the QCA6390 in the bt_qca6390 node of 9707f.dts:
//   vdd-aon/vdd-dig = pm8150_s6 (smpa6, 950 mV), vdd-rfa1 = pm8150_s5 (smpa5, 1900 mV),
//   vdd-rfa2 = pm8150a_s8 (smpc8, 1350 mV), vdd-asd = pm8150_l16 (ldoa16, 3024 mV).
constexpr WcnRail kWcnRails[4] = {{"smpa6", 950, 0}, {"smpa5", 1900, 0}, {"smpc8", 1350, 0}, {"ldoa16", 3024, 0}};
constexpr unsigned kRailCount = sizeof kWcnRails / sizeof kWcnRails[0];
// apps_rsc drv-2 = 0x18220000 (qcom,drv-id = 2); cmd-db reserved-memory@80860000 (size 0x20000).
constexpr uint64_t kRscDrv = 0x18220000, kCmdDb = 0x80860000, kCmdDbSize = 0x20000;
constexpr uint32_t kRscTcs = 0xd00;

// The RPMh supplies of the WCN PMU, voted one active TCS request at a time.
int wcnRails(bool on) {
    BT_STAGE(126);
    uint8_t *db = static_cast<uint8_t *>(IOMallocData(kCmdDbSize));
    if (!db) return -ENOMEM;
    BT_STAGE(1265);
    MapW dbw = {}, rsc = {};
    int result = 0;
    if (!mapW(dbw, kCmdDb, kCmdDbSize)) {
        IOFreeData(db, kCmdDbSize);
        return -ENOMEM;
    }
    BT_STAGE(1266);
    for (uint64_t i = 0; i < kCmdDbSize; i += 4) { const uint32_t word = dbw.va[i / 4]; memcpy(db + i, &word, 4); }
    unmapW(dbw);
    BT_STAGE(127);
    if (!mapW(rsc, kRscDrv, 0x10000)) {
        IOFreeData(db, kCmdDbSize);
        btLog("wcn: rsc %llx not mapped", (unsigned long long)kRscDrv);
        return -ENOMEM;
    }
    BT_STAGE(128);
    volatile uint32_t *r = rsc.va;
    const QcomRscLayout layout = qcom_rsc_layout(r[0]);
    const unsigned tcs = 0;
    // DRV 2 is shared with Y700TouchProbe.cpp, which votes the SLPI sensor rails on TCS 1 (IRQ enable / status / clear bit 1).
    // The old "= 7u" here left bits 1 and 2 set for good, so vote263 saw IRQ_ENABLE & 2 and returned -3 (MOT263 rails=-3/-99,
    // MOT262 rc=-72): the SSC accelerometer never streamed and auto-rotate disappeared (b416). Enable only this TCS's own bit and
    // put the register back when the votes are done.
    const uint32_t irqEnable = r[kRscTcs / 4];
    r[kRscTcs / 4] = irqEnable | (1u << tcs);
    __asm__ volatile("dsb sy" ::: "memory");
    auto send = [&](uint32_t address, uint32_t value) {
        QcomRpmhWrite w[16];
        const unsigned n = qcom_rpmh_active_request(&layout, tcs, &address, &value, 1, w, 16);
        for (unsigned i = 0; i < n; ++i) r[(kRscTcs + w[i].offset) / 4] = w[i].value;
        __asm__ volatile("dsb sy" ::: "memory");
        IOSleep(2);
        const unsigned m = qcom_rpmh_finish(&layout, tcs, w, 16);
        for (unsigned i = 0; i < m; ++i) r[(kRscTcs + w[i].offset) / 4] = w[i].value;
    };
    for (unsigned step = 0; step < kRailCount; ++step) {
        const unsigned i = on ? step : kRailCount - 1 - step;
        btStage = 130u + i;
        QcomRpmhResource res = {};
        if (qcom_cmd_db_find(db, kCmdDbSize, kWcnRails[i].name, &res)) { btLog("wcn: rail %s not in cmd db", kWcnRails[i].name); continue; }
        result |= 1 << i;
        if (!on) { send(res.address + 4, 0); continue; }
        send(res.address + 8, 7u);                      // HPM mode
        send(res.address, kWcnRails[i].millivolts);
        send(res.address + 4, 1u);                      // enable
        int owner = -1;
        const int apid = kWcnRails[i].ppid ? pmicApid(gPmic, kWcnRails[i].ppid, &owner) : -1;
        if (apid < 0) { IOSleep(20); continue; }
        bool enabled = false;
        for (unsigned waited = 0; waited < 50 && !enabled; ++waited) {
            uint8_t en = 0;
            if (!brRead8(gPmic, apid, 0x46, &en) && (en & 0x80)) enabled = true;
            else IOSleep(1);
        }
        if (!enabled) btLog("wcn: rail %s enable not confirmed", kWcnRails[i].name);
    }
    r[kRscTcs / 4] = irqEnable;
    __asm__ volatile("dsb sy" ::: "memory");
    unmapW(rsc);
    IOFreeData(db, kCmdDbSize);
    if (result == (int)((1u << kRailCount) - 1u)) return 0;
    btLog("wcn: rails mask %x", (unsigned)result);
    return on ? -EIO : 0;
}

int wcnLockInit(IOLock **out) {
    IOLock *lock = __atomic_load_n(&gWcnLock, __ATOMIC_ACQUIRE);
    if (lock) { *out = lock; return 0; }
    IOLock *candidate = IOLockAlloc();
    if (!candidate) return -ENOMEM;
    if (!__atomic_compare_exchange_n(&gWcnLock, &lock, candidate, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        IOLockFree(candidate);
    }
    *out = gWcnLock;
    return 0;
}

int powerOn(void) {
    BT_STAGE(10);
    int e = resources();
    if (e) { btLog("resources -> %d", e); return e; }
    BT_STAGE(11);
    if (!bt.powered) {
        e = sheng_wcn_power_get(SHENG_WCN_BLUETOOTH);
        if (e) { btLog("wcn power -> %d", e); return -e; }
        bt.powered = true;
    }
    BT_STAGE(12);
    // Sleep-state pins while BT_EN is low (stock bt_en_sleep: output-low, pull-down, 2 mA).
    pinCfg(kPinCts, kPullDisable);
    pinCfg(kPinRts, kPullDown);
    pinCfg(kPinTx, kPullUp);
    pinCfg(kPinRx, kPullDisable);
    pinOut(kPinSwCtrl, kPullDisable, true);
    pinOut(kPinBtEn, kPullDown, false);
    IOSleep(100);
    BT_STAGE(13);

    e = clockInit();
    if (e) { btLog("clock init -> %d", e); return e; }
    BT_STAGE(14);
    btLog("fwrev=%x wrapper_hw=%x", urd(G_FW_REV), rd32(bt.wrapper.va, 4));
    e = stopEngine();
    if (e) return e;
    BT_STAGE(15);
    e = prepareEngine();
    if (e) return e;
    BT_STAGE(16);
    if (!bt.serialIrq) {
        IOReturn r = armcpu_spi_attach(kBtIntid, false, serialIrq, nullptr, nullptr, nullptr);
        if (r != kIOReturnSuccess) { btLog("spi attach -> %x", (unsigned)r); return -EIO; }
        bt.serialIrq = true;
    }
    BT_STAGE(17);
    pinOut(kPinBtEn, kPullDown, true);
    IOSleep(60);
    // qup6 (mux 1) on CTS16 / RTS17 / TX18 / RX19, pads as in qupv3_se6_4uart_pins.
    pinCfg(kPinCts, (kFuncQup6 << 2) | kPullDisable);
    pinCfg(kPinRts, (kFuncQup6 << 2) | kPullDown);
    pinCfg(kPinTx,  (kFuncQup6 << 2) | kPullUp);
    pinCfg(kPinRx,  (kFuncQup6 << 2) | kPullDisable);
    BT_STAGE(18);
    e = qbt_geni_start(&bt.geni);
    if (e) { btLog("geni_start -> %d", e); return e; }
    BT_STAGE(19);
    return 0;
}

int firmwareGet(void *, const char *name, const uint8_t **data, size_t *size) {
    uint8_t *p = nullptr;
    int e = sheng_bt_firmware_read(name, &p, size);
    if (e) { btLog("firmware %s -> %d", name, e); return e; }
    *data = p;
    btLog("firmware %s %u bytes", name, (unsigned)*size);
    return 0;
}
void firmwarePut(void *, const uint8_t *data, size_t size) {
    sheng_bt_firmware_release(const_cast<uint8_t *>(data), size);
}
void qbtLogFn(void *, int level, const char *msg) { btLog("qbt%d %s", level, msg ? msg : "(null)"); }

// Diagnostic: list processes whose name mentions bluetooth (bluetoothd / BlueTool / bluetoothuserd).
bool btNameish(const char *s) {
    for (const char *p = s; *p; p++) {
        if (strncmp(p, "bluetooth", 9) == 0) return true;
        if (strncmp(p, "BlueTool", 8) == 0) return true;
    }
    return false;
}
unsigned scanBtProcs(char *out, size_t outlen) {
    unsigned hits = 0;
    size_t used = 0;
    if (outlen) out[0] = 0;
    for (int pid = 1; pid < 2048; pid++) {
        char nm[32];
        nm[0] = 0;
        proc_name(pid, nm, sizeof(nm));
        if (!nm[0] || !btNameish(nm)) continue;
        int n = snprintf(out + used, outlen - used, "%s:%d ", nm, pid);
        if (n > 0) used += (size_t)n < outlen - used ? (size_t)n : outlen - used - 1;
        ++hits;
        if (used + 48 >= outlen) break;
    }
    return hits;
}

// b427 diagnostic: resolve /dev/cu.bluetooth through VFS from kernel context.
// e==0 and vt==2 (VCHR) means the devfs node is visible at that path; nonzero e is the lookup errno.
int probeDevPath(const char *path, int *vtypeOut) {
    if (vtypeOut) *vtypeOut = -1;
    vfs_context_t ctx = vfs_context_current();
    struct vnode *vp = NULL;
    int e = vnode_lookup(path, 0, &vp, ctx);
    if (e == 0 && vp) {
        if (vtypeOut) *vtypeOut = vnode_vtype(vp);
        vnode_put(vp);
    }
    return e;
}

void worker(void *, wait_result_t) {
    thread_set_thread_name(current_thread(), "y700-bt");
    BT_STAGE(1);
    // If Wi-Fi is up it owns the shared WCN rails and is using the same chip; let its probe settle a bit.
    unsigned waited = 0;
    while (native_wifi_stats[0] > 0 && native_wifi_stats[0] < 17 && waited < 15000) { IOSleep(100); waited += 100; }
    BT_STAGE(2);
    btLog("probe start wifi_stage=%u waited=%u", native_wifi_stats[0], waited);
    ttyInit();
    {
        static const struct qbt_transport_ops tops = { nullptr, wake, skPowerCb };
        int te = qbt_transport_init(&tops);
        btLog("qbt_transport_init -> %d", te);
    }

    int e = powerOn();
    if (e) { btError = e; btLog("powerOn failed %d", e); return; }
    BT_STAGE(20);

    static const struct qbt_platform ops = {
        nullptr, platAllocate, platRelease, nowNs, writeUart, drained, setRate, flow,
        clockVote, pump, waitUntil, hostReceive, firmwareGet, firmwarePut, qbtLogFn, nullptr
    };
    bt.core = qbt_create(&ops);
    if (!bt.core) { btLog("qbt_create failed"); return; }
    BT_STAGE(21);
    btLog("booting controller at %u baud, addr %02x:%02x:%02x:%02x:%02x:%02x",
          kBootBaud, bt.address[0], bt.address[1], bt.address[2], bt.address[3], bt.address[4], bt.address[5]);
    BT_STAGE(22);
    e = qbt_boot(bt.core, kBootBaud, bt.address);
    btError = e;
    BT_STAGE(23);
    struct qbt_info info;
    qbt_get_info(bt.core, &info);
    btLog("qbt_boot=%d state=%u err=%d baud=%u product=%x soc=%x rom=%x patch=%x fw=%s",
          e, info.state, info.error, info.baud, info.product, info.soc, info.rom, info.patch, info.firmware);
    if (e || info.state != 2) {
        qbt_transport_power_result(false, e ? e : EIO, info.firmware, info.baud);
        return;
    }

    qbt_set_service(bt.core, true);
    strlcpy(gSkFw, info.firmware, sizeof gSkFw);
    gSkBaud = info.baud ? info.baud : kBootBaud;
    gSkReady = true;
    qbt_transport_power_result(true, 0, gSkFw, gSkBaud);
    btLog("sk registered ctl_err=%d fw=%s baud=%u", qbt_transport_ctl_error, gSkFw, gSkBaud);
    BT_STAGE(24);
    if (tty.open) {
        // bluetoothd already opened /dev/cu.bluetooth: it owns the controller, do not touch it.
        btLog("tty already open; skip built-in host init/advertise");
        e = 0;
        btError = 0;
    } else {
        hostInit();
        e = advertise();
        btError = e;
    }
    BT_STAGE(25);
    btLog("advertise -> %d state=%u", e, info.state);
    if (e) {
        struct qbt_info i2;
        qbt_get_info(bt.core, &i2);
        btLog("after advertise state=%u err=%d", i2.state, i2.error);
    }

    uint64_t lastLog = nowNs(nullptr);
    BT_STAGE(26);
    for (;;) {
        pump(nullptr);
        qbt_step(bt.core);
        {
            int pr = __atomic_exchange_n(&gSkPowerReq, 0, __ATOMIC_ACQ_REL);
            if (pr != 0 && bt.core && gSkReady) {
                static const uint8_t kHciReset[4] = {0x01, 0x03, 0x0c, 0x00};
                (void)qbt_transmit(bt.core, kHciReset, sizeof kHciReset);
                // Pump ~40ms so QCA6390 completes HCI_Reset and clears Extended Advertising state before bluetoothd sends commands
                for (unsigned ms = 0; ms < 40; ++ms) {
                    pump(nullptr);
                    qbt_step(bt.core);
                    hciRxLen = 0;
                    IOSleep(1);
                }
                btLog("sk power %s -> HCI_Reset done", pr > 0 ? "ON" : "OFF");
            }
            if (pr) qbt_transport_power_result(pr > 0 && gSkReady, gSkReady ? 0 : ENETDOWN, gSkFw, gSkBaud);
        }
        ttyPumpTx();
        skPumpTx();
        if (tty.open || qbt_transport_active()) hciRxLen = 0;   // built-in host is parked while bluetoothd owns transport
        else hciDrain();
        if (bt.geni.state == QBT_GENI_FAILED) {
            struct qbt_stats st;
            qbt_get_stats(bt.core, &st);
            struct qbt_info in;
            qbt_get_info(bt.core, &in);
            btError = bt.geni.error;
            BT_STAGE(27);
            btLog("geni FAILED err=%d state=%u infoerr=%d resets=%llu txrej=%llu", bt.geni.error, in.state, in.error, st.resets, st.tx_rejected);
            return;
        }
        if (bt.reenable) {
            bt.reenable = false;
            uint8_t en = 1;
            int r = btCommand(0x200a, &en, 1, 2000);
            btLog("re-enable adv -> %d status=%x", r, cmdStatus);
        }
        uint64_t now = nowNs(nullptr);
        if (now - lastLog >= 5000000000ull) {
            lastLog = now;
            struct qbt_stats st;
            qbt_get_stats(bt.core, &st);
            char pbt[192];
            unsigned npbt = scanBtProcs(pbt, sizeof pbt);
            int devvt = -1;
            int deve = probeDevPath("/dev/cu.bluetooth", &devvt);
            int v1=-1, v2=-1, v3=-1;
            int r_usr = probeDevPath("/usr/sbin/BlueTool.runtime", &v1);
            int r_src = probeDevPath("/private/var/ngpu/qbt/sbin/BlueTool.runtime", &v2);
            int r_pl = probeDevPath("/System/Library/LaunchDaemons/com.apple.BlueTool.plist", &v3);
            btLog("alive txb=%llu rxb=%llu wake=%llu/%llu sleep=%llu retry=%llu tmo=%llu hwerr=%llu irq=%llu links=%u att=%u/%u acltx=%u tty=%d/%u/%llu/%llu/%llu sk=%d/%u/%u/%u/%u/%llu/%llu ce=%d rt=%d/%d pl=%d node=%d/%d/%u radio=%d dev=%d/%d pbt=%u[%s]",
                  st.tx_bytes, st.rx_bytes, st.wake_ind, st.wake_ack, st.sleep_ind, st.wake_retries,
                  st.timeouts, st.hardware_errors, (unsigned long long)bt.geni.stats.interrupts, bt.linkEvents,
                  bt.attRx, bt.attTx, bt.aclTx, tty.open ? 1 : 0, tty.opens, tty.txBytes, tty.rxBytes, tty.rxDropped,
                  qbt_transport_active() ? 1 : 0, qbt_transport_activity[0], qbt_transport_activity[1],
                  qbt_transport_activity[2], qbt_transport_activity[3], gSkTxBytes, gSkRxBytes, qbt_transport_ctl_error, r_usr, r_src, r_pl,
                  tty.node ? 1 : 0, tty.major, tty.nodeTries, gBluetoothRadio ? 1 : 0, deve, devvt, npbt, pbt);
        }
        uint64_t next = qbt_deadline(bt.core);
        uint64_t g = qbt_geni_deadline(&bt.geni);
        if (g < next) next = g;
        uint64_t cap = now + 500000000ull;
        if (next > cap) next = cap;
        waitUntil(nullptr, next);
    }
}

}  // namespace

// Re-prints the worker's progress so it appears once the host attaches to the debug console (early output is lost).
// It logs via btPrint (not btLog) so btLast keeps holding the worker's most recent message.
void watcher(void *, wait_result_t) {
    thread_set_thread_name(current_thread(), "y700-bt-watch");
    for (;;) {
        char line[256];
        snprintf(line, sizeof line, "[bt] watch stage=%u err=%d en=%x wifi=%u last=%s\n",
                 btStage, btError, btEnabled, native_wifi_stats[0], btLast);
        btPrint(line, strlen(line));
        if (btTrail[0]) btPrint(btTrail, strlen(btTrail));
        IOSleep(2000);
    }
}

// WcnPower.h contract: one ownership vote per radio; the six shared rails come up with the first owner.
extern "C" int sheng_wcn_power_get(unsigned radio) {
    if (radio > SHENG_WCN_BLUETOOTH) return EINVAL;
    IOLock *lock = nullptr;
    if (wcnLockInit(&lock)) return ENOMEM;
    IOLockLock(lock);
    const unsigned bit = 1u << radio;
    int error = 0;
    if (!(gWcnOwners & bit)) {
        if (!gWcnOwners) {
            // The PMK8550 sleep clock pin of the sheng board may not apply to this board; do not let it block the rails.
            const int clk = wcnSleepClock();
            if (clk) btLog("wcn: sleep clk -> %d (ignored)", clk);
        }
        {
            const int rails = wcnRails(true);
            if (rails) { btLog("wcn: rails -> %d", rails); error = EIO; }
        }
        if (!error) gWcnOwners |= bit;
        else if (!gWcnOwners) (void)wcnRails(false);
    }
    IOLockUnlock(lock);
    return error;
}

extern "C" int sheng_wcn_power_put(unsigned radio) {
    if (radio > SHENG_WCN_BLUETOOTH) return EINVAL;
    IOLock *lock = nullptr;
    if (wcnLockInit(&lock)) return ENOMEM;
    IOLockLock(lock);
    const unsigned bit = 1u << radio;
    int error = 0;
    if ((gWcnOwners & bit) && !(gWcnOwners & ~bit)) {
        if (wcnRails(false)) error = EIO;
    }
    if (!error) gWcnOwners &= ~bit;
    IOLockUnlock(lock);
    return error;
}

extern "C" unsigned sheng_wcn_power_owners(void) {
    IOLock *lock = nullptr;
    if (wcnLockInit(&lock)) return 0;
    IOLockLock(lock);
    const unsigned owners = gWcnOwners;
    IOLockUnlock(lock);
    return owners;
}

extern "C" void sheng_bluetooth_probe(void) {
    unsigned enabled = 0;
    const bool parsed = PE_parse_boot_argn("bluetooth", &enabled, sizeof enabled);
    btEnabled = parsed ? enabled : 0xdead;
    thread_t thread = nullptr;
    if (kernel_thread_start(watcher, nullptr, &thread) == KERN_SUCCESS) thread_deallocate(thread);
    if (!parsed || enabled < 1) return;
    unsigned logLevel = 0;
    (void)PE_parse_boot_argn("log-bluetooth", &logLevel, sizeof logLevel);
    thread = nullptr;
    if (kernel_thread_start(worker, nullptr, &thread) == KERN_SUCCESS) thread_deallocate(thread);
    else btLog("kernel_thread_start failed");
}