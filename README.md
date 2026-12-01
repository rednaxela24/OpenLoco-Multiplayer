# OpenLoco Multiplayer

[OpenLoco](https://github.com/OpenLoco/OpenLoco), die quelloffene Neuauflage von Chris
Sawyer's Locomotion, mit einem funktionierenden Mehrspielermodus. Zwei Spieler teilen sich
eine Firma und eine Kasse und spielen zusammen über das Internet oder ein VPN. Sonst ist alles
wie im Original: gleiche Regeln, gleiche Fenster, gleiche Grafik.

> *English in short:* OpenLoco with a working two-player mode. Both players share one company
> and play over the internet or a VPN. Everything else is plain OpenLoco. You need the original
> Locomotion data (GOG/Steam). Download the zip from *Releases*, start `OpenLoco.exe`, one
> player starts a server, the other joins by IP. MIT licensed. The full English
> "About this project" is in [section 1](#1-über-dieses-projekt) (click to expand).

---

## Inhalt

1. [Über dieses Projekt](#1-über-dieses-projekt)
2. [Installation](#2-installation)
3. [Mehrspieler starten](#3-mehrspieler-starten)
4. [Im Spiel](#4-im-spiel)
5. [Wenn etwas schiefgeht](#5-wenn-etwas-schiefgeht)
6. [Aufbau des Repositorys](#6-aufbau-des-repositorys)
7. [Selbst bauen und mitmachen](#7-selbst-bauen-und-mitmachen)
8. [Lizenz und Dank](#8-lizenz-und-dank)

---

## 1 Über dieses Projekt

Moin! Ich bin Alexander, 24, und arbeite als Systemadministrator in der Softwarebranche. Vor
allem bin ich aber ein großer Fan von Locomotion, und von OpenLoco. Das Team dahinter hat das
komplette Spiel von Assembler nach C++ übertragen. Das ist eine Leistung, die meiner Meinung
nach die allerhöchste Anerkennung verdient.

Was mir immer gefehlt hat, war ein Mehrspieler, der wirklich funktioniert. Zwei Jahre lang
habe ich auf ein Update gewartet. Irgendwann habe ich es dann selbst in die Hand genommen,
und daraus ist über gut ein Jahr dieses Projekt geworden.

Ganz ehrlich, wie das entstanden ist: Am Anfang habe ich es mit meinen, sagen wir,
Grundschul-Kenntnissen selbst versucht. Fertig gebaut habe ich es dann mit Claude Code.
Nachdem Claude sich meine Änderungen angesehen hatte, hat er sie ziemlich vollständig
verworfen und es neu gemacht. Ein großer Teil des Codes ist also KI-generiert. Dahinter
stecken aber unzählige Testabende im Internet und ehrlich gesagt auch etliche Euro. Jeder
Desync, den wir gefunden haben, wurde bis zur Ursache verfolgt. Das Ergebnis läuft stabil,
und ich muss sagen: Für mich ist es ein voller Erfolg.

**Was hier drin ist:** das normale OpenLoco, Basis Version 26.04 (Entwicklungsstand Mai
2026), plus Mehrspieler. Sonst nichts. Ich stelle es hier für alle bereit, besonders für
Entwickler, weil ich ziemlich sicher bin, dass es einige interessieren wird. Nehmt es, baut
darauf auf, macht es besser.

**Demnächst kommt noch mehr:** Neben dieser Version habe ich eine eigenständige Ausgabe mit
einigen ziemlich interessanten Features gebaut. Sie erscheint demnächst, ebenfalls als Open
Source:

- Tag und Nacht mit echtem Licht: Straßenlaternen, Scheinwerfer an Zügen und Bussen,
  erleuchtete Hausfenster, leuchtende Signale, blinkende Bahnübergänge
- Hauptquartier mit fünf Stufen und Vorteilen in seiner Stadt (günstiger bauen, mehr für
  Fracht, schnelleres Stadtwachstum), dafür mit Preis und Unterhalt
- Routen-Manager: alle Fahrpläne auf einen Blick, mehrere auf einmal löschen oder eine Route
  auf viele Fahrzeuge übertragen
- Fahrzeug durch ein neues Modell ersetzen, Route übernehmen, Fahrzeug ohne Route klonen
- Kredit per Eingabe aufnehmen und tilgen, mit Anzeige des Höchstkredits
- Eigene Musik direkt im Spiel importieren und verwalten
- Eigene Städtenamen aus Listen, auch für Szenarien und Karriere
- Eigene Züge (Mods) in Szenarien, Mods importieren und verwalten
- Bilanz pro Spieler und Live-Ticker, was der Mitspieler gerade kauft
- Router-Port per UPnP öffnen, Karte mit W A S D bewegen und mehr

Danke ans OpenLoco-Team für die Grundlage. Ohne euch gäbe es das hier nicht.

<details>
<summary><b>About this project</b> (English)</summary>

Hi! I'm Alexander, 24, and I work as a system administrator in the software industry. Above
all, though, I'm a big fan of Locomotion, and of OpenLoco. The team behind it ported the
entire game from assembly to C++. In my opinion that deserves the highest recognition there
is.

What I always missed was a multiplayer that actually works. I waited two years for an update.
At some point I took it into my own hands, and over a good year that turned into this project.

To be completely honest about how it was made: I started out trying it myself with what I'd
call primary-school coding skills. I finished it with Claude Code. After Claude had a look at
my changes, he pretty much threw all of them out and built his own. So a large part of this
code is AI-generated. Behind it, though, are countless evenings of testing over the internet
and, honestly, quite a bit of money. Every desync we found was traced back to its cause. The
result runs stable, and I have to say: for me it's a real success.

**What's in here:** plain OpenLoco, based on version 26.04 (development state of May 2026),
plus multiplayer. Nothing else. I'm sharing it with everyone, especially developers, because
I'm pretty sure a few people will be interested. Take it, build on it, make it better.

**More is coming soon:** Besides this version I built a standalone edition with some rather
interesting features. It will be released soon, open source as well:

- Day and night with real lighting: street lamps, headlights on trains and buses, lit house
  windows, glowing signals, flashing level crossings
- A headquarters with five levels and perks in its town (cheaper construction, better cargo
  pay, faster town growth), at a price and with upkeep
- Route manager: every timetable at a glance, delete many at once or copy one route to many
  vehicles
- Replace a vehicle with a newer model, copy routes, clone a vehicle without its route
- Type in how much loan to take or repay, with the maximum loan shown
- Import and manage your own music right in the game
- Your own town names from lists, also for scenarios and career mode
- Custom trains (mods) in scenarios, plus importing and managing mods
- Per-player balance and a live ticker of what your partner is buying
- Open the router port via UPnP, move the map with W A S D, and more

Thanks to the OpenLoco team for the foundation. Without you, none of this would exist.

</details>

---

## 2 Installation

Das machen **beide** Spieler.

### Was ihr braucht

- **Windows 10 oder 11** (64 Bit). Andere Systeme haben wir nicht getestet.
- **Chris Sawyer's Locomotion** von [Steam](https://store.steampowered.com/app/356430/) oder
  [GOG](https://www.gog.com/game/chris_sawyers_locomotion), ganz normal installiert. OpenLoco
  braucht daraus die Grafiken und Sounds. Starten müsst ihr Locomotion selbst nie, es muss nur
  auf der Festplatte liegen.

### Herunterladen und starten

1. Rechts auf dieser Seite auf [**Releases**](../../releases) klicken und bei der neuesten
   Version die Datei `OpenLoco-Multiplayer-…-Windows-x64.zip` herunterladen.
2. Die Zip mit Rechtsklick → **„Alle extrahieren…“** entpacken, z. B. nach `C:\Spiele\`.
   Nicht direkt aus der Zip heraus starten, das klappt nicht.
3. Im entpackten Ordner **`OpenLoco.exe`** doppelklicken.
4. Meldet Windows „Der Computer wurde durch Windows geschützt“: auf **„Weitere
   Informationen“** und dann **„Trotzdem ausführen“** klicken. Das kommt, weil das Programm
   nicht von einer großen Firma signiert ist.
5. Beim allerersten Start sucht das Spiel euer Locomotion. Findet es das nicht, öffnet sich
   ein Fenster: dort den Ordner auswählen, in dem Locomotion installiert ist. Bei Steam findet
   ihr ihn so: Rechtsklick auf Locomotion → **Verwalten** → **Lokale Dateien durchsuchen**.
6. Im Titelbildschirm steht unten links die Version, z. B. `Multiplayer v1.0 (Netz 16)`.
   **Vergleicht sie miteinander.** Beide müssen dieselbe haben, sonst klappt die Verbindung
   nicht.

Eure Einstellungen landen in `%AppData%\OpenLoco\openloco.yml`, Spielstände in
`%AppData%\OpenLoco\save`.

---

## 3 Mehrspieler starten

Einer von euch ist der **Host**: Auf seinem Rechner wird das Spiel eröffnet. Der andere ist
der **Mitspieler** und verbindet sich zu ihm. Wer Host ist, ist egal; nehmt den mit der
besseren Internetleitung.

### Verbindung herstellen (einmalig)

Damit sich eure Rechner übers Internet finden, ist ein kostenloses VPN der einfachste Weg.
Wir nehmen **Radmin VPN**, damit müsst ihr nichts am Router einstellen.

1. Beide laden [Radmin VPN](https://www.radmin-vpn.com/) herunter und installieren es.
2. **Host:** In Radmin auf **„Netzwerk“** → **„Neues Netzwerk erstellen“**, einen Namen und
   ein Passwort ausdenken und dem Mitspieler schicken.
3. **Mitspieler:** In Radmin auf **„Netzwerk“** → **„Bestehendem Netzwerk beitreten“**, Name
   und Passwort eingeben.
4. Ganz oben im Radmin-Fenster steht beim Host seine Adresse, eine Zahl wie
   **`26.123.45.67`**. Die schickt der Host dem Mitspieler.

Ohne VPN geht es auch: Dann muss der Host im Router den **UDP-Port 11754** an seinen Rechner
weiterleiten und dem Mitspieler seine öffentliche IP-Adresse geben.

### Host: Spiel eröffnen

1. Im Titelbildschirm ein Spiel starten, z. B. über **„Neues Spiel“** ein Szenario wählen
   oder einen Spielstand laden.
2. Wenn die Karte da ist: **oben links auf das Disketten-Symbol** klicken und **„Starte
   Server“** wählen.
3. Fragt Windows, ob OpenLoco auf das Netzwerk zugreifen darf: Haken bei **„Private
   Netzwerke“** setzen und **„Zugriff zulassen“** klicken. Ohne das kommt niemand rein.
4. Jetzt auf den Mitspieler warten. Spielen dürft ihr währenddessen schon.

### Mitspieler: beitreten

1. OpenLoco starten. Im Titelbildschirm unter den großen runden Knöpfen auf den Balken
   **„Mehrspieler-Modus“** klicken.
2. Die Adresse des Hosts eintippen (z. B. `26.123.45.67`) und mit **Enter** bestätigen.
3. Ein paar Sekunden warten, bis das Spiel die Welt vom Host geladen hat. Mods, die der Host
   benutzt, kommen automatisch mit.

Ab jetzt seid ihr in derselben Welt und derselben Firma. Jeder darf bauen, Fahrzeuge kaufen
und Fahrpläne einstellen, und ihr teilt euch das Geld. Beim nächsten Mal steht die letzte
Adresse schon im Feld.

**Eine Sache müsst ihr beide gleich haben:** die Einstellungen `companyAIDisabled` und
`breakdowns_disabled` in der `openloco.yml`. Sie verändern die Simulation; stehen sie
unterschiedlich, laufen eure Welten auseinander. Wer nichts daran geändert hat, muss sich
darum nicht kümmern.

**Per Kommandozeile** geht es auch:

```
OpenLoco.exe host "C:\Pfad\zum\Szenario.SC5"
OpenLoco.exe join 26.123.45.67
```

### Häufige Probleme

| Problem | Lösung |
|---|---|
| Der Mitspieler kommt nicht rein, es passiert nichts | Beim Host die Windows-Firewall prüfen (siehe „Host: Spiel eröffnen“, Punkt 3). Sind beide in Radmin verbunden? |
| Die Verbindung wird abgelehnt | Die Version unten links im Titelbildschirm vergleichen, beide brauchen dieselbe. |
| Das Spiel findet Locomotion nicht | Ist Locomotion wirklich installiert? Beim Ordner-Auswählen den Installationsordner nehmen. |
| Rotes „DESYNC“ neben dem Datum | Kurz warten, das behebt sich meist von selbst. Sonst siehe [Wenn etwas schiefgeht](#5-wenn-etwas-schiefgeht). |

---

## 4 Im Spiel

Alles, was OpenLoco kann, plus ein paar Sachen, die man zu zweit braucht. Die meisten
findest du im **Netzwerk-Menü**: unten rechts in der Zeitleiste auf den Kartenknopf
klicken.

| Was | Wo | Wozu |
|---|---|---|
| Nachricht senden | Netzwerk-Menü | Erscheint beim anderen oben in der Bildmitte |
| Chat-Verlauf | Netzwerk-Menü | Die letzten 100 Nachrichten zum Nachlesen |
| Karten-Ping | Mittlere Maustaste auf die Karte (oder Strg + Linksklick) | Markiert eine Stelle für den anderen |
| Zum letzten Ping springen | Netzwerk-Menü | Fährt die Kamera zum Ping |
| Zum Mitspieler springen | Netzwerk-Menü | Zeigt dir, wo der andere gerade hinschaut |
| Alle Logs exportieren | Netzwerk-Menü | Packt alles für eine Fehlermeldung in eine Zip |
| Mit Server neu synchronisieren | Netzwerk-Menü (nur Mitspieler) | Holt die Welt frisch vom Host |

Außerdem:

- **Vorspulen** geht auf beiden Seiten. Das Spiel passt auf, dass keiner davonläuft.
- **Speichern** kann jeder jederzeit, jeder bekommt seine eigene Kopie derselben Welt.
  Automatisch gespeichert wird alle 5 Minuten.
- **Neben dem Datum** blitzt alle paar Sekunden euer Ping auf. Gelb mit einer Zahl heißt,
  einer hängt ein paar Ticks hinterher. Das ist harmlos und holt sich von selbst auf.
- **Geht einer**, bekommt der andere eine Meldung. Verlässt der Host das Spiel, bleibt die
  Welt beim Mitspieler offen und kann noch gespeichert werden.

---

## 5 Wenn etwas schiefgeht

**Rotes „DESYNC“ neben dem Datum** heißt: Eure beiden Welten sind auseinandergelaufen. Das
merkt das Spiel nach etwa einer Sekunde und holt beim Mitspieler automatisch eine frische
Kopie vom Host. Es gibt eine kurze Pause, dann geht's weiter. Klappt das nicht, einfach auf
das rote „DESYNC“ klicken.

**Wenn ihr helfen wollt, den Fehler zu finden:** Wählt beide im Netzwerk-Menü **„Alle Logs
exportieren“** (geht auch noch nach dem Spiel). Das Spiel packt Logs und die Spielstände vom
Moment des Desyncs in eine Zip und zeigt sie im Explorer. Macht ein [Issue](../../issues) auf
und hängt **beide** Zips an. Ein Desync lässt sich nur im Vergleich finden.

**Logs live mitlesen?** `OpenLoco-Konsole.exe` statt `OpenLoco.exe` starten. Das ist das
gleiche Spiel, nur mit einem Konsolenfenster daneben.

---

## 6 Aufbau des Repositorys

```
src/                Der Quellcode des Spiels
  OpenLoco/src/Network/   Alles rund um den Mehrspieler
data/               Sprachdateien und Spieldaten von OpenLoco
distribution/       Was mit in die Spiel-Zip kommt (Anleitung, Lizenzen der Bibliotheken)
cmake/              Bau-Konfiguration
scripts/            Hilfsskripte, u. a. selbsttest.ps1 für den automatischen Netzwerktest
docs/ENTWICKLER.md  Wie der Mehrspieler funktioniert und wie man ihn baut und testet
CHANGELOG.md        Was sich von Version zu Version geändert hat
LICENSE             MIT-Lizenz
```

---

## 7 Selbst bauen und mitmachen

Du willst selbst bauen oder etwas verbessern? Gerne! Alles Nötige steht in
[**docs/ENTWICKLER.md**](docs/ENTWICKLER.md): wie man unter Windows mit Visual Studio 2022
baut, wie der Mehrspieler unter der Haube funktioniert und wie der automatische Selbsttest
läuft, der zwei Spielinstanzen gegeneinander antreten lässt.

Ein Grundsatz, falls du am Netzwerkcode schraubst: **Beide Rechner rechnen die ganze Welt
selbst, übers Netz gehen nur die Eingaben der Spieler.** Alles, was nur auf einem Rechner
passiert und trotzdem die Welt verändert, führt früher oder später zu einem Desync.

Fehler und Ideen bitte als [Issue](../../issues).

---

## 8 Lizenz und Dank

Dieses Projekt steht unter der **MIT-Lizenz**, siehe [LICENSE](LICENSE). Du darfst es
benutzen, verändern und weitergeben, solange der Lizenztext dabei bleibt.

Der allergrößte Teil des Codes stammt vom **OpenLoco-Team**. Wer alles mitgewirkt hat, steht
in [CONTRIBUTORS.md](CONTRIBUTORS.md). Dieses Projekt ist kein offizieller Teil von OpenLoco.

*Chris Sawyer's Locomotion* ist ein Spiel von Chris Sawyer. Die Originaldaten gehören nicht
zu diesem Projekt und müssen gekauft werden.
