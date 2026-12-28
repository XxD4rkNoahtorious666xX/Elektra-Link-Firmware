# Elektra E-Link 0.2.0

Felles C++17-bibliotek for Python, desktop-C++ og ESP32 (Arduino / PlatformIO).
Ingen sentral server. UDP brukes **kun** til discovery; heartbeat, handshake og
programmeldinger går over TCP.

## Én felles implementasjon

| Mappe | Ansvar |
|---|---|
| `src/` | Felles C++-kjerne: discovery, tilkobling, handshake, JSON, heartbeat, gjenoppkobling |
| `src/Socket.hpp` | Plattformtilpasning for Winsock, POSIX-sockets og ESP32/lwIP |
| `platforms/desktop/` | Trådsikker desktop-adapter som kaller poll() i en bakgrunnstråd |
| `bindings/python/` | CPython C-API (kompilert native binding) |
| `python/elink/` | Tynt Python-grensesnitt: dictionaries, timeout, demo |
| `examples/esp32/` | Arduino-eksempel som bruker samme C++-kjerne |
| `examples/desktop/` | Eksempelprogram i ren C++ |
| `tests/` | Tester av protokoll, TCP, discovery, gjenoppkobling og JSON |

All nettverks- og protokolllogikk ligger i C++. Python-bindingen trenger ikke
pybind11 eller andre Python-avhengigheter. Legg nye protokollfunksjoner i
kjernen; utvid bindingen bare hvis det offentlige API-et endres.

## 1. Installer Python-biblioteket på Windows

Pakk ut prosjektet og åpne mappen med `pyproject.toml`.

Alternativ A: Bygg/installér lokalt med C++17-kompilator. På Windows trenger du
Microsoft Visual C++ Build Tools med «Desktop development with C++» og et
Python-miljø som støttes av kompileringsverktøyet.

```powershell
python -m pip install .
```

For utvikling:

```powershell
python -m pip install -e .
```

**Viktig:** Endringer i Python-innpakningen blir synlige direkte i utviklingsmodus,
men endringer i C++ må kompileres på nytt, for eksempel med
`python -m pip install -e .` igjen.

Alternativ B: Bygg en wheel med GitHub Actions (anbefalt hvis du ikke vil installere
C++-kompilator lokalt). Se avsnitt 5. Installer en wheel fra riktig plattform og
CPython-versjon med `python -m pip install <filnavn.whl>`.

Pakken heter `elektra-elink`, importen heter `elink`. Installer i samme miljø som
programmet kjøres i. For eksempel kan du bruke Anaconda-interpreterens eksakte sti:

```powershell
& "C:\Users\noah\anaconda3\python.exe" -m pip install .
```

Ikke behold en gammel lokal `elink.py` ved siden av programmet som skal importere
biblioteket; den vil kunne overskygge den installerte pakken.

Bekreft hvilken versjon og native binding som brukes:

```powershell
python -m pip show elektra-elink
python -c "import elink._native; print(elink._native.__file__)"
```

### Bruk fra Python

```python
from elink import ELink

link = ELink("Noah", search_port=25001)
link.add_connection("ESP32-01")

try:
    link.start()
    while link.running:
        received = link.receive(timeout=1)
        if received:
            sender, data = received
            print(sender, data)
finally:
    link.stop()
```

Offentlig API:

| Metode/egenskap | Effekt |
|---|---|
| start() / stop() | Start/stopp native worker og sockets |
| add_connection(id) | Ønsket automatisk forbindelse |
| disconnect(id) | Fjern ønsket og lukk forbindelsen (motparten kan koble til igjen) |
| send(id, dictionary) | Legg JSON i sendekø – True betyr akseptert i køen, ikke leveransebekreftelse |
| receive(timeout=None) | Returnerer (sender, dictionary) eller None ved timeout/stopp |
| is_connected(id) | Registrert og handshaket TCP-forbindelse |
| get_connections() | Kopi av aktive ID-er |
| get_wanted_connections() | Kopi av ønskede ID-er |
| elinkID, running | Lesbare egenskaper |
| dropped_messages, last_error | Kø-overløp og alvorlige oppstarts-/worker-feil |

Samme API som 0.1.0 med én viktig forskjell: send() er ikke-blokkerende køing,
ikke et direkte Python sendall()-kall. Det er ingen automatisk gjenutsending eller
leveransegaranti. Native C++-tråden gjør selve nettverksarbeidet.

### Test to enheter

På samme LAN, gjerne to forskjellige PC-er:

```powershell
# Terminal/PC A
python -m elink Noah Lars --connect-port 15000 --search-port 25001
# Terminal/PC B (bruk en annen TCP-port hvis den kjører på samme PC)
python -m elink Lars --connect-port 15002 --search-port 25001
```

Søkeporten må være den samme på begge. Port 25001 er brukt i eksemplene fordi
15001 ga WinError 10013 i brukerens tidligere test. Bibliotekets standardverdi er
fortsatt 15001, slik at eksisterende installasjoner ikke endres. Velg en ledig
UDP-port hvis også 25001 er reservert/eksklusivt bundet. Windows-brannmur og
deling av UDP-porter kan påvirke lokal discovery; to separate maskiner er best.

## 2. Bruk fra ren C++ på desktop

Med CMake og C++17-kompilator i prosjektroten:

```powershell
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

CMake bygger `elink_core` og `elink_desktop` som statiske biblioteker, samt
`elink_cpp_demo`. På Windows med Visual Studio-generatoren ligger eksempelet
normalt på `build/Release/elink_cpp_demo.exe`.

C++ API:

```cpp
#include "DesktopELink.hpp"
#include <iostream>
#include <thread>
#include <chrono>

int main() {
    elink::Config cfg;
    cfg.id = "Desktop";
    cfg.search_port = 25001;
    elink::DesktopELink link(cfg);
    link.add_connection("ESP32-01");
    if (!link.start()) {
        std::cerr << link.last_error() << "\n";
        return 1;
    }
    while (link.running()) {
        if (auto message = link.receive()) {
            std::cout << message->sender << ": " << message->json << "\n";
            link.send(message->sender, R"({"status":"ok"})");
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    link.stop();
}
```

Native C++ tar imot et JSON-objekt som streng, ikke en Python-dictionary. Bruk
kompakt JSON på én linje. For eksempel kan ArduinoJson eller annen JSON-kode
brukes på applikasjonssiden, men kjernen har ingen slike avhengigheter.

## 3. ESP32 / PlatformIO

1. Åpne mappen `examples/esp32/` i VS Code med PlatformIO.
2. Sett SSID og passord i `src/main.cpp` (kun lokalt, ikke commit passord).
3. Juster ID, søkeport og ønsket forbindelse etter behov.
4. Kjør:

```powershell
pio run
pio run -t upload
pio device monitor
```

Eksempelet bruker `esp32dev`, Arduino og espressif32 6.10.0, med C++17.
`lib_deps = symlink://../..` peker på bibliotekets rot to nivåer over
eksempelprosjektet. Det kopieres dermed ikke en ny kjerne for firmware.
Hvis PlatformIO ikke finner den relative stien, bruk en absolutt
`symlink://C:/.../Elektra-ELink` i det lokale prosjektet.

For å integrere i E-Link-firmware kan du bruke samme lokale library dependency
og `#include <ELink.hpp>`. Start etter tilkobling til Wi-Fi og kall
`link.poll()` ofte – cirka hvert 5–20 ms. Kjernen er ikke trådsikker alene;
kall metodene fra samme Arduino-loop/FreeRTOS-task, eller beskytt alle kall
med samme lås. Desktop-adapteren bruker en lås og egen tråd. Den skal ikke
kompileres på ESP32.

ESP32-eksempelet håndterer Wi-Fi-tap ved å stoppe sockets og starte på nytt etter
gjenoppkobling. De ønskede enhetene beholdes når stop() kalles.

ESP32-konfigurasjonen bruker som standard maks fire sockets/forbindelser
(inkludert pågående handshake), 8 KiB JSON-rammer, mottakskø på 32 meldinger og
24 KiB total nyttelast i køen. Dette reduserer minnebruk. Desktop tillater
64 forbindelser, 64 KiB rammer og 1000 meldinger / 4 MiB samlet nyttelast.
Begge plattformer har en begrenset sendekø per socket. Bruk små meldinger til ESP32.
JSON-dybden er også begrenset, særlig på ESP32. Øk grenser bare etter minnetesting
på fysisk maskinvare.

## 4. Nettverksprotokoll (versjon 1)

Kompatibel med den tidligere rene Python-implementasjonen.

### Discovery (UDP-datagram, UTF-8, ingen newline nødvendig)

```json
{"protocol":"ELink","version":1,"type":"discovery","id":"ESP32-01","port":15000}
```

TCP-porten kommer fra payload. Avsender-IP kommer fra recvfrom.
Enheter etablerer TCP hvis ID-en er ønsket og ikke allerede tilkoblet/pending.
Ingen UDP-discovery eller UDP-timeout påvirker en aktiv TCP-forbindelse.

### TCP (UTF-8 JSON, én melding per LF 0x0A)

Begge sider sender sin ID, leser motpartens ID og registrerer forbindelsen:

```json
{"protocol":"ELink","version":1,"type":"handshake","id":"Noah"}
```

Programmelding:

```json
{"protocol":"ELink","version":1,"type":"message","data":{"pin":23,"command":"on"}}
```

Heartbeat med matchende nonce:

```json
{"protocol":"ELink","version":1,"type":"ping","nonce":1}
{"protocol":"ELink","version":1,"type":"pong","nonce":1}
```

Begge sider sender ping uavhengig. Standard er ping etter 5 sekunder og
timeout 15 sekunder etter ubesvart ping. Forbindelsen kan ta inntil omtrent 20
sekunder å erklære brutt. Duplicerte forbindelser konvergerer til den initiert
av ID-en som kommer først i UTF-8 leksikografisk rekkefølge. ID-er må være unike.
TCP-fragmentering, flere meldinger i én nettverkspakke og ufullstendige frames
håndteres med buffer. Ugyldige protokollmeldinger avvises.

Når TCP brytes, slettes forbindelsen. Ved neste discovery forsøker enhetene
automatisk ny forbindelse hvis ID-en fortsatt er ønsket.

### Konfigurasjon

Python-argumentene forblir i sekunder:
`broadcast_interval`, `heartbeat_interval`, `heartbeat_timeout`,
`connect_timeout`, `handshake_timeout`. C++ Config bruker millisekunder med
navnene `broadcast_ms`, `heartbeat_ms`, `heartbeat_timeout_ms`,
`connect_timeout_ms`, `handshake_timeout_ms`.

## 5. GitHub – automatisk bygging (ingen release kreves)

Legg hele prosjektet i ett GitHub-repository, inkludert den skjulte
`.github/workflows/build.yml`. På push til main eller manuell kjøring
(«Actions → Build E-Link → Run workflow») bygges:

- Windows- og Linux-wheels til CPython 3.9–3.13 (se hvert artifacts navn).
- C++-biblioteker/tester på Windows, Linux og macOS.
- ESP32-eksempel med PlatformIO (firmware.bin).

Workflowen publiserer ingenting på PyPI og lager ingen releases. Last ned
artifacts fra den relevante Actions-kjøringen. Velg for eksempel
`elink-Windows-py3.12` for 64-bit CPython 3.12 og pakk ut wheel-filen.
Sjekk Python-versjon med `python --version`. Linux-wheels fra Ubuntu er ikke
manylinux-pakker og er primært ment for kompatible Linux-miljøer.
En wheel med `cp312` fungerer ikke for eksempel med CPython 3.13.

Du kan alternativt bygge lokalt med `build_wheel.bat` eller:

```powershell
python -m pip wheel --no-deps . --wheel-dir dist
```

Pakkeversjonen er 0.2.0. Protokollversjonen er fortsatt 1.
Ved en ny pakkeversjon oppdaterer du versjonen i pyproject.toml, CMakeLists.txt,
library.json og library.properties. Det er ikke nødvendig å øke versjon for hver
kildekodeendring under utvikling; wheel-distribusjon må derimot bygges på nytt.

## 6. Teststatus og begrensninger

- Linux + CPython 3.12: native extension bygget og installert i separat venv.
  De seks integrasjonstestene fra 0.1.0 bestod også mot den nye C++-kjernen.
- C++ JSON-parser og desktop-demo er kompilert med GCC 14. JSON-testene bestod; den separate C++-demoen utvekslet meldinger i begge retninger med installert Python-binding.
- Kompatibilitet med tidligere Python 0.1.0 testet med både gammel og ny side som
  initiator. Innkommende og utgående meldinger + heartbeat fungerte.
- Windows, macOS og faktisk ESP32 er ikke bygget eller kjørt i dette miljøet.
  GitHub Actions-oppsettet er levert for å verifisere disse byggene.
- Det er ingen autentisering eller kryptering. Bruk kun betrodde lokalnett.
  En ID i en handshake er ikke identitetsbevis; ikke eksponer portene mot internett.
- Meldinger kan forsvinne ved avbrutt TCP. Ved full mottakskø droppes nye meldinger
  og dropped_messages øker. Ved full sendekø returnerer send() False.
- UDP broadcast begrenses av subnett, Wi-Fi-klientisolasjon og brannmur.
