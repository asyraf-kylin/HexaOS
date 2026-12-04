# HexaOS

**HexaOS** adalah mini operating system (kernel) 32-bit yang ditulis dengan C
dan Assembly, dijalankan di atas emulator QEMU, dan langsung membuka antarmuka
CLI setelah booting. Tema aplikasinya adalah **papan tugas bersama (task board
kiosk)**: tamu dapat menambah dan menyelesaikan tugas, sedangkan admin dapat
mengubah, menghapus, dan menjalankan pengujian kernel.

Proyek ini dibuat untuk **Tugas Besar Mata Kuliah Sistem Operasi, Institut
Teknologi Kalimantan (ITK)**.

| Item | Keterangan |
|---|---|
| Versi | **3.0FX** |
| Arsitektur | x86 32-bit (i686), _freestanding_ |
| Bahasa | C dan Assembly (NASM) |
| Bootloader | Multiboot (QEMU `-kernel` atau GRUB) |
| Emulator | QEMU (`qemu-system-i386`) |
| Antarmuka | VGA text mode 80×25 + serial COM1 115200 baud |

## Fitur

HexaOS mengimplementasikan delapan komponen yang diminta pada Tugas Besar:

| No | Komponen | Implementasi |
|---|---|---|
| 1 | Bootstrapping & CLI | Multiboot memuat kernel, langsung masuk prompt kiosk |
| 2 | Proses & thread | TCB dengan status NEW/READY/RUNNING/WAITING/TERMINATED |
| 3 | Penjadwalan CPU | Round Robin preemptive, kuantum 50 ms, context switch nyata |
| 4 | Sinkronisasi | Mutex untuk melindungi shared counter |
| 5 | Deadlock | Skenario deadlock + solusi _lock ordering_ |
| 6 | Manajemen memori | `kmalloc`/`kfree` dengan penanganan OOM |
| 7 | Sistem berkas | VFS berbasis RAMDisk untuk operasi CRUD |
| 8 | Proteksi & hak akses | Peran guest/admin, privilege x86, password ter-hash |

## Persyaratan

- Linux (disarankan) dengan `gcc` multilib, `make`, `nasm`, `ld`
- `qemu-system-i386` untuk menjalankan sistem
- `grub-mkrescue` + `xorriso` (opsional, hanya untuk membuat ISO)

Contoh instalasi di Debian/Ubuntu:

```bash
sudo apt update
sudo apt install -y build-essential gcc-multilib nasm \
                    qemu-system-x86 grub-pc-bin grub-common \
                    xorriso mtools
```

## Build dan Menjalankan

```bash
# Build kernel -> build/minios.elf
make

# Jalankan di QEMU (jendela VGA + serial ke terminal)
make run

# Mode headless / tanpa grafis
make run-nox

# Opsional: buat dan jalankan ISO bootable
make iso
make run-iso

# Build ulang dari bersih
make clean && make
```

Setelah boot (sekitar 6–8 detik), sistem masuk sebagai **guest** dengan prompt
`kiosk@hexa>`. Ketik `help` untuk melihat perintah yang tersedia.

Untuk masuk sebagai **admin**, jalankan `login` dengan password default
**`root`** (dapat diganti lewat `passwd`). Prompt berubah menjadi
`admin@hexa>` dan perintah admin terbuka.

## Perintah Utama

| Peran | Perintah |
|---|---|
| Guest | `help`, `about`, `dev`, `add`, `list`, `done`, `undone`, `clear`, `login`, `logout` |
| Admin | `edit`, `del`, `purge`, `hud`, `sysinfo`, `vfsdump`, `setheap`, `setquantum`, `passwd`, `diag`, `race`, `deadlock`, `reboot`, `shutdown` |

Pengujian kernel tersedia lewat `diag <nama>`: `threads`, `preempt`, `race`,
`deadlock`, dan `protect`. Tekan `Tab` (saat admin) untuk menampilkan
**Task Monitor HUD** yang memperlihatkan status thread, CPU tick, dan switch.

## Struktur Repositori

```text
HexaOS/
├── boot/               # boot.asm (Multiboot), linker.ld, grub/grub.cfg
├── arch/               # GDT, IDT, ISR, context switch, transisi user mode
├── drivers/            # VGA, keyboard, mouse, serial, timer (PIT)
├── kernel/
│   ├── include/        # seluruh header (.h)
│   ├── src/            # inti kernel: main, cli, task, memory, vfs, todo, ...
│   ├── cmd/            # perintah CLI: info, todo, system, diag
│   └── logo/           # logo ASCII dan Unicode
├── Makefile
└── PANDUAN_MENJALANKAN.md
```

## Dokumentasi

| Dokumen | Isi |
|---|---|
| [`PANDUAN_MENJALANKAN.md`](PANDUAN_MENJALANKAN.md) | Panduan lengkap build, menjalankan di QEMU/ISO, penggunaan CLI, skenario uji, dan troubleshooting (bahan lampiran laporan) |
| [`PANDUAN_DEMO.md`](PANDUAN_DEMO.md) | Penjelasan teknis dan skenario demo untuk Bab II & Bab III laporan |

## Tim Pengembang

- Ghithrif Asyraf — 11251008
- Ahmad Nur Farizi — 11251048
- Remarsya Fredericha — 11251078
- Yusuf Maulana — 11251084

---

> Catatan: repositori ini merupakan proyek akademik. Untuk langkah detail,
> selalu rujuk [`PANDUAN_MENJALANKAN.md`](PANDUAN_MENJALANKAN.md).
