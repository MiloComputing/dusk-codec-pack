/* Vista synchronization primitives for Windows 98/Me:
   SRW locks, condition variables and one-time initialization.

   SRWLOCK and CONDITION_VARIABLE are one pointer, zero-initialized
   (SRWLOCK_INIT / CONDITION_VARIABLE_INIT), and never destroyed. The
   fallbacks lazily attach a heap object to that pointer.

   SRW lock: a CRITICAL_SECTION. Shared and exclusive modes both take it
   exclusively, which is correct but serializes readers (9x is single-CPU
   anyway). Unlike a real SRW lock it is recursive, which only makes it more
   permissive.

   Condition variable: a semaphore plus a count of waiters not yet covered by
   a token. Signals are fungible tokens; a waiter that times out after its
   token was issued leaves the token behind, which causes at most one
   spurious wakeup later. Condition variable users must tolerate those. */
#include "w9xutil.h"

BOOL WINAPI w9x_TryEnterCriticalSection(LPCRITICAL_SECTION cs);

static void *lazy(PVOID *slot, void *(*make)(void), void (*drop)(void *))
{
    void *p = *(void *volatile *)slot, *n;
    if (p)
        return p;
    n = make();
    p = InterlockedCompareExchangePointer(slot, n, NULL);
    if (p) {                      /* another thread won */
        drop(n);
        return p;
    }
    return n;
}

/* ---- SRW locks ---- */

static void *cs_make(void)
{
    CRITICAL_SECTION *cs = HeapAlloc(GetProcessHeap(), 0, sizeof *cs);
    if (!cs)
        RaiseException(STATUS_NO_MEMORY, EXCEPTION_NONCONTINUABLE, 0, 0);
    InitializeCriticalSection(cs);
    return cs;
}

static void cs_drop(void *p)
{
    DeleteCriticalSection(p);
    HeapFree(GetProcessHeap(), 0, p);
}

static CRITICAL_SECTION *srw_cs(PSRWLOCK l)
{
    return lazy(&l->Ptr, cs_make, cs_drop);
}

static BOOL try_enter(CRITICAL_SECTION *cs)
{
    /* On 9x the TryEnterCriticalSection export is a stub returning nothing. */
    if (GetVersion() & 0x80000000)
        return w9x_TryEnterCriticalSection(cs);
    return TryEnterCriticalSection(cs);
}

VOID WINAPI w9x_InitializeSRWLock(PSRWLOCK l) { l->Ptr = NULL; }
VOID WINAPI w9x_AcquireSRWLockExclusive(PSRWLOCK l) { EnterCriticalSection(srw_cs(l)); }
VOID WINAPI w9x_AcquireSRWLockShared(PSRWLOCK l) { EnterCriticalSection(srw_cs(l)); }
VOID WINAPI w9x_ReleaseSRWLockExclusive(PSRWLOCK l) { LeaveCriticalSection(srw_cs(l)); }
VOID WINAPI w9x_ReleaseSRWLockShared(PSRWLOCK l) { LeaveCriticalSection(srw_cs(l)); }
BOOLEAN WINAPI w9x_TryAcquireSRWLockExclusive(PSRWLOCK l) { return (BOOLEAN)try_enter(srw_cs(l)); }
BOOLEAN WINAPI w9x_TryAcquireSRWLockShared(PSRWLOCK l) { return (BOOLEAN)try_enter(srw_cs(l)); }

/* ---- condition variables ---- */

struct cv {
    CRITICAL_SECTION lock;
    HANDLE sema;
    LONG waiters;                 /* blocked threads not covered by a token */
};

static void *cv_make(void)
{
    struct cv *c = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof *c);
    if (!c)
        RaiseException(STATUS_NO_MEMORY, EXCEPTION_NONCONTINUABLE, 0, 0);
    InitializeCriticalSection(&c->lock);
    c->sema = CreateSemaphoreA(NULL, 0, 0x7fffffff, NULL);
    if (!c->sema)
        RaiseException(STATUS_NO_MEMORY, EXCEPTION_NONCONTINUABLE, 0, 0);
    return c;
}

static void cv_drop(void *p)
{
    struct cv *c = p;
    CloseHandle(c->sema);
    DeleteCriticalSection(&c->lock);
    HeapFree(GetProcessHeap(), 0, c);
}

static struct cv *cv_get(PCONDITION_VARIABLE v)
{
    return lazy(&v->Ptr, cv_make, cv_drop);
}

/* Unlock the caller's lock, wait for a token, relock. */
static BOOL cv_wait(PCONDITION_VARIABLE v, CRITICAL_SECTION *outer, DWORD ms)
{
    struct cv *c = cv_get(v);
    DWORD r;
    EnterCriticalSection(&c->lock);
    c->waiters++;
    LeaveCriticalSection(&c->lock);
    LeaveCriticalSection(outer);
    r = WaitForSingleObject(c->sema, ms);
    if (r != WAIT_OBJECT_0) {
        EnterCriticalSection(&c->lock);
        if (c->waiters > 0)
            c->waiters--;         /* not signaled: withdraw */
        /* else a token was issued for us; it stays for someone else */
        LeaveCriticalSection(&c->lock);
    }
    EnterCriticalSection(outer);
    if (r != WAIT_OBJECT_0) {
        SetLastError(r == WAIT_TIMEOUT ? ERROR_TIMEOUT : GetLastError());
        return FALSE;
    }
    return TRUE;
}

VOID WINAPI w9x_InitializeConditionVariable(PCONDITION_VARIABLE v) { v->Ptr = NULL; }

VOID WINAPI w9x_WakeConditionVariable(PCONDITION_VARIABLE v)
{
    struct cv *c = cv_get(v);
    EnterCriticalSection(&c->lock);
    if (c->waiters > 0) {
        c->waiters--;
        ReleaseSemaphore(c->sema, 1, NULL);
    }
    LeaveCriticalSection(&c->lock);
}

VOID WINAPI w9x_WakeAllConditionVariable(PCONDITION_VARIABLE v)
{
    struct cv *c = cv_get(v);
    EnterCriticalSection(&c->lock);
    if (c->waiters > 0) {
        ReleaseSemaphore(c->sema, c->waiters, NULL);
        c->waiters = 0;
    }
    LeaveCriticalSection(&c->lock);
}

BOOL WINAPI w9x_SleepConditionVariableCS(PCONDITION_VARIABLE v, PCRITICAL_SECTION cs, DWORD ms)
{
    return cv_wait(v, cs, ms);
}

BOOL WINAPI w9x_SleepConditionVariableSRW(PCONDITION_VARIABLE v, PSRWLOCK l, DWORD ms, ULONG flags)
{
    (void)flags;                  /* shared and exclusive are the same lock here */
    return cv_wait(v, srw_cs(l), ms);
}

/* ---- one-time initialization (synchronous mode only) ---- */

#define IO_NEW 0
#define IO_BUSY 1
#define IO_DONE 2

BOOL WINAPI w9x_InitOnceExecuteOnce(PINIT_ONCE once, PINIT_ONCE_FN fn, PVOID param, LPVOID *ctx)
{
    LONG *st = (LONG *)&once->Ptr;
    for (;;) {
        LONG s = InterlockedCompareExchange(st, IO_BUSY, IO_NEW);
        if (s == IO_DONE)
            return TRUE;
        if (s == IO_NEW)
            break;
        Sleep(1);                 /* another thread is running fn */
    }
    if (!fn(once, param, ctx)) {
        InterlockedExchange(st, IO_NEW);
        return FALSE;
    }
    InterlockedExchange(st, IO_DONE);
    return TRUE;
}

BOOL WINAPI w9x_InitOnceBeginInitialize(LPINIT_ONCE once, DWORD flags, PBOOL pending, LPVOID *ctx)
{
    LONG *st = (LONG *)&once->Ptr;
    if (ctx)
        *ctx = NULL;
    if (flags & INIT_ONCE_ASYNC) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    for (;;) {
        LONG s = InterlockedCompareExchange(st, IO_BUSY, IO_NEW);
        if (s == IO_DONE) { *pending = FALSE; return TRUE; }
        if (s == IO_NEW) {
            if (flags & INIT_ONCE_CHECK_ONLY) {
                InterlockedExchange(st, IO_NEW);
                SetLastError(ERROR_GEN_FAILURE);
                return FALSE;
            }
            *pending = TRUE;
            return TRUE;
        }
        if (flags & INIT_ONCE_CHECK_ONLY) {
            SetLastError(ERROR_GEN_FAILURE);
            return FALSE;
        }
        Sleep(1);
    }
}

BOOL WINAPI w9x_InitOnceComplete(LPINIT_ONCE once, DWORD flags, LPVOID ctx)
{
    (void)ctx;
    InterlockedExchange((LONG *)&once->Ptr, (flags & INIT_ONCE_INIT_FAILED) ? IO_NEW : IO_DONE);
    return TRUE;
}

/* ---- releasing the lazily attached objects ----
   SRW locks and condition variables have no destroy call, so the objects
   above were never freed. On 9x a CRITICAL_SECTION also allocates an object
   in the shared system arena, so a program that creates and drops many
   locks (FFmpeg and dav1d do, per decoder) leaks system memory across the
   whole boot. pthread_mutex_destroy/pthread_cond_destroy in Dusk's FFmpeg
   and dav1d call these. They do nothing on NT, where the real APIs are used
   and the pointer holds lock state, not one of our objects.
   Only call them on an unlocked lock / a condition variable with no waiters. */
void WINAPI w9xcompat_srw_free(PSRWLOCK l)
{
    void *p;
    if (!l || !w9xu_is9x())
        return;
    p = InterlockedExchangePointer(&l->Ptr, NULL);
    if (p)
        cs_drop(p);
}

void WINAPI w9xcompat_cv_free(PCONDITION_VARIABLE v)
{
    void *p;
    if (!v || !w9xu_is9x())
        return;
    p = InterlockedExchangePointer(&v->Ptr, NULL);
    if (p)
        cv_drop(p);
}
