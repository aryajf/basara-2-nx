# Fakta game: Sengoku Basara 2 Heroes (Wii, `RBSJ08`)

Hasil Fase 1 (12 Desember 2026). Semua angka dibaca langsung dari disc milik
sendiri dengan Dolphin 2609 (`DolphinTool`) dan tool libdol-nx.

## Disc

| Item | Nilai |
|---|---|
| Judul internal | `BASARA2 HEROES` (戦国BASARA2 英雄外伝) |
| Game ID / Title ID | `RBSJ08` / `000100005242534a` |
| Revisi / region | 0 / NTSC-J |
| IOS (dari TMD) | IOS21 |
| Serial Redump | RVL-RBSJ-0-JPN (http://redump.org/disc/43394/) |
| Ukuran image | 4.699.979.776 byte (ukuran penuh) |

### Verifikasi dump

| | Dump ini | Redump (RVL-RBSJ-0-JPN) |
|---|---|---|
| CRC32 | `88a3fe38` | `64bec0c5` |
| SHA-1 | `f2abfad604caf026ef7cf8a6adaa551ea7ee4e53` | `819b180e1df65dc942a5d8d06990369d77a7af69` |

- **Hash tidak cocok dengan Redump.** Penyebabnya: area kosong disc sudah
  di-*scrub* (diisi nol, bukan junk data asli). Contoh: `0x4000000`–`0xF000000`
  berisi nol semua. Ini khas image hasil konversi dari WBFS/NKit atau
  "Wii Scrubber".
- `DolphinTool verify` melaporkan **"Problems Found: No"**: hash tree partisi
  game (H0–H3) valid, jadi isi game utuh dan aman dipakai untuk recomp.
- Untuk build yang bisa direproduksi orang lain, pakai SHA-256 `main.dol` di
  bawah sebagai acuan, bukan hash image.

## Executable

Satu executable saja: **tidak ada REL/RSO**. Translator cukup membaca `main.dol`.

| Item | Nilai |
|---|---|
| `main.dol` | 5.334.144 byte |
| SHA-256 | `df624991eccb323613f05604032246d71b065e3d5459a20010e1920cd7f3b316` |
| Entry point | `0x8000403C` |
| text0 (`.init`) | `0x80004000` + `0x24E0` |
| text1 (`.text`) | `0x80028EE0` + `0x46A300` (4,4 MB kode) |
| data7/data8 (`extab`/`extabindex`) | `0x800064E0` + `0x10580`, `0x80016A60` + `0x12480` |
| BSS | `0x80511280` + `0x1585A0` |
| `_SDA_BASE_` (r13) / `_SDA2_BASE_` (r2) | `0x80667C80` / `0x8066B100` |
| Fungsi (hasil `wiinx-scan functions`) | 19.178 titik awal; 19.457 fungsi setelah terjemahan |

Ada kode asm paired-single buatan Capcom sendiri yang memakai bentuk *record*
(`ps_neg.`, `ps_add.` di `0x800A8720`/`0x800A8740`), sehingga translator perlu
patch kecil (lihat `patches/`).

## RVL SDK

Semua library build `0x4199_60831` (Nov 2006 – Mei 2007), kecuali HBM:

| Library | Build |
|---|---|
| AI, DSP, EXI, GX, NAND, SC, SI, VI | 30 Nov 2006 |
| AX | 18 Des 2006 |
| DVD, OS | 24 Apr 2007 |
| HBM (HOME Menu) | 7 Mei 2007 (`0x4199_60726`) |
| KPAD, WPAD | 17 Mei 2007 |

Tidak ada NW4R (lyt/g3d/snd), EGG, atau THP. Build SDK ini lebih tua dari semua
game yang sudah dipetakan nx-mod (MKW 2008, NSMBW 2009, dst.), jadi pencocokan
signature hanya menemukan sebagian:

- **303 native ter-bind** lewat signature + 3 lewat `wiinx-find-globals`
  (`VIInit`, `VISetPreRetraceCallback`, `VISetPostRetraceCallback`).
- 121 native tidak cocok. Sebagian memang tidak dipakai game ini (EGG, nw4r,
  THP, RFL). Yang perlu perhatian di Fase 3: `OSGetCurrentThread`,
  `OSSleepTicks`, `EXIInit`, `DVDInit`, `GXSetScissor`,
  `GXBegin/EndDisplayList`, dan seluruh API `NAND*` (save game).
- 61 variabel global SDK ditemukan (`globals.json`).
- Layout scheduler OS ditemukan otomatis (`native/basara2_game.cpp`).

## Middleware

Semuanya dikompilasi ke dalam `main.dol`, jadi ikut diterjemahkan seperti kode
game. Tidak perlu HLE khusus, tapi berat di CPU.

| Middleware | Versi | Fungsi |
|---|---|---|
| CRI ADX (ADXF 7.63, ADXT 10.03, ADXWII 1.01, AHX 1.59, AXRNA 1.11) | Feb 2007 | streaming audio (musik, suara) lewat AX |
| CRI Sofdec (SFD/MPV/MPS 2.006, SFH, SFX, SUD, CFT, DCT) | Des 2006 | video FMV MPEG, didekode software |
| "CAPCOM Basara2Wii Flash Memory System" | — | sistem save di atas NAND |

## Isi filesystem

Hampir semua data ada di 3 arsip **CRI AFS** (little-endian, warisan versi
PS2). Ada 25 folder di FST, tapi semuanya kosong.

| File | Ukuran | Entri | Isi |
|---|---|---|---|
| `linkData.afs` | 944.601.088 | 14.241 | data game (model, tekstur, parameter, `#ID#`, `spk`, `eppk`, ...) |
| `linkDt01.afs` | 1.454.065.664 | 407 | video Sofdec (MPEG-PS, header `000001BA`), file terbesar 136 MB |
| `linkDt02.afs` | 1.879.459.840 | 21.399 | audio ADX (header `8000xxxx`) |
| `*.alg` | 48–49 byte | — | path dari mesin dev Capcom (`d:\basara2gW\linkData\...`) |
| `opening.bnr` | 511.472 | — | banner Wii Menu |

## Controller

- **Didukung: Wii Remote + Nunchuk, dan Classic Controller.** Sumber: halaman
  produk resmi Nintendo ("対応コントローラ：Wiiリモコン+ヌンチャク、クラシックコントローラ",
  https://www.nintendo.co.jp/wii/software/rbsj/).
- **Controller GameCube tidak didukung.** Halaman resmi tidak menyebutnya, dan
  di `main.dol` tidak ada banner `<< RVL_SDK - PAD`. `PADInit`/`PADRead` juga
  tidak ditemukan scanner (`SIInit` memang ada, tapi itu bagian sistem).
- Library: WPAD + KPAD. Di kode ada kelas `cOptionController` dan `classPAD_WORK`.
- Di wii-nx, controller Switch tampil sebagai Wii Remote + Classic Controller.
  Karena game ini mendukung Classic Controller, seluruh tombol pad Switch
  langsung terbaca tanpa pemetaan khusus. Mode Wii Remote + Nunchuk (gerak
  dengan stick Nunchuk) tidak dibutuhkan.

## Belum diketahui (perlu Dolphin + bermain)

- Frame rate asli (30 atau 60 fps) di menu dan gameplay.
- Video referensi: logo Capcom, menu, satu stage, satu cutscene.

## Versi terjemahan Indonesia (`Sengoku Basara 2 Heroes Indonesia.iso`)

Game ID `RBSJ08`, Title ID `000100005242534a` (sama dengan asli). Diekstrak ke
`output/disc2`. `main.dol` SHA-256 `8f368ecf...0d61`: section kode identik
dengan asli (FNV-1a 64 per 8 byte = `332c83583dd12231`), data beda hanya 64 byte
di `0x804DDA18` (judul save data: "Basara 2 Heroes 2 in 1 Data simpan"). File
yang beda ukuran: `linkData.afs`, `linkDt01.afs`, `opening.bnr`.
