# android_vendor_mediatek_kernel_modules-6.12 (X6837 / MT6789)

Fork dari `mt6789-transsion/android_vendor_mediatek_kernel_modules-6.12` (`lineage-23.2@311196bfca`)
yang disesuaikan untuk Android 17 (LineageOS 24.0) pada Infinix HOT 40 Pro (`X6837`).

## Penyesuaian yang Diterapkan
1. **`connectivity/gps/gps_pwr/Kbuild`**: mengaktifkan kembali `gps_pwr.o` (dipakai oleh `init.gps_pwr.rc` di vendor tree; membutuhkan `mtk_conn_pwr.ko` dari `android_kernel_devices_modules-6.12`).
2. **`Makefile` & `build_vendor_modules.sh`**: wrapper staged OOT build yang mengatur `TOP` symlink sementara dan chaining `KBUILD_EXTRA_SYMBOLS` (`devices_modules/Module.symvers` -> `connectivity/common/Module.symvers` -> `wlan`, `bt`, `fmradio`, `gps`, `gpu/mt6789`).

## Catatan Penting / Gap
- `connfem/` tidak tersedia di upstream ini (cek `init.connfem.rc` pada boot pertama).
- `gpu/mt6789` menggunakan Mali Avalon `r54p1-12eac0` (JM); pasangan dengan userspace Mali blob di `vendor_infinix_X6837` belum diuji runtime di hardware.
- Kompilasi C kernel 6.12 harus dijalankan di build server Linux x86_64 melalui `drtechn27/x6837_kernel_manifest-6.12/build_kernel.sh`.
