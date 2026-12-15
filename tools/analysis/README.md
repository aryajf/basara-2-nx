# Alat analisis main.dol

Dipakai saat bring-up untuk mencari fungsi SDK yang tidak dikenali scanner
libdol-nx (SDK 2006 game ini lebih tua dari signature yang ada).

```sh
# ringkasan fungsi: register MMIO yang disentuh, string yang dirujuk, panggilan
python3 tools/analysis/fninfo.py ~/nx/work/main.dol ~/nx/basara2-nx/functions.map \
    ~/nx/basara2-nx/bindings.json 8035FFAC 80361040

# semua fungsi yang belum di-bind tapi menyentuh register yang tidak diemulasikan
# runtime (akan crash "MMIO ... blocked" kalau dijalankan)
python3 tools/analysis/mmioscan.py ~/nx/work/main.dol ~/nx/basara2-nx/functions.map \
    ~/nx/basara2-nx/bindings.json
```

`mmioscan.py` melacak `lis`/`addi`/`ori` secara statis, jadi konstanta seperti
`0xCCCCCCCD` (pembagi 5) bisa muncul sebagai positif palsu.

```sh
# siapa yang memanggil / mengambil alamat / menyimpan pointer ke fungsi tertentu
python3 tools/analysis/xref.py ~/nx/work/main.dol ~/nx/basara2-nx/functions.map 80344E74 804073FC

# thread tamu di dump MEM1 dari runtime (logs/<run>/mem1.bin): status, antrean
# yang ditunggu, dan jejak stack
python3 tools/analysis/threads.py testing_logs/run5/<run>/mem1.bin ~/nx/basara2-nx/functions.map
```

```sh
# profil dari menu GAME -> "Profiler performa (30 detik)": fungsi terberat di
# thread game dan thread render. ELF harus dari build yang SAMA dengan NRO
# yang diprofil (simpan salinannya bersama NRO yang disalin ke Switch).
python3 tools/analysis/pcprof.py testing_logs/<run>/pcsamples.bin \
    ~/nx/basara2-nx/build/libdol-nx-build/WiiCompiled.elf
# atau daftar simbol yang disimpan per build (output/builds/<sha12>/symbols.txt),
# dan --stacks untuk jejak stack sekali per detik (siapa memanggil fungsi panas)
python3 tools/analysis/pcprof.py testing_logs/run9/pcsamples.bin \
    output/builds/1f105bce775e/symbols.txt --stacks
# --odd: thread game hanya dari sampel tick ganjil. Sampai build 17 watchdog
# meminta safe point tepat sebelum mengambil sampel di tick genap, sehingga
# sampel itu jatuh di safe point dan layanan OS/VI terbaca berlipat (26% vs 4,5%).
# Sejak build 23 tiap sesi profil punya file sendiri: pcsamples.bin (sesi 1),
# pcsamples_2.bin, ... (boot.log: "[profiler] session N"); otomatis untuk layar
# loading, pertarungan pertama dan video pertama.

# kelas instruksi host yang tersampel di 60 fungsi terjemahan teratas (load/
# store, spill stack, tabel halaman, ALU, float): biaya sistemik kode terjemahan
python3 tools/analysis/insnprof.py testing_logs/run20/pcsamples.bin \
    output/builds/d024220f7c1d/symbols.txt ~/nx/basara2-nx/build/libdol-nx-build/WiiCompiled.elf
```
(`insnprof.py` membongkar ELF build yang SAMA dengan sampelnya.)

`~/nx/work/main.dol` adalah salinan `output/disc/sys/main.dol` (WSL ext4, lebih
cepat dibaca). Dump `mem1.bin` hanya dibaca dari Switch, tidak pernah ditulis ke
sana.
