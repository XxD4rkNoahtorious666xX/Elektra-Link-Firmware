# E-Link · Elektra
**Firmware v0.5.0 – E-Link-bibliotek v0.3.0**

E-Link er en selvstendig ESP32-firmware. Den kjører et eget webgrensesnitt og sender
EKS/ECS-kommandoer over WiFi ved knappetrykk. Manager er ikke nødvendig under drift; mottakerens tjeneste må være tilgjengelig. Alle HTML-, CSS- og JavaScript-filer bygges direkte
inn i firmwaren; ingen eksterne nettsider, CDN-er eller filsystem-upload trengs.

## Nytt i firmware v0.5.0

Firmware benytter den originale, uendrede C++17-kjernen Elektra-ELink 0.3.0
som den nye ECS Python-bindingen. Biblioteket ligger i `lib/Elektra-ELink`.
E-Link 0.3.0 bruker binær UDP-oppdagelse og rå TCP-byte-strømmer. ECS-kommandoer
sendes som JSON med avsluttende linjeskift, i samsvar med den nye
`ELink_Manager.py`. Firmware deler opp svar som kommer i flere TCP-chunks,
og håndterer flere svar i samme chunk. Svar knyttes til mål, request-ID og
forbindelsens sesjon. Svar over 4096 byte ignoreres (firmware forventer korte
kommandobekreftelser).

**E-Link 0.3.0 er ikke kompatibel med 0.2.x.** Oppdater biblioteket og
E-Link-adapteren på mottakerne også. Vanlig TCP (IP/port) er uendret.
Konfigurasjonsformatet er uendret (schema 2), så oppgradering fra firmware
v0.4.0 beholder WiFi, mål, innganger, ID-er og token ved normal flashing.
Ikke velg fabrikknullstilling i flasheren.

## Flere mål per inngang

### 1. Nettverk

Sett Wi-Fi, egen unik E-Link-ID og søkeport på **Nettverk**. Søkeporten må
være lik på alle E-Link-enhetene ESP-en skal kommunisere med. ECS bruker
normalt 25001. ID-er er følsomme for store/små bokstaver. ESP-ens egen
TCP-lytteport (normalt 15000) ligger under Avanserte innstillinger.

### 2. Mål

Gå til den nye siden **Mål** og opprett navngitte mottakere. Du kan blande
kommunikasjonsmetodene fritt:

| Mål | Tilkoblingstype | Adresse |
|---|---|---|
| Kontor | E-Link | EKS-Server |
| Bar | E-Link | Bar-Server |
| Lys | Vanlig TCP | 192.168.1.100:12000 |

E-Link krever kun mottakerens E-Link-ID. Biblioteket finner IP og mottakerens
TCP-port automatisk og holder forbindelsen åpen. Hvis mottakeren krever token,
sett det i målspesifikke innstillinger. Token er maskert ved lesing og
beholdes bare for samme mål-ID og uendret mottaker. Vanlig TCP bruker IP og port.

Maks 8 mål, derav maks 4 samtidige E-Link-mål (bibliotekets ESP32-grense).
Mål kan brukes av flere innganger. IP, TCP-port, E-Link-ID og token
konfigureres på målet, ikke på hver knapp.

### 3. Innganger

På hver inngang kan du krysse av ett, flere eller ingen mål:

| Inngang | Valgte mål |
|---|---|
| GPIO 0 | Kontor, Bar |
| GPIO 4 | Lys |
| GPIO 13 | Kontor, Lys |

Samme konfigurerte kommando sendes til alle valgte mål ved den aktuelle
hendelsen (trykk, hold eller slipp). Hvert mål håndteres uavhengig, og
feil ved ett hindrer ikke forsøk til de neste. E-Link bruker separate,
vedvarende TCP-forbindelser. Direkte TCP bruker den eksisterende, sekvensielle
FreeRTOS-køen; det er ikke garantert at alle mål fysisk utfører kommandoen
samtidig. Kommandoer som er utløpt i køen forkastes, ikke avspilles senere.
Ingen mål valgt betyr at inngangen ikke sender.

Oversikten viser tilkoblingsstatus per E-Link-mål, og TCP-mål viser om
nettverket og adressen er klare (ikke en permanent TCP-forbindelse).
Hendelsesloggen viser målspesifikke bekreftelser og feil. Testknappen
viser hvor mange av de valgte målene som tok imot kommandoen i køen,
ikke hvor mange som har fysisk utført handlingen.

Momentanknapp: slipp sendes bare til mål der start ble lagt i kø.
En nettverksfeil kan fortsatt føre til at en stoppkommando ikke når frem.
Ingen automatiske gjentakelser; ikke bruk som sikkerhetskritisk styring.
Alle mål må forstå eksisterende ECS/EKS-kommandoprotokoll. Firmwaren er
fortsatt en inngangsenhet, ikke mottaker for GPIO-/reléstyring.

### Migrering fra v0.2 / v0.3

Tidligere aktiv TCP- eller E-Link-mottaker blir `Standardmål`. Alle tidligere
innganger tilordnes dette, med kommandoer og eksisterende aktive innstillinger
beholdt. Den inaktive transportens gamle alternative adresse migreres ikke;
du kan legge den til som nytt mål. Datamodellen lagres som schema 2 når du
lagrer i webgrensesnittet. Eldre firmware og gamle USB-skjemaer for schema 1
kan ikke lese den nye flermålsmodellen. Bruk Manager 2.1/2.2 sitt innebygde
webgrensesnitt over USB; ikke nedgrader firmware uten å ta vare på konfigurasjon.
Lagring av mål eller E-Link-nettverksendringer fører til omstart.
Konfigurasjonsstørrelsen er fortsatt begrenset til 6144 byte for NVS/USB.

### Oppdater eksisterende firmware-repo uten å overskrive CI

Kjør fra mappen du har pakket ut:

```powershell
py upgrade_existing.py "C:\Users\noah\OneDrive\Skrivebord\elink"
```

Oppgraderingsskriptet kontrollerer kjente v0.2.0-, v0.3.0- og v0.4.0-kilder (med eller uten tidligere
USB-tillegg), lager backup og oppdaterer bare kildekode, bibliotek/tester og
byggeinnstillinger som trengs. Hvis repoet har andre endringer, stopper det
før det erstatter filer. Da kan du integrere manuelt eller sende inn de
oppdaterte kildefilene. GitHub Actions, .git, firmware.json, releases og
brukerdata røres ikke. Pakken inneholder ikke en ny workflow.

Du kan også åpne den utpakkede mappen som et komplett, separat PlatformIO-prosjekt.

## 1. Installer / kompiler

Installer Visual Studio Code og utvidelsen **PlatformIO IDE**. Pakk ut ZIP-filen og
åpne mappen `E-Link` (mappen som inneholder `platformio.ini`) i VS Code. Åpne
PlatformIO-terminalen.

| Miljø | Forutsatt kortdefinisjon |
|---|---|
| `esp32` (standard) | Espressif ESP32 Dev Module / esp32dev |
| `esp32-s3` | ESP32-S3-DevKitC-1 |
| `esp32-c3` | ESP32-C3-DevKitM-1 |

Velg miljø som faktisk tilsvarer kortet. Kort med annen flashstørrelse,
PSRAM, USB-oppsett eller pinout kan trenge andre PlatformIO-kortdefinisjoner.
ESP8266 er ikke støttet i denne versjonen.

Kompiler:

```powershell
pio run -e esp32
```

Koble til ESP-en med en USB-datakabel og flash (velg riktig miljø):

```powershell
pio run -e esp32 -t upload
```

Hvis automatisk-portvalg feiler:

```powershell
pio device list
pio run -e esp32 -t upload --upload-port COM3
```

Bytt COM3 til din port. Hvis opplasting stopper på Connecting, sjekk datakabel og
kortets BOOT/EN-prosedyre. PlatformIO håndterer bootloader, partisjoner og
applikasjonsadresser. Ikke last bare `firmware.bin` til adresse 0x0.

Kompiler alle tre kortdefinisjonene:

```powershell
pio run -e esp32 -e esp32-s3 -e esp32-c3
```

Filene kommer i `.pio/build/<miljø>/`, inkludert `firmware.bin`,
`bootloader.bin` og `partitions.bin`. Disse er **ikke ett sammenslått førstegangsflashbilde**. Lag et komplett
installasjonsbilde og tilhørende SHA256-manifest med:

```powershell
pio run -e esp32 -t full
```

Resultat: `.pio/build/esp32/elink-full.bin` og `elink-manifest.json`.
Byggeskriptet bruker PlatformIO-kortets faktiske flashadresser og esptool.
Fullbildet kan brukes ved **førstegangsinstallasjon** på nøyaktig samsvarende
kort på adresse 0x0, også for fremtidig Elektra ESP Flasher. Fullbildet inneholder
utfylling mellom partisjoner og kan overskrive eksisterende konfigurasjon;
bruk vanlig PlatformIO-upload ved oppdatering.

## 2. Førstegangsoppsett over WiFi

Åpne seriell monitor:

```powershell
pio device monitor -e esp32
```

Om nødvendig, trykk EN/RESET på kortet mens monitoren er åpen. Hastighet er
115200 baud. Du får vist navn på oppsettsnettet og WiFi-passordet:

```text
E-Link 0.5.0 | ESP32
Oppsett-WiFi: E-Link-xxxxxx
WiFi-nokkel: elink1234
Web: http://192.168.4.1 | Admininnlogging: Av
```

1. Koble PC/mobil til **E-Link-xxxxxx** med passord **elink1234**.
2. Vent på at oppsettsvinduet (captive portal) eller nettverkets innloggingsvarsel vises.
   Hvis det ikke åpnes automatisk, åpne **http://192.168.4.1** i nettleseren.
   Velg å bli på nettverket selv om det ikke gir internett. Automatisk åpning
   avhenger av enhetens operativsystem og nettverksinnstillinger.
3. Admininnlogging er av som standard. Aktiver **System → Tilgang → Krev adminpassord**
   ved behov, velg et passord på minst 12 byte (brukernavn **admin**) og lagre.
4. Gå til **Nettverk**, skriv inn SSID og WiFi-passord, og sett E-Link-ID og søkeport. Opprett mottakere på Mål.
5. Trykk **Lagre innstillinger**. Enheten starter på nytt.
6. Koble PC-en til det samme lokalnettet. Åpne `http://elink-xxxxxx.local`
   (standardvertsnavnet er unikt per enhet), eller IP-adressen som vises i
   seriell monitor hvis mDNS ikke fungerer.
7. Gå til **Innganger**, opprett en knapp, velg mål og en EKS-kommando.
8. Under **System** kan du endre enhetsnavn, vertsnavn og innlogging.

ESP-en holder oppsettsnettet åpent de første 10 sekundene etter vellykket
WiFi-tilkobling. Hvis WiFi faller ut, åpnes oppsettsnettet på nytt og enheten
prøver å koble seg til med 30 sekunders intervall. Den trenger ikke PC-programvare.

## 3. Koble til knapp

Bruk en normalt åpen, potensialfri trykknapp:

```text
ESP32 GPIO 23 ----[ trykknapp ]---- GND
```

For annet GPIO velger du en tilgjengelig pinne i webgrensesnittet. Firmwaren
bruker intern pull-up, slik at **LOW = trykket**. Kontroller alltid pinout
for det faktiske kortet. Pinner reservert til kritiske funksjoner er i hovedsak utelatt.
**GPIO 0 (BOOT)** er tilgjengelig på vanlig ESP32. Ikke hold den inne under reset
eller oppstart, da går kortet i programmeringsmodus.
Inngangene tåler ikke 5 V. Koble aldri nettspenning eller ukjent spenning
direkte til ESP-en.

Firmware har opptil 8 innganger (eller færre hvis kortet har færre tillatte pinner).

| Modus | Oppførsel |
|---|---|
| Knapp | Én kommando ved stabilt trykk. Ingen repetisjon eller handling ved slipp. |
| Hold-knapp | Én kommando når knappen har vært holdt i angitt tid. Kort trykk gjør ingenting. |
| Kort + langt trykk | Kort trykk sender egen kommando ved stabilt slipp. Hold sender annen kommando ved terskelen; ingen kort-kommando etter hold. |
| Momentanknapp | `spill_sang` med start=true ved stabilt trykk og start=false ved stabilt slipp, med samme lydfil og parametre. |

Standard debounce er 35 ms. Holdetid er 800 ms og kan stilles fra 300 til
10000 ms. Debounce kan stilles fra 10 til 250 ms. En knapp som allerede er
trykket ved oppstart eller endring av konfigurasjon må slippes før den kan
utløses. Ingen handling gjentas så lenge knappen holdes.
I momentanmodus velger du lydfil og parametre én gang; stoppkommandoen
genereres automatisk. Start og stopp kan testes hver for seg i webgrensesnittet.
Denne funksjonen er avhengig av at EKS-serveren mottar og utfører kommandoene:
nettverksbrudd, køfeil eller serverfeil kan forhindre stopp. Dette er ikke en
sikkerhetsbryter eller en sanntidsgaranti.

## 4. EKS-kommandoer

I vanlig TCP-modus bruker firmwaren EKS sin eksisterende TCP/JSON-protokoll på standardport 12000.
En ny TCP-tilkobling opprettes per kommando; det sendes kompakt JSON uten
linjeskift eller ny protokoll. ESP-en leser serversvaret og lukker tilkoblingen.

Eksempler som redigeres i webgrensesnittet:

```json
["spill_sang",["lydklipp",true,0.5,true,"","Takeover"]]
```

```json
["spill_sang",["lydklipp",false,0.5,true,"",""]]
```

```json
["spill_sang_fra_kort",["min_database.db","123ABC"]]
```

```json
["qlc_input",["/button1",255]]
```

Erstatt lydklipp, kort-ID, OSC-adresse og broadcastnavn med de faktiske
verdiene i EKS/QLC+. Den eldre manualen angir databaseparameteren; nyere
Server_qlc.py overstyrer den med sin egen database. Svar fra spill_sang
er normalt 1/2/3/4 (start OK / start avvist / stopp OK / stopp avvist).
QLC+ True betyr at EKS har videresendt kommandoen, ikke bekreftet en lysstatus.

**Test lagret kommando** i inngangseditoren sender den valgte kommandoen
virkelig til konfigurert server. Se faktisk serversvar på Oversikt → Hendelseslogg.
I vanlig TCP-modus kjøres kommandoer i en separat FreeRTOS-tråd med kø.
I E-Link-modus bruker hovedløkken bibliotekets ikke-blokkerende poll og send,
med inntil 24 ventende svar fordelt på E-Link-målene. Når WiFi er frakoblet forkastes trykk i stedet
for å spille dem av senere. For å unngå uventede doble
kommandoer gjentas ikke en usikker sending automatisk. Den vanlige TCP-køen har 16 plasser;
kommandoer eldre enn 5 sekunder forkastes før sending. E-Link venter opptil
8 sekunder på ECS-svar. Lagring avvises mens kommandoer eller momentanknapper
er aktive. En allerede påbegynt sending kan ikke angres.

EKS-manualen og en tilgjengelig Server_qlc.py ble brukt som grunnlag; live
tilkobling til din EKS-installasjon må testes. Ingen endring i serverkoden er
nødvendig i vanlig TCP-modus dersom den støtter disse tre eksisterende funksjonene. E-Link-modus krever ECS sin oppdaterte E-Link 0.3.0-adapter.

### Test uten å aktivere kontoranlegget

På PC-en, kjør testserveren **i stedet for** EKS (eller på en annen port):

```powershell
python scripts/mock_eks.py --host 0.0.0.0 --port 12001
```

Sett EKS-IP i E-Link til PC-ens lokal-IP, port 12001. Tillat bare forbindelser
fra det betrodde lokalnettet i brannmuren. Hver kommando vises i terminalen
og får et simulert svar, men ingen lyd eller lys styres. Stopp med Ctrl+C.
Sett tilbake riktig EKS-port etterpå.

## 5. Innstillinger og sikkerhet

Innstillingene lagres permanent i ESP32s NVS som en versjonert JSON-blob.
Endringer på GPIO og kommandoer gjelder straks; nettverksendring/vertsnavn
krever automatisk omstart. Maksimal lagret konfigurasjon er 6144 byte,
og kommandoer begrenses til under 768 byte for å passe i EKS sin eksisterende
1024-byte mottaker. EKS benytter én TCP-read og har derfor ikke garantert
meldingsinnramming ved uvanlig fragmentering.

Webgrensesnittet bruker valgfri HTTP Basic-autentisering og en nødvendig
forespørselsheader på endringskall også når innlogging er av. WiFi-passord
og adminpassord returneres ikke av konfigurasjons-API-et. Admininnlogging må
aktiveres under System → Tilgang og krever et passord på minst 12 byte.
Ved oppgradering fra v0.1.0 beholdes gyldige lagrede passord, men innlogging
er av inntil du slår den på. Oppsettsnettets standardpassord er elink1234
for alle enheter. Captive portal svarer med AP-adressen på DNS-spørringer
mens oppsettsnettet er aktivt, og omdirigerer HTTP-prober til oppsettsiden.
HTTP og EKS TCP-protokollen er ikke kryptert; uten admininnlogging kan
alle på det tilkoblede nettverket endre innstillingene. Bruk kun betrodde
lokalnett. Ikke eksponer mot internett eller videresend porter.

Ved glemt adminpassord kan du slette hele flashminnet **med fysisk tilgang**:

```powershell
pio run -e esp32 -t erase
pio run -e esp32 -t upload
```

Dette sletter ALLE innstillinger. Oppsettsnettet bruker standardpassordet igjen. Ikke kjør erase ved vanlig firmwareoppdatering.

## 6. Prosjektstruktur

```text
E-Link/
  platformio.ini           PlatformIO-kort og avhengigheter
  include/button.h         Ren C++ tilstandsmaskin for knapp og hold
  include/settings.h       Innstillingsmodell og pinvalidering
  src/main.cpp             WiFi, HTTP, USB, GPIO, NVS og direkte TCP
  include/elink_native.h    E-Link polling, flere tilkoblinger og svarsporing
  include/target_router.h   Uavhengig ruting til valgte mål
  src/elink_request.cpp     ECS JSON-linjer
  include/elink_stream.h    Sesjonsbundet, begrenset linjedekoder
  lib/Elektra-ELink/        Original C++-bibliotekskilde v0.3.0
  src/settings.cpp         JSON-validering og serialisering
  web/index.html           Lokal nettside
  web/style.css            E-Link-fargepalett og responsiv layout
  web/app.js               Kommandoredigering, status og lagring
  scripts/embed_web.py      Bygger gzip-webfiler inn i C++
  scripts/full_image.py     Sammenslått førstegangsflashbilde og manifest
  scripts/mock_eks.py       Valgfri testserver
  tests/button_test.cpp     Test uten fysisk ESP
  tests/settings_test.cpp   Host-test av JSON, admin og momentankommandoer
  tests/host/               Minimale host-shims til settings-testen
  upgrade_existing.py      Trygg oppgradering av eksisterende firmware-repo
```

Behold din eksisterende GitHub Actions-flyt for automatisk bygg og publisering. ZIP-filen inneholder ikke en workflow.

## 7. Test og avgrensninger

Ren C++ knappelogikk kan testes på en PC med g++:

```bash
g++ -std=c++11 -Wall -Wextra -Iinclude tests/button_test.cpp -o button-test
./button-test
node --check web/app.js
```

Etter at PlatformIO har installert ArduinoJson kan innstillingsvalideringen
også testes på Linux:

```bash
g++ -std=c++11 -Wall -Wextra -DCONFIG_IDF_TARGET_ESP32=1 -Itests/host -Iinclude -I.pio/libdeps/esp32/ArduinoJson/src tests/settings_test.cpp src/settings.cpp -o /tmp/settings-test
/tmp/settings-test
```


Testen dekker kontaktsprett, trykk, hold, kort/hold-kombinasjon, momentant
trykk og slipp, ingen doble hendelser, trykk ved oppstart og millis-overløp.

Før denne utgivelsen brukes på et produksjonsanlegg, test fysisk kort,
WiFi-oppsett, NVS etter omstart og alle EKS-kommandoer mot mock-server.
OTA, RFID, analoginnganger, utganger og selvstendig ESP Flasher er ikke
med i denne utgaven.

### Verifisert leveranse v0.5.0

- Knappetester, innstillingsmigrering, stabile målreferanser, token-maskering, multiruting og ECS request/response-validering bestått.
- JavaScript-syntakssjekk og DOM-modelltest (opprett, tilordne og slett mål) bestått. Full browser-rendering ble ikke testet, fordi Chromium-binæren ikke var tilgjengelig.
- Faktisk C++ E-Link v0.3.0 ble kompilert for Linux og koblet til to faktiske ECS Python-adaptere med native binding. Begge mottok start og stopp med hvert sitt token, mens et tredje frakoblet mål ikke hindret sending. Dispatch var simulert, ingen fysiske lys eller lydanlegg ble aktivert.
- Firmware er kildekode, ikke prebygde BIN-filer. PlatformIO-kompilering på ESP32/S3/C3, fysisk USB, WiFi og GPIO er ikke verifisert i dette miljøet. Test på riktig kort før du publiserer.
- USB-web-protokollen fra E-Link Manager 2.1/2.2 er inkludert. Bruk Manager for å endre samme innstillinger over kabel; lukk Manager-forbindelsen før flashing.

### Host-tester av ny E-Link-integrasjon

```bash
AJ=.pio/libdeps/esp32/ArduinoJson/src
L=lib/Elektra-ELink/src
g++ -std=c++17 -Wall -Wextra -Itests/host -Iinclude -I"$AJ" tests/elink_request_test.cpp src/elink_request.cpp -o /tmp/elink-request-test
/tmp/elink-request-test
g++ -std=c++17 -Wall -Wextra -pthread -Itests/host -Iinclude -I"$AJ" -I"$L" tests/elink_roundtrip_test.cpp src/elink_request.cpp "$L/ELink.cpp" -o /tmp/elink-roundtrip
python tests/test_ecs_roundtrip.py /tmp/elink-roundtrip /sti/til/ECS
```

Integrasjonstesten krever installert elektra-elink 0.3.0 (native Python-binding)
og ECS sin ELink_Manager.py. Den bruker lokal loopback og test-dispatch.

Multi-target-integrasjonstest:

```bash
g++ -std=c++17 -Wall -Wextra -pthread -DCONFIG_IDF_TARGET_ESP32=1 -Itests/host -Iinclude -I"$AJ" -I"$L" tests/elink_multi_test.cpp src/elink_request.cpp "$L/ELink.cpp" -o /tmp/elink-multi
python tests/test_ecs_multi.py /tmp/elink-multi /sti/til/ECS
node tests/test_web_targets_model.js
```

Valgfri full nettlesertest (krever Playwright og fungerende lokal Chromium):
`python tests/test_web_targets.py`.
