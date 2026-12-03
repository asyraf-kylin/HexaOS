/* task.c - manajemen thread dan scheduler preemptive (Round Robin).
   1. Timer berdetak 100x/detik (IRQ0) dan memanggil task_tick().
   2. Tiap `quantum_ticks` tick, task_tick() memanggil schedule().
   3. schedule() memilih thread READY berikutnya (melingkar) lalu
      switch_context() berpindah stack/register.
   Thread 0 ("shell") = eksekusi kernel_main/CLI yang sudah berjalan. */

/* =====================================================================
 * PENANDA DEMO BAB III - PDF poin 2 (thread) dan poin 3 (preemptive RR)
 * ---------------------------------------------------------------------
 * RANTAI PREEMPTION YANG BENAR-BENAR JALAN (bukan simulasi teks):
 *   drivers/timer.c : PIT 1193182/100 -> IRQ0 tiap 10 ms -> timer_irq()
 *   task.c          : task_tick() -> ++slice >= quantum_ticks -> schedule()
 *   task.c          : pick_next() memilih READY berikutnya secara melingkar
 *   arch/switch.asm : switch_context() menukar ESP + register callee-saved
 *   arch/isr.asm    : `iret` di akhir isr_common memulihkan EIP thread baru
 *
 * KENAPA RR "TIDAK KELIHAT" SAAT MAIN BIASA:
 *   - Shell menghabiskan waktu di kgetc() (polling keyboard), jadi tidak ada
 *     output baru walaupun CPU sedang bergiliran.
 *   - Thread `summary` sengaja SILENT: hanya menulis ring buffer (svc.c).
 *   Cara melihatnya: `login` lalu Tab (HUD CPU/SW), `sysinfo` dua kali,
 *   atau `diag preempt` (A/B bergantian).
 *
 * [UBAH] Kuantum sekarang bisa diganti saat runtime: `setquantum 2` (admin).
 *         Konstanta TASK_QUANTUM_DEFAULT hanya dipakai saat boot.
 * [JANGAN] ubah switch.asm, isr.asm, atau timer_init() di task_init().
 * [JANGAN] hapus timer_init(): tanpa IRQ0 tidak ada preemption sama sekali.
 * [UBAH] test_threads()/test_preempt() di bawah dipanggil `diag threads` /
 *        `diag preempt`; hapus saja jika diag tidak dipakai (svc.h dan
 *        cmd_diag.c harus ikut disesuaikan).
 * ===================================================================== */
#include "kernel.h"
#include "task.h"
#include "cli.h"
#include "svc.h"

static task_t   tasks[TASK_MAX];
static uint8_t  stacks[TASK_MAX][TASK_STACK_SIZE] __attribute__((aligned(16)));
static task_t*  current = NULL;
static task_t*  idle    = NULL;
static uint32_t slice   = 0;
static int      quantum_ticks = TASK_QUANTUM_DEFAULT;  /* diubah setquantum() */

const char* task_state_name(task_state_t s) {
    switch (s) {
    case TASK_NEW:        return "NEW";
    case TASK_READY:      return "READY";
    case TASK_RUNNING:    return "RUNNING";
    case TASK_WAITING:    return "WAITING";
    case TASK_TERMINATED: return "TERMINATED";
    default:              return "-";
    }
}

task_t* task_current(void) { return current; }

/* Kuantum Round Robin bisa diubah admin tanpa rebuild kernel. */
int task_get_quantum(void) { return quantum_ticks; }

int task_set_quantum(int ticks) {
    if (ticks < TASK_QUANTUM_MIN || ticks > TASK_QUANTUM_MAX) return -1;
    uint32_t f = irq_save();
    quantum_ticks = ticks;
    slice = 0;              /* kuantum baru berlaku mulai tick berikutnya */
    irq_restore(f);
    return 0;
}

/* ---------- scheduler ---------- */

/* Round Robin: cari thread READY mulai dari slot setelah thread sekarang.
   Kalau tidak ada, jalankan idle (hanya hlt). */
/* [DEMO-RR] Ini "melingkar" yang dimaksud PDF: start = slot thread sekarang,
   lalu +1, +2, ... modulo TASK_MAX. Thread baru (NEW) belum bisa dipilih
   sebelum task_start(); thread WAITING/TERMINATED dilewati otomatis. */
static task_t* pick_next(void) {
    int start = (int)(current - tasks);
    for (int i = 1; i <= TASK_MAX; i++) {
        task_t* t = &tasks[(start + i) % TASK_MAX];
        if (t != idle && t->state == TASK_READY) return t;
    }
    return idle;
}

/* HARUS dipanggil dengan interrupt mati. */
/* [DEMO-RR] `switches++` di bawah adalah angka SWITCH yang ditampilkan
   sysinfo (SWITCH) / HUD (SW). Bila angka summary bertambah, berarti
   context switch nyata. */
static void schedule(void) {
    task_t* prev = current;
    slice = 0;                  /* tiap pergantian mulai dari kuantum penuh */
    if (prev->state == TASK_RUNNING) prev->state = TASK_READY;

    task_t* next = pick_next();
    next->state = TASK_RUNNING;
    if (next == prev) return;

    current = next;
    next->switches++;
    switch_context(&prev->esp, next->esp);
}

/* Dipanggil dari handler IRQ0 tiap tick (interrupt sedang mati). */
void task_tick(void) {
    uint32_t now = timer_ticks();
    current->cpu_ticks++;

    for (int i = 0; i < TASK_MAX; i++) {          /* bangunkan yang tidurnya selesai */
        task_t* t = &tasks[i];
        if (t->state == TASK_WAITING && t->wake_tick &&
            (int32_t)(now - t->wake_tick) >= 0) {
            t->wake_tick = 0;
            t->state = TASK_READY;
        }
    }

    /* HUD root di-update 20x/detik (50 ms), termasuk saat shell jalankan program. */
    if ((now % 5) == 0) cli_hud_refresh();   /* [DEMO-RR] HUD = bukti visual langsung */

    /* [DEMO-RR] Titik preemption: default 5 tick x 10 ms = 50 ms.
       [UBAH] `setquantum <tick>` (admin) mengubah quantum_ticks saat runtime.
       Baris `current->cpu_ticks++` di atas mengisi kolom CPU(tick) sysinfo. */
    if (current == idle || ++slice >= (uint32_t)quantum_ticks) {  /* kuantum habis */
        slice = 0;
        schedule();
    }
}

/* ---------- siklus hidup thread ---------- */

/* Thread baru pertama kali jalan lewat sini (hasil "ret" di switch_context). */
static void task_trampoline(void) {
    __asm__ volatile("sti");   /* datang dari dalam handler interrupt: aktifkan lagi */
    current->entry(current->arg);
    task_exit();
}

task_t* task_create(const char* name, task_entry_t entry, void* arg) {
    uint32_t f = irq_save();

    int slot = -1;
    for (int i = 0; i < TASK_MAX && slot < 0; i++)
        if (tasks[i].state == TASK_UNUSED) slot = i;
    for (int i = 0; i < TASK_MAX && slot < 0; i++)      /* pakai ulang yang sudah selesai */
        if (tasks[i].state == TASK_TERMINATED) slot = i;
    if (slot < 0) { irq_restore(f); return NULL; }

    task_t* t = &tasks[slot];
    memset(t, 0, sizeof(*t));
    t->id = (uint32_t)slot;                 /* ID = nomor slot, dipakai ulang bersama slotnya */
    for (int i = 0; i < TASK_NAME_LEN - 1 && name[i]; i++) t->name[i] = name[i];
    t->stack = stacks[slot];
    t->entry = entry;
    t->arg   = arg;

    /* Stack awal supaya switch_context() "kembali" ke task_trampoline */
    uint32_t* sp = (uint32_t*)(t->stack + TASK_STACK_SIZE);
    *--sp = 0;                              /* alamat kembali palsu */
    *--sp = (uint32_t)task_trampoline;      /* "ret" melompat ke sini */
    *--sp = 0;                              /* ebp */
    *--sp = 0;                              /* ebx */
    *--sp = 0;                              /* esi */
    *--sp = 0;                              /* edi */
    t->esp = (uint32_t)sp;

    t->state = TASK_NEW;
    irq_restore(f);
    return t;
}

void task_start(task_t* t) {
    uint32_t f = irq_save();
    if (t && t->state == TASK_NEW) t->state = TASK_READY;
    irq_restore(f);
}

task_t* task_spawn(const char* name, task_entry_t entry, void* arg) {
    task_t* t = task_create(name, entry, arg);
    if (t) task_start(t);
    return t;
}

void task_yield(void) {
    uint32_t f = irq_save();
    slice = 0;
    schedule();
    irq_restore(f);
}

void task_sleep(uint32_t ms) {
    uint32_t ticks = (ms * TIMER_HZ + 999) / 1000;
    if (ticks == 0) ticks = 1;
    uint32_t f = irq_save();
    current->wake_tick = timer_ticks() + ticks;
    current->state = TASK_WAITING;
    schedule();
    irq_restore(f);
}

void task_block(void) {
    uint32_t f = irq_save();
    current->wake_tick = 0;
    current->state = TASK_WAITING;
    schedule();
    irq_restore(f);
}

void task_wake(task_t* t) {
    uint32_t f = irq_save();
    if (t && t->state == TASK_WAITING) {
        t->wake_tick = 0;
        t->state = TASK_READY;
    }
    irq_restore(f);
}

void task_exit(void) {
    (void)irq_save();                       /* tidak dipulihkan: thread berakhir */
    current->state = TASK_TERMINATED;
    schedule();
    for (;;) __asm__ volatile("hlt");
}

/* Hentikan paksa thread lain (dipakai saat Ctrl+C). Shell dan idle tidak boleh
   dimatikan. Thread yang dimatikan tidak pernah dijadwalkan lagi; slotnya
   bisa dipakai ulang oleh task_create(). */
void task_kill(task_t* t) {
    if (!t || t == &tasks[0] || t == idle) return;
    if (t == current) { task_exit(); return; }
    uint32_t f = irq_save();
    if (t->state != TASK_UNUSED && t->state != TASK_TERMINATED) {
        t->wake_tick = 0;
        t->state = TASK_TERMINATED;
    }
    irq_restore(f);
}

/* ---------- tampilan & demo ---------- */

static void pad(const char* s, int width) {
    int n = 0;
    while (s[n]) { kputc(s[n]); n++; }
    for (; n < width; n++) kputc(' ');
}

void task_dump(void) {
    uint32_t f = irq_save();    /* tabel tidak tersela teks thread lain */
    kprintf("ID  NAMA        STATUS      CPU(tick)  SWITCH\n");
    for (int i = 0; i < TASK_MAX; i++) {
        task_t* t = &tasks[i];
        if (t->state == TASK_UNUSED) continue;
        kprintf("%2u  ", t->id);
        pad(t->name, 10);
        kputs("  ");
        pad(task_state_name(t->state), 10);
        kprintf("  %8u  %7u\n", t->cpu_ticks, t->switches);
    }
    irq_restore(f);
}

int task_get_info(int idx, uint32_t* id, char* name, int max_name, task_state_t* state, uint32_t* cpu_ticks, uint32_t* switches) {
    if (idx < 0 || idx >= TASK_MAX) return 0;
    uint32_t f = irq_save();
    task_t* t = &tasks[idx];
    if (t->state == TASK_UNUSED) {
        irq_restore(f);
        return 0;
    }
    if (id) *id = t->id;
    if (name && max_name > 0) {
        int i = 0;
        while (t->name[i] && i < max_name - 1) {
            name[i] = t->name[i];
            i++;
        }
        name[i] = '\0';
    }
    if (state) *state = t->state;
    if (cpu_ticks) *cpu_ticks = t->cpu_ticks;
    if (switches) *switches = t->switches;
    irq_restore(f);
    return 1;
}

static void idle_entry(void* arg) {
    for (;;) __asm__ volatile("hlt");
}

/* Dua thread dengan tugas BERBEDA, supaya perubahan statusnya terlihat. */
/* Cetak status, CPU, dan switch thread ini dalam satu baris utuh */
static void cetak_status(const char* pesan) {
    uint32_t f = irq_save();            /* tidak bisa disela thread lain */
    task_t* t = task_current();
    kprintf("[%s] %s cpu=%u sw=%u %s\n",
            t->name, task_state_name(t->state),
            t->cpu_ticks, t->switches, pesan);
    irq_restore(f);
}

static void thread_counter(void* arg) {
    static const char* const hitung[] = { "hitung 1/3", "hitung 2/3", "hitung 3/3" };
    for (int i = 0; i < 3; i++) {
        cetak_status(hitung[i]);
        task_sleep(200);
    }
    cetak_status("selesai");
}

static void thread_greeter(void* arg) {
    static const char* const pesan[] = { "halo", "bekerja", "sampai jumpa" };
    for (int i = 0; i < 3; i++) {
        cetak_status(pesan[i]);
        task_sleep(300);
    }
    cetak_status("selesai");
}

/* Tidur di shell, tapi memeriksa Ctrl+C tiap 10 ms. Return 1 kalau diinterupsi. */
static int sleep_interruptible(uint32_t ms) {
    uint32_t end = timer_ticks() + (ms * TIMER_HZ + 999) / 1000;
    while ((int32_t)(timer_ticks() - end) < 0) {
        if (kinterrupted()) return 1;
        task_sleep(10);
    }
    return 0;
}

/* Buang thread TERMINATED sisa demo sebelumnya supaya tabel demo bersih.
   Aman: thread TERMINATED sudah pindah dari stack-nya dan tidak dijadwalkan lagi.
   Dipakai tiap demo (threads/preempt/deadlock/race/protect) agar HUD hanya
   menampilkan thread dari demo yang terakhir dijalankan. */
void task_reap_terminated(void) {
    uint32_t f = irq_save();
    for (int i = 0; i < TASK_MAX; i++)
        if (tasks[i].state == TASK_TERMINATED) tasks[i].state = TASK_UNUSED;
    irq_restore(f);
}

/* Ctrl+C saat demo*/
static void demo_abort(task_t* a, task_t* b) {
    task_kill(a);
    task_kill(b);
    kputs("\n^C\n");                        /* newline: prompt berikutnya di baris baru */
}

/* [DEMO-POIN2] Dipanggil `diag threads`: dua thread counter/greeter,
   snapshot NEW -> READY/RUNNING -> WAITING (task_sleep) -> TERMINATED.
   Bisa dihapus kalau diag tidak dipakai, tapi PDF poin 2 butuh bukti status. */
void test_threads(void) {
    task_reap_terminated();
    task_t* a = task_create("counter", thread_counter, NULL);
    task_t* b = task_create("greeter", thread_greeter, NULL);
    if (!a || !b) {
        if (a) a->state = TASK_TERMINATED;
        if (b) b->state = TASK_TERMINATED;
        kprintf("gagal membuat thread: slot penuh\n");
        return;
    }

    kprintf("\n[1] Baru dibuat -> status NEW:\n");
    task_dump();

    uint32_t f = irq_save();
    task_start(a);
    task_start(b);
    kprintf("\n[2] Sudah di-start -> status READY:\n");
    task_dump();
    irq_restore(f);

    kprintf("\n[3] Snapshot tiap 250 ms (Ctrl+C = batal):\n");
    for (int i = 1; i <= 4; i++) {
        if (sleep_interruptible(250)) { demo_abort(a, b); return; }
        kprintf("-- snapshot %d --\n", i);
        task_dump();
    }

    if (sleep_interruptible(600)) { demo_abort(a, b); return; }
    kprintf("\n[4] Akhir -> counter/greeter TERMINATED:\n");
    task_dump();
}

/* Bukti preemption: dua thread loop TANPA yield, switch tetap bergantian. */
#define SPIN_TICKS 60
static volatile int spin_huruf[2];          /* jumlah huruf A dan B */

static void spinner(void* arg) {
    char c = (char)(uint32_t)arg;
    volatile uint32_t* cpu = &task_current()->cpu_ticks;
    uint32_t last = (uint32_t)-1;
    int n = 0;
    while (n < SPIN_TICKS) {                /* 1 huruf per tick CPU milik thread ini */
        uint32_t now = *cpu;
        if (now != last) { last = now; kputc(c); n++; spin_huruf[c - 'A'] = n; }
    }
}

/* [DEMO-POIN3] Dipanggil `diag preempt`: spinner A/B TANPA task_yield(),
   tapi tetap bergantian karena IRQ0 memanggil schedule() tiap quantum_ticks.
   Ini bukti paling jelas kalau RR itu preemptive, bukan simulasi printf. */
void test_preempt(void) {
    task_reap_terminated();
    kprintf("Dua thread loop tanpa yield, 1 huruf = 1 tick CPU (Ctrl+C = batal):\n");
    spin_huruf[0] = spin_huruf[1] = 0;      /* reset tiap run */
    uint32_t f = irq_save();    /* A dan B siap bersamaan, A duluan */
    slice = 0;                  /* kuantum penuh sejak tick pertama, grup awal = 5 */
    task_t* a = task_spawn("spin-A", spinner, (void*)'A');
    task_t* b = task_spawn("spin-B", spinner, (void*)'B');
    irq_restore(f);
    if (!a || !b) {
        task_kill(a); task_kill(b);
        kprintf("gagal membuat thread: slot penuh\n");
        return;
    }
    /* Kalau Tab aktif, panel langsung menampilkan spin-A/spin-B di awal demo,
       tidak menunggu refresh 50 ms pertama dari IRQ0. */
    cli_hud_refresh();
    while (a->state != TASK_TERMINATED || b->state != TASK_TERMINATED) {
        if (sleep_interruptible(50)) { demo_abort(a, b); return; }
    }
    kputc('\n');
    kprintf("huruf A=%d, B=%d\n", spin_huruf[0], spin_huruf[1]);
    kprintf("switch A=%u, B=%u (ganti tiap %d tick = %d ms)\n",
            a->switches, b->switches,
            task_get_quantum(), task_get_quantum() * 1000 / TIMER_HZ);
}

/* ---------- init ---------- */

void task_init(void) {
    memset(tasks, 0, sizeof(tasks));

    /* Thread 0 = eksekusi yang sedang berjalan (kernel_main -> CLI) */
    task_t* shell = &tasks[0];
    shell->id    = 0;
    shell->name[0] = 's'; shell->name[1] = 'h'; shell->name[2] = 'e';
    shell->name[3] = 'l'; shell->name[4] = 'l';
    shell->state = TASK_RUNNING;
    shell->switches = 1;
    current = shell;

    idle = task_spawn("idle", idle_entry, NULL);

    /* [DEMO-RR][JANGAN DIHAPUS] Pasang PIT -> IRQ0 -> task_tick().
       Kalau baris ini hilang, kuantum tidak pernah habis dan RR mati. */
    timer_init(TIMER_HZ, task_tick);

    kprintf("[ OK ] Scheduler Round Robin, kuantum %d ms\n",
            task_get_quantum() * 1000 / TIMER_HZ);
}