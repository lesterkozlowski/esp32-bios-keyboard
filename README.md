# ESP32 BIOS Keyboard - Kontekst Projektu

## Cel projektu
Stworzenie urządzenia na bazie ESP32-S3, które emuluje klawiaturę USB i umożliwia zdalną kontrolę (przez WiFi) w celu:
- Wpisywania hasła do BIOS
- Nawigacji w BIOS (strzałki, F1-F12, ESC, Enter, etc.)
- Rozwiązania problemu braku klawiatury Bluetooth w BIOS

## Kontekst użycia
- **Środowisko:** Domowe + hotele (różne sieci WiFi)
- **Urządzenie:** ESP32-S3 z dwoma portami USB (USB OTG + USB-JTAG)
- **Kontroler:** Smartfon (przeglądarka WWW)
- **Wymagania:** Działa bez istniejącej sieci WiFi, automatyczny captive portal

## Architektura rozwiązania

### Hardware
- **ESP32-S3** (model z dwoma portami USB)
- Podłączenie przez **USB OTG port** do komputera
- USB jako **composite device**: HID Keyboard + CDC Serial (debug)

### Software Stack
```cpp
#include <WiFi.h>           // WiFi client + AP mode
#include <WebServer.h>      // HTTP server
#include <DNSServer.h>      // Captive portal DNS
#include <USB.h>            // USB stack
#include <USBHIDKeyboard.h> // HID keyboard emulation
#include <Preferences.h>    // Persist config
```

### Kolejność inicjalizacji (KRYTYCZNA dla BIOS!)
```cpp
USB.begin();      // 1. USB stack
Keyboard.begin(); // 2. HID Keyboard (MUSI być pierwszy interface)
Serial.begin();   // 3. Serial debug (opcjonalny, drugi interface)
```

**Powód:** Starsze BIOS-y mogą używać tylko pierwszego HID interface.

## Funkcjonalność WiFi

### Tryb 1: Połączenie z domową siecią
```cpp
const char* home_ssid = "TwojaDomowaSiec";
const char* home_password = "twojehaslo";
```
- Próba połączenia: 20 prób × 500ms = 10 sekund
- Po sukcesie: Dostęp przez dynamiczne IP (pokazane w Serial Monitor)

### Tryb 2: Access Point (fallback)
```cpp
const char* ap_ssid = "ESP32-BIOS-Keyboard";
const char* ap_password = "bios1234";
```
- Automatyczne przełączenie gdy brak domowej sieci
- Stałe IP: **192.168.4.1**
- **Captive Portal** - automatyczne przekierowanie po połączeniu

### Captive Portal (kluczowa funkcja)
```cpp
DNSServer dnsServer;
dnsServer.start(DNS_PORT, "*", WiFi.softAPIP());
```
- Przekierowuje WSZYSTKIE zapytania DNS na ESP32
- Obsługa endpoint-ów:
  - `/generate_204` (Android)
  - `/fwlink` (Windows)
  - `/*` (catch-all)
- Efekt: Po połączeniu z WiFi telefon automatycznie pokazuje "Zaloguj się"

## Interfejs WWW

### Funkcjonalność
1. **Pole tekstowe** - wpisywanie hasła/tekstu (wysyłka przez Enter)
2. **Przyciski funkcyjne:**
   - F1-F12
   - Strzałki (↑↓←→)
   - ESC, Enter, Backspace, Tab, Delete
   - Home, End, Page Up/Down
   - Cyfry 0-9

### Endpoints API
```
POST /key?key=F1          # Pojedynczy klawisz
POST /text?text=password  # Całe hasło
GET  /                    # UI klawiatury
```

### Design UI
- Responsywne (mobile-first)
- Touch-friendly przyciski (45px+ min)
- Gradient backgrounds, visual feedback
- Status indicator
- Dark theme (BIOS aesthetic)

## Kwestie techniczne

### USB Composite Device
ESP32-S3 jako **jedno urządzenie USB** z **wieloma interfejsami:**
- Interface 0: HID Keyboard
- Interface 1: CDC Serial (debug)

**BIOS widzi tylko Interface 0** - ignoruje Serial.

### Dwa porty USB na ESP32-S3
- **USB OTG** (GPIO 19/20) - używany w projekcie
- **USB-JTAG** (wbudowany) - TYLKO programowanie, niedostępny z kodu

**Nie można rozdzielić** Keyboard na jeden port, Serial na drugi.

### Debug Serial - opcjonalny
```cpp
#define USE_SERIAL_DEBUG true
```
- `true` - Serial Monitor działa (development)
- `false` - Tylko Keyboard (production, mniejszy footprint)

## Nierozwiązane kwestie / Do rozważenia

### ❌ Bluetooth Keyboard - ODRZUCONE
**Powody:**
1. ESP32 nie może być jednocześnie USB HID device + BT HID host
2. Parowanie BT wymaga PIN/interakcji
3. **BIOS nie obsługuje Bluetooth** - tylko USB
4. Potrzebne byłyby dwa ESP32 (niepraktyczne)

### ⚠️ Potencjalne usprawnienia
- Zapisywanie ulubionych haseł w Preferences (szyfrowane?)
- Wskaźnik siły sygnału WiFi
- Auto-reconnect do WiFi jeśli połączenie zostało przerwane
- Tryb "repeat key" przy przytrzymaniu przycisku
- Customizowalne skróty (makra)

## Stan obecny
- ✅ Kod bazowy napisany
- ✅ WiFi client → AP fallback zaimplementowany
- ✅ Captive portal dodany
- ✅ UI klawiatury zaprojektowany
- ⚠️ **Kolejność inicjalizacji do poprawy** (USB → Keyboard → Serial)
- ⏳ Nie testowane na prawdziwym hardware
- ⏳ Nie testowane w BIOS

## Następne kroki
1. **Poprawić kolejność inicjalizacji** (Keyboard przed Serial)
2. Dodać `#define USE_SERIAL_DEBUG` dla łatwego wyłączania debug
3. Przetestować na ESP32-S3
4. Zweryfikować captive portal na iOS + Android
5. Przetestować w BIOS (najważniejsze!)
6. Opcjonalnie: dodać zapisywanie haseł do EEPROM/Preferences

## Uwagi implementacyjne
- **ZAWSZE** testuj w BIOS przed finalizacją
- **Serial Monitor** pokazuje tryb WiFi (STA/AP) i IP
- Captive portal może wymagać 2-3 sekund na uruchomienie DNS
- Niektóre telefony nie pokazują captive portal - wtedy manual: `http://192.168.4.1`

## Techniczne szczegóły klawiatury USB

### Kluczowe Key Codes (USBHIDKeyboard)
```cpp
KEY_F1...KEY_F12           // Funkcyjne
KEY_UP/DOWN/LEFT/RIGHT_ARROW // Strzałki
KEY_RETURN, KEY_ESC        // Control
KEY_BACKSPACE, KEY_DELETE
KEY_TAB, KEY_HOME, KEY_END
KEY_PAGE_UP, KEY_PAGE_DOWN
```

### Timing
```cpp
Keyboard.press(key);
delay(50);              // 50ms hold - wystarczy dla BIOS
Keyboard.releaseAll();
```

## Konfiguracja dla użytkownika
```cpp
// ===== KONFIGURACJA =====
const char* home_ssid = "TWOJA_SIEC";
const char* home_password = "TWOJE_HASLO";
const char* ap_ssid = "ESP32-BIOS-Keyboard";
const char* ap_password = "bios1234";
#define USE_SERIAL_DEBUG true
// ========================
```

## Znane ograniczenia
1. Brak pamięci między restartami (można dodać Preferences)
2. Jedno połączenie HTTP na raz
3. Brak HTTPS (nie potrzebne w local network)
4. Captive portal może nie działać na wszystkich systemach
5. BIOS musi obsługiwać USB HID (99% współczesnych obsługuje)

---

**Ostatnia aktualizacja:** 2025-01-03  
**Status:** Prototyp gotowy, wymaga testowania hardware + poprawki kolejności init