// Guest address -> recompiled function lookup, and host (HLE) function registry.
#include <pthread.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "gamelib.h"
#include "hle.h"

typedef struct { const uint64_t *addrs; const GuestFn *fns; uint64_t count, lo, hi; } FnTable;
static FnTable tables[2];

// HLE stubs live at fake addresses HLE_BASE + 16*i
#define MAX_HLE 4096
typedef struct { const char *name; HostFn fn; } HleSlot;
static HleSlot hle_slots[MAX_HLE];
static int hle_count;

// Overrides of recompiled guest functions (by address)
#define MAX_OVERRIDE 1024
static struct { uint64_t addr; HostFn fn; const char *name; } overrides[MAX_OVERRIDE];
static int override_count;

// Host implementations registered by name (runtime/hle/*.c fill this via HLE_FUNC)
typedef struct { const char *name; HostFn fn; } HleImpl;
#ifdef __APPLE__
extern const HleImpl __start_hle_impls[] __asm__("section$start$__DATA$__hle_impls");
extern const HleImpl __stop_hle_impls[] __asm__("section$end$__DATA$__hle_impls");
#elif defined(__linux__)
extern const HleImpl __start_hle_impls[], __stop_hle_impls[];  // (ELF: defined by the linker)
#else
// PE/COFF: the linker sorts .hle$a < .hle$m (entries, hle.h) < .hle$z by the text after '$'.
__attribute__((section(".hle$a"), used)) static const HleImpl __start_hle_impls[1];
__attribute__((section(".hle$z"), used)) static const HleImpl __stop_hle_impls[1];
#endif

HostFn hle_lookup_impl(const char *name) {
    const char *skip = getenv("LARECOMP_HLE_SKIP");  // debugging: disable HLE for names containing this
    if (skip && strstr(name, skip)) return NULL;
    const HleImpl *start = __start_hle_impls, *stop = __stop_hle_impls;
    __asm__("" : "+r"(start), "+r"(stop));  // separate objects: keep the compiler from reasoning about them
    for (const HleImpl *p = start; p < stop; p++)
        if (p->name && !strcmp(p->name, name)) return p->fn;
    return NULL;
}

static void hle_unimplemented(Cpu *c);

uint64_t hle_register(const char *name, HostFn fn) {
    for (int i = 0; i < hle_count; i++)
        if (!strcmp(hle_slots[i].name, name)) return HLE_BASE + 16ull * i;
    if (hle_count == MAX_HLE) FATAL("too many HLE stubs\n");
    hle_slots[hle_count].name = strdup(name);
    hle_slots[hle_count].fn = fn;
    return HLE_BASE + 16ull * hle_count++;
}

// (diagnostics) the host function behind an HLE stub address, NULL if pc isn't one
const char *hle_name_at(uint64_t pc) {
    if (pc < HLE_BASE || pc >= HLE_BASE + HLE_SIZE) return NULL;
    int i = (int)((pc - HLE_BASE) / 16);
    return i < hle_count ? hle_slots[i].name : NULL;
}

void hle_override(uint64_t addr, HostFn fn, const char *name) {
    if (override_count == MAX_OVERRIDE) FATAL("too many overrides\n");
    overrides[override_count].addr = addr;
    overrides[override_count].fn = fn;
    overrides[override_count].name = name;
    override_count++;
}

static __thread uint64_t unimpl_pc;
static int unimpl_counts[MAX_HLE];
static void hle_unimplemented(Cpu *c) {
    int i = (int)((unimpl_pc - HLE_BASE) / 16);
    if (unimpl_counts[i]++ < 3)
        LOG("[hle] UNIMPLEMENTED %s (x0=%llx x1=%llx lr=%llx) -> returning 0\n", hle_slots[i].name, c->x[0],
            c->x[1], c->x[30]);
    c->x[0] = 0;
}

uint64_t guest_sym(const char *name) {
    // small cache: callers pass string literals, so pointer identity is a good key
    static struct { const char *name; uint64_t addr; } cache[64];
    static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&m);
    for (int i = 0; i < 64 && cache[i].name; i++)
        if (cache[i].name == name) { uint64_t a = cache[i].addr; pthread_mutex_unlock(&m); return a; }
    pthread_mutex_unlock(&m);
    uint64_t a = loader_find_symbol(name);
    if (!a) FATAL("guest symbol %s not found\n", name);
    pthread_mutex_lock(&m);
    for (int i = 0; i < 64; i++) if (!cache[i].name) { cache[i].name = name; cache[i].addr = a; break; }
    pthread_mutex_unlock(&m);
    return a;
}

static uint64_t hle_next = HLE_HEAP;
RT_ON_RESET(hle_heap_reset) { hle_next = HLE_HEAP; }  // (guest memory, wiped by the reboot)

void *hle_alloc(uint64_t size) {
    static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&m);
    uint64_t a = hle_next;
    hle_next += (size + 63) & ~63ull;
    if (hle_next > HLE_HEAP + HLE_HEAP_SIZE) FATAL("HLE heap exhausted\n");
    pthread_mutex_unlock(&m);
    plat_commit(a, size);
    memset((void *)a, 0, size);
    return (void *)a;
}

void dispatch_init(void) {  // (after gamelib_load)
    const GameLibTables *g = gamelib_tables();
    uint64_t nm = *g->main_count, ns = *g->sdk_count;
    tables[0] = (FnTable){g->main_addrs, g->main_fns, nm, g->main_addrs[0], g->main_addrs[nm - 1]};
    tables[1] = (FnTable){g->sdk_addrs, g->sdk_fns, ns, g->sdk_addrs[0], g->sdk_addrs[ns - 1]};
}

GuestFn dispatch_lookup(uint64_t addr) {
    for (int t = 0; t < 2; t++) {
        FnTable *ft = &tables[t];
        if (addr < ft->lo || addr > ft->hi) continue;
        uint64_t lo = 0, hi = ft->count;
        while (lo < hi) {
            uint64_t mid = (lo + hi) / 2;
            if (ft->addrs[mid] < addr) lo = mid + 1;
            else hi = mid;
        }
        if (lo < ft->count && ft->addrs[lo] == addr) return ft->fns[lo];
    }
    return NULL;
}

// Small direct-mapped cache in front of the binary search
#define DCACHE 4096
static __thread struct { uint64_t addr; GuestFn fn; } dcache[DCACHE];

// Diablo III's Lua (luaD_rawrunprotected, main+0xb20ef8) catches script errors with setjmp / longjmp. The guest longjmp
// restores the registers and returns to the setjmp's return address, in the middle of a recompiled function: there is
// no function there ("no function at 7000b20efc", a player's crash at the start of Act 4). The generated call site
// (tools/d3_gen_patch.py) keeps a __builtin_setjmp buffer here, by the guest sp of the call; a return to that address
// with that sp jumps back into the recompiled function right after the call, with the registers the guest restored.
// The slots are a stack of the catch points still open on this thread, outermost (highest sp) first. A new call at
// sp S means every slot at S or deeper belongs to a call that has already returned: those are dropped first. (v1.2.1
// kept every sp ever seen and never dropped one: after 64 different depths the newest call took over the last slot, so
// an outer catch point could be lost and its error crashed with "no function at 7000b20efc" again.)
// D3_LOG_SJ=1 logs the open depth and each longjmp.
// Windows x64: the call site uses d3_sj_save below, not __builtin_setjmp. clang's __builtin_longjmp puts back the frame
// address it saved (rsp after the prologue) as rbp, but a Windows x64 function addresses its frame from rbp = rsp +
// an offset (0x80 in the Lua catch), so the code after the jump read and wrote the wrong stack slots and the game died
// with no report (GitHub #25: the end of the Jar of Souls event; a small test crashes at -O0 and loses its data at
// -O1/-O2). d3_sj_save keeps every register a Windows x64 call must keep, like the CRT's _setjmp(buf, NULL), which
// zig's slim CRT on players' PCs doesn't have.
#if defined(_WIN32) && defined(__x86_64__)
#define SJ_BUF_WORDS 32  // (256 bytes: rbx rbp rsi rdi r12-r15, rsp, return address, mxcsr + x87 cw, xmm6-15)
__asm__(
    ".text\n"
    ".globl d3_sj_save\n"
    ".def d3_sj_save; .scl 2; .type 32; .endef\n"
    "d3_sj_save:\n"  // int d3_sj_save(void **buf): 0 now, 1 when d3_sj_jump comes back here
    "    movq %rbx, 0(%rcx)\n"
    "    movq %rbp, 8(%rcx)\n"
    "    movq %rsi, 16(%rcx)\n"
    "    movq %rdi, 24(%rcx)\n"
    "    movq %r12, 32(%rcx)\n"
    "    movq %r13, 40(%rcx)\n"
    "    movq %r14, 48(%rcx)\n"
    "    movq %r15, 56(%rcx)\n"
    "    leaq 8(%rsp), %rdx\n"
    "    movq %rdx, 64(%rcx)\n"  // (the caller's rsp after this call returns)
    "    movq (%rsp), %rdx\n"
    "    movq %rdx, 72(%rcx)\n"  // (the return address)
    "    stmxcsr 80(%rcx)\n"
    "    fnstcw 84(%rcx)\n"
    "    movdqu %xmm6, 96(%rcx)\n"
    "    movdqu %xmm7, 112(%rcx)\n"
    "    movdqu %xmm8, 128(%rcx)\n"
    "    movdqu %xmm9, 144(%rcx)\n"
    "    movdqu %xmm10, 160(%rcx)\n"
    "    movdqu %xmm11, 176(%rcx)\n"
    "    movdqu %xmm12, 192(%rcx)\n"
    "    movdqu %xmm13, 208(%rcx)\n"
    "    movdqu %xmm14, 224(%rcx)\n"
    "    movdqu %xmm15, 240(%rcx)\n"
    "    xorl %eax, %eax\n"
    "    ret\n"
    ".globl d3_sj_jump\n"
    ".def d3_sj_jump; .scl 2; .type 32; .endef\n"
    "d3_sj_jump:\n"  // void d3_sj_jump(void **buf): d3_sj_save's call returns again, with 1
    "    movq 0(%rcx), %rbx\n"
    "    movq 8(%rcx), %rbp\n"
    "    movq 16(%rcx), %rsi\n"
    "    movq 24(%rcx), %rdi\n"
    "    movq 32(%rcx), %r12\n"
    "    movq 40(%rcx), %r13\n"
    "    movq 48(%rcx), %r14\n"
    "    movq 56(%rcx), %r15\n"
    "    ldmxcsr 80(%rcx)\n"
    "    fldcw 84(%rcx)\n"
    "    movdqu 96(%rcx), %xmm6\n"
    "    movdqu 112(%rcx), %xmm7\n"
    "    movdqu 128(%rcx), %xmm8\n"
    "    movdqu 144(%rcx), %xmm9\n"
    "    movdqu 160(%rcx), %xmm10\n"
    "    movdqu 176(%rcx), %xmm11\n"
    "    movdqu 192(%rcx), %xmm12\n"
    "    movdqu 208(%rcx), %xmm13\n"
    "    movdqu 224(%rcx), %xmm14\n"
    "    movdqu 240(%rcx), %xmm15\n"
    "    movl $1, %eax\n"
    "    movq 64(%rcx), %rsp\n"
    "    jmpq *72(%rcx)\n");
int d3_sj_save(void **buf);
__attribute__((noreturn)) void d3_sj_jump(void **buf);
#define SJ_JUMP(b) d3_sj_jump(b)
#else
#define SJ_BUF_WORDS 5
#define SJ_JUMP(b) __builtin_longjmp((b), 1)
#endif
#define SJ_SLOTS 256
typedef struct { uint64_t sp, ret; void *buf[SJ_BUF_WORDS]; } SjSlot;
static __thread SjSlot sj_slots[SJ_SLOTS];
static __thread int sj_n, sj_max;
static int sj_log = -1;
// D3_TEST_LUA_ERROR=<frame>[:<function>]: from that frame, the next function run under a Lua catch (luaD_rawrunprotected's
// second argument, at x29 - 32; with :<hex address> only that one) is swapped for the scripts' Wait (main+0x8a4740), and
// hle/d3_mods.c's Wait hook then raises a Lua error with that catch open (luaD_throw) - a script error on demand, as at
// the end of the Jar of Souls event (GitHub #25). The log says which function it replaced, and the catch line follows.
__thread int d3_lua_error_test;
static void sj_error_test(Cpu *c) {
    static long at = -1;
    static uint64_t want;
    if (at < 0) {
        const char *e = getenv("D3_TEST_LUA_ERROR"), *k = e ? strchr(e, ':') : NULL;
        at = e ? atol(e) : 0;
        want = k ? strtoull(k + 1, NULL, 16) : 0;
    }
    if (at <= 0) return;
    extern uint64_t renderer_present_count(void);
    uint64_t *fp = (uint64_t *)(uintptr_t)(c->x[29] - 32);
    if ((long)renderer_present_count() < at || (want && *fp != want)) return;
    at = 0;
    LOG("[d3] test: frame %llu, the function under this Lua catch (%llx) swapped for Wait, which raises a Lua error\n",
        (unsigned long long)renderer_present_count(), (unsigned long long)*fp);
    *fp = 0x70008a4740ull;
    d3_lua_error_test = 1;
}
void **d3_sj_slot(Cpu *c, uint64_t ret) {
    while (sj_n > 0 && sj_slots[sj_n - 1].sp <= c->sp) sj_n--;  // (returned calls: at this depth or deeper)
    int i = sj_n;
    if (sj_n < SJ_SLOTS) sj_n++;
    else {
        static int warned;
        if (!warned++) LOG("[d3] Lua error catch: more than %d open at once (the newest replaces the deepest)\n", SJ_SLOTS);
        i = SJ_SLOTS - 1;
    }
    if (sj_n > sj_max) {
        sj_max = sj_n;
        if (sj_log < 0) sj_log = getenv("D3_LOG_SJ") != NULL;
        if (sj_log) LOG("[d3] Lua error catch: %d open at once (new deepest)\n", sj_max);
    }
    if (sj_log > 0) {  // (how many different depths this thread has used: v1.2.1 kept one slot for each, 64 at most)
        static __thread uint64_t seen[512];
        static __thread int nseen;
        int k = 0;
        while (k < nseen && seen[k] != c->sp) k++;
        if (k == nseen && nseen < 512) {
            seen[nseen++] = c->sp;
            LOG("[d3] Lua error catch: %d different depths so far (thread %p)\n", nseen, (void *)&sj_n);
        }
    }
    sj_error_test(c);
    if (sj_log > 0) {  // (the function run under this catch: luaD_rawrunprotected's second argument, at x29 - 32)
        static uint64_t fs[32];
        static int nf;
        uint64_t f = *(volatile uint64_t *)(uintptr_t)(c->x[29] - 32);
        int k = 0;
        while (k < nf && fs[k] != f) k++;
        if (k == nf && nf < 32) fs[nf++] = f, LOG("[d3] Lua error catch: runs %llx\n", (unsigned long long)f);
    }
    sj_slots[i].sp = c->sp, sj_slots[i].ret = ret;
    return sj_slots[i].buf;
}
static void sj_return(Cpu *c, uint64_t pc) {
    for (int i = sj_n - 1; i >= 0; i--)
        if (sj_slots[i].ret == pc && sj_slots[i].sp == c->sp) {
            static int n;
            if (n++ < 20) LOG("[d3] the game's Lua caught an error (longjmp back to %llx, %d of %d open)\n",
                              (unsigned long long)pc, i + 1, sj_n);
            sj_n = i + 1;  // (the deeper ones are unwound by this longjmp)
            SJ_JUMP(sj_slots[i].buf);
        }
    if (pc == 0x7000b20efcull) {  // (a Lua longjmp with no open catch point: say so before the FATAL below)
        char b[512];
        int o = 0;
        for (int i = 0; i < sj_n && i < 16 && o < 400; i++)
            o += snprintf(b + o, sizeof b - o, " %llx", (unsigned long long)sj_slots[i].sp);
        b[o] = 0;
        LOG("[d3] Lua error catch: no open catch point for sp %llx (%d open:%s)\n", (unsigned long long)c->sp, sj_n, b);
    }
}

__attribute__((noinline)) static GuestFn dispatch_slow(Cpu *c) {
    uint64_t pc = c->pc;
    if (pc >= HLE_BASE && pc < HLE_BASE + HLE_SIZE) {
        rt_unwind_point();  // (HLE calls aren't cached below, so every one passes here: a reboot's safe point)
        int i = (int)((pc - HLE_BASE) / 16);
        if (i < hle_count) {
            if (hle_slots[i].fn) return hle_slots[i].fn;
            unimpl_pc = pc;
            return hle_unimplemented;
        }
    }
    for (int i = 0; i < override_count; i++)
        if (overrides[i].addr == pc) return overrides[i].fn;
    GuestFn f = dispatch_lookup(pc);
    if (!f) sj_return(c, pc);  // (a longjmp back to a setjmp's call site: does not come back)
    if (!f) {
        uint64_t off;
        const char *s = loader_symbol_at(c->x[30], &off);
        FATAL("no function at %llx (lr=%llx %s+%llx)\n", pc, c->x[30], s ? s : "?", off);
    }
    unsigned h = (unsigned)(pc >> 2) & (DCACHE - 1);
    dcache[h].addr = pc;
    dcache[h].fn = f;
    return f;
}

// A cache miss / an HLE call: looked up, then tail-called. Kept out of rt_dispatch so the cached path needs no stack
// frame: with the lookup inlined, every guest indirect call saved and restored registers on the way through (it was
// 17% of the game thread's samples in Mabe on an M-series Mac, with the macOS TLS call).
__attribute__((noinline)) static void dispatch_miss(Cpu *c) {
    GuestFn f = dispatch_slow(c);
    __attribute__((musttail)) return f(c);
}

// Always tail-calls, so chains of indirect jumps don't grow the host stack.
void rt_dispatch(Cpu *c) {
    unsigned h = (unsigned)(c->pc >> 2) & (DCACHE - 1);
    if (__builtin_expect(dcache[h].addr == c->pc, 1)) {
        GuestFn f = dcache[h].fn;
        __attribute__((musttail)) return f(c);
    }
    __attribute__((musttail)) return dispatch_miss(c);
}

void guest_call(Cpu *c, uint64_t addr) {
    uint64_t lr = c->x[30];
    c->x[30] = 0;
    c->pc = addr;
    rt_dispatch(c);
    c->x[30] = lr;
}

// Host pc -> recompiled guest function containing it ("f_<addr>"), for hosts without symbol lookup.
static int cmp_host(const void *a, const void *b) {
    uint64_t x = ((const uint64_t *)a)[0], y = ((const uint64_t *)b)[0];
    return x < y ? -1 : x > y;
}
const char *rt_host_fn_name(uint64_t pc, uint64_t *offset) {
    static uint64_t (*byhost)[2];  // {host address, guest address}, sorted by host address
    static uint64_t n;
    static __thread char name[32];
    if (!byhost) {
        uint64_t total = tables[0].count + tables[1].count, k = 0;
        uint64_t (*v)[2] = malloc(total * sizeof *v);
        if (!v) return NULL;
        for (int t = 0; t < 2; t++)
            for (uint64_t i = 0; i < tables[t].count; i++) {
                v[k][0] = (uint64_t)(uintptr_t)tables[t].fns[i];
                v[k++][1] = tables[t].addrs[i];
            }
        qsort(v, k, sizeof *v, cmp_host);
        n = k;
        byhost = v;
    }
    uint64_t lo = 0, hi = n;  // last entry with host address <= pc
    while (lo < hi) {
        uint64_t mid = (lo + hi) / 2;
        if (byhost[mid][0] <= pc) lo = mid + 1;
        else hi = mid;
    }
    if (!lo || pc - byhost[lo - 1][0] > 0x100000) return NULL;
    snprintf(name, sizeof name, "f_%llx", (unsigned long long)byhost[lo - 1][1]);
    if (offset) *offset = pc - byhost[lo - 1][0];
    return name;
}

static const char *host_sym(uint64_t pc, uint64_t *offset) {
    // (game functions first: they live in lasgame.dll, which the OS lookup can only name as a whole)
    const char *s = rt_host_fn_name(pc, offset);
    return s ? s : plat_symbol(pc, offset);
}

void rt_fatal_trace(void) {
    fprintf(stderr, "host backtrace (guest functions are f_<addr>):\n");
    plat_print_backtrace();
    Cpu *c = kernel_current_cpu();
    if (c) {
        fprintf(stderr, "guest: sp=%llx lr=%llx\n", c->sp, c->x[30]);
        for (int i = 0; i < 31; i += 4)
            fprintf(stderr, "  x%-2d %016llx  x%-2d %016llx  x%-2d %016llx  x%-2d %016llx\n", i, c->x[i], i + 1,
                    c->x[i + 1], i + 2, c->x[i + 2], i + 3, c->x[i + 3]);
    }
    plat_fatal_notice();
    // our crash handler also catches SIGABRT: without this abort() re-entered it forever (a 5 GB log)
    signal(SIGABRT, SIG_DFL);
    abort();
}

void rt_udf(Cpu *c, uint64_t pc) {
    (void)c;
    FATAL("undefined instruction / trap at %llx\n", pc);
}

// (tools/gen.py) A jump table the generator resolved went to an address that isn't one of its cases. Functions with
// resolved tables no longer have the label-on-every-instruction fallback (it made some take ~45 min to compile), so
// this is logged before the dispatcher (which stops on an address inside a function): never seen in tests.
void rt_table_miss(Cpu *c, uint64_t br_pc) {
    static _Atomic int n;
    if (n++ < 32) fprintf(stderr, "[dispatch] jump table at %llx (main+%llx): target %llx is not one of its cases\n",
                          (unsigned long long)br_pc, (unsigned long long)(br_pc - 0x7000000000ull),
                          (unsigned long long)c->pc);
}

void rt_brk(Cpu *c, uint32_t imm, uint64_t pc) {
    (void)c;
    FATAL("brk #%u at %llx\n", imm, pc);
}

// ---- crash reporting

// Debug data watchpoint: the page is protected; accesses in [lo, hi) are attributed to the host
// function (f_<guest addr>) doing them, then the page is reopened until the next re-arm.
uint64_t g_watch_lo, g_watch_hi;
uint64_t g_fault_lr;  // (the platform's handler: the faulting thread's link register, for the watch log)
static uint64_t watch_page;
static void *watch_thread(void *a) {
    (void)a;
    int r = plat_protect(watch_page, PLAT_PAGE, PLAT_PROT_NONE);
    fprintf(stderr, "[watch] page %llx protect -> %d\n", (unsigned long long)watch_page, r);
    extern volatile int g_watch_stop;
    while (!g_watch_stop) { plat_protect(watch_page, PLAT_PAGE, PLAT_PROT_NONE); usleep(100); }
    plat_protect(watch_page, PLAT_PAGE, PLAT_PROT_RW);
    fprintf(stderr, "[watch] page %llx released\n", (unsigned long long)watch_page);
    return NULL;
}
volatile int g_watch_stop;  // (set by the watcher's client: the watch ends, the page opens for good)
const char *rt_host_sym(uint64_t pc, uint64_t *off) { return host_sym(pc, off); }  // (the renderer's fault log)
void watch_arm(void) {
    if (!g_watch_lo) {  // (debug) LARECOMP_WATCH_ADDR=<lo>,<hi> (hex): who touches [lo, hi) - one page watched
        const char *e = getenv("LARECOMP_WATCH_ADDR");
        if (e) { g_watch_lo = strtoull(e, (char **)&e, 16); if (*e == ',') g_watch_hi = strtoull(e + 1, NULL, 16); }
    }
    if (!g_watch_lo || watch_page) return;
    watch_page = g_watch_lo & ~(PLAT_PAGE - 1);
    pthread_t t;
    pthread_create(&t, NULL, watch_thread, NULL);
}

// The renderer's write watch on storage buffers (the Vulkan backend's renderer_watch_fault, exec.c; the Metal one's,
// renderer.m): registered by the backend when it arms pages, called first for every fault on any thread. A plain
// pointer, not a weak symbol: an undefined weak function reference doesn't link on Mach-O.
static bool (*g_watch_hook)(uint64_t fa);
void rt_fault_watch_hook(bool (*hook)(uint64_t fa)) { g_watch_hook = hook; }
bool rt_fault_watch(uint64_t fa, uint64_t pc) {
    if (g_watch_hook && g_watch_hook(fa)) return true;
    if (!watch_page || fa < watch_page || fa >= watch_page + PLAT_PAGE) return false;
    if (fa >= g_watch_lo && fa < g_watch_hi) {
        uint64_t lr = g_fault_lr;
        static int hits;  // (LARECOMP_WATCH_ADDR) each (frame, caller) once with its offset, the first 4000
        extern uint64_t renderer_present_count(void);
        static uint64_t last_frame, last_pc;
        uint64_t fr = renderer_present_count();
        if (getenv("LARECOMP_WATCH_ADDR") && (fr != last_frame || pc != last_pc) && hits++ < 4000) {
            last_frame = fr, last_pc = pc;
            uint64_t lo = 0;
            const char *ls = host_sym(lr, &lo);
            fprintf(stderr, "[watch] frame %llu +%#llx pc %s lr %s+%llx\n", (unsigned long long)fr,
                    (unsigned long long)(fa - g_watch_lo), host_sym(pc, NULL) ? host_sym(pc, NULL) : "?", ls ? ls : "?", (unsigned long long)lo);
        }
        static char seen[64][48];
        static int nseen;
        const char *nm = host_sym(pc, NULL);
        if (!nm) nm = "?";
        char key[48];  // (each function + offset once)
        snprintf(key, sizeof key, "%.36s+%llx", nm, (unsigned long long)(fa - g_watch_lo));
        bool found = false;
        for (int i = 0; i < nseen; i++) found |= !strcmp(seen[i], key);
        if (!found && nseen < 64) {
            snprintf(seen[nseen++], 48, "%s", key);
            fprintf(stderr, "[watch] +%#llx by %s\n", fa - g_watch_lo, nm);
        }
    }
    plat_protect(watch_page, PLAT_PAGE, PLAT_PROT_RW);
    return true;
}

void rt_fault_report(const char *what, uint64_t fa, uint64_t pc, uint64_t lr) {
    rt_crash_fault(what, fa, pc);
    uint64_t po = 0, lo = 0;
    const char *ps = host_sym(pc, &po), *ls = host_sym(lr, &lo);
    fprintf(stderr, "\n*** %s accessing %#llx\n    host pc %llx (%s+%llx)\n    host lr %llx (%s)\n", what,
            (unsigned long long)fa, (unsigned long long)pc, ps ? ps : "?", (unsigned long long)po,
            (unsigned long long)lr, ls ? ls : "?");
    rt_fatal_trace();
}

void crash_handler_install(void) { plat_crash_handler_install(); }
