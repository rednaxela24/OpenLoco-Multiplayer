# OpenLoco Multiplayer

**Locomotion zu zweit.** Das hier ist [OpenLoco](https://github.com/OpenLoco/OpenLoco) – die
quelloffene Neuauflage von Chris Sawyer's Locomotion – mit einem Mehrspielermodus, der
wirklich funktioniert. Zwei Leute, eine Firma, eine Kasse: Einer baut die Bahnstrecke, der
andere kümmert sich um die Busse, und beide sehen live, was der andere macht.

Sonst ist alles wie im Original. Gleiche Regeln, gleiche Fenster, gleiche Grafik. Wir
haben nichts am Spiel selbst verändert, nur dafür gesorgt, dass es zu zweit übers Internet
stabil läuft.

> *English in short:* OpenLoco with a working two-player mode. Both players share one company
> and play over the internet or a VPN. Everything else is plain OpenLoco. You need the original
> Locomotion data (GOG/Steam). Download the zip from *Releases*, start `OpenLoco.exe`, one
> player starts a server, the other joins by IP. MIT licensed.

---

## Inhalt

1. [Was du brauchst](#was-du-brauchst)
2. [Installieren](#installieren)
3. [Zusammen spielen](#zusammen-spielen)
4. [Was du im Spiel machen kannst](#was-du-im-spiel-machen-kannst)
5. [Wenn etwas schiefgeht](#wenn-etwas-schiefgeht)
6. [Was ist was in diesem Repository](#was-ist-was-in-diesem-repository)
7. [Selbst bauen und mitmachen](#selbst-bauen-und-mitmachen)
8. [Lizenz und Dank](#lizenz-und-dank)

---

## Was du brauchst

- **Windows 10 oder 11** (64 Bit). Andere Systeme haben wir nicht getestet.
- **Locomotion** – die Originaldaten von GOG oder Steam. OpenLoco ersetzt nur das Programm,
  Grafik und Musik kommen aus dem Original. Die sind hier nicht dabei und dürfen es auch
  nicht sein.
- **Eine Verbindung zwischen euch beiden.** Entweder öffnet der Host einen Port im Router,
  oder ihr nutzt ein VPN wie [Radmin VPN](https://www.radmin-vpn.com/) – das ist meistens
  der bequemere Weg, dann müsst ihr am Router gar nichts einstellen.
- **Beide dieselbe Version.** Steht im Titelbildschirm unten links, z. B.
  `Multiplayer v1.0 (Netz 16)`.

## Installieren

1. Unter [**Releases**](../../releases) die neueste Zip herunterladen.
2. Irgendwohin entpacken, z. B. nach `C:\Spiele\OpenLoco Multiplayer`. Wichtig ist nur, dass
   `OpenLoco.exe`, `OpenAL32.dll` und der Ordner `data` zusammenbleiben.
3. `OpenLoco.exe` starten. Beim ersten Mal sucht das Spiel dein Locomotion. Findet es das
   nicht, fragt es nach dem Ordner – einfach den Locomotion-Installationsordner auswählen.

Fertig. Deine Einstellungen landen in `%AppData%\OpenLoco\openloco.yml`, Spielstände in
`%AppData%\OpenLoco\save`. Eine kommentierte Beispiel-Konfiguration liegt in der Zip unter
`SETUP\openloco.yml`.

## Zusammen spielen

Einer von euch ist der **Host** – bei ihm läuft die Welt, und der andere verbindet sich zu
ihm. Wer Host ist, ist egal; nehmt den mit der besseren Leitung.

**Host:**

1. Ganz normal ein Spiel starten – ein neues Szenario oder einen Spielstand laden.
2. Oben links auf das Disketten-Symbol klicken und **„Starte Server“** wählen.
3. Dem anderen die eigene IP-Adresse sagen (bei Radmin VPN steht sie im Radmin-Fenster).

**Mitspieler:**

1. Im Titelbildschirm auf den Balken **„Mehrspieler-Modus“** unter den großen Knöpfen
   klicken.
2. Die IP des Hosts eintippen und bestätigen. Beim nächsten Mal steht die letzte Adresse
   schon drin.
3. Kurz warten – das Spiel lädt die Welt vom Host, inklusive Mods, die der Host benutzt.

Das war's. Ihr spielt jetzt beide in derselben Firma mit derselben Kasse. Jeder darf bauen,
kaufen, Fahrpläne einstellen – alles, was man auch allein darf.

**Ohne VPN** muss der Host den **UDP-Port 11754** in der Windows-Firewall freigeben und im
Router an seinen Rechner weiterleiten.

**Lieber per Kommandozeile?** Geht auch:

```
OpenLoco.exe host "C:\Pfad\zum\Szenario.SC5"
OpenLoco.exe join 26.12.34.56
```

**Eine Sache, die beide gleich haben müssen:** die Einstellungen `companyAIDisabled` und
`breakdowns_disabled` in der `openloco.yml`. Die verändern die Simulation, und wenn sie
unterschiedlich stehen, laufen eure Welten auseinander.

## Was du im Spiel machen kannst

Alles, was OpenLoco kann – plus ein paar Sachen, die man zu zweit braucht. Die meisten
findest du im **Netzwerk-Menü**: unten rechts in der Zeitleiste auf den Kartenknopf
klicken.

| Was | Wo | Wozu |
|---|---|---|
| Nachricht senden | Netzwerk-Menü | Erscheint beim anderen oben in der Bildmitte |
| Chat-Verlauf | Netzwerk-Menü | Die letzten 100 Nachrichten zum Nachlesen |
| Karten-Ping | Mittlere Maustaste auf die Karte (oder Strg + Linksklick) | Markiert eine Stelle für den anderen – „guck mal hier“ |
| Zum letzten Ping springen | Netzwerk-Menü | Fährt die Kamera zum Ping |
| Zum Mitspieler springen | Netzwerk-Menü | Zeigt dir, wo der andere gerade hinschaut |
| Alle Logs exportieren | Netzwerk-Menü | Packt alles für eine Fehlermeldung in eine Zip |
| Mit Server neu synchronisieren | Netzwerk-Menü (nur Mitspieler) | Holt die Welt frisch vom Host |

Außerdem:

- **Vorspulen** geht auf beiden Seiten. Das Spiel passt auf, dass keiner davonläuft.
- **Speichern** kann jeder jederzeit – jeder bekommt seine eigene Kopie derselben Welt.
  Automatisch gespeichert wird alle 5 Minuten.
- **Neben dem Datum** blitzt alle paar Sekunden euer Ping auf. Gelb mit einer Zahl heißt,
  einer hängt ein paar Ticks hinterher – harmlos, das holt sich von selbst auf.
- **Geht einer**, bekommt der andere eine Meldung. Verlässt der Host das Spiel, bleibt die
  Welt beim Mitspieler offen und kann noch gespeichert werden.

## Wenn etwas schiefgeht

**Rotes „DESYNC“ neben dem Datum** heißt: Eure beiden Welten sind auseinandergelaufen. Das
merkt das Spiel nach etwa einer Sekunde und holt beim Mitspieler automatisch eine frische
Kopie vom Host – kurz Pause, dann geht's weiter. Klappt das nicht, einfach auf das rote
„DESYNC“ klicken.

**Wenn ihr uns helfen wollt, den Fehler zu finden:** Beide wählt im Netzwerk-Menü **„Alle
Logs exportieren“** (geht auch noch nach dem Spiel). Das Spiel packt Logs und die
Spielstände vom Moment des Desyncs in eine Zip und zeigt sie im Explorer. Macht ein
[Issue](../../issues) auf und hängt **beide** Zips an – ein Desync lässt sich nur im
Vergleich finden.

**Verbindung klappt nicht?** Meistens ist es die Firewall oder der Port. Prüft, ob ihr beide
dieselbe Version habt (Titelbildschirm unten links), und probiert es testweise über Radmin
VPN.

**Logs live mitlesen?** `OpenLoco-Konsole.exe` statt `OpenLoco.exe` starten – gleiches Spiel,
nur mit einem Konsolenfenster daneben.

## Was ist was in diesem Repository

```
src/                Der Quellcode des Spiels
  OpenLoco/src/Network/   Alles rund um den Mehrspieler – hier spielt die Musik
data/               Sprachdateien und Spieldaten von OpenLoco
distribution/       Was mit in die Spiel-Zip kommt (Anleitung, Lizenzen der Bibliotheken)
cmake/              Bau-Konfiguration
scripts/            Hilfsskripte, u. a. selbsttest.ps1 für den automatischen Netzwerktest
docs/ENTWICKLER.md  Wie der Mehrspieler funktioniert und wie man ihn baut und testet
CHANGELOG.md        Was sich von Version zu Version geändert hat
LICENSE             MIT-Lizenz
```

## Selbst bauen und mitmachen

Du willst selbst bauen oder etwas verbessern? Gerne! Alles Nötige steht in
[**docs/ENTWICKLER.md**](docs/ENTWICKLER.md): wie man unter Windows mit Visual Studio 2022
baut, wie der Mehrspieler unter der Haube funktioniert und wie der automatische Selbsttest
läuft, der zwei Spielinstanzen gegeneinander antreten lässt.

Ein Grundsatz, falls du am Netzwerkcode schraubst: **Beide Rechner rechnen die ganze Welt
selbst, übers Netz gehen nur die Eingaben der Spieler.** Alles, was nur auf einem Rechner
passiert und trotzdem die Welt verändert, führt früher oder später zu einem Desync.

Fehler und Ideen bitte als [Issue](../../issues).

## Lizenz und Dank

Dieses Projekt steht unter der **MIT-Lizenz** – siehe [LICENSE](LICENSE). Du darfst es
benutzen, verändern und weitergeben, solange der Lizenztext dabei bleibt.

Der allergrößte Teil des Codes stammt vom **OpenLoco-Team** – danke für jahrelange Arbeit an
einer der besten Neuauflagen, die es gibt. Wer alles mitgewirkt hat, steht in
[CONTRIBUTORS.md](CONTRIBUTORS.md). Dieses Projekt ist kein offizieller Teil von OpenLoco.

*Chris Sawyer's Locomotion* ist ein Spiel von Chris Sawyer. Die Originaldaten gehören nicht
zu diesem Projekt und müssen gekauft werden.
