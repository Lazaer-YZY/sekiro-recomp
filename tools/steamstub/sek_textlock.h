/* 2026-12-25: taking the text manager's lock for mt_textlock with a time limit (our notes). Used by sek_engine_main.c and, alone, by test/textlock_test.c.
 *
 * Rule: our lock must never freeze the game for good. tl_take returns 1 = taken (give it back with tl_give) or 0 = not taken: the caller goes on without it and must NOT give it back.
 * - A thread that has the lock already always gets it again (a critical section counts), so nested takes stay right.
 * - After a time-out nobody waits for the same hold again: a take that fails returns at once until somebody has got the lock. A new hold is waited for afresh, but one take never waits longer than TL_CAP limits in all.
 * - Only OUR waits are limited. The game takes the same lock without a limit in three more places (0x21fd6a0, 0x21fd7b0, 0x21fd890), as it always did.
 * - Counted for each lock on its own (TL_LOCKS of them; more share one entry).
 * - One line when a hold runs into the limit (who holds it, in which of our places), one when the lock is free again (after how long, how many takes went on without it, totals). */
#ifndef SEK_TEXTLOCK_H
#define SEK_TEXTLOCK_H
#include <windows.h>
#include <stdint.h>
#define TL_LOCKS 8
#define TL_CAP 3

struct tl_slot {
    CRITICAL_SECTION *volatile cs; volatile LONG hold;                                       /* counts the holds taken here */
    const char *volatile where; volatile DWORD who;                                          /* of the present hold */
    volatile LONG late, passed; volatile ULONGLONG late_t;                                   /* late: hold + 1 of the hold that ran into the limit, 0 = none; an older one no longer counts */
};
static struct { int limit; void (*say)(const char *); struct tl_slot s[TL_LOCKS + 1]; volatile LONG waits, outs, passed; } tl;   /* limit in ms; 0 = wait for ever (tests only) */

static char *tl_cat(char *p, const char *s) { while (*s) *p++ = *s++; *p = 0; return p; }
static char *tl_dec(char *p, uint64_t v) { char t[24]; int n = 0; do t[n++] = (char)('0' + v % 10); while (v /= 10); while (n) *p++ = t[--n]; *p = 0; return p; }
static struct tl_slot *tl_find(CRITICAL_SECTION *cs)
{
    int i;
    for (i = 0; i < TL_LOCKS; i++) { CRITICAL_SECTION *c = tl.s[i].cs; if (!c) c = (CRITICAL_SECTION *)InterlockedCompareExchangePointer((void *volatile *)&tl.s[i].cs, cs, NULL); if (!c || c == cs) return &tl.s[i]; }
    return &tl.s[TL_LOCKS];
}

static void tl_got(struct tl_slot *s, CRITICAL_SECTION *cs, const char *what)
{
    char l[280], *p; LONG n;
    if (cs->RecursionCount != 1) return;                                                     /* nested: the outer take's hold */
    s->where = what; s->who = GetCurrentThreadId(); InterlockedIncrement(&s->hold);
    if (!s->late) return;
    n = InterlockedExchange(&s->passed, 0); InterlockedExchangeAdd(&tl.passed, n); InterlockedExchange(&s->late, 0);
    if (tl.outs > 20) return;
    p = tl_cat(l, "engine: mt_textlock: free again after "); p = tl_dec(p, GetTickCount64() - s->late_t); p = tl_cat(p, " ms; takes that went on without it "); p = tl_dec(p, (uint64_t)n);
    p = tl_cat(p, "; in all: time-outs "); p = tl_dec(p, (uint64_t)tl.outs); p = tl_cat(p, ", without it "); tl_dec(p, (uint64_t)tl.passed); tl.say(l);
}

static int tl_take(CRITICAL_SECTION *cs, const char *what)
{
    struct tl_slot *s = tl_find(cs); ULONGLONG t, t0, t1; LONG h, n, k; int i; char l[360], *p;
    if (TryEnterCriticalSection(cs)) { tl_got(s, cs, what); return 1; }
    if (s->late && s->late == s->hold + 1) { InterlockedIncrement(&s->passed); return 0; }
    n = InterlockedIncrement(&tl.waits); h = s->hold; t0 = t1 = GetTickCount64();
    if (!tl.limit) EnterCriticalSection(cs);
    else for (i = 0; !TryEnterCriticalSection(cs); i++) {
        if (s->late && s->late == s->hold + 1) { InterlockedIncrement(&s->passed); return 0; }   /* another thread has waited for this hold already */
        t = GetTickCount64();
        if (s->hold != h) { h = s->hold; t1 = t; }                                           /* another hold: its own time, within the cap */
        if (t - t1 >= (ULONGLONG)tl.limit || t - t0 >= (ULONGLONG)tl.limit * TL_CAP) {
            DWORD o = (DWORD)(uintptr_t)cs->OwningThread;
            InterlockedIncrement(&s->passed); s->late_t = t1;
            if (InterlockedExchange(&s->late, h + 1) == h + 1) return 0;                     /* two at the same moment: one line */
            n = InterlockedIncrement(&tl.outs);
            if (n <= 20) {
                p = tl_cat(l, "engine: mt_textlock: TIME-OUT: "); p = tl_cat(p, what); p = tl_cat(p, " (thread "); p = tl_dec(p, GetCurrentThreadId()); p = tl_cat(p, ") waited "); p = tl_dec(p, t - t0);
                p = tl_cat(p, " ms and goes on without the lock; held by thread "); p = tl_dec(p, o); p = tl_cat(p, " in "); p = tl_cat(p, o == s->who && s->where ? s->where : "a place of the game"); tl.say(l);
            }
            return 0;
        }
        if (i < 200) SwitchToThread(); else Sleep(1);
    }
    tl_got(s, cs, what);
    for (k = 1; k < n; k *= 10) ;
    if (k == n) { p = tl_cat(l, "engine: mt_textlock: "); p = tl_cat(p, what); p = tl_cat(p, " waited for the lock; waits so far "); p = tl_dec(p, (uint64_t)n); p = tl_cat(p, ", thread "); tl_dec(p, GetCurrentThreadId()); tl.say(l); }
    return 1;
}
static void tl_give(CRITICAL_SECTION *cs) { if (cs->RecursionCount == 1) tl_find(cs)->who = 0; LeaveCriticalSection(cs); }   /* who: so that a later line does not name an old holder */
#endif
