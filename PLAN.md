# Rencana Recomp Port: Sengoku Basara 2 Heroes (Wii → Nintendo Switch)

Status (12 Desember 2026): Fase 0 selesai, Fase 1 hampir selesai (sisa: fps asli). Fase 2: game diterjemahkan (19.457 fungsi, 72 shard) dan `basara2-nx.nro` (110 MB) sudah jadi lewat nx-mod. Gerbang Fase 2 menunggu uji jalan di Switch. Detail: [docs/STATUS.md](docs/STATUS.md), fakta disc: [docs/FACTS.md](docs/FACTS.md).

## Tujuan

Menghasilkan homebrew Switch (`.nro`) yang menjalankan *Sengoku Basara 2 Heroes* secara native lewat **static recompilation**: kode PowerPC dari disc diterjemahkan ke C/C++ sekali, lalu dikompilasi ke ARM64. Bukan emulator. Build dibuat dari disc milik sendiri.

## Ringkasan pendekatan

- **Jangan menulis recompiler dari nol.** Per Desember 2026 sudah ada beberapa toolkit Wii recomp open source, dan satu di antaranya langsung menargetkan Switch.
- **Basis utama: toolkit nx-mod** ([wii-nx](https://github.com/nx-mod/wii-nx) + libdol-nx + libwii-nx). Hanya toolkit ini yang punya alat untuk membuat proyek game baru (`wiinx-new-game`) sekaligus menghasilkan `.nro`.
- **Fallback: WiiCompiled di PC dulu** ([patchzyy/Wiicompiled](https://github.com/patchzyy/Wiicompiled)), lalu port ke Switch memakai platform layer dari [nsmbw-switch](https://github.com/schuler-ph/nsmbw-switch) / [wiicompiled-nx](https://github.com/nx-mod/wiicompiled-nx).
- **Ekspektasi realistis:** semua toolkit ini masih eksperimen. Mario Kart Wii lewat nx-mod di Switch baru jalan sekitar 1/4–1/5 kecepatan normal. NSMBW (stack berbeda) sudah 60 fps docked, tapi dengan overclock. Akan ada banyak kerja per game.

## Fakta yang sudah diketahui

### Disc

| Item | Nilai |
|---|---|
| Game ID | `RBSJ08` (region Jepang, publisher Capcom) |
| Judul internal | `BASARA2 HEROES` |
| Ukuran | 4.699.979.776 byte (single-layer penuh, bukan hasil trim) |
| Partisi | 2: update (tipe 1) @ `0x50000`, data (tipe 0) @ `0xF800000` |
| Enkripsi | Aktif (flag `0x60`/`0x61` = 0). `wiinx-disc` milik libdol-nx **tidak** bisa mendekripsi, jadi ekstraksi memakai `DolphinTool` |
| `main.dol` | 5.334.144 byte, SHA-256 `df624991…b316`, entry `0x8000403C`. **Tidak ada REL/RSO** |
| RVL SDK | build `0x4199_60831` (Nov 2006 – Mei 2007): AI AX DSP DVD EXI GX HBM KPAD NAND OS SC SI VI WPAD. Tanpa NW4R/EGG/THP |
| Middleware | CRI ADX (audio stream) + CRI Sofdec (video MPEG), dikompilasi di dalam `main.dol` |
| Data | 3 arsip CRI AFS: data game 0,9 GB, video Sofdec 1,45 GB, audio ADX 1,88 GB |
| Dump | Di-*scrub* (area kosong = nol), jadi hash image ≠ Redump. Partisi utuh menurut Dolphin |
| Controller | Wii Remote + Nunchuk, Classic Controller (halaman resmi Nintendo). GameCube tidak |
| Belum diketahui | Frame rate asli (30 atau 60 fps) |

Detail lengkap: [docs/FACTS.md](docs/FACTS.md).

### Lingkungan PC ini (dicek 12 Desember 2026)

- Windows: Git, VS Code, Python 3.14 (`%LOCALAPPDATA%\Python\bin`, bukan cuma stub), .NET 10 SDK, 7-Zip. Dolphin 2609 portable di `output\dolphin`.
- WSL2 Ubuntu 26.04 sudah ada, berisi devkitPro (devkitA64 r30 / GCC 16.1, libnx 4.12, deko3d 0.5, switch-mesa 20.1, uam 1.1), CMake 4.2, Ninja 1.13, GCC 15.2, Python 3.
- Ditambahkan ke WSL: .NET 8 SDK (8.0.428, di `~/.dotnet`), meson, bison, flex, python3-mako, libicu, binutils-powerpc.
- Clang tidak dibutuhkan: build Switch memakai GCC devkitA64. Docker tidak dipakai.
- Disk C: hanya tersisa ±20 GB, jadi data besar (disc hasil ekstrak, Dolphin) disimpan di D:.

## Peta tool (hasil riset GitHub, Desember 2026)

| Proyek | Isi | Target | Status (per README) | Peran di rencana ini |
|---|---|---|---|---|
| [nx-mod/wii-nx](https://github.com/nx-mod/wii-nx) + libdol-nx + libwii-nx | Translator + runtime lengkap (CPU, GX via renderer deko3d, DSP, SDK, IOS, NAND, Wii Remote). Ada `wiinx-new-game` untuk game baru. | Switch `.nro` | Proof of concept. MKW jalan sekitar 1/5 speed. | **Basis utama** |
| [nx-mod/wiicompiled-nx](https://github.com/nx-mod/wiicompiled-nx) | Fork WiiCompiled untuk libnx. ~580 fungsi SDK diganti, di-bind lewat tabel per game hasil *matching* kode. | Switch | MKW sekitar 1/4 speed, audio masih diam | Referensi |
| [schuler-ph/nsmbw-switch](https://github.com/schuler-ph/nsmbw-switch) | Port NSMBW (satu game saja). WiiCompiled runtime + aurora di atas Dawn (backend deko3d). | Switch | 59–60 fps docked dengan sys-clk 1785 MHz | Referensi performa & platform layer Switch |
| [patchzyy/Wiicompiled](https://github.com/patchzyy/Wiicompiled) | Translator DOL/REL generik (C#/.NET 8) + runtime yang dibuat untuk MKW. Grafis via aurora/Dawn. | PC (Windows/Linux/macOS) | MKW bisa dimainkan | Fallback B (PC dulu) |
| [Zontex/wii-recomp](https://github.com/Zontex/wii-recomp) | PPC→C + runtime (Vulkan). `add_game.py` menerima disc apa pun. | macOS / Windows / Raspberry Pi 5 | Eksperimen | Alternatif PC / referensi |
| [ExpansionPak/DolRecomp](https://github.com/ExpansionPak/DolRecomp) | Recompiler CPU saja (DOL + REL). Runtime harus dibuat sendiri. | PC | Paling banyak dipakai (218★) | Fallback C (paling banyak kerja) |
| [encounter/aurora](https://github.com/encounter/aurora) | Lapisan kompatibilitas GX (MIT) di atas WebGPU/Dawn | — | — | Dipakai oleh WiiCompiled & nsmbw-switch |
| [LockingFR/mkw-switch-recomp](https://github.com/LockingFR/mkw-switch-recomp) | Dokumentasi saja. Runtime privat, bukan open source. | Switch | — | Bacaan saja |
| [NWiiRecomp](https://github.com/BlackLineInteractive/NWiiRecomp) | Diarsipkan 17 November 2026 | PC | — | Jangan dipakai |

Semua toolkit yang bisa dipakai berlisensi **GPL-3.0**.

## Keputusan arsitektur

1. **Basis toolkit: nx-mod.** Alasannya: satu-satunya yang langsung menghasilkan `.nro` dan punya alur resmi untuk game baru. Kerja per game (konfigurasi, hook, perbaikan) langsung terpakai di Switch.
2. **Level HLE: penggantian fungsi SDK.** Fungsi RVL SDK (OS, GX, DVD, AX, WPAD, NAND, dll.) diganti implementasi native, bukan emulasi hardware. Disc Basara tidak menyertakan file map simbol, jadi semuanya bergantung pada pencocokan pola kode SDK. Kode milik Capcom sendiri diterjemahkan tanpa nama fungsi, dan itu tidak masalah.
3. **PC dulu atau langsung Switch?** Cek apakah libdol-nx bisa di-build untuk PC. Kalau bisa, lakukan bring-up di PC karena debugging jauh lebih mudah. Kalau tidak, gunakan Dolphin sebagai acuan perilaku "benar".
   - *Hasil cek (12 Des 2026):* tidak bisa. Di commit yang dipakai, satu-satunya build runtime adalah Switch + deko3d. Build Aurora/Dawn untuk PC sudah dikomentari, dan build host untuk runtime menuntut Clang + Aurora. Build host hanya dipakai untuk tool (`wiinx-disc`). Jadi bring-up langsung di Switch, dengan Dolphin sebagai acuan dan log lewat SD/UDP (`tools/listen-log.ps1`). Emulator Switch di PC (Ryubing) tidak terpasang dan sengaja tidak dipasang.
4. **Lisensi & distribusi.** Repo proyek ini mengikuti GPL-3.0. Jangan pernah meng-commit atau menyebarkan ISO, file hasil ekstrak, atau kode C/C++ hasil terjemahan (itu turunan kode game). Yang boleh dibagikan hanya konfigurasi, patch, dan skrip build. Pengguna mem-build dari disc mereka sendiri, sama seperti proyek-proyek di atas.
5. **Lokasi kerja tanpa spasi.** Folder ini (`basara 2 wii recomp`) mengandung spasi, padahal build berbasis Make/devkitPro sering gagal di path berspasi. Gunakan path seperti `C:\dev\basara2-nx` atau `~/basara2-nx` di WSL2.
   - *Dijalankan:* repo sekarang di `basara-2-nx` (tanpa spasi). Pohon build ada di ext4 WSL (`~/nx/`) karena jauh lebih cepat daripada `/mnt/c`, sedangkan disc hasil ekstrak ada di `output\disc` di repo ini (diabaikan git; dulu `D:\basara2-nx\disc`), di-*symlink* ke proyek WSL. Konfigurasi proyek yang di-commit ada di `switch/basara2-nx/` dan disalin ke `~/nx/basara2-nx` oleh `tools/build-basara.sh`.

## Fase pengerjaan

Setiap fase punya **gerbang**: jangan lanjut sebelum kriterianya terpenuhi.

### Fase 0: Persiapan lingkungan

- [x] Pasang WSL2 + Ubuntu sebagai lingkungan build utama. Skrip toolkit ini berbasis bash, dan nsmbw-switch juga merekomendasikan Linux/WSL2. *(Sudah ada: Ubuntu 26.04.)*
- [x] Di WSL2: devkitPro (devkitA64, libnx, deko3d, switch-mesa), .NET 8 SDK, CMake, Ninja, Clang, Python 3, Git. *(Clang ternyata tidak perlu. Semua bisa dipasang ulang dengan `tools/setup-wsl.sh`.)*
- [x] Build UAM (shader compiler deko3d), ikuti `libdol-nx/docs/deko3d.md`. *(`tools/build-uam.sh`: UAM `5a5afc2b` + `uam.patch` dari haloce-nx, `libuam.a` 6,4 MB.)*
- [x] Di Windows: Dolphin (verifikasi disc, ekstrak, referensi perilaku). Opsional: Ghidra + loader GameCube/Wii untuk analisis. *(Dolphin 2609 portable. Winget hanya punya versi 5.0, terlalu lama. Ghidra dilewati; disassembly cukup dengan `powerpc-linux-gnu-objdump -M 750cl`.)*
- [x] `git init` di folder kerja baru, dengan `.gitignore` untuk `*.iso`, `*.rvz`, `*.wbfs`, folder ekstrak, dan output terjemahan. *(Belum ada commit.)*
- [ ] Siapkan hardware: Switch dengan custom firmware (Atmosphère) + homebrew menu, kartu SD, dan sys-clk (opsional, untuk overclock). *(Bagian pengguna. Switch tidak perlu disambung ke PC: hasil build cukup disalin ke SD.)*
- [x] **Backup NAND dari konsol Wii sendiri** (lewat BootMii). Dokumentasi wii-nx meminta folder `system/` berisi salinan NAND. Pastikan dulu apakah ini wajib untuk Basara. *(Tidak wajib: `docs/install.md` wii-nx menyebut runtime bisa membuat NAND baru sendiri. NAND asli hanya perlu kalau mau memindahkan save dari Wii.)*

**Gerbang:** `wiinx-build` untuk contoh bawaan (`games/mkwii-nx`) bisa dijalankan sampai hanya meminta disc, tanpa error toolchain.
*(Diganti: tidak ada disc MKW, jadi gerbang ini diuji langsung dengan basara2-nx. Configure + build runtime berjalan tanpa error toolchain.)*

### Fase 1: Verifikasi & pengenalan disc

- [x] Verifikasi dump di Dolphin (Properties → Verify) dan cocokkan hash dengan database Redump. *(Dolphin: "Problems Found: No". Hash **tidak** cocok dengan Redump RVL-RBSJ-0-JPN karena dump ini di-scrub. Isi partisi tetap utuh.)*
- [x] Ekstrak partisi data. Catat: ukuran `main.dol`, daftar REL (kalau ada), struktur file, format file besar (audio stream, video/FMV). *(`main.dol` 5,1 MB, tanpa REL, data di 3 arsip AFS: lihat FACTS.md.)*
- [x] Cari string versi SDK di `main.dol` (pola `<< RVL_SDK - ... >>`) untuk tahu library apa saja yang di-link.
- [x] Cari tanda middleware (misalnya CRI ADX/Sofdec, umum di game Capcom era PS2). Middleware butuh HLE tambahan. *(ADX + Sofdec ada, tapi dikompilasi ke dalam DOL, jadi ikut diterjemahkan. HLE hanya dibutuhkan kalau nanti terlalu lambat.)*
- [x] Catat controller yang didukung di menu opsi game (Wii Remote + Nunchuk, Classic Controller, GameCube?). Ini menentukan pemetaan ke Joy-Con/Pro Controller. *(Wii Remote + Nunchuk dan Classic Controller, menurut halaman resmi Nintendo. GameCube tidak: library PAD tidak di-link. wii-nx menyajikan pad Switch sebagai Classic Controller, jadi pemetaan langsung jalan.)*
- [ ] Mainkan di Dolphin dan rekam video referensi (logo Capcom, menu, satu stage, cutscene). Catat frame rate asli game (30 atau 60 fps). *(Butuh bermain secara interaktif. Belum.)*

**Gerbang:** dokumen fakta game lengkap (DOL/REL, SDK, middleware, controller, fps target).
*(Hampir: [docs/FACTS.md](docs/FACTS.md) sudah memuat DOL/REL, SDK, middleware, dan controller. Tinggal fps target, yang menunggu sesi Dolphin interaktif. Fase 2 tetap dikerjakan karena tidak bergantung pada itu.)*

### Fase 2: Spike kelayakan (penentu jalur)

- [x] Jalankan `libdol-nx/tools/wiinx-new-game "<path ISO>" games/basara2-nx`. *(Dari disc yang sudah diekstrak, karena `wiinx-disc` tidak bisa mendekripsi. Proyek: `switch/basara2-nx/`.)*
- [x] Periksa `recomp.yml` yang dihasilkan, lalu sesuaikan `config.toml` (controller). *(Ditambah `function_map` dan `display_name`. `config.toml` tidak perlu: game mendukung Classic Controller, dan itu yang disajikan wii-nx.)*
- [x] Jalankan `wiinx-build games/basara2-nx "<path ISO>"`, salin `.nro` + file disc ke `sdmc:/wii-nx/games/basara2-nx/`. *(Lewat `tools/build-basara.sh`. `basara2-nx.nro` 110 MB jadi tanpa error. Folder siap-salin: `output\sdmc\`. Penyalinan ke kartu SD: bagian pengguna.)*
- [x] Ukur: berapa persen fungsi SDK yang berhasil di-bind? Sampai di mana game berjalan (log OSReport, crash pertama, frame pertama)? *(304 binding, sekitar 70% dari daftar native yang dicari, 19.457 fungsi diterjemahkan tanpa instruksi yang dilewati. Game berjalan di Switch sejak uji ketujuh, setelah 6 putaran perbaikan: docs/STATUS.md.)*

**Gerbang (pilih jalur):**
- Translator sukses dan game mencapai log/frame pertama → lanjut Fase 3 dengan nx-mod.
- Translator gagal atau runtime macet total → coba fallback B: translator WiiCompiled + runtime di PC, lalu bawa ke Switch belakangan.
- Keduanya gagal → fallback C (DolRecomp + runtime sendiri). Ini proyek yang jauh lebih besar, jadi evaluasi ulang dulu.

### Fase 3: Bring-up sampai title screen

- [ ] Lengkapi fungsi SDK yang belum terimplementasi atau belum ter-bind (lihat log "unimplemented").
- [ ] DVD: pastikan pembacaan file dari folder disc di SD benar (offset, async callback).
- [ ] OS: thread, alarm, mutex, interrupt (VI retrace, DVD, DSP). Game Wii mengandalkan semantik single-core.
- [ ] Grafis: logo Capcom → menu. Periksa format tekstur, TEV, EFB copy (render-to-texture), resolusi/aspek. *(Game tampil, tapi tekstur karakter hilang. Build kedelapan mencatat tekstur yang gagal dibaca (`gx-texfail`) dan mengizinkan screenshot untuk diagnosis.)*
- [ ] Bandingkan setiap layar dengan video referensi Dolphin.

**Gerbang:** title screen tampil benar dan input menu berfungsi.

### Fase 4: Gameplay penuh

- [ ] Input: pemetaan ke Joy-Con / Pro Controller sesuai controller yang didukung game (Fase 1). *(Classic Controller 1:1 dari runtime; keybinding bisa diubah di menu setting (L+R+Minus+Plus, tab CONTROLLER), build kedelapan, belum diuji.)*
- [ ] Masuk ke stage dan selesaikan satu stage tanpa crash.
- [ ] Audio: efek suara + musik (AX/DSP, stream). Audio di wiicompiled-nx masih diam, jadi cek seberapa lengkap DSP di libdol-nx.
- [ ] Save/load: NAND game → kartu SD. *(Folder save `title/00010004/5242534a/data` sudah dibuat runtime, masih kosong. Menu GAME punya backup/pulihkan save 3 slot.)*
- [ ] Cutscene / FMV (kalau ada middleware video).
- [ ] Main sampai tamat setidaknya dengan satu karakter dan catat semua bug.

**Gerbang:** satu playthrough lengkap tanpa crash (kecepatan belum jadi syarat).

### Fase 5: Performa di Switch

Ini risiko terbesar. Basara adalah game hack-and-slash dengan banyak musuh di layar, jadi berat di CPU.

- [ ] Profiling: pisahkan waktu frame antara kode game hasil terjemahan, runtime/HLE, dan GPU. *(Alat siap di build kedelapan: statistik di layar dan profiler 30 detik dari menu, dibaca `tools/analysis/pcprof.py`. Target pengguna: 30 fps di 1280x720 handheld, clock standar (CPU 1020 MHz, GPU 307 MHz); minimal 960x540.)*
- [ ] Optimasi output translator (akses memori big-endian, panggilan tidak langsung, operasi paired-single → NEON). *(Build kesepuluh: muat/simpan paired-single tidak lagi lewat jalur lambat bermutex di Switch, notifikasi antar-thread dikurangi, breakpoint GX dikirim begitu frame selesai sehingga frame di atas 16,7 ms tidak lagi dipaksa ke 30 fps. Profil pertama: `testing_logs/run9`, lihat docs/STATUS.md. Build ke-12: pustaka format/accel kini di-inline (`-fno-semantic-interposition`), layout draw dan konversi vertex per tabel VAT, timebase guest dari `CNTPCT_EL0`, frameskip otomatis (menu GRAPHIC).)*
- [ ] Pindahkan kerja render dan audio ke core lain (Switch punya 3 core yang bisa dipakai; Wii hanya 1).
- [x] Atur resolusi render: docked vs handheld. *(Menu GRAPHIC, build kedelapan, belum diuji.)*
- [ ] Overclock lewat sys-clk hanya sebagai jalan terakhir, dan dokumentasikan.

**Gerbang:** frame rate asli game (30 atau 60 fps, lihat Fase 1) stabil di stage terberat, minimal saat docked.

### Fase 5b: Optimasi translator dan runtime (thread game)

Sejak build 15 renderer deko3d menganggur separuh waktu; yang membatasi FPS di
pertarungan ramai dan video adalah **thread game**: kode Wii hasil terjemahan
dan helper-nya. Profil run 17 yang dikoreksi (`pcprof.py --odd`, lihat 5b.0):
kode game terjemahan 61%, helper float/paired-single 12%, jalur lambat memori
6%, runtime lain 6%, layanan OS/VI 4,5%, tulis FIFO GX 4%. Target: thread game
≥ 2x lebih cepat di adegan ramai (≤ 16,7 ms per frame = 60 fps di clock standar).

- [x] 5b.0 Profil yang benar. Sampler PC watchdog mengambil sampel tepat setelah
  meminta safe point, jadi separuh sampel jatuh di safe point itu (layanan
  OS/VI terbaca 26%, sebenarnya 4,5%). `pcprof.py --odd` menyaring; build 18
  mengambil sampel sebelum meminta safe point.
- [x] 5b.1 Float tunggal cepat: `fmadds`/`fmsubs`/`fnmadds`/`fnmsubs`/`fmuls`
  tanpa pembulatan operand C ke 25 bit dan koreksi tie (selisih paling banyak
  1 ulp), sehingga helper 60 instruksi menjadi beberapa instruksi dan di-inline.
  Saklar `MKW_ACCURATE_SINGLE_FLOAT` untuk perilaku lama. (Build ulang semua shard.)
- [x] 5b.2 Tulis FIFO GX (gather pipe) tanpa `vector::insert` per 4 byte.
- [x] 5b.3 Jalur lambat memori: histogram alamat `Read/WriteResolvedFallback`
  per wilayah (diagnosis di build 18), lalu jalur cepat untuk wilayah yang
  sering (MMIO gather pipe 0xCC008000, locked cache 0xE0000000, mirror 0xC0...).
  Build 19: ternyata RAM biasa (5–9 juta akses/dtk) karena `ResolveRangeHost` selalu null
  di Switch; kini bias tabel halaman + jalur cepat inline, dan `psq` juga.
  Uji 19: 0 akses lambat.
- [ ] 5b.4 Load/store `psq` terkuantisasi untuk loop skinning
  (`func_8016574C`, `func_801657C4`, `func_80165844`: uji 19 ±16% thread game
  bersama helper psq). Build 21: ketiganya native (`native/basara2_skinning.cpp`,
  GQR dibaca sekali per panggilan, penunjuk host per vertex). Centang setelah
  diukur di Switch (profil `--odd`, model karakter tetap benar).
- [ ] 5b.4b Uji tabrakan `func_8002A0A8` (3,6% + PSVECSubtract/Dot/Cross
  terjemahan ±1,7%): native PSVEC* bertipe atau seluruh fungsinya.
  Build 28: seluruh fungsi native (`native/basara2_collision.cpp`).
- [ ] 5b.12 Resolusi dinamis saat GPU penghambat (build 27; uji 22: layar potret
  sebelum tempur 19 ms GPU per frame).
- [ ] 5b.4c Pengatur waktu audio: blok audio yang tidak terkejar membuat suara
  kresek; ukur setelah thread game lebih cepat.
- [ ] 5b.5 Flag kompilasi shard: -O3 dan/atau PGO (profil dari Switch) setelah
  diukur waktu dan RAM kompilasinya (WSL 7,6 GB, 72 shard).
- [ ] 5b.6 Panggilan tidak langsung (`InvokeIndirectCpu` ~1,4%): cache target
  per situs panggil.
- [ ] 5b.7 Dekoder video game (CRI Sofdec, `0x803F....`, di thread game,
  video ~48 fps): ganti IDCT/kompensasi gerak dengan versi native NEON bila
  fungsinya teridentifikasi.
  Build 22: 0x803F8A9C ternyata matrixing sintesis audio film (4% di uji 19),
  kini native NEON (`native/basara2_synth.cpp`).
  Build 24: konversi YUV→RGBA8 video 0x80407CD4 (37,5% thread game saat video,
  uji 21) native (`native/basara2_movie.cpp`). Berikutnya: dekoder MPEG
  0x8041xxxx-0x8042xxxx (0x804232D4 9,5%, 0x8041C674 8,5%, 0x80427B0C 5,7%).
  Build 26: decoder blok non-intra dan intra native (`native/basara2_mpeg.cpp`);
  sisa 0x80427B0C (5,7%), 0x80428C28 (3,6%), 0x8041A34C (3,3%) belum dibaca.

- [ ] 5b.8 Akses memori guest tanpa load tabel halaman di jalur kritis (uji 20:
  tabel halaman ±14% dan load/store 30% sampel di fungsi terjemahan teratas;
  setiap akses = bias halaman lalu datanya, dua load berantai). Pilihan:
  (a) jendela "flat" MEM1/MEM2 di stack region (`svcMapMemory` memindahkan,
  tidak membuat alias; toolkit menolak flat karena butuh dua view) dengan cek
  rentang dan basis di register tetap; (b) translator mengelompokkan akses
  dengan register basis yang sama dalam satu blok ke satu resolusi halaman
  (seperti `ResolveRangeHost` yang sudah dipakai untuk sebagian store).
  Ukur dulu dengan `tools/analysis/insnprof.py`.
- [ ] 5b.9 Inlining fungsi daun (build 29: callee 80 instruksi, pertumbuhan 120%;
  ukur di uji 24): anggaran pertumbuhan pemanggil 50% membuat
  PSVECSubtract/Dot/Cross (±1,7%) tidak ter-inline ke uji tabrakan 0x8002A0A8.
  Coba anggaran lebih besar dan ukur ukuran kode (NRO 153 MB, cache instruksi).
- [ ] 5b.10 Spill stack (16% sampel): register guest yang hidup melebihi
  register host; lihat apakah translator bisa memperpendek umur register.
- [ ] 5b.11 Layar loading dan video: profil otomatis sejak build 23
  (`pcsamples_N.bin`), lalu native untuk fungsi panasnya (dekompresi, dekoder).

Setiap langkah diukur dengan profil (`--odd`) dan FPS logika ("game" di panel
statistik) sebelum lanjut ke langkah berikutnya.

### Fase 6: Polish & distribusi

- [ ] Skrip build untuk pengguna lain yang punya disc sendiri, dengan verifikasi hash `RBSJ08` sebelum build.
- [ ] README: kebutuhan hardware, cara build, batasan yang diketahui.
- [ ] Opsional: widescreen/peningkatan resolusi (hanya kalau tidak merusak tampilan).
- [ ] Rilis hanya kode/konfigurasi/patch (GPL-3.0), tanpa file game atau hasil terjemahan.

## Risiko utama

| Risiko | Dampak | Mitigasi |
|---|---|---|
| Toolkit masih muda, dikelola sedikit orang, dan bisa ditinggalkan (NWiiRecomp sudah diarsipkan) | Tinggi | Fork semua repo yang dipakai sejak awal dan simpan commit yang dipakai. Fallback B/C sudah ada di rencana. |
| Performa di Switch tidak cukup | Tinggi | Fase 5 khusus. Referensi: nsmbw-switch mencapai 60 fps. |
| Middleware Capcom/CRI belum didukung | Sedang | Identifikasi di Fase 1, lalu buat HLE khusus. |
| Backup NAND Wii ternyata wajib, tapi tidak punya Wii | Sedang | Pastikan di Fase 0. Cari tahu apakah runtime bisa jalan tanpa NAND untuk game ini. |
| Debugging di Switch sulit | Sedang | Bring-up di PC kalau libdol-nx mendukung. Gunakan log lewat nxlink dan GDB stub Atmosphère. |
| Perilaku floating-point / paired-single berbeda dari hardware asli | Sedang | Bandingkan dengan Dolphin untuk bug fisika/animasi. |

## Langkah berikutnya (mulai dari sini)

1. Pasang WSL2 + devkitPro + .NET 8 + CMake/Ninja/Clang/Python (Fase 0).
2. Pasang Dolphin, verifikasi dump, ekstrak disc, dan isi bagian "Belum diketahui" di atas (Fase 1).
3. Clone `wii-nx`, `libdol-nx`, `libwii-nx` berdampingan di folder tanpa spasi, lalu baca `docs/` masing-masing.
4. Jalankan `wiinx-new-game` pada ISO ini (Fase 2).

## Sumber

- https://github.com/nx-mod/wii-nx (termasuk `docs/install.md`)
- https://github.com/nx-mod/wiicompiled-nx
- https://github.com/schuler-ph/nsmbw-switch
- https://github.com/patchzyy/Wiicompiled
- https://github.com/Zontex/wii-recomp
- https://github.com/ExpansionPak/DolRecomp
- https://github.com/RetroPortingToolKit/powerpc-recomp-core
- https://github.com/LockingFR/mkw-switch-recomp
- https://github.com/BlackLineInteractive/NWiiRecomp
- https://git.axiodl.com/encounter/aurora
