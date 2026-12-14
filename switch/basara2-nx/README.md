# basara2-nx

Sengoku Basara 2 Heroes (`RBSJ08`, revisi 0, NTSC-J) sebagai program Switch
(`.nro`) lewat static recompilation dengan
[libdol-nx](https://github.com/nx-mod/libdol-nx) + [libwii-nx](https://github.com/nx-mod/libwii-nx).

Folder ini adalah proyek game untuk toolkit nx-mod. Isinya hanya konfigurasi
dan kode native buatan sendiri. Disc, kode hasil terjemahan, dan `.nro` tidak
pernah ada di sini: semuanya dibuat ulang dari disc milik sendiri.

| File | Isi | Asal |
|---|---|---|
| `recomp.yml` | proyek translator: entry point, basis SDA, peta fungsi, letak libdol-nx | `wiinx-new-game`, lalu `function_map` dan `display_name` ditambah |
| `game.toml` | identitas disc + SHA-256 `main.dol` | `wiinx-new-game` |
| `bindings.json` | alamat native SDK di game ini (304) | `wiinx-scan scan` + `wiinx-find-globals --bind`, tanpa binding `memset` yang salah |
| `globals.json` | alamat 61 variabel global SDK | `wiinx-find-globals` |
| `native/basara2_game.cpp` | layout scheduler OS milik game ini | `wiinx-scan os-globals` |

## Build

Dari root repo, di WSL2:

```sh
tools/setup-wsl.sh                       # sekali: toolkit, .NET 8, UAM, patch
tools/build-basara.sh output/disc --stage output/sdmc
```

Detailnya ada di `../../README.md`.

## Status

Lihat `../../docs/STATUS.md`.
