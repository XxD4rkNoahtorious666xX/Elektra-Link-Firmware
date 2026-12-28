# Elektra E-Link – Python-bibliotek

E-Link oppdager andre enheter på lokalnettet ved hjelp av UDP og etablerer deretter direkte, toveis TCP-forbindelser. Ingen sentral server eller eksterne Python-biblioteker er nødvendige.

Biblioteket er laget med utsatte typeannotasjoner for Python 3.8/3.9 og nyere. Lokale tester er kjørt med Python 3.12 på Linux; Windows/ESP32 er ikke testet i denne leveransen.

## Installer E-Link

Distribusjonsnavnet er `elektra-elink`, mens Python-importen er `elink`.
Dette er et lokalt installerbart bibliotek, ikke en offentlig PyPI-utgivelse.

**Installer fra kildekode** (kjør fra mappen med `pyproject.toml`):

```powershell
python -m pip install .
```

**Installer i utviklingsmodus** (anbefalt når du selv endrer biblioteket):

```powershell
python -m pip install -e .
```

Utviklingsmodus gjør at endringer i `src/elink/` blir tilgjengelige uten reinstallasjon.
Installer i samme Python-miljø som programmet som skal importere E-Link.

Har du mottatt den ferdige wheel-filen, kan du også installere denne direkte:

```powershell
python -m pip install .\elektra_elink-0.1.0-py3-none-any.whl
```

Bekreft installasjonen:

```powershell
python -m pip show elektra-elink
python -c "from elink import ELink; print(ELink)"
```

Avinstaller ved behov:

```powershell
python -m pip uninstall elektra-elink
```

Unngå en gammel lokal fil som heter `elink.py` eller en lokal mappe som heter
`elink` ved siden av programmet – den kan overskygge den installerte pakken.

## Bruk

Du kan nå importere biblioteket fra ethvert prosjekt i det samme Python-miljøet:

```python
from elink import ELink

elink = ELink("Noah")
elink.add_connection("Lars")
elink.start()

try:
    while True:
        received = elink.receive(timeout=1)

        if received is not None:
            sender, message = received
            print(sender, message)

            # TCP er toveis, så også innkommende forbindelser kan besvares.
            elink.send(sender, {"status": "ok"})
except KeyboardInterrupt:
    pass
finally:
    elink.stop()
```

På en annen enhet oppretter du `ELink("Lars")` og kaller `start()`. Lars behøver ikke legge til Noah i listen over ønskede forbindelser for å motta Noahs tilkobling.

For en enkel test uten å skrive kode:

```powershell
# På PC 1
python -m elink Noah Lars

# På PC 2
python -m elink Lars
```

På samme PC kan du prøve i to terminaler med ulike TCP-porter:

```powershell
python -m elink Noah Lars --connect-port 15000
python -m elink Lars --connect-port 15002
```

Deling av UDP-port kan variere med operativsystem og nettverksoppsett. På Linux kan du også teste med `--broadcast-ip 127.255.255.255` i begge terminaler. Bruk helst to maskiner på samme lokalnett for den første Windows-testen. Ved WinError 10013 på UDP-port 15001 kan du forsøke å legge til `--search-port 25001` på begge enheter (eller velge en annen ledig UDP-port). Brannmur må tillate innkommende UDP på search_port og TCP på enhetens connect_port på et betrodd lokalnett.

## Offentlige metoder

| Metode | Funksjon |
|---|---|
| `start()` | Starter biblioteket. Returnerer False dersom allerede startet. Kaster nettverksfeil hvis porter ikke kan bindes. |
| `stop()` | Lukker sockets, stopper tråder. Beholder ønskede forbindelser til neste start. |
| `add_connection(id)` | Registrerer ønske om automatisk forbindelse ved discovery. |
| `disconnect(id)` | Fjerner lokalt tilkoblingsønske og lukker aktiv forbindelse. Motparten kan fortsatt koble til hvis den ønsker det. |
| `is_connected(id)` | Om ID-en har en registrert TCP-forbindelse. |
| `get_connections()` | Liste med aktive ID-er. |
| `get_wanted_connections()` | Liste med ønskede ID-er. |
| `send(id, dict)` | Sender en JSON-dictionary. True betyr at sendall() lyktes, ikke at mottakeren har behandlet meldingen. |
| `receive(timeout=None)` | Returnerer `(id, dict)` eller None ved timeout/stopp. Bruk 0 for polling. |

`elink.elinkID` og `elink.running` er lesbare properties.

## Konfigurasjon

```python
elink = ELink(
    "Server",
    network_broadcast_ip="255.255.255.255",
    connect_port=15000,
    search_port=15001,
    broadcast_interval=5,
    heartbeat_interval=5,
    heartbeat_timeout=15,
    connect_timeout=2,
    handshake_timeout=5,
)
```

Alle intervaller og tidsavbrudd er i sekunder. Heartbeat-timeout er ventetiden etter en ubesvart ping; det kan derfor ta omtrent 20 sekunder fra forbindelsen blir ubrukelig før den oppdages med standardverdiene.

## Protokoll for ESP32/C++

### UDP – discovery

Send en UTF-8-kodet JSON-dictionary som ett UDP-datagram, normalt hvert femte sekund til broadcast-IP og søkeport:

```json
{"protocol":"ELink","version":1,"type":"discovery","id":"Lars","port":15000}
```

IP-adressen til avsenderen hentes fra UDP-mottaket, mens `port` er avsenderens TCP-lytteport. UDP brukes **ikke** til heartbeat. Tap av broadcast alene skal ikke lukke en eksisterende TCP-forbindelse.

### TCP – meldingstyper

Alle TCP-meldinger er UTF-8-kodede JSON-objekter, avsluttet med ett linjeskift (LF, byte 0x0A). Hver melding kan maksimalt være 65 536 bytes, uten linjeskift. Les med buffer slik at en melding kan fordeles over flere recv()-kall, og flere meldinger kan komme i samme recv()-kall.

Begge sider sender først sin handshake, deretter leser de motpartens handshake:

```json
{"protocol":"ELink","version":1,"type":"handshake","id":"Noah"}
```

```json
{"protocol":"ELink","version":1,"type":"handshake","id":"Lars"}
```

Når handshake er ferdig, kan begge sider sende en applikasjonsmelding:

```json
{"protocol":"ELink","version":1,"type":"message","data":{"command":"turn_on","pin":23}}
```

Heartbeat er en TCP-melding. Mottakeren må svare med samme nonce:

```json
{"protocol":"ELink","version":1,"type":"ping","nonce":1}
```

```json
{"protocol":"ELink","version":1,"type":"pong","nonce":1}
```

Begge enheter kan sende ping uavhengig av hverandre. Ping/pong og handshake leveres ikke til applikasjonens receive()-kø.

Hvis enheten mister TCP, fjernes forbindelsen. Dersom enheten fortsatt er ønsket, prøver den igjen ved neste gyldige discovery. Hvis begge sider samtidig åpner en forbindelse, foretrekkes forbindelsen som ble initiert av den alfabetisk minste ID-en, slik at duplikater normalt konvergerer til én socket.

## Tråder

- Broadcast: sender discovery-datagrammer.
- Register: lytter etter discovery og starter eventuelle utgående forbindelser.
- Listen: lytter etter TCP.
- Forbindelsestråd: handshake, meldingsmottak, TCP-heartbeat og opprydding. Samme metode for innkommende og utgående forbindelser.

## Tester

Kjør i denne mappen:

```powershell
python -m unittest discover -s tests -v
```

Testene bruker lokal IPv4-loopback og separate TCP-porter. Installer pakken først.

## Bygg ny wheel

```powershell
python -m pip wheel --no-deps . --wheel-dir dist
```

Oppdater `version` i `pyproject.toml` når du vil gi ut en ny pakkeversjon. Denne versjonen er uavhengig av E-Link-protokollversjonen i nettverksmeldingene.

## Begrensninger

- E-Link-ID-er må være unike. Handshake bekrefter påstått ID, men autentiserer ikke enheten.
- Protokollen er ukryptert og tar imot gyldig handshake fra andre enheter. Bruk kun på betrodde lokalnett; ikke eksponer portene mot internett.
- Broadcast går vanligvis ikke over rutere/VLAN. Nettverkskort og brannmur kan påvirke discovery.
- Forbindelser kan være registrert kort tid før et brudd oppdages. Meldinger som var under sending ved brudd eller duplikatopprydding garanteres ikke levert. Ingen automatisk gjensending av applikasjonsmeldinger.
- Mottakskøen har plass til 1000 programmeldinger. Ved full kø droppes nye programmeldinger med loggvarsel, slik at heartbeat ikke blokkeres.
- En eksisterende ESP32-versjon må implementere TCP-handshake, linjeskilt JSON og ping/pong før den kan kommunisere med denne versjonen.

## Passiv enhetsoppdagelse (0.2.0)

```python
from elink import discover_peers
for peer in discover_peers(search_port=25001, duration=6):
    print(peer.elink_id, peer.ip, peer.connect_port)
```

Lytter etter E-Link discovery uten å annonsere en ID eller opprette TCP.
Samme UDP-port som enhetene må brukes. Metoden returnerer en øyeblikksliste
over observerte annonser, ikke verifiserte TCP-forbindelser. Eksisterende
ELink-API er uendret.
