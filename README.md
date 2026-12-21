# basara-2-nx

Port *Sengoku Basara 2 Heroes* (Wii, `RBSJ08`) ke Nintendo Switch lewat
**static recompilation**: kode PowerPC dari `main.dol` diterjemahkan ke C++
sekali, lalu dikompilasi ke ARM64 bersama runtime
[libdol-nx](https://github.com/nx-mod/libdol-nx) dan
[libwii-nx](https://github.com/nx-mod/libwii-nx) menjadi homebrew `.nro`.
Bukan emulator.

> Repo ini hanya berisi skrip, konfigurasi, dan patch. Disc, file hasil
> ekstrak, kode C++ hasil terjemahan, dan `.nro` adalah turunan game milik
> Capcom: semuanya dibuat dari disc milik sendiri dan **tidak boleh** di-commit
> atau dibagikan.

Rencana kerja: [PLAN.md](PLAN.md). Status terkini: [docs/STATUS.md](docs/STATUS.md).
Fakta disc dan executable: [docs/FACTS.md](docs/FACTS.md).

## Kebutuhan

- Windows 10/11 dengan WSL2 (Ubuntu), atau Linux.
- devkitPro di WSL: `switch-dev`, `deko3d`, `switch-mesa`,
  `switch-libdrm_nouveau`, `uam` (https://devkitpro.org/wiki/devkitPro_pacman).
- Ruang disk: sekitar 4,1 GB untuk disc hasil ekstrak, dan sekitar 6 GB di
  WSL untuk toolkit, .NET 8, kode hasil terjemahan, dan object file.
- RAM: build memakai sekitar 1–2 GB per job kompilasi (default 3 job).
- Untuk bermain: Switch dengan custom firmware (Atmosphère) + homebrew menu.

## Langkah build

1. **Ekstrak disc** (Windows, PowerShell). Pembaca disc libdol-nx belum bisa
   mendekripsi partisi Wii, jadi bagian ini memakai DolphinTool:

   ```powershell
   powershell -ExecutionPolicy Bypass -File tools\extract-disc.ps1 `
       -Iso "C:\...\Sengoku Basara 2 Heroes.iso" -Out output
   ```

2. **Siapkan toolkit** (WSL, sekali saja). Skrip ini memasang paket apt (minta
   sudo), .NET 8 SDK, toolkit nx-mod pada commit yang dipin, patch dari
   `patches/`, UAM untuk Switch, dan tool host `wiinx-disc`:

   ```sh
   tools/setup-wsl.sh
   ```

3. **Ikon NRO** (opsional, Windows). Taruh gambar cover sebagai
   `cover-art.jpg` di root repo, lalu buat ikon 256x256:

   ```powershell
   powershell -ExecutionPolicy Bypass -File tools\make-icon.ps1
   ```

   Hasilnya `switch/basara2-nx/icon.jpg` (tidak di-commit). Nama pembuat dan
   versi di homebrew menu diambil dari `switch/basara2-nx/nro.ini`.

4. **Terjemahkan dan build** (WSL):

   ```sh
   tools/build-basara.sh output/disc --stage output/sdmc
   ```

   Langkahnya: verifikasi `main.dol` (SHA-256), salin proyek
   `switch/basara2-nx/` ke `~/nx/basara2-nx`, buat peta fungsi, terjemahkan
   19.457 fungsi ke C++ (sekitar 3 menit), lalu kompilasi 72 shard + runtime
   menjadi `~/nx/basara2-nx/build/basara2-nx.nro`.

5. **Salin ke kartu SD**. Switch tidak perlu disambung ke PC: cukup salin file
   lewat card reader atau FTP/MTP. Di PC ini folder siap-salinnya
   `output\sdmc\`: salin folder `switch` di dalamnya ke root kartu SD.
   `disc` di sana adalah junction ke `output\disc`, dan Explorer
   menyalin isinya (±4,1 GB). Semuanya ada di satu folder, dengan satu NRO:

   ```
   sdmc:/switch/basara2-nx/
   ├── basara2-nx.nro                 (yang dijalankan dari homebrew menu)
   ├── splash.rgba                    (gambar splash, opsional)
   ├── disc/                          (sys\ dan files\ dari disc sendiri)
   ├── disc2/                         (opsional: versi terjemahan Indonesia)
   └── system/                        (Wii yang diemulasikan)
       ├── dsp_coef.bin               (ROM koefisien DSP, dari Dolphin, GPL)
       └── bootstrap/shared2/wc24/    (file awal NAND baru, dari Dolphin; WAJIB)
   ```

   Saat berjalan, game menambahkan `system/nand/` (save), `system/config/`,
   `logs/`, `cache/`, `screenshots/`, `save_backup/` dan `port_settings.ini` di
   folder yang sama. Tanpa `system/bootstrap`, runtime berhenti dengan "Unable
   to initialize managed NAND: no bootstrap payload found".

   **Dari layout lama** (sampai build 19: `sdmc:/wii-nx/games/basara2-nx/` dan
   `sdmc:/wii-nx/system/`, plus NRO kedua di `sdmc:/switch/`): taruh NRO baru di
   `sdmc:/switch/basara2-nx/` dan jalankan. Saat mulai, game memindahkan
   (rename di kartu yang sama, tanpa menyalin) isi `sdmc:/wii-nx/system/`,
   `sdmc:/wii-nx/config/` dan `sdmc:/wii-nx/games/basara2-nx/` (disc, save,
   pengaturan, log) ke folder baru; yang sudah ada di folder baru tidak
   ditimpa, dan file `.nro` lama tidak disentuh. Setelah game jalan, NRO lama
   (`sdmc:/switch/basara2-nx.nro` dan yang di `sdmc:/wii-nx/...`) dan sisa
   folder `sdmc:/wii-nx/` boleh dihapus sendiri.

   Jalankan dari homebrew menu lewat *title override* (tahan R saat membuka
   sebuah game), bukan applet mode, supaya memori cukup. Log ada di
   `sdmc:/switch/basara2-nx/logs/`. NAND Wii tidak wajib: runtime membuat
   NAND baru di `sdmc:/switch/basara2-nx/system/`. Untuk log langsung lewat
   Wi-Fi, lihat `tools/listen-log.ps1`.

## Menu utama (sebelum splash)

Saat NRO dijalankan, menu utama muncul lebih dulu: **Mulai game**,
**Pengaturan**, **Update game**, **Keluar**, di kolom kiri layar. Pilih dengan
stik, D-pad (A untuk memilih) atau sentuh layar.

**Mulai game** membuka pilihan versi: **Original** (`disc/`) atau
**Indonesia** (`disc2/`, hasil ekstrak ISO terjemahan:
`tools\extract-disc.ps1 -Iso "... Indonesia.iso" -Out output -Name disc2`).
Versi yang foldernya tidak ada atau tidak lengkap tampil abu-abu. Keduanya satu
kode (`main.dol` terjemahan hanya beda teks judul save), jadi satu NRO, dan
save-nya sama (folder NAND yang sama).

- **Pengaturan** membuka panel yang sama dengan menu di dalam game (semua tab,
  termasuk bahasa), juga bisa disentuh; B kembali dan menyimpan. Item yang
  baru berarti setelah game jalan (keluar, screenshot, profiler, trace, layar
  controller) tidak aktif di sini.
- **Update game** mengambil rilis terbaru sebuah repo GitHub lewat HTTPS
  (sertifikat diverifikasi dengan `system/cacert.pem`), mengunduh asetnya
  (`basara2-nx.nro`) ke samping NRO dan menggantinya (yang lama disimpan
  sebagai `.nro.old`). Repo diatur di
  `sdmc:/switch/basara2-nx/system/config/update.ini`:

  ```ini
  repo = owner/nama-repo
  asset = basara2-nx.nro
  # untuk repo privat: token GitHub (hanya izin baca isi repo)
  token =
  ```

  Bawaan `repo = aryajf/basara-2-nx` (repo ini), aset `basara2-nx.nro`, tag
  rilis berupa versi (`v0.1.0`; sama dengan versi NRO yang jalan = sudah
  terbaru). NRO berisi kode game hasil terjemahan: hanya boleh dilampirkan ke
  rilis bila repo itu privat (lalu isi `token`, izin Contents: read saja).
- Gambar: `tools\make-menu-art.ps1` membuat latar, tombol sapuan kuas, kartu
  popup dan font tulisan tangan dari `main-menu-v2.png` dan `menu-popup.png`
  (root repo), dan `build-basara.sh` menanamnya ke NRO (updater ikut
  membawanya). Musik: `main-menu.mp3` (root repo), disalin `--stage`. Tidak ada
  yang di-commit. Tanpa gambar: menu polos.

## Menu setting di dalam game

Tahan **Minus + Plus** bersamaan untuk membuka atau menutup menu (B juga
menutup). Game tetap berjalan di belakang tapi tidak menerima tombol selama
menu terbuka. Tab dipindah dengan L/R, pilihan dengan atas/bawah, nilai dengan
kiri/kanan, dan A untuk menjalankan.

| Tab | Isi |
|---|---|
| GAME | Tampilan FPS (mati / angka / statistik), backup dan pulihkan save game (3 slot), profiler performa 30 detik, keluar dari game dengan rapi |
| GRAPHIC | Preset (Very Low sampai Ultra), sinkron frame (Wii vsync atau Cepat), resolusi render handheld dan docked (Auto, 640x480 sampai 1920x1080), anti-aliasing (FXAA), penajaman layar, filter tekstur (bawaan, bilinear, nearest), anisotropic filtering (sampai 16x), detail tekstur (LOD), cek perubahan tekstur (akurat atau cepat), frameskip (mati, auto) |
| CONTROLLER | Tombol Switch untuk tiap tombol Classic Controller, reset ke bawaan, dan layar controller sistem untuk 2 pemain (pasangkan Joy-Con, satu controller per pemain atau satu Joy-Con miring per pemain) |
| LANGUAGE | Bahasa menu: English (bawaan), Bahasa Indonesia, 日本語, Русский |

Pengaturan disimpan di `sdmc:/switch/basara2-nx/port_settings.ini`
(hapus untuk kembali ke bawaan), backup save di `.../save_backup/`. Tidak ada
save state: lihat docs/STATUS.md.

### Backup dan restore save game

Save game ada di `sdmc:/switch/basara2-nx/system/nand/title/00010004/5242534a/data/`
(folder yang sama untuk versi Original dan Indonesia).

**Backup (dari menu):** tahan Minus + Plus, tab GAME, pilih slot (1-3), lalu
Backup. Salinan masuk ke `sdmc:/switch/basara2-nx/save_backup/slotN/`.

**Restore (dari menu):** pilih slot yang sama, lalu Restore. Save yang sedang
dipakai disimpan dulu ke `save_backup/before_restore/`. Folder itu ditimpa tiap
restore, jadi salin keluar dulu kalau save lama masih penting.

**Backup manual:** salin seluruh isi folder `data/` di atas ke PC lewat MTP atau
kartu SD. Untuk mengembalikan, taruh isinya (file `banner.bin` dan file save game
di dalamnya) langsung di `save_backup/slotN/`, lalu Restore di menu.

**Memakai save dari sumber lain (mis. save 100% dari internet):** port ini hanya
membaca *folder data* gaya Dolphin, bukan file `data.bin` / `savegame.bin`
terenkripsi dari konsol Wii. Mengganti nama atau menyalin `data.bin` langsung ke
slot tidak akan berhasil: game tidak menemukan save-nya dan menawarkan format.
Ubah dulu di PC, dengan salah satu cara:

- **Skrip repo ini:** `python3 tools/wiisave-convert.py data.bin folder-hasil`
  (butuh `openssl`; dijalankan di WSL/Linux). Hasilnya `banner.bin` dan file
  save game (`basara2w.dat`).
- **Dolphin:** File, Import Wii Save, pilih `data.bin`, lalu ambil folder
  `<folder Dolphin>/Wii/title/00010000/5242534a/data/`.

Lalu salin isi folder hasil (bukan file `data.bin`-nya) ke
`sdmc:/switch/basara2-nx/save_backup/slot1/`, pilih slot 1 di menu GAME, dan
Restore. Save harus untuk game Sengoku Basara 2 Heroes versi Jepang (ID `RBSJ`).

Backup dulu save yang ada sebelum restore, dan jangan menjalankan game saat
menyalin file ke SD.

Tombol Capture Switch berfungsi (NRO meminta izinnya saat mulai). Sebagai
cadangan, GAME → Ambil screenshot menyimpan frame game sebagai BMP di
`sdmc:/switch/basara2-nx/screenshots/`.

Splash: `tools\make-splash.ps1` mengubah `splashscreen.jpg` (root repo, tidak
di-commit) menjadi `switch/basara2-nx/splash.rgba`, yang disalin
`build-basara.sh --stage` ke `sdmc:/switch/basara2-nx/`. Gambar itu tampil
sejak boot, selama game memuat, dan menggantikan layar strap Wii; tanpa file
itu teks boot yang lama kembali.

Controller: Joy-Con yang dilepas dari konsol saat game berjalan (atau controller
yang mati) memunculkan layar controller sistem setelah satu detik tanpa
controller, seperti game Switch biasa. Pemain 2 memakai controller kedua
(Pro Controller, sepasang Joy-Con, atau satu Joy-Con miring); atur lewat
CONTROLLER → Atur controller (2 pemain).

Untuk log yang lengkap, keluar lewat menu (GAME → Keluar dari game). Hasil
profiler (`logs/pcsamples.bin`) dibaca dengan `tools/analysis/pcprof.py`.

## Isi repo

| Path | Isi |
|---|---|
| `switch/basara2-nx/` | proyek game untuk toolkit nx-mod (recomp.yml, bindings, native) |
| `tools/setup-wsl.sh` | Fase 0: lingkungan build |
| `tools/build-uam.sh` | UAM (shader compiler deko3d) sebagai library Switch |
| `tools/extract-disc.ps1` | Fase 1: verifikasi + ekstrak disc dengan DolphinTool |
| `tools/build-basara.sh` | disc → C++ → `.nro` (+ `--stage` untuk folder kartu SD) |
| `tools/listen-log.ps1` | penerima log UDP dari Switch (opsional) |
| `tools/make-icon.ps1` | ikon NRO 256x256 dari `cover-art.jpg` |
| `tools/make-splash.ps1` | splash 1280x720 (RGBA mentah) dari `splashscreen.jpg` |
| `tools/make-menu-art.ps1` | gambar menu utama dari dua gambar desain, ditanam ke NRO |
| `tools/make-menu-font.ps1` | font menu (atlas glyph Latin, Kirilik, Jepang dari Yu Gothic UI), dijalankan otomatis oleh `build-basara.sh` |
| `tools/analysis/` | alat analisis DOL, dump memori, dan profil (`pcprof.py`) |
| `patches/libdol-nx/` | patch untuk toolkit yang dibutuhkan game ini |
| `docs/` | fakta game dan status |

## Lisensi

Skrip, konfigurasi, dan patch di repo ini: GPL-3.0-or-later, mengikuti
toolkit nx-mod. *Sengoku Basara 2 Heroes* © Capcom.
