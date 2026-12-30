# Elektra E-Link 0.3.0

E-Link er et generelt TCP-kommunikasjonsbibliotek med automatisk oppdagelse og tilkobling via ID. Det kan brukes til å kommunisere mellom Python-, desktop-C++- og ESP32-programmer uten faste IP-adresser eller en sentral server.

**Protokollversjon 2 er ikke kompatibel med tidligere E-Link.** Oppdater begge sider. Ingen JSON-fallback er inkludert.

## Funksjoner

- Binær UDP-broadcast: ID, IP (fra UDP-avsenderen) og TCP-port.
- Automatisk tilkobling til ønskede ID-er.
- Direkte, toveis og uinnrammet TCP-strøm etter binær ID-handshake.
- Native TCP-keepalive og automatisk gjenoppkobling etter brudd.
- Mottak av tekst, vilkårlige binærdata og filer, der applikasjonen velger format.
- Begrensede buffere med TCP-flytkontroll i stedet for å droppe bytes.
- Tilkoblingshendelser og sesjons-ID for å oppdage brudd i en pågående overføring.

TCP er en kontinuerlig bytestrøm. Ett send-kall kan deles over flere mottakskall; flere sendinger kan komme samlet. Det er applikasjonen som bestemmer grenser, metadata, kommandoer, kvitteringer og eventuell kryptering.

## Installering

Python-pakken heter elektra-elink og importen elink. Installer en native wheel som passer til plattform, arkitektur og CPython-versjon:

```powershell
python -m pip install .\elektra_elink-0.3.0-cp312-cp312-win_amd64.whl
```

Alternativt fra repositoryets rot med en C++17-kompilator:

```powershell
python -m pip install .
python -m pip wheel --no-deps . --wheel-dir dist
```

## Hurtigstart i Python

Mottaker:

```python
from elink import ELink

with ELink("EKS-Server", search_port=15001) as node:
    while node.running:
        result = node.receive(timeout=1)
        if result is not None:
            sender, data = result
            print(sender, data)  # bytes
            node.send(sender, b"OK")
```

Avsender:

```python
from elink import ELink
from time import monotonic, sleep

node = ELink("PC-01", search_port=15001, connect_port=15002)
node.add_connection("EKS-Server")

with node:
    deadline = monotonic() + 15
    while node.running and not node.is_connected("EKS-Server"):
        if monotonic() >= deadline:
            raise TimeoutError("Fant ikke serveren")
        sleep(0.05)

    session = node.get_session("EKS-Server")
    if session is None or not node.send("EKS-Server", b"Hello", session=session):
        raise RuntimeError("Ikke tilkoblet eller full sendekø")

    # Et virkelig program må samle svaret etter sitt eget format.
    print(node.receive(timeout=5))
```

Search port må være lik for enheter som skal oppdage hverandre. Connect port er lokal TCP-lytteport, og må normalt være unik for flere instanser på samme PC. ID må være unik. Det holder at én av partene ønsker en forbindelse; forbindelsen er toveis. UDP-broadcast påvirkes av subnett, brannmur og Wi-Fi-klientisolasjon.

## Python API

```python
ELink(
    elinkID,
    network_broadcast_ip="255.255.255.255",
    connect_port=15000,
    search_port=15001,
    *,
    broadcast_interval=5,
    connect_timeout=2,
    handshake_timeout=5,
    keepalive_idle=5,
    keepalive_interval=5,
    keepalive_count=3,
    max_connections=64,
    max_send_bytes=1024 * 1024,
    max_receive_bytes=4 * 1024 * 1024,
    max_receive_events=2048,
)
```

Tidsverdier i sekunder; keepalive-idle/intervall er positive heltall (1–3600), count 1–100.

| Metode | Retur / effekt |
|---|---|
| start() | True ved vellykket oppstart; False hvis allerede aktiv; OSError ved normal oppstartsfeil |
| stop() | Lukker sockets, stopper worker og tømmer mottaks-/sendekøer; ønskede ID-er beholdes |
| add_connection(id) | Legger til ønsket ID; asynkron tilkobling ved discovery |
| disconnect(id) | Fjerner ønsket ID og lukker aktive/pågående forbindelser |
| is_connected(id) | True når TCP og ID-handshake er fullført |
| get_connections() | Sortert liste med aktive ID-er |
| get_wanted_connections() | Sortert liste med ønskede ID-er |
| get_session(id) | Lokal sesjons-ID (heltall), eller None; endres ved ny forbindelse |
| send(id, data, *, session=None) | Køer alle bytes eller ingen; True betyr lokal køaksept, ikke leveranse |
| receive(timeout=None) | (sender, bytes) eller None ved timeout/stopp |
| receive_event(timeout=None) | StreamEvent(kind, sender, session, data) eller None |
| send_json(id, value, *, session=None) | Valgfri JSON Lines-helper, ikke transportprotokoll |

Egenskaper: elinkID, running, last_error. Timeout=0 poller uten venting; None venter til data eller stopp. Python har en native bakgrunnstråd.

send godtar bytes, bytearray og memoryview. False betyr ikke tilkoblet, sesjon endret eller full sendebuffer (inkl. hvis data er større enn køgrensen). Ingen delvis aksept. Send i mindre biter ved store filer. True bekrefter ikke levering; vent på egen applikasjonskvittering og ikke stopp instansen umiddelbart etter køing.

### Hendelser

```python
while node.running:
    event = node.receive_event(timeout=1)
    if event is not None:
        print(event.kind, event.sender, event.session, event.data)
```

kind er connected, data eller disconnected; data er tomme bytes ved livssyklushendelser. Etter gjenoppkobling har forbindelsen en ny lokal session. Bruk send(..., session=...) for å unngå at en ufullstendig overføring fortsetter på en ny forbindelse.

receive og receive_event forbruker samme kø. Velg én metode per instans; receive skipper livssyklushendelser. Bruk receive_event ved filoverføring og andre tilstandsfulle protokoller. En instans som bare sender bør også drenere køen regelmessig. stop tømmer køen uten å levere avslutningshendelser.

### Tekst, bytes og valgfri JSON

```python
node.send("EKS-Server", "Hei".encode("utf-8"))
node.send("EKS-Server", b"\x00\xff\r\n")
node.send_json("EKS-Server", {"command": "spill_sang"})
```

send_json serialiserer til UTF-8 JSON etterfulgt av LF. Det er en valgfri konvensjon på applikasjonsnivå. Bruk én JSONLinesDecoder per peer/sesjon:

```python
from elink import JSONLinesDecoder
decoders = {}
while node.running:
    event = node.receive_event(timeout=1)
    if event is None:
        continue
    key = (event.sender, event.session)
    if event.kind == "connected":
        decoders[key] = JSONLinesDecoder()
    elif event.kind == "data":
        for value in decoders[key].feed(event.data):
            print(value)
    elif event.kind == "disconnected":
        decoders.pop(key, None)
```

Decoderens standardgrense er 1 MiB per linje. Ikke bland JSON Lines og rå filbytes i samme strøm uten å definere en egen protokoll som skiller dem.

### Eksempel: sende en MP3 eller annen fil

Et mulig applikasjonsformat er 8 bytes filstørrelse i big-endian etterfulgt av nøyaktig så mange rå filbytes. Dette er ikke en E-Link-meldingstype, bare et forslag til filprotokoll.

```python
import os
import struct
from time import monotonic, sleep

def queue_file(node, peer, path):
    session = node.get_session(peer)
    if session is None:
        raise ConnectionError("Ikke tilkoblet")

    def queue(data):
        deadline = monotonic() + 10
        while not node.send(peer, data, session=session):
            if node.get_session(peer) != session:
                raise ConnectionError("TCP-sesjonen ble brutt")
            if monotonic() >= deadline:
                raise TimeoutError("Sendekøen er full")
            sleep(0.01)

    with open(path, "rb") as f:
        size = os.fstat(f.fileno()).st_size
        queue(struct.pack(">Q", size))
        remaining = size
        while remaining:
            block = f.read(min(4096, remaining))
            if not block:
                raise EOFError("Filen endret seg under overføring")
            queue(block)
            remaining -= len(block)
    # Alle bytes er køet, IKKE nødvendigvis levert.
    # Behold forbindelsen og vent på egen mottakerkvittering.
    return session
```

Mottakeren samler først 8 bytes, validerer lengden mot egen filgrense og skriver nøyaktig dette antallet bytes til en midlertidig fil. En mottakschunk kan inneholde både lengdefelt og filbytes. Knytt parserens tilstand til sender og session; ved brudd forkastes ufullstendig fil. Bekreft ferdig verifisert fil med egen kvittering. Ikke la flere tråder sende ulike applikasjonsstrømmer til samme peer uten egen synkronisering eller multiplexing.

## ESP32 / C++

PlatformIO:

```ini
[env:esp32]
platform = espressif32@6.10.0
board = esp32dev
framework = arduino
monitor_speed = 115200
build_unflags = -std=gnu++11
build_flags = -std=gnu++17
lib_deps = https://github.com/XxD4rkNoahtorious666xX/ELink-library.git
```

Fest avhengigheten til en stabil, verifisert tag/commit ved distribusjon. Lokalt kan symlink:// brukes.

```cpp
#include <Arduino.h>
#include <WiFi.h>
#include <ELink.hpp>

elink::Config config(){
    elink::Config c;
    c.id = "ESP32-01";
    c.search_port = 15001;
    return c;
}
elink::ELink elinkNode(config());
unsigned long lastAttempt = 0;

void setup(){
    Serial.begin(115200);
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.begin("YOUR_SSID", "YOUR_PASSWORD");
    elinkNode.add_connection("EKS-Server");
    lastAttempt=millis()-5000UL;
}
void loop(){
    if(WiFi.status()!=WL_CONNECTED){
        if(elinkNode.running()) elinkNode.stop();
        delay(10);
        return;
    }
    if(!elinkNode.running() && millis()-lastAttempt>=5000UL){
        lastAttempt=millis();
        if(!elinkNode.start()) Serial.println(elinkNode.last_error().c_str());
    }
    if(elinkNode.running()){
        elinkNode.poll();
        while(auto evt=elinkNode.receive_event()){
            if(evt->kind==elink::EventKind::Data){
                Serial.write(reinterpret_cast<const uint8_t*>(evt->data.data()),evt->data.size());
            }
        }
    }
    delay(5);
}
```

Start etter nettverkstilkobling; kall poll ca. hvert 5–20 ms. C++-kjernen har én eier/task, og må synkroniseres ved bruk fra flere tasks.

C++ API, namespace elink, header ELink.hpp:

- Config har id, broadcast_ip, connect_port, search_port, broadcast_ms, connect_timeout_ms, handshake_timeout_ms, keepalive_idle (sekunder), keepalive_interval (sekunder), keepalive_count, samt køgrenser.
- ELink(Config): konstruktør.
- bool start(), void stop(), void poll(), bool running() const, const std::string& id() const, const std::string& last_error() const.
- bool add_connection(id), bool disconnect(id), bool is_connected(id) const; get_connections(), get_wanted_connections() returnerer std::vector<std::string>.
- std::optional<uint64_t> get_session(id): lokal identifikator for aktiv forbindelse.
- bool send(id, std::string_view data, uint64_t session=0): session=0 betyr ingen sesjonskontroll.
- std::optional<Message> receive(): sender, data (std::string med vilkårlige bytes), session.
- std::optional<Event> receive_event(): kind, sender, session, data.

```cpp
const char payload[] = {0, 'A', 0, 'B'};
elinkNode.send("EKS-Server", std::string_view(payload, sizeof(payload)));
```

DesktopELink.hpp er den trådsikre desktop-adapteren, med samme transportmetoder, men uten offentlig poll eller id. CMake-targets: elink_core og elink_desktop.

| Standardgrenser | Desktop | ESP32 |
|---|---:|---:|
| Aktive + pågående TCP-sockets | 64 | 4 |
| Sendekø per peer | 1 MiB | 16 KiB |
| Mottakskø, samlet data | 4 MiB | 24 KiB |
| Mottakshendelser inkl. reserverte avslutninger | 2048 | 128 |
| Maks. størrelse på intern socket-lesing | 16 KiB | 4 KiB |

Dette er buffere, ikke filstørrelsesgrenser. Når mottakskøen er full, pauses socket-lesing slik at TCP-flytkontroll gir mottrykk. Ingen rå bytes droppes på grunn av bibliotekets fulle mottakskø. Ved nettverksbrudd kan ikke-leverte bytes likevel gå tapt. Brudd kan observeres først når lesing gjenopptas dersom køen er full. Nye forbindelser kan vente til det er plass til livssyklushendelser.

## Protokollversjon 2

UDP-discovery, nøyaktig 10+N bytes:

| Offset | Lengde | Felt |
|---:|---:|---|
| 0 | 4 | ASCII ELNK |
| 4 | 1 | Versjon = 2 |
| 5 | 1 | Type = 1, discovery |
| 6 | 2 | ID-lengde N, big-endian |
| 8 | 2 | TCP-port, big-endian |
| 10 | N | UTF-8-ID |

TCP-handshake, én gang fra begge sider:

| Offset | Lengde | Felt |
|---:|---:|---|
| 0 | 4 | ASCII ELNK |
| 4 | 1 | Versjon = 2 |
| 5 | 1 | Type = 2, handshake |
| 6 | 2 | ID-lengde N, big-endian |
| 8 | N | UTF-8-ID |
| 8+N | Vilkårlig | Rå applikasjonsbytes |

ID må være gyldig UTF-8, maks. 128 Unicode-skalarer og 512 byte, uten NUL og ikke bare ASCII-mellomrom/kontrolltegn. Ved utgående tilkobling sjekkes at motparten har ønsket ID. Inngående ID-er kan aksepteres selv om de ikke er ønsket. Ved samtidig duplikattilkobling fra samme IP foretrekkes forbindelsen initiert av leksikografisk mindre ID. ID-er skal være unike.

Etter handshake finnes ingen transport-frame, JSON-envelope, escape-regel eller linjeskiftkrav. OS/lwIP sender native TCP-keepalive-prober uten at de blir del av applikasjonsstrømmen. Justering av individuelle keepalive-parametere er best effort: eksakte tidsgrenser og antall prober avhenger av OS/lwIP. Det er ikke en garanti for at motpartens applikasjon svarer. Applikasjonsheartbeat og kvitteringer tilhører brukerprogrammet.

## Sikkerhet

Ingen innebygd autentisering eller kryptering. ID er ikke identitetsbevis. Bruk betrodd avgrenset lokalnett, ikke eksponer portene mot internett. Valider applikasjonsdata, størrelser og kommandoer. Kritisk styring må ha uavhengige sikkerhetsmekanismer.

## Bygg og test

```powershell
python -m pip install .
python -m unittest discover -s tests -v
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
cd tests/esp32
pio run
```

ESP32-testen er kun kompilering/linking, ikke produksjonsfirmware.

## Oppdatering fra 0.2.x

1. Bytt kildekode, bygg nye wheels og firmware, og installer på alle enheter.
2. Python send(id, dict) erstattes av send(id, bytes) eller send_json. receive returnerer bytes, ikke dict.
3. C++ Message.json er erstattet av Message.data (binær std::string).
4. Tidligere heartbeat_interval/heartbeat_timeout og heartbeat_ms/heartbeat_timeout_ms erstattes av native keepalive-innstillinger. dropped_messages er fjernet.
5. Slett gamle src/Json.hpp og tests/test_json.cpp i repositoryet etter utpakking. De brukes ikke i ny versjon; Wire.hpp og test_wire.cpp erstatter dem.
6. Behold eksisterende .github/workflows og automatisk publisering. Kildepakken overskriver ikke workflowene. ESP32-jobben skal bygge tests/esp32; CMake skal kjøre ctest. Det eksisterende Windows-testfilteret test_tcp_heartbeat_without_any_udp_broadcast finnes fortsatt, men testen sjekker nå en rå TCP-forbindelse uten discovery eller innskutte heartbeat-bytes.
7. Pakkeversjon 0.3.0 er satt i pyproject.toml, library.json, library.properties og CMakeLists.txt. Publiser i tråd med din eksisterende release-pipeline.

Kildepakken tar utgangspunkt i tilgjengelig 0.2.0-kjerne, med ny transport. Eventuelle andre lokale endringer i 0.2.1 må flettes inn ved behov. GitHub-repositoryet er ikke endret direkte.
