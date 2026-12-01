OpenLoco Multiplayer (Version: siehe Titelbildschirm unten links)
=================================================================

Was das ist
-----------
OpenLoco ist eine quelloffene Neuimplementierung von Chris Sawyer's
Locomotion. Diese Ausgabe ist das normale OpenLoco - gleiche Regeln, gleiche
Fenster - mit einem funktionierenden Zwei-Spieler-Modus: Zwei Spieler teilen
sich eine Firma und eine Kasse, beide duerfen bauen und Fahrzeuge kaufen.

Voraussetzung
-------------
Eine installierte Locomotion-Version (GOG oder Steam). OpenLoco braucht die
Originaldaten und startet ohne sie nicht. Sie sind nicht enthalten.

Installation
------------
1. Diesen Ordner komplett irgendwohin entpacken. Die OpenLoco.exe, die
   OpenAL32.dll (Ton) und der Ordner "data" muessen zusammenbleiben.
2. OpenLoco.exe starten. Sie sucht Locomotion selbst; findet sie es nicht,
   oeffnet sich ein Fenster, in dem man den Locomotion-Ordner auswaehlt.

Einstellungen stehen in %AppData%\OpenLoco\openloco.yml. Eine kommentierte
Fassung liegt in SETUP\openloco.yml.

Gleiche Version - sonst geht es nicht
-------------------------------------
Beide Spieler brauchen dieselbe Version. Sie steht im Titelbildschirm unten
links, z.B. "Multiplayer v1.0 (Netz 16)". Entscheidend ist die Zahl in
Klammern: Nur gleiche Netzwerkversionen koennen zusammen spielen, andere
werden beim Verbinden abgelehnt.

Ausserdem muessen diese beiden Werte in der openloco.yml bei beiden gleich
stehen, weil sie die Simulation veraendern:
    companyAIDisabled
    breakdowns_disabled

Spielen
-------
Im Titelbildschirm auf den Mehrspieler-Knopf. Der Host startet ein Spiel und
oeffnet den Server, der Mitspieler tritt mit der Adresse des Hosts bei (die
Adresse vom letzten Mal steht schon im Feld).

Oder ueber die Kommandozeile:
  Host:   OpenLoco.exe host "C:\Pfad\zum\Szenario.SC5"
  Client: OpenLoco.exe join <IP-des-Hosts>

Der Host braucht UDP-Port 11754 offen (Firewall, bei Spiel ueber das
Internet zusaetzlich eine Portweiterleitung im Router). Ueber ein VPN wie
Radmin VPN entfaellt die Portweiterleitung.

Mods, die der Host im Spiel hat, bekommt der Mitspieler beim Beitreten
automatisch mit der Welt. Waehrend eines Netzwerkspiels lassen sich keine
Objekte nachladen (Cheat-Menue -> Objektauswahl ist dann gesperrt).

Im Spiel
--------
Kartenknopf unten rechts in der Zeitleiste - das Netzwerk-Menue:
  Nachricht senden      erscheint beim Mitspieler oben in der Bildmitte
  Karte
  Chat-Verlauf          die letzten 100 Nachrichten
  Zum Mitspieler springen   zeigt, wo der andere gerade hinschaut
  Zum letzten Ping springen
  Alle Logs exportieren     siehe "Wenn etwas schiefgeht"
  Mit Server neu synchronisieren   (nur der beigetretene Spieler)

Karten-Ping: mit der mittleren Maustaste auf die Karte klicken, oder Strg
gedrueckt halten und links klicken. Die Stelle bekommt 15 Sekunden lang eine
Stecknadel - gelb fuer den Ping des Mitspielers, weiss fuer den eigenen.

Neben dem Datum steht alle paar Sekunden kurz der Ping. Gelb mit einer Zahl
dahinter heisst Rueckstand in Ticks - harmlos, das holt sich von selbst ein.
Rot "DESYNC" heisst, die beiden Spielwelten sind auseinandergelaufen. Das
Spiel erkennt das nach etwa einer Sekunde, und der beigetretene Spieler holt
sich die Welt selbst neu (kurze Pause). Von Hand geht es mit einem Klick auf
die rote Anzeige.

Vorspulen funktioniert auf beiden Seiten.

Speichern geht jederzeit - jeder speichert seine eigene Kopie derselben Welt.
Automatisch gespeichert wird im Netzwerkspiel alle 5 Minuten.

Wer das Spiel beendet, einen anderen Spielstand laedt oder zum
Titelbildschirm geht, trennt die Verbindung; der andere bekommt eine
Meldung. Geht der Host, bleibt die Welt beim Mitspieler offen und kann noch
gespeichert werden.

Wenn etwas schiefgeht
---------------------
Im Netzwerk-Menue "Alle Logs exportieren" waehlen (geht auch nach dem Spiel
im Kartenmenue). Das Spiel packt Logs und Desync-Spielstaende in eine Zip und
zeigt sie im Explorer. Bei einem Desync bitte die Zips BEIDER Spieler
schicken - er laesst sich nur im Vergleich finden.

Wer die Logs live sehen will, startet OpenLoco-Konsole.exe statt
OpenLoco.exe (gleiches Spiel, mit Konsolenfenster).

Lizenzen
--------
OpenLoco und diese Mehrspieler-Ausgabe stehen unter der MIT-Lizenz
(LICENSE.txt), die Mitwirkenden von OpenLoco stehen in CONTRIBUTORS.md. Der
Quellcode dieser Ausgabe liegt offen auf GitHub. Die mitgelieferten Bibliotheken und ihre Lizenzen stehen im
Ordner LIZENZEN.
