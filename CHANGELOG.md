# Änderungsverlauf

Neueste Version oben. Was sich am normalen OpenLoco ändert, steht im
[OpenLoco-Repository](https://github.com/OpenLoco/OpenLoco/blob/master/CHANGELOG.md).

## v1.0

Die erste öffentliche Version: **OpenLoco, wie es ist – plus Mehrspieler.** Zwei Spieler
teilen sich eine Firma und eine Kasse und spielen zusammen über das Internet oder ein VPN.
Spielregeln, Fenster und Grafik sind die des normalen OpenLoco. Netzwerkversion 16.

Vorher haben wir das Ganze über viele Wochen und etliche Abende zu zweit im Internet getestet
und jeden Desync, den wir gefunden haben, bis zur Ursache verfolgt.

**Zusammen spielen**
- Server starten über das Disketten-Menü, beitreten über den Balken „Mehrspieler-Modus“ im
  Titelbildschirm oder per Kommandozeile (`host` / `join`). Die letzte Adresse wird gemerkt.
- Mods, die der Host benutzt, kommen beim Beitreten automatisch mit der Welt.
- Vorspulen funktioniert auf beiden Seiten.
- Autosave alle 5 Minuten echte Zeit statt jeden Spielmonat.
- Meldung, wenn der andere geht oder die Verbindung abreißt.

**Netzwerk-Menü** (Kartenknopf unten rechts)
- Chat mit Verlauf
- Karten-Ping per mittlerer Maustaste oder Strg+Klick, mit Markierung in der Welt
- Zum Mitspieler springen, zum letzten Ping springen
- Alle Logs exportieren – eine Zip mit allem, was man zur Fehlersuche braucht
- Mit Server neu synchronisieren

**Stabilität**
- Desyncs werden über eine Weltprüfsumme nach etwa einer Sekunde erkannt, der Mitspieler
  holt sich die Welt dann selbst neu.
- Viele Desync-Ursachen behoben, vor allem Bauvorschauen, die nur ein Spieler sieht, die aber
  die gemeinsame Welt verändert haben (Gleise, Straßen, Bahnhöfe, Signale, Zäune, Fahrzeuge).
- Die KI rechnet auf beiden Rechnern gleich.
- Auftragsbefehle treffen auch dann den richtigen Auftrag, wenn sich der Fahrplan kurz vorher
  geändert hat.
- Schiffe finden ihren Weg zum Hafen auch um Landzungen herum.
- Mehrere Abstürze behoben, einige davon auch im Original-OpenLoco vorhanden.
- Ein Fenster, das einen Fehler wirft, wird geschlossen, statt das ganze Spiel zu beenden.
