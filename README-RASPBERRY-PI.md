# Instalacja na Raspberry Pi 3B+ — Full Touch UI dla XDJ-RX3

Ten dokument opisuje instalację i konfigurację portu projektu **Full Touch UI for XDJ-RX3** na
**Raspberry Pi 3B+** z ekranem **Waveshare 7″ HDMI LCD (C) 1024×600** (SKU **11199**, link z Botland:
`ekran-dotykowy-c-pojemnosciowy-lcd-ips-7-1024x600px-hdmi-usb-dla-raspberry-pi-4b3b3b2bzero-waveshare-11199`).

Port jest zaimplementowany jako **wariant B** z [`docs/PORTING.md`](docs/PORTING.md): Raspberry Pi 3B+
pracuje na własnym systemie (Raspberry Pi OS Lite 32-bit), a Pioneer `rbp` v1.20 wraz z systemem plików
XDJ-RX3 uruchamiany jest w chroot. Nie jest używany kernel Pioneera ani akceleracja Vivante — na Pi działa
renderer programowy DirectFB na `fbdev`.

---

## 1. Co to za ekran (sprawdzone w sieci)

[Waveshare 7inch HDMI LCD (C)](https://www.waveshare.com/wiki/7inch_HDMI_LCD_(C)), SKU **11199**
(produkt z linku Botland), to:

| Parametr | Wartość |
|---|---|
| Panel | 7″ IPS, 1024×600 pikseli (natywnie), 170° |
| Dotyk | pojemnościowy, 5 punktów, przez USB (standardowy HID, „driver-free” na Raspberry Pi OS) |
| Wideo | HDMI (standardowe złącze HDMI) |
| Zasilanie i dotyk | jedno złącze micro-USB (5 V, min. 500 mA; ~2,5 W) |
| Rewizje | Rev 3.1 ma kontroler dotyku **GT911** (zamiast GT811), nadal standardowy HID; Rev 4.1 zmienia protokół USB i dodaje sterowanie podświetleniem przez USB |
| Ustawienia HDMI na Pi | `hdmi_group=2`, `hdmi_mode=87`, `hdmi_cvt=1024 600 60 6 0 0 0`, `hdmi_drive=1` |

Ekran ma natywnie 1024×600 (EDID 49 MHz, CVT 1024×600) i nie ma gwarancji skalowania 1280×800 — dlatego
port używa shimu `fbshim-rpi`, który prezentuje `rbp` wirtualny framebuffer 1280×800 i przeskalowuje każdą
klatkę do rzeczywistego `/dev/fb0` (1024×600 lub innego trybu, 16/24/32 bpp). Dotyk jest mapowany z zakresu
evdev (1024×600) na layout 1280×800 przez `touchshim-rx3`.

Źródła: [Waveshare Wiki](https://www.waveshare.com/wiki/7inch_HDMI_LCD_(C)),
[dokumentacja Waveshare](https://docs.waveshare.net/7inch_HDMI_LCD_C),
[Botland](https://botland.com.pl/wyswietlacze-raspberry-pi/4688-ekran-dotykowy-c-pojemnosciowy-lcd-ips-7-1024x600px-hdmi-usb-dla-raspberry-pi-4b3b3b2bzero-waveshare-11199-5904422333010.html).

---

## 2. Ważne ograniczenia i założenia

- **Brak akceleracji GPU.** `rbp` używa bibliotek Vivante (galcore) z kernela Pioneera (i.MX6). Na
  BCM2837B0 (VideoCore IV) ich nie ma. DirectFB działa w trybie `system=fbdev`, `no-hardware` — wszystko
  renderuje CPU. Interfejs działa, ale może być mniej płynny niż na Wandboardzie; Raspberry Pi 3B+ ma
  tylko 1 GB RAM.
- **Raspberry Pi OS Lite 32-bit** (zalecane: Legacy / Bullseye 32-bit; działa też Bookworm/nowsze
  32-bit z KMS). Na obecnych obrazach 32-bitowych jądro może być 64-bitowe (`aarch64`) z obsługą
  32-bitowego EL0 — `uname -m` nie przesądza o niczym. Instalator sprawdza to, uruchamiając 32-bitowy
  `/bin/sh` wewnątrz chroot (rootfs armel ma własny loader).
- **DDJ-FLX4** jest nadal potrzebny jako kontroler i 4-kanałowa karta dźwiękowa (z własnym zasilaniem).
- **Własne, legalnie pozyskane firmware XDJ-RX3 v1.20** (`images/rootfs.cramfs`, `pdj.tar.gz`,
  `gui.tar.gz`, `settings.tar.gz`). Repozytorium nie zawiera oprogramowania Pioneera. Adresy w shimach są
  dla `rbp` v1.20 (md5 `4f2efcfc0c9e3f539289f863acfddcc6`); PrimeBox-owy build też jest obsługiwany.
- **Nie używaj funkcji aktualizacji firmware z XDJ-RX3** na tym zestawie.
- **Nie jest to produkt** — patrz disclaimer w głównym [`README.md`](README.md). Projekt nie jest
  powiązany z Pioneer DJ / AlphaTheta.
- Ścieżka Raspberry Pi jest zaimplementowana według opisu trasy B; różne rewizje panelu i karty USB mogą
  wymagać drobnej kalibracji dotyku (`/etc/default/rx3-rpi`, sekcja 8).

---

## Zrzuty ekranu i wizualizacje

W katalogu [`screens/`](screens/) są schemat połączeń oraz symulacje obrazu z ekranu 1280×800 na
Waveshare 1024×600 (ten sam algorytm co `fbshim-rpi`) i wyniki testu QEMU ARM32:

![Schemat połączeń Raspberry Pi 3B+ + Waveshare](screens/rpi-waveshare-wiring.png)

![Symulacja UI 1024×600](screens/deck-screen-rpi-1024x600-nearest.png)

Opis pochodzenia plików: [`screens/README.md`](screens/README.md). Prawdziwe zdjęcie/zrzut z fizycznego
Pi 3B+ warto dodać tam po pierwszym uruchomieniu na sprzęcie.

---

## 3. Potrzebny sprzęt

| Element | Uwagi |
|---|---|
| Raspberry Pi 3B+ | 1 GB RAM, 4 rdzenie; dobry zasilacz **5 V / 3 A** i krótki, gruby kabel **micro-USB** (Pi 3B+ ma micro-USB zasilania) |
| Karta microSD | 8 GB lub więcej, klasa A1/A2 |
| Waveshare 7″ HDMI LCD (C) SKU 11199 | HDMI + micro-USB (dotyk i zasilanie, ~500 mA) |
| Kabel HDMI | Pi 3B+ ma pełnowymiarowe HDMI |
| Kabel USB-A → micro-USB | **musi przenosić dane** (dotyk); nie tylko ładowanie |
| Pioneer DDJ-FLX4 | kontroler + karta dźwiękowa, **własny zasilacz** |
| Nośniki USB | pendrive’y/SSD z eksportem rekordbox (FAT32 lub exFAT), maks. 2 sloty USB1/USB2 |
| Sieć | Ethernet lub Wi‑Fi do SSH (opcjonalnie) |

Na Pi 3B+ są 4 porty USB: dotyk ekranu + FLX4 + 2 pendrive’y mieszczą się bez huba. Jeśli potrzebujesz
więcej urządzeń, użyj **hubu z własnym zasilaniem** (hub MEGA4 z wersji Wandboard nie jest wymagany — na
Pi nie ma funkcji cyklicznego zasilania portów FLX4; FLX4 ma własny zasilacz). Ekran pobiera ~500 mA z USB
Pi — przy niestabilnym zasilaniu podłącz ekran z osobnego zasilacza 5 V (pamiętając, że linia danych
dotyku musi iść do Pi).

---

## 4. Przygotowanie Raspberry Pi OS

1. Wgraj na kartę microSD **Raspberry Pi OS Lite 32-bit** przez Raspberry Pi Imager (zalecany
   Legacy/Bullseye; Bookworm/nowszy też zadziała — port obsługuje zarówno legacy `fbdev`, jak i
   `vc4drmfb`/KMS). W Imagerze (koło zębate) włącz SSH, ustaw użytkownika/hasło i opcjonalnie Wi‑Fi.
   **Nie wybieraj wersji Desktop.**
2. Po pierwszym uruchomieniu zaloguj się (konsola/SSH). Opcjonalnie:
   ```bash
   sudo apt update && sudo apt full-upgrade -y
   sudo raspi-config   # rozszerz system plików, boot do konsoli (B1), wyłącz splash
   ```
3. Podłącz ekran: HDMI do Pi, micro-USB ekranu do portu USB Pi. Włącz przełącznik podświetlenia
   (Backlight) na płytce ekranu. Dotyk pojawi się jako urządzenie
   `/dev/input/eventN` (sterownik `hid-multitouch`, bez dodatkowych sterowników). Ekran nie musi być
   jeszcze poprawnie ustawiony — zrobi to instalator.
4. Skopiuj repozytorium na Pi (np. przez `git clone` lub `scp -r`) oraz swój folder z firmware XDJ-RX3.
   Przykładowo:
   ```bash
   /home/pi/full-touch-ui-xdj-rx3/
   /home/pi/rx3_v120/iso_root/images/
   ```
   W folderze `images/` muszą być dokładnie: `rootfs.cramfs`, `pdj.tar.gz`, `gui.tar.gz`,
   `settings.tar.gz`.

---

## 5. Shimy: budowanie na Pi lub na PC

Instalator sam spróbuje zbudować shimy na Pi (`gcc`, `binutils`, biblioteki z rootfs). Mogą być też
wcześniej zbudowane na PC (metoda z [`docs/BUILD.md`](docs/BUILD.md), kompilator
`arm-linux-musleabihf-gcc`) i skopiowane razem z repozytorium. Wymagane pliki `.so`:

```
touchshim-rx3.so  knobshim-flx4.so  audioshim-rx3.so  uishim-rx3.so
fbshim-rpi.so     g2dshim-rpi.so
```

Budowanie na PC (opcjonalne):

```bash
# w wyodrębnionym rootfs skopiuj prawdziwe pliki bibliotek (nie symlinki):
mkdir -p rx3-rootfs/sysroot-lib
for l in libc.so.6 libdl.so.2 libpthread.so.0 libgcc_s.so.1; do
  cp -L <rootfs>/lib/$l rx3-rootfs/sysroot-lib/
done
rx3-rootfs/shims/build-shims.sh touchshim-rx3 knobshim-flx4 audioshim-rx3 uishim-rx3 fbshim-rpi g2dshim-rpi
```

Pliki `.so` są ignorowane przez git — skopiuj je na Pi razem z repo albo wskaż katalog opcją
`--shims-dir`.

---

## 6. Instalacja na Raspberry Pi

Na Pi, z katalogu repozytorium, jako root:

```bash
cd ~/full-touch-ui-xdj-rx3
sudo ./rx3-rpi/install.sh --firmware /home/pi/rx3_v120/iso_root/images
```

Skrypt instalacyjny:

1. doinstalowuje potrzebne pakiety (`util-linux`/`fsck.cramfs`, `dosfstools`, exFAT, `build-essential`,
   `python3`, `fbset`, `evtest` itd.),
2. wyodrębnia `rootfs.cramfs` do `/opt/rx3/rootfs` oraz `pdj`, `gui`, `settings` do środka,
3. buduje/instaluje shimy do `/opt/rx3/rootfs/usr/lib`, konfiguruje `/usr/etc/directfbrc` (software
   `fbdev`, bez `gal` i `linux_input`), `/etc/ld.so.preload` (kolejność: najpierw `fbshim-rpi`),
   podmienia `libg2d.so*` na atrapę (oryginały zostają jako `*.pioneer`), wyłącza moduł
   `libdirectfb_gal*.so` (jako `*.pioneer`), dodaje `localhost` do `/etc/hosts`,
4. instaluje skrypty `/usr/local/sbin/rx3-session` i `/usr/local/sbin/rx3-usb-daemon`, konfigurację
   `/etc/default/rx3-rpi` (jeśli jej jeszcze nie ma) oraz usługi systemd `rx3-session` i `rx3-usb`,
5. dopisuje znacznikowany blok do `/boot/config.txt` (Bullseye) lub `/boot/firmware/config.txt`
   (Bookworm): tryb Waveshare 1024×600 (`hdmi_cvt`, `framebuffer_*=1024×600`) oraz — niezależnie od
   aktywnego `vc4-kms-v3d` — `video=HDMI-A-1:1024x600@60`, `isolcpus=3`, `consoleblank=0`,
   `vt.global_cursor_default=0`, `logo.nologo`, `usbcore.autosuspend=-1` w `cmdline.txt`; linii
   `dtoverlay=vc4-kms-v3d` nie wyłącza (KMS `vc4drmfb` jest obsługiwany przez `fbshim-rpi`),
6. ładuje moduły `snd-seq`, `snd-usb-audio`, `vfat`, `exfat`, `nls_*` (także przy starcie),
   włącza usługi `rx3-session.service` i `rx3-usb.service`, wyłącza `getty@tty1`, a jeśli jest
   zainstalowany — maskuje `udisks2`, żeby nie przechwytywał pendrive’ów.

Opcje instalatora:

| Opcja | Znaczenie |
|---|---|
| `--firmware DIR` | katalog z `rootfs.cramfs`, `pdj.tar.gz`, `gui.tar.gz`, `settings.tar.gz` (lub katalog nadrzędny z `images/`) |
| `--root DIR` | katalog chroot (domyślnie `/opt/rx3/rootfs`) |
| `--shims-dir DIR` | użyj gotowych plików `.so` z tego katalogu zamiast budować |
| `--overlay-only` | zaktualizuj tylko skrypty/shimy/konfigurację w istniejącym chroot (bez ponownego wyodrębniania firmware) |
| `--force` | usuń istniejący chroot przed wyodrębnieniem |
| `--skip-boot-config` | nie modyfikuj `config.txt` i `cmdline.txt` |

Po instalacji zrestartuj:

```bash
sudo reboot
```

### Ręczna konfiguracja boot (gdy używasz `--skip-boot-config`)

Na Bullseye pliki są w `/boot/`; na Bookworm w `/boot/firmware/`. Do `config.txt` dołącz na końcu blok
zawierający `[all]`, ustawienia trybu i framebuffer. **Nie wyłączaj** `dtoverlay=vc4-kms-v3d` — na
Bookworm/nowszych obrazach działa KMS `vc4drmfb` (fbshim skaluje z rzeczywistego `/dev/fb0`), a na
Bullseye bez KMS działa legacy `fbdev`:

```ini
[all]
gpu_mem=64
disable_overscan=1
hdmi_force_hotplug=1
hdmi_group=2
hdmi_mode=87
hdmi_cvt=1024 600 60 6 0 0 0
hdmi_drive=1
framebuffer_width=1024
framebuffer_height=600
framebuffer_depth=16
max_framebuffer_width=1024
max_framebuffer_height=600
disable_splash=1
enable_uart=1
```

Do jednowierszowego `cmdline.txt` dopisz:

```
isolcpus=3 consoleblank=0 vt.global_cursor_default=0 logo.nologo usbcore.autosuspend=-1 video=HDMI-A-1:1024x600@60
```

(`video=HDMI-A-1:1024x600@60` ustawia tryb na KMS/Bookworm; na legacy jest ignorowane, tam tryb bierze
się z `hdmi_cvt`/`framebuffer_*`.)

Instalator przed edycją tworzy kopie `config.txt.rx3-bak` i `cmdline.txt.rx3-bak`.

---

## 7. Pierwsze uruchomienie i podłączenie

Po restarcie odczekaj **30–60 s** — `rx3-session` montuje chroot, uruchamia `edb_streamd` i `rbp`.
Na ekranie powinien pojawić się interfejs XDJ-RX3 z dodatkowymi przyciskami dotykowymi (jak w głównym
README).

Podłączenie:

- **Ekran**: HDMI + micro-USB (dotyk). Dotyk powinien działać od razu; jeśli osie są zamienione lub
  lustrzane — patrz sekcja 8.
- **DDJ-FLX4**: własny zasilacz + USB do Pi. Sterownik ALSA powinien zgłosić kartę o ID `DDJFLX4`
  (`aplay -l`, `cat /proc/asound/card*/id`).
- **Pendrive’y**: dwa sloty jak w XDJ-RX3 — **USB1** i **USB2**. Domyślnie:
  - `1-1.1` → **USB1**
  - `1-1.2` → **USB2**

  W sprawdzeniu fizycznego portu pomoże:
  ```bash
  lsblk -o NAME,SIZE,FSTYPE,MOUNTPOINT
  readlink -f /sys/class/block/sda1 | grep -o '/[0-9]*-[0-9.]*'
  ```
  Ostatni człon ze ścieżki (np. `1-1.3`) to port huba LAN9514. Wpisz właściwe wartości w
  `/etc/default/rx3-rpi`:
  ```ini
  RX3_USB1_PORT=1-1.1
  RX3_USB2_PORT=1-1.2
  ```
  (puste `RX3_USB*_PORT=` wyłącza slot), potem:
  ```bash
  sudo systemctl restart rx3-usb
  ```
  Montowanie: FAT32 (`vfat`) i exFAT, w `/opt/rx3/rootfs/media/usb1/<dev>` (w chroot
  `/media/usb1/<dev>`). Akceptowane są tylko nośniki z eksportem rekordbox
  (`PIONEER/rekordbox/export.pdb`) — zwykły pendrive zostaje odmontowany i zignorowany. Pioneerowe
  skrypty `write_serialnum.sh` i `decrypt_autoexec.sh` są uruchamiane po zamontowaniu, jeśli istnieją.
  Dla każdego slotu wysyłane jest najpierw `umount`, potem `mount`; `rx3-usb-daemon` ponawia powiadomienie
  co ~8 s (do 15 razy), dopóki `rbp` nie otworzy `export.pdb` danego slotu (DeviceSQL startuje kilka
  sekund po starcie `rbp`).

---

## 8. Konfiguracja `/etc/default/rx3-rpi`

Plik jest czytany przez `rx3-session` (chroot) i `rx3-usb-daemon`. Po zmianie:

```bash
sudo systemctl restart rx3-session rx3-usb
```

| Zmienna | Domyślnie | Znaczenie |
|---|---|---|
| `RX3_ROOT` | `/opt/rx3/rootfs` | katalog chroot z systemem RX3 |
| `TSC_OFF_X`, `TSC_OFF_Y` | `0`, `0` | korekta pozycji dotyku w pikselach layoutu 1280×800 |
| `TSC_SWAP_XY` | `0` | `1` = zamień osie X/Y dotyku |
| `TSC_INVERT_X`, `TSC_INVERT_Y` | `0` | `1` = odwróć daną oś |
| `TSC_RAW_XMIN/XMAX/YMIN/YMAX` | z evdev (ABS) | ręczny zakres surowych współrzędnych dotyku |
| `TSC_EVDEV` | auto | wymuś urządzenie, np. `/dev/input/event0` |
| `TSC_TOUCH_NAME` | — | preferuj urządzenie evdev, którego nazwa zawiera tekst (np. `waveshare`, `gt911`) |
| `FBSHIM_SCALE_MS` | `40` | czas między klatkami skalera (ms): mniej = płynniej, więcej CPU; więcej = oszczędniej |
| `FBSHIM_VSYNC_MS` | `16` | ograniczenie tempa `Flip`/VSync rbp (~60 fps); `0` = bez ograniczenia (wysokie CPU) |
| `FBSHIM_FILTER` | `nearest` | `nearest` (szybszy, domyślny) lub `bilinear` (lepsza jakość, więcej CPU) |
| `FBSHIM_LOG` | `0` | `1` = log skalera w `/opt/rx3/rootfs/root/wand/fbshim.log` |
| `AUDIO_CPU` | `3` | rdzeń dla wątku audio (zgodnie z `isolcpus=3`) |
| `AUDIO_DEV` | `hw:DDJFLX4,0` | urządzenie ALSA FLX4 |
| `RX3_USB1_PORT`, `RX3_USB2_PORT` | `1-1.1`, `1-1.2` | mapowanie portów USB na sloty |

### Kalibracja dotyku

`touchshim-rx3` automatycznie odczytuje zakres `ABS` z `evdev` (np. `0..1023` × `0..599` na Waveshare)
i mapuje go na 1280×800. Typowe problemy:

- **Odwrócona/oś zamieniona** — ustaw `TSC_SWAP_XY=1`, `TSC_INVERT_X=1`, `TSC_INVERT_Y=1` i zrestartuj
  `rx3-session`.
- **Stałe przesunięcie** — włącz tryb kalibracji:
  ```bash
  sudo touch /opt/rx3/rootfs/tmp/uishim.cal
  ```
  Na ekranie pojawi się 9 celowników (x = 80/640/1200, y = 80/400/720 w 1280×800). Dotknij ich i
  porównaj z wpisami `uishim: cal touch x,y` w `/opt/rx3/rootfs/root/wand/uishim.log`; różnicę wpisz w
  `TSC_OFF_X` / `TSC_OFF_Y` (dodatnie = w prawo/w dół). Po kalibracji usuń plik:
  ```bash
  sudo rm -f /opt/rx3/rootfs/tmp/uishim.cal
  sudo systemctl restart rx3-session
  ```
- **Brak reakcji na dotyk** — sprawdź na hoście:
  ```bash
  ls -l /dev/input/
  sudo evtest                         # wybierz ekran dotykowy i sprawdź zdarzenia EV_ABS
  ```
  oraz log chroot z `TSC_LOG=1` w `/etc/default/rx3-rpi` (dodaj wpis i zrestartuj; log w
  `/opt/rx3/rootfs/root/wand/rbp.log`). `TSC_EVDEV=/dev/input/eventN` wymusza konkretne urządzenie.

### Wydajność renderowania

Na Pi 3B+ renderowanie jest programowe (`no-hardware`) i skalowanie 1280×800 → 1024×600 również zużywa
CPU. Jeśli interfejs jest zbyt wolny:

- zwiększ `FBSHIM_SCALE_MS` (np. `60`–`80`),
- zostaw `FBSHIM_FILTER=nearest` (lub ustaw, jeśli wcześniej zmieniono na `bilinear`),
- upewnij się, że `isolcpus=3` jest w `cmdline.txt` (wątek audio ma CPU 3 na wyłączność),
- nie obciążaj dodatkowo Pi (wyłącz zbędne usługi).

---

## 9. Logi i diagnostyka

Podstawowe polecenia:

```bash
systemctl status rx3-session rx3-usb
journalctl -u rx3-session -u rx3-usb -f
```

Pliki wewnątrz chroot (dostępne z hosta przez `/opt/rx3/rootfs`):

- `/opt/rx3/rootfs/root/wand/rbp.log` — wyjście `rbp`
- `/opt/rx3/rootfs/root/wand/uishim.log` — przyciski ekranowe, kalibracja
- `/opt/rx3/rootfs/root/wand/rbp-restart.log` — restart z przycisku USB1 STUCK
- `/opt/rx3/rootfs/tmp/audioshim.log`, `knobshim-flx4.log` — audio i FLX4
- `/opt/rx3/rootfs/root/wand/fbshim.log` — gdy `FBSHIM_LOG=1`

Typowe problemy:

| Objaw | Co sprawdzić / zrobić |
|---|---|
| Czarny ekran, brak UI | `cat /sys/class/graphics/fb0/name` i `fbset -fb /dev/fb0` na hoście (powinno istnieć `/dev/fb0`; tryb np. `1024x600, 16bpp`); `dmesg \| grep -i -E 'fb0\|vc4\|hdmi'`; sprawdź, czy w `config.txt`/`cmdline.txt` jest blok `rx3-rpi` i `video=HDMI-A-1:1024x600@60`; na legacy ewentualnie zmień `hdmi_drive=1` na `hdmi_drive=2` |
| Obraz nie na cały ekran / ucięty | `fbset -fb /dev/fb0`; fbshim skaluje do rzeczywistego trybu, ale jeśli jest on inny niż 1024×600 (KMS: popraw `video=`; legacy: `config.txt`), obraz może być rozciągnięty; sprawdź logi `rx3-session` |
| UI bardzo wolne / zrywane | zwiększ `FBSHIM_SCALE_MS`, ustaw `FBSHIM_FILTER=nearest`; sprawdź obciążenie CPU (`top`) |
| Dotyk nie działa / przesunięty | sekcja 8; `evtest`; `TSC_EVDEV`, `TSC_SWAP_XY`, `TSC_INVERT_*`, `TSC_OFF_*` |
| Brak dźwięku / cichy | `aplay -l`, `cat /proc/asound/card*/id` — musi być `DDJFLX4`; ustaw `AUDIO_DEV`; sprawdź `audioshim.log`; FLX4 musi mieć własne zasilanie i być podłączony bezpośrednio (nie przez pasywny hub) |
| FLX4 nie reaguje | `lsusb` (ID `2b73:...`), `ls -l /dev/snd/midiC*D0`, `dmesg \| tail`; wyjmij i podłącz ponownie; sprawdź `knobshim-flx4.log` |
| Pendrive nie widoczny | port musi odpowiadać `RX3_USB1_PORT`/`RX3_USB2_PORT`; `journalctl -u rx3-usb`; system plików FAT32/exFAT (`lsblk -f`); zamontowany katalog: `/opt/rx3/rootfs/media/usb1/sda1` |
| `rbp` nie startuje / „KeyManager never ready” | sprawdź `rbp.log` i `md5sum /opt/rx3/rootfs/root/pdj/rbp` (powinno być `4f2efcfc...`); czy rootfs wyodrębniono w całości; czy `/etc/ld.so.preload` w chroot istnieje i wskazuje istniejące `.so`; uruchom `rx3-session` ręcznie: `sudo systemctl stop rx3-session && sudo /usr/local/sbin/rx3-session` |
| Zawieszenie / chcę zatrzymać odtwarzacz | `sudo systemctl stop rx3-session` (systemd zabija `rbp` przez `SIGKILL` — `SIGTERM` w RX3 powoduje reboot systemu RX3, dlatego nie używamy `SIGTERM`); start: `sudo systemctl start rx3-session` |
| `getty` / kursor na ekranie | instalator wyłącza `getty@tty1`, a `rx3-session` odłącza `fbcon` od `/dev/fb0` (`/sys/class/vtconsole/vtcon*/bind`) |

---

## 10. Jak to działa (skrót techniczny)

- **Chroot** `/opt/rx3/rootfs`: system plików z `rootfs.cramfs` + `pdj`/`gui`/`settings` Pioneera.
  `rx3-session` montuje `dev` (tmpfs z węzłami), `proc`, `sys` (ro), `tmp` (tmpfs) i podpina
  urządzenia hosta: `/dev/fb0`, `/dev/input`, `/dev/snd`, `/dev/bus`, `/dev/null` itp. Tworzy też FIFO
  `/dev/subucom_spi*`, `/dev/hidg0` i pliki `/dev/printkdrv0`, `/dev/tsc2007_2-0048`,
  `/dev/gpiodrv` (wymagania z `docs/PORTING.md`, trasa B, z poprawką z portów Pi: urządzenia
  ioctl-only są plikami zwykłymi, nie FIFO). W trybie `TSC_RPI` `touchshim-rx3` przechwytuje
  `/dev/gpiodrv`: `lseek` jest obsługiwany przez `/dev/zero`, a `read` zwraca `1` („brak
  over-current”). `/dev/paudiog0` nie istnieje; `/etc/mtab` wskazuje na `/proc/mounts` (glibc 2.13 czyta
  go jako plik). `rx3-session` ładuje też moduły `snd-seq`, `snd-usb-audio`, `vfat`, `exfat`, `nls_*`.
- **`fbshim-rpi.so`** (pierwszy w `/etc/ld.so.preload`): podmienia `/dev/fb0` dla `rbp` na wirtualny
  framebuffer 1280×800 RGB565 (plik w `/dev/shm`), blokuje `/dev/mem` i zamienia
  `mmap(MAP_SHARED, fd=-1)` na anonimowe `MAP_PRIVATE`, a wątek w tle skaluje klatki do
  rzeczywistego `/dev/fb0` (1024×600 lub dowolny tryb, 16/24/32 bpp). Dzięki temu DirectFB nigdy nie
  wykonuje `FBIOPUT_VSCREENINFO`/`FBIOPAN_DISPLAY` na `vc4drmfb` (KMS) ani na legacy `fbdev` — działa
  bez łatania DirectFB na obu stosach. Kolejne wywołania `open/ioctl/close/mmap` są przekazywane dalej,
  do `touchshim-rx3`.
- **`touchshim-rx3.so`**: emuluje `/dev/tsc2007_2-0048` z `evdev` ekranu Waveshare, wybiera urządzenie
  po nazwie, automatycznie bierze zakres ABS, obsługuje swap/invert/offsety, panel ready, maskę
  pierwszego klawisza, listę przewijania, GPIO OC i rewizję płyty `0x700` w `/proc/cpuinfo`.
- **`directfbrc`**: DirectFB w trybie `system=fbdev`, `no-hardware`, bez modułów `gal` i `linux_input`.
- **`libg2d.so`**: atrapa (`g2dshim-rpi`) — `rbp` nie używa G2D do skalowania okładek na Pi.
- **`knobshim-flx4.so` / `audioshim-rx3.so` / `uishim-rx3.so`**: bez zmian — mapowanie FLX4, mikser
  audio na 4 kanały FLX4 i przyciski ekranowe (współrzędne 1280×800, więc pasują do wirtualnego fb).
- **`rx3-usb-daemon`**: zamiennik kernela Pioneera `/proc/udev_usb*` i reguł udev — wykrywa partycje
  USB (także dyski bez tablicy partycji), mapuje port LAN9514 na slot USB1/USB2, montuje FAT32/exFAT
  pod `/opt/rx3/rootfs/media/<slot>/<dev>`, sprawdza obecność `PIONEER/rekordbox/export.pdb`, wysyła
  `umount`+`mount` do FIFO `/tmp/udev_*` w chroot i ponawia je do otwarcia `export.pdb` przez `rbp`.
  Nigdy nie pisze do `/proc`/`/tmp` `udev_usbctn*` (powoduje to błąd „USB Error. Remove the device.”).
- **`rx3-session`**: nadzoruje `rbp` (restart po `kill -9` z przycisku USB1 STUCK), startuje
  `edb_streamd`, po 20 s ponownie ogłasza zamontowane nośniki i wybiera USB1.

---

## 11. Aktualizacja, kopie i przywracanie

Aktualizacja kodu/overlay bez ponownego wyodrębniania firmware:

```bash
git pull
sudo ./rx3-rpi/install.sh --overlay-only
sudo systemctl restart rx3-session rx3-usb
```

Instalator zachowuje istniejący `/etc/default/rx3-rpi`. Kopie zapasowe:

- `/boot/config.txt.rx3-bak` i `/boot/cmdline.txt.rx3-bak` (lub w `/boot/firmware/`),
- `*.pioneer` — oryginalne `libg2d.so*` i `libdirectfb_gal*.so*` w `/opt/rx3/rootfs`.

Ręczne wyłączenie portu (bez usuwania firmware):

```bash
sudo systemctl disable --now rx3-session rx3-usb
sudo systemctl enable getty@tty1
sudo cp /boot/config.txt.rx3-bak /boot/config.txt
sudo cp /boot/cmdline.txt.rx3-bak /boot/cmdline.txt
# rootfs zostaje w /opt/rx3/rootfs — można usunąć: sudo rm -rf /opt/rx3
```

## 12. Uwagi prawne

Projekt służy wyłącznie do interoperacyjności. Nie zawiera firmware’u, bibliotek ani zasobów Pioneera.
Firmware XDJ-RX3 v1.20 musisz pozyskać legalnie i przestrzegać jego licencji. `rbp` nie jest modyfikowany
na dysku (jedna zmiana zachowania w pamięci), nic nie omija zabezpieczeń ani aktywacji. Znaki towarowe
Pioneer DJ, rekordbox, XDJ-RX3, DDJ-FLX4 należą do ich właścicieli. Brak jakiejkolwiek gwarancji.
