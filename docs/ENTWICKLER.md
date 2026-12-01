# Für Entwickler

Hier steht, wie du OpenLoco Multiplayer selbst baust, wie der Mehrspieler unter der Haube
funktioniert und wie du prüfst, ob deine Änderung einen Desync einbaut. Für alles, was mit
dem normalen OpenLoco zu tun hat, ist die [OpenLoco-Dokumentation](https://github.com/OpenLoco/OpenLoco)
die bessere Quelle – wir haben dort nur das Nötigste angefasst.

## Bauen (Windows)

Du brauchst **Visual Studio 2022** mit „Desktopentwicklung mit C++“. Die Bibliotheken
(SDL3, libpng, OpenAL, yaml-cpp, fmt …) holt vcpkg beim ersten Konfigurieren selbst, das
dauert eine Weile.

```
cmake --preset windows
cmake --build --preset windows-release
```

Oder in Visual Studio „Lokalen Ordner öffnen“, warten, bis CMake fertig ist, dann
`build\windows\openloco.sln` öffnen, **Release / x64** wählen und bauen.

Das Ergebnis liegt in `build\windows\Release`:

- `OpenLoco.exe` – das Spiel, ohne Konsolenfenster
- `OpenLoco-Konsole.exe` – dieselbe exe mit Konsolenfenster, praktisch zum Mitlesen der Logs
  (wird nach jedem Bau von `cmake/make-console-exe.ps1` erzeugt)
- `data\` – muss neben der exe liegen

**OpenAL als DLL (optional, für die Spiel-Zip).** OpenAL Soft steht unter der LGPL. Damit
Spieler die Bibliothek austauschen können, liefern wir sie als `OpenAL32.dll` aus. Ohne den
folgenden Schritt wird OpenAL einfach statisch gelinkt – zum Entwickeln reicht das völlig.

```
cd build\windows
_deps\vcpkg-src\vcpkg.exe install openal-soft:x64-windows-openal --classic ^
    --overlay-triplets=..\..\cmake\vcpkg-triplets --x-install-root=vcpkg_openal
```

Danach neu konfigurieren. CMake findet `build\windows\vcpkg_openal` und kopiert die DLL nach
dem Bauen neben die exe.

Andere Systeme als Windows haben wir nicht getestet. Der Netzwerkcode ist plattformneutral,
das Exportieren der Logs öffnet aber nur unter Windows den Explorer.

## Wie der Mehrspieler funktioniert

**Beide Rechner rechnen die ganze Welt selbst.** Übers Netz gehen nur die Eingaben der
Spieler – als die ganz normalen Spielbefehle („baue Gleis hier“, „kaufe Lok“), die OpenLoco
ohnehin hat. Ein Befehl, den einer im Tick *T* gibt, wird auf beiden Rechnern nach dem Ende
von Tick *T* ausgeführt. Weil die Simulation deterministisch ist, kommen beide auf dieselbe
Welt.

Daraus folgen die Regeln, an denen fast jeder Fehler hing:

- **Simulation ist keine Eingabe.** Was aus gemeinsamem Zustand auf beiden Rechnern gleich
  abläuft – die KI, Zäune um Felder, Stadtwachstum – läuft lokal, eingeschlossen in
  `GameCommands::WorldSimulationScope`. Würde man das übers Netz schicken, liefe es doppelt.
- **Vorschauen („Geister“) gibt es nur bei einem Spieler.** Wer mit dem Gleiswerkzeug über
  die Karte fährt, sieht eine Vorschau – der andere nicht. Eine Vorschau darf darum *nichts*
  an der gemeinsamen Welt verändern: keine Belegung, kein Flag, keine Höhe. Der größte Teil
  der Desync-Fixes in diesem Projekt sind Stellen, an denen sie das doch tat.
- **Lokale Anzeige ist kein Spielzustand.** Chat, Ping-Markierung, offene Fenster: alles nur
  auf einem Rechner und nie in der Welt gespeichert.

Der Host ist die Instanz, gegen die synchronisiert wird. Läuft der Mitspieler auseinander,
bekommt er die komplette Welt neu.

### Wo was liegt

| Datei | Aufgabe |
|---|---|
| `src/OpenLoco/src/Network/Network.cpp/.h` | Einstieg: Server öffnen, beitreten, Chat, Ping, `kNetworkVersion` |
| `Network/NetworkServer.cpp`, `NetworkClient.cpp` | Befehle verteilen und im richtigen Tick ausführen, Beitritt, Resync |
| `Network/NetworkConnection.cpp`, `Socket.cpp`, `Packet.h` | UDP, Paketformat, Wiederholung verlorener Pakete |
| `Network/DesyncGuard.cpp` | Weltprüfsumme alle 32 Ticks, Desync-Schnappschüsse |
| `Network/DesyncReport.cpp` | „Alle Logs exportieren“ |
| `Network/SelfTest.cpp` | Der automatische Netzwerktest (siehe unten) |
| `Network/MultiplayerVersion.h` | Die Versionsnummer im Titelbildschirm |
| `Map/TileManager.cpp` | Liegen gebliebene Vorschauen vor jedem Befehl aufräumen |
| `OpenLoco.cpp` | Tick-Schleife, Abstimmung von Host und Mitspieler beim Vorspulen |

### Netzwerkversion

`kNetworkVersion` in `Network/Network.h` (derzeit **16**) entscheidet, wer mit wem spielen
kann. Ändert sich das Paketformat **oder** irgendetwas, das die Simulation anders rechnen
lässt, muss sie hoch – sonst verbinden sich zwei Builds, die auseinanderlaufen. Der
Titelbildschirm zeigt sie als „(Netz N)“ neben der Version.

## Testen

### Von Hand, auf einem Rechner

In `%AppData%\OpenLoco\openloco.yml` `allow_multiple_instances: true` setzen, dann:

```
OpenLoco.exe host "C:\Pfad\zum\Spielstand.SV5"
OpenLoco.exe join 127.0.0.1
```

### Automatisch: der Selbsttest

`scripts/selbsttest.ps1` startet Host und Client auf deinem Rechner, lässt sie die bekannten
Desync-Fälle durchspielen und vergleicht am Ende beide Welten:

```
.\scripts\selbsttest.ps1 -Spielstand "C:\Pfad\Karte.SV5"
```

Nimm einen Spielstand, in dem deine Firma schon Gleise und ein paar Fahrzeuge hat – dann
laufen auch die Signal-, Bahnhofs- und Fahrplanfälle mit. Ein Durchlauf dauert gut zehn
Minuten. Am Ende steht `SELBSTTEST: BESTANDEN` oder eine Liste der Fälle, die
fehlgeschlagen sind.

Was er prüft, unter anderem: Bahnhofs- und Signalvorschauen hinterlassen nichts, ein Wagen
lässt sich verkaufen, während der andere den Zug offen hat, Auftragsbefehle mit veralteter
Position treffen den richtigen Auftrag, und ein absichtlich erzeugter Desync wird erkannt
und per Resync behoben. Achtung: Der Test arbeitet im normalen Spielordner und kann dort
Autosaves löschen.

Zwei Spielstände direkt vergleichen geht mit dem eingebauten Werkzeug:

```
OpenLoco-Konsole.exe compare -a host.SV5 client.SV5
```

## Logs lesen

Logs liegen in `%AppData%\OpenLoco\logs`. Jede Zeile des Mehrspielers hat ein festes
Präfix, nach dem man suchen kann:

| Präfix | Bedeutung |
|---|---|
| `MP-VERSION` | Version und Netzwerkversion, erste Zeilen jedes Logs |
| `CMD-EXEC` | Ein Befehl wurde ausgeführt – mit Tick, Ergebnis, Geld und Elementzahl. Bei einem Desync die Zeilen beider Logs nebeneinanderlegen. |
| `CMD-MISMATCH` | Derselbe Befehl kostete auf beiden Seiten verschieden viel |
| `NET-WORLDSUM` | Die Weltprüfsummen weichen ab – ein Desync |
| `NET-DIAG` | Verbindungszustand alle 10 s |
| `NET-BYE` | Ein Spieler hat das Spiel absichtlich verlassen |
| `GHOST-SWEEP`, `GHOST-STRAY` | Liegen gebliebene Vorschauen wurden aufgeräumt |
| `RNG-LEAK` | Ein Befehl hat beim lokalen Durchrechnen den gemeinsamen Zufallsgenerator benutzt – fast sicher ein späterer Desync |
| `TICK-SLOW` | Ein Tick hat ungewöhnlich lange gedauert |
| `DESYNC-REPORT` | „Alle Logs exportieren“ wurde benutzt |
| `MOD-PACK`, `MOD-JOIN-FAILED` | Mods beim Beitritt mitgeschickt bzw. warum einer fehlt |
| `SHIP-PATH` | Ein Schiff findet keinen Wasserweg zu seinem Ziel |
| `WINDOW-CRASH` | Ein Fenster hat eine Ausnahme geworfen und wurde geschlossen statt das Spiel zu beenden |
| `CRASH-STACK`, `HANG-STACK` | Stapelverfolgung bei Absturz bzw. wenn das Spiel hängt |
| `SAVE-FAILED` | Speichern ging schief (z. B. Ordner ohne Schreibrecht) |
| `SELFTEST-RESULT`, `SELFTEST-SUMMARY` | Ergebnisse des Selbsttests |

Für sehr genaue Fehlersuche gibt es `networkDesyncTrace: true` in der `openloco.yml`: Dann
wird jeder Tick protokolliert. Das bremst das Spiel spürbar – nur zum Suchen einschalten.

## Mitmachen

- Kommentare im Code auf Englisch, und zwar das *Warum*, nicht das *Was*. Gerade Stellen,
  die nur im Mehrspieler schiefgehen, brauchen eine Erklärung.
- Neue Log-Ausgaben bekommen ein eigenes Präfix im Stil der Tabelle oben.
- Vor einem Pull Request bitte einmal den Selbsttest laufen lassen.
- Dieses Projekt ist das normale OpenLoco plus Mehrspieler. Neue Spielfunktionen gehören
  eher zu [OpenLoco](https://github.com/OpenLoco/OpenLoco) selbst – hier geht es darum,
  dass das Zusammenspielen stabil läuft.
