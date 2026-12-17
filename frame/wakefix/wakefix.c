/* Wide Mode wake fix: a safety net for 32-bit Windows games on the Steam Frame (Proton ARM64 + FEX).
 *
 * The problem: a 32-bit game thread that sleeps until another thread wakes it (Windows "wait on address": critical
 * sections, SRW locks, condition variables) sometimes never gets the wake-up. The game's side and the translator's
 * side (FEX and the 64-bit half of Wine, which run on the same thread) share one "you were woken" flag per thread,
 * so a wake-up meant for the game can be used up by the other side. Wine's critical sections give up after exactly
 * 5 seconds and try again, which is the 5.0 s freeze seen in BioShock Infinite. Locks without a timeout hang for good.
 *
 * The fix: Wine's Linux side sleeps in futex(FUTEX_WAIT_PRIVATE, 0) on that flag, through libc's syscall(). This
 * library, preloaded into the game, replaces syscall() and cuts those sleeps into short slices. When a slice ends
 * with no wake-up it sets the flag itself, so the thread wakes, looks at what it was waiting for, and goes back to
 * sleep if nothing changed. Windows allows such "spurious" wake-ups, so games already cope with them. A lost
 * wake-up then costs a few milliseconds instead of 5 seconds. Slices start short and double while a thread stays
 * idle, so sleeping threads cost almost nothing.
 *
 * Build:  gcc -O2 -fPIC -shared -ftls-model=initial-exec -o wakefix.so wakefix.c
 * Use:    LD_PRELOAD=/path/wakefix.so  (wide-run.sh does this when WIDE_WAKEFIX=1)
 * Tuning: WIDE_WAKEFIX_MIN_MS (default 4), WIDE_WAKEFIX_MAX_MS (default 64), WIDE_WAKEFIX_STATS=<file> writes
 *         counters to <file>.<pid> now and then, WIDE_WAKEFIX_TIMED=all also slices every wait that has a timeout.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <link.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <dlfcn.h>
#include <sys/syscall.h>
#include <linux/futex.h>

static inline long raw6(long nr, long a, long b, long c, long d, long e, long f)
{
    register long x8 __asm__("x8") = nr;
    register long x0 __asm__("x0") = a;
    register long x1 __asm__("x1") = b;
    register long x2 __asm__("x2") = c;
    register long x3 __asm__("x3") = d;
    register long x4 __asm__("x4") = e;
    register long x5 __asm__("x5") = f;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3), "r"(x4), "r"(x5) : "memory", "cc");
    return x0;
}

/* <unistd.h> is left out on purpose: it declares syscall(long, ...), and this file defines it with plain arguments
 * (the same thing to the ARM64 calling convention) so that every other system call can be handed straight on to
 * libc's own syscall() as a tail call, with nothing of ours left on the stack. */
extern int getpid(void);
static long (*libc_syscall)(long, long, long, long, long, long, long);

static uintptr_t ntdll_lo, ntdll_hi;
static int ntdll_tries;
static unsigned min_ms = 4, max_ms = 64;
static int enabled = 1, timed_all;
static unsigned long n_slices, n_waits;
static const char *stats_path;

static int find_ntdll(struct dl_phdr_info *info, size_t size, void *data)
{
    const char *n = info->dlpi_name;
    size_t l = n ? strlen(n) : 0;
    uintptr_t lo = ~(uintptr_t)0, hi = 0;
    int i;
    (void)size; (void)data;
    if (l < 8 || strcmp(n + l - 8, "ntdll.so")) return 0;
    for (i = 0; i < info->dlpi_phnum; i++) {
        const ElfW(Phdr) *p = &info->dlpi_phdr[i];
        uintptr_t s, e;
        if (p->p_type != PT_LOAD) continue;
        s = info->dlpi_addr + p->p_vaddr; e = s + p->p_memsz;
        if (s < lo) lo = s;
        if (e > hi) hi = e;
    }
    if (hi) { ntdll_hi = hi; ntdll_lo = lo; }
    return 1;
}

static __thread unsigned slice_ms;

static void write_stats(void)
{
    FILE *f;
    if (!stats_path) return;
    char path[512];
    snprintf(path, sizeof(path), "%s.%d", stats_path, getpid());
    if ((f = fopen(path, "w"))) {
        fprintf(f, "%lu waits sliced, %lu slices ended without a wake-up (min %u ms, max %u ms)\n",
                n_waits, n_slices, min_ms, max_ms);
        fclose(f);
    }
}

__attribute__((constructor)) static void wakefix_init(void)
{
    const char *s;
    libc_syscall = (long (*)(long, long, long, long, long, long, long))dlsym(RTLD_NEXT, "syscall");
    if ((s = getenv("WIDE_WAKEFIX")) && (!strcmp(s, "0") || !strcmp(s, "off"))) enabled = 0;
    if ((s = getenv("WIDE_WAKEFIX_MIN_MS")) && atoi(s) > 0) min_ms = atoi(s);
    if ((s = getenv("WIDE_WAKEFIX_MAX_MS")) && atoi(s) > 0) max_ms = atoi(s);
    if (max_ms < min_ms) max_ms = min_ms;
    if ((s = getenv("WIDE_WAKEFIX_STATS")) && *s) stats_path = s;
    if ((s = getenv("WIDE_WAKEFIX_TIMED")) && !strcmp(s, "all")) timed_all = 1;
}

/* Waits with a timeout are only sliced when the timeout is one of Wine's own critical-section timeouts (5 s, then
 * 60 s, then 5 min): a critical section always looks again after waking, so an early wake-up is harmless there.
 * Other timed waits come from the game's own code (condition variables with a timeout), and some code treats
 * "woke before the timeout" as "the thing I waited for happened"; BioShock's 2K sign-in went offline that way.
 * Waits with no timeout are always sliced (SRW locks, condition variables): code that waits forever looks again. */
static int is_lock_timeout(long long ns)
{
    static const long long t[] = { 5000000000LL, 60000000000LL, 300000000000LL };
    unsigned i;
    for (i = 0; i < sizeof(t) / sizeof(t[0]); i++)
        if (ns <= t[i] && ns > t[i] - 100000000LL) return 1;
    return 0;
}

static long sliced_wait(long nr, long a0, long a1, long a2, long a3, long a4, long a5, unsigned s)
{
    struct timespec ts = { s / 1000, (long)(s % 1000) * 1000000L };
    long r = raw6(nr, a0, a1, a2, (long)&ts, a4, a5);
    (void)a3;
    if (stats_path && !(__atomic_add_fetch(&n_waits, 1, __ATOMIC_RELAXED) & 4095)) write_stats();
    if (r == -ETIMEDOUT) {
        /* Nobody woke us in this slice: wake up anyway and let the caller look again. */
        slice_ms = s * 2 > max_ms ? max_ms : s * 2;
        __atomic_add_fetch(&n_slices, 1, __ATOMIC_RELAXED);
        __atomic_store_n((int *)a0, 1, __ATOMIC_SEQ_CST);
        return 0;
    }
    if (r != -EINTR) slice_ms = min_ms;
    if (r < 0) { errno = (int)-r; return -1; }
    return r;
}

long syscall(long nr, long a0, long a1, long a2, long a3, long a4, long a5)
{
    if (enabled && nr == SYS_futex && (int)a1 == (FUTEX_WAIT | FUTEX_PRIVATE_FLAG) && (int)a2 == 0) {
        uintptr_t ra = (uintptr_t)__builtin_return_address(0);
        if (!ntdll_hi && ntdll_tries < 64) { ntdll_tries++; dl_iterate_phdr(find_ntdll, NULL); }
        if (ra >= ntdll_lo && ra < ntdll_hi) {
            /* Wine's NtWaitForAlertByThreadId: the word is 0 = not woken, 1 = woken. */
            const struct timespec *want = (const struct timespec *)a3;
            unsigned s = slice_ms ? slice_ms : min_ms;
            if (!want) return sliced_wait(nr, a0, a1, a2, a3, a4, a5, s);
            else {
                long long ns = (long long)want->tv_sec * 1000000000LL + want->tv_nsec;
                if (ns > (long long)s * 1000000LL && (timed_all || is_lock_timeout(ns)))
                    return sliced_wait(nr, a0, a1, a2, a3, a4, a5, s);
            }
            slice_ms = min_ms;
        }
    }
    if (libc_syscall) return libc_syscall(nr, a0, a1, a2, a3, a4, a5);
    {
        long r = raw6(nr, a0, a1, a2, a3, a4, a5);
        if ((unsigned long)r > (unsigned long)-4096L) { errno = (int)-r; return -1; }
        return r;
    }
}
