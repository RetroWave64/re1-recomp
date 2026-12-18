/* re1_task.c - the game's task switcher, as host coroutines.
 *
 * Resident Evil (1996 PC) runs its game logic as a few cooperative tasks, the way the
 * PlayStation original does. Each has its own 256 KB guest stack, and four small routines
 * switch between them by loading esp and returning on the other stack:
 *
 *   0x47575C start   (scheduler) pushad/pushfd, esp -> [0xD91A8C], esp = task's, jmp task's pc
 *   0x47579C resume  (scheduler) the same, but `ret` into the task where it yielded
 *   0x47577C yield   (task)      pushad/pushfd, esp -> task's slot, esp = [0xD91A8C], ret
 *   0x4757A8 exit    (task)      esp = [0xD91A8C], ret: back to the scheduler, for good
 *
 *   0xD91A7C the running task's index; 0xD91A70 + 4i its saved esp; 0xD91A80 + 4i its pc
 *
 * Lifted to C, a `ret` returns from the C function whatever esp says, so the switch has to
 * happen on the host too: every task runs on a host stack of its own, and the routines swap
 * host stacks (re1_ctx_swap) as the game swaps guest ones. Everything stays on the game's one
 * host thread, so win32hle's machine lock and per-thread state never see a difference.
 *
 * tools/lift.py renames the lifted versions (sub_XXXXXXXX_lifted); these take their names,
 * so the direct calls, the jumps (dispatched by address) and the dispatch table all land here.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "recomp_types.h"

#if !defined(__aarch64__)
#error "re1_task.c: the stack switch is written for arm64 (add one for this host)"
#endif

#define TASK_IDX   0xD91A7Cu
#define TASK_SP    0xD91A70u
#define TASK_PC    0xD91A80u
#define SCHED_SP   0xD91A8Cu
#define MAX_TASKS  32
#define HOST_STACK (64u << 20)  /* lifted code nests deeply; pages are only used as touched */

/* void re1_ctx_swap(void **save, void *load): save the callee-saved registers on this stack
 * and its sp in *save, then switch to load and return into what was saved there. */
void re1_ctx_swap(void **save, void *load);
void re1_ctx_entry(void);
__asm__(
    ".text\n"
    ".globl re1_ctx_swap\n"
    ".type re1_ctx_swap, %function\n"
    "re1_ctx_swap:\n"
    "    sub sp, sp, #160\n"
    "    stp x19, x20, [sp, #0]\n"
    "    stp x21, x22, [sp, #16]\n"
    "    stp x23, x24, [sp, #32]\n"
    "    stp x25, x26, [sp, #48]\n"
    "    stp x27, x28, [sp, #64]\n"
    "    stp x29, x30, [sp, #80]\n"
    "    stp d8, d9, [sp, #96]\n"
    "    stp d10, d11, [sp, #112]\n"
    "    stp d12, d13, [sp, #128]\n"
    "    stp d14, d15, [sp, #144]\n"
    "    mov x2, sp\n"
    "    str x2, [x0]\n"
    "    mov sp, x1\n"
    "    ldp x19, x20, [sp, #0]\n"
    "    ldp x21, x22, [sp, #16]\n"
    "    ldp x23, x24, [sp, #32]\n"
    "    ldp x25, x26, [sp, #48]\n"
    "    ldp x27, x28, [sp, #64]\n"
    "    ldp x29, x30, [sp, #80]\n"
    "    ldp d8, d9, [sp, #96]\n"
    "    ldp d10, d11, [sp, #112]\n"
    "    ldp d12, d13, [sp, #128]\n"
    "    ldp d14, d15, [sp, #144]\n"
    "    add sp, sp, #160\n"
    "    ret\n"
    ".size re1_ctx_swap, . - re1_ctx_swap\n"
    /* a new task's first switch returns here, with its index in x19 */
    ".globl re1_ctx_entry\n"
    ".type re1_ctx_entry, %function\n"
    "re1_ctx_entry:\n"
    "    mov x29, #0\n"
    "    mov x0, x19\n"
    "    bl re1_task_main\n"
    "    brk #0\n"
    ".size re1_ctx_entry, . - re1_ctx_entry\n");

enum { T_NONE, T_RUNNING, T_SUSPENDED, T_DEAD };
typedef struct { uint32_t eax, ecx, edx, ebx, esp, ebp, esi, edi, func; } regs_t;
static struct {
    uint8_t *stack;
    void *sp;           /* host sp while switched out */
    int state;
    unsigned starts;
} g_task[MAX_TASKS];
static void *g_sched_sp;
static int g_running = -1;   /* the task on the host stack now, -1 the scheduler */
static int g_trace = -1;

static void save(regs_t *r) {
    *r = (regs_t){ g_eax, g_ecx, g_edx, g_ebx, g_esp, g_ebp, g_esi, g_edi, g_cur_func };
}
/* popfd/popad, then the routine's `ret` takes the return address off */
static void restore(const regs_t *r) {
    g_eax = r->eax, g_ecx = r->ecx, g_edx = r->edx, g_ebx = r->ebx, g_ebp = r->ebp;
    g_esi = r->esi, g_edi = r->edi, g_cur_func = r->func;
    g_esp = r->esp + 4;
}
static int tracing(void) {
    if (g_trace < 0) { const char *e = getenv("RE1_TASKTRACE"); g_trace = e && *e && *e != '0'; }
    return g_trace;
}

void re1_task_main(uint64_t i) {
    uint32_t pc = MEM32(TASK_PC + 4 * (uint32_t)i);
    recomp_func_t f = recomp_resolve(pc);
    if (tracing()) fprintf(stderr, "[task] %d starts at %06X\n", (int)i, pc);
    if (f) f();
    else fprintf(stderr, "[task] %d: no lifted code at %06X\n", (int)i, pc);
    /* a task ends by jumping to exit; one that returned had nowhere to go on the PC either */
    fprintf(stderr, "[task] %d returned from %06X: ended\n", (int)i, pc);
    g_task[i].state = T_DEAD;
    g_running = -1;
    re1_ctx_swap(&g_task[i].sp, g_sched_sp);
    __builtin_trap();
}

/* Switch the host to task i until it yields or ends. */
static void run(int i) {
    g_running = i;
    g_task[i].state = T_RUNNING;
    re1_ctx_swap(&g_sched_sp, g_task[i].sp);
    g_running = -1;
}

static int index_now(void) {
    uint32_t i = MEM32(TASK_IDX);
    if (i >= MAX_TASKS) { fprintf(stderr, "[task] index %u is past the %d this host keeps\n", i, MAX_TASKS); return -1; }
    return (int)i;
}

/* 0x47575C: start task [0xD91A7C] at its pc, on its stack */
void sub_0047575C(void) {
    regs_t s;
    save(&s);
    int i = index_now();
    if (i < 0 || g_running >= 0) {
        fprintf(stderr, "[task] start of %d from task %d: not done\n", i, g_running);
        restore(&s);
        return;
    }
    MEM32(SCHED_SP) = s.esp - 40;   /* where pushad, pushfd and the call left it */
    if (!g_task[i].stack) {
        void *m = mmap(NULL, HOST_STACK, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if (m == MAP_FAILED) { fprintf(stderr, "[task] no host stack for %d\n", i); restore(&s); return; }
        mprotect(m, 65536, PROT_NONE);   /* a guard at the bottom */
        g_task[i].stack = m;
    }
    /* a frame re1_ctx_swap will "return" through: x19 = i, x30 = re1_ctx_entry */
    uint64_t *f = (uint64_t *)(g_task[i].stack + HOST_STACK - 256);
    memset(f, 0, 160);
    f[0] = (uint64_t)i;
    f[11] = (uint64_t)(uintptr_t)re1_ctx_entry;
    g_task[i].sp = f;
    g_task[i].starts++;
    if (tracing()) fprintf(stderr, "[task] start %d (start %u) esp %08X\n", i, g_task[i].starts, MEM32(TASK_SP + 4 * i));
    g_esp = MEM32(TASK_SP + 4 * i);
    run(i);
    restore(&s);
}

/* 0x47579C: resume task [0xD91A7C] where it yielded */
void sub_0047579C(void) {
    regs_t s;
    save(&s);
    int i = index_now();
    if (i < 0 || g_running >= 0 || g_task[i].state != T_SUSPENDED) {
        fprintf(stderr, "[task] resume of %d (state %d) from %d: not done\n", i, i < 0 ? -1 : g_task[i].state, g_running);
        restore(&s);
        return;
    }
    MEM32(SCHED_SP) = s.esp - 40;
    run(i);
    restore(&s);
}

/* 0x47577C: the running task gives the scheduler its turn */
void sub_0047577C(void) {
    int i = g_running;
    regs_t r;
    save(&r);
    if (i < 0) {
        fprintf(stderr, "[task] yield outside a task\n");
        restore(&r);
        return;
    }
    if (tracing()) fprintf(stderr, "[task] %d yields, esp %08X ebp %08X\n", i, r.esp, r.ebp);
    MEM32(TASK_SP + 4 * MEM32(TASK_IDX)) = r.esp - 40;
    g_task[i].state = T_SUSPENDED;
    re1_ctx_swap(&g_task[i].sp, g_sched_sp);
    /* resumed: the scheduler set g_running */
    restore(&r);
}

/* 0x4757A8: the running task ends (the scheduler has set its state) */
void sub_004757A8(void) {
    int i = g_running;
    if (i < 0) {
        fprintf(stderr, "[task] exit outside a task\n");
        g_esp += 4;
        return;
    }
    if (tracing()) fprintf(stderr, "[task] %d ends\n", i);
    g_task[i].state = T_DEAD;
    re1_ctx_swap(&g_task[i].sp, g_sched_sp);
    __builtin_trap();   /* never resumed: start makes a fresh frame */
}
