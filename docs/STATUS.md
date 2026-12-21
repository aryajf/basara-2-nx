# Status port basara2-nx

Terakhir diperbarui: 12 Desember 2026.

## Ringkasan

| Fase | Status |
|---|---|
| 0. Lingkungan | **Selesai.** WSL2 + devkitPro + .NET 8 + UAM + Dolphin. Bisa dipasang ulang dengan `tools/setup-wsl.sh` |
| 1. Pengenalan disc | **Hampir selesai.** Lihat [FACTS.md](FACTS.md). Controller sudah pasti (Wii Remote + Nunchuk, Classic Controller). Sisa: fps asli (perlu bermain di Dolphin) |
| 2. Spike kelayakan | **Selesai.** Game berjalan di Switch sejak uji ketujuh |
| 3. Bring-up | **Berjalan.** Tekstur karakter hilang (belum diketahui sebabnya), bayangan belum diidentifikasi |
| 4. Gameplay | Sebagian: menu setting (keybinding, backup save) ada di build kedelapan, belum diuji |
| 5. Performa | Alat ukur siap (statistik di layar, profiler 30 detik); belum ada angka dari Switch |
| 6 | Belum |

## Fase 2: hasil sejauh ini

### Translator

- `wiinx-new-game` membuat proyek dari disc hasil ekstrak (sekarang `output\disc`, dulu `D:\basara2-nx\disc`).
- Pemindaian: **304 native SDK ter-bind** (299 masuk tabel registrasi runtime),
  61 global SDK, dan layout scheduler OS ditemukan otomatis.
- Peta fungsi: 19.178 titik awal, 1.609 di antaranya bernama (dari database
  simbol libdol-nx).
- **19.457 fungsi diterjemahkan** ke C++ dalam mode ketat (tanpa instruksi yang
  dilewati), dibagi menjadi 72 shard (415 MB kode C++). Waktu terjemahan sekitar
  2,5 menit.

Dua masalah ditemukan dan diperbaiki di jalan:

1. **`ps_add.` / `ps_neg.`**: kode asm paired-single Capcom memakai bentuk
   *record* yang belum dikenal translator. Diperbaiki dengan
   `patches/libdol-nx/0001-translator-accept-paired-single-record-forms.patch`.
2. **Binding `memset` palsu** di `0x800044C0`. Signature-nya cocok dengan string
   "Metrowerks Target Resident Kernel" di `.init`, sehingga translator membuat
   fungsi palsu yang berjalan terus ke tabel exception. Binding itu dibuang
   (otomatis di `tools/build-basara.sh`).

### Build

- **`basara2-nx.nro` jadi**: 110.074.053 byte, tanpa error. ELF: 108 MB text,
  1,9 MB data. Nama di homebrew menu "Sengoku Basara 2 Heroes (Japan)", versi
  1.0.0.
- `wiinx-build` (libdol-nx `cmake/game`), renderer deko3d native
  (`WIINX_NATIVE_GX`), IOS21. UAM ter-link (`dol_dk_compile_glsl` memanggil
  `DekoCompiler::CompileGlsl`), jadi shader GX dikompilasi di konsol dan
  disimpan ke `cache/shaders.pack`.
- Waktu build penuh di laptop ini (Ryzen 5 3550H, WSL 7,6 GB RAM): sekitar
  45 menit untuk 338 langkah. 72 shard terjemahan memakan sebagian besar waktu
  (Â±0,6â€“0,8 GB RAM per job; `--jobs 6` aman). Build ulang tanpa perubahan
  selesai dalam hitungan detik.
- Folder siap-salin ke kartu SD: `output\sdmc\wii-nx\` berisi `.nro`,
  `system/dsp_coef.bin`, dan `games/basara2-nx/disc` (junction ke
  `output\disc`, jadi tidak memakan ruang dobel).
- Salinan kode C++ hasil terjemahan untuk dibaca: `output\recomp\`
  (lihat `BACA-SAYA.md` di sana).

### Yang belum diketahui (perlu Switch)

Gerbang Fase 2 adalah "game mencapai log/frame pertama". Itu hanya bisa dilihat
dengan menjalankan `.nro` di Switch (tidak ada emulator Switch di PC ini, dan
libdol-nx belum punya build PC). Cara uji pertama:

1. Salin isi `output\sdmc\` ke root kartu SD, sehingga ada
   `sdmc:/wii-nx/games/basara2-nx/basara2-nx.nro` dan `.../disc/sys/main.dol`.
2. Jalankan dari homebrew menu lewat *title override* (tahan R saat membuka
   sebuah game), bukan dari album/applet mode, supaya proses mendapat memori
   penuh.
3. Catat sampai mana: layar status libdol-nx, layar hitam, gambar pertama
   (peringatan strap Wii / logo Capcom), atau crash ke HOME.
4. Kirim balik folder `sdmc:/wii-nx/games/basara2-nx/logs/` (zip): `boot.log`
   berisi milestone boot, OSReport game, pemakaian memori, dan error pertama.
   Folder per-run berisi crash artifact (register, MEM1/MEM2).
5. Opsional, untuk konsol yang hang: tulis IP PC ke
   `sdmc:/wii-nx/config/loghost.txt` lalu jalankan `tools/listen-log.ps1` di PC.

## Uji pertama di Switch (12 Desember 2026): crash sebelum kode game

Switch OLED, AtmosphÃ¨re + HOME menu kustom CardsNX/HomeNX. Rantai launch:
hbloader (title override `01004C4F46000000`) â†’ HomeNX-Loader â†’ `sdmc:/switch/basara2-nx.nro`.

- Gejala: langsung *force close*. `boot.log` kosong, `console.log` 4 baris.
- Laporan AtmosphÃ¨re `01796899179_01004c4f46000000.log`: **Data Abort** di
  `memset`, dipanggil dari `RuntimeMain â†’ consoleInit â†’ framebufferCreate â†’
  nvInitialize â†’ tmemCreate` (libnx). Alamat yang gagal `0x5f2bf3000` adalah
  byte pertama blok 8 MiB yang baru saja dikembalikan `memalign`. Artinya
  allocator membagikan heap yang tidak ter-map RW. Kode game belum berjalan
  sama sekali.
- Sudah disingkirkan:
  - SaltyNX: tidak menyuntik proses ini ("PID 139 is not allowing debugging").
  - HomeNX-Loader: `svcSetHeapSize` hanya dipanggil di jalur tanpa heap override.
  - hbloader: pembagian heap untuk NRO kita tepat (`total_size` = `nro_size` = `0x6aa7000`).
  - Address space 36-bit: memang default hbloader resmi.
- `boot.log` kosong karena runtime menahan baris log di buffer 250 ms. Sudah
  diubah: flush per baris selama 60 detik pertama (patch 0002).

**Build diagnostik** (`native/basara2_heapcheck.cpp` + patch 0002):
`__libnx_initheap` diganti versi yang memindai seluruh heap dari loader dengan
`svcQueryMemory` sebelum ada alokasi apa pun. Kalau ada ekor yang tidak ter-map,
heap diperbesar lagi. Kalau ada lubang, hanya bagian bersih terbesar yang
dipakai. Pemeriksaan diulang sebelum dan sesudah `consoleInit` (termasuk uji
`memalign` 8 MiB tanpa menyentuh memorinya). Semua hasil ditulis ke
`logs/heap.log`.

## Uji kedua (build diagnostik): lewat consoleInit, berhenti di NAND

- Muncul tulisan "GITHUB | NX-MOD | WII-NX" (layar status runtime), lalu keluar.
- `heap.log`: heap 3.173 MiB dari loader **bersih** saat masuk (0 bagian rusak),
  uji `memalign` 8 MiB OK, `consoleInit` berhasil. Penyebab crash pertama belum
  terulang. Pemeriksa heap tetap dipasang dan akan melapor kalau terjadi lagi.
- `boot.log`/`console.log`: memori tamu ter-map (MEM1 24 MB, MEM2 128 MB),
  IOS21, section data DOL dimuat, `SystemBridge::Initialize done` (308 ms).
  Lalu berhenti dengan
  `Unable to initialize managed NAND: no bootstrap payload found`.
  Kode game belum mulai (`guest=0x00000000`).
- Penyebab: runtime butuh `sdmc:/wii-nx/system/bootstrap/shared2/wc24/` (11 file
  bebas dari Dolphin, ada di `libdol-nx/data/wii/shared2`) untuk membuat NAND
  baru. SYSCONF, database Mii, dan `setting.txt` dibuat sendiri oleh runtime.
- Perbaikan: `tools/build-basara.sh --stage` sekarang ikut menyalin folder itu.
  Folder siap-salin di PC: `output\sdmc\wii-nx\system\bootstrap\`.

## Uji ketiga: kode game mulai jalan, berhenti di `__OSInterruptInit`

- Layar hitam, lalu keluar. NAND baru berhasil dibuat (`system/nand/shared2`,
  `title`).
- `boot.log`: NAND root ready (425 ms), disc prescan done (516 ms), grafis
  deko3d siap (554 ms), **`invoking guest entry point` (596 ms)**. Kode Basara
  hasil terjemahan mulai berjalan.
- `crash_access_violation.txt`: `addr=0xCD000034 reason=MMIO write blocked (non-GPU)`,
  dipanggil dari `0x8035FFAC` â† `OSInit` (`0x8035A658`) â† `__start`.
  `0xCD000034` = `HW_PPCIRQMASK` (Hollywood). `0x8035FFAC` adalah
  `__OSInterruptInit`: menulis `0xF0` ke mask PI dan `0x40000000` ke
  `HW_PPCIRQMASK`.
- Akar masalah: runtime hanya mengemulasikan register VI, MI, CP, PE, PI, SI,
  EXI, dan FIFO GPU. Register lain (Hollywood `0xCD0000xx`, DSP, DI, AI) harus
  ditangani native. Fungsi-fungsi SDK itu tidak ter-bind karena signature SDK
  2006 game ini tidak cocok.
- Perbaikan: `bindings.manual.json` berisi 9 binding yang dicari manual dan
  diverifikasi dari register yang disentuh, string, dan pola panggilan:
  `__OSInterruptInit`, `__OSInitMemoryProtection`, `EXIInit`, `SIInit`,
  `DVDInit`, `OSExceptionInit`, `DSPAddTask`, `GXSetIndTexMtx`, `AICheckInit`.
  Ditolak: 6 helper internal `nand*`, yang kebetulan bernama mirip API publik
  `NAND*`. Libdol-nx sendiri mencatat binding semacam itu merusak save.
- Pemindaian semua fungsi yang menyentuh register tak-teremulasi
  (`mmioscan.py`): sisanya handler interrupt (`__AIDHandler`, `__DSPHandler`,
  `IpcReplyHandler`, `__OSDispatchInterrupt`), yang juga tidak di-bind di MKW
  dan tidak dijalankan runtime. Lalu `AIStopDMA` (`0x80371FC0`), yang belum
  punya native di libdol-nx; hanya dipakai saat audio dimatikan.

## Uji keempat: game berjalan, macet menunggu file AFS

- Tidak keluar lagi. Overlay "0 fps / 0 ms" tampil, layar hitam.
- OSReport game sendiri muncul: "Revolution OS", "Kernel built: Apr 24 2007",
  "Memory 152 MB", arena MEM1/MEM2, banner SDK OS, SC, GX, AX, KPAD. VI
  dikonfigurasi (NTSC, framebuffer 448x392), deko3d menampilkan, audio mengirim
  wavebuf pertama, callback retrace game jalan terus (#12000 di detik ke-64).
- Lalu `Warning: DVDOpen(): file 'linkDt01.afs' was not found under .`, dan
  watchdog: thread utama diam di `0x803EDB9C` (loop tunggu CRI ADX,
  `adxt_exec_tsvr` di stack). Dua thread lain hanya bangun-tidur di
  `vi.retraceQueue`.
- Penyebab: binding manual `DVDInit` (uji ketiga) **salah langkah**. Native
  `DVDInit` menerbitkan FST runtime ke `0x80000038`, tapi hanya memanggil
  `__DVDFSInit` milik game kalau global `dvd.__DVDFSInit` dikenal, dan di
  `globals.json` kita tidak ada. Akibatnya `FstStart` di game tetap kosong dan
  setiap `DVDOpen` gagal.
- Perbaikan: binding `DVDInit` dicabut. `DVDInit` milik game memanggil
  `DVDLowInit` (native, menerbitkan FST), lalu `__DVDFSInit` (`0x803663F0`,
  membaca `0x80000038`), persis urutan yang benar. `DVDInit` tidak menyentuh
  register hardware, jadi binding itu memang tidak perlu.
- Pelajaran: native yang menggantikan fungsi init bisa melewati efek samping
  yang dibutuhkan kode game lain. Binding manual hanya untuk fungsi yang
  terbukti menyentuh hardware.

## Uji kelima: file AFS terbuka, macet di frame-pacing (breakpoint FIFO GX)

- Tidak keluar. Overlay "0 fps / 7082 ms": game sempat menampilkan 3 frame
  (`presents=3`) lalu berhenti.
- Perbaikan DVD berhasil: banner `<< RVL_SDK - DVD >>` muncul, tidak ada lagi
  "linkDt01.afs not found". Logika game berjalan: "CAPCOM Basara2Wii Flash
  Memory System Ver.1.00", `REST MEM1/MEM2` (laporan alokasi memori game),
  KPAD terbaca.
- Watchdog: setelah detik ke-8 `runBits=0` (tidak ada thread yang siap).
  Ring scheduler: hanya 3 thread CRI (VSync `0x8061FE50`, `0x80622168`, server
  `0x8061E7F0`) yang bergiliran tiap retrace.
- Dump MEM1 (`tools/analysis/threads.py`): thread utama `0x805A0E98` dan
  `0x805768B0` WAITING di antrean `0x805768A8` = `obj+144` milik pengelola
  frame Capcom (`obj` = `*(r13-23968)` = `0x80576818`). Isinya `flag1=0`,
  `flag2=0`, satu frame menunggu di ring.
- Protokolnya (setup `0x80338EB0`): `GXSetBreakPtCallback(0x80344E74)`,
  VI pre-retrace `0x80344E6C`, post-retrace `0x80344E08`. Callback breakpoint
  (`0x8033841C`) mengeluarkan frame yang selesai dari ring dan membangunkan
  thread utama. Callback ini dipanggil oleh **interrupt CP saat GPU mencapai
  breakpoint FIFO**, yang tidak diemulasikan renderer native libdol-nx (FIFO
  langsung diproses saat ditulis). Thread utama pun tidur selamanya. Token
  draw-sync sendiri berfungsi (3 swap XFB sempat terjadi).
- Perbaikan: `native/basara2_gxbreakpt.cpp`. `GXSetBreakPtCallback`,
  `GXEnableBreakPt`, dan `GXDisableBreakPt` diganti native yang mencatat
  breakpoint. VI pre-retrace game (`0x80344E6C`) diganti native yang lebih dulu
  mengirim callback breakpoint (seperti interrupt, karena FIFO selalu sudah
  terproses), lalu menjalankan badan pre-retrace asli (`0x803385F8`). Native
  ini memakai alamat Basara sendiri; `wiinx-make-bindings` memberinya entri
  identitas di tabel binding. Beberapa kejadian pertama dicatat di `boot.log`
  sebagai `[basara2] gx breakpoint ...`.
- Juga: isi `D:\basara2-nx` dipindah ke `output\` di repo (diabaikan git).

## Uji keenam: breakpoint terkirim, macet di token draw-sync

- Overlay "0 fps / 7120 ms", `presents=4` (satu frame lebih banyak).
- `boot.log`: `[basara2] gx breakpoint callback 0x80344E74`, lalu `armed` dan
  `fired` dua kali. Emulasi breakpoint bekerja.
- Dump MEM1: pengelola frame `flag1=1` (breakpoint diterima), `flag2=0`,
  token terakhir `@140=0`. preCb (`0x803385F8`) hanya menukar XFB dan menyetel
  `flag2` kalau `GXReadDrawSync()` (`0x803817E0`, baca `PE_TOKEN` `0xCC00100E`)
  lebih besar dari token terakhir.
- Penyebab: di Basara `GXSetDrawSync` (`0x8038172C`) di-bind ke native libdol-nx
  `GX__SetDrawSync_8016ed08`, yang mengurus status GX tapi **membuang token**.
  `PE_TOKEN` tetap 0, jadi `flag2` tidak pernah 1.
- Perbaikan (`native/basara2_gxbreakpt.cpp`): native `GXSetDrawSync` khusus
  Basara memanggil native libdol-nx itu, lalu menulis token ke `PE_TOKEN`
  (FIFO selalu sudah terproses, sama seperti breakpoint). Binding lama dicabut
  lewat `"GX__SetDrawSync_8016e9fc": null` di `bindings.manual.json`; skrip build
  sekarang mendukung `null` untuk mencabut binding.
- Jalur token hanya dipakai pengelola frame: `GXSetDrawSync` dipanggil hanya
  dari akhir frame (`0x80338FBC`), `GXReadDrawSync` hanya dari preCb, dan callback
  draw-sync/draw-done hanya disentuh `__GXShutdown`.

## Uji ketujuh: game berjalan

- Game masuk dan bisa dimainkan. Masalah yang dilaporkan: **tekstur karakter
  hilang**, tombol Capture menolak ("Unable to take a capture now"), FPS belum
  diketahui.
- `boot.log` terpotong di detik ke-5 padahal game jalan sekitar satu menit
  (`ring.txt` sampai 60 detik). `fflush` hanya menyerahkan data ke file system
  kartu; panjang file baru tersimpan saat di-commit, dan game ditutup lewat
  HOME. Akibatnya baris statistik renderer (`gx-native: ...` tiap 60 frame)
  tidak pernah terbaca.
- Analisis statis tekstur: game memakai tekstur CI biasa
  (`GXInitTlutObj` â†’ `GXLoadTlut` â†’ `GXInitTexObjCI` â†’ `GXLoadTexObj`), tidak
  memakai preload TMEM maupun `GXSetZTexture`. Render-to-texture (`GXCopyTex`)
  dipakai dua fungsi efek besar (`0x800A9F84`, `0x800AA8F8`, lewat tabel di
  `0x80018CBC`). Renderer menggambar tekstur yang gagal dibaca (format tidak
  dikenal, palet belum dimuat, data di luar memori) sebagai **tekstur putih**,
  yang cocok dengan gejala "tekstur hilang", tapi belum terbukti.
- Bayangan: tidak ada string "shadow"/å½± di DOL, dan 14 pemanggilan langsung
  `GXSetBlendMode` tidak ada yang memakai mode subtract. Bayangan diatur lewat
  sistem material engine; perlu tangkapan layar dan log untuk menemukannya.

## Build kedelapan (belum diuji): menu setting, screenshot, profiler, ikon

Patch `patches/libdol-nx/0003-port-menu-hooks-profiler-and-nro-details.patch`
hanya menambah *hook* lemah di toolkit; menu lengkapnya ada di
`switch/basara2-nx/native/basara2_portmenu.cpp`.

- **Menu setting**: tahan **L + R + Minus + Plus** (sejak build 30: **Minus + Plus**) bersamaan (buka/tutup; B juga
  menutup). Game tetap berjalan di belakang tapi tidak menerima tombol. Selama
  L dan R ditahan, Plus/Minus tidak diteruskan ke game supaya game tidak ikut
  pause.
  - GAME: tampilan FPS (mati / angka / statistik lengkap), backup dan pulihkan
    save game (3 slot di `games/basara2-nx/save_backup/`), profiler 30 detik,
    keluar dari game dengan rapi.
  - GRAPHIC: resolusi render terpisah untuk handheld dan docked (Auto,
    640x480, 854x480, 960x540, 1280x720, 1600x900, 1920x1080), plus info mode
    dan resolusi render yang sedang dipakai.
  - CONTROLLER: tombol Switch untuk tiap tombol Classic Controller (kiri/kanan
    untuk mengganti, A untuk "tekan tombol baru" dengan tukar otomatis), reset.
  - Tersimpan di `games/basara2-nx/port_settings.ini`.
  - Save state sengaja tidak ada: thread game adalah fiber host yang stack-nya
    berisi pointer host, dan renderer/audio/DVD punya state host sendiri, jadi
    menyalin memori game tidak bisa mengembalikan satu momen permainan.
- **Screenshot**: `appletSetScreenShotPermission(Enable)` saat menu
  diinisialisasi (frame pertama). Hasil dan tipe applet dicatat di `boot.log`
  (`[menu] ready ...`).
- **Statistik di layar** (opsi FPS "Statistik"): FPS, frame terlama, beban CPU
  thread game (dari waktu idle scheduler) dan thread render, waktu tunggu
  thread game ke renderer per frame, resolusi render, jumlah draw.
- **Profiler**: sampling PC thread game dan thread render 1000x per detik
  selama 30 detik ke `logs/pcsamples.bin` (file ditutup setelah selesai), plus
  baris `[prof]` di `boot.log`. Dibaca dengan `tools/analysis/pcprof.py`
  bersama ELF dari build yang sama.
- **Log**: `boot.log` di-`fsync` tiap 2 detik, jadi tidak terpotong lagi saat
  game ditutup lewat HOME. Tekstur yang gagal dibaca dicatat sebagai
  `gx-texfail` (48 pertama).
- **Ikon dan pembuat NRO**: ikon 256x256 dari `cover-art.jpg`
  (`tools/make-icon.ps1` â†’ `switch/basara2-nx/icon.jpg`), author "Javscode"
  dari `switch/basara2-nx/nro.ini`. Gambar cover tidak di-commit.
- NRO ini (110.131.880 byte, SHA-256 `78990807fca1â€¦`) disalin ke kartu SD pada
  12 Desember 2026 atas izin pengguna: mula-mula hanya ke
  `wii-nx/games/basara2-nx/` (22:39), padahal homebrew menu menjalankan
  `sdmc:/switch/basara2-nx.nro`, sehingga pengguna masih melihat build lama
  (author nx-mod). Salinan di `switch/` diganti pukul 22:42. NRO lama dari kedua
  tempat disimpan di `testing_logs/nro_backup/`. Daftar simbol untuk membaca hasil
  profiler: `output/builds/78990807fca1/symbols.txt`.

## Uji kedelapan (build menu): log lengkap, tiga masalah terbaca

Log `testing_logs/run8/` (boot.log kini lengkap, 98 detik, berkat fsync).

- **Screenshot**: `appletSetScreenShotPermission(Enable)` menjawab `rc 0x0`,
  tipe applet 0 (Application, title override), tapi tombol Capture tetap
  "Unable to take a capture now". Penolakan datang dari sistem/loader, bukan
  dari izin NRO. Jalan keluar: screenshot buatan sendiri (lihat build
  kesembilan).
- **Save** ("memori Wii tidak cukup, tidak bisa menyimpan"): game membuka
  `banner.bin` dan `basara2w.dat` di akar NAND, lalu
  `ISFS: ioctlv cmd=0x0C ... failed: -101`. `NANDInit` pengganti libwii-nx
  mengisi folder home/current NAND di alamat dari `globals.json`, tapi untuk
  Basara hanya `nand.s_libState` yang ditemukan `wiinx-find-globals`. Folder
  home tetap kosong, path relatif jatuh ke akar, dan `GetUsage("")` ditolak.
  Callback `NANDCheckAsync` game (`0x803A52F4`, satu-satunya fungsi dengan batas
  0x400/0x21/0x4400/0xFA0) menganggapnya error, sehingga muncul pesan "memori
  penuh". Alamatnya: `s_homeDir` = `0x805C7500` (dari `nandGetHomeDir`),
  `s_currentDir` = `0x804F3700` (dipakai `nandGenerateAbsPath`, isi awal "/" di
  DOL). Keduanya ditambahkan ke `globals.json`.
- **Karakter tidak tergambar** (bukan sekadar tekstur): tidak ada satu pun
  `gx-texfail` dan tidak ada draw yang ditolak saat gameplay. Draw karakter
  diproses tapi tidak terlihat. Penyebabnya belum diketahui; perlu trace GX
  satu frame pertarungan.
- **Performa pertarungan** (statistik renderer tiap 60 frame): sekitar 20â€“26
  fps, 5.000â€“7.000 draw GX per frame (~420 draw GPU setelah digabung, ~440
  display list, 200 KB data display list per frame). Thread render sibuk
  ~98% (dekode perintah ~16 ms, kirim draw ~7,5 ms, sisanya ~14 ms per
  frame); thread game ~30 ms per frame di luar waktu menunggu. Untuk 60 fps
  keduanya harus di bawah 16,7 ms, jadi bukan soal batas 30 fps: frame yang
  lebih dari 16,7 ms jatuh ke 30 (atau 20) karena sinkron dengan vsync.
  Resolusi render kecil pengaruhnya karena yang berat adalah kerja CPU.

## Build kesembilan (belum diuji)

- `globals.json`: `nand.s_homeDir`, `nand.s_currentDir` (perbaikan save).
  `tools/build-basara.sh` sekarang membuat ulang `native/guest_globals.cpp`
  dengan `wiinx-make-globals` saat `--skip-translate`.
- Screenshot sendiri: **ZL + ZR + Minus** atau menu GAME â†’ Ambil screenshot.
  XFB dibaca balik dari GPU dan disimpan sebagai BMP di
  `games/basara2-nx/screenshots/`, dengan notifikasi kecil di layar.
- Diagnosis otomatis: saat pertarungan pertama (â‰¥2.500 draw per frame selama
  ~10 detik), profiler 30 detik dan satu trace GX berjalan sendiri (bisa
  dimatikan di menu). Trace GX kini juga mencatat posisi vertex setelah
  matriks posisinya, untuk melihat apakah model karakter jatuh ke posisi
  tak wajar.
- NRO: SHA-256 `1f105bce775eâ€¦`, simbol di `output/builds/1f105bce775e/`.

## Uji kesembilan: karakter gepeng terpecahkan, profil pertama dari Switch

Pengguna memasang build kesembilan sendiri. Tombol Capture Switch sekarang
berfungsi (izin dari `appletSetScreenShotPermission`), jadi pintas screenshot
ZL + ZR + Minus dihapus atas permintaan pengguna (item menu tetap ada).
`boot.log` kali ini dari jalan kedua yang singkat (log ditulis ulang tiap
jalan); profil dan trace dari jalan pertama utuh di `testing_logs/run9/`.

- **Karakter gepeng** ("texture aneh, gepeng di bawah"): di
  `gx_trace_2820.txt` setiap draw model karakter punya posisi vertex dengan
  **x == y** persis (mis. `pos -3.015 -3.015 -3.008`), sedangkan geometri statis
  normal. Skinning dikerjakan CPU: `0x80165844` mencampur matriks tulang
  berbobot, `0x801657C4`/`0x8016574C` mentransformasi vertex. Di
  `0x801657C4` matriks tulang di-cache di f0..f7 dan hanya dimuat ulang kalau
  tulangnya berganti. Analisis representasi FPR translator (forward
  must-analysis) menyempitkan f0..f7 ke skalar di titik gabung loop karena
  jalur masuk fungsi dianggap skalar: `f0.d = PPC_PsToScalarInline(f0.d)`
  membuang ps1, lalu `PPC_PsFromScalarInline(f0.d)` membangun (m00, m00)
  alih-alih (m00, m01). Kolom Y matriks jadi salinan kolom X.
  Perbaikan (patch 0004, translator): analisis mundur "permintaan pasangan";
  di titik gabung register tetap berpasangan bila ada pendahulu yang
  berpasangan dan register itu dibaca sebagai pasangan sebelum ditulis ulang.
  Jalur skalar dilebarkan (x â†’ (x, x)). Test translator diperbarui
  (`MixedScalarAndPairedPredecessors...`) dan ditambah test pola loop
  skinning; enam kegagalan lain sudah ada sebelumnya (butuh proyek MKW).
- **Profil pertempuran** (`pcsamples.bin`, 22 detik, `tools/analysis/pcprof.py
  --stacks`): thread render sibuk ~62% (RunDraw 17%, ConvertVertices 9%,
  texture_for 6%). Thread game: banyak waktu di overhead runtime. Penyebab
  terbesar: di Switch `GuestFlat::RequiresCheckedAccess()` selalu benar, dan
  `PpcLoadPairPsqFloatFastInline`/`PpcStorePairPsqFloatFastInline` lalu langsung
  memanggil `Read64Slow`/`Write64Slow` tanpa mencoba tabel halaman. Setiap
  `psq_l`/`psq_st` float (matematika vektor game, termasuk skinning dari
  locked cache `0xE0000000`) melewati `ResolveDeferredReads`, yang mengunci
  mutex walau daftar kosong (mutex + jalur lambat sekitar 15%). Lainnya:
  `notify_one` (syscall) per display list ke thread render, `malloc` di
  `gx_native::write`, `ldexpf` per elemen terkuantisasi.
- Layar loading lambat: pembacaan DVD sudah async (worker thread), jadi yang
  berat adalah kerja CPU game saat itu. Belum ada profil khusus loading.

## Build kesepuluh (belum diuji)

- Translator: perbaikan register berpasangan di titik gabung (karakter).
- Runtime: `psq_l`/`psq_st` float lewat `Memory::Read64`/`Write64` (tabel
  halaman dulu); `ResolveDeferredReads` keluar tanpa mutex bila tidak ada
  pembacaan tertunda; antrean renderer hanya `notify` bila pihak lain sedang
  menunggu; buffer FIFO dicadangkan; skala kuantisasi 2^n tanpa `ldexpf`.
- **Breakpoint GX dikirim begitu frame selesai digambar**, bukan baru di
  retrace berikutnya. Pengelola frame Capcom membangunkan thread utama dari
  callback breakpoint saat XFB berikutnya kosong; dengan pengiriman saat
  retrace, setiap frame di atas 16,7 ms menunggu retrace berikutnya, sehingga
  game terkunci di 30 fps (lalu 20), yang dirasakan pengguna sebagai "mentok
  30 fps" dan slowdown. Sekarang `WiinxGuestInterruptPoll` (hook baru di loop
  idle scheduler dan safe point) mengirimnya saat thread render idle
  (`WiinxGxRenderIdle`, setelah `submit()` saat breakpoint dipasang). Retrace
  tetap jadi cadangan, dan juga menunggu thread render selesai.
- `boot.log` jalan sebelumnya disimpan sebagai `boot.prev.log`.
- Log/panel statistik: waktu thread render menunggu gambar layar (display)
  dan menunggu GPU di akhir frame, per frame - untuk layar loading.
- Menu: pintas ZL + ZR + Minus dihapus.
- NRO: 111.917.736 byte, SHA-256 `846bf97feed6â€¦`, simbol di
  `output/builds/846bf97feed6/`. Diverifikasi: kode `func_801657C4` hasil
  terjemah ulang memakai pasangan matriks utuh; loop idle scheduler dan
  `GuestSafePoint` memanggil `WiinxGuestInterruptPoll`. Patch 0001â€“0004
  terpasang bersih di commit yang dipin dan menghasilkan pohon yang identik.

## Uji kesepuluh (build kesepuluh): karakter memanjang, 30 fps pas

Log `testing_logs/run10/` (boot.log lengkap 124 detik, trace `gx_trace_4200`,
profil 29 detik).

- **Karakter "memanjang"** (paku-paku merah/ungu melintang layar): di trace,
  vertex model karakter kini NaN/inf/raksasa (`nan 14.72 -2.26`,
  `773888.06 773888.06 440`). Perbaikan translator build 10 mempertahankan
  pasangan di titik gabung tingkat blok, tetapi **phi SSA** di kepala loop
  masih memakai aturan lama (berpasangan hanya kalau semua sumber
  berpasangan) dan menandai f0..f7 skalar. Akibatnya tepi `801657DC â†’ 8016580C`
  (tulang sama) melebarkan dengan `PsFromScalar` sebuah register yang
  sebenarnya berisi pasangan dari iterasi sebelumnya: bit pasangan dibaca
  sebagai double â†’ NaN. Diperbaiki: phi ikut keputusan gabung blok. Test
  translator `LoopCarriedPair...` kini memeriksa tidak ada pelebaran setelah
  kepala loop. Hasil terjemah ulang diperiksa: pelebaran hanya di blok masuk
  fungsi untuk `0x801657C4`, `0x8016574C`, `0x80165844`.
- **Screenshot**: kali ini `appletSetScreenShotPermission` ditolak
  (`rc 0x3F680`), padahal di run 9 diterima (`rc 0`). Di kartu SD muncul
  `hbmenu.nro.homenx-original` (HomeNX terpasang sejak run 9), jadi cara
  peluncuran kemungkinan berubah. Build berikutnya mencoba ulang tiap 5 detik
  dan mencatat jawabannya.
- **Save**: pemeriksaan ruang NAND kini memakai folder home yang benar;
  folder yang tidak ada dijawab -106 (dilewati game). Game tidak mencoba
  menyimpan di run ini.
- **Pertarungan ramai**: tepat 30,0 fps (60 frame per ~2.000 ms). Thread
  render sibuk ~65%, tidak menunggu GPU (0 ms), menunggu layar 8 ms per 60
  frame. Thread game tidur 23%, jadi ~25 ms kerja per frame; 30 fps pas adalah
  kuantisasi double-buffer XFB (juga terjadi di Wii asli bila frame > 16,7 ms).
  Profil (`pcprof.py`, atribusi pcâ†’lr): `GuestSafePoint` â†’
  `VI_HLE_ProcessRetracesDeferred`/alarm/audio menyalin konteks CPU penuh dan
  mengurung penundaan scheduler di setiap safe point walau tidak ada yang
  jatuh tempo (~10â€“14%); native `PSMTXConcat` me-resolve pointer 60 kali per
  panggilan (~7%); `malloc` dari antrean renderer (~2%). Mutex jalur lambat
  sudah hilang (dari ~15% ke ~2%).

## Build kesebelas (belum diuji)

- Translator: phi mengikuti gabung blok (perbaikan karakter memanjang).
- Runtime: `VI_HLE_ProcessRetracesDeferred` keluar dini bila retrace belum
  jatuh tempo; layanan `GuestSafePoint` paling sering tiap 0,5 ms;
  `PSMTXConcat`/`PSMTXCopy`/`PSMTXIdentity` membaca/menulis matriks utuh;
  kolam buffer FIFO renderer 512.
- Menu: izin screenshot dicoba ulang tiap 5 detik selama ditolak.
- NRO: SHA-256 `062a1eb4c0c5â€¦`, simbol di `output/builds/062a1eb4c0c5/`.
  Patch 0004 diperbarui (10 berkas); patch 0001â€“0004 terpasang bersih dan
  menghasilkan pohon yang identik.

## Uji kesebelas (build kesebelas): karakter benar, pertarungan ramai terikat render

Log `testing_logs/run11/` (boot.log, empat trace GX pertarungan, profil 29
detik), 8 capture di `run11/album`.

- **Karakter dan objek**: sudah benar (tidak gepeng, tidak memanjang).
- **Capture**: `appletSetScreenShotPermission` diterima lagi (`rc 0x0`);
  tombol Capture berfungsi.
- **Save**: dialog "belum ada save data, mulai tanpa save?" muncul (wajar untuk
  pemain baru); tidak ada lagi "memori penuh".
- **Pertarungan ramai 19â€“26 fps, terikat thread render**: thread render sibuk
  90â€“95%, perintah 22â€“33 ms per frame untuk 5.000â€“7.500 draw GX yang menjadi
  hanya 240â€“430 batch GPU. Jadi biaya **per draw GX** yang dominan, bukan GPU
  (tunggu GPU 0 ms). Profil thread render: `RunDraw` 28%, `ConvertVertices`
  15,5%, `texture_for` 7,5%, `memmove` 6%, dan fungsi kecil yang **tidak
  di-inline** (`ReadComp` 3,8%, `AttrType` 3,7%, `Be16` 2,9%, `AttrSize`
  2,8%, `CompSize`, `Bits`, ...). Penyebabnya: pustaka `wiinx_format`,
  `wiinx_sdk`, `wiinx_nw4r`, `wiinx_egg`, `wiinx_core` dikompilasi `-fPIC`
  tanpa `-fvisibility=hidden` (didefinisikan sebelum opsi runtime), sehingga
  GCC menganggap setiap fungsi global bisa diganti (semantic interposition)
  dan tidak meng-inline satu pun.
- **Thread game**: 12,7% tidur (menunggu render). Sisa overhead: timebase guest
  lewat `steady_clock`/`clock_gettime` tiga kali per `OSGetTime` (~5â€“6%),
  salinan konteks CPU untuk alarm yang belum jatuh tempo (`memmove` 3,8%).
- **Loading sebelum pertarungan (54â€“70 dtk) dan cutscene (71â€“80 dtk)**: thread
  render 97â€“99% sibuk tetapi perintah + draw GPU hanya ~80 ms dari 1.850 ms per
  60 frame; sisanya belum terbaca (build 12 mencatat waktu per jenis paket).
- **Splash**: teks boot `GITHUB | NX-MOD | WII-NX` (~0,5 dtk), lalu layar hitam
  ~7,5 dtk selama game memuat (tidak ada present dari 1,2 dtk sampai 8,7 dtk),
  lalu layar strap Wii (`cBootStrap`, vtable `0x804AAAB0`, `move()` di
  `0x80032C70`; tahan 1.200 frame atau tombol setelah 60 frame).

## Build ke-12 (belum diuji)

- **Splash pemain** (`splashscreen.jpg` â†’ `tools/make-splash.ps1` â†’
  `splash.rgba` 1280x720 RGBA di folder game SD): tampil sejak boot dengan
  framebuffer libnx (menggantikan teks), tetap di layar sampai deko3d
  mengambil alih, lalu dilapis di atas setiap frame (overlay `scale 0` =
  direntang layar penuh) sampai layar strap selesai, kemudian memudar 0,4 dtk.
  Tanpa file, teks boot kembali.
- **Layar strap Wii dilewati**: native `Basara2_BootStrapMove` (0x80032C70)
  menjalankan state yang sama lewat vtable, dengan "tombol ditekan" sejak frame
  pertama langkah 1 (counter = 1200, fade-in dibalik), jadi alur game sama
  persis seperti setelah menekan A.
- **Frameskip otomatis** (menu GRAPHIC, bawaan Auto): bila satu frame memakan
  thread render > 16 ms sementara thread game menunggu, frame berikutnya dibaca
  tetapi tidak digambar (tanpa konversi vertex, draw GPU, salinan EFB, present);
  tidak pernah dua berturut-turut. Panel statistik menampilkan `skip N`.
- **Renderer**: `-fno-semantic-interposition` untuk pustaka core/format/accel;
  layout atribut dan rencana konversi vertex disimpan per tabel VAT (bukan
  dihitung ulang per draw); konversi per atribut dengan pembaca yang dipilih
  sekali; buffer ekspansi indeks hanya tumbuh; `guest_bytes` lewat page table
  dulu. Test host GX (6) lulus.
- **Thread game**: timebase guest langsung dari `CNTPCT_EL0`; alarm deferred
  keluar dini bila kepala antrean belum jatuh tempo (tanpa menyalin konteks).
- **Diagnosis**: baris `gx-native: by kind:` per 60 frame (FIFO, display list,
  salinan tekstur, salinan display, present, frame tak digambar).
- NRO: SHA-256 `279410724ed1â€¦`, simbol di `output/builds/279410724ed1/`.
  Diperiksa di ELF: `RunDraw` tidak lagi memanggil `Be16`/`AttrType`/
  `PackedAttrSize` per draw, `ConvertVertices` hanya memanggil `ReadColor`,
  `PPC_Mftb` membaca `cntpct_el0`, dan semua hook baru terhubung. Patch 0005
  (10 berkas); 0001â€“0005 terpasang bersih dan menghasilkan pohon yang identik.
- Di kartu SD dibutuhkan juga `games/basara2-nx/splash.rgba` (3,5 MB).

## Uji ke-12 (build ke-12): splash jalan, thread render tidak lagi penghambat utama

Log `testing_logs/run12/` (boot.log 160 detik, profil 29 detik saat bertarung),
3 capture di `run12/album`. Overlay Horizon OC: CPU 1020 MHz beban 91%, GPU
307 MHz beban 65%.

- **Splash**: dibaca 142 ms setelah boot; layar strap dilewati (state 0 di
  8,6 dtk, "skipped at step 1", state 2 di 8,8 dtk); splash hilang di 9,2 dtk.
- **Pertarungan**: 60 frame per 1,0â€“2,3 dtk (26â€“60 fps; satu segmen 6.750
  draw/frame tepat 60 fps). Thread render kini **menganggur 37%** (sebelumnya
  ~5%): `ConvertVertices` 15,5% â†’ 6,4%, `RunDraw` 28% â†’ 20,5%. Thread game
  hampir tidak pernah menunggu render (tunggu frame 0 ms), jadi penghambatnya
  kini **thread game** (~25 ms kerja per frame) plus kuantisasi retrace: frame
  di atas 16,7 ms tampil 30 fps, di atas 33,3 ms 20 fps (capture: 20 FPS 57 ms).
  Thread game tidur 22% menunggu retrace.
- **Overhead thread game yang tersisa**: `OSSleepThread` memformat jejak dengan
  `snprintf` di setiap tidur, dan `SwitchTraceRing` memanggil `snprintf` +
  `clock_gettime` di setiap baris; early-out retrace VI masih lewat
  `steady_clock`. Reverb AXFX (`func_80376514`, setelah `AXFXReverbHiExpInit`)
  ~2%. `PpcFmaddsInline` (fmadds akurat) tidak di-inline, ~2%.
- **Loading sebelum pertarungan** (59â€“75 dtk): ~60 fps; `present` 900 ms per
  60 frame karena `frame_end` menunggu fence GPU (beban GPU layar loading),
  frameskip melewati 25â€“27 frame per 60. Tidak memperlambat loading.
- Satu jeda 7 dtk (150 dtk) saat trace GX pertarungan ditulis ke kartu SD
  (diagnosis otomatis, sekali per sesi).

## Build ke-13 (belum diuji)

- **Menu GRAPHIC baru**: Anti-aliasing (Mati/FXAA, pass pasca-proses di
  present), Penajaman layar (Mati/Rendah/Tinggi, unsharp mask), Filter tekstur
  (Bawaan/Bilinear/Nearest), Anisotropic filtering (Matiâ€“16x), Detail tekstur
  LOD (Normal/Tajam/Sangat tajam/Halus/Sangat halus), Cek perubahan tekstur
  (Akurat/Cepat: dicek ulang tiap 4 frame, tanpa hash penuh), Frameskip
  (Mati/Auto/Selalu). Tersimpan di `port_settings.ini`.
- **Breakpoint GX seperti hardware**: thread game dan render sama-sama
  menganggur ~35% di pertarungan (sampel `clock_gettime`/VI/alarm di thread
  game ternyata sebagian besar loop idle scheduler), tanda keduanya saling
  menunggu. Breakpoint dikirim saat thread render *kosong*, jadi juga menunggu
  perintah frame berikutnya yang sudah diantrekan game. Kini antrean diberi
  tanda saat `GXEnableBreakPt`, dan breakpoint terpicu begitu semua paket
  sebelum tanda itu selesai (`WiinxGxRenderMark`/`WiinxGxRenderReached`).
- **Thread game**: jejak tidur dan ring trace tanpa `snprintf`/`clock_gettime`;
  early-out retrace VI dari `CNTPCT_EL0`.
- **Jeda 7 dtk di 144â€“151 dtk**: waktu perintah 23x normal dengan draw lebih
  sedikit; dugaan: atribut terindeks dicari satu per satu (jendela array gagal
  dipetakan). Log `by kind` kini menghitung pencarian satu per satu itu.
- **Thread render**: jendela memori array vertex disimpan per array (bukan
  lookup per draw), penyalinan atribut per ukuran tetap.
- **Diagnosis**: `gx-tex:` per 60 frame (tekstur yang di-hash penuh setelah
  invalidate).
- MSAA belum: EFB perlu di-resolve sebelum setiap salinan EFB (efek, bayangan);
  untuk SSAA pilih resolusi handheld 1920x1080.
- NRO: SHA-256 `7a803fd06a1fâ€¦`, simbol di `output/builds/7a803fd06a1f/`.
  Diperiksa di ELF: `GXEnableBreakPt` mengambil tanda antrean, breakpoint
  memeriksa `WiinxGxRenderReached` (2 tempat), opsi grafis dibaca di sampler,
  cek tekstur dan present, `post_present` dipanggil dari present. Test host GX
  (6) lulus. Patch 0005 (13 berkas); 0001â€“0005 terpasang bersih dan menghasilkan
  pohon yang identik.

## Uji ke-13 (build ke-13): macet di splash

Log `testing_logs/run13/` (boot.log berhenti di 1,3 dtk karena tidak sempat
di-fsync; `crash_noframes.txt` dan `crash_stuck.txt` dari watchdog).

- **Macet**: sejak 1,3 dtk tidak ada lagi pergantian thread guest (ring trace
  berhenti), watchdog: "no frame drawn for eight seconds", lalu "the guest
  stayed in 0x80363788 for ten seconds". Penyebab: early-out retrace VI di
  build 13 membandingkan `CNTPCT_EL0` (ns sejak boot konsol) dengan tenggat
  dari `steady_clock`, padahal `clock_gettime` libnx menambahkan detik RTC saat
  proses mulai. Setiap retrace tampak belum jatuh tempo, tidak ada yang dikirim
  dari safe point, dan game yang menunggu retrace dalam loop tidak pernah
  keluar. Diperbaiki: selisih kedua jam diambil sekali.
- **Kedipan hitam di splash**: log "presenting from 1920x1080 images" ternyata
  pembuatan swapchain, bukan present. Begitu deko3d mengambil layar (1,2 dtk),
  framebuffer splash dilepas, dan tidak ada present sampai frame game pertama
  (~8,7 dtk): beberapa detik hitam di antara dua tampilan splash.

## Build ke-14 (belum diuji)

- Perbaikan macet di atas (`vi.cpp`).
- Splash dipresent sekali tepat saat deko3d mengambil layar (`initialize()`,
  dipanggil GXInit sebelum thread render ada): tidak ada lagi layar hitam.
- **Tab bahasa (LANGUAGE)**: English (bawaan), Bahasa Indonesia, æ—¥æœ¬èªž,
  Ð ÑƒÑÑÐºÐ¸Ð¹ untuk seluruh menu, panel statistik dan pesan. Teks di
  `native/basara2_menu_text.inc` (tabel per `TextId`, urutan diperiksa saat
  kompilasi). Font: `tools/make-menu-font.ps1` merender glyph yang dipakai
  (407: ASCII, Kirilik, Jepang) dari Yu Gothic UI Semibold menjadi atlas alpha
  `native/basara2_menu_font.inc` (git-ignored), dijalankan otomatis oleh
  `build-basara.sh` lewat interop WSL bila teksnya lebih baru. Tanpa atlas,
  font konsol (ASCII). Menu kini digambar 2x (960x520), tampil 100% handheld
  dan 150% docked (overlay `scale` >= 100 = persen, difilter).
- NRO: SHA-256 `693602d773ebâ€¦`, simbol di `output/builds/693602d773eb/`.
  Diperiksa di ELF: early-out VI menghitung selisih jam sekali (guard statis,
  `steady_clock` lalu `cntpct_el0`), `initialize()` memanggil
  `SwitchBootSplashRelease`, `initialize_screen`, lalu `present_now`; teks dan
  atlas font menu ada. Patch 0005 (13 berkas); 0001â€“0005 terpasang bersih dan
  menghasilkan pohon yang identik.

## Uji ke-14 (build ke-14): jalan lagi, thread game kini penghambatnya

Log `testing_logs/run14/` (boot.log 140 dtk, profil 30 dtk), 3 capture.

- Game jalan; strap dilewati di 8,6 dtk, splash memudar ke hitam 8,6â€“9,1 dtk:
  "kedipan hitam" yang tersisa adalah pudaran ke hitam itu, sebelum layar game.
- **Pertarungan**: 60 frame per ~1,98 dtk (30 fps) dengan thread render sibuk
  ~45% (render 50% di panel, tunggu render 0 ms); capture puncak 21â€“22 FPS,
  frame terlama 50 ms, CPU game 79â€“81%. Jadi kini **thread game** penghambatnya
  (~38 ms kerja per frame di adegan terberat), ditambah kuantisasi retrace:
  frame 20â€“33 ms tampil 30 fps, di atas 33 ms 20 fps. Menurunkan kualitas
  render tidak menaikkan FPS lagi.
- Profil thread game: tidur 21%, layanan safe point/VI/alarm/audio ~15%
  (sebagian besar di loop idle), sisanya kode game yang tersebar rata.

## Build ke-15 (belum diuji)

- **Sinkron frame "Cepat"** (tab GRAPHIC, bawaan Cepat): VI bertanya ke game
  sebelum tiap retrace (`WiinxViHoldRetrace`, patch 0005); `basara2_gxbreakpt`
  menahannya selama frame belum selesai (token draw sync belum datang atau
  breakpoint belum tercapai), paling lama 40 ms, dan hanya bila game sedang
  membuat frame (token terakhir < 150 ms). Retrace yang ditahan dikirim begitu
  frame selesai dan retrace berikutnya dihitung darinya: frame 38 ms jadi ~26
  fps (bukan 20), frame 20â€“25 ms jadi 40â€“50 fps (bukan 30). Pilihan "Wii
  (vsync)" mengembalikan perilaku lama.
- **Preset grafis**: Very Low / Low / Medium / High / Ultra (resolusi kedua
  mode, AA, penajaman, filter, anisotropi, LOD, cek tekstur, frameskip);
  setelan yang tidak cocok tampil "Custom".
- **Splash**: memudar 0,5 dtk *di atas* frame game (pass blending,
  `blend_picture`; overlay punya field `alpha`), bukan ke hitam; **progress
  bar** loading di bawahnya (waktu sejak boot dibanding durasi boot sebelumnya
  di `splash_time.txt`, maks 97% sampai layar strap). Selama game belum
  mempresent, thread render mempresent splash sendiri 30 kali per detik
  (`WiinxPortMenuIdlePresent`) supaya bar bergerak. Slot overlay 6.
- Tidak ditambahkan: "draw distance". Renderer menganggur separuh waktu, jadi
  memotong objek di renderer tidak menaikkan FPS; jarak gambar milik game
  sendiri belum ditemukan.
- NRO: SHA-256 `6229597affc3â€¦`, simbol di `output/builds/6229597affc3/`.
  Semua hook baru terhubung di ELF. Patch 0005 (13 berkas); 0001â€“0005
  terpasang bersih dan menghasilkan pohon yang identik.

## Uji ke-15 (build ke-15, preset Very Low): logika lebih cepat, tampilan separuhnya

Log `testing_logs/run15/`, 5 capture.

- **FPS logika game** (frame per 60 salinan display): pertarungan 25â€“48 fps
  (run 14: 20â€“30), adegan ringan 60; video intro ~50. Sinkron frame "Cepat"
  bekerja (retrace ditahan sampai frame selesai).
- Tetapi preset Very Low memakai frameskip "Selalu": separuh frame tidak
  ditampilkan, jadi panel menunjukkan 12â€“24 FPS, padahal render hanya 6â€“41%
  sibuk. Frameskip tidak berguna selama thread game yang lambat.
- Thread game tak lagi menganggur, tetapi selama retrace ditahan setiap safe
  point mengambil jalur penuh VI (salin konteks, kunci VI yang berebut):
  `VI_HLE_ProcessRetracesDeferred` 5,8%, `svcArbitrateLock` 3,5%, `memmove`
  3,3%, `IncrementSchedulerDisableCount` 2% dan lain-lain, ~20%.
- Video (cutscene/intro): CPU game 100%, render 6%: dekoder video game
  (kode terjemahan) di thread game.

## Build ke-16 (belum diuji)

- Early-out VI untuk retrace yang sedang ditahan (tanpa salin konteks dan
  kunci).
- Preset Very Low: frameskip Auto (bukan Selalu).
- Panel statistik: "FPS x (game y)" = frame tampil dan frame logika game.
- NRO: SHA-256 `8394bc1238e7â€¦`, simbol di `output/builds/8394bc1238e7/`;
  patch 0005 (13 berkas) terverifikasi.

## Uji ke-16 (build ke-16): makin tidak stabil

Log `testing_logs/run16/`, 7 capture.

- Setelan pemain masih frameskip 2 ("Selalu", dari preset Very Low lama): yang
  tampil separuh frame game (17 dari 36, 23 dari 46 pada video).
- Frame terlama 100â€“110 ms. `WiinxViHoldRetrace` 2% dan
  `Basara2FramePacingFast` 1,2% swa-waktu: hook penahan retrace dipanggil
  jutaan kali dari loop idle dan dari `VIGetRetraceCount` yang dipoll game.
  Retrace ditahan justru saat game *menunggu* retrace itu (frame berikutnya
  belum selesai karena breakpoint frame sebelumnya terlambat), sehingga
  keduanya saling menunggu sampai batas 40 ms.

## Build ke-17 (belum diuji)

- Retrace hanya boleh ditahan dari safe point (game sedang menghitung);
  loop idle, getter VI dan rescue selalu mengirimnya, dan retrace yang ditahan
  lalu dikirim jalur mana pun dihitung ulang dari saat itu.
- Frameskip "Selalu" dihapus (nilai 2 tersimpan menjadi Auto).
- NRO: SHA-256 `ce3a94b81b5câ€¦`, simbol di `output/builds/ce3a94b81b5c/`;
  patch 0005 terverifikasi.

## Uji ke-17 (build ke-17): membaik; profil ternyata bias

Log `testing_logs/run17/`. Video 47â€“48 fps (CPU game 100%), menu 60 fps;
pertarungan ramai masih lambat (OC maksimum: cukup mulus).

- **Bias sampler PC**: watchdog meminta safe point lalu langsung mengambil
  sampel PC thread game, jadi sampel di tick genap jatuh di safe point itu
  sendiri. Profil penuh: layanan OS/VI 26%; hanya tick ganjil
  (`pcprof.py --odd`): **4,5%**. Profil yang benar: kode game terjemahan 61%,
  helper float/paired-single 12% (`PpcFmaddsInline` 3,9%, 244 byte di luar
  baris), jalur lambat memori 6%, runtime lain 6%, tulis FIFO GX 4%.
  Fungsi terpanas: skinning `func_801657C4`/`8016574C`/`80165844` (~9,5%,
  psq terkuantisasi GQR6), `func_8002A0A8`, dan `func_803F8A9C` (jalur video:
  123 `lfs`, 56 `fmadds`).
- Rencana optimasi translator/runtime: PLAN.md Fase 5b.

## Build ke-18 (belum diuji)

- 5b.0: sampel PC diambil sebelum meminta safe point.
- 5b.1: float tunggal cepat di Switch (`MKW_FAST_SINGLE_FLOAT`): `fmadds`
  dkk. dan `fmuls` tanpa pembulatan 25-bit/koreksi tie (selisih â‰¤ 1 ulp);
  semua shard dikompilasi ulang.
- 5b.2: tulis FIFO GX lewat buffer 512 byte.
- 5b.3: log `[mem] slow path` tiap 10 dtk (wilayah alamat yang lewat jalur
  lambat).
- NRO: SHA-256 `067c13bf420câ€¦`, simbol di `output/builds/067c13bf420c/`.
  `PpcFmaddsInline` kini 56 byte (sebelumnya 244). Patch 0005 (15 berkas)
  terverifikasi.

## Uji ke-18 (build ke-18): masih slowmo, audio kresek

Log `testing_logs/run18/`. Pertarungan masih slowmo; video FPS tinggi tetapi
slowmo dengan suara kresek, begitu juga gameplay.

- **Audio**: dicampur game sendiri (AX, reverb AXFX, dekode ADX) di thread
  game; `Audio_HLE_Tick` membuang waktu yang tidak terkejar (catch-up mati),
  jadi saat thread game kewalahan blok audio hilang (kresek) dan video, yang
  mengikuti jam audio, melambat. Akar masalah: kecepatan thread game.
- **Log `[mem] slow path`**: 5â€“9 juta akses per detik ke RAM biasa (MEM1
  0x80/0x81, MEM2 0x90) lewat `ReadResolvedFallback`/`WriteResolvedFallback`.
  Profil (sampler tak bias): kedua fallback 15,5% thread game (termasuk biaya
  penghitung diagnosisnya), helper float 7,6% (turun dari 12%), kode game 53%.
  Penyebab: di Switch `ResolveRangeHost` selalu null (tanpa tampilan flat),
  sehingga setiap akses "resolved" memanggil fallback out-of-line; `psq` load/
  store juga selalu lewat `Memory::Read64/Write64`.

## Build ke-19 (belum diuji)

- 5b.3: `ResolveRangeHost` di Switch memakai bias tabel halaman 1 MiB
  (readable tanpa EFB tertunda, writable tanpa kode, MMIO tanpa bias): rentang
  dalam satu halaman menjadi penunjuk host langsung. `ReadResolved*`/
  `WriteResolved*` mencoba jalur cepat inline sebelum fallback.
- `psq` load/store float memakai penunjuk host dari tabel halaman dan dipaksa
  inline.
- Semua shard dikompilasi ulang.
- NRO: SHA-256 `43a75dd62babâ€¦`, simbol di `output/builds/43a75dd62bab/`.
  Ukurannya naik dari 112 MB ke 153 MB karena jalur cepat ter-inline di puluhan
  ribu situs akses memori; kode yang lebih besar bisa membebani cache instruksi,
  jadi dampak bersihnya harus diukur di Switch. Patch 0005 (17 berkas)
  terverifikasi.

## Uji ke-19 (build ke-19): jauh lebih baik, masih slowmo di clock bawaan

Log `testing_logs/run19/`. Di clock bawaan (CPU 1020 MHz, GPU 307 MHz)
pertarungan 30â€“50 fps logika dengan jeda sesekali (13â€“20 fps), masih slowmo dan
kresek; dengan OC (CPU 1785, GPU 760) lumayan lancar. Video ~54â€“56 fps logika,
masih slowmo/kresek di clock bawaan.

- `[mem] slow path`: 0 (build 18: 5â€“9 juta/detik).
- Profil thread game: kode terjemahan 74%. Teratas `func_8016574C` 4,4%,
  `func_801657C4` 4,1%, `func_803F8A9C` (video) 4,0%, `func_80165844` 3,7%,
  `func_8002A0A8` 3,6% (uji tabrakan; memanggil PSVECSubtract/Dot/Cross
  terjemahan, Â±1,7% lagi), `gx_native::write` 2,8%. Ketiga fungsi 0x80165xxx
  adalah kernel skinning paired-single tulisan tangan; bersama helper psq yang
  dipanggilnya (load/store GQR6 berpasangan dengan scale â‰  0 selalu ke jalur
  out-of-line) Â±16% thread game.
- Controller: Joy-Con yang dilepas dari konsol saat bermain tidak tersambung
  lagi. Log hanya `kpad chan=0`; perubahan gaya pad belum dicatat.

## Build ke-20 (belum diuji)

- **Satu folder**: semua di `sdmc:/switch/basara2-nx/` (satu NRO, `disc/`,
  `system/` dengan `nand/`, `bootstrap/`, `config/`, plus `logs/`, `cache/`,
  `screenshots/`, `save_backup/`, `port_settings.ini`, `splash.rgba`).
  `switch_layout.h` (patch 0005): layout bersama yang lama tetap ada di balik
  `WIINX_SHARED_LAYOUT`. Saat mulai, `MigrateLegacy` me-rename isi
  `sdmc:/wii-nx/system`, `sdmc:/wii-nx/config` dan
  `sdmc:/wii-nx/games/basara2-nx` (kecuali `.nro`) ke folder baru, entri yang
  sudah ada tidak ditimpa. `basara2_heapcheck.cpp` (jalan saat static init)
  menulis ke folder baru. Staging `output/sdmc/switch/basara2-nx/`.
- **Controller**: hold type horizontal; satu Joy-Con miring menjadi pad
  sendiri (tombol wajah, SL/SR â†’ L/R, Minus/stick dipetakan ke posisi pad
  penuh; Joy-Con kanan memakai stiknya sebagai stik kiri). Setiap perubahan gaya
  pad dicatat di `boot.log` (`[input] player N: ...`). Setelah satu detik tanpa
  controller sama sekali (Joy-Con dilepas, controller mati) layar controller
  sistem (`hidLaShowControllerSupport`, 1 pemain) muncul seperti game Switch.
  CONTROLLER â†’ "Atur controller (2 pemain)" membuka layar yang sama untuk 2
  pemain (hook `WiinxPortMenuControllers`). Pemain N = channel Wii N (Wii
  Remote + Classic Controller), jadi pemain 2 memakai controller kedua.
- NRO: SHA-256 `a6fb17bc0b52â€¦`, simbol dan NRO di `output/builds/a6fb17bc0b52/`.
  Patch 0005: 20 berkas, terverifikasi.

## Build ke-21 (belum diuji)

- 5b.4: `native/basara2_skinning.cpp` menggantikan ketiga kernel skinning
  (normal s16 GQR6 0x8016574C, posisi float 0x801657C4, matriks campuran dari
  locked cache 0x80165844) dengan C++ native: GQR dibaca sekali per panggilan,
  memori lewat penunjuk host per vertex/matriks (`ResolveRangeHost`), lane
  `ps_mul`/`ps_madds` sama persis (termasuk `ps_mul` per lane di 0x8016574C),
  register akhir ditulis seperti kode aslinya. Analyzer translator memberi
  ketiganya kontrak "complete context" (indeks register dinamis), jadi
  pemanggilnya menyinkronkan konteks penuh: biaya per panggilan, bukan per
  vertex. Translate ternyata inkremental (hanya shard yang berubah: 16 langkah,
  Â±10 menit). NRO `373e2af36fcaâ€¦` (`output/builds/373e2af36fca/`).

## Build ke-22 (belum diuji)

Build 21 ditambah:
- 5b.7: `native/basara2_synth.cpp` menggantikan 0x803F8A9C, langkah
  matrixing sintesis audio dekoder film (31 dot product 32 float + satu jumlah,
  uji 19: 4,0% thread game) dengan NEON. Urutan penjumlahan berbeda dari
  aslinya (bit terakhir bisa beda; hanya audio).
- Audio (patch 0005, `audio_backend.cpp`): wavebuf yang dimulai setelah
  renderer kehabisan data diberi fade-in 2 ms (klik/kresek berkurang), dan
  `[audio] ... dropped ring-full underruns` dicatat tiap 10 detik di
  `boot.log` (sebelumnya hanya dengan dev logging), supaya uji berikutnya
  menunjukkan apakah kresek berasal dari underrun atau blok yang dibuang.
- NRO `d024220f7c1dâ€¦` (`output/builds/d024220f7c1d/`), patch 0005 (21 berkas) terverifikasi.

## Uji ke-20 (build ke-22): sedikit lebih baik, masih slowmo dan kresek

Log `testing_logs/run20/` (clock bawaan, CPU 1020 / GPU 307 MHz).

- Migrasi folder berjalan: `sdmc:/wii-nx/` hilang, isinya (disc, `system/nand`,
  config, log) ada di `sdmc:/switch/basara2-nx/`. Model karakter tetap benar
  dengan skinning native.
- Pertarungan: FPS game 25â€“35, "CPU game 99%", render 67â€“72%.
- **Audio**: output tepat real time (64.000 sampel/detik = 32 kHz stereo),
  dalam 200 detik hanya 7 underrun dan 43 blok dibuang. Kresek bukan dari
  jalur output, tetapi dari game sendiri yang terlambat men-decode/mengisi
  stream audionya karena thread game terlalu lambat. Obatnya kecepatan
  thread game.
- Profil (30 s pertarungan): ketiga kernel skinning native masih Â±9,7%
  (dari Â±14,7%), karena helper elemen tidak ter-inline dan bercabang per
  elemen. Thread game menunggu thread render di `gx_native::end_frame` (4 dari
  30 sampel stack: satu frame dalam antrean). Lock `malloc` direbut dengan
  thread render (alokasi node `std::deque` per 8 paket GX; `svcArbitrateLock`
  1,1%), dan `std::call_once` mengunci mutex di setiap paket.
- Kelas instruksi host di fungsi terjemahan teratas: load/store 30%, ALU 26%,
  spill stack 16%, tabel halaman Â±14%, float 10%. Akses memori guest = dua load
  berantai (bias tabel halaman, lalu datanya). Fungsi terjemahan teratas kini
  hanya Â±2,6%: profil datar, sisa percepatan harus sistemik (lihat PLAN 5b.8).

## Build ke-23 (belum diuji)

- Skinning native: loop menjadi template per tipe elemen GQR (s16/u16/s8/u8/
  float; kombinasi lain dibaca saat jalan), dipilih sekali per panggilan,
  semua helper inline.
- Renderer (patch 0005): dua frame boleh antre di thread render (sebelumnya
  satu); antrean paket menjadi ring buffer yang dialokasikan sekali (bukan
  `std::deque`); `call_once` per paket diganti flag atomik.
- Profiler: setiap sesi ke file sendiri (`pcsamples.bin`, `pcsamples_2.bin`,
  ...; dicatat `[profiler] session N`); profil otomatis untuk layar loading
  (draw < 800 per frame dan thread game < 15% idle dua laporan berturut,
  berhenti saat draw pertarungan mulai) dan untuk video pertama (dipicu
  `basara2_synth.cpp`), selain pertarungan.
- NRO `51c135e8d949â€¦` (`output/builds/51c135e8d949/`), patch 0005 (21 berkas) terverifikasi.

## Uji ke-21 (build ke-23): pertarungan naik, video dan layar sebelum tempur lambat

Log `testing_logs/run21/` (clock bawaan). Tiga profil otomatis:
`pcsamples.bin` (detik 19, video intro: tertangkap heuristik "loading"),
`pcsamples_2.bin` (detik 62-92, layar peta/potret sebelum tempur),
`pcsamples_3.bin` (pertarungan).

- Pertarungan: FPS game Â±37 (25-35 di uji 20), CPU game 100%, render 82%.
  Skinning native turun ke 5,7% (dari 9,7%). Teratas kini uji tabrakan
  0x8002A0A8 + PSVECSubtract/Cross (Â±6,8%).
- **Video** (intro, layar peta; 2 draw per frame, CPU game 100%, 49-55 fps):
  `func_80407CD4` 37,5% thread game = konversi YUV 4:2:0 â†’ tekstur GX RGBA8
  pemutar video (tabel float, `ps_add`, store u8 lewat GQR4). Fungsi 0x8041xxxx-
  0x8042xxxx lainnya (9,5%, 8,5%, 5,7%, ...) kemungkinan dekoder MPEG-nya.
- **Layar sebelum tempur** (potret karakter, 71 draw, CPU game 9%, render 91%,
  51-53 fps): present Â±19 ms per frame, thread render menunggu fence GPU 57%,
  padahal GPU hanya 5 draw per frame. Penyebab: pacing "Cepat" menahan retrace
  sampai frame tergambar, dan "tergambar" baru setelah present yang menunggu
  vsync. VI lalu menggeser jadwal retrace ke "sekarang" setiap kali tertahan,
  sehingga setiap periode bertambah sebesar tahanannya (Â±52 fps). Layar yang
  majunya per frame jadi lebih lama: ini "loading" yang terasa lambat.
- Timer "GPU at frame end" mengukur tempat yang salah (`gx_frame_done`, bukan
  tunggu fence di `dk::present()`).

## Build ke-24 (belum diuji)

- `native/basara2_movie.cpp`: 0x80407CD4 (YUV â†’ RGBA8 bertile) native. Tabel,
  penjumlahan dan urutannya sama dengan aslinya (bit texel sama), memori lewat
  penunjuk host per baris.
- VI (patch 0005): setelah retrace ditahan, jadwal digeser ke "sekarang" hanya
  bila tahanannya lebih dari setengah periode; tahanan pendek mengikuti grid
  60 Hz.
- Renderer: tunggu fence GPU di `dk::present()` dihitung dalam "for the GPU at
  frame end".

## Build ke-26 (belum diuji; NRO `edb5a68eababâ€¦`, `output/builds/edb5a68eabab/`)

- `native/basara2_mpeg.cpp`: decoder blok DCT MPEG-1 pemutar video native.
  0x804232D4 (blok non-intra, 9,5% thread game saat video di uji 21) dan
  0x8041C674 (blok intra dengan DC, 8,5%). Aslinya: dispatch lewat jump table
  256 entri (0x80504978 / 0x80504178) ke 86 handler yang menggabungkan kode
  pendek; versi native mendekode kode yang sama dengan tabel VLC milik konteks
  decoder (+2448..+2472, escape run 64), dekuantisasi dan prescale IDCT yang
  sama (`(2L+1)qW>>4` / `2LqW>>4`, `(x-1)|1`, `(x*p+1024)>>11`), pembaca bit
  register demi register, field scratch blok (+0..+12) ditulis seperti handler
  generik aslinya, nilai kembali (posisi terakhir, negatif bila bukan yang
  pertama) dan status bitstream (+2432..+2444) sama.

## Uji ke-22 (build ke-26): video lancar, layar potret sebelum tempur dibatasi GPU

Log `testing_logs/run22/` (clock bawaan). Video (cutscene) kini lancar dengan
konversi YUV dan decoder MPEG native.

- Layar potret sebelum tempur: masih slowmo, video tertinggal dari audionya.
  Dengan timer present yang diperbaiki: GPU Â±1100 ms per 60 frame (Â±19 ms per
  frame) di layar ini, Â±21 ms per 60 frame di pertarungan. 71 draw GX (5 draw
  GPU) per frame di 1280x720: batas fill-rate GPU 307 MHz (lapisan layar
  penuh), bukan CPU (thread game 9%).
- Pertarungan: profil datar. Teratas uji tabrakan 0x8002A0A8 + PSVECSubtract/
  Cross (Â±7,5%), `gx_native::write` 3,6%, skinning Â±6%.

## Build ke-27 (belum diuji)

- **Resolusi dinamis** (`basara2_portmenu.cpp`, `WiinxPortMenuEfbSize`):
  resolusi render turun ke 75% lalu 55% saat thread render menunggu GPU lebih
  dari 12 ms per present, naik lagi setelah tiga laporan di bawah 5 ms
  (dicatat `[menu] dynamic resolution`). Pertarungan (dibatasi CPU) tetap
  resolusi penuh.
- **Menu utama sebelum splash** (`WiinxBootMenu`, hook baru di `main.cpp`,
  patch 0005): Mulai game, Pengaturan (panel menu kustom, semua tab dan
  bahasa, bisa disentuh), Update game, Keluar; stik, D-pad atau sentuhan; latar
  `main-menu.rgba` (`tools/make-menu-art.ps1`), musik `main-menu.mp3` (mpg123 +
  audout, `basara2_startmenu_io.cpp`). Update: rilis terbaru repo GitHub
  (`system/config/update.ini`) lewat libcurl + mbedTLS dengan `system/cacert.pem`.
  Library dari portlibs (`switch-curl`, `switch-mbedtls`, `switch-zlib`,
  `switch-mpg123`, dipasang dengan `dkp-pacman`) di-link lewat
  `switch/basara2-nx/link_libraries.txt` (cmake/game, patch 0005). Jam bar loading
  splash mulai saat game dimulai (`Basara2SplashRestartClock`).

## Build ke-28 (belum diuji; NRO `fb29be647689â€¦`, `output/builds/fb29be647689/`, patch 0005 22 berkas)

- `native/basara2_collision.cpp`: 0x8002A0A8 (segmen Ã— segi empat, dengan
  PSVECSubtract/Dot/Cross/Add di dalamnya) native, konstanta dan urutan operasi
  float sama, termasuk word stack yang ikut tersimpan ke out+12.

## Uji ke-23 (build ke-28): menu utama jalan, resolusi dinamis berosilasi

Log `testing_logs/run23/`.

- Menu utama tampil (musik 48 kHz, Pengaturan dibuka dan ditutup, Mulai game
  lanjut ke splash). Latar: kolom kiri (seperlima kiri gambar diregangkan)
  ikut membawa logo, jadi logo tampak dobel.
- Update gagal: `releases/latest` GitHub tidak memuat prerelease (v0.28-alpha),
  jawabannya 404 ("HTTP response code said error").
- Resolusi dinamis: turun ke 75% (GPU 15-22 ms per frame di 100%, 0,3 ms di
  75%), naik lagi tiga detik kemudian, berulang; tiap ganti ukuran tersendat
  (frame terlambat sampai 251 ms; panel "FPS 25 (game 60)").
- Pertarungan: uji tabrakan native tidak lagi muncul di atas; thread game
  10% idle.

## Build ke-29 (belum diuji; NRO `db53092cf7a1â€¦`, patch 0005 23 berkas)

- Penerjemah (patch 0005, `FunctionTranslator.cs`): anggaran inlining fungsi
  daun dinaikkan (callee sampai 80 instruksi guest, dari 56; pertumbuhan
  pemanggil 120%, dari 50%). Translate dan semua shard dibangun ulang.
- Resolusi dinamis: naik lagi hanya setelah tertahan 20 s; naik yang langsung
  turun lagi dalam 10 s melipatgandakan tahanan (sampai 5 menit); semenit di
  100% mengembalikannya ke 20 s.
- Menu utama: kolom kiri latar dari kertas polos kiri atas (tanpa logo);
  update memakai `releases?per_page=1` (prerelease ikut).

## Uji ke-24 (build ke-29): pertarungan sebagian besar 55-60 fps di clock bawaan

Log `testing_logs/run24/`. Resolusi dinamis stabil (turun sekali, naik lagi
setelah 20 s). Sepanjang sesi, FPS per laporan: menu dan peta 60, pertarungan
sebagian besar 55-60, turun ke 35-50 di bagian ramai. Saat turun, thread
render (core sendiri, CPU) 84-97% sibuk (`RunDraw` 16%, `ConvertVertices` 7%,
`memmove` 5%, `draw_staged` 5% sampelnya); GPU ringan (17-35 ms per 60 frame).
Thread game 27% idle di pertarungan. Pemain: lancar dengan OC (GPU 768 MHz),
kamera terbalik dari yang diharapkan.

## Build ke-30/31 = v0.1.0 (belum diuji; NRO `8ad86e3fc813â€¦`, patch 0005 23 berkas)

- GRAPHIC: Batas FPS 60/30 (30: setiap frame kedua tidak digambar, logika
  game tetap 60), Clock CPU (Sistem/1224/1581/1785 MHz, bawaan 1785) dan GPU
  (Sistem/460/614/768 MHz) lewat `clkrst` (pcv sebelum 8.0.0), dikembalikan
  saat "Sistem"/keluar dan diterapkan ulang setelah dock/undock; Resolusi
  dinamis On/Off; Upscale Off/Bilinear/Bilinear + Sharpen/FSR 1 Performance/
  FSR 1 Quality (skala render 2/3 atau 1/2; FSR 1 = shader EASU di present,
  `dk_gx_renderer_switch.cpp`, kembali ke blit bila shader tidak terkompilasi).
- CONTROLLER: kamera kiri/kanan dan atas/bawah (stik kanan), bawaan dibalik
  dari arah game (`WiinxPortMenuStickInvert`, patch 0005).
- Menu kustom dibuka dengan Minus + Plus (dulu L + R + Minus + Plus); Plus/Minus
  ditahan 120 ms sebelum sampai ke game, sehingga menekan keduanya tidak
  mem-pause game, tekan singkat tetap sampai.
- Menu utama: latar dengan tokoh di kanan dan logo dipindah ke pojok kiri bawah
  (`tools/make-menu-art.ps1`), tanpa kolom gelap; "Port by Javscode v0.1.0"
  digambar UI (setengah ukuran font menu) di kiri atas; status update di bawah
  tombol; petunjuk di kanan bawah.
- Judul NACP "Sengoku Basara 2: Heroes", versi 0.1.0 (`nro.ini` `title`/
  `version`, cmake/game patch 0005, `WIINX_GAME_VERSION` untuk menu dan updater);
  updater menganggap rilis bertag `v0.1.0`/`0.1.0` sama dengan versi berjalan.

## Uji ke-25 (build ke-31, v0.1.0): render thread penghambat di pertarungan ramai

Log `testing_logs/run25/`. Clock CPU 1785 MHz bekerja (`CPU clock 1785 MHz (the
system's 1020)` saat start; kembali ke 1020 saat "Sistem"). Pertarungan ramai
tetap 27-40 fps dengan thread render 97% sibuk (display list: 29.700 per 60
frame, 32 MB; 1.632 dari 1.822 ms per 60 frame; commands 1.106 ms, GPU draws
613 ms; GPU sendiri tidak penuh). Profil thread render: `RunDraw` 23%,
`texture_for` 16%, `ConvertVertices` 10%, `memmove` 7% (5% dari salinan
`draw_converted` ke memori GPU), `draw_staged` 5%.

## Build ke-32 (belum diuji; NRO `53f77eb1a577â€¦`)

- `texture_for` (patch 0005): memo 512 entri per frame (alamat, ukuran, format,
  palet, invalidasi, epoch salinan EFB) menghindari pembacaan memori guest,
  hash kunci dan pencarian peta untuk tekstur yang sama di draw berikutnya.
- Clock GPU: 384, 460, 614, 768 MHz (306/406 bukan langkah valid GPU Switch).
- Berikutnya (PLAN 5b.13): konversi vertex langsung ke memori GPU tanpa salinan
  `draw_converted`; cache hasil konversi display list model antar frame;
  memecah thread render (decode dan kirim GPU).

## Uji ke-26 (build ke-32): layar sebelum tempur dibatasi GPU, pertarungan dibatasi render

Log `testing_logs/run26/`. Layar potret sebelum tempur: 76 draw GX (9 draw GPU)
di 1280x720, GPU 20 ms per frame (fill-rate di 307 MHz), 48 fps, video lebih
lambat dari audio. Resolusi dinamis tidak turun karena `dynamic_res = 1`
(Mati) di `port_settings.ini` pemain. Pertarungan ramai: thread render 97%
sibuk, 27-45 fps; `cpu_clock = 0` (Sistem) tersimpan setelah pemain mencoba
opsi (clock CPU dipasang 1785 MHz bawaan, lalu diganti Sistem lewat menu).

## Build ke-33 (belum diuji)

- **Konversi vertex gabungan** (patch 0005, `command.cpp`, `vertex_stream.cpp`):
  atribut berindeks dikonversi langsung dari array ke float
  (`ConvertVerticesFused`), tanpa menyalin dulu ke buffer `mExpanded` lalu
  membacanya lagi. Opsi `SetFusedConversion` (hidup di renderer, mati di tes
  lain). Tes `gx_command_check` baru membuktikan float-nya identik dengan jalur
  lama; semua 6 tes GX lulus.
- `add_indices`: indeks segitiga ditulis lewat pointer, bukan `vector::insert`
  per segitiga (memmove 2% render).
- Menu utama: teks "Port by Javscode v0.1.0" bold, 1,5x, putih di pita gelap.
- `port_settings.stable.ini`: profil stabil (batas 30 FPS tampilan dengan logika
  game 60, CPU 1785, GPU 460, resolusi dinamis nyala, profiler mati).
- Belum dikerjakan (PLAN 5b.13): memecah thread render (butuh salinan `State`
  Â±25 KB per batch dan semua operasi GPU diteruskan berurutan; keuntungan
  perkiraan â‰¤1,4x), cache hasil konversi display list (array kulit karakter
  ditulis ulang tiap frame; hanya geometri statis yang bisa di-cache).

## Uji ke-27 (build ke-33): pertarungan dibatasi GPU, clock tidak menempel

Log `testing_logs/run27/`. CPU: `CPU clock 1785 MHz (the system's 1785)`
(Horizon OC sudah memasang 1785 sebelum game); GPU: `460 MHz (the system's 307)`
berhasil lewat `clkrst`, tetapi Horizon OC pemain tetap menunjukkan stock: sys-clk/
Horizon OC mengembalikan targetnya sendiri beberapa saat setelah clock diubah
di belakangnya. Pertarungan 40-56 fps: pada 513 s, 828 dari 1.404 ms per 60
frame menunggu GPU (presents 840 ms); resolusi dinamis turun ke 55% dan frame
kembali 60 fps dengan thread render 77% (commands 387 + GPU draws 289 ms).
Jadi di sini batasnya GPU di 1280x720 (307 MHz), bukan CPU. Pengaturan pemain:
`anti_alias = 1` (FXAA) menambah beban GPU.

## Build ke-34 (belum diuji)

- Clock lewat IPC pengelola clock (`sysclk`/`hocclk`, perintah 8 SetOverride)
  bila ada, supaya ditahan olehnya; kalau tidak, `clkrst` langsung seperti
  sebelumnya. Baca-ulang 4 detik setelah diterapkan dicatat
  (`CPU/GPU clock after 4 s: N MHz now`) untuk melihat apakah menempel.
- Ambang resolusi dinamis turun: 8 ms menunggu GPU (dulu 12 ms).
- Teks kredit menu utama: abu gelap, bold, tanpa pita latar.

## Build ke-35 (belum diuji; dua thread render)

- **Draw pipe** (patch 0005, `gx_native_switch.cpp`): thread render hanya
  mem-parsing perintah dan mengonversi vertex; setiap batch (vertex dan indeks
  dipindah, `State` disalin, flag dirty ikut sebagai delta sejak batch
  sebelumnya) diserahkan ke thread kedua (core 1, prioritas 0x2F, di bawah thread
  audio dan disc) yang memanggil `dk::draw_converted`. Antrean 8 slot.
  Operasi lain yang menyentuh GPU (buka pass, copy EFB/display, present,
  snapshot) menunggu antrean kosong (`pipe_drain`) dulu, jadi tidak pernah
  tumpang tindih dengan draw. Dinyalakan di GRAPHIC â†’ "Render threads: 2
  threads" (bawaan; "1 thread" = jalur lama). `boot.log`: `draw pipe thread
  started`.
- Cache hasil konversi display list antar frame: tidak dibuat. Array posisi
  dan normal model berkulit ditulis ulang game tiap frame (kernel skinning),
  dan memvalidasinya (hash byte array) sama mahalnya dengan mengonversi;
  hanya geometri statis yang bisa di-cache, dan itu kecil.

## Uji ke-28 (build ke-35): layar hitam saat dibuka

Log `testing_logs/run28/`: berhenti setelah `[menu] settings read`; tidak ada
`[menu] ready`/`start menu`; watchdog: guest=0 terus, presents=0. Penyebab:
panggilan IPC ke pengelola clock (`sysclk`/`hocclk`, build 34) di `start()`
dari thread game tidak pernah kembali. Aturan: jangan menaruh panggilan ke
layanan sistem pihak ketiga di jalur boot tanpa batas waktu.

## Build ke-36 (belum diuji)

- Panggilan ke pengelola clock dijalankan di thread sendiri dan ditunggu 2
  detik; tidak menjawab atau tidak ada = tidak dipakai selama run (jalur
  `clkrst` langsung seperti build 33). Isi lain sama dengan build 35 (dua
  thread render).

## Uji ke-29 (build ke-36): masih layar hitam

Log 	esting_logs/run29/: `clock manager did not answer in 2 s` pada 2102 ms, lalu tetap tidak ada `[menu] ready`. Thread yang menunggu `smGetService` menahan sesi `sm` libnx, sehingga `clkrst` sesudahnya ikut tertahan. Jalur IPC pengelola clock dihapus sepenuhnya.

## Build ke-37 (belum diuji; NRO `dd69edfbc88e`)

Kode clock kembali ke build 33 (hanya `clkrst`), plus baca-ulang clock 4 detik. Isi lain sama dengan build 35 (dua thread render).

## Risiko yang sudah terlihat

| Risiko | Catatan |
|---|---|
| SDK 2006â€“2007 lebih tua dari semua game referensi nx-mod | 121 native tidak cocok signature. Yang paling berisiko: `NAND*` (save), `GXBegin/EndDisplayList`, `GXSetScissor`, `OSSleepTicks`, `EXIInit`, `DVDInit`. Semuanya jatuh ke kode terjemahan, yang biasanya benar tapi bergantung pada emulasi register hardware runtime |
| CRI Sofdec (video MPEG) dan ADX berjalan sebagai kode terjemahan | Berat di CPU. Kalau terlalu lambat, kandidat pertama untuk native/HLE |
| Kinerja | MKW lewat toolkit yang sama baru sekitar 1/5 kecepatan. Basara banyak musuh di layar |

## Cara mengulang build

```sh
tools/build-basara.sh output/disc --stage output/sdmc
```

## Run 30 (build 37) dan build 38

Build 37 boot normal (jalur sysclk/hocclk dibuang). Pertarungan 35-50 fps meski dynamic resolution turun ke 75%/55%.
Log: `CPU clock 1785 MHz` dan `GPU clock 460 MHz` diterapkan, tetapi 4 detik kemudian terbaca lagi 1020/307 MHz:
manajer clock (Horizon OC) menimpa. Game jalan di clock bawaan; clock yang menempel hanya dari profil per-game di
Horizon OC sendiri. Render thread sibuk 72-83%; "GPU draws" (handoff R1 + thread pipe R2) 700-995 ms per 60 frame,
yaitu pengiriman draw di CPU, yang tidak berkurang oleh resolusi.
Build 38 (hanya alat ukur): profiler mengambil sampel thread draw-pipe R2 juga (`g_gxPipeThreadHandle`, penanda
`0xFFFFFFFC`; `pcprof.py` menampilkan "thread pipe (R2)" dan stack ke-3). Langkah berikutnya: profil satu
pertarungan (menu > profiler; `auto_profile` bisa dimatikan) lalu kurangi biaya R2 / salinan `State` per batch.

## Run 31-32 (build 38, 39) dan build 40

Run 32 (build 39, clock bawaan, dynamic res 55% = 704x396): pertarungan 42-56 fps. Overlay: CPU game 100%, render 82%,
GPU 0.4 ms/frame. Baris `pipe:` baru: thread draw R2 bekerja 200-500 ms per detik dan tidur 65-95%; parser R1 menunggu
slot kosong hanya 10-60 ms, tetapi menyalin State per batch 100-270 ms per detik. Jadi R2 bukan bottleneck; yang membatasi
sekarang thread game (translated code, profil rata: tidak ada satu fungsi dominan) dan R1.
Build 40: menu CPU clock / GPU clock / Render threads dihapus (manajer clock menimpa; draw pipe selalu aktif);
game tidak lagi menyentuh clock. Salinan State untuk draw pipe tidak lagi membawa bayangan XF (`XfShadow`, 22 dari
34 KB). FPS cap 30 = frameskip mode 2 (tiap frame kedua tidak digambar, logika game tetap 60): menghemat R1/R2/GPU,
tetapi tidak thread game, jadi slow motion yang bersumber dari thread game tidak hilang karenanya.
Berikutnya: profil thread game di pertarungan (menu > profiler, `pcprof.py --odd`), lalu kurangi biaya translated code.

## NSP forwarder (belum selesai)

Permintaan: NSP dari NRO `switch/basara2-nx`, ikon dari `cover-art.jpg`, address space 39-bit, core 0-3. Pendekatan:
forwarder nx-hbloader (DEFAULT_NRO = `sdmc:/switch/basara2-nx/basara2-nx.nro`, jadi updater game tetap bekerja) dengan
`hbl.json` title id `0x0100BA5A0A2B2000`, `address_space_type` 3, `highest_cpu_id` 3. ExeFS (`main` + `main.npdm`)
sudah dibangun di WSL (`/tmp/nxh`, `make RELEASE=1`). Sisanya: NCA program + control (ikon 256x256 dari cover-art.jpg,
`nacptool`) + meta dengan hacPack (arsip `46620/hacpack`, sumber asli The-4n sudah dihapus) memakai prod.keys milik
pengguna (Ryujinx), lalu NSP. Catatan: aplikasi tidak bisa memakai core 3 dengan pasti; kode game hanya mem-pin core 0-2.

NSP forwarder dibuat (2026-12-16, belum diuji di konsol): `output/nsp/Sengoku Basara 2 Heroes [0100BA5A0A2B2000].nsp`
(690 KB: program, control dan meta NCA; hacPack, prod.keys Ryujinx milik pengguna; git-ignored). Forwarder membuka
`sdmc:/switch/basara2-nx/basara2-nx.nro`. NPDM: address space 39-bit (tipe 3), core mask 0-3. NCA bertanda tangan nol:
memerlukan sigpatches saat instal (DBI).

NSP forwarder, percobaan 1: force close. Crash report Atmosphere: `0x3F59` (2345-0031 = `LibnxError_InitFail_AM`) di
`__appInit` NRO game, jadi hbloader SUDAH memuat `sdmc:/switch/basara2-nx/basara2-nx.nro`; `appletInitialize()` gagal
karena proses bukan Application (Process Flags 0xb7: bit IsApplication 0). Sebab: `application_type` di NPDM = 2
(nilai `hbl.json` untuk hbloader yang jalan sebagai applet Album; 1 = Application, 2 = Applet). Percobaan 2: `application_type` 1,
NSP dibuat ulang (`~/nx/nsp`, skrip `p_nsp2.sh`).

## Run 34 (build 40) dan build 41 = v0.1.1

Profil (auto_profile menyala, build 40): pertarungan - thread game sibuk (rata, tanpa satu fungsi dominan), R1 40% tidur
(ConvertVerticesFused 15%, RunDraw 14%), pipe R2 55% tidur tetapi `texture_for_uncached` 16,6%: log mencatat sampai 5862
tekstur di-hash penuh per 60 frame (93 MB/s) karena game meng-invalidate cache tekstur sebelum tiap model dan hash penuh
(FNV) diulang tiap invalidate. Cutscene/intro pertarungan: GPU-bound 24,7 ms/frame di 1280x720 karena dynamic resolution
baru saja naik ke 100% saat layar loading. Crash sistem 15 Des 16:13: modul `audio` (data abort) lalu `hoc:clk` dan `am`;
tidak bisa dikaitkan ke game dari laporan (audio game memakai audren normal) - pantau kalau terulang.

Build 41 (v0.1.1):
- hash tekstur XXH64 (penuh satu kali per frame per tekstur; sampel 4 KB untuk tekstur besar);
- tekstur custom Dolphin (PNG RGBA8, `sdmc:/switch/basara2-nx/textures/`, subfolder boleh): modul
  `custom_textures_switch.cpp` (nama XXH64 seperti Dolphin, decode di thread prioritas rendah, cache 1 GB, unggahan
  24 MB/frame), opsi On/Off dan Prefetch hanya di menu awal. Belum diuji di konsol; hash yang cocok dilihat di log
  `[textures]`;
- widescreen On/Off (menu awal): menulis SYSCONF `IPL.AR` sebelum game, Off = pillarbox 4:3 saat present;
- export/import save (tab GAME): `save_export/`, `save_import/` (file folder data Dolphin), save lama disimpan ke
  `save_backup/before_import`; path save memakai ID `5242534a` (di menu awal ID disc belum terbaca, sebelumnya jatuh ke
  folder `524d4350`);
- dynamic resolution: layar ringan (<600 draw) boleh menaikkan ukuran, begitu adegan berat muncul kembali ke ukuran
  berat terakhir.
Tidak dibuat: save state (alur game tersimpan di stack host kode terjemahan; snapshot memori saja tidak bisa dipulihkan).

## Run 35 (build 41) dan build 42 (v0.1.1 diganti)

Updater menu awal berhasil mengunduh v0.1.1. Temuan: game menggambar 4:3 walau SYSCONF 16:9 (HUD lonjong), dan
Backup/Restore/Export/Import gagal (`cannot copy banner.bin`: `fs::copy_file` tidak jalan di SD Switch).
Build 42: widescreen hack (kolom x proyeksi perspektif x0,75 untuk viewport lebar; opsi Widescreen = On/Off 4:3/
Stretched), salin file manual, updater menyimpan URL aset di `installed_release.txt` sehingga release yang dibangun
ulang di tag yang sama tetap terdeteksi (mulai build 42).

Build 43 (v0.1.1 diganti lagi): Export/Import digabung ke Backup/Restore (3 slot `save_backup/slotN/`, file Dolphin
boleh disalin langsung; save yang diganti disimpan di `save_backup/before_restore`). Run 36: pertarungan 59-60 fps,
build 42 terpasang, 1130 tekstur custom terdeteksi, backup berhasil (`title/00010004/5242534a/data`).

Build 44 (v0.1.1 diganti lagi): widescreen hack build 42-43 tidak pernah aktif - game menggambar 448x392 (setengah
lebar viewport 224), ambangnya 300; sekarang 200. Widescreen hanya On (hack) / Off (4:3 ditarik); pilihan 4:3 dengan
sisi hitam dibuang. Dynamic resolution disederhanakan: langkah 100/85/75 (55% dibuang), turun satu langkah tiap >8 ms
tunggu GPU (jarak >=2 s), naik setelah 3 s tenang dan 10 s (digandakan sampai 80 s kalau jatuh lagi). Belum diuji.

Build 46 (v0.1.1 diganti lagi): seluruh shard kode game dikompilasi `-O3` (sebelumnya `-O2`; `-fPIE` diuji dan
menghasilkan kode identik), termasuk dynamic resolution build 45 (bereaksi pada 5 ms, langsung 75% di atas 10 ms, tahan
20 s). NRO 158 MB (+3,6 MB). Belum diukur di konsol. Kembali ke O2: `WIINX_SHARD_FLAGS`. Kresek hanya muncul saat lag
(menurut pemain): sumbernya thread game yang terlambat.

## Build 48 = v0.2.0: dua versi game, menu baru

- Start game -> popup Original (`disc/`) / Indonesia (`disc2/`). Satu NRO: kait
  `WiinxDiscDirName` (runtime_config.h) dan `WiinxAfterDataSections`
  (system_bridge.cpp), di `native/basara2_version.cpp`. Versi tanpa folder
  lengkap (boot.bin RBSJ08, fst.bin, linkData.afs, kode main.dol cocok) abu-abu.
  Pilihan terakhir di `port_settings.ini` (`game_version`). Save: folder NAND
  sama untuk keduanya.
- Menu utama dari desain pemain: `tools/make-menu-art.ps1` menghapus teks/tombol
  dari gambar desain, membuat sprite kuas, kartu popup dan font Ink Free;
  ditanam ke NRO (`basara2_menuart.cpp`, .incbin). `main-menu.rgba` tidak dipakai lagi.
- Belum diuji di konsol.

## Build 49 = v0.2.1: rilis ulang bersih, eksperimen PGO dibatalkan

- Build 49 awalnya dicoba sebagai build PGO recording (`WIINX_PGO=generate`,
  `-fprofile-generate=/switch/basara2-nx/pgo`). NRO instrumentasi force close di
  konsol: pertama `Undefined System Call` SVC 0x7e dari `__gcov_exit` di exit,
  lalu `Data Abort` saat init dari profiler gcov yang ikut ter-instrumentasi.
  Rekaman `.gcda` memang terkumpul (184 file di `sdmc:/switch/basara2-nx/pgo/`),
  tetapi build `WIINX_PGO=use` gagal ("corrupted profile info", profil tidak
  cocok dengan kode yang sudah diubah), jadi tidak ada NRO PGO yang valid.
- Eksperimen PGO dibatalkan total: perubahan dikembalikan ke `cd47716` (v0.2.0),
  `native/basara2_pgo.cpp` dan patch 0006 dihapus, config build WSL tanpa PGO.
  NRO dibangun ulang bersih dari kode v0.2.0. Versi dinaikkan ke 0.2.1 supaya
  updater di menu awal menarik NRO ini menggantikan build PGO yang force close.
- NRO: SHA-256 `add8a253352aa9bb5a610e176d74fdd3c13704f777b0dac96040ebd78b266861`,
  165.403.304 B. Belum diuji di konsol setelah rilis.

## Run 40 (build 49 = v0.2.1) dan build 50 = v0.2.2

Log 51 menit (12:05-12:59, 18 Des), 15 screenshot Album. Temuan:

- Rata-rata 53 fps game (jendela 60 frame). Pertarungan ramai: render thread (R1) 95% sibuk, 1,4-1,6 s per 60 frame
  (37-42 fps). Peta Kenshin paling berat: 48-52 ribu display list per 60 frame (870 per frame, 33-40 MB), `lists`
  900-1080 ms + `texture copies` 270 ms (5 salinan EFB per frame, tiap salinan menunggu pipe R2 kosong) per 60 frame.
  Profil R1 (auto_profile): ConvertVerticesFused 16%, RunDraw 16%, ReadColor 3%, memmove 4%, dan 6% tertahan di mutex
  (`svcArbitrateLock` + `mutexLock`): game thread mengunci antrean per paket. R2 (pipe) 59% tidur.
- Dynamic resolution bolak-balik 75%/85% (GPU 5-15 ms per frame saat 75%): di GPU 460 MHz satu langkah kurang.
- Shader pack di SD: 68 shader (63 -> 68 di run ini); stall kompilasi UAM hanya sekali per kombinasi baru.
- HUD: bar nyawa musuh bergeser dari kepala. Penyebab: hack widescreen build 44-49 menskalakan baris x proyeksi hanya di
  GPU (`State::XfUniforms`), sedangkan game menghitung posisi bar dari matriks proyeksi kamera yang tetap 4:3.
- Terang: peta Kenshin (kabut/glow) putih berlebihan, bertambah putih seiring pertarungan; model ikut pudar. Penyebab
  belum terbukti (log tidak punya data peta itu). Salinan EFB 224x196 RGBA8/I8/A8 (`gx-newcopy`) terdeteksi: itu lapisan
  glow game. Fog dan TEV sama dengan Dolphin menurut kode.

Build 50 (v0.2.2):
- `native/basara2_widescreen.cpp`: override `C_MTXPerspective` (0x80366084, satu-satunya pemanggil 0x802BF3F4 dipakai semua
  kamera 0x8004B9D0..0x8005303C), baris x x0,75 saat Widescreen On. Matriks kamera yang dipakai game untuk menaruh bar
  sama dengan yang digambar. GPU hanya mengembalikan skala itu untuk viewport kecil (<200).
- Opsi GRAPHIC baru `glow` (On/Off: lewati draw blend aditif/alpha yang mengambil salinan EFB) dan `fog` (On/Off), bit 18
  dan 19 `WiinxPortMenuGraphicsOptions`; log `gx-glow` tiap 60 frame (draw bertekstur salinan EFB: aditif / veil alpha,
  draw berkabut) dan 24 baris `gx-glow N` yang menjelaskan blend/TEV draw itu. Untuk mencari tahu lapisan mana yang
  membuat Kenshin terang.
- R1 mengambil sampai 8 paket per kunci (sebelumnya dua kunci per paket).
- Dynamic resolution: langkah 100/85/75/65; di atas 10 ms langsung 75%, 65% hanya jika 75% masih menunggu.

## Run 42 (build 51) dan build 52 (v0.2.2, NRO diganti lagi)

Run 42 (CPU 1581 MHz, GPU 460 MHz): log `gx-glow` membuktikan lapisan glow = penyebab terang (675 draw aditif + 120 veil
per 60 frame); dengan Glow Off peta Kenshin normal (kata pemain). Langkah dynamic resolution 65% bikin blur. Perf: rata-rata
52 fps, pertarungan ramai R1 ~90% sibuk (lists 650-720 ms, texture copies 180 ms per 60 frame), R2 ~45%.
Build 51: `kMaxRows` 20 -> 32 (tab GRAPHIC 19+ baris meluap, menu force close).
Build 52:
- Glow bawaan Off; dynamic resolution 100/90/85 (tanpa 65%).
- Konversi vertex ditunda ke thread pipe (R2): `DeferredDraw` (plan + FusedSource + salinan record stream di arena),
  `convert_deferred` di `pipe_loop`. `WiinxGxRenderReached` kini menunggu pipe selesai (`g_packetJobs`, `g_pipe.committed/
  completed`), `wait_idle` meminta R1 mengirim batch yang ditahan (`g_flushWanted`, `g_pendingBatch`). File
  `sdmc:/switch/basara2-nx/no_defer.txt` mematikan penundaan. Belum diuji di konsol.

## Run 43 (build 52) dan build 53 (v0.2.2, NRO diganti lagi)

Run 43: health bar menempel di kepala (widescreen build 50 berhasil, dikonfirmasi pemain). Pertarungan 43-49 fps: game thread
96-100%, R1 91-98%, R2 menggambar 780-900 ms per 60 frame dan R1 menunggu slot 310-360 ms: konversi yang ditunda
memindahkan leher botol ke R2. Profil otomatis merekam film (tidak ada profil pertarungan).
Build 53 (translate dan build bersih): runtime -O3 (`cmake/game/CMakeLists.txt`, sebelumnya -O2), `dk::draw_filled`
+ `fill_vertices`: R2 mengonversi 96 vertex sekali jalan ke buffer kecil (L1) lalu menyalinnya ke staging GPU, tanpa
buffer batch besar di antaranya. Belum diuji di konsol.

## Run 44 (build 53) dan build 54 (v0.2.2, NRO diganti lagi)

Run 44 (profil pertarungan, `pcprof.py --stacks`): thread game tidur 14-30% (bukan pembatas). R1 membuang ~17% sampel di
`efb_copy -> create_texture -> dkMemBlockCreate -> nvMapCreate` dan `release_retired -> dkMemBlockDestroy -> UnmapBuffer`:
game menyalin dua ukuran ke satu alamat per frame (glow 224x196 lalu lebih kecil) dan cache salinan satu-per-alamat membuang
dan membuat ulang tekstur tiap salinan. R1 juga menunggu slot pipe 300 ms per 60 frame; R2 memindahkan 128 B/vertex ke
memori staging tak ter-cache (ConvertVerticesFused 11-13%, memmove 10-12% dari R2).
Build 54: `g_efbCopies` berkunci (alamat, lebar, tinggi) (`copy_key`), `kPipeJobs` 16. Hanya runtime yang dikompilasi ulang
(translate tidak berubah). Belum diuji di konsol. Belum dikerjakan: format vertex yang lebih kecil, salinan EFB sebagai
job di R2 (R1 tidak lagi `pipe_drain` di tiap salinan).

## Run 45 (build 54, clock stock) dan build 55 = v0.2.3

Run 45 (stock): pertarungan ramai 27-28 ms per frame (~35 fps); game thread tidur hanya ~10%, R2 menggambar 1,1 s per 60 frame,
R1 menunggu slot 350 ms. Frameskip Auto tidak pernah aktif sejak build 13 (`behind` mensyaratkan `gameWaiting != 0`, padahal game
menunggu di breakpoint FIFO): 0 frame dilewati di semua log, game jalan slow motion saat render berat.
Build 55 (v0.2.3, versi 0.2.3 di nro.ini):
- Auto frameskip: frame dengan `frameBusy` > 25 ms (`kAutoSkipAboveUs`) membuat frame berikutnya tidak digambar (tidak dua kali berturut-turut);
  16 ms tetap bila game memang menunggu. Overclock (frame ~20 ms) tidak terpengaruh.
- Record stream display list dibaca di tempat (`DeferredDraw::external`, `CommandProcessor::InDisplayList`/`Renderer::inList`),
  tanpa salinan ke arena; plan per draw dibandingkan lewat `CommandProcessor::LayoutEpoch` (bukan memcmp 270 B).
Belum diuji di konsol.

## Switch lain (log Dec 20, build lama) dan build 56 (v0.2.3 diganti lagi)

Switch lain: beku total di frame 36904 (~900 s). Sebelum itu waktu GPU di akhir frame naik 211 -> 863 ms per 60 frame dan
game menunggu frame sebelumnya 432 ms; tidak ada pesan deko3d. Scheduler guest berhenti berpindah (ring terakhir di 907 s):
thread game terblokir di host menunggu thread render, yang menunggu `dkFenceWait(-1)` di `frame_end`. Dugaan: GPU berhenti
menjawab (fault / habis memori GPU). Build di sana lebih lama dari v0.2.x (updater gagal SSL), belum terbukti terjadi di 0.2.3.
Build 56: `frame_end` menunggu fence 2 detik per giliran, mencatat "the GPU has not finished a frame in N s (queue in error
state: ...)" dan `fatal` bila `dkQueueIsInErrorState` (game berhenti dengan log utuh, bukan beku); watchdog mencatat stack
thread game/render/pipe tiap 5 detik setelah 8 detik tanpa frame (`[wd] frozen Ns, <thread> thread: pc ... lr ... frames ...`).

## Run 46 (stock) dan build 57 (v0.2.3 diganti lagi)

Run 46 (stock 1020 MHz): frameskip Auto jalan (6-13 frame/60 tidak digambar). Thread game tidur 7-8% (~92% sibuk) = pembatas;
R1 tidur 54%, R2 ~45%. Profil thread game datar (gx_native::write 4%, reverb AXFX 3%, skinning ~6%, puluhan fungsi 1-2%).
Dugaan `MEM::AllocFromExpHeapEx` (atribusi guest 7,7%) salah: tidak tampak di profil host.
Build 57: `gx_native::write_word` (kata FIFO 1/2/4 byte tanpa array perantara, `gx_stubs.cpp`); `RunVertices`/`RunLength`
di `basara2_skinning.cpp` (jendela sumber/tujuan di-resolve sekali per rentang dalam satu halaman 1 MiB, CR0 sekali di akhir).
Perkiraan hemat 3-4% thread game. Belum diuji di konsol.

Build 58 (v0.2.3): dynamic resolution 100/90/80/70% (lantai 70% atas permintaan pemain; heavy wait > 10 ms ke 80% dulu, 70% bila 80% masih menunggu).

## Run 47 (1581/460 MHz) dan build 59 (v0.2.3 diganti lagi)

Run 47: dengan FPS cap 30 satu jendela 60 frame = 1,57 s dengan 30 frame tidak digambar: game sendiri 38 fps, layar 19 fps
("belasan"). Thread game tidur 3% (~97% sibuk) = pembatas bahkan di 1581 MHz; profil datar (skinning 5%, write_word 2,3%,
reverb 1,5-3%, SDK GX ~8% tersebar). Build 59: mode 2 (cap 30) hanya melewati frame bila game lebih cepat dari ~52 fps
(`kCapSkipBelowUs` 19 ms antar akhir frame) atau render berat; game yang tak sampai 60 ditampilkan apa adanya. Belum diuji.

## Run 48 (OLED) dan build 60 (v0.2.3 diganti lagi)

Run 48: dua macam hentian. (1) 85 s dan 319 s: 60 frame dalam 3,7-4,4 s dengan render thread nyaris diam (busy 422-721 ms),
pipe tidur 3,4-3,7 s, `[wd] same 8s` di 79 s: thread game terblokir, paling cocok pembacaan disk sinkron di thread game
(`kDvdAsync` = false sejak nx-mod; `DvdReadContract::ReadExact` membuka+mengukur+menutup file tiap baca) saat stage dimuat.
Belum terbukti: tidak ada pencatatan waktu baca. (2) 392 s dan 397 s: `display copies` 1040-1237 ms, GPU 344-370 ms di akhir frame,
dynamic res turun ke 70%: GPU sesaat berat. Tidak ada pesan "GPU has not finished a frame" (diagnostik build 56): tidak ada
GPU hang. Tidak ada `crash_*` (tidak sampai 8 s).
Build 60: resolusi dinamis 100/90/80 (lantai 80%); `HostReadTimed` di `dvd.cpp` (file tetap terbuka lewat cache `DvdWorkerRead`)
dan baris `[dvd] last 10 s: N reads, X KB, Y ms in them; slowest ...` di boot.log; DVD async eksperimental hanya bila
`sdmc:/switch/basara2-nx/dvd_async.txt` ada. Belum diuji.

## Build 61 (v0.2.3 diganti lagi): langkah 1 lock-on musuh

Permintaan pemain: lock-on musuh (jenderal bernama + musuh terdekat, toggle R/R3, geser horizontal ganti target) dan save state.
Save state tidak dibuat (keadaan eksekusi thread game ada di stack fiber host, bukan hanya RAM Wii).
Lock-on butuh peta struktur musuh. Dump lama (Switch lain, mem1.bin saat pertempuran): kumpulan objek terbanyak per vtable
(stride dan jumlah): 0x80CD5480 x428 @768 B (x,y,z di +4/+8/+0xC, skala, rotasi: tampaknya properti peta, bukan prajurit),
0x80CB6280 x249 @512, 0x80CF1080 x97 @800, 0x80D3A000 x95 @800, 0x8113FA20 x400 @456. Belum ada kelas yang terbukti musuh.
Build 61: menu GAME, "Save memory dump (debug)": `WiinxWriteMemoryDump` (main.cpp) menulis `dump<n>.txt` (registers) dan
`dump<n>.bin` (+ `.mem2`) di folder `logs/base_*`, maksimal 3 per run (150 MB tiap dump). Rencana: dua dump di pertempuran
(pemain pindah) + screenshot yang sama dan nama jenderal di layar, lalu bandingkan untuk menemukan daftar musuh, posisi, HP, flag jenderal.

## Build 62 = v0.2.3 (dibuat ulang)

Atas permintaan pemain: rilis v0.2.3 lama (build 55-61) dihapus dan kode dikembalikan ke isi v0.2.2 (build 54: commit 01569cd),
ditambah hanya menu GAME "Save memory dump (debug)" (`WiinxWriteMemoryDump`, riset lock-on musuh). Perubahan yang dibuang
(frameskip Auto/FPS cap yang diperbaiki, diagnostik freeze, resolusi 80%, FIFO/skinning, bacaan disk, DVD async) ada di riwayat git
sebelum commit "v0.2.3: ..." dan di WSL ~/nx/backup_v023. NRO: SHA-256 4f2663bc...7960. Belum diuji.

## Build 63 (v0.2.3, NRO diganti): dump memori ke folder tetap

Dump 1/2 (arena, build 62): `crash_noframes.txt` hanya akibat penulisan 150 MB tanpa frame (watchdog); folder `logs/base_*` dibersihkan
saat game dijalankan lagi sehingga MEM2 tak sempat disalin. Analisis MEM1: kelompok 768 B (0x804D2458, 185 objek) = aktor panggung
(148/154 diam; 6 bergerak bersamaan); 2176 B x21 (0x804BC204) kandidat aktor karakter, posisi belum ketemu; teks nama (Petarung,
Kapten, Perwira) tidak di MEM1 (ada di MEM2). Build 63: dump ke `sdmc:/switch/basara2-nx/dumps/dump_<detik>_<n>.{txt,bin,bin.mem2}`,
watchdog `noframes`/`stuck` ditangguhkan selama dump (`g_memoryDumpUntilTick`). Rencana: cari penunjuk ke teks nama di MEM2.
