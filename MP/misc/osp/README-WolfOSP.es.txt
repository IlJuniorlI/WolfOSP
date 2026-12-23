WolfOSP @WOLFOSP_VERSION@ (@WOLFOSP_DATE@)
==========================

WolfOSP es un motor de Return to Castle Wolfenstein hecho para jugar a
OSP 0.9.8. Está basado en iortcw, con servidores de más de 20 ticks por
segundo, reglas de cvars en lugar de las de PunkBuster y un movimiento que
es igual con cualquier número de FPS. Viene ya configurado para OSP, y el
servidor lleva integrado el programa de OSP que envía las estadísticas de
las rondas al sitio de estadísticas de rtcwPro.

Sirve para jugar al multijugador de RtCW (protocolo 61, como iortcw, y 60
para RtCW 1.41), anuncia sus servidores en el servidor maestro (master
server) de RtCW y necesita los datos del juego de RtCW 1.41. Su número de
versión es propio, y la versión de OSP que trae cada paquete conserva su
número y su fecha. OSP 0.9.8 necesita WolfOSP 1.0.6 o más nuevo, tal como
sale del sitio web de abajo, tanto en los servidores como para los
jugadores.

Sitio web: https://www.wolfosp.com
Código fuente: https://github.com/IlJuniorlI/WolfOSP


1. Qué hay en el zip
--------------------

    WolfOSP.x86 / .x86.exe          el juego (cliente), Linux / Windows
    WolfOSPded.x86 / .x86.exe       el servidor dedicado
    renderer_mp_*                   los renderers del cliente
    SDL2.dll, OpenAL32.dll          (Windows) las bibliotecas que usa el
                                    juego
    main/                           aquí van los archivos pak de RtCW (2.) y
                                    los archivos de clave (4.)
    osp/                            OSP 0.9.8: sus módulos, archivos pk3,
                                    configs de ejemplo y documentación
                                    (osp/README.txt)
    osp/wolfosp-@WOLFOSP_VERSION@.dat           es parte de esta versión: déjalo ahí
    osp/wolfosp-server.cfg          la config de servidor que ejecutan los
                                    scripts de inicio
    wolfosp-server.sh / .bat        inician un servidor dedicado
    wolfosp-demo-links.sh / .cmd    para que un clic en una demo de
                                    wolfosp.com la reproduzca aquí ("Demos
                                    de wolfosp.com", 3.)
    README-WolfOSP.txt              este archivo en inglés
    README-WolfOSP.de.txt, .es.txt  este archivo en alemán y en español
    COPYING.txt                     la licencia
    licences/                       las licencias de las bibliotecas
                                    incluidas

No contiene datos del juego de RtCW. El instalador de Windows,
WolfOSP-@WOLFOSP_VERSION@-win32-setup.exe, instala los archivos del zip
win32 (2.).


2. Instalación
--------------

En Windows, WolfOSP necesita Windows Vista o una versión posterior, y el
instalador hace por ti lo que sigue. Instala WolfOSP para tu usuario de
Windows, sin permisos de administrador, en %LOCALAPPDATA%\Programs\WolfOSP
si no eliges otra carpeta (una nueva o vacía, o la de un WolfOSP anterior;
no la de RtCW ni una donde haya otro programa), con accesos directos y un
desinstalador (en la lista "Aplicaciones", Apps, de Windows). Déjalo en esa
carpeta: no muevas sus archivos a la de RtCW. Después, el instalador:

  - copia los archivos pak de RtCW 1.41 desde tu RtCW a la carpeta main de
    WolfOSP. Encuentra las versiones de Steam y de GOG y las carpetas
    habituales de la versión en CD, o eliges tú la carpeta. Te dice qué
    archivos faltan o no son los de la 1.41: a un RtCW sin el parche 1.41 le
    faltan mp_pak3.pk3 a mp_pak5.pk3, mp_bin.pk3 y los mp_pakmaps. El
    instalador no lleva ninguno de ellos. Si en la carpeta main de WolfOSP
    ya hay un archivo de otra versión, lo guarda como <nombre>.bak.
  - puede hacer que empieces con los ajustes de una config anterior (el
    wolfconfig_mp.cfg de una carpeta de RtCW, OSP o iortcw). Revisa la
    config línea por línea: un ajuste con el que WolfOSP falla recibe el
    valor propio de WolfOSP, los ajustes de red pasan a ser los de WolfOSP
    (snaps 40, cl_maxpackets 125, rate 90000, cl_timenudge 0) y un
    com_maxfps por debajo de 125 pasa a 125. Todo lo demás, empezando por
    tus teclas, se queda como está, y te muestra lo que ha cambiado. Si la
    config tiene un r_mode que no es -2, y que en WolfOSP quizá no se
    comporte igual que en RtCW, te pregunta si quieres usar en su lugar
    Automatic (Native), la resolución de tu escritorio (r_mode -2, 3.); con
    No se queda el tuyo.
    La config corregida va a Documents\WolfOSP\osp\ con el nombre
    wolfconfig_mp.cfg, junto a wolfconfig_mp-setup-report.txt (lo que se ha
    cambiado) y wolfconfig_mp.cfg.original (la config que elegiste, que en
    su sitio queda como estaba). Si ahí ya hay un wolfconfig_mp.cfg, se
    guarda como wolfconfig_mp.cfg.<fecha>-<hora>.bak. Si no eliges ninguna
    config, pone ahí la de un jugador nuevo, para que WolfOSP no tome una
    más antigua sin revisar (ver más abajo). Si la que eliges no se puede
    usar, revisa en su lugar los ajustes de WolfOSP que tengas ahí (y si no
    hay, pone los de un jugador nuevo), para que los ajustes de los packs HD
    queden puestos de todos modos.
  - puede descargar los packs HD (3.) de https://download.wolfosp.com/packs/
    a Documents\WolfOSP\main\. Solo se queda con un pack si es justo el que
    permite el archivo de clave de esta versión. Además activa la compresión
    de texturas para los packs de texturas, los que descarga y los que ya
    estén ahí (r_ext_compressed_textures 2, 3.), y para el pack de sonidos
    pone 44 kHz si OpenAL está desactivado (s_khz 44 con s_useOpenAL 0, 3.).
    Si las descargas tardan demasiado, "Skip the downloads" (omitir las
    descargas) sigue sin ellas; para tenerlas más tarde, ejecuta otra vez el
    instalador.
  - hace que un clic en una demo de wolfosp.com la reproduzca en WolfOSP,
    para tu usuario de Windows ("Demos de wolfosp.com", 3.), salvo que
    desmarques "Play demos from wolfosp.com" (reproducir demos de
    wolfosp.com). Si lo ejecutas otra vez con esa casilla desmarcada, quita
    los enlaces de demos de esta carpeta.

Si lo instalas sobre un WolfOSP anterior, reemplaza los archivos de este,
igual que al descomprimir el zip encima, incluidos osp/wolfosp-server.cfg y
las configs de ejemplo de OSP: si las has cambiado, guarda antes las tuyas,
o pon tus configs en la carpeta personal (4.). La 1.0.5 pasó los ajustes del
motor de las configs de ejemplo de OSP a wolfosp-server.cfg (ver "Para
actualizar", más abajo). Tus ajustes de WolfOSP se quedan, salvo que elijas
otros, y se revisan de la misma manera, con la pregunta sobre r_mode
incluida; si eso los cambia, la config anterior se guarda como archivo .bak
(ver arriba). Cierra WolfOSP antes de que se instale (te lo pide).
El desinstalador quita los archivos de WolfOSP, y los enlaces de demos si
llevan a esta carpeta. Después pregunta dos cosas, y con No, la respuesta
por defecto, se conserva lo que hay:
  - si quieres mover también a la Papelera de reciclaje (Recycle Bin) los
    archivos de RtCW que copió el instalador. Si ya no tienes el RtCW del
    que salieron, puede que sean tu única copia. Los conserva sin preguntar
    cuando en la carpeta hay otro programa (RtCW, por ejemplo).
  - si quieres mover también a la Papelera de reciclaje Documents\WolfOSP,
    con tus ajustes, tu id de jugador de OSP (5.5), tus descargas, los packs
    HD y la clave de API de un servidor para el sitio de estadísticas (5.4).
    No lo pregunta cuando hay otro WolfOSP instalado en esa carpeta.
El instalador no está firmado, así que Windows puede avisarte antes de
iniciarlo: "Más información" (More info) y luego "Ejecutar de todas formas"
(Run anyway).

Sin el instalador, o en Linux, se hace así.

WolfOSP necesita en su carpeta main/ los archivos pak de RtCW 1.41
(pak0.pk3, mp_pak0.pk3 a mp_pak5.pk3, mp_bin.pk3 y los mp_pakmaps). Salen de
tu propio RtCW: una instalación con el parche 1.41, o la versión de Steam o
de GOG. Descomprime WolfOSP en una carpeta propia y copia estos archivos pk3
de main/ de RtCW (Main/ en Windows y en los archivos de Steam y GOG) a main/
de WolfOSP. Cópialos, no los muevas: RtCW también los necesita. No
descomprimas WolfOSP en la carpeta de RtCW: reemplazaría los archivos que
ahí tengan el mismo nombre, los del OSP original y los de iortcw.

WolfOSP guarda sus ajustes, descargas y registros (logs) en una carpeta
personal propia (home folder), así que puede estar junto a RtCW o iortcw sin
compartir los de ellos:

    Linux     ~/.WolfOSP
    Windows   Documents\WolfOSP

Tus ajustes están en osp/wolfconfig_mp.cfg, dentro de esa carpeta. El juego
crea el archivo la primera vez que lo inicias. Toma los ajustes de un
wolfconfig_mp.cfg anterior si encuentra uno: en la carpeta donde instalaste
WolfOSP (osp/, y si no, main/) o, en Windows, en la carpeta de RtCW de Steam
o de GOG. Si no, empiezas con los ajustes por defecto (3.). A partir de ahí
solo cuenta el archivo de la carpeta personal. Edítalo cuando el juego no
esté abierto: el juego guarda tus ajustes encima.

Cada carpeta de juego tiene sus propios ajustes. La primera vez que entras
en un servidor que usa otra (el juego original de RtCW usa main), se copian
a ella tus ajustes actuales, salvo que ya tenga un wolfconfig_mp.cfg. Desde
entonces, un cambio en una no llega a la otra.

El juego arranca en OSP (fs_game osp). En un servidor sin mod carga el juego
original de RtCW; en uno con un OSP más antiguo (0.9 o posterior), ese OSP;
y en uno con otro mod, ese mod, si sus módulos de cliente están firmados
para WolfOSP (3.; si no, no puede entrar). Al desconectarse vuelve a OSP. La
lista de servidores de OSP solo muestra servidores de OSP: en los demás se
entra con /connect y la dirección.

Linux: WolfOSP es de 32 bits (los módulos de OSP lo son), así que un sistema
de 64 bits necesita las bibliotecas de 32 bits. En Debian o Ubuntu, por
ejemplo:

    sudo dpkg --add-architecture i386
    sudo apt update
    sudo apt install libc6:i386                      (el servidor)
    sudo apt install libsdl2-2.0-0:i386 libopenal1:i386 libgl1:i386 libstdc++6:i386
                                                     (también el juego)
    sudo apt install libcurl4:i386                   (estadísticas de las
                                                     rondas, 5., demos de
                                                     wolfosp.com, 3., y
                                                     las descargas del
                                                     juego por HTTP; en
                                                     Ubuntu 24.04,
                                                     libcurl4t64:i386)

Para actualizar un WolfOSP anterior, descomprime este zip entero sobre la
carpeta antigua (si descomprimiste WolfOSP en la carpeta de RtCW, como decía
este README antes de la 1.0.5, puede quedarse ahí y se actualiza igual).
Cierra antes el servidor y el juego, y vuelve a iniciarlos después. Los
jugadores conservan sus ajustes, que están en la carpeta personal. El zip
trae su propio osp/wolfosp-server.cfg, las configs de ejemplo de OSP y los
scripts de inicio: si los has cambiado, guarda antes los tuyos, o pon tus
configs en la carpeta personal del servidor (4.), donde ningún zip las
reemplaza. La 1.0.5 pasó los ajustes del motor (sv_fps, los rates, los pings
y tiempos de espera, sv_pure, las descargas, las reglas de cvars) de las
configs de ejemplo de OSP a osp/wolfosp-server.cfg, algunos con valores
nuevos. Tu propia copia de cualquiera de esos archivos se ejecuta en lugar
del nuevo, así que quita esos ajustes de tus copias de las configs de OSP y,
si tienes un wolfosp-server.cfg propio, hazlo de nuevo a partir de una copia
del nuevo.

La 1.0.6 trae OSP 0.9.8, y los dos van juntos. Un servidor con OSP 0.9.8
solo funciona con el WolfOSP oficial, 1.0.6 o más nuevo, y solo acepta a
jugadores que también lo tengan. Así que diles a tus jugadores que instalen
WolfOSP 1.0.6 desde el sitio web: un servidor puede enviarles OSP y mapas,
pero no el propio WolfOSP. Si llegan con uno más antiguo, un mensaje se lo
dice. Con la 1.0.6 pueden seguir jugando en servidores que tengan un OSP más
antiguo.

Si tienes un wolfosp-server.cfg propio, pon en él sv_allowDownload 9, como
hace el nuevo: así los jugadores se quedan en el servidor y en su equipo
mientras descargan un mapa (4.).

Desde la 1.0.6 WolfOSP arranca con el sistema de sonido propio del juego y
no con OpenAL. Si ya has jugado con WolfOSP, tus ajustes conservan OpenAL.
Para cambiar, escribe /s_useOpenAL 0 y /snd_restart, o desactiva OpenAL en
la página Sound del menú. Con el pack de sonidos HD escribe antes
/seta s_khz 44.

Los módulos de OSP 0.9.8 están en osp-bin14.pk3: cópialo también a tu sitio
de descargas, si tienes uno (sv_dlURL). WolfOSP usa solo el osp-bin de la
versión más nueva de OSP, así que uno más antiguo puede quedarse: el
servidor no se lo pide a sus jugadores. La consola del servidor dice cómo se
llama cuando empieza un mapa, y puedes borrarlo.

Lo que sigue es para quienes vienen de la 1.0.4 o una anterior.

Un servidor que envía estadísticas de las rondas (5.) necesita un paso más:
su clave de API y sus rondas van a una carpeta propia (5.6).

Un servidor en un puerto que no sea el 27960, o con un net_ip, aunque sea el
único, tiene nombres nuevos, con el puerto en ellos, para sus registros, su
lista de bans, sus ajustes guardados y el archivo con su id de proceso
("Varios servidores en un equipo", 4.). De pasar los bans y los ajustes se
encarga él mismo; un script que lea los archivos antiguos necesita los
nombres nuevos. Además, sv_banFile ya no puede apuntar fuera de la carpeta
de juego: una lista de bans guardada fuera de ella, que la 1.0.4 leía pero
nunca escribía, tiene que pasar a la carpeta de juego.

OpenAL, el sistema de sonido que se usa con s_useOpenAL 1, suena ahora tan
fuerte como el otro. Si habías subido s_alGain porque se oía bajo, vuelve a
ponerlo como estaba: /s_alGain 1.

Con su renderer por defecto, la 1.0 ignoraba r_ext_compressed_textures, y en
los ajustes tomados de RtCW 1.41 está activado. Si después de actualizar ves
manchas tenues verdes y moradas en las paredes oscuras o en los menús,
escribe /r_ext_compressed_textures 0 (o 2, ver 3.) en la consola y después
/vid_restart.


3. Jugar
--------

Inicia WolfOSP.x86 (Linux) o WolfOSP.x86.exe (Windows). El README.md del
código fuente explica los ajustes para servidores rápidos: en un servidor
con sv_fps por encima de 20, pon cl_maxpackets 125 y com_maxfps 125. Este
último se aplica cuando vuelves a iniciar el juego, también si lo pones con
/forcefps de OSP. (Las instalaciones nuevas ya empiezan con esos dos
valores, y con snaps 40 y rate 90000.)

Si el juego no encontró una config anterior (2.), tienes las teclas propias
de RtCW y estas para OSP:

    F3  listo (ready)          F7   ranking de puntería (+wtopshots)
    F5  no listo (not ready)   F8   ver y guardar tus estadísticas
    F6  estadísticas de             (statsdump)
        armas (+wstats)        F9   grabar una demo (autoRecord)
                               F10  parar la grabación
                               F12  captura de pantalla con el mapa y la
                                    hora en el nombre

Cámbialas con bind en la consola. También están en el menú de controles de
OSP, excepto listo, no listo y parar la grabación.

WolfOSP no tiene centerview (RtCW lo pone en la tecla Fin, END), que
nivelaba la vista con una sola pulsación: el comando solo dice que no está
disponible, permita lo que permita el servidor.

r_fullbright (el mundo sin sus sombras) solo funciona con sv_cheats 1: en
devmap y en las demos.

Una instalación nueva empieza en pantalla completa y con la resolución del
escritorio (r_mode -2, r_fullscreen 1); una config guardada conserva la
suya. En el menú, en Options, System (opciones, sistema), están los demás
tamaños, hasta 2560x1600 (el clic derecho retrocede uno en la lista), y
Automatic (Native), el del escritorio. En la consola es r_mode (26 es
1920x1080, 18 es 1280x720) y luego vid_restart; para un tamaño que no esté
en la lista, r_mode -1 (Custom, personalizado) con r_customwidth y
r_customheight. Para jugar en una ventana, pon además r_fullscreen 0 y un
tamaño menor que el del escritorio. Los niveles de calidad del menú no
cambian el tamaño, pero activan la pantalla completa. En pantalla completa,
r_displayRefresh fija la frecuencia de refresco (r_displayRefresh 120 y
luego vid_restart; 0 es la del escritorio), y la consola dice cuál ha
quedado.

Los módulos de cliente de OSP (cgame y ui) vienen en el pk3 de cliente de
OSP, el de este zip o el que se descarga de un servidor. WolfOSP solo los
ejecuta cuando el pk3 lleva una firma de WolfOSP válida para ellos, o cuando
son exactamente los de una versión que conoce: el mp_bin.pk3 de RtCW 1.41,
el osp-bin07.pk3 de OSP 0.9 y el osp-bin08.pk3 de OSP 0.9.1, tal como se
rehízo el 2026-12-09. Un módulo modificado, o de cualquier otra persona, no
se ejecuta. En un servidor que todavía tiene el primer OSP 0.9.1 no se puede
entrar hasta que su admin instale la versión rehecha. Los módulos se
comprueban cada vez que se cargan, y se toman de su pk3: un archivo de cgame
o de ui suelto en una carpeta de juego no se carga.

En un servidor cuyo cgame no es de confianza no se puede entrar, y el juego
dice por qué, por ejemplo:
    "cgame_mp_x86.dll in osp/osp-bin14.pk3 has a WolfOSP signature that
    doesn't match it (it was changed after it was signed, or signed with
    another key), so WolfOSP does not run it: this server can't be joined"
    "... is not signed for WolfOSP (the pak has no wolfosp.sig), ..."
(En el primer caso, la firma no corresponde al archivo: lo cambiaron después
de firmarlo o lo firmaron con otra clave. En el segundo, no está firmado
para WolfOSP.)
El servidor usa un OSP que no es la versión que OSP publica para WolfOSP:
díselo a su admin. (Cuando la ui de OSP no es de confianza, los menús son
los propios de RtCW, de main, para que se pueda mostrar el mensaje.) En un
servidor con sv_pure 0, y en las demos, cuentan tus propios archivos pk3: si
el primero que lleva un cgame no es de confianza, se busca uno que lo sea en
los demás archivos pk3 de la carpeta de juego.

Un cgame o una ui compilados como QVM (vm/cgame.mp.qvm, vm/ui.mp.qvm) no se
ejecutan nunca, ni sueltos ni en un pk3. En un servidor cuyo mod solo tiene
su cgame en un pk3 como QVM, o solo para otro sistema (por ejemplo, un dll
de Windows y ninguno de Linux), no se puede entrar, salvo que otro pk3 de
esa carpeta de juego lleve un cgame de confianza; el juego dice por qué, por
ejemplo:
    "vm/cgame.mp.qvm in <folder>/<file>.pk3 is a QVM, which WolfOSP does not
    run: this server can't be joined"
    "cgame_mp_x86.dll in <folder>/<file>.pk3 is for another system, and the
    pk3 has no cgame.mp.i386.so: this server can't be joined"
Una ui así se salta y se usa la siguiente que sea de confianza; si el mod no
tiene ninguna otra de confianza, los menús propios de RtCW.

El juego original de RtCW y sus menús salen de main/mp_bin.pk3 de RtCW 1.41.
OSP no lo necesita, así que WolfOSP arranca sin él. Pero entonces no puedes
entrar en un servidor que use una carpeta de juego distinta de osp, salvo
que ya tengas menús para esa carpeta. Si lo intentas, el juego vuelve al
menú de OSP y dice el motivo:
    "This server's game folder is main, not osp: to join it you need RtCW
    1.41's main/mp_bin.pk3, which is missing: copy it from RtCW 1.41's main
    folder"
(Falta main/mp_bin.pk3 de RtCW 1.41: cópialo de la carpeta main de
RtCW 1.41.)
Tampoco puedes entrar en un servidor pure con otra versión de OSP, cuyos
archivos no tengas, si las descargas automáticas están desactivadas: el
mensaje nombra los archivos y dice cómo activar las descargas. Con
cl_allowDownload 1, el valor por defecto, se descargan, si el servidor lo
permite (sv_allowDownload 1 o 9). Lo mismo vale para los mapas. En los
ajustes tomados de RtCW 1.41, cl_allowDownload puede estar en 0.

Un servidor con un OSP más antiguo (0.9 o posterior) te envía así su pk3
osp-bin, a la carpeta osp/ de la carpeta personal. Solo se usa en los
servidores que lo necesitan; en todo lo demás, también en el menú principal,
se usa el más nuevo. Un pk3 con nombre de osp-bin más nuevo, pero con
módulos que WolfOSP no ejecuta, no se toma por un OSP más nuevo.

Los packs de texturas más nítidas y sonidos más claros se descargan aparte,
de https://download.wolfosp.com/packs/ (el instalador de Windows puede
descargártelos, 2.). Pon el pk3 de un pack en la carpeta main/ de tu carpeta
personal (~/.WolfOSP/main/ o Documents\WolfOSP\main\), donde también van los
mapas que se descargan de un servidor. En un servidor con sv_pure 1, un pack
solo funciona si el servidor lo permite (4.). El pack de las texturas
propias de RtCW, mp_zhires_stock.pk3, se rehízo para la 1.0.3: un servidor
con la 1.0.3 o posterior solo permite esa versión, así que descárgalo de
nuevo si tienes la anterior.

Los packs de texturas necesitan la compresión de texturas; sin ella, el
juego puede necesitar más memoria de la que Windows le da (4 GB a un
programa de 32 bits en un Windows de 64 bits, 2 GB en uno de 32 bits).
Escribe una de estas líneas en la consola y después /vid_restart:

    /r_ext_compressed_textures 2    BC7: se ve como sin compresión
    /r_ext_compressed_textures 1    S3TC: en las paredes oscuras y lisas y
                                    en los menús salen manchas tenues verdes
                                    y moradas.

En el menú (Options, System) son las opciones "Yes (high quality)" (sí, alta
calidad) y "Yes" (sí) de Compress Textures (comprimir texturas).

El 2 necesita una tarjeta gráfica de 2010, más o menos, o posterior; con una
más antigua se usa el 1. En la mayoría de las tarjetas AMD e Intel en Linux
(los drivers de Mesa), el 2 necesita el compresor propio de WolfOSP
(r_textureEncoder 1, el valor por defecto): el de Mesa dejaría borroso el
texto pequeño, así que ahí, con r_textureEncoder 0, el juego usa el 1 (con
el renderer rend2, en ese caso pon tú el 1).

Con los packs de texturas, los mapas tardan unos segundos más en cargar la
primera vez: WolfOSP guarda las texturas comprimidas en la carpeta texcache
de la carpeta personal (hasta 2 GB, r_textureCacheMB), y las cargas
siguientes las toman de ahí. /texcache_info dice cuánto ocupa,
/texcache_clear la vacía (borrar la carpeta también sirve) y
/r_textureCache 0 la desactiva.

Los sonidos del pack son de 44 kHz, y el sistema de sonido propio del juego,
el que se usa por defecto, trabaja a 22: escribe /s_khz 44 y /snd_restart;
si no, los agudos que añade el pack suenan mal. Con OpenAL (/s_useOpenAL 1 y
/snd_restart) no hace falta.

El juego tiene tres renderers: opengl1 (por defecto), rend2 y vulkan. Para
cambiar a uno, escribe su nombre en la consola, por ejemplo:

    /cl_renderer rend2
    /vid_restart

rend2 está hecho para tarjetas gráficas más nuevas y les exige más. Con él,
/rend2_preset performance, balanced, quality o ultra lo configura todo de
una vez. /rend2_preset sin nada más muestra lo que pone cada uno. quality y
ultra dan además a los mapas un sol (o una luna) con sombras, si el cielo
del mapa lo tiene; sin un preset, eso es /r_forceSun 1, /r_sunlightMode 2 y
/vid_restart. Solo ultra, o /r_terrainLit 1 y /vid_restart, ilumina con él
también el suelo de mapas como mp_beach y mp_dam, y entonces en los mapas
nocturnos ese suelo queda más claro que las paredes. ultra también oscurece
suavemente las esquinas, donde las paredes se juntan entre sí y con el suelo
(/r_ssao 1 y /vid_restart). Todo esto está desactivado por defecto.

vulkan dibuja el juego igual que opengl1, pero con Vulkan 1.2 en lugar de
OpenGL, y necesita una tarjeta gráfica y un driver con Vulkan 1.2 (la
mayoría de las tarjetas desde 2016, más o menos, con un driver actualizado).
En Linux el juego, que es de 32 bits, necesita también las bibliotecas de
Vulkan de 32 bits; en Debian o Ubuntu, por ejemplo:

    sudo apt install libvulkan1:i386 mesa-vulkan-drivers:i386
                                         (tarjetas AMD e Intel; con una
                                         NVIDIA, las bibliotecas de
                                         32 bits de su driver)

No tiene multisampling (ahí /r_ext_multisample no hace nada), y con
/r_swapInterval 2 o más espera a la pantalla igual que con 1.

Si Vulkan 1.2 no puede funcionar, la consola dice por qué en amarillo, y el
juego usa opengl1 y lo guarda así. Si el juego se detiene con un error
mientras arranca Vulkan, la próxima vez arranca con opengl1 (pero tiene
prioridad un cl_renderer puesto en la línea de comandos o en autoexec.cfg).
Si se cierra de golpe en ese momento, responde Yes (sí) a la pregunta 'start
with "safe" video settings' (arrancar con ajustes gráficos seguros) la
próxima vez que lo inicies: eso también pone opengl1.

Si tienes más de una tarjeta gráfica, /r_vkDevice elige una, y luego
/vid_restart: 0, el valor por defecto, toma la mejor; 1, 2, ... la primera,
la segunda, ... (la consola las muestra cuando arranca Vulkan).

Con Vulkan los packs de texturas no necesitan compresión, y ahí no tiene
efecto: las texturas se guardan en la tarjeta gráfica, no en la memoria del
juego. Todos los packs juntos ocupan unos 0,8 GB de la memoria de la tarjeta
en mp_beach; si la tarjeta tiene menos, la consola lo dice, y el resto va a
una memoria más lenta.

/r_vkStats 1 escribe una línea por segundo con lo que cuestan los fotogramas
(FPS, tiempo de la tarjeta, memoria de la tarjeta; con cheats, también lo
que contiene la escena): es útil si quieres informar de un problema de
velocidad.

/r_wolffog 0 quita la niebla en mapas como mp_village y mp_assault, con los
tres renderers, y /r_wolffog 1 la vuelve a poner. Un servidor puede querer
la niebla para todos (sv_cvar); /violations muestra sus reglas.

Ver demos

Abre una demo desde el menú (VIEW DEMOS), con /demo y su nombre o con un
clic en wolfosp.com (más abajo). Una ventana muestra las teclas; BACKSPACE
la oculta y la vuelve a mostrar. Las principales:

    P                pausar y seguir
    IZQ., DERECHA    10 segundos atrás, adelante
    ABAJO, ARRIBA    1 minuto atrás, adelante
    RE PÁG, AV PÁG   la baja anterior, la siguiente
    K                de quién son las bajas: de todos o del jugador que ves
    FIN              la línea de tiempo con el ratón: haz clic en un momento
                     o arrastra
    MOUSE1, MOUSE2   el jugador siguiente, el anterior
    ENTER            volar libremente y volver (tu tecla de +activate)

En la demo de un jugador solo ves a los que el servidor le mostró; en la de
una ronda entera, grabada por un servidor, están todos. Las teclas solo
funcionan mientras se reproduce una demo. Después de /cl_demoPlayer 0 las
demos se reproducen sin pausa ni saltos.

Demos de wolfosp.com

Una demo de https://www.wolfosp.com se puede ver en WolfOSP con un clic:
WolfOSP arranca, descarga la demo y la reproduce. Si ya está abierto, la
demo se reproduce ahí. Una partida no se interrumpe: WolfOSP dice que la
demo empezará cuando salgas del servidor. En la consola se puede hacer lo
mismo: /webdemo 123 reproduce la demo cuya página lleva ?demo=123 en su
dirección.

El instalador de Windows configura ese clic, solo para tu usuario de
Windows, salvo que desmarques "Play demos from wolfosp.com", y el
desinstalador lo quita. Con el zip, ejecuta wolfosp-demo-links.cmd (Windows)
o ./wolfosp-demo-links.sh (Linux; necesita xdg-utils) una vez, y otra si
mueves la carpeta. El .cmd pregunta si quieres activarlo o quitarlo;
./wolfosp-demo-links.sh remove lo quita. Tu navegador pregunta antes de
abrir WolfOSP, salvo que se lo permitas siempre para wolfosp.com.

Las demos se guardan en osp/demos/wolfosp/ de la carpeta personal, las 20
últimas: si quieres conservar una, cópiala a osp/demos/. Necesitas el mapa
en el que se grabó la demo; si falta, WolfOSP dice cuál es. El sitio web
guarda las demos 90 días. En Linux, WolfOSP necesita para ellas la libcurl
de 32 bits (2.). Un enlace solo puede indicar una demo de wolfosp.com por su
número: no se usa nada más de lo que lleve, y la demo viene de
https://www.wolfosp.com y de ningún otro sitio.


4. Montar un servidor
---------------------

    ./wolfosp-server.sh                   (Linux)
    wolfosp-server.bat                    (Windows)

inician el servidor dedicado en el puerto UDP 27960, anunciado en el
servidor maestro (dedicated 2), con osp/wolfosp-server.cfg, que ejecuta
stopwatch-pub-server.cfg, la config de ejemplo de OSP. Los argumentos llegan
al servidor antes que la config, por ejemplo
./wolfosp-server.sh +set net_port 27961.

Las configs:

  - osp/wolfosp-server.cfg: los ajustes del motor, iguales en cualquier tipo
    de servidor: los ticks, los snapshots y el ancho de banda (sv_fps 40,
    sv_snapsMin 20, sv_minRate 25000, sv_maxRate 90000), el sitio de
    descargas de WolfOSP (sv_dlURL), sv_pure, las reglas de cvars (sv_cvar),
    el envío de estadísticas (5.), cuya carpeta, archivo de la clave y
    dirección hay que poner antes de que se cargue el primer mapa, y las
    demos que graba el servidor (más abajo).
  - Las configs de ejemplo de OSP (osp/stopwatch-pub-server.cfg,
    osp/stopwatch-comp-server.cfg): el nombre del servidor, las contraseñas,
    las plazas (slots), si hay estadísticas de las rondas o no (sv_ospStats,
    5.3), g_log, la rotación de mapas y los ajustes propios de OSP
    (g_antilag 2 y los demás).
    Edita la que ejecuta wolfosp-server.cfg, o cópiala y cambia la línea de
    exec. Los ajustes de OSP están en osp/Docs/osp-wolf-ServerSettings.txt;
    los del motor (sv_fps, sv_snapsMin, sv_cvar y los demás), en el
    README.md del código fuente.

Una config que cambies va en la carpeta personal del servidor
(~/.WolfOSP/osp/ o Documents\WolfOSP\osp\), o junto a la que reemplaza.

Deja sv_pure 1 (lo pone wolfosp-server.cfg): así los jugadores ejecutan los
módulos de cliente de OSP de los archivos pk3 del servidor. Con
sv_allowDownload 9 (también está ahí) reciben los archivos pk3 que les
faltan del sitio de descargas de WolfOSP (sv_dlURL en wolfosp-server.cfg), o
del servidor si el sitio no los tiene, y mientras tanto siguen en el
servidor y en su equipo. Con 1 salen de él mientras el sitio envía un
archivo ("disconnected") y vuelven como espectadores. El motor solo envía
los archivos pk3 con los que funciona el servidor, nada más de sus carpetas
(RtCW 1.41 dejaba que los jugadores descargaran cualquier archivo que el
servidor pudiera leer: CVE-2006-2082, corregido en iortcw).

Un pack de texturas o de sonidos solo funciona en un servidor pure si el
servidor lo permite. Para eso a un servidor dedicado le basta con el archivo
de clave del pack, NOMBRE.pakkey, en su carpeta main/: un archivo pequeño
con los nombres de los archivos del pack y sus sumas de comprobación (lo
crea a partir del pk3 el script make-pakkey.py, en MP/misc/osp del código
fuente). Permite ese pack exacto y ninguna otra versión de él. Quien crea
una partida desde el menú necesita el propio pk3. Los jugadores sin el pack
juegan como antes, y no se les pide que lo descarguen. En main/ de este zip
están las claves de cinco packs:

    mp_zhires_stock.pakkey       las texturas propias de RtCW, más nítidas
    mp_zhires_hud.pakkey         las imágenes del HUD y de los menús de
                                 RtCW, más nítidas
    mp_zhires_crosshairs.pakkey  las miras de RtCW, más nítidas
    mp_zhires_custom.pakkey      las texturas de 22 mapas custom, más
                                 nítidas
    mp_zhdsound.pakkey           los sonidos propios de RtCW con agudos más
                                 claros. Cada uno conserva su duración y su
                                 volumen, pero los pasos y las recargas
                                 destacan un poco más junto a ruidos
                                 apagados.

Borra un archivo de clave para no permitir su pack en tu servidor. Para las
texturas de mapas custom, pon el archivo de clave en la misma carpeta main/
que los archivos pk3 de los mapas: un mapa en osp/ tiene prioridad sobre
todo lo de main/, packs incluidos, y la main/ de la carpeta personal, sobre
la instalada.

El servidor funciona por defecto con sv_fps 40, y wolfosp-server.cfg también
pone 40: para otro valor, cambia esa línea (README.md, "Running a server
above sv_fps 20").

Con OSP 0.9.8 solo pueden entrar jugadores con el WolfOSP oficial, 1.0.6 o
más nuevo; con OSP 0.9.3 a 0.9.7, los que tengan cualquier WolfOSP: OSP
rechaza a los demás y les dice dónde conseguir WolfOSP. Con un OSP más
antiguo, o con el juego original de RtCW, también pueden entrar jugadores
con RtCW 1.41 y con iortcw. El propio iortcw 1.51 se niega a ejecutar
módulos de cliente que no estén en su lista, que tiene los de OSP 0.83 y 0.9
pero no los de 0.9.1, así que en un servidor con 0.9.1 a sus jugadores se
los expulsa ("Unpure client detected"); con WolfOSP se puede jugar ahí.

Un servidor en Linux funciona bien en screen o tmux, o como servicio de
systemd (con el usuario al que pertenecen los archivos del juego, nunca como
root):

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

(El servidor termina con el código 1 cuando se le ordena parar, con
systemctl stop o kill, y con 2 o 3 después de un fallo grave (crash) o un
error; en ese caso systemd lo inicia de nuevo.)

Demos grabadas por el servidor

El servidor puede grabar él mismo cada ronda. Los dos tipos de demo están
desactivados por defecto y tienen una línea en osp/wolfosp-server.cfg:

    sv_autoRecordMatch 1     la ronda entera en una demo, con todos los
                             jugadores
    sv_autoRecordDemo 1      una demo de cada jugador, tal como él la vio

svrecord y svstoprecord (con un jugador, un número de cliente o all, todos)
inician y paran las del segundo tipo en cualquier momento. A los jugadores
se les dice en el chat lo que se graba. El chat de voz no está en ninguna, y
tampoco el chat de equipo ni los mensajes privados (con sv_demoTeamChat 1,
las demos de los jugadores llevan los que recibió cada uno).

Los archivos están en la carpeta personal del servidor, en una carpeta para
su puerto (con OSP, osp/svdemos/27960/); para ver una, cópiala a la carpeta
osp/demos/ del juego. Cada una se borra después de 7 días (sv_demoKeepDays);
cuando la carpeta llega a 5 GB (sv_demoMaxMB), se borran primero las más
antiguas. Una ronda de 10 minutos con 12 jugadores ocupa unos 4 MB en la
demo de la ronda entera y 60 MB en las demos de todos los jugadores. El
servidor puede enviarlas a un sitio de estadísticas que acepte demos (5.3).
El resto está en el README.md del código fuente.

Varios servidores en un equipo

Pueden funcionar desde una misma carpeta. Inicia cada uno con su propio
net_port o, en un equipo con varias direcciones, con un net_ip. Cada uno
tiene sus propios archivos, con su puerto en el nombre. Para un servidor en
el puerto 27961 son estos, en la carpeta personal del servidor (~/.WolfOSP o
Documents\WolfOSP):

    osp/wolfconfig_server_27961.cfg    ajustes guardados: los que guarda el
                                       motor (sv_hostname y otros) o los
                                       puestos con seta, y los bans de RtCW
                                       (addip)
    osp/serverbans_27961.dat           bans (banaddr); si sv_banFile tiene
                                       otro nombre, ese archivo tal cual
    osp/osp_stopwatch_pub_27961.log    el registro de OSP: el nombre de
                                       g_log y el puerto
    osp/rtcwconsole_27961.log          el registro de la consola
                                       (logfile 1 o 2)
    osp/WolfOSP_server_27961.pid       su id de proceso, mientras funciona
    osp/svdemos/27961/                 las demos que graba
    ospstats/27961/                    sus estadísticas de las rondas y su
                                       clave de API (5.6)

Con un net_ip, y siempre que se use solo IPv6 (net_enabled 2 en la línea de
comandos), el nombre lleva también la dirección:
serverbans_203.0.113.5_27960.dat. Si no, el servidor del puerto 27960 tiene
los nombres sin puerto (serverbans.dat), excepto en las dos carpetas.

Hasta la 1.0.4, todos los servidores de una carpeta usaban los nombres
antiguos, así que los bans y ajustes de uno deshacían los de otro. La
primera vez que arranca un servidor en otro puerto, toma los bans y los
ajustes guardados de los archivos antiguos, y lo dice. Deja esos archivos
como están y desde entonces solo escribe en los suyos. (Si no tiene un
archivo propio, o está vacío, vuelve a hacerlo: para borrar sus bans usa
flushbans, no borres el archivo.) Sus registros empiezan de cero con los
nombres nuevos: adapta los programas que los lean.

Los servidores siguen ejecutando las mismas configs, que ponen el nombre,
las contraseñas y demás después de la línea de comandos. Así que dale al
segundo sus propias copias; aquí, desde la carpeta de WolfOSP en Linux (en
Windows, copia wolfosp-server.bat y las configs de la misma manera):

    mkdir -p ~/.WolfOSP/osp
    cp wolfosp-server.sh wolfosp-server2.sh
    cp osp/wolfosp-server.cfg ~/.WolfOSP/osp/wolfosp-server2.cfg
    cp osp/stopwatch-pub-server.cfg ~/.WolfOSP/osp/my-server2.cfg
    sed -i 's/27960/27961/; s/server.cfg$/server2.cfg/' wolfosp-server2.sh
    cd ~/.WolfOSP/osp
    sed -i 's/^exec .*/exec my-server2.cfg/' wolfosp-server2.cfg

Las dos líneas de sed ponen el puerto y la config en el script, y
my-server2.cfg en la última línea de esa config. Pon el nombre y las
contraseñas del segundo servidor en my-server2.cfg, e inícialo con
wolfosp-server2.sh.

Conviene saber:

  - Si el puerto está ocupado, el servidor toma el siguiente que esté libre
    y lo dice en amarillo. Entonces comparte sus bans, sus ajustes guardados
    y el registro de la consola con cualquier otro servidor de la misma
    carpeta que pida el mismo puerto: dale a cada uno su propio net_port.
  - Los servidores en contenedores con una misma carpeta personal y el mismo
    puerto comparten todos estos archivos: dale a cada uno su propia carpeta
    personal o su propio puerto.
  - Si quieres una sola lista de bans para todos, pon en cada servidor el
    mismo nombre, distinto del normal, en sv_banFile (un archivo en la
    carpeta de juego, sin ..). Un servidor lee el archivo al arrancar y con
    rehashbans, y con cada cambio escribe su lista entera: así que cámbiala
    en un solo servidor y luego ejecuta rehashbans en los demás.
  - La lista de servidores de la red local del juego solo pregunta en los
    puertos 27960 a 27963, y puede que la pregunta no llegue a un servidor
    con un net_ip. En esos servidores, los jugadores pueden entrar con
    /connect o desde la lista de internet.
  - Los servidores no saben nada de las rondas de los demás: uno puede
    enviar demos a un sitio de estadísticas mientras en otro se juega una
    ronda, cada uno a la velocidad de sv_ospStatsDemoSpeed como máximo.


5. Estadísticas de las rondas para el sitio de estadísticas de rtcwPro
----------------------------------------------------------------------

El servidor puede enviar las estadísticas de cada ronda de OSP al sitio de
estadísticas de rtcwPro, como archivos de estadísticas de rtcwPro, con cada
jugador bajo su id de OSP (5.5). Está integrado en el servidor: no hace
falta ninguna otra herramienta.

Lee las líneas del registro de OSP a medida que el juego las escribe; no lee
el archivo de registro, así que no se pierde nada si ese archivo se rota o
se reemplaza mientras el servidor funciona. El servidor nunca espera al
sitio de estadísticas: los archivos se envían en segundo plano, uno por
segundo como mucho, cuando terminan las rondas.

5.1 Qué se envía

De cada ronda jugada hasta el final (no del calentamiento, ni de una ronda
cortada por un cambio de mapa o un reinicio): el nombre, la dirección y el
país del servidor, el mapa, los tiempos de la ronda y el ganador; de cada
jugador con un id de jugador (5.5), sus bajas, muertes, daño, puntería,
reanimaciones, objetivos y las demás estadísticas de OSP, también por arma;
y los sucesos de la ronda (bajas, reanimaciones, dinamita, objetivos,
jugadores que se van). En stopwatch, el archivo de la segunda ronda contiene
las dos rondas, como en los servidores de rtcwPro; una segunda ronda solo se
envía si el servidor vio la primera (así que no desactives sv_ospStats ni
g_log durante una partida de stopwatch).

OSP no registra algunas cosas que envían los servidores de rtcwPro, así que
no están: dónde estaban y hacia dónde miraban los jugadores al morir, los
cambios de clase, las banderas y los documentos, las muertes por veneno.

5.2 Qué necesitas

  - Una clave de API para el sitio de estadísticas de rtcwPro. Pídesela a
    los responsables de rtcwPro: las rondas van a su base de datos, así que
    deciden ellos. Diles el nombre exacto de servidor que vas a usar
    (sv_ospStatsServerName) y pídeles que añadan el servidor: el sitio
    guarda los servidores por nombre. Cada servidor necesita su propia
    clave, también cuando varios funcionan en un mismo equipo. Sin una
    clave, las rondas se guardan y esperan en la carpeta de datos del
    servidor (5.6).
  - Linux: la libcurl de 32 bits (2.). Sin ella, el servidor lo dice y
    guarda sus rondas hasta que pueda enviarlas. Windows: nada (va
    integrada).
  - sv_pure 1, para que los jugadores ejecuten el cliente de OSP del
    servidor, que les da un id de jugador. (También hace falta el registro
    de OSP, g_log: las configs de ejemplo de OSP lo ponen, y si no tiene
    nombre el servidor lo llama osp_stats.log.)

5.3 Ajustes

sv_ospStats activa (1) y desactiva (0) las estadísticas de las rondas. La
config de ejemplo de OSP para competición (comp) lo pone en 1, y la de
servidor público (pub), en 0. La última línea de wolfosp-server.cfg ejecuta
una de las dos, que es la última en ponerlo: ponlo en esa config de OSP, no
en wolfosp-server.cfg. Para un servidor de competición, ejecuta
stopwatch-comp-server.cfg; en un servidor público con una clave de API
(5.4), pon 1 en stopwatch-pub-server.cfg. Los ajustes comp y pub de OSP no
lo tocan, así que una votación o un árbitro no lo cambian (los de OSP 0.9.6
lo ponían en stopwatch: comp 1, pub 0).

Si lo activas durante una partida, guarda rondas a partir de la partida
siguiente; si lo desactivas durante una ronda, descarta las estadísticas de
esa ronda.

Los demás ajustes están en osp/wolfosp-server.cfg, como comentarios. Ponlos
ahí, antes de que se cargue el primer mapa:

    sv_ospStats              1 para guardar y enviar rondas (por defecto 0;
                             en la config de ejemplo de OSP, ver arriba)
    sv_ospStatsServerName    el nombre del servidor en el sitio; no lo
                             cambies después ("" usa sv_hostname)
    sv_ospStatsServerIp      ip:puerto al que se conectan los jugadores
                             (opcional)
    sv_ospStatsCountry       código de país de dos letras (opcional)
    sv_ospStatsGametypes     tipos de juego que se envían (por defecto
                             "5,6,7": 5 objective, 6 stopwatch,
                             7 checkpoint)
    sv_ospStatsMinPlayers    mínimo de jugadores con un id para que se envíe
                             una ronda (por defecto 6; el sitio no guarda
                             rondas con menos de 5)
    sv_ospStatsMinRoundSecs  las rondas más cortas no se envían (por defecto
                             60)
    sv_ospStatsDir           la carpeta que contiene la carpeta de datos del
                             servidor (5.6; por defecto "ospstats", en la
                             carpeta personal: ~/.WolfOSP/ospstats o
                             Documents\WolfOSP\ospstats); una ruta completa,
                             o una ruta dentro de la carpeta personal
    sv_ospStatsKeyFile       el archivo de la clave de API (por defecto
                             "api_key.txt", en la carpeta de datos del
                             servidor); una ruta completa, o una ruta dentro
                             de ella
    sv_ospStatsSend          0 para guardar las rondas y no enviar ninguna
                             (esperan en outbox y salen cuando esté en 1,
                             sin sus demos)
    sv_ospStatsRetryMinutes  cuántos minutos se espera cuando el sitio no
                             aceptó un archivo (por defecto 10)
    sv_ospStatsKeepSentDays  cuántos días se guardan las copias de las
                             rondas enviadas (por defecto 30; 0 las conserva
                             siempre)
    sv_ospStatsTimeout       segundos que puede tardar una petición (por
                             defecto 30); para una demo, cuánto puede estar
                             parado su envío (al menos 120: el sitio la
                             comprueba antes de responder)
    sv_ospStatsSendMatchDemo
                             1 para enviar también la demo de la ronda
                             entera (4.; por defecto 0), a un sitio que
                             acepte demos: el de rtcwPro no las acepta. Una
                             demo de más de 64 MB no se envía, sea del tipo
                             que sea: la de un jugador llega a eso tras unos
                             45 minutos con 12 jugadores a sv_fps 125, la de
                             la ronda, después de más de dos horas. Solo los
                             servidores de competición (3 o 6 por equipo)
                             pueden enviar demos a wolfosp.com: con la clave
                             de un servidor público no se envía ninguna
    sv_ospStatsSendPlayerDemos
                             1 para enviar las demos de los jugadores (por
                             defecto 0)
    sv_ospStatsDemoSpeed     lo máximo que ocupa el envío de demos, en KB
                             por segundo (por defecto 500; 0: sin límite)
    sv_ospStatsUrl           la dirección del sitio, ya puesta. Cámbiala
                             solo para hacer pruebas o para otro sitio,
                             entre comillas: https://, o http:// solo a este
                             mismo equipo

El servidor los lee cada vez que empieza un mapa, así que un cambio se
aplica a partir del siguiente mapa o map_restart. sv_ospStatsDir,
sv_ospStatsKeyFile y sv_ospStatsUrl quedan fijos cuando el servidor carga su
primer mapa, para que nadie que cambie cvars después (por rcon, por ejemplo)
pueda enviar la clave a otro sitio: cámbialos en la config y reinicia el
servidor. Ponlos con set, no con seta: uno puesto con seta se queda en los
ajustes guardados del servidor (wolfconfig_server.cfg o, en el puerto 27961,
wolfconfig_server_27961.cfg) y se usaría en cada arranque, lo haya puesto
quien lo haya puesto; por eso el servidor no guarda ninguna ronda hasta que
quites de ese archivo su línea de seta. Si un ajuste no es válido, la
consola lo dice, y no se guardan rondas hasta que se corrija.

5.4 La clave de API

Pon la clave, y nada más, en su archivo: api_key.txt en la carpeta de datos
del servidor (5.6), o sea ~/.WolfOSP/ospstats/27960/api_key.txt o
Documents\WolfOSP\ospstats\27960\api_key.txt para un servidor en el puerto
27960 (crea la carpeta si el servidor aún no lo ha hecho). Nunca es una
cvar, así que ni rcon ni el juego pueden leerla, y el servidor nunca la
muestra (si una respuesta del sitio la contiene, sale *** en su lugar). El
archivo se lee cada vez que se envía un archivo: una clave nueva se aplica
sin reiniciar. En Linux, haz que solo pueda leerlo el usuario del servidor:

    chmod 600 ~/.WolfOSP/ospstats/27960/api_key.txt

No pongas la carpeta de datos ni el archivo de la clave en una carpeta de
juego (main, osp o la de otro mod). Los jugadores no pueden descargarlos
desde WolfOSP (4.), pero el comando exec de la consola (también por rcon)
puede leer un archivo de ahí, y una carpeta de juego suele acabar copiada,
compartida o publicada por un servidor web para las descargas rápidas
(sv_dlURL). Por eso el servidor no envía ninguna ronda si el archivo de la
clave está en una carpeta de juego (lo dice; mueve el archivo y reinicia el
servidor), avisa si la carpeta de datos está en una, y se niega a hacer un
game_restart a una carpeta que contenga cualquiera de las dos cosas, las
suyas o las de otro servidor (como sería el caso de "game_restart ospstats"
con los valores por defecto), o en la que no haya un juego: ni pk3 ni módulo
de juego. Tampoco la carpeta de otro mod debería contener una clave.

5.5 Los ids de jugador

El sitio guarda las estadísticas de cada jugador bajo un id de jugador: su
id de OSP. El cliente de OSP (desde la 0.9.3) crea una clave aleatoria la
primera vez que carga un mapa y la guarda en osp/ospkey.dat; el servidor
solo registra un hash de ella (el id público, 32 dígitos hexadecimales que
empiezan por 05900590), y eso es lo que se envía.

El cl_guid no se usa: WolfOSP lo crea a partir de la clave de CD (como hace
PunkBuster), así que los jugadores que comparten una clave envían el mismo,
y sus rondas se sumarían bajo un solo id. Por eso las rondas de OSP no se
unen a las que un jugador tenga en el sitio bajo su cl_guid (de los
servidores de rtcwPro).

Límites: quien modifique sus archivos o su cliente puede falsificar los ids
(sirven para estadísticas, no para bans); un jugador que borra
osp/ospkey.dat o pasa a jugar en otro PC recibe un id de OSP nuevo, y uno en
cuya carpeta osp no se puede escribir recibe uno nuevo cada vez que inicia
el juego; si dos jugadores tienen el mismo id de OSP a la vez, los dos
quedan fuera en esa ronda; los jugadores sin id de OSP (clientes de OSP
antiguos, bots) no están en el archivo. OSP va sumando los números de un
jugador de una ronda a la siguiente mientras no los ponga a cero entre las
dos; el servidor resta lo que el jugador tenía al final de la ronda
anterior, y deja fuera a un jugador cuyos números contengan también una
ronda que el servidor no vio.

5.6 La carpeta de datos

Cada servidor tiene su propia carpeta de datos en sv_ospStatsDir, con el
nombre de su puerto: ospstats/27960. Uno que tiene su propia dirección
(net_ip) la lleva también en el nombre: ospstats/203.0.113.5_27960.
ospstats_check dice cuál es, y también la consola cuando se carga el primer
mapa, si las estadísticas de las rondas están activadas. (Si se usa solo
IPv6, net_enabled 2, la dirección está siempre en el nombre, con un - por
cada ":": ospstats/0--_27960 para cualquier dirección.) Contiene:

    api_key.txt    la clave de API (5.4)
    outbox/        las rondas que esperan para enviarse, y los archivos
                   dejados aparte (más abajo)
    sent/          las rondas enviadas, que se guardan
                   sv_ospStatsKeepSentDays días desde su envío
    state.json     cuándo volver a enviar, después de que el sitio pidiera
                   esperar o no respondiera, y cuántas veces recibió un
                   archivo una respuesta que no era del sitio (más abajo)
    demos/         para un sitio que acepta demos: cuáles quedan por enviar
    ospstats.lock  lo tiene bloqueado el servidor que envía desde la carpeta
    replay/        los archivos de ospstats_replay (5.7), que nunca se
                   envían

Cuando el sitio no responde, responde con un error que no tiene que ver con
el archivo (un error del servidor, HTTP 5xx; la clave rechazada, HTTP 403;
una dirección equivocada; una redirección) o dice que no pudo guardar el
archivo ("FAILED ..."), no se envía nada durante sv_ospStatsRetryMinutes;
cuando responde "too many requests" (demasiadas peticiones, HTTP 429), no se
envía nada durante el tiempo que pida (de 30 s a una hora). Un error del
propio archivo (HTTP 400, 413, 422) solo retiene ese archivo, durante
sv_ospStatsRetryMinutes; uno demasiado grande para el sitio (HTTP 413) se
deja aparte (más abajo), si lo que se envió pasaba de 1 MiB (el límite del
sitio; si un proxy tiene uno más bajo, la culpa no es del archivo, así que
uno más pequeño solo se retiene). Un archivo que en ese momento no se puede
abrir (lo tiene abierto otro programa) se retiene el mismo tiempo.
Las rondas que terminan mientras tanto esperan en outbox/. Las esperas, y
cuántas respuestas que no eran del sitio lleva cada archivo, se guardan en
state.json, así que también se conservan tras un reinicio (ninguna espera
dura más de una hora, o de sv_ospStatsRetryMinutes si es más, por si el
reloj iba mal cuando se fijó).

Archivos dejados aparte, en outbox/, que no se vuelven a enviar:

    NOMBRE.rejected  el sitio apartó el archivo por estar mal formado
                     ("UPLOADED intake_dlq/...")
    NOMBRE.toolarge  demasiado grande para el sitio (HTTP 413), y enviado
                     con más de 1 MiB
    NOMBRE.bad       no son las estadísticas de una ronda, o está dañado
    NOMBRE.unknown   tres respuestas que no eran del sitio (de un proxy, de
                     la página de inicio de sesión de una red, de una
                     dirección equivocada): puede que el sitio lo haya
                     guardado, y si se siguiera enviando, lo guardaría de
                     nuevo cada vez

Para volver a enviar uno, cámbiale el nombre otra vez a NOMBRE (terminado en
.json).

Con varios servidores en un equipo (4.), cada uno tiene su carpeta, con su
propia clave en ella, y envía sus propias rondas:

    ./wolfosp-server.sh +set net_port 27960      ospstats/27960/api_key.txt
    ./wolfosp-server.sh +set net_port 27961      ospstats/27961/api_key.txt

En un equipo con dos direcciones, dos servidores pueden tener el mismo
puerto, cada uno con un net_ip:

    ./wolfosp-server.sh +set net_ip 203.0.113.5
                                     ospstats/203.0.113.5_27960/api_key.txt
    ./wolfosp-server.sh +set net_ip 203.0.113.6
                                     ospstats/203.0.113.6_27960/api_key.txt

También los demás ajustes son propios de cada servidor, como el sitio
(sv_ospStatsUrl) y la velocidad a la que van las demos
(sv_ospStatsDemoSpeed): dos servidores que envían a la vez ocupan el doble.

Hasta la 1.0.4, todo estaba en la propia ospstats (sv_ospStatsDir), para
todos los servidores. El servidor no toma nada de ahí, porque no puede saber
de quién es, y dice en la consola lo que ha encontrado: una clave que esté
ahí no se usa, y las rondas que esperan ahí no se envían. Sus rondas nuevas
esperan en su propia carpeta hasta que esta tenga una clave. Así que,
después de actualizar y con el servidor apagado (27960 es su puerto, o su
dirección y su puerto, como arriba):

    cd ~/.WolfOSP/ospstats
    mkdir -p 27960/outbox 27960/sent
    mv api_key.txt state.json 27960/
    mv outbox/* 27960/outbox/
    mv sent/* 27960/sent/

(Si no hay un archivo así, mv lo dice: no pasa nada.) Las rondas que
esperaban van entonces al sitio una sola vez. Si varios servidores usaban la
carpeta, todo va al servidor al que pertenece la clave, porque el sitio
también recibía las rondas de los demás con esa clave; cada uno de los demás
necesita su propia clave (5.2).

Lo mismo vale cuando un servidor cambia de puerto o de dirección: lo que hay
en la carpeta antigua se queda ahí, y no se envía hasta que un servidor
vuelva a tener ese puerto. Con el servidor apagado, cambia el nombre de la
carpeta, de ospstats/27960 a ospstats/27970. Si ya hay una ospstats/27970,
porque el servidor ha funcionado en ese puerto, mueve los archivos a ella:
api_key.txt y state.json, y los de outbox, sent y demos a sus carpetas del
mismo nombre.

Un state.json que no se puede leer se aparta con el nombre
state.json.damaged, y se empieza uno nuevo (con las esperas a cero): un
servidor no debería dejar de guardar rondas por sus propias anotaciones. El
juego nunca espera al disco: el archivo de estadísticas de una ronda se
escribe en él de verdad justo después de guardarlo, y state.json cuando el
sistema quiera, así que, si el equipo falla, state.json puede quedar dañado
o faltar.

5.7 Comandos

    ospstats_check
        Lo que hace el servidor con sus rondas: la carpeta de datos y si
        este servidor envía desde ella, el sitio, si hay una clave (solo su
        longitud), los ajustes, libcurl, y cuántos archivos esperan (y hasta
        cuándo) o se han dejado aparte.

    ospstats_replay <archivo de registro>
        Lee un registro terminado de la carpeta osp como lo habría hecho el
        servidor, y guarda sus rondas en replay/outbox de la carpeta de
        datos, que nunca se envían: para ver qué saldría de un registro, o
        qué dice la consola sobre sus rondas. Si le das el nombre de g_log,
        lee el registro de este mismo servidor, el que lleva el puerto en el
        nombre (4.). No cambia nada de lo propio del servidor.

La consola dice de cada ronda si se ha guardado (y con cuántos jugadores), o
por qué no; y de cada archivo, si se ha enviado.

5.8 Solución de problemas

"no API key in ...: rounds are kept in ... and not sent"
(no hay clave de API; las rondas se guardan y no se envían)
    Pon la clave en ese archivo (5.4). Las rondas salen en cuanto esté ahí.

"the stats site refused the API key (HTTP 403)"
(el sitio de estadísticas rechazó la clave de API)
    La clave está mal o la han retirado. Corrige el archivo; las rondas que
    esperan salen cuando termina la espera (sv_ospStatsRetryMinutes como
    mucho).

"libcurl.so.4 cannot be loaded: install libcurl (the 32-bit one, ...)"
(no se puede cargar libcurl.so.4)
    Linux: instala la libcurl de 32 bits (2.) y reinicia el servidor.

"could not reach ... (SSL certificate problem ...)"
(no se pudo llegar al sitio: problema con el certificado SSL)
    Los certificados del equipo faltan o están caducados (Linux: el paquete
    ca-certificates), o algo que está entre el servidor y el sitio responde
    en su lugar. Windows: puede que el servidor necesite acceder a las
    listas de revocación de las autoridades de certificación (HTTP de
    salida, puerto 80).

"the API key and 3 round(s) waiting to be sent in ... are not used ..."
(la clave de API y 3 rondas por enviar no se usan)
    Son de antes de la 1.0.5. Muévelas a la carpeta del servidor (5.6).

"this server asked for port 27960 and got 27961 ..."
(el servidor pidió el puerto 27960 y recibió el 27961)
    Otro programa tenía el puerto. Las estadísticas de las rondas van según
    el puerto que tiene el servidor, así que dale uno libre (+set net_port)
    en su línea de comandos (4.). Las rondas que haya guardado mientras
    tanto esperan en ospstats/27961 (5.6).

"the server has another address or port now ..."
(el servidor tiene ahora otra dirección u otro puerto)
    La red se inició de nuevo con otro net_port o net_ip. Las estadísticas
    de las rondas siguen en la carpeta en la que estaban hasta que el
    servidor se reinicie (5.6).

"another server sends from the data folder ..."
(otro servidor envía desde la carpeta de datos)
    Otro servidor tiene bloqueada la carpeta (5.6): uno con la misma carpeta
    y el mismo puerto, por ejemplo en su propio contenedor. Este servidor
    guarda ahí sus rondas y deja que las envíe el otro, con su clave. Dale a
    cada servidor otro puerto u otra carpeta.

"... not sent: N players with a player id (sv_ospStatsMinPlayers ...)"
(no se envía: N jugadores con un id de jugador)
    Hay muy pocos jugadores con un id. Baja sv_ospStatsMinPlayers solo si el
    sitio guarda esas rondas (el de rtcwPro no las guarda con menos de 5).

"N player(s) without a player id left out"
(N jugadores sin id de jugador quedan fuera)
    Bots, o jugadores con un cliente de OSP anterior a la 0.9.3, que no
    envía clave de OSP: con sv_pure 1 los jugadores necesitan el cliente de
    OSP del propio servidor.

"... the second round of a stopwatch match whose first round was not seen"
(o "... wasn't sent")
(la segunda ronda de una partida de stopwatch cuya primera ronda no se vio,
o no se envió)
    El servidor arrancó, o se activó sv_ospStats, durante la partida, o la
    primera ronda no se guardó (mira su línea, más arriba). El archivo de la
    segunda ronda contendría las dos, así que no se envía sola.

"N player(s) left out: their OSP stats also hold a round not seen ..."
(N jugadores quedan fuera: sus estadísticas de OSP contienen también una
ronda que no se vio)
    Ver 5.5.

"... put the file aside as malformed ..."
(el sitio apartó el archivo por estar mal formado)
    El sitio no pudo leer el archivo (5.6). Por favor, avísanos en
    https://github.com/IlJuniorlI/WolfOSP/issues y adjunta el archivo.

"no round stats on this map: g_log (OSP's log file) is not set"
(en este mapa no hay estadísticas de las rondas: g_log no está puesto)
    sv_ospStats se activó cuando empezaba el mapa (lo hacen los ajustes comp
    de OSP 0.9.6), demasiado tarde para su registro. El siguiente inicio de
    mapa le da un nombre a g_log. Pon g_log en la config para tener las
    estadísticas desde el primer mapa.

"a new sv_ospStats... takes effect when the server starts again"
(un sv_ospStats... nuevo se aplica cuando el servidor se reinicia)
    Ver 5.3.


6. Compilar
-----------

Mira el README.md y el HOWTO-Build.txt del código fuente: make compila la
versión de Linux i386, y ./cross-make-mingw.sh, la de win32 (desde Linux,
con MinGW). El pk3 de cliente de OSP se firma para WolfOSP con
MP/misc/osp/wolfosp-sign.py y la clave de firma de WolfOSP, que solo tienen
los responsables de WolfOSP. Una versión se prepara con
MP/misc/osp/make-release.sh a partir del zip de una versión de OSP; también
crea el instalador de Windows (MP/misc/osp/installer, con makensis de
NSIS 3). MP/wolfosp-version.mk contiene la versión y la fecha, y dice qué
hay que cambiar para una versión nueva.
