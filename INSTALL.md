# Panduan pemasangan wtno-nx

Panduan ini menjelaskan cara membuat dan memasang **Wolfenstein: The New Order** (Xbox 360) di Nintendo Switch
sebagai homebrew `.nro`.

Repositori ini hanya berisi kode, skrip dan patch. Tidak ada berkas game maupun berkas jadi yang dibagikan. Program,
kode hasil rekompilasi dan pustaka shader dibuat di komputer Anda sendiri dari **salinan disc Anda sendiri**. NRO
berisi kode game yang sudah diterjemahkan, dan pustaka shader menyimpan shader asli game. Keduanya merupakan turunan
dari game, sehingga tidak boleh disebarkan.

Urutan pengerjaannya:

1. Ekstrak keempat disc.
2. Rekompilasi `default.xex` menjadi kode C++.
3. Siapkan toolchain Switch, lalu bangun NRO.
4. Jalankan NRO di konsol untuk mengambil shader game.
5. Bangun pustaka shader di komputer.
6. Salin semuanya ke kartu SD.

## Kebutuhan

| Kebutuhan | Rincian |
|---|---|
| Nintendo Switch | Atmosphère dan Homebrew Menu |
| Kartu microSD | Ruang kosong sekitar 18 GB, exFAT disarankan (berkas terbesar 3,2 GB) |
| Image disc | Wolfenstein: The New Order Xbox 360 retail, keempat disc, dalam bentuk `.iso` (XGD3) |
| Komputer | Linux, ruang kosong sekitar 20 GB, `clang` 19 atau lebih baru, `cmake`, `ninja`, `python3`, `git` |
| Untuk pustaka shader | `dxc` (DirectX Shader Compiler) dan `spirv-val`, misalnya dari Vulkan SDK |

`default.xex` keempat disc berisi kode yang sama. Yang dipakai selama pengembangan:

| Disc | SHA-256 `default.xex` |
|---|---|
| 1 | `40b5b8d29214f1b93aec28c99030404c9571e1ac1db56a47aebebc31eff91151` |
| 2 | `21d38c900496a7ab48e1b2e38e0de466f78d7c7cda449779e7c8f72ef88fa785` |
| 3 | `e940173316b674d6a53a82c4ea99207a3635671ec6acb6bd435c3edd82018121` |
| 4 | `e4cde1e72a51c6e1c277a2454fc9a7e10160fe446a16277475a03ba95848f743` |

Ambil repositori beserta submodulnya:

```
git clone --recursive https://github.com/ipungsx/wolfensteinTNOX360-Port-Switch.git wtno-nx
cd wtno-nx
```

## Langkah 1. Ekstrak keempat disc

```
python3 wtno/tools/stage_sd.py "Wolfenstein - The New Order (Disc 1).iso" -o game
python3 wtno/tools/stage_sd.py "Wolfenstein - The New Order (Disc 2).iso" -o game
python3 wtno/tools/stage_sd.py "Wolfenstein - The New Order (Disc 3).iso" -o game
python3 wtno/tools/stage_sd.py "Wolfenstein - The New Order (Disc 4).iso" -o game
```

Setiap disc masuk ke foldernya sendiri, `game/disc1` sampai `game/disc4`, sesuai berkas `dvdN.discid` di disc itu.
Folder `$SystemUpdate`, berkas `AvatarAssetPack` dan `nxeart` dilewati. Skrip ini boleh dihentikan dan dijalankan
ulang.

Di Windows, `extract-xiso` (https://github.com/XboxDev/extract-xiso) juga bisa dipakai:
`extract-xiso.exe -x "<disc N>.iso" -d game\discN`.

**Jangan menggabungkan disc.** Nama berkas yang sama (`base/gameresources.resources`, `virtualtextures/_vmtr.pages`,
`c01p1.pages` dan lainnya) berisi data yang berbeda di tiap disc.

| Disc | Peran |
|---|---|
| Disc 1 | Disc instalasi: data bersama (di Xbox 360 disalin ke hard disk; di port ini dibaca langsung dari folder `disc1`) |
| Disc 2 | Disc main, bab 1 sampai 4 |
| Disc 3 | Disc main, bab 5 sampai 11 |
| Disc 4 | Disc main, bab 12 sampai 16 |

## Langkah 2. Rekompilasi XEX

```
wtno/tools/codegen.sh game/disc1/default.xex
```

Pada pemakaian pertama, skrip ini membangun alat `rexglue` v0.10.0. Setelah itu skrip menghasilkan sekitar 234 MB
kode C++ ke `wtno/recomp/generated/default/`. Folder tersebut tidak pernah masuk ke repositori. Hasilnya harus bersih
(tanpa baris `Unresolved`).

### Opsional: ikon dari disc

```
REX_DUMP_SECTIONS=dump wtno/out/host-sdk/out/linux-amd64/rexglue -f codegen wtno/recomp/wtno_manifest.toml
python3 wtno/tools/make_icon.py dump/image_82000000.bin
```

Perintah ini membuat ikon Homebrew Menu dari gambar judul resmi di `default.xex` Anda dan menyimpannya di
`wtno/assets/icon.jpg`, yang juga tidak pernah masuk ke repositori. Tanpa langkah ini, NRO memakai ikon netral
`wtno/res/icon.jpg`.

## Langkah 3. Driver Vulkan, SDK dan NRO

Pasang devkitPro (devkitA64 dan libnx; https://devkitpro.org/wiki/Getting_Started). Apabila devkitpro.org tidak
dapat diakses, `toolchain/build_devkita64.sh` dan `toolchain/build_libnx.sh` membangunnya dari sumber di GitHub.
Kebutuhan lain di Ubuntu 24.04: `cmake ninja-build python3 git meson python3-mako llvm-15-dev libllvmspirvlib-15-dev
libclc-15-dev libclang-15-dev clang`, Rust (`rustup`, beserta `bindgen-cli` dan `cbindgen` dari `cargo install`).

```
bash wtno/tools/build_switch.sh
```

Skrip ini, tanpa Docker:

1. membangun driver Mesa/NVK untuk Horizon (mesa-switch beserta patch di `patches/mesa-switch/`) ke `sdk/nvk/lib/`,
   termasuk zlib, expat, zstd untuk Switch dan pustaka standar Rust aarch64 bila belum ada;
2. menyiapkan ReXGlue 0.10.0 seperti yang dipin F.E.A.R. NX (`patches/native-vulkan/`), lalu patch proyek ini di
   `wtno/sdk-patches/`;
3. membangun `wtno/out/sw/wtno.nro`.

Tidak ada lagi langkah pengambilan shader: shader game diterjemahkan ke SPIR-V saat game berjalan.

## Langkah 6. Kartu SD

```
sdmc:/switch/wtno-nx/
    wtno-nx.nro              wtno/out/sw/wtno.nro, diganti namanya
    game/
        disc1/   default.xex  dvd1.discid  base/  virtualtextures/
        disc2/   default.xex  dvd2.discid  base/  virtualtextures/
        disc3/   default.xex  dvd3.discid  base/  virtualtextures/
        disc4/   default.xex  dvd4.discid  base/  virtualtextures/
```

Folder `disc1` sampai `disc4` juga boleh diletakkan langsung di samping NRO (tanpa folder `game/`).

Program menulis sendiri:

| Berkas | Isi |
|---|---|
| `wtno_disco.txt` | Disc yang sedang "ada di baki". Hapus untuk mulai lagi dari Disc 1 |
| `wtno_relanzar.bin` | Catatan sementara saat game menjalankan ulang dirinya setelah ganti disc. Setelah dibaca menjadi `wtno_relanzar.last` |
| `game/disc1/version.txt` | Penanda 4 byte bahwa data Disc 1 "terinstal" (lihat bagian Ganti disc) |
| `userdata/` | Profil dan data simpanan |
| `cache/` | Cache pipeline Vulkan; shader yang baru pertama kali muncul dikompilasi lalu disimpan di sini |
| `wtno-nx.toml` | Pengaturan (opsional), format `nama = nilai` |

## Instalasi Disc 1 dan ganti disc

Di Xbox 360, game menyalin data bersama Disc 1 (±6,5 GB) ke dua paket di hard disk, `INSTALLED_DATA_1` dan
`INSTALLED_DATA_2`, sedikit demi sedikit setiap frame. Port ini **melewati salinan itu**: kedua paket langsung
dibaca dari folder `game/disc1` (hanya-baca), dan program menulis `game/disc1/version.txt` (nilai 4) agar game
menganggap instalasi sudah lengkap. Disc 1 karena itu harus tetap ada di kartu SD.

Saat pindah bab, game meminta disc lain. Port ini langsung "memasukkan" folder disc yang diminta tanpa dialog dan
memberi tahu game bahwa pergantian selesai. Setelah itu game menjalankan ulang dirinya: di Switch, NRO menyimpan
catatan relaunch (`wtno_relanzar.bin`) lalu keluar dengan bersih. **Buka wtno-nx lagi**, dan game melanjutkan di
disc baru dengan data peluncurannya (tulisan "DISC N - CONTINUING" muncul beberapa detik di atas layar). Restart otomatis lewat Homebrew Loader tidak dipakai
karena thread game masih hidup saat NRO berikutnya dimuat ke proses yang sama, sehingga crash. Di log, baris
`[disco]` dan `XamSwapDisc` menunjukkan alurnya.

## Uji di PC (Linux)

Program yang sama, dengan renderer Vulkan yang sama, bisa dibangun untuk Linux (`wtno/sdk-patches/0002` hanya
berpengaruh di desktop):

```
cmake -S wtno -B wtno/out/linux -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang-19 \
  -DCMAKE_CXX_COMPILER=clang++-19 -DCMAKE_C_FLAGS=-march=x86-64-v2 -DCMAKE_CXX_FLAGS=-march=x86-64-v2 \
  -DREXSDK_DIR=$PWD/third_party/rexglue-sdk -DREXGLUE_GPU_XENOS_EXPORT_ALL=ON
cmake --build wtno/out/linux --target wtno
```

Letakkan `wtno`, `librexruntime.so` dan `librexgpu-xenos.so` di samping folder `game/`, lalu jalankan
`./wtno --mnk_mode=true` (keyboard sebagai kontroler: Space = A, Return = Start). `--nx_renderer=xenos
--gpu_plugin=xenos` memakai backend Xenos bawaan SDK sebagai pembanding. Setiap 10 detik log mencatat fps, jumlah
draw, dan draw yang dilewati beserta alasannya (`nx_native_stats_seconds`).

## Log dan diagnostik

Log ditulis ke `sdmc:/switch/wtno-nx/logs/`. Apabila menemukan masalah, sertakan folder tersebut beserta keterangan
singkat tentang lokasi dan waktu kejadiannya.

Pengaturan port dibuka dengan **L + R + kanan pada D-pad**. `nx_native_trace_output = true` di `wtno-nx.toml`
menambahkan jejak renderer ke log.

Di build desktop, membuat berkas kosong bernama `dumpframe` di folder kerja akan mencatat semua draw, clear dan
resolve dari satu frame berikutnya ke log, beserta isi render target pada setiap resolve (`dump_*.raw`).

## Jika ada masalah

| Gejala | Tindakan |
|---|---|
| `Not an Xbox 360 disc image` | Image bukan XGD3 atau XISO, atau berkasnya rusak |
| `no default.xex or dvdN.discid` | Image bukan disc Wolfenstein: The New Order |
| `default.xex sha256 ... is not the retail one` | Versi disc berbeda. Ulangi langkah 2 dari XEX Anda |
| Gagal di bagian Mesa/NVK | Periksa paket LLVM 15, `bindgen`, dan pustaka Rust aarch64, lalu ulangi langkah 3 |
| `wtno: no game found` | Folder `game/disc1` sampai `game/disc4` belum ada di samping NRO |
| `the game asks for disc N, which is not in game/discN` | Folder disc tersebut belum disalin |
| Keluar sendiri setelah ganti disc | Normal: buka wtno-nx lagi untuk melanjutkan di disc baru |
| Efek atau objek hilang sesaat | Pipeline sedang dikompilasi; hasilnya disimpan di `cache/` |
