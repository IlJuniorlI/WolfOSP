WolfOSP @WOLFOSP_VERSION@ (@WOLFOSP_DATE@)
==========================

WolfOSP ist eine Engine für Return to Castle Wolfenstein, gemacht für
OSP 0.9.8 und auf iortcw aufgebaut: mit Servern, die mehr als 20 Ticks pro
Sekunde schaffen, mit Cvar-Regeln statt der von PunkBuster und mit
Bewegungen, die bei jeder Framerate gleich sind. Sie ist von Haus aus für
OSP eingerichtet, und der Uploader, der die Rundenstatistik von OSP an die
Statistik-Seite von rtcwPro schickt, ist im Server eingebaut.

Mit WolfOSP spielst du den Multiplayer von RtCW (Protokoll 61 wie iortcw und
60 für RtCW 1.41). Es trägt seine Server beim Masterserver von RtCW ein und
braucht die Spieldaten von RtCW 1.41. Es hat seine eigene Versionsnummer,
und das OSP in einem Paket behält seine eigene Nummer und sein eigenes
Datum. OSP 0.9.8 braucht WolfOSP 1.0.6 oder neuer, so wie es von der Website
unten kommt, auf Servern und bei Spielern.

Website: https://www.wolfosp.com
Quellcode: https://github.com/IlJuniorlI/WolfOSP


1. Was im Zip ist
-----------------

    WolfOSP.x86 / .x86.exe          das Spiel (der Client), Linux / Windows
    WolfOSPded.x86 / .x86.exe       der Dedicated Server
    renderer_mp_*                   die Renderer des Clients
    SDL2.dll, OpenAL32.dll          (Windows) die Bibliotheken, die das
                                    Spiel benutzt
    main/                           hierhin kommen die pak-Dateien von RtCW
                                    (2.) und Schlüsseldateien (4.)
    osp/                            OSP 0.9.8: seine Module, pk3-Dateien,
                                    Beispiel-Configs und Anleitungen
                                    (osp/README.txt)
    osp/wolfosp-@WOLFOSP_VERSION@.dat           gehört zu dieser Version: Lass sie dort
    osp/wolfosp-server.cfg          die Server-Config, die die Startskripte
                                    ausführen
    wolfosp-server.sh / .bat        startet einen Dedicated Server
    wolfosp-demo-links.sh / .cmd    damit spielt WolfOSP Demos auf
                                    wolfosp.com per Klick ab ("Demos von
                                    wolfosp.com", 3.)
    README-WolfOSP.txt              diese Datei auf Englisch
    README-WolfOSP.de.txt, .es.txt  diese Datei auf Deutsch und auf Spanisch
    COPYING.txt                     die Lizenz
    licences/                       die Lizenzen der enthaltenen
                                    Bibliotheken

Spieldaten von RtCW sind nicht dabei. Der Windows-Installer,
WolfOSP-@WOLFOSP_VERSION@-win32-setup.exe, installiert die Dateien aus dem
win32-Zip (2.).


2. Installieren
---------------

Unter Windows braucht WolfOSP Windows Vista oder neuer, und der Installer
erledigt alles Folgende für dich. Er installiert WolfOSP für deinen
Windows-Benutzer, ohne Administratorrechte, nach
%LOCALAPPDATA%\Programs\WolfOSP, wenn du keinen anderen Ordner wählst (einen
neuen oder leeren oder den eines früheren WolfOSP, aber nicht den von RtCW
selbst und keinen, in dem ein anderes Programm liegt), mit Verknüpfungen und
einem Deinstaller (in der App-Liste von Windows). Lass WolfOSP in diesem
Ordner: Verschieb seine Dateien nicht in den von RtCW. Danach macht der
Installer Folgendes:

  - Er kopiert die pak-Dateien von RtCW 1.41 aus deinem RtCW in den Ordner
    main von WolfOSP. Die Versionen von Steam und GOG und die üblichen
    Ordner der CD-Version findet er selbst, sonst wählst du den Ordner aus.
    Er sagt dir, welche Dateien fehlen oder nicht die von 1.41 sind: Einem
    RtCW ohne den Patch auf 1.41 fehlen mp_pak3.pk3 bis mp_pak5.pk3,
    mp_bin.pk3 und die mp_pakmaps. Er selbst enthält keine dieser Dateien.
    Liegt im Ordner main von WolfOSP schon eine Datei aus einer anderen
    Version, bleibt sie als <Name>.bak erhalten.
  - Auf Wunsch startest du mit den Einstellungen einer älteren Config
    (wolfconfig_mp.cfg in einem Ordner von RtCW, OSP oder iortcw). Der
    Installer geht sie Zeile für Zeile durch: Eine Einstellung, mit der
    WolfOSP nicht zurechtkommt, bekommt den Wert von WolfOSP, die
    Netzwerkeinstellungen werden auf die von WolfOSP gesetzt (snaps 40,
    cl_maxpackets 125, rate 90000, cl_timenudge 0), und com_maxfps unter 125
    wird zu 125. Alles andere, allen voran deine Tastenbelegung, bleibt, wie
    es ist. Er zeigt dir, was er geändert hat. Steht in der Config ein
    anderer r_mode als -2, der sich in WolfOSP vielleicht anders verhält als
    in RtCW, fragt er, ob du stattdessen Automatic (Native) willst, die
    Auflösung deines Desktops (r_mode -2, 3.). Mit "No" (Nein) behältst du
    deinen.
    Die angepasste Config kommt als wolfconfig_mp.cfg nach
    Documents\WolfOSP\osp\, neben wolfconfig_mp-setup-report.txt (was
    geändert wurde) und wolfconfig_mp.cfg.original (die Config, die du
    gewählt hast; sie selbst bleibt, wie sie ist). Eine wolfconfig_mp.cfg,
    die dort schon liegt, bleibt als wolfconfig_mp.cfg.<Datum>-<Uhrzeit>.bak
    erhalten. Wählst du keine Config, legt er dort die eines neuen Spielers
    an, damit WolfOSP nicht ungeprüft eine ältere übernimmt (siehe unten).
    Lässt sich die gewählte nicht verwenden, prüft er stattdessen deine
    WolfOSP-Einstellungen dort (oder legt, wenn das nicht geht, die eines
    neuen Spielers an), damit die Einstellungen für die HD-Packs trotzdem
    drin sind.
  - Er kann die HD-Packs (3.) von https://download.wolfosp.com/packs/ nach
    Documents\WolfOSP\main\ herunterladen. Ein Pack behält er nur, wenn es
    genau das ist, das die Schlüsseldatei dieser Version erlaubt. Für die
    Textur-Packs schaltet er die Texturkompression ein, für die
    heruntergeladenen und für die, die schon da sind
    (r_ext_compressed_textures 2, 3.), und für das Sound-Pack stellt er
    44 kHz ein, wenn OpenAL aus ist (s_khz 44 mit s_useOpenAL 0, 3.).
    Dauern die Downloads zu lange, geht es mit "Skip the downloads"
    (Downloads überspringen) ohne sie weiter. Willst du sie später doch,
    starte den Installer noch einmal.
  - Er sorgt dafür, dass du Demos auf wolfosp.com mit einem Klick in WolfOSP
    abspielen kannst, für deinen Windows-Benutzer ("Demos von wolfosp.com",
    3.), außer du nimmst das Häkchen bei "Play demos from wolfosp.com"
    (Demos von wolfosp.com abspielen) weg. Startest du ihn noch einmal ohne
    das Häkchen, entfernt er die Demo-Links dieses Ordners.

Installierst du über ein früheres WolfOSP, ersetzt der Installer dessen
Dateien, als würdest du das Zip darüber entpacken, auch
osp/wolfosp-server.cfg und die Beispiel-Configs von OSP: Hast du sie
geändert, sichere deine vorher oder leg deine Configs in den Home-Ordner
(4.). Mit 1.0.5 sind die Einstellungen der Engine aus den Beispiel-Configs
von OSP in die wolfosp-server.cfg umgezogen (siehe "Zum Aktualisieren"
weiter unten). Deine WolfOSP-Einstellungen bleiben, wenn du keine anderen
wählst, und werden genauso geprüft, samt der Frage nach r_mode. Ändert sich
dabei etwas, bleibt die bisherige Config als .bak-Datei erhalten (siehe
oben). Beende WolfOSP, bevor der Installer loslegt (er bittet dich darum).
Der Deinstaller entfernt die Dateien von WolfOSP und auch die Demo-Links,
wenn sie zu diesem Ordner führen. Danach fragt er zwei Dinge, und mit "Nein"
(No), der Vorgabe, bleibt alles erhalten:
  - ob auch die RtCW-Dateien, die der Installer kopiert hat, in den
    Papierkorb sollen. Wenn du das RtCW, aus dem sie stammen, nicht mehr
    hast, sind sie vielleicht deine einzige Kopie. Liegt ein anderes
    Programm im Ordner (RtCW zum Beispiel), behält er sie, ohne zu fragen.
  - ob auch Documents\WolfOSP in den Papierkorb soll, mit deinen
    Einstellungen, deiner OSP-Spieler-ID (5.5), Downloads, HD-Packs und dem
    API-Schlüssel eines Servers für die Statistik-Seite (5.4). Das fragt er
    nicht, wenn in diesem Ordner noch ein anderes WolfOSP installiert ist.
Der Installer ist nicht signiert, deshalb warnt Windows vielleicht, bevor es
ihn startet ("Weitere Informationen" (More info), dann "Trotzdem ausführen"
(Run anyway)).

Ohne den Installer oder unter Linux geht es so.

WolfOSP braucht die pak-Dateien von RtCW 1.41 (pak0.pk3, mp_pak0.pk3 bis
mp_pak5.pk3, mp_bin.pk3 und die mp_pakmaps) in seinem Ordner main/. Sie
kommen aus deinem eigenen RtCW: aus einer auf 1.41 gepatchten Installation
oder der Version von Steam oder GOG. Entpack WolfOSP in einen eigenen Ordner
und kopier diese pk3-Dateien aus dem main/ von RtCW (Main/ unter Windows und
in den Dateien von Steam und GOG) in das main/ von WolfOSP. Kopier sie,
verschieb sie nicht: RtCW braucht sie auch. Entpack WolfOSP nicht in den
Ordner von RtCW: Es würde dort gleichnamige Dateien ersetzen, die des
originalen OSP und die von iortcw.

WolfOSP hat für Einstellungen, Downloads und Logs einen eigenen Home-Ordner.
So kann es neben RtCW oder iortcw liegen, ohne sich etwas mit ihnen zu
teilen:

    Linux     ~/.WolfOSP
    Windows   Documents\WolfOSP

Deine Einstellungen stehen dort in osp/wolfconfig_mp.cfg. Das Spiel legt die
Datei beim ersten Start an. Findet es eine ältere wolfconfig_mp.cfg,
übernimmt es deren Einstellungen: im Ordner, in dem du WolfOSP installiert
hast (osp/, sonst main/), oder unter Windows im RtCW-Ordner von Steam oder
GOG. Sonst bekommst du die Standardeinstellungen (3.). Von da an zählt nur
noch die Datei im Home-Ordner. Bearbeite sie nur, wenn das Spiel nicht
läuft: Es überschreibt sie mit deinen aktuellen Einstellungen.

Jeder Spielordner hat seine eigenen Einstellungen. Gehst du zum ersten Mal
auf einen Server, der einen anderen benutzt (das normale RtCW benutzt main),
werden deine aktuellen Einstellungen dorthin kopiert, außer dort liegt schon
eine wolfconfig_mp.cfg. Danach wirkt sich eine Änderung in einem Ordner
nicht mehr auf den anderen aus.

WolfOSP startet mit OSP (fs_game osp). Auf einem Server ohne Mod läuft das
normale RtCW, auf einem mit einem älteren OSP (0.9 oder neuer) dieses OSP
und auf einem mit einer anderen Mod diese Mod, wenn ihre Client-Module für
WolfOSP signiert sind (3.; sonst kommst du nicht auf den Server). Wenn du
den Server verlässt, kehrt es zu OSP zurück. Die Serverliste von OSP zeigt
nur OSP-Server: Auf andere kommst du mit /connect und der Adresse.

Linux: WolfOSP ist ein 32-Bit-Programm (weil die Module von OSP es sind),
deshalb braucht ein 64-Bit-System die 32-Bit-Bibliotheken. Unter Debian oder
Ubuntu zum Beispiel:

    sudo dpkg --add-architecture i386
    sudo apt update
    sudo apt install libc6:i386                      (für den Server)
    sudo apt install libsdl2-2.0-0:i386 libopenal1:i386 libgl1:i386 libstdc++6:i386
                                                     (dazu für das Spiel)
    sudo apt install libcurl4:i386                   (für Rundenstatistik,
                                                      5., Demos von
                                                      wolfosp.com, 3., und
                                                      die HTTP-Downloads des
                                                      Spiels; unter Ubuntu
                                                      24.04
                                                      libcurl4t64:i386)

Zum Aktualisieren eines früheren WolfOSP entpack dieses ganze Zip über den
alten Ordner (hast du WolfOSP in den Ordner von RtCW entpackt, wie es diese
README vor 1.0.5 sagte, kann es dort bleiben und wird genauso aktualisiert).
Beende vorher den Server und das Spiel, und starte sie danach neu. Spieler
behalten ihre Einstellungen, denn die liegen im Home-Ordner. Das Zip bringt
seine eigene osp/wolfosp-server.cfg, die Beispiel-Configs von OSP und die
Startskripte mit: Hast du sie geändert, sichere deine vorher oder leg deine
Configs in den Home-Ordner des Servers (4.), wo kein Zip sie ersetzt. Mit
1.0.5 sind die Einstellungen der Engine (sv_fps, Rates, Pings und Timeouts,
sv_pure, Downloads, die Cvar-Regeln) aus den Beispiel-Configs von OSP in die
osp/wolfosp-server.cfg umgezogen, manche mit neuen Werten. Eine eigene Kopie
einer dieser Dateien läuft anstelle der neuen: Nimm diese Einstellungen also
aus deinen Kopien der OSP-Configs heraus, und wenn du eine eigene
wolfosp-server.cfg hast, erstell sie aus einer Kopie der neuen noch einmal.

1.0.6 bringt OSP 0.9.8 mit, und die beiden gehören zusammen. Ein Server mit
OSP 0.9.8 läuft nur mit dem offiziellen WolfOSP 1.0.6 oder neuer und lässt
nur Spieler hinein, die es auch haben. Sag deinen Spielern also, dass sie
WolfOSP 1.0.6 von der Website installieren sollen: OSP und Maps kann ihnen
ein Server schicken, WolfOSP selbst nicht. Kommen sie mit einem älteren,
sagt es ihnen eine Meldung. Mit 1.0.6 können sie weiter auf Servern mit
einem älteren OSP spielen.

Hast du eine eigene wolfosp-server.cfg, setz darin sv_allowDownload 9, wie
es die neue tut: Dann bleiben Spieler auf dem Server und in ihrem Team,
während sie eine Map herunterladen (4.).

Ab 1.0.6 startet WolfOSP mit dem eigenen Soundsystem des Spiels, nicht mit
OpenAL. Hast du WolfOSP schon gespielt, bleibt es in deinen Einstellungen
bei OpenAL. Zum Umstellen gib /s_useOpenAL 0 und /snd_restart ein, oder
schalte OpenAL auf der Sound-Seite des Menüs aus. Mit dem HD-Sound-Pack gib
vorher /seta s_khz 44 ein.

Die Module von OSP 0.9.8 stecken in osp-bin14.pk3: Kopier sie auch auf deine
Download-Seite, wenn du eine hast (sv_dlURL). WolfOSP benutzt nur das
osp-bin der neuesten OSP-Version, ein älteres kann also liegen bleiben: Der
Server verlangt es nicht von seinen Spielern. Seine Konsole nennt es, wenn
eine Map startet; du kannst es löschen.

Was jetzt folgt, ist für alle, die von 1.0.4 oder älter kommen.

Ein Server, der Rundenstatistik sendet (5.), braucht noch einen Schritt:
Sein API-Schlüssel und seine Runden kommen in einen eigenen Ordner (5.6).

Ein Server auf einem anderen Port als 27960 oder mit einer net_ip, auch wenn
er der einzige ist, hat neue Namen für Logs, Banliste, gespeicherte
Einstellungen und Prozess-ID-Datei, mit dem Port darin ("Mehrere Server auf
einem Computer", 4.). Die Bans und Einstellungen übernimmt er von selbst;
ein Skript, das die alten Dateien liest, braucht die neuen Namen. Und
sv_banFile kann nicht mehr aus dem Spielordner hinausführen: Eine Banliste
außerhalb davon, die 1.0.4 las, aber nie schrieb, muss in den Spielordner
umziehen.

OpenAL, das Soundsystem, das mit s_useOpenAL 1 läuft, ist jetzt so laut wie
das andere. Hast du s_alGain erhöht, weil es zu leise war, stell es zurück:
/s_alGain 1.

Mit seinem Standard-Renderer hat 1.0 r_ext_compressed_textures ignoriert,
und in Einstellungen, die aus RtCW 1.41 stammen, ist es an. Haben dunkle
Wände oder die Menüs nach dem Aktualisieren schwache grüne und lila Flecken,
gib in der Konsole /r_ext_compressed_textures 0 ein (oder 2, siehe 3.), dann
/vid_restart.


3. Spielen
----------

Starte WolfOSP.x86 (Linux) oder WolfOSP.x86.exe (Windows). Die Einstellungen
für schnelle Server stehen in der README.md des Quellcodes: Auf einem Server
mit mehr als sv_fps 20 setz cl_maxpackets 125 und com_maxfps 125; Letzteres
wirkt erst, wenn du das Spiel neu startest, auch wenn du es mit /forcefps
von OSP setzt (neue Installationen haben beides von Anfang an, dazu snaps 40
und rate 90000).

Hat das Spiel keine ältere Config gefunden (2.), bekommst du die normale
Tastenbelegung von RtCW und dazu diese Tasten für OSP:

    F3  bereit (ready)       F7   Rangliste der Trefferquoten
    F5  nicht bereit              (+wtopshots)
        (not ready)          F8   deine Statistik zeigen und speichern
    F6  Waffenstatistik           (statsdump)
        (+wstats)            F9   Demo aufnehmen (autoRecord)
                             F10  Aufnahme beenden
                             F12  Screenshot mit Map und Uhrzeit im Namen

Ändern kannst du sie mit bind in der Konsole. Auch im Steuerungsmenü von OSP
stehen sie, außer bereit, nicht bereit und Aufnahme beenden.

WolfOSP hat kein centerview (bei RtCW auf der Taste Ende, END), das den
Blick mit einem Tastendruck waagerecht stellte: Der Befehl meldet nur, dass
er nicht verfügbar ist, egal, was ein Server erlaubt.

r_fullbright (die Welt ohne ihre Schatten) geht nur mit sv_cheats 1: bei
devmap und in Demos.

Eine neue Installation startet im Vollbild mit der Auflösung des Desktops
(r_mode -2, r_fullscreen 1); eine gespeicherte Config behält ihre eigene. Im
Menü unter Options, System stehen die anderen Auflösungen, bis 2560x1600
(mit der rechten Maustaste geht es in der Liste einen Schritt zurück), und
Automatic (Native), die des Desktops. In der Konsole ist das r_mode (26 ist
1920x1080, 18 ist 1280x720), dann vid_restart; für eine Auflösung, die nicht
in der Liste steht, r_mode -1 (Custom) mit r_customwidth und r_customheight.
Für ein Fenster setz außerdem r_fullscreen 0 und eine Auflösung, die kleiner
ist als die des Desktops. Die Qualitäts-Presets im Menü lassen die
Auflösung, wie sie ist, schalten aber das Vollbild ein. Im Vollbild bestimmt
r_displayRefresh die Bildwiederholrate (r_displayRefresh 120, dann
vid_restart; 0 ist die des Desktops), und die Konsole sagt, welche es
geworden ist.

Die Client-Module von OSP (cgame und ui) stecken in der Client-pk3 von OSP,
aus diesem Zip oder aus den Downloads eines Servers. WolfOSP führt sie nur
aus, wenn die pk3 eine gültige WolfOSP-Signatur für sie enthält oder wenn es
genau die einer Version sind, die es kennt: mp_bin.pk3 von RtCW 1.41,
osp-bin07.pk3 von OSP 0.9 und osp-bin08.pk3 von OSP 0.9.1 in der am
09.12.2026 neu gebauten Fassung. Ein Modul, das verändert wurde oder von
jemand anderem stammt, wird nicht ausgeführt. Auf einen Server, der noch das
erste OSP 0.9.1 hat, kommst du erst, wenn sein Admin das neu gebaute
installiert. Die Module werden bei jedem Laden geprüft und aus ihrer pk3
genommen: Eine cgame- oder ui-Datei, die lose in einem Spielordner liegt,
wird nicht geladen.

Auf einen Server, dessen cgame nicht vertrauenswürdig ist, kommst du nicht,
und das Spiel sagt, warum, zum Beispiel:
    "cgame_mp_x86.dll in osp/osp-bin14.pk3 has a WolfOSP signature that
    doesn't match it (it was changed after it was signed, or signed with
    another key), so WolfOSP does not run it: this server can't be
    joined"
    (die Signatur passt nicht: nach dem Signieren verändert oder mit einem
    anderen Schlüssel signiert)
    "... is not signed for WolfOSP (the pak has no wolfosp.sig), ..."
    (nicht für WolfOSP signiert)
Auf dem Server läuft dann ein OSP, das nicht die OSP-Version für WolfOSP
ist: Sag seinem Admin Bescheid. (Ist die ui von OSP nicht vertrauenswürdig,
siehst du die Menüs von RtCW selbst, aus main, damit die Meldung angezeigt
werden kann.) Auf einem Server mit sv_pure 0 und in Demos zählen deine
eigenen pk3-Dateien: Ist die erste, die ein cgame enthält, nicht
vertrauenswürdig, wird in den anderen pk3-Dateien des Spielordners nach
einer gesucht, die es ist.

Ein cgame oder eine ui als QVM (vm/cgame.mp.qvm, vm/ui.mp.qvm) wird nie
ausgeführt, weder lose noch in einer pk3. Hat die Mod eines Servers ihr
cgame in einer pk3 nur als QVM oder nur für ein anderes System (etwa eine
dll für Windows, aber nichts für Linux), kommst du nicht auf den Server,
außer eine andere pk3 dieses Spielordners enthält ein vertrauenswürdiges
cgame. Das Spiel sagt, warum, zum Beispiel:
    "vm/cgame.mp.qvm in <folder>/<file>.pk3 is a QVM, which WolfOSP does
    not run: this server can't be joined"
    (eine QVM, die WolfOSP nicht ausführt)
    "cgame_mp_x86.dll in <folder>/<file>.pk3 is for another system, and the
    pk3 has no cgame.mp.i386.so: this server can't be joined"
    (für ein anderes System; die Datei für deines fehlt in der pk3)
Eine solche ui wird übersprungen, und die nächste vertrauenswürdige kommt
dran: Hat eine Mod keine andere vertrauenswürdige ui, sind es die Menüs von
RtCW.

Das normale RtCW und seine Menüs kommen aus der main/mp_bin.pk3 von
RtCW 1.41. OSP braucht diese Datei nicht, deshalb startet WolfOSP auch ohne
sie. Dann kommst du aber auf keinen Server, der einen anderen Spielordner
als osp benutzt, außer du hast für diesen Ordner schon Menüs: Du landest
wieder im Menü von OSP, mit der Begründung:
    "This server's game folder is main, not osp: to join it you need
    RtCW 1.41's main/mp_bin.pk3, which is missing: copy it from RtCW
    1.41's main folder"
    (die Datei fehlt: kopier sie aus dem Ordner main deines RtCW)
Auch auf einen Pure-Server mit einer anderen Version von OSP, deren Dateien
du nicht hast, kommst du nicht, wenn automatische Downloads aus sind: Die
Meldung nennt die Dateien und sagt, wie du Downloads einschaltest. Mit
cl_allowDownload 1, dem Standard, werden sie heruntergeladen, wenn der
Server es erlaubt (sv_allowDownload 1 oder 9). Für Maps gilt dasselbe. In
Einstellungen, die aus RtCW 1.41 stammen, kann cl_allowDownload auf 0
stehen.

Ein Server mit einem älteren OSP (0.9 oder neuer) schickt dir seine
osp-bin-pk3 auf diesem Weg, in den Ordner osp/ des Home-Ordners. Sie wird
nur auf den Servern benutzt, die sie brauchen; überall sonst, auch im
Hauptmenü, die neueste. Eine pk3, die wie ein neueres osp-bin heißt, deren
Module WolfOSP aber nicht ausführt, gilt nicht als neueres OSP.

Die Packs mit schärferen Texturen und klareren Sounds sind eigene Downloads,
von https://download.wolfosp.com/packs/ (der Windows-Installer kann sie für
dich herunterladen, 2.). Leg die pk3 eines Packs in den Ordner main/ deines
Home-Ordners (~/.WolfOSP/main/ oder Documents\WolfOSP\main\), wo auch Maps
aus den Downloads eines Servers landen. Auf einem Server mit sv_pure 1
funktioniert es nur, wenn der Server es erlaubt (4.). Das Pack mit den
Texturen von RtCW selbst, mp_zhires_stock.pk3, wurde für 1.0.3 neu gebaut:
Ein Server mit 1.0.3 oder neuer erlaubt nur das neue, also lad es noch
einmal herunter, wenn du das ältere hast.

Die Textur-Packs brauchen Texturkompression, sonst kann das Spiel mehr
Speicher brauchen, als Windows ihm gibt (4 GB für ein 32-Bit-Programm
unter 64-Bit-Windows, 2 GB unter 32-Bit-Windows). Gib eine dieser Zeilen in
der Konsole ein, dann /vid_restart:

    /r_ext_compressed_textures 2    BC7: sieht aus wie ohne Kompression
    /r_ext_compressed_textures 1    S3TC: Dunkle, glatte Wände und Menüs
                                    bekommen schwache grüne und lila
                                    Flecken.

Im Menü (Options, System) ist das bei Compress Textures "Yes (high quality)"
und "Yes".

Die 2 braucht eine Grafikkarte von etwa 2010 oder neuer; eine ältere nimmt
stattdessen 1. Auf den meisten Karten von AMD und Intel unter Linux (mit den
Treibern von Mesa) braucht die 2 den Kompressor von WolfOSP
(r_textureEncoder 1, der Standard): Der von Mesa würde kleine Schrift
verwischen, deshalb nimmt das Spiel dort mit r_textureEncoder 0 die 1 (mit
dem Renderer rend2 musst du die 1 dann selbst setzen).

Mit den Textur-Packs laden Maps beim ersten Mal ein paar Sekunden länger:
WolfOSP hebt die komprimierten Texturen im Ordner texcache des Home-Ordners
auf (bis zu 2 GB, r_textureCacheMB) und holt sie beim nächsten Laden von
dort. /texcache_info sagt, wie voll er ist, /texcache_clear leert ihn (den
Ordner löschen geht auch), /r_textureCache 0 schaltet ihn ab.

Die Sounds des Sound-Packs haben 44 kHz, und das eigene Soundsystem des
Spiels, der Standard, spielt mit 22: Gib /s_khz 44 und /snd_restart ein,
sonst klingen die zusätzlichen Höhen des Packs falsch. OpenAL
(/s_useOpenAL 1 und /snd_restart) braucht das nicht.

Das Spiel hat drei Renderer: opengl1 (der Standard), rend2 und vulkan. Zum
Wechseln gibst du den Namen in der Konsole ein, zum Beispiel:

    /cl_renderer rend2
    /vid_restart

rend2 ist für neuere Grafikkarten gemacht und verlangt ihnen mehr ab. Damit
stellt /rend2_preset performance, balanced, quality oder ultra alles auf
einmal ein. /rend2_preset allein zeigt, was jedes davon setzt. quality und
ultra geben den Maps auch eine Sonne (oder einen Mond) mit Schatten, wenn
der Himmel der Map eine hat; ohne Preset geht das mit /r_forceSun 1,
/r_sunlightMode 2 und /vid_restart. Nur ultra, oder /r_terrainLit 1 und
/vid_restart, beleuchtet damit auch den Boden von Maps wie mp_beach und
mp_dam, was diesen Boden auf Nacht-Maps heller macht als die Wände. ultra
legt außerdem weiche Schatten in die Ecken, wo Wände auf Wände und Böden
treffen (/r_ssao 1 und /vid_restart). All das ist standardmäßig aus.

vulkan zeichnet das Spiel wie opengl1, aber über Vulkan 1.2 statt OpenGL,
und braucht eine Grafikkarte und einen Treiber mit Vulkan 1.2 (die meisten
Karten ab etwa 2016, mit einem aktuellen Treiber). Unter Linux braucht das
Spiel als 32-Bit-Programm auch die 32-Bit-Bibliotheken von Vulkan, unter
Debian oder Ubuntu zum Beispiel:

    sudo apt install libvulkan1:i386 mesa-vulkan-drivers:i386
                                         (für Karten von AMD und Intel; bei
                                          einer NVIDIA-Karte die
                                          32-Bit-Bibliotheken ihres
                                          Treibers)

Multisampling gibt es damit nicht (/r_ext_multisample bewirkt dort nichts),
und /r_swapInterval 2 oder mehr wartet genauso auf den Bildschirm wie 1.

Wenn Vulkan 1.2 nicht läuft, sagt die Konsole in Gelb, warum, und das Spiel
nimmt opengl1 und speichert das. Bricht das Spiel mit einem Fehler ab,
während Vulkan startet, nimmt es beim nächsten Start opengl1 (aber ein
cl_renderer auf der Kommandozeile oder in autoexec.cfg hat Vorrang). Stürzt
es dabei ab, antworte beim nächsten Start auf die Frage
'start with "safe" video settings' (mit sicheren Grafikeinstellungen
starten) mit "Ja" (Yes): Auch das stellt opengl1 ein.

Hast du mehr als eine Grafikkarte, wählst du mit /r_vkDevice eine aus, dann
/vid_restart: 0, der Standard, nimmt die beste; 1, 2, ... die erste, die
zweite, ... (die Konsole listet sie auf, wenn Vulkan startet).

Mit Vulkan brauchen die Textur-Packs keine Kompression, und sie bewirkt dort
nichts: Die Texturen liegen auf der Grafikkarte, nicht im Speicher des
Spiels. Alle Packs zusammen belegen auf mp_beach etwa 0,8 GB vom Speicher
der Karte; hat eine Karte weniger, sagt die Konsole das, und der Rest kommt
in langsameren Speicher.

/r_vkStats 1 schreibt jede Sekunde eine Zeile darüber, was die Frames kosten
(Framerate, Rechenzeit und Speicher der Karte; mit Cheats auch, was in der
Szene ist): nützlich, wenn du etwas zur Geschwindigkeit von vulkan meldest.

/r_wolffog 0 nimmt auf Maps wie mp_village und mp_assault den Nebel weg, in
allen drei Renderern, und /r_wolffog 1 bringt ihn zurück. Ein Server kann
den Nebel für alle verlangen (sv_cvar); /violations zeigt seine Regeln.

Demos ansehen

Starte eine Demo aus dem Menü (VIEW DEMOS), mit /demo und ihrem Namen oder
mit einem Klick auf wolfosp.com (unten). Ein Fenster zeigt die Tasten;
BACKSPACE blendet es aus und wieder ein. Die wichtigsten:

    P                Pause und weiter
    LINKS, RECHTS    10 Sekunden zurück, vor
    RUNTER, HOCH     1 Minute zurück, vor
    BILD AUF, AB     der vorige Kill, der nächste
    K                wessen Kills: die von allen oder die des Spielers, dem
                     du zusiehst
    ENDE             die Zeitleiste mit der Maus: Klick auf einen Moment
                     oder zieh
    MOUSE1, MOUSE2   der nächste Spieler, der vorige
    ENTER            frei umherfliegen und zurück (deine Taste für +activate)

In der Demo eines Spielers siehst du nur die Spieler, die ihm der Server
gezeigt hat; in der einer ganzen Runde, die ein Server aufgenommen hat, sind
alle. Die Tasten gelten nur, solange eine Demo läuft. Nach /cl_demoPlayer 0
laufen Demos ohne Pause und Sprünge.

Demos von wolfosp.com

Eine Demo auf https://www.wolfosp.com kannst du mit einem Klick in WolfOSP
abspielen: WolfOSP startet, lädt die Demo herunter und spielt sie ab. Läuft
es schon, wird die Demo dort abgespielt. Ein Match wird nicht unterbrochen:
WolfOSP sagt, dass die Demo startet, wenn du den Server verlassen hast. In
der Konsole geht das auch: /webdemo 123 spielt die Demo ab, deren Seite
?demo=123 in der Adresse hat.

Der Windows-Installer richtet das ein, außer du nimmst das Häkchen bei
"Play demos from wolfosp.com" weg, nur für deinen Windows-Benutzer, und der
Deinstaller entfernt es wieder. Mit dem Zip führ einmal
wolfosp-demo-links.cmd (Windows) oder ./wolfosp-demo-links.sh (Linux;
braucht xdg-utils) aus, und noch einmal, wenn du den Ordner verschoben hast.
Die .cmd fragt, ob sie es einrichten oder entfernen soll;
./wolfosp-demo-links.sh remove entfernt es. Dein Browser fragt, bevor er
WolfOSP öffnet, außer du erlaubst es ihm für wolfosp.com immer.

Die Demos liegen im Home-Ordner in osp/demos/wolfosp/, immer die letzten 20:
Eine, die du behalten willst, kopier nach osp/demos/. Du brauchst die Map,
auf der die Demo gespielt wurde; fehlt sie, sagt WolfOSP, welche es ist. Die
Website behält Demos 90 Tage. Unter Linux braucht WolfOSP dafür die
32-Bit-Version von libcurl (2.). Ein Link kann nur eine Demo von wolfosp.com
angeben, mit ihrer Nummer: Etwas anderes daraus wird nicht benutzt, und die
Demo wird nur von https://www.wolfosp.com geladen.


4. Einen Server betreiben
-------------------------

    ./wolfosp-server.sh                   (Linux)
    wolfosp-server.bat                    (Windows)

starten den Dedicated Server auf UDP-Port 27960, eingetragen beim
Masterserver (dedicated 2). Er läuft mit osp/wolfosp-server.cfg, und die
führt stopwatch-pub-server.cfg aus, eine Beispiel-Config von OSP. Argumente
gehen vor der Config an den Server, zum Beispiel
./wolfosp-server.sh +set net_port 27961.

Die Configs:

  - osp/wolfosp-server.cfg: die Einstellungen der Engine, bei jeder Art von
    Server gleich: Ticks, Snapshots und Bandbreite (sv_fps 40,
    sv_snapsMin 20, sv_minRate 25000, sv_maxRate 90000), die Download-Seite
    von WolfOSP (sv_dlURL), sv_pure, die Cvar-Regeln (sv_cvar), der Uploader
    für die Statistik (5.), dessen Ordner, Schlüsseldatei und Adresse
    gesetzt sein müssen, bevor die erste Map lädt, und die Demos, die der
    Server aufnimmt (siehe unten).
  - die Beispiel-Configs von OSP (osp/stopwatch-pub-server.cfg,
    osp/stopwatch-comp-server.cfg): Servername, Passwörter, Slots,
    Rundenstatistik an oder aus (sv_ospStats, 5.3), g_log, die Map-Rotation
    und die Einstellungen von OSP selbst (g_antilag 2 und die übrigen).
    Bearbeite die, die wolfosp-server.cfg ausführt, oder kopier sie und
    ändere die exec-Zeile. Die Einstellungen von OSP stehen in
    osp/Docs/osp-wolf-ServerSettings.txt, die der Engine (sv_fps,
    sv_snapsMin, sv_cvar und die übrigen) in der README.md des Quellcodes.

Eine Config, die du änderst, kommt in den Home-Ordner des Servers
(~/.WolfOSP/osp/ oder Documents\WolfOSP\osp\) oder neben die, die sie
ersetzt.

Lass es bei sv_pure 1 (so setzt es wolfosp-server.cfg): Dann benutzen die
Spieler die Client-Module von OSP aus den pk3-Dateien des Servers. Mit
sv_allowDownload 9 (steht auch dort) bekommen sie pk3-Dateien, die ihnen
fehlen, von der Download-Seite von WolfOSP (sv_dlURL in wolfosp-server.cfg)
oder vom Server, wenn die Seite sie nicht hat, und bleiben so lange auf dem
Server und in ihrem Team. Mit 1 verlassen sie ihn, solange die Seite eine
Datei schickt ("disconnected"), und kommen als Zuschauer zurück. Die Engine
schickt nur die pk3-Dateien, mit denen der Server läuft, und sonst nichts
aus seinen Ordnern (bei RtCW 1.41 konnten Spieler jede Datei herunterladen,
die der Server lesen konnte: CVE-2006-2082, in iortcw behoben).

Ein Pack mit Texturen oder Sounds funktioniert auf einem Pure-Server nur,
wenn der Server es erlaubt. Ein Dedicated Server braucht dafür nur die
Schlüsseldatei des Packs, NAME.pakkey, in seinem Ordner main/: eine kleine
Datei mit den Dateinamen und Prüfsummen des Packs (make-pakkey.py in
MP/misc/osp des Quellcodes macht sie aus der pk3). Sie erlaubt genau dieses
Pack und keine andere Version davon. Wer ein Spiel aus dem Menü heraus
hostet, braucht die pk3 selbst. Spieler ohne das Pack spielen wie bisher und
werden nicht aufgefordert, es herunterzuladen. Im main/ dieses Zips liegen
die Schlüsseldateien von fünf Packs:

    mp_zhires_stock.pakkey       die Texturen von RtCW, schärfer
    mp_zhires_hud.pakkey         HUD- und Menübilder von RtCW, schärfer
    mp_zhires_crosshairs.pakkey  die Fadenkreuze von RtCW, schärfer
    mp_zhires_custom.pakkey      die Texturen von 22 Custom-Maps, schärfer
    mp_zhdsound.pakkey           die Sounds von RtCW mit klareren Höhen.
                                 Jeder ist so lang und so laut wie vorher,
                                 aber Schritte und Nachladen heben sich
                                 etwas mehr von dumpfen Geräuschen ab.

Lösch eine Schlüsseldatei, wenn du ihr Pack auf deinem Server nicht erlauben
willst. Bei den Texturen für Custom-Maps muss die Schlüsseldatei im selben
main/ liegen wie die pk3-Dateien der Maps: Eine Map in osp/ hat Vorrang vor
allem in main/, auch vor den Packs, und das main/ des Home-Ordners hat
Vorrang vor dem installierten.

Der Server läuft standardmäßig mit sv_fps 40, und auch wolfosp-server.cfg
setzt 40: Für einen anderen Wert ändere diese Zeile (README.md, "Running a
server above sv_fps 20").

Mit OSP 0.9.8 können nur Spieler mit dem offiziellen WolfOSP 1.0.6 oder
neuer mitspielen, mit OSP 0.9.3 bis 0.9.7 alle mit WolfOSP: OSP weist andere
ab und sagt ihnen, wo es WolfOSP gibt. Mit einem älteren OSP oder dem
normalen RtCW können auch Spieler mit RtCW 1.41 und iortcw mitspielen.
iortcw 1.51 führt von sich aus keine Client-Module aus, die nicht auf seiner
eigenen Liste stehen. Darauf stehen die von OSP 0.83 und 0.9, aber nicht die
von 0.9.1, deshalb werden seine Spieler auf einem Server mit 0.9.1 gekickt
("Unpure client detected"); mit WolfOSP kann man dort spielen.

Ein Linux-Server läuft gut in screen oder tmux oder als systemd-Dienst
(unter dem Benutzer, dem die Spieldateien gehören, nie als root):

    [Unit]
    Description=WolfOSP server
    After=network-online.target
    Wants=network-online.target

    [Service]
    User=wolf
    WorkingDirectory=/home/wolf/wolfosp
    ExecStart=/home/wolf/wolfosp/wolfosp-server.sh
    Restart=on-failure
    SuccessExitStatus=1

    [Install]
    WantedBy=multi-user.target

(Beendet man den Server mit systemctl stop oder kill, ist sein Exit-Code 1;
nach einem Absturz oder Fehler ist er 2 oder 3, und systemd startet ihn
neu.)

Vom Server aufgenommene Demos

Der Server kann jede Runde von selbst aufnehmen. Beide Arten sind
standardmäßig aus und haben eine Zeile in osp/wolfosp-server.cfg:

    sv_autoRecordMatch 1     die ganze Runde in einer Demo, mit allen
                             Spielern
    sv_autoRecordDemo 1      eine Demo von jedem Spieler, so wie er die
                             Runde gesehen hat

svrecord und svstoprecord (mit einem Spieler, einer Client-Nummer oder all)
starten und beenden die zweite Art jederzeit. Im Chat erfahren die Spieler,
was aufgenommen wird. Der Voice-Chat ist nirgends dabei, Team-Chat und
private Nachrichten auch nicht (mit sv_demoTeamChat 1 enthält die Demo eines
Spielers, was er davon bekommen hat).

Die Dateien liegen im Home-Ordner des Servers, in einem Ordner für seinen
Port, bei OSP in osp/svdemos/27960/; zum Abspielen kopier eine in den Ordner
osp/demos/ des Spiels. Sie werden nach 7 Tagen gelöscht (sv_demoKeepDays).
Erreicht der Ordner 5 GB (sv_demoMaxMB), werden die jeweils ältesten
gelöscht. Eine Runde von 10 Minuten mit 12 Spielern braucht etwa 4 MB als
Ganzes und 60 MB für die Demos aller Spieler. Der Server kann sie an eine
Statistik-Seite schicken, die Demos annimmt (5.3). Alles Weitere steht in
der README.md des Quellcodes.

Mehrere Server auf einem Computer

Sie können aus demselben Ordner laufen. Starte jeden mit einem eigenen
net_port oder, auf einem Computer mit mehreren Adressen, mit einer eigenen
net_ip. Jeder hat seine eigenen Dateien, mit seinem Port im Namen. Bei einem
Server auf Port 27961 sind das, im Home-Ordner des Servers (~/.WolfOSP oder
Documents\WolfOSP):

    osp/wolfconfig_server_27961.cfg    gespeicherte Einstellungen: was die
                                       Engine behält (sv_hostname und
                                       andere) oder mit seta gesetzt wurde,
                                       und die Bans von RtCW (addip)
    osp/serverbans_27961.dat           Bans (banaddr); steht in sv_banFile
                                       ein anderer Name, dann die Datei mit
                                       genau diesem Namen
    osp/osp_stopwatch_pub_27961.log    das Log von OSP: der Name aus g_log
                                       und der Port
    osp/rtcwconsole_27961.log          das Konsolen-Log (logfile 1 oder 2)
    osp/WolfOSP_server_27961.pid       seine Prozess-ID, solange er läuft
    osp/svdemos/27961/                 die Demos, die er aufnimmt
    ospstats/27961/                    seine Rundenstatistik und sein
                                       API-Schlüssel (5.6)

Mit einer net_ip und immer, wenn er nur IPv6 benutzt (net_enabled 2 auf der
Kommandozeile), steht auch die Adresse im Namen:
serverbans_203.0.113.5_27960.dat. Sonst hat der Server auf Port 27960 die
Namen ohne Port (serverbans.dat), außer bei den beiden Ordnern.

Bis 1.0.4 hatten alle Server eines Ordners die alten Namen und überschrieben
sich so gegenseitig Bans und Einstellungen. Startet ein Server auf einem
anderen Port zum ersten Mal, übernimmt er die Bans und gespeicherten
Einstellungen aus den alten Dateien und meldet das. Diese Dateien lässt er,
wie sie sind, und schreibt von da an nur noch in seine eigenen. (Ohne eigene
Datei oder mit einer leeren macht er das wieder: Um seine Bans zu löschen,
nimm flushbans, lösch nicht die Datei.) Seine Logs fangen unter den neuen
Namen von vorn an: Pass Programme an, die sie lesen.

Die Server führen aber weiter dieselben Configs aus, und die setzen den
Namen, die Passwörter und Ähnliches, nachdem es die Kommandozeile getan hat.
Gib also dem zweiten eigene Kopien, hier im Ordner von WolfOSP unter Linux
(unter Windows kopier wolfosp-server.bat und die Configs genauso):

    mkdir -p ~/.WolfOSP/osp
    cp wolfosp-server.sh wolfosp-server2.sh
    cp osp/wolfosp-server.cfg ~/.WolfOSP/osp/wolfosp-server2.cfg
    cp osp/stopwatch-pub-server.cfg ~/.WolfOSP/osp/my-server2.cfg
    sed -i 's/27960/27961/; s/server.cfg$/server2.cfg/' wolfosp-server2.sh
    cd ~/.WolfOSP/osp
    sed -i 's/^exec .*/exec my-server2.cfg/' wolfosp-server2.cfg

Die beiden Zeilen mit sed tragen den Port und die Config in das Skript ein
und my-server2.cfg in die letzte Zeile dieser Config. Setz den Namen und die
Passwörter des zweiten Servers in my-server2.cfg und starte ihn mit
wolfosp-server2.sh.

Gut zu wissen:

  - Ist der Port belegt, nimmt der Server den nächsten freien und meldet das
    in Gelb. Dann teilt er sich Bans, gespeicherte Einstellungen und das
    Konsolen-Log mit jedem Server hier, der denselben Port verlangt: Gib
    jedem einen eigenen net_port.
  - Server in Containern mit demselben Home-Ordner und demselben Port teilen
    sich alle diese Dateien: Gib jedem einen eigenen Home-Ordner oder einen
    eigenen Port.
  - Willst du eine gemeinsame Banliste, gib sv_banFile auf jedem Server
    denselben anderen Namen (eine Datei im Spielordner, ohne ..). Ein Server
    liest die Datei beim Start und bei rehashbans und schreibt bei jeder
    Änderung seine ganze Liste: Ändere sie also nur auf einem Server und
    führ dann auf den anderen rehashbans aus.
  - Im Spiel fragt die Liste der Server im lokalen Netzwerk nur die Ports
    27960 bis 27963 ab, und einen Server mit einer net_ip erreicht die
    Anfrage vielleicht nicht. Auf solche Server kommen Spieler mit /connect
    oder über die Internet-Liste.
  - Server wissen nichts von den Runden der anderen: Der eine sendet
    vielleicht Demos an eine Statistik-Seite, während auf dem anderen eine
    Runde läuft, jeder mit bis zu sv_ospStatsDemoSpeed.


5. Rundenstatistik für die Statistik-Seite von rtcwPro
------------------------------------------------------

Der Server kann die Statistik jeder OSP-Runde an die Statistik-Seite von
rtcwPro senden, als Statistikdatei im Format von rtcwPro und mit jedem
Spieler unter seiner OSP-ID (5.5). Das ist im Server eingebaut: Du brauchst
kein anderes Programm dafür.

Er liest die Log-Zeilen von OSP, während das Spiel sie schreibt, und nicht
die Log-Datei. Wird das Log rotiert oder ersetzt, während der Server läuft,
geht also nichts verloren. Der Server wartet nie auf die Statistik-Seite:
Die Dateien werden im Hintergrund gesendet, sobald Runden enden, höchstens
eine pro Sekunde.

5.1 Was gesendet wird

Für jede Runde, die zu Ende gespielt wurde (kein Warmup und keine Runde, die
ein Mapwechsel oder Neustart abgebrochen hat): Name, Adresse und Land des
Servers, die Map, die Zeiten der Runde und der Sieger; für jeden Spieler mit
einer Spieler-ID (5.5) Kills, Tode, Schaden, Trefferquote, Revives,
Objectives und die übrige Statistik von OSP, auch pro Waffe; und die
Ereignisse der Runde (Kills, Revives, Dynamit, Objectives, Spieler, die
gehen). Bei Stopwatch enthält die Datei der zweiten Runde beide Runden, wie
auf rtcwPro-Servern; eine zweite Runde wird nur gesendet, wenn der Server
auch ihre erste gesehen hat (schalte also sv_ospStats und g_log während
eines Stopwatch-Matches nicht aus).

Manches, was rtcwPro-Server senden, zeichnet OSP nicht auf, deshalb fehlt
es: wo Spieler standen und wohin sie sahen, als sie getötet wurden,
Klassenwechsel, Flaggen und Dokumente, Kills durch Gift.

5.2 Was du brauchst

  - Einen API-Schlüssel für die Statistik-Seite von rtcwPro. Frag die
    Betreuer von rtcwPro: Die Runden kommen in ihre Datenbank, also
    entscheiden sie. Nenn ihnen den genauen Servernamen, den du benutzen
    wirst (sv_ospStatsServerName), und bitte sie, den Server einzutragen:
    Die Seite führt Server nach ihrem Namen. Jeder Server braucht einen
    eigenen Schlüssel, auch wenn mehrere auf einem Computer laufen. Ohne
    Schlüssel werden die Runden gespeichert und warten im Datenordner des
    Servers (5.6).
  - Linux: die 32-Bit-Version von libcurl (2.). Fehlt sie, meldet der Server
    das und behält seine Runden, bis er sie senden kann. Windows: nichts
    (sie ist eingebaut).
  - sv_pure 1, damit die Spieler den OSP-Client vom Server benutzen: Dieser
    Client gibt ihnen eine Spieler-ID. (Auch das Log von OSP, g_log, wird
    gebraucht: Die Beispiel-Configs von OSP setzen es, und ohne Namen nennt
    der Server es osp_stats.log.)

5.3 Einstellungen

sv_ospStats schaltet die Rundenstatistik ein (1) und aus (0). Die
Comp-Beispiel-Config von OSP setzt es auf 1, die Pub-Config auf 0. Die
letzte Zeile von wolfosp-server.cfg führt eine der beiden aus, und was dort
steht, gilt: Setz es also in dieser OSP-Config, nicht in wolfosp-server.cfg.
Für einen Match-Server nimm stopwatch-comp-server.cfg; für einen
öffentlichen Server mit API-Schlüssel (5.4) setz 1 in
stopwatch-pub-server.cfg. Die Comp- und Pub-Einstellungen von OSP
lassen es in Ruhe, eine Abstimmung oder ein Referee ändert es also nicht
(die von OSP 0.9.6 setzen es bei Stopwatch: comp 1, pub 0).

Schaltest du es während eines Matches ein, speichert es die Runden ab dem
nächsten Match; schaltest du es während einer Runde aus, verwirft es die
Statistik dieser Runde.

Die übrigen Einstellungen stehen auskommentiert in osp/wolfosp-server.cfg.
Setz sie dort, bevor die erste Map lädt:

    sv_ospStats              1, um Runden zu speichern und zu senden
                             (Standard 0; in der Beispiel-Config von OSP,
                             siehe oben)
    sv_ospStatsServerName    der Name des Servers auf der Seite; lass ihn
                             immer gleich ("" nimmt sv_hostname)
    sv_ospStatsServerIp      ip:port, mit dem sich Spieler verbinden
                             (optional)
    sv_ospStatsCountry       Ländercode aus zwei Buchstaben (optional)
    sv_ospStatsGametypes     Spielmodi, die gesendet werden (Standard
                             "5,6,7": 5 Objective, 6 Stopwatch,
                             7 Checkpoint)
    sv_ospStatsMinPlayers    so viele Spieler mit ID braucht eine Runde
                             mindestens, um gesendet zu werden (Standard 6;
                             die Seite behält keine Runde mit weniger als 5)
    sv_ospStatsMinRoundSecs  kürzere Runden werden nicht gesendet
                             (Standard 60)
    sv_ospStatsDir           der Ordner, in dem der Datenordner des Servers
                             liegt (5.6; Standard "ospstats", im
                             Home-Ordner: ~/.WolfOSP/ospstats oder
                             Documents\WolfOSP\ospstats); ein vollständiger
                             Pfad oder ein Pfad im Home-Ordner
    sv_ospStatsKeyFile       die Datei mit dem API-Schlüssel (Standard
                             "api_key.txt", im Datenordner des Servers); ein
                             vollständiger Pfad oder ein Pfad darin
    sv_ospStatsSend          0, um Runden zu speichern, aber keine zu senden
                             (sie warten in outbox und gehen raus, sobald es
                             1 ist, ohne ihre Demos)
    sv_ospStatsRetryMinutes  wie lange gewartet wird, wenn die Seite eine
                             Datei nicht angenommen hat (Standard 10)
    sv_ospStatsKeepSentDays  wie lange Kopien gesendeter Runden bleiben
                             (Standard 30; bei 0 für immer)
    sv_ospStatsTimeout       wie viele Sekunden eine Anfrage dauern darf
                             (Standard 30); bei einer Demo, wie lange das
                             Senden stillstehen darf (mindestens 120: Die
                             Seite prüft sie, bevor sie antwortet)
    sv_ospStatsSendMatchDemo
                             1, um auch die Demo der ganzen Runde zu senden
                             (4.; Standard 0), an eine Seite, die Demos
                             annimmt: Die von rtcwPro tut es nicht. Eine
                             Demo über 64 MB wird nicht gesendet, egal
                             welcher Art: Die eines Spielers ist nach etwa
                             45 Minuten mit 12 Spielern bei sv_fps 125 so
                             groß, die der Runde nach mehr als zwei Stunden.
                             Nur Match-Server (3 oder 6 pro Team) dürfen
                             Demos an wolfosp.com senden: Mit dem Schlüssel
                             eines öffentlichen Servers wird keine gesendet
    sv_ospStatsSendPlayerDemos
                             1, um die Demos der Spieler zu senden
                             (Standard 0)
    sv_ospStatsDemoSpeed     so viel nimmt sich das Senden von Demos
                             höchstens, in KB pro Sekunde (Standard 500;
                             0: keine Grenze)
    sv_ospStatsUrl           die Adresse der Seite, schon eingetragen. Setz
                             sie nur zum Testen oder für eine andere Seite,
                             in Anführungszeichen: https://, oder http://
                             nur zu diesem Computer

Der Server liest sie bei jedem Map-Start, eine Änderung gilt also ab der
nächsten Map oder dem nächsten map_restart. sv_ospStatsDir,
sv_ospStatsKeyFile und sv_ospStatsUrl stehen fest, sobald der Server seine
erste Map lädt, damit niemand, der später Cvars ändert (etwa per rcon), den
Schlüssel anderswohin schicken kann: Ändere sie in der Config und starte den
Server neu. Setz sie mit set, nicht mit seta: Eine mit seta gesetzte bleibt
in den gespeicherten Einstellungen des Servers (wolfconfig_server.cfg oder,
auf Port 27961, wolfconfig_server_27961.cfg) und würde bei jedem Start
benutzt, egal, wer sie gesetzt hat. Deshalb speichert der Server dann keine
Runden, bis ihre seta-Zeile aus dieser Datei entfernt ist. Eine ungültige
Einstellung meldet die Konsole, und Runden werden dann nicht gespeichert,
bis sie berichtigt ist.

5.4 Der API-Schlüssel

Schreib den Schlüssel, und sonst nichts, in die Schlüsseldatei: api_key.txt
im Datenordner des Servers (5.6), also ~/.WolfOSP/ospstats/27960/api_key.txt
oder Documents\WolfOSP\ospstats\27960\api_key.txt bei einem Server auf
Port 27960 (leg den Ordner an, wenn der Server es noch nicht getan hat). Der
Schlüssel steht nie in einer Cvar, rcon und das Spiel können ihn also nicht
lesen, und der Server gibt ihn nie aus (enthält eine Antwort der Seite den
Schlüssel, steht dort stattdessen ***). Die Datei wird jedes Mal gelesen,
wenn eine Datei gesendet wird: Ein neuer Schlüssel gilt ohne Neustart. Sorg
unter Linux dafür, dass nur der Benutzer des Servers die Datei lesen kann:

    chmod 600 ~/.WolfOSP/ospstats/27960/api_key.txt

Leg den Datenordner oder die Schlüsseldatei nicht in einen Spielordner
(main, osp oder den einer anderen Mod). Spieler können sie von WolfOSP nicht
herunterladen (4.), aber der Konsolenbefehl exec (auch per rcon) kann dort
eine Datei lesen, und ein Spielordner wird gern kopiert, weitergegeben oder
von einem Webserver für schnelle Downloads angeboten (sv_dlURL). Deshalb
sendet der Server keine Runde, solange die Schlüsseldatei in einem
Spielordner liegt (er meldet das; verschieb die Datei und starte den Server
neu), und er warnt, wenn der Datenordner in einem liegt. Er verweigert auch
ein game_restart in einen Ordner, der eins von beiden enthält, sein eigenes
oder das eines anderen Servers (wie es "game_restart ospstats" mit den
Standardwerten täte), oder in dem kein Spiel ist: keine pk3 und kein
Spielmodul. Auch der Ordner einer anderen Mod sollte keinen Schlüssel
enthalten.

5.5 Spieler-IDs

Die Seite führt die Statistik jedes Spielers unter einer Spieler-ID: seiner
OSP-ID. Der Client von OSP (ab 0.9.3) erzeugt einen zufälligen Schlüssel,
wenn er zum ersten Mal eine Map lädt, und hebt ihn in osp/ospkey.dat auf;
der Server schreibt nur einen Hash davon ins Log (die öffentliche ID,
32 Hex-Ziffern, die mit 05900590 anfangen), und genau der wird gesendet.

Die cl_guid wird nicht benutzt: WolfOSP bildet sie aus dem CD-Key (wie
PunkBuster), Spieler mit demselben Key senden also dieselbe, und ihre Runden
würden sich unter einer ID addieren. OSP-Runden kommen deshalb nicht zu den
Runden dazu, die ein Spieler auf der Seite unter seiner cl_guid hat (von
rtcwPro-Servern).

Grenzen: Wer seine Dateien oder seinen Client ändert, kann IDs fälschen (für
Statistik taugen sie, für Bans nicht); wer osp/ospkey.dat löscht oder auf
einen anderen Computer wechselt, bekommt eine neue OSP-ID, und wer einen
osp-Ordner hat, in den nicht geschrieben werden kann, bekommt bei jedem
Start des Spiels eine neue; zwei Spieler mit derselben OSP-ID zur selben
Zeit werden in dieser Runde beide weggelassen; Spieler ohne OSP-ID (alte
OSP-Clients, Bots) kommen nicht in die Datei. OSP zählt die Werte eines
Spielers über Runden hinweg zusammen, wenn es sie dazwischen nicht
zurücksetzt; der Server zieht ab, was der Spieler am Ende der Runde davor
hatte. Steckt in den Werten auch eine Runde, die der Server nicht gesehen
hat, lässt er den Spieler weg.

5.6 Der Datenordner

Jeder Server hat in sv_ospStatsDir seinen eigenen Datenordner, benannt nach
seinem Port: ospstats/27960. Hat ein Server eine eigene Adresse (net_ip),
steht auch die im Namen: ospstats/203.0.113.5_27960. ospstats_check sagt,
welcher es ist, und bei eingeschalteter Rundenstatistik auch die Konsole,
wenn die erste Map lädt. (Benutzt der Server nur IPv6, net_enabled 2, steht
die Adresse immer darin, mit - für jeden Doppelpunkt: ospstats/0--_27960,
wenn keine bestimmte eingestellt ist.) Darin sind:

    api_key.txt    der API-Schlüssel (5.4)
    outbox/        Runden, die aufs Senden warten, und aussortierte Dateien
                   (siehe unten)
    sent/          gesendete Runden, ab dem Senden so lange aufgehoben, wie
                   sv_ospStatsKeepSentDays sagt
    state.json     wann wieder gesendet wird, wenn die Seite um Warten
                   gebeten oder nicht geantwortet hat, und wie oft eine
                   Datei eine Antwort bekam, die nicht von der Seite kam
                   (siehe unten)
    demos/         für eine Seite, die Demos annimmt: welche noch gesendet
                   werden müssen
    ospstats.lock  die Sperre des Servers, der aus dem Ordner sendet
    replay/        die Dateien von ospstats_replay (5.7), nie gesendet

Wenn die Seite nicht antwortet, mit einem Fehler antwortet, der nicht an der
Datei liegt (ein Serverfehler, HTTP 5xx; der Schlüssel abgelehnt, HTTP 403;
eine falsche Adresse; eine Weiterleitung), oder sagt, dass sie die Datei
nicht speichern konnte ("FAILED ..."), wird sv_ospStatsRetryMinutes lang
nichts gesendet; antwortet sie "too many requests" (zu viele Anfragen,
HTTP 429), dann so lange nichts, wie sie verlangt (30 s bis eine Stunde).
Ein Fehler, der an der Datei selbst liegt (HTTP 400, 413, 422), hält nur
diese Datei zurück, sv_ospStatsRetryMinutes lang; eine, die für die Seite zu
groß ist (HTTP 413), wird aussortiert (siehe unten), wenn sie mit mehr als
1 MiB gesendet wurde (das ist die Grenze der Seite; hat ein Proxy eine
niedrigere, liegt das nicht an der Datei, deshalb wird eine kleinere nur
zurückgehalten). Eine Datei, die sich gerade nicht öffnen lässt (weil ein
anderes Programm sie offen hat), wird genauso lange zurückgehalten.
Runden, die inzwischen enden, warten in outbox/. Die Wartezeiten und wie
viele Antworten zu jeder Datei nicht von der Seite kamen, stehen in
state.json und gelten so auch nach einem Neustart (keine Wartezeit länger
als eine Stunde, oder als sv_ospStatsRetryMinutes, wenn das länger ist, für
den Fall, dass die Uhr beim Beginn der Wartezeit falsch ging).

Aussortierte Dateien, in outbox/, werden nicht noch einmal gesendet:

    NAME.rejected  die Seite hat die Datei als fehlerhaft beiseitegelegt
                   ("UPLOADED intake_dlq/...")
    NAME.toolarge  zu groß für die Seite (HTTP 413) und mit mehr als 1 MiB
                   gesendet
    NAME.bad       nicht die Statistik einer Runde, oder beschädigt
    NAME.unknown   drei Antworten, die nicht von der Seite kamen (sondern
                   von einem Proxy oder der Anmeldeseite eines Netzwerks,
                   oder die Adresse ist falsch): Die Seite hat die Datei
                   vielleicht gespeichert, und bei jedem weiteren Senden
                   würde sie noch einmal gespeichert

Um eine noch einmal zu senden, benenn sie wieder in NAME um (mit .json am
Ende).

Bei mehreren Servern auf einem Computer (4.) hat jeder seinen Ordner, mit
seinem eigenen Schlüssel darin, und sendet seine eigenen Runden:

    ./wolfosp-server.sh +set net_port 27960      ospstats/27960/api_key.txt
    ./wolfosp-server.sh +set net_port 27961      ospstats/27961/api_key.txt

Auf einem Computer mit zwei Adressen können zwei Server denselben Port
haben, jeder mit einer eigenen net_ip:

    ./wolfosp-server.sh +set net_ip 203.0.113.5
                                     ospstats/203.0.113.5_27960/api_key.txt
    ./wolfosp-server.sh +set net_ip 203.0.113.6
                                     ospstats/203.0.113.6_27960/api_key.txt

Auch die übrigen Einstellungen hat jeder Server für sich, etwa die Seite
(sv_ospStatsUrl) und wie schnell Demos dorthin gehen (sv_ospStatsDemoSpeed):
Zwei Server, die gleichzeitig senden, nehmen sich doppelt so viel.

Bis 1.0.4 lag alles direkt in ospstats (sv_ospStatsDir), für alle Server.
Der Server nimmt nichts von dort, denn er kann nicht wissen, wem es gehört,
und sagt in der Konsole, was er gefunden hat: Ein Schlüssel dort wird nicht
benutzt, und Runden, die dort warten, werden nicht gesendet. Seine neuen
Runden warten in seinem eigenen Ordner, bis der einen Schlüssel hat. Führ
also nach dem Aktualisieren, während der Server aus ist, das hier aus (27960
ist sein Port oder seine Adresse und sein Port, wie oben):

    cd ~/.WolfOSP/ospstats
    mkdir -p 27960/outbox 27960/sent
    mv api_key.txt state.json 27960/
    mv outbox/* 27960/outbox/
    mv sent/* 27960/sent/

(mv meldet, wenn es eine Datei nicht gibt: Das ist in Ordnung.) Die
wartenden Runden gehen dann einmal an die Seite. Haben mehrere Server den
Ordner benutzt, geht alles an den, dem der Schlüssel gehört, denn auch die
Seite hat ihre Runden mit diesem Schlüssel bekommen; jeder der anderen
braucht einen eigenen Schlüssel (5.2).

Dasselbe gilt, wenn ein Server einen anderen Port oder eine andere Adresse
bekommt: Was im alten Ordner liegt, bleibt dort und wird nicht gesendet, bis
ein Server wieder diesen Port hat. Benenn den Ordner um, während der Server
aus ist, ospstats/27960 in ospstats/27970. Gibt es schon ein ospstats/27970,
weil der Server auf diesem Port gelaufen ist, verschieb stattdessen die
Dateien dorthin: api_key.txt und state.json, und die aus outbox, sent und
demos in die gleichnamigen Ordner darin.

Eine state.json, die sich nicht lesen lässt, wird als state.json.damaged
beiseitegelegt und neu angefangen (die Wartezeiten): Ein Server soll nicht
wegen seiner Buchführung aufhören, Runden zu speichern. Das Spiel wartet nie
auf die Festplatte: Die Statistikdatei einer Runde wird gleich nach dem
Speichern fest auf die Platte geschrieben, state.json erst, wenn das System
dazu kommt. Stürzt der Computer ab, kann state.json also beschädigt sein
oder fehlen.

5.7 Befehle

    ospstats_check
        Was der Server mit seinen Runden macht: der Datenordner und ob
        dieser Server aus ihm sendet, die Seite, ob ein Schlüssel da ist
        (nur seine Länge), die Einstellungen, libcurl und wie viele Dateien
        warten (und bis wann) oder aussortiert wurden.

    ospstats_replay <Log-Datei>
        Liest ein fertiges Log im Ordner osp so, wie der Server es getan
        hätte, und speichert seine Runden in replay/outbox im Datenordner;
        gesendet werden sie nie. So siehst du, was ein Log ergeben würde
        oder was die Konsole zu seinen Runden sagt. Mit dem Namen aus g_log
        liest es das Log dieses Servers, das mit dem Port im Namen (4.). An
        den Dateien des Servers selbst ändert es nichts.

Die Konsole sagt für jede Runde, ob sie gespeichert wurde (und mit wie
vielen Spielern) oder warum nicht, und für jede Datei, ob sie gesendet
wurde.

5.8 Wenn etwas nicht klappt

"no API key in ...: rounds are kept in ... and not sent"
    (Kein API-Schlüssel: Die Runden bleiben liegen.) Schreib den Schlüssel
    in diese Datei (5.4). Sobald er da ist, werden sie gesendet.

"the stats site refused the API key (HTTP 403)"
    (Die Seite hat den API-Schlüssel abgelehnt.) Er ist falsch oder wurde
    zurückgezogen. Berichtige die Datei; die wartenden Runden werden
    gesendet, wenn die Wartezeit um ist (höchstens sv_ospStatsRetryMinutes).

"libcurl.so.4 cannot be loaded: install libcurl (the 32-bit one, ...)"
    (libcurl lässt sich nicht laden.) Linux: Installier die 32-Bit-Version
    von libcurl (2.) und starte dann den Server neu.

"could not reach ... (SSL certificate problem ...)"
    (Die Seite ist nicht erreichbar, Problem mit dem Zertifikat.) Die
    Zertifikate des Computers fehlen oder sind veraltet (Linux: das Paket
    ca-certificates), oder etwas zwischen dem Server und der Seite antwortet
    an ihrer Stelle. Windows: Der Server muss vielleicht die Sperrlisten der
    Zertifizierungsstellen erreichen können (ausgehendes HTTP, Port 80).

"the API key and 3 round(s) waiting to be sent in ... are not used ..."
    (Der API-Schlüssel und wartende Runden werden nicht benutzt.) Sie sind
    aus der Zeit vor 1.0.5. Verschieb sie in den Ordner des Servers (5.6).

"this server asked for port 27960 and got 27961 ..."
    (Der Server hat einen anderen Port bekommen als verlangt.) Ein anderes
    Programm hatte den Port. Die Rundenstatistik richtet sich nach dem Port,
    den der Server hat, also gib ihm auf der Kommandozeile mit +set net_port
    einen freien (4.). Runden, die er inzwischen gespeichert hat, warten in
    ospstats/27961 (5.6).

"the server has another address or port now ..."
    (Der Server hat jetzt eine andere Adresse oder einen anderen Port.) Das
    Netzwerk wurde mit einem anderen net_port oder einer anderen net_ip neu
    gestartet. Die Rundenstatistik bleibt in dem Ordner, in dem sie war, bis
    der Server neu startet (5.6).

"another server sends from the data folder ..."
    (Ein anderer Server sendet aus dem Datenordner.) Er hält die Sperre des
    Ordners (5.6): Er hat denselben Ordner und denselben Port, läuft also
    zum Beispiel in einem eigenen Container. Dieser Server hier speichert
    seine Runden dort und überlässt das Senden dem anderen, mit dessen
    Schlüssel. Gib jedem Server einen anderen Port oder einen anderen
    Ordner.

"... not sent: N players with a player id (sv_ospStatsMinPlayers ...)"
    (Nicht gesendet.) Zu wenige Spieler mit einer ID. Setz
    sv_ospStatsMinPlayers nur herunter, wenn die Seite solche Runden behält
    (die von rtcwPro tut es unter 5 nicht).

"N player(s) without a player id left out"
    (Spieler ohne Spieler-ID weggelassen.) Bots oder Spieler mit einem
    OSP-Client vor 0.9.3, der keinen OSP-Schlüssel sendet: Mit sv_pure 1
    brauchen Spieler den OSP-Client des Servers.

"... the second round of a stopwatch match whose first round was not seen"
(oder "... wasn't sent")
    (Die zweite Runde eines Stopwatch-Matches, deren erste fehlt.) Der
    Server ist während des Matches gestartet, sv_ospStats wurde
    währenddessen eingeschaltet, oder die erste Runde wurde nicht
    gespeichert (siehe ihre Zeile davor). In der Datei der zweiten Runde
    wären beide Runden, deshalb wird sie nicht allein gesendet.

"N player(s) left out: their OSP stats also hold a round not seen ..."
    (Spieler weggelassen: In ihrer Statistik steckt auch eine Runde, die der
    Server nicht gesehen hat.) Siehe 5.5.

"... put the file aside as malformed ..."
    (Datei als fehlerhaft beiseitegelegt.) Die Seite konnte die Datei nicht
    lesen (5.6). Bitte melde das, mit der Datei, auf
    https://github.com/IlJuniorlI/WolfOSP/issues.

"no round stats on this map: g_log (OSP's log file) is not set"
    (Keine Rundenstatistik auf dieser Map.) sv_ospStats wurde eingeschaltet,
    als die Map startete (die Comp-Einstellungen von OSP 0.9.6 tun das), zu
    spät für ihr Log. Der nächste Map-Start gibt g_log einen Namen. Setz
    g_log in der Config, um die Statistik ab der ersten Map zu bekommen.

"a new sv_ospStats... takes effect when the server starts again"
    (Gilt erst, wenn der Server neu startet.) Siehe 5.3.


6. Kompilieren
--------------

Siehe README.md und HOWTO-Build.txt im Quellcode: make baut für Linux i386,
./cross-make-mingw.sh für win32 (unter Linux, mit MinGW). Die Client-pk3 von
OSP wird mit MP/misc/osp/wolfosp-sign.py für WolfOSP signiert, mit dem
Signaturschlüssel von WolfOSP, den nur die Betreuer von WolfOSP haben. Eine
neue Version entsteht mit MP/misc/osp/make-release.sh aus dem Zip einer
OSP-Version; das Skript macht auch den Windows-Installer
(MP/misc/osp/installer, mit makensis von NSIS 3). In MP/wolfosp-version.mk
stehen Version und Datum und eine Liste, was für eine neue Version zu ändern
ist.
