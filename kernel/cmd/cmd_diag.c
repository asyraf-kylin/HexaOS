#include "cli.h"
#include "kernel.h"
#include "svc.h"

typedef struct { const char* name; const char* desc; void (*fn)(void); } diag_entry_t;

static const diag_entry_t diag_table[] = {
    { "threads",  "siklus status thread NEW/READY/RUNNING/WAITING/TERMINATED", test_threads  },
    { "preempt",  "bukti preemption Round Robin (tanpa yield)",                test_preempt  },
    { "race",     "race condition: shared counter tanpa vs dengan mutex",     test_race     },
    { "deadlock", "deadlock 2 mutex + solusi lock ordering",                  test_deadlock },
    { "protect",  "pengujian proteksi user/kernel dan mode root",              test_protect  },
};
#define DIAG_COUNT ((int)(sizeof(diag_table) / sizeof(diag_table[0])))

static void diag_usage(void) {
    kprintf("Penggunaan: diag <nama>\n");
    for (int i = 0; i < DIAG_COUNT; i++) {
        kputs("  "); kputs_pad(diag_table[i].name, 10); kprintf("%s\n", diag_table[i].desc);
    }
}

static void cmd_diag(int argc, char** argv) {
    if (argc < 2) { diag_usage(); return; }
    for (int i = 0; i < DIAG_COUNT; i++)
        if (kstrcmp(argv[1], diag_table[i].name) == 0) { diag_table[i].fn(); return; }
    kprintf("diag: uji '%s' tidak dikenal.\n", argv[1]);
    diag_usage();
}

/* Perintah mandiri */
static void cmd_race(int argc, char** argv)     { test_race(); }
static void cmd_deadlock(int argc, char** argv) { test_deadlock(); }

void cmd_diag_init(void) {
    cli_register_root("diag",     "jalankan uji kernel: diag <nama>", cmd_diag, 1);
    cli_register_root("race",     "demo race condition",              cmd_race, 0);
    cli_register_root("deadlock", "demo deadlock dan solusinya",      cmd_deadlock, 0);
}