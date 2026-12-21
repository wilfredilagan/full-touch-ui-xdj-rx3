# Zrzuty ekranu i wizualizacje — Raspberry Pi 3B+ / Waveshare 7" 1024×600

Ten katalog zbiera obrazy dla portu **Raspberry Pi 3B+ + Waveshare 7″ HDMI LCD (C) SKU 11199**
(1024×600 IPS, dotyk USB-HID) oraz kopie oryginalnych zrzutów z działającego zestawu Wandboard.

> **Uczciwa uwaga:** nowe obrazy RPi są **symulacją/wizualizacją** wygenerowaną z prawdziwego zrzutu UI
> (`docs/images/deck-screen.png`, 1280×800) przez **ten sam algorytm skalowania** co `fbshim-rpi`
> (`rx3-rootfs/shims/fbshim_scale.h`). Nie są to zdjęcia ani zrzuty z fizycznego Raspberry Pi 3B+ —
> taki zrzut warto dodać po pierwszym uruchomieniu na sprzęcie (np. `screens/rpi-hardware-deck-screen.png`).

## Pliki

| Plik | Co to jest |
|---|---|
| `deck-screen-rpi-1024x600-nearest.png` | Symulacja wyjścia portu RPi: realny zrzut UI 1280×800 → RGB565 → `fbshim_rgb565` (filtr `nearest`, domyślny) → 1024×600 |
| `deck-screen-rpi-1024x600-bilinear.png` | To samo z filtrem `bilinear` (`FBSHIM_FILTER=bilinear`) |
| `touch-calibration-1024x600.png` | Symulacja trybu kalibracji dotyku (`/tmp/uishim.cal`): 9 celowników z układu 1280×800 przeskalowanych do 1024×600 |
| `rpi-waveshare-wiring.png` | Schemat połączeń: Pi 3B+, ekran Waveshare, DDJ-FLX4, 2 pendrive’y, zasilanie |
| `qemu-fbshim-1024x600-16bpp.png` | Rzeczywisty wynik testu QEMU ARM32: ramka wzorcowa zapisana przez `fbshim-rpi` do fb 1024×600 16 bpp |
| `qemu-fbshim-1024x600-32bpp.png` | To samo dla fb 1024×600 32 bpp (XRGB8888) |
| `original/` | Kopie oryginalnych, prawdziwych zrzutów z Wandboard (`docs/images/`) |

## Jak powstały obrazy RPi

1. `docs/images/deck-screen.png` (1280×800, prawdziwy zrzut UI) skonwertowano do RGB565.
2. Uruchomiono `fb_scale_rgb565()` z `rx3-rootfs/shims/fbshim_scale.h` (ten sam kod co w `fbshim-rpi`)
   dla 1024×600: wariant `nearest` i `bilinear`.
3. Obrazy `qemu-fbshim-1024x600-{16,32}bpp.png` pochodzą z testu `mock_fb` pod `qemu-arm`:
   `fbshim-rpi` wystawił wirtualny fb 1280×800, test wypełnił go czterema kolorami, a wątek skalera
   zapisał wynik do rzeczywistego fb 1024×600 (16 i 32 bpp). Test przeszedł dla obu formatów.

## Galeria

![Schemat połączeń](rpi-waveshare-wiring.png)

![UI na 1024×600 — nearest](deck-screen-rpi-1024x600-nearest.png)

![UI na 1024×600 — bilinear](deck-screen-rpi-1024x600-bilinear.png)

![Kalibracja dotyku 1024×600](touch-calibration-1024x600.png)

![QEMU fbshim 16 bpp](qemu-fbshim-1024x600-16bpp.png)

![QEMU fbshim 32 bpp](qemu-fbshim-1024x600-32bpp.png)
