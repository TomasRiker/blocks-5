 ____  _            _          _____
|  _ \| |          | |        | ____|
| |_) | | ___   ___| | _____  | |__
|  _ <| |/ _ \ / __| |/ / __| |___ \
| |_) | | (_) | (__|   <\__ \  ___) |
|____/|_|\___/ \___|_|\_\___/ |____/

== Bob's Amazing Adventures == v1.2.0

    von David Scherfgen
        Website ... https://www.david-scherfgen.de/meine-spiele/blocks-5/
         E-Mail ... d.scherfgen@googlemail.com
    Impressum und Datenschutz:
                    https://www.david-scherfgen.de/stuff/blocks-5/legal-de.html


Wo ist die Hilfe?
=================
Die eigentliche Hilfe findest du im Spiel selbst. Im Hauptmenü gibt es einen
Knopf "Hilfe", und auch vom Menü im Spiel aus kannst du sie aufrufen. Wenn du
nur spielen möchtest, brauchst du sie wahrscheinlich nicht, denn alles Wichtige
lernst du durch die Hinweise, die in vielen Levels zu finden sind. Willst du
aber eigene Levels bauen, ist ein Blick in die Hilfe sicher eine gute Idee.


Was ist neu?
============
Nach einem Update zeigt das Spiel beim Start, was neu ist. Die Änderungen aller
Versionen stehen in changelog-de.txt und auch im Spiel: In der Hilfe gibt es
dafür den Knopf "Was ist neu?".


Wo sind meine Dateien?
======================
Deine Spielstände, Einstellungen, Screenshots und Videos sowie die Levels,
Kampagnen und Skins, die du baust oder hinzufügst, liegen nicht im Ordner des
Spiels, sondern in einem eigenen, den das Spiel beim ersten Start anlegt:

    Windows ........ der Ordner "Blocks 5" in deinen Dokumenten
    Linux .......... ~/.local/share/blocks5 oder blocks5 in $XDG_DATA_HOME

Unter Windows öffnet ihn "Benutzerverzeichnis anzeigen" im Startmenü und auch
showuserdir.exe im Ordner des Spiels.


Systemvoraussetzungen
=====================
    Windows ........ Windows 7 SP1 oder neuer
    Linux .......... x86 mit 64 Bit und glibc 2.28 oder neuer, also eine
                     Distribution ab etwa 2019
    Prozessor ...... 2 GHz mit SSE2
    Arbeitsspeicher  2 GB
    Grafik ......... OpenGL 2.0 mit Framebuffer-Objekten, zum Beispiel die Intel
                     HD Graphics von 2010, mit installiertem Treiber
    Bildschirm ..... 640x480
    Speicherplatz .. 30 MB, dazu deine Screenshots und Videos

Auf einem Laptop von 2010 mit einem Core i7 mit 2 GHz und dieser Grafik läuft
das Spiel mit hohen Details und Röhrenmonitor-Filter flüssig. Auch langsamere
Computer können reichen. Hat deiner Mühe, schalte in den Optionen den Filter aus
und wähle niedrigere Details.


Kommandozeilenoptionen
======================
Blocks 5 versteht sieben Optionen. Groß- und Kleinschreibung spielt keine Rolle.

    -windowed      Startet im Fenster.
    -fullscreen    Startet im Vollbild.
    -nosplash      Überspringt das Logo und den Jingle und geht direkt ins
                   Hauptmenü.
    -perf          Zeigt unten in der Ecke, was die letzten paar Hundert Bilder
                   gekostet haben. Das dient der Fehlersuche und nicht dem
                   Spiel. Im Browser erreichst du dasselbe, indem du ?perf=1 an
                   die Adresse anhängst. Strg+Shift+F9 schreibt dann die
                   Seiten des Texturatlas als PNG-Dateien in den Ordner
                   "screenshots".
    -flushall      Zeichnet jedes Viereck einzeln, statt einen ganzen
                   Zeichendurchgang in einem Aufruf zu sammeln. Das ist
                   langsamer und nur interessant, wenn ein Grafiktreiber die
                   gesammelte Form falsch zeichnet. Im Browser: ?flushall=1.
    -uncapped      Zeichnet bei jeder Aktualisierung des Bildschirms ein neues
                   Bild. Ohne diese Option bekommt ein Bildschirm mit 200 Hz
                   oder mehr nur alle paar Aktualisierungen eines, immer noch
                   etwa 100 oder mehr pro Sekunde, was dem Computer Arbeit
                   spart. Im Browser: ?uncapped=1. Unter Linux zeichnet das
                   Spiel immer bei jeder Aktualisierung.
    -nosound       Spielt ganz ohne Ton, so wie es das Spiel auf einem Computer
                   ohne Tonausgabe von selbst macht. Im Browser: ?nosound=1.

Beim Spielen kannst du jederzeit mit Alt+Enter zwischen Vollbild und Fenster
wechseln. Das Spiel startet so, wie du es zuletzt gespielt hast, wenn keine der
Optionen oben etwas anderes sagt. Unter Windows hat das Startmenü für beides
einen Eintrag, und im Ordner des Spiels liegen dafür
"Blocks 5 (fullscreen mode).bat" und "Blocks 5 (windowed mode).bat".


Lizenzen
========
Blocks 5 ist freie Software: Du darfst es unter den Bedingungen der GNU General
Public License, Version 3, benutzen, untersuchen, verändern und weitergeben. Der
vollständige Text steht in LICENSE.txt. Den gesamten Quellcode, also das Spiel,
alle Bibliotheken, aus denen es gebaut wird, und die Skripte, die aus dem einen
das andere machen, findest du unter

    https://github.com/TomasRiker/blocks-5

Drei dieser Bibliotheken stehen unter der GNU Lesser (oder Library) General
Public License, und dies ist der Hinweis, den diese Lizenz verlangt. Du darfst
jede von ihnen verändern und Blocks 5 mit deiner eigenen Fassung neu linken.
Alles, was du dafür brauchst, findest du unter der Adresse oben, jede Bibliothek
in ihrem eigenen Ordner unter Blocks5/libs mit ihrer eigenen COPYING-Datei. Bei
einem installierten Spiel liegen die drei Texte im Ordner "licenses".

    SDL 1.2.15     LGPL 2.1   in blocks5.exe einkompiliert
    shine          LGPL 2     in blocks5.exe einkompiliert
    OpenAL Soft    LGPL 2     liegt als OpenAL32.dll bei

Die Linux-Version hat statt SDL 1.2.15 SDL 2 und sdl12-compat (zlib-Lizenz).
Beide liegen in ihrem Ordner "lib", OpenAL Soft ebenfalls.

Die übrigen werden unter freizügigen Lizenzen benutzt und hier mit Dank an ihre
Autoren genannt: zlib und TinyXML (zlib-Lizenz), libogg und libvorbis (BSD), der
Mersenne Twister und StackWalker (BSD) sowie minih264, minimp4, stb_image und
sigslot (Public Domain). Auch die BSD-Hinweise liegen im Ordner "licenses".

Einige der Soundeffekte wurden mit Adobe Firefly erstellt.
