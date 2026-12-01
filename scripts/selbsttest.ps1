<#
Mehrspieler-Selbsttest: startet Host und Client auf diesem Rechner, laesst den
eingebauten Testablauf (--selftest, Network\SelfTest.cpp) durchlaufen und wertet
danach beide Logs und die beiden Spielstaende aus.

Aufruf (PowerShell):
  .\selbsttest.ps1 -Spielstand "C:\Pfad\Karte.SV5"                 # kurzer Lauf
  .\selbsttest.ps1 -Spielstand "F:\Locomotion\Scenarios\X.SC5" -Dauerlauf 20000

-Spielstand  .SV5 (Spielstand mit eigenen Gleisen -> Signaltests laufen mit)
             oder .SC5 (Szenario, z.B. mit KI -> nur Dauerlauf, keine Gleise)
-Dauerlauf   Ticks im Extra-Vorspulen nach den Signaltests (0 = keiner).
             Grob: 17 000 Ticks sind ein Spieljahr.
-Programm    OpenLoco.exe; Standard ist der aktuelle Build.

Voraussetzung: allow_multiple_instances: true in openloco.yml.
Die Spielfenster gehen auf und schliessen sich am Ende selbst.
#>
param(
    [Parameter(Mandatory = $true)][string]$Spielstand,
    [int]$Dauerlauf = 0,
    [string]$Programm = ""
)

$ErrorActionPreference = 'Stop'

if ($Programm -eq "") {
    $kandidaten = @(
        (Join-Path $PSScriptRoot '..\build\windows\Release\OpenLoco.exe'),
        (Join-Path $PSScriptRoot 'build\OpenLoco.exe')
    )
    $Programm = $kandidaten | Where-Object { Test-Path $_ } | Select-Object -First 1
}
if (-not $Programm -or -not (Test-Path $Programm)) { throw "OpenLoco.exe nicht gefunden." }
if (-not (Test-Path $Spielstand)) { throw "Spielstand nicht gefunden: $Spielstand" }
$Programm = (Resolve-Path $Programm).Path
$Spielstand = (Resolve-Path $Spielstand).Path
$arbeitsordner = Split-Path $Programm

$appdata = Join-Path $env:APPDATA 'OpenLoco'
$logOrdner = Join-Path $appdata 'logs'
$testOrdner = Join-Path $appdata 'save\selftest'

$cfg = Get-Content (Join-Path $appdata 'openloco.yml') -ErrorAction SilentlyContinue
if (-not ($cfg -match 'allow_multiple_instances:\s*true')) {
    throw "allow_multiple_instances ist nicht true - zweite Instanz wuerde nicht starten."
}

# Spielstaende eines frueheren Laufs weg, damit nichts Altes verglichen wird.
if (Test-Path $testOrdner) { Remove-Item (Join-Path $testOrdner 'selftest_*.SV5') -ErrorAction SilentlyContinue }

$start = Get-Date
Write-Host "Programm   : $Programm"
Write-Host "Spielstand : $Spielstand"
Write-Host "Dauerlauf  : $Dauerlauf Ticks"

function Get-NewLogs { Get-ChildItem $logOrdner -Filter '*.log' | Where-Object { $_.LastWriteTime -ge $start } }

# Paketnummern knapp unter dem 16-Bit-Ueberlauf starten: der Test laeuft so in Sekunden ueber
# den Ueberlauf, an dem frueher 50 s Pakete als Duplikate verworfen wurden (NET-DUP).
$env:OPENLOCO_NET_SEQ_START = '65000'
$hostProzess = Start-Process -FilePath $Programm -ArgumentList @('host', "`"$Spielstand`"", '--selftest', $Dauerlauf) -WorkingDirectory $arbeitsordner -PassThru

# Erst verbinden, wenn der Server wirklich offen ist - sonst gibt der Client nach 5 s auf.
$hostLog = $null
$frist = (Get-Date).AddSeconds(120)
while (-not $hostLog -and (Get-Date) -lt $frist -and -not $hostProzess.HasExited) {
    Start-Sleep -Milliseconds 500
    $hostLog = Get-NewLogs | Where-Object { Select-String -Path $_.FullName -Pattern 'Server opened' -Quiet } | Select-Object -First 1
}
if (-not $hostLog) { throw "Host hat keinen Server geoeffnet (beendet: $($hostProzess.HasExited))." }
Start-Sleep -Seconds 3

$clientProzess = Start-Process -FilePath $Programm -ArgumentList @('join', '127.0.0.1', '--selftest', $Dauerlauf) -WorkingDirectory $arbeitsordner -PassThru
Write-Host "Host PID $($hostProzess.Id), Client PID $($clientProzess.Id) - Test laeuft ..."

$grenze = 660 + [int]($Dauerlauf / 50)
$hostProzess.WaitForExit($grenze * 1000) | Out-Null
$clientProzess.WaitForExit(60 * 1000) | Out-Null
foreach ($p in @($hostProzess, $clientProzess)) {
    if (-not $p.HasExited) { Write-Host "Prozess $($p.Id) haengt - wird beendet."; Stop-Process -Id $p.Id -Force }
}

$clientLog = Get-NewLogs | Where-Object { Select-String -Path $_.FullName -Pattern 'CLIENT-STATE' -Quiet } | Select-Object -First 1

# Weltvergleich fuer jedes Paar von Spielstaenden, das beide Seiten geschrieben haben.
$vergleiche = @()
foreach ($etikett in @('checkpoint', 'final')) {
    $h = Join-Path $testOrdner "selftest_${etikett}_host.SV5"
    $c = Join-Path $testOrdner "selftest_${etikett}_client.SV5"
    if ((Test-Path $h) -and (Test-Path $c)) {
        # Das Log heisst nach der Startsekunde. Zwei Vergleiche in derselben Sekunde schrieben
        # in dieselbe Datei, und der Zwischenstand galt dann als "nicht moeglich" (24.11.2026).
        Start-Sleep -Milliseconds 1100
        $vorher = Get-Date
        $p = Start-Process -FilePath $Programm -ArgumentList @('compare', '-a', "`"$h`"", "`"$c`"") -WorkingDirectory $arbeitsordner -PassThru -Wait
        $cmpLog = Get-ChildItem $logOrdner -Filter '*.log' | Where-Object { $_.LastWriteTime -ge $vorher } |
            Where-Object { Select-String -Path $_.FullName -Pattern 'Comparing game state files' -Quiet } | Select-Object -First 1
        $vergleiche += [pscustomobject]@{ Etikett = $etikett; ExitCode = $p.ExitCode; Log = $cmpLog }
    }
    else {
        $vergleiche += [pscustomobject]@{ Etikett = $etikett; ExitCode = $null; Log = $null }
    }
}

Write-Host ""
Write-Host "================ Ergebnis ================"
Write-Host "Host-Log   : $($hostLog.FullName)"
Write-Host "Client-Log : $($clientLog.FullName)"
foreach ($log in @($hostLog, $clientLog)) {
    if (-not $log) { continue }
    Write-Host ""
    Write-Host "--- $($log.Name)"
    Select-String -Path $log.FullName -Pattern 'SELFTEST-RESULT|SELFTEST-SUMMARY|SELFTEST-SAVE' | ForEach-Object { $_.Line }
    foreach ($m in 'CMD-MISMATCH', 'NET-DESYNC', 'GHOST-SWEEP', 'GHOST-STRAY', 'giving up', 'CRASH', 'WINDOW-CRASH', 'AUTO-RESYNC', 'EXPENSE-WARNING', 'TICK-SLOW') {
        $n = (Select-String -Path $log.FullName -Pattern $m -SimpleMatch).Count
        if ($n -gt 0) { Write-Host ("{0,-14} {1}" -f $m, $n) }
    }
}

if ($hostLog -and $clientLog) {
    $muster = 'CMD-EXEC (server|client): (idx=\d+ cmd=\d+ tick=\d+ company=\d+ result=[A-Za-z0-9()=-]+)'
    $s = Select-String -Path $hostLog.FullName -Pattern $muster | ForEach-Object { $_.Matches[0].Groups[2].Value }
    $c = Select-String -Path $clientLog.FullName -Pattern $muster | ForEach-Object { $_.Matches[0].Groups[2].Value }
    $diff = Compare-Object @($s) @($c)
    Write-Host ""
    Write-Host "Befehlsstroeme: Host $(@($s).Count), Client $(@($c).Count), Unterschiede $(@($diff).Count)"
    $diff | Select-Object -First 10 | ForEach-Object { Write-Host "  $($_.SideIndicator) $($_.InputObject)" }
}

# Felder, die nur die eigene Oberflaeche beschreiben und deshalb auf jeder Seite anders
# sind, ohne dass die Simulation abweicht. Jeder Eintrag hier ist nachgewiesen oder
# offensichtlich lokal - nicht einfach erweitern, wenn ein Vergleich scheitert!
#   var_014A                    Bildzaehler (OpenLoco.cpp, ++ pro Bild)
#   vehiclePreviewRotationFrame Drehung der Fahrzeugvorschau im Kauffenster
#   savedView*, lastMapWindow*  Kamera und Kartenfenster
#   companies Offset 18-21      Company::updateCounter, von updateOwnerStatus() pro Bild
#                               hochgezaehlt; nur dort gelesen (CompanyManager.cpp)
#   unkRng                      gPrng2, der lokale Zufall fuer Klang und Anzeige
#   waves, Oberflaeche Byte 1   Wasserwellen: createWave() wuerfelt mit gPrng2 und markiert
#   nur Bit 0x40                die Oberflaeche mit flag6, das nur createWave und PaintSurface
#                               lesen (Nachweis: Selbsttest 18.11.2026, 25 von 25 Oberflaechen
#                               genau dieses Bit)
#   towns/stations Offset 8-39  LabelFrame (Namensschild-Rahmen fuer jede Zoomstufe).
#                               Town::updateLabel und Station.cpp rechnen ihn mit
#                               WindowManager::getCurrentRotation(), der lokalen Kameradrehung.
#                               Nachweis: Desync-Vergleich 4. Internet-Spiel (Drehung 1 gegen 3)
#                               und Selbsttest 20.11.2026 mit schiffe_2026-11-20.SV5.
$labelFrameOffsets = 8..39
$lokaleFelder = @('var_014A', 'vehiclePreviewRotationFrame', 'savedViewX', 'savedViewY', 'savedViewZoom', 'savedViewRotation',
    'lastMapWindowFlags', 'lastMapWindowSize', 'lastMapWindowVar88A', 'lastMapWindowVar88C', 'unkRng [0]', 'unkRng [1]', 'unkRng',
    'activeMessageIndex')   # gerade angezeigte Meldung, nur Bildschleife/Nachrichtenfenster schreiben sie
$firmenLokaleOffsets = 18..21

function ConvertFrom-CompareWert([string]$wert) {
    if ($wert -match '^0x([0-9a-fA-F]+)$') { return [Convert]::ToInt64($Matches[1], 16) }
    return [Int64]$wert
}

function Get-EchteAbweichungen($logDatei, [int]$animationen = -1) {
    $echt = New-Object System.Collections.Generic.List[string]
    $typ = $null; $elementTyp = $null; $offset = $null; $links = $null
    foreach ($zeile in Get-Content $logDatei) {
        $text = $zeile -replace '^\[[^\]]*\] \[[A-Z]+\] ', ''
        # Nur die erste Element-Abweichung bekommt eine "TYPE: Elements[...]"-Zeile, alle
        # weiteren nur "TILE ELEMENT[...]" - deshalb den Typ hier selbst setzen.
        if ($text -match '^TILE ELEMENT\[(\d+)\] TYPE\[(\d+)\] (.*)$') { $elementTyp = [int]$Matches[2]; $typ = "Elements[$($Matches[1])] $($Matches[3])"; continue }
        if ($text -match '^(Extra TILE|Removed TILE)') { $echt.Add($text); continue }
        if ($text -match '^TYPE: (.+)$') {
            $typ = $Matches[1].Trim()
            if ($typ -notmatch '^Elements\[') { $elementTyp = $null }
            continue
        }
        if ($text -match '^\s+OFFSET: (\d+)' -and $typ) {
            $offset = [int]$Matches[1]
            if ($typ -match '^Elements\[') { continue }   # Kachelelemente: Urteil erst mit LHS/RHS
            if ($lokaleFelder -contains $typ -or $typ -match '^waves') { continue }
            # Animationen hinter numMapAnimations sind Reste, die das Spiel mit Kopien des
            # letzten Eintrags fuellt; nach einem Resync baut der Client sie beim Laden neu
            # (IndustryManager::createAllMapAnimations), der Host nicht. Nur diese Slots.
            if ($animationen -ge 0 -and $typ -match '^animations \[(\d+)\]' -and [int]$Matches[1] -ge $animationen) { continue }
            if ($typ -match '^companies' -and $firmenLokaleOffsets -contains $offset) { continue }
            if ($typ -match '^(towns|stations) \[\d+\]' -and $labelFrameOffsets -contains $offset) { continue }
            # Message.timeActive (0xC8/0xC9): Anzeigezaehler der gerade gezeigten Meldung, nur
            # die Bildschleife (MessageManager::sub_428E47) und die Nachrichtenfenster schreiben ihn.
            if ($typ -match '^messages \[\d+\]' -and ($offset -eq 200 -or $offset -eq 201)) { continue }
            $echt.Add("$typ Offset $offset")
            continue
        }
        if ($text -match '^\s+LHS: (\S+)') { $links = $Matches[1]; continue }
        if ($text -match '^\s+RHS: (\S+)') {
            # Sofort sichern: jedes weitere -match (auch in ConvertFrom-CompareWert) ueberschreibt $Matches.
            $rechts = $Matches[1]
            if ($typ -notmatch '^Elements\[') { continue }
            $xor = (ConvertFrom-CompareWert $links) -bxor (ConvertFrom-CompareWert $rechts)
            if ($elementTyp -eq 0 -and $offset -eq 1 -and $xor -eq 0x40) { continue }   # Wellen-Bit
            $echt.Add("$typ Offset $offset ($links -> $rechts)")
        }
    }
    return , $echt
}

$bestanden = $true
$gruende = New-Object System.Collections.Generic.List[string]

Write-Host ""
foreach ($v in $vergleiche) {
    if ($null -eq $v.ExitCode -or -not $v.Log) {
        Write-Host "Weltvergleich $($v.Etikett): nicht moeglich (Spielstand fehlt)"
        if ($v.Etikett -eq 'final') { $bestanden = $false; $gruende.Add("kein Endstand zum Vergleichen") }
        continue
    }
    $anzahl = -1
    $hAnim = if ($hostLog) { Select-String -Path $hostLog.FullName -Pattern "SELFTEST-SAVE: $($v.Etikett) tick=\d+ ok=\w+ animations=(\d+)" | Select-Object -First 1 }
    $cAnim = if ($clientLog) { Select-String -Path $clientLog.FullName -Pattern "SELFTEST-SAVE: $($v.Etikett) tick=\d+ ok=\w+ animations=(\d+)" | Select-Object -First 1 }
    if ($hAnim -and $cAnim -and $hAnim.Matches[0].Groups[1].Value -eq $cAnim.Matches[0].Groups[1].Value) { $anzahl = [int]$hAnim.Matches[0].Groups[1].Value }
    $echt = Get-EchteAbweichungen $v.Log.FullName $anzahl
    if ($echt.Count -eq 0) {
        Write-Host "Weltvergleich $($v.Etikett): GLEICH (bis auf lokale Anzeigefelder)"
    }
    else {
        Write-Host "Weltvergleich $($v.Etikett): ABWEICHUNG in $($echt.Count) Bytes   ($($v.Log.FullName))"
        $echt | Select-Object -Unique | Select-Object -First 15 | ForEach-Object { Write-Host "  $_" }
        $bestanden = $false; $gruende.Add("Welten weichen ab ($($v.Etikett))")
    }
}

foreach ($log in @($hostLog, $clientLog)) {
    if (-not $log) { $bestanden = $false; $gruende.Add("Log fehlt"); continue }
    $summary = Select-String -Path $log.FullName -Pattern 'SELFTEST-SUMMARY: role=(\w+) passed=(\d+) failed=(\d+) end=(\w+)' | Select-Object -Last 1
    if (-not $summary) { $bestanden = $false; $gruende.Add("keine Zusammenfassung in $($log.Name)"); continue }
    $g = $summary.Matches[0].Groups
    if ([int]$g[3].Value -ne 0 -or $g[4].Value -ne 'done') { $bestanden = $false; $gruende.Add("$($g[1].Value): $($g[3].Value) FAIL, Ende $($g[4].Value)") }
    # Der Selbsttest schleust gegen Ende absichtlich einen Desync ein (DESYNC-INJECT), um
    # Erkennung, Schnappschuss und Auto-Resync zu pruefen. Ob das geklappt hat, sagen dessen
    # eigene SELFTEST-RESULT-Zeilen; NET-DESYNC und AUTO-RESYNC sind dann erwartet. Ein
    # Desync VOR der Einschleusung bleibt ein Fehler.
    $zeilen = Get-Content $log.FullName
    $einschleusung = ($zeilen | Select-String -Pattern 'SELFTEST: injecting a desync|SELFTEST: tick \d+ sending .SELFTEST host DESYNC-INJECT' | Select-Object -First 1)
    $bisZeile = if ($einschleusung) { $einschleusung.LineNumber } else { $zeilen.Count }
    $vorher = $zeilen | Select-Object -First $bisZeile
    foreach ($m in 'NET-DESYNC', 'AUTO-RESYNC') {
        if (($vorher | Select-String -Pattern $m -SimpleMatch).Count -gt 0) { $bestanden = $false; $gruende.Add("$m vor der absichtlichen Einschleusung in $($log.Name)") }
    }
    foreach ($m in 'CMD-MISMATCH', 'CRASH') {
        if ((Select-String -Path $log.FullName -Pattern $m -SimpleMatch).Count -gt 0) { $bestanden = $false; $gruende.Add("$m in $($log.Name)") }
    }
}
if ($hostLog -and $clientLog -and @($diff).Count -gt 0) { $bestanden = $false; $gruende.Add("Befehlsstroeme unterschiedlich") }

Write-Host ""
if ($bestanden) {
    Write-Host "SELBSTTEST: BESTANDEN" -ForegroundColor Green
    exit 0
}
Write-Host "SELBSTTEST: NICHT BESTANDEN" -ForegroundColor Red
$gruende | Select-Object -Unique | ForEach-Object { Write-Host "  - $_" }
exit 1
