# scrcpy Performance Edition – Entwicklungsfassung 3

Native C-Änderungen und eigenes Windows-Icon. Kein Launcher. Nicht kompiliert oder auf Windows getestet.

## Start nach erfolgreichem Build
USB-Debugging autorisieren. Drahtloses Debugging einmalig mit dem eigenen PC koppeln. ADB muss das gekoppelte Gerät per mDNS verbinden; `adb devices -l` muss einen autorisierten `adb-tls-connect`-Eintrag zeigen. Kein Legacy-Port 5555. Danach `scrcpy.exe` starten. Das Profil ist standardmäßig aktiv. Explizite Geräteauswahl und inkompatible Sitzungsoptionen umgehen es. Mit `$env:SCRCPY_USB_FIRST = '0'` in PowerShell lässt es sich deaktivieren.

USB hat beim Start und bei Wiederverbindung Vorrang. Nach einem gemeldeten Verbindungsabbruch wird die normale blockierende Disconnect-Anzeige übersprungen. Bis zu zwölf Suchdurchläufe mit einer Sekunde Abstand suchen denselben Hardware-Serienwert. ADB-Aufrufe haben keinen zusätzlichen Timeout; die Gesamtdauer ist daher nicht auf zwölf Sekunden begrenzt. Das Fenster wird neu erstellt. Mehrere aufeinanderfolgende Verbindungsabbrüche werden unterstützt, sofern jede Wiederverbindung gelingt. Kein aktiver Wechsel von laufendem WLAN zurück zu USB. Keine Garantie für IP-Wechsel oder ADB-Versionen, die TLS-Geräte nur als IP:Port melden.

Standardwerte: USB 24 Mbit/s, WLAN 16 Mbit/s, maximal 120 FPS, sofern nicht explizit angegeben. Originaler Zusatzpuffer 0 ms, native Auflösung und automatische Hardware-Dekodierung bleiben erhalten. Keine dynamische Bitrate, keine neuen Rendering-Optimierungen oder Latenzmessungen.

## Build und Test
Siehe doc/build.md. Vor Nutzung müssen Build, wiederholte USB/WLAN-Wechsel, mehrere Geräte, nicht autorisierte Geräte, manuelles Schließen und SDL-Neuinitialisierung geprüft werden. Keine fertige EXE enthalten.

## V3
Mehrdeutige USB-Auswahl verhindert Ausweichen auf WLAN. Main-Thread-Mutex bleibt über Sitzungen erhalten und wird nach vollständigem Sitzungsabbau zurückgesetzt. SDL-Aufräumfunktion wird einmal registriert. TLS-Filter bleibt absichtlich bestehen. Keine vollständige statische Analyse oder Windows-Kompilierung.

## Bereinigte Build-Fassung
Doppelten Projektordner entfernt. ANDROID_SERIAL hat wieder Vorrang vor der automatischen Auswahl. Der vorhandene GitHub-Workflow wurde auf Windows x64 und die Originaltests beschränkt; Paketierung erst nach erfolgreichen Tests. Workflow nicht ausgeführt. Keine EXE enthalten. Alle übrigen Einschränkungen aus V3 gelten weiter.
