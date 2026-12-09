# Catatan Belajar & Presentasi HexaOS
**Fokus Materi:** Booting & Kernel, CLI, Threads, Penjadwalan CPU (Preemptive Round Robin), dan Arsitektur OS  
**Referensi Tugas:** `TUGAS BESAR MINI OS.pdf` & repositori `HexaOS` (v3.0FX)

---

## 1. Gambaran Umum & Arsitektur HexaOS

**HexaOS (v3.0FX)** adalah mini operating system (kernel) **32-bit** (*freestanding*, x86/i686) yang ditulis dengan **C** dan **Assembly (NASM)**, dijalankan di emulator **QEMU** (`qemu-system-i386`). Tema aplikasinya adalah **papan tugas bersama (*task board kiosk*)** dengan dua peran:
- **Guest** (`kiosk@hexa>`): dapat melihat dan menambah/menyelesaikan tugas.
- **Admin** (`admin@hexa>`): dapat mengubah, menghapus, memantau thread, dan menjalankan diagnostik kernel.

### Lapisan Arsitektur HexaOS
1. **Boot & Linker (`boot/`)**:
   - `boot/boot.asm`: Titik masuk kernel (`_start`) dengan header **Multiboot**.
   - `boot/linker.ld`: Mengatur tata letak memori kernel agar dimuat mulai alamat fisik **`1 MB`**.
2. **Arsitektur CPU (`arch/`)**:
   - `arch/gdt.c`: **GDT (Global Descriptor Table)** berisi 6 entri: Null, Kernel Code (`0x08`, Ring 0), Kernel Data (`0x10`, Ring 0), User Code (`0x18`, Ring 3), User Data (`0x20`, Ring 3), dan TSS (`0x28`).
   - `arch/idt.c` & `arch/isr.asm`: **IDT (Interrupt Descriptor Table)** berisi 256 entri: vektor `0–31` untuk *CPU exception*, vektor `32–47` untuk *IRQ hardware* setelah **PIC 8259** di-*remap*.
   - `arch/switch.asm`: Melakukan *context switch* tingkat rendah (menukar stack & register).
3. **Driver Perangkat (`drivers/`)**:
   - VGA text mode `80x25`, Serial COM1 `115200` baud, Keyboard PS/2, Mouse, dan **PIT Timer** (`drivers/timer.c`).
4. **Inti Kernel (`kernel/src/`)**:
   - Manajemen memori (`memory.c`), VFS RAMDisk (`vfs.c`), Thread & Scheduler (`task.c`), Layanan latar belakang (`svc.c`), Sinkronisasi (`mutex.c`), Proteksi (`protect.c`), dan CLI (`cli.c`).
5. **Perintah CLI (`kernel/cmd/`)**:
   - `cmd_info.c`, `cmd_todo.c`, `cmd_system.c`, `cmd_diag.c`.

---

## 2. Booting & Inisialisasi Kernel

### Alur Kerja Booting
1. **Bootloader (QEMU `-kernel` / GRUB)** membaca header **Multiboot** (`MAGIC = 0x1BADB002`) di awal biner kernel, memuat kernel ke RAM di `1 MB`, dan melompat ke `_start` dalam *32-bit protected mode*.
2. Di **`_start`** (`boot/boot.asm`):
   - `cli`: Mematikan *interrupt* sementara karena IDT belum siap (mencegah *triple fault*).
   - `mov esp, stack_top`: Menyiapkan *kernel stack* sebesar **16 KB (`16384` byte)**.
   - `push ebx` & `push eax`: Mengirim alamat info Multiboot dan *magic* (`0x2BADB002`) ke fungsi C.
   - `call kernel_main`: Masuk ke kernel C.
3. Di **`kernel_main()`** (`kernel/src/main.c`):
   - **I/O & CPU:** `vga_init()` -> `serial_init()` -> `gdt_init()` -> `idt_init()` -> `keyboard_init()` -> `print_logo_ascii()`.
   - **Subsistem Kernel:** `memory_init()` -> `vfs_init()` -> `todo_init()` -> `task_init()` (pasang scheduler RR & timer IRQ0) -> `protect_init()`.
   - **Aktivasi:** `interrupts_enable()` (`sti`), `summary_start()` (jalankan thread latar belakang ke-2), `cli_init()` (daftarkan perintah CLI), tampilkan logo Unicode & daftar pembuat, lalu masuk ke `cli_run()`.

> **Jembatan Keledai Hafalan Booting:**  
> *Multiboot (`0x1BADB002`) -> `_start` (`cli`, stack 16 KB, `call kernel_main`) -> I/O & Arch (VGA, Serial, GDT, IDT, Keyboard, Logo) -> Subsistem (Memory, VFS, Todo, Task/RR, Protect) -> `sti` -> Thread `summary` -> `cli_run()`.*

---

## 3. Antarmuka CLI Kernel (`kernel/src/cli.c`)

- Kapasitas: maks `CLI_MAX_CMDS = 48` perintah, buffer input `128` karakter, maks `64` argumen.
- **Cara Kerja `cli_run()`:**
  1. Menampilkan prompt `kiosk@hexa>` (guest) atau `admin@hexa>` (admin).
  2. Membaca input lewat `read_line()`, lalu menyimpan ke *history* (`hist_add()`).
  3. Memecah string berdasarkan spasi lewat `parse()` menjadi `argc` dan `argv`.
  4. Mencocokkan `argv[0]` dengan tabel `cmds[]`.
  5. **Cek Hak Akses (satu pintu):** Jika `cmds[i].root_only && !shell_root`, eksekusi ditolak (`"Akses Ditolak: Hanya Admin..."`).
  6. Jika diizinkan, memanggil `cmds[i].fn(argc, argv)`.

### Daftar Perintah Penting
- **Guest (`kiosk@hexa>`):** `help`, `about`, `dev`, `add`, `list`, `done`, `undone`, `clear`, `login`, `logout`.
- **Admin (`admin@hexa>`, password default `root`):** `sysinfo`, `hud` (atau tekan `Tab`), `setquantum <tick>`, `diag threads`, `diag preempt`, `edit`, `del`, `purge`, `vfsdump`, `setheap`, `passwd`, `race`, `deadlock`, `reboot`, `shutdown`.

---

## 4. Pengelolaan Proses & Thread (`task.h` & `task.c`)

HexaOS mendukung maksimal **`TASK_MAX = 8`** slot thread dengan ukuran stack **`TASK_STACK_SIZE = 8192` byte (8 KB)** per thread.

### Struktur Data TCB (`task_t`)
- `id` & `name`: Nomor slot (`0..7`) dan nama thread.
- `state`: Status thread saat ini (`task_state_t`).
- `esp`: Nilai *Stack Pointer* terakhir saat thread sedang tidak berjalan.
- `stack`: Pointer ke dasar array stack 8 KB milik thread.
- `entry`: Pointer ke fungsi utama thread (`void (*entry)(void* arg)`).
- `arg`: Argumen/data (`void*`) yang dikirim ke fungsi `entry` (memungkinkan 1 fungsi dipakai beberapa thread dengan data berbeda, misal `spinner` dengan `'A'` dan `'B'`).
- `wake_tick`: Target tick waktu bangun jika thread tidur via `task_sleep()`. Bernilai `0` jika tidur tanpa batas waktu (`task_block()`).
- `cpu_ticks`: Total detak timer IRQ0 (`1 tick = 10 ms`) selama thread memegang CPU.
- `switches`: Total berapa kali thread mendapat giliran CPU lewat `schedule()`.

### Kenapa di TCB Tidak Ada Heap?
Karena semua thread di HexaOS adalah **kernel thread** yang berada dalam **satu ruang alamat memori yang sama**. Secara konsep OS, thread berbagi segmen kode, data global, dan **heap** bersama (`heap_memory` di `kernel/src/memory.c` lewat `kmalloc()`/`kfree()`). Yang wajib terpisah per thread hanyalah **stack** dan **register CPU** (`esp`).

### Siklus Hidup Thread (5 Status + `UNUSED`)
1. `TASK_NEW`: Baru dibuat oleh `task_create()`, stack awal disiapkan menuju `task_trampoline()`. Belum ikut antrean scheduler.
2. `TASK_READY`: Siap jalan, menunggu giliran dari scheduler.
3. `TASK_RUNNING`: Sedang menggunakan CPU.
4. `TASK_WAITING`: Tidur sementara (`task_sleep`) atau menunggu event/mutex (`task_block`).
5. `TASK_TERMINATED`: Selesai (`task_exit`) atau dihentikan paksa (`task_kill`). Slot dapat dipakai ulang.
*(Tambahan: `TASK_UNUSED` menandakan slot TCB kosong).*

### Daftar Lengkap Fungsi `task_*()`
- **Pembuatan & Jalankan:**
  - `task_create(name, entry, arg)`: Alokasi slot, inisialisasi TCB & stack awal palsu -> `TASK_NEW`.
  - `task_start(t)`: Ubah `TASK_NEW` -> `TASK_READY`.
  - `task_spawn(name, entry, arg)`: Gabungan `task_create()` + `task_start()`.
- **Siklus Hidup & Eksekusi:**
  - `task_yield()`: Menyerahkan sisa kuantum CPU secara sukarela (`RUNNING -> READY`, lalu `schedule()`).
  - `task_sleep(ms)`: Tidur selama `ms` milidetik (`RUNNING -> WAITING`, isi `wake_tick`), otomatis bangun saat waktunya tiba.
  - `task_block()`: Tidur tanpa batas waktu (`wake_tick = 0`, `RUNNING -> WAITING`), menunggu dibangunkan manual (dipakai mutex).
  - `task_wake(t)`: Membangunkan thread yang diblokir (`WAITING -> READY`).
  - `task_exit()`: Thread selesai sendiri (`RUNNING -> TERMINATED`), lalu `schedule()`.
  - `task_kill(t)`: Hentikan paksa thread lain (`TERMINATED`), misal saat `Ctrl+C`. Melindungi `shell` dan `idle`.
  - `task_reap_terminated()`: Ubah slot `TERMINATED` menjadi `TASK_UNUSED` agar tabel bersih.
- **Inisialisasi, Scheduler & Monitoring:**
  - `task_init()`: Daftarkan thread `0` (`shell`), spawn `idle`, dan pasang `task_tick` ke `timer_init(100, task_tick)`.
  - `task_current()`: Mengembalikan pointer `current`.
  - `task_state_name(s)`: Mengubah enum status menjadi string.
  - `task_tick()`: Dipanggil IRQ0 tiap 10 ms; update `cpu_ticks`, bangunkan `wake_tick`, refresh HUD tiap 50 ms, dan panggil `schedule()` saat kuantum habis.
  - `task_get_quantum()` / `task_set_quantum(ticks)`: Baca/ubah kuantum Round Robin (`1–100` tick, default `5`).
  - `task_dump()` / `task_get_info(...)`: Cetak tabel thread (`sysinfo`) / ambil info untuk HUD (`Tab`).
  - `test_threads()` / `test_preempt()`: Fungsi demo untuk `diag threads` dan `diag preempt`.

---

## 5. Tiga Thread Awal Saat OS Booting

1. **Thread `shell` (ID `0`)**: Membungkus eksekusi `kernel_main()` yang masuk ke `cli_run()`. Bertugas melayani prompt, input keyboard, parsing, dan eksekusi perintah CLI. Tidak boleh di-kill.
2. **Thread `idle` (ID `1`)**: Menjalankan loop instruksi `hlt` untuk menghemat CPU ketika tidak ada thread lain yang `TASK_READY`. Hanya dipilih `pick_next()` jika tidak ada thread `READY` lain. Tidak boleh di-kill.
3. **Thread `summary` (ID `2`)**: Dijalankan oleh `summary_start()` (`kernel/src/svc.c`). Secara berkala memanggil `todo_recount()` (pakai mutex), menulis log ke *ring buffer* (agar tidak merusak teks ketikan CLI, dibaca lewat `sysinfo`), lalu `task_sleep(1000)`. Inilah yang membuat `CPU(tick)` dan `SWITCH` terus bertambah di latar belakang walaupun CLI diam.

---

## 6. Penjadwalan CPU: Preemptive Round Robin

### Korelasi PIT, PIC 8259, dan IRQ0
- **PIT (*Programmable Interval Timer*)**: Chip timer hardware x86 dengan frekuensi dasar `1.193.182 Hz` (`PIT_BASE_HZ`). Di `drivers/timer.c`, PIT kanal 0 diprogram dengan `divisor = 1193182 / 100` agar berdetak **100 Hz** (setiap **10 ms**).
- **IRQ0 (*Interrupt Request 0*)**: Jalur interupsi nomor `0` pada **PIC 8259** yang terhubung langsung ke output PIT kanal 0. PIC di-*remap* di `arch/idt.c` sehingga IRQ0 masuk ke **vektor IDT 32**.
- **Hubungan `TIMER_HZ` & Kuantum**:
  - `TIMER_HZ = 100` -> 100 detak/detik -> **1 tick = 10 ms**.
  - Kuantum default = **`5` tick** -> `5 × 10 ms = 50 ms`.
  - Fungsi `TIMER_HZ`: menentukan resolusi waktu OS, menghitung `cpu_ticks`, dan menjadi pemicu (*heartbeat*) preemption Round Robin. (Tidak disarankan terlalu tinggi karena menambah *overhead* interupsi).

### Rantai Preemption Nyata (5 Langkah)
1. **PIT kanal 0** memicu **IRQ0** setiap **10 ms** -> masuk handler `timer_irq()` (`drivers/timer.c`).
2. `timer_irq()` memanggil **`task_tick()`** (`task.c`), yang menaikkan `current->cpu_ticks++`, membangunkan thread yang `wake_tick`-nya tiba, dan menaikkan `slice++`.
3. Jika `current == idle` atau `slice >= quantum_ticks` (default 5 tick = 50 ms), `task_tick()` mereset `slice = 0` dan memanggil **`schedule()`**.
4. `schedule()` mengubah thread lama `RUNNING -> READY`, lalu **`pick_next()`** mencari thread `READY` berikutnya secara **melingkar**: `(slot_sekarang + i) % TASK_MAX`. `next->switches++` ditambah.
5. **`switch_context(&prev->esp, next->esp)`** (`arch/switch.asm`) menyimpan register *callee-saved* (`ebp, ebx, esi, edi`) ke stack lama, menyimpan `esp` lama, memuat `esp` baru, memulihkan register baru, lalu `ret` (ke `task_trampoline()` jika thread baru, atau kembali ke `isr_common` lalu `iret` jika melanjutkan thread lama).

---

## 7. Pembahasan Kasus Demo

### A. Demo `diag preempt`: Kenapa Kuantum = 5 menghasilkan Switch = 12, Huruf = 60, tapi Tick di HUD = 59?
Di fungsi `spinner()` (`kernel/src/task.c`):
```c
uint32_t last = (uint32_t)-1;   // 0xFFFFFFFF (nilai dummy unsigned)
int n = 0;
while (n < 60) {
    uint32_t now = *cpu;        // saat baru mulai, cpu_ticks = 0
    if (now != last) {          // 0 != 4294967295 -> TRUE!
        last = now;
        kputc(c);               // huruf ke-1 dicetak saat cpu_ticks masih 0
        n++;
    }
}
```
- **Arti `(uint32_t)-1`:** Mengubah `-1` menjadi angka `unsigned` terbesar (`0xFFFFFFFF` / `4.294.967.295`) sebagai nilai awal dummy yang pasti berbeda dari `0`, sehingga iterasi pertama langsung mencetak huruf ke-1 tanpa menunggu detak IRQ0 yang pertama.
- **Tick = 59, Huruf = 60:** Huruf ke-1 dicetak saat `cpu_ticks = 0`, huruf ke-2 saat `cpu_ticks = 1`, ..., dan **huruf ke-60 dicetak saat `cpu_ticks = 59`**. Begitu `n == 60`, loop selesai dan thread langsung `task_exit()` (`TERMINATED`) sebelum tick ke-60 sempat berdetak.
- **Switch = 12:** Dengan kuantum 5 tick, mencapai 59 tick tetap membutuhkan 12 kali giliran (`11 × 5 = 55` tick + `1` giliran ke-12 selama 4 tick hingga tick ke-59).

### B. Demo `diag threads`: Kenapa Tick-nya `0` atau `1`, dan Switch-nya `4` kali?
- **Tick `0` atau `1`:** Thread `counter` dan `greeter` hanya mencetak 1 baris teks lalu langsung memanggil `task_sleep()`. Eksekusi cetak 1 baris hanya butuh waktu mikrodetik (jauh di bawah `10 ms`), sehingga thread langsung pindah ke `WAITING` sebelum 1 tick berbunyi (`0`), atau bernilai `1` jika kebetulan pas bertepatan dengan detak IRQ0.
- **Switch `4` kali:** Loop berjalan `3` kali (`cetak + task_sleep`), lalu bangun ke-`4` kalinya untuk mencetak `"selesai"` dan keluar (`task_exit()`). Total mendapat giliran CPU = **4 kali**.

---

## 8. Antisipasi Tanya-Jawab Penguji / Dosen

1. **T: Kenapa di `boot.asm` harus `cli` dulu sebelum `kernel_main`?**  
   **J:** Karena IDT dan PIC belum siap. Jika terjadi interupsi sebelum `idt_init()`, CPU akan mengalami *triple fault*. Interupsi baru dinyalakan (`sti`) di `kernel_main()` setelah semua tabel dan driver siap.
2. **T: Bagaimana membuktikan Round Robin di HexaOS nyata (bukan simulasi `printf`)?**  
   **J:** Lewat `diag preempt`: thread `spin-A` dan `spin-B` tidak memanggil `task_yield()` atau `task_sleep()`, namun outputnya tetap bergantian setiap 50 ms karena dipaksa pindah oleh interupsi timer IRQ0 (`task_tick()` -> `schedule()` -> `switch_context()`).
3. **T: Kenapa di demo `diag preempt` tick di HUD tercatat 59 padahal hurufnya 60?**  
   **J:** Karena huruf pertama sudah dicetak saat `cpu_ticks = 0` (sebelum 10 ms pertama selesai). Jadi 60 huruf tercetak pada `cpu_ticks` `0` sampai `59`, lalu thread langsung `exit` sebelum tick ke-60 berdetak.
4. **T: Kenapa di demo `diag threads` tick-nya 0/1 dan switch-nya 4?**  
   **J:** Karena tiap giliran hanya mencetak satu baris lalu langsung `task_sleep()`, selesai dalam mikrodetik sebelum 1 tick (10 ms) berlalu. Switch-nya 4 kali karena 3 kali iterasi `cetak + sleep` ditambah 1 kali bangun terakhir untuk mencetak `"selesai"` lalu `exit`.
5. **T: Bagaimana CLI membedakan hak akses guest dan admin?**  
   **J:** Perintah admin didaftarkan via `cli_register_root()` (`root_only = 1`). Di `cli_run()`, jika `root_only && !shell_root`, eksekusi langsung diblokir dengan pesan `"Akses Ditolak"`.
