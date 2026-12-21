# DreamAdvance

Émulateur **Game Boy Advance pour Sega Dreamcast**.

- **Cœur** : [gpSP](https://github.com/libretro/gpsp) (Exophase, équipe
  libretro), la version libretro maintenue, piloté par son API libretro.
  Avec un **recompilateur ARM/Thumb -> SH4** écrit pour la Dreamcast
  (`core/gpsp/sh4/`) : Pokémon et Street Fighter Alpha 3 tournent à
  59/60 images GBA par seconde dans flycast (l'interpréteur en faisait 12).
- **Interface** : celle de snes-dc (Super Famicast), reprise et adaptée :
  thèmes avec musique, liste des ROMs avec jaquettes, récents / favoris,
  menu en jeu, save states, screenshots, carte SD ou VMU.

Aucune ROM ni aucun BIOS Nintendo n'est fourni.

## Compiler

Il faut la chaîne KallistiOS 2.x (GCC sh-elf + KOS) et quelques
bibliothèques de kos-ports dans le sysroot de KOS :
`libparallax`, `libkmg`, `libvorbis`, `libogg`, `zlib`.

```sh
source /opt/toolchains/dc/kos/environ.sh
make              # -> dreamadvance.elf
make 1ST_READ.BIN # binaire scramblé pour CD-R / CDI
make cdi          # -> dreamadvance.cdi (flycast, redream, GDEMU, CD-R)
make run          # envoie l'ELF avec $KOS_LOADER (dc-tool-ip / serial)
```

`make cdi` prend ce qu'il y a dans `cd/` : mets tes ROMs `.gba` dans
`cd/roms/` avant. `tools/make_cdi.py` n'a besoin que de python3,
genisoimage/mkisofs et `cdi4dc` (img4dc) : on peut refaire un CDI avec
d'autres ROMs à partir de `1ST_READ.BIN`, sans KallistiOS.

Jaquettes : `python3 tools/fetch_boxart.py cd` les télécharge
(libretro-thumbnails, noms No-Intro), ou
`python3 tools/make_cdi.py --boxart cd cd/IP.BIN 1ST_READ.BIN dreamadvance.cdi`.

Toolchain utilisée : GCC 13.2.0, binutils 2.42, newlib 4.4.0, KallistiOS
master de décembre 2026.

## Fonctions

- Dans tous les menus, **haut sur le premier élément va au dernier** (et
  bas sur le dernier revient au premier) : « Quit to Main Menu » est à
  un appui depuis « Resume Game ».
- **Menu en jeu : L + R + Start** (L et R ne sont pas transmis au jeu
  quand ils sont appuyés ensemble, sinon Pokémon ouvrait son aide) : reprendre, save state, load state,
  screenshot, écrire la sauvegarde du jeu, format de l'image, triches,
  ajuster l'écran, thème depuis l'écran (carte SD), réglages du jeu,
  reset, retour au menu.
- **Save states** : 9 emplacements par jeu (gzip). Une `*` marque les
  emplacements occupés. Carte SD (`dreamadvance/states`, avec une
  miniature de l'écran affichée dans la liste) ou, sans carte, VMU.
- **Reprise automatique** (Options > Resume Where You Left) : en quittant
  un jeu, son état est sauvé ; au prochain lancement le jeu reprend là
  (« Reset Game » pour recommencer). Sur VMU il faut la place (~90 blocs).
- **Avance rapide** : bouton X (disposition « par position ») ou B (« par
  lettre ») ; vitesse x2 / x3 / x4 / x6, maintenu ou bascule (Options).
- **Fichiers .zip** : la ROM est lue directement dans le zip. Plus gros
  que le tampon de ROM (8 Mo) : décompressé une fois sur la carte SD
  (`dreamadvance/cache`), impossible sans carte SD.
- **Triches** : fichiers RetroArch `.cht` (codes Code Breaker, ceux que lit
  gpSP), `cd/cheats/<nom de la ROM>.cht` ou `dreamadvance/cheats/` sur la
  carte SD ; activées une par une dans le menu en jeu.
- **Vibreur** (Puru Puru) : pour les cartouches qui vibrent (option Rumble
  Pack).
- **Horloge (RTC)** : les jeux avec horloge (Pokémon Rubis / Saphir /
  Émeraude…) prennent l'heure de la Dreamcast.
- **Sauvegardes des cartouches** (SRAM, Flash 64/128 Ko, EEPROM) :
  carte SD `dreamadvance/saves/<jeu>.sav` (format brut, compatible avec les
  autres émulateurs) ou VMU (compressée). Option **Auto Save Game** :
  écrite toute seule quand le jeu sauvegarde (SD) ou en ouvrant un menu (VMU).
- **Screenshots** : BMP 240x160 dans `dreamadvance/screens`.
- **Liste des ROMs** : s'ouvre dans `cd/roms` (sous-dossiers possibles),
  [Recent], [Favorites] (Y), jaquette à côté (`cd/boxart/<nom>.bmp`) ou
  écran titre (`cd/titles/<nom>.bmp`, bouton X pour passer de l'un à
  l'autre) ; L / R sautent à la lettre précédente / suivante.
- **Thèmes** (Main Menu > Change Theme, puis Save Settings) : `default`
  (DreamAdvance), `Midnight`, `Sunset`, `RetroGris`, et quatre thèmes
  pixel-art (`Plaines16`, `Donjon`, `Circuit7`, `Galaxie`), chacun avec sa
  musique. Thème fait à partir de l'écran du jeu (carte SD), ou sur PC avec
  `tools/make_theme_from_images.py`. Un `music.mp3` posé dans un thème est
  converti en OGG par `make_cdi.py` (ffmpeg).
- **Image** : plein écran 4:3 (par défaut), 3:2 (proportions GBA),
  « Sharp 2x » (480x320 exact) ou « Zoom » (toute la hauteur, proportions
  GBA, bords coupés) ; aussi dans le menu en jeu. Filtrage bilinéaire,
  scanlines ou grille LCD, image du thème autour d'une image plus petite,
  **Frame Mixing**
  (mélange avec l'image précédente par le PVR, pour les jeux qui font
  clignoter des sprites ou de la transparence une image sur deux),
  couleurs « écran GBA » (correction LCD de gpSP).
- **Boutons** : par position (A Dreamcast = B GBA, B = A, X = avance
  rapide) ou par lettre (A = A, X = B, B = avance rapide), ou à ta façon
  (menu Controller : chaque bouton peut faire A, B, L, R, Start, Select,
  Turbo A, Turbo B ou avance rapide). Y = Select, gâchettes = L/R, stick =
  croix aussi.
- **Réglages par jeu** : frameskip, frame mixing, couleurs, boutons,
  limite de sprites.
- **Compteur FPS** : images affichées, images GBA émulées par seconde,
  part du son produite à temps.
- **CPU** (Options, pris en compte au prochain jeu) : Recompiler (par
  défaut) ou Interpreter (plus lent, pour comparer si un jeu bugue).
- **BIOS** : le BIOS libre intégré à gpSP par défaut ; ton propre
  `gba_bios.bin` est utilisé s'il est sur la carte SD
  (`dreamadvance/bios/`) ou dans `cd/bios/` (option BIOS : Auto /
  Built-in / gba_bios.bin ; Boot : Game / BIOS Intro).

## Mémoire

La Dreamcast n'a que 16 Mo. Le programme en prend ~6 Mo (dont 2,4 Mo de
cache de code recompilé) ; la ROM a 8 Mo de RAM (`make ROM_MB=n` pour
changer) : les jeux de 8 Mo ou moins sont entièrement en mémoire. Les ROMs plus grosses
(16 / 32 Mo) sont lues par blocs de 32 Ko à la demande (cache de gpSP).

Une lecture sur le disque coûte un déplacement de la tête (souvent
100 ms ou plus sur un vrai lecteur) : c'était la cause des à-coups dans
Pokémon (lancer d'une Poké Ball, attaques). Les blocs qui ne tiennent pas
en RAM vont donc dans un **second cache** (`src/dc_romcache.c`) :

- la mémoire vidéo libre (~3,2 Mo) puis la mémoire du processeur son
  (~1,3 Mo), remplies pendant le chargement, depuis la fin de la ROM ;
- un bloc qui sort de la RAM y est copié, un bloc qui y revient en sort
  (cache exclusif) : environ 1 ms au lieu d'une lecture disque ;
- les blocs de remplissage (que des 0xFF) ne prennent pas de place.

Pokémon Vert Feuille n'a qu'environ 9 Mo de vraies données sur 16 : le
jeu entier tient en RAM + second cache, il n'y a plus aucune lecture
disque après le chargement (vérifié dans flycast : combat, Poké Ball,
attaques, 0 lecture disque).

Les **save states** n'utilisent plus le tas (il fallait 430 Ko d'un seul
tenant, ce qui échouait souvent en cours de partie) : l'état, les tables
de zlib et la copie compressée se font dans le cache de code recompilé,
vidé pour l'occasion (le code est retraduit en quelques millisecondes).

## Ce qui a été changé dans gpSP

Le moins possible, pour pouvoir reprendre les mises à jour :
- `common.h` : `GBA_SCREEN_PITCH` réglable (256 ici : l'image va dans une
  texture PVR 256x256 en une seule copie par les store queues) ;
- `libretro/libretro.c` : avec `DREAMCAST`, l'interface décide des images
  à dessiner (`dc_skip_this_frame`, cadence calée sur l'horloge du son) ;
- `sound.h` : inclut `retro_inline.h` (macro `INLINE` manquante) ;
- `dma_transfer` renommé à la compilation (même nom qu'une fonction KOS) ;
- `gba_memory.c` : tampons de ROM alignés sur 32 octets, et
  `vfs_implementation.c` : stdio sans tampon. Ensemble, ils laissent
  KallistiOS lire le disque en DMA directement dans la RAM de la ROM :
  9 Mo se chargent en ~1 s au lieu de plus d'une minute ;
- `gba_memory.c` : la file des pages de ROM est remise à zéro à chaque
  chargement (sinon, après un jeu lu par blocs comme Pokémon, le jeu
  suivant perdait des pages et plantait) ;
- BIOS libre (`bios/open_gba_bios.bin`) : Halt / Stop / CustomHalt
  n'écrasent plus r3. Le vrai BIOS le conserve et Street Fighter Alpha 3
  en dépend : sans ça il restait bloqué sur « Licensed by Nintendo » ;
- recompilateur SH4 : `sh4/sh4_emit.h` (générateur de code),
  `sh4/sh4_stub.S` (entrée / sortie du code, mémoire, interruptions),
  quelques lignes dans `cpu_threaded.c` et `cpu.cc`.

## Cadence et son

Le son sort à 32768 Hz. Le flux AICA est l'horloge maîtresse : après
chaque image on attend tant que plus de 4 images de son (~67 ms) sont en
attente. L'image suivante n'est pas dessinée (frameskip auto, 4 de suite
au plus) dès qu'il reste moins de 2 images de son, ou qu'une image a pris
plus de 16,7 ms sans attente avec moins de 3 images en réserve.
Auparavant on attendait que la réserve soit presque vide : dans les
combats de Pokémon le son coupait (~6000 échantillons manquants sur 40 s
dans flycast, 0 maintenant ; en échange un peu plus d'images sautées dans
les scènes lourdes). Un petit thread garde le tampon AICA
rempli pendant qu'une image est émulée. Sans son, c'est le timer SH4 qui
cadence à 59,73 Hz.

## État

- Compile avec la vraie chaîne sh-elf (GCC 13.2 + KOS).
- Le cœur avec ces réglages (pitch 256, 32768 Hz, frameskip piloté) a été
  vérifié sur PC avec les ROMs de test libres de
  [jsmolka/gba-tests](https://github.com/jsmolka/gba-tests) : image
  correcte, 547,6 échantillons par image, mêmes résultats que gpSP
  d'origine.
- Testé dans flycast (BIOS HLE, CDI) : démarrage, thème et musique,
  liste des ROMs (filtrée sur .gba/.agb/.bin/.mb, avec [Recent]),
  lancement des jeux, menu L+R+Start avec l'image du jeu en fond, save
  state et load state (sur VMU), écriture de la sauvegarde du jeu (VMU),
  retour au menu avec l'image du jeu en pause, menu Options, compteur FPS.
  Sur les ROMs de test : 57 images affichées, 59/60 émulées, son 100 %.
- Recompilateur vérifié contre l'interpréteur avec qemu-sh4 : mêmes
  résultats aux tests arm.gba / thumb.gba de jsmolka, même image de
  Pokémon après 1800 images, Street Fighter jusqu'aux combats.
- Dans flycast, avec le recompilateur : **Pokémon Version Vert Feuille**
  (16 Mo, lecture par blocs) 55-59 images/s, emu 58-59/60, son 100 %
  (intro, titre, début du jeu) ; **Street Fighter Alpha 3** (8 Mo) 57
  images/s, emu 59/60, son 100 % en combat. Passer d'un jeu à l'autre
  fonctionne. L'interpréteur faisait ~12/60.
  Jaquettes et écrans titres trouvés pour les deux.
- Testé dans flycast aussi : plein écran et Zoom, ROM en .zip, avance
  rapide (x3 demandé, ~x2,1 obtenu), grille LCD, menu des triches, liste
  par lettres, écrans titres, reprise automatique (6 rechargements de
  Pokémon avec l'état sur VMU).
- Optimisations (décembre 2026), mesurées avec un profileur par
  échantillonnage dans flycast (600 images) : **−37 % de temps CPU par
  image sur Pokémon**, **−18 % sur Street Fighter Alpha 3** :
  - lectures mémoire en ligne : une table de pointeurs « biaisés »
    (r13) donne l'octet en 6 instructions pour EWRAM, IWRAM, VRAM et ROM,
    sans appel C ;
  - écritures en ligne pour EWRAM / IWRAM / VRAM (16 et 32 bits), avec le
    contrôle du code recompilé à invalider ;
  - LDM / STM et PUSH / POP en un bloc quand tous les mots sont dans la
    même page ;
  - boucles d'attente (lecture d'un registre jusqu'à un changement)
    détectées à la traduction : le temps restant est sauté d'un coup ;
  - rendu des plans en -O3 et chemin rapide pour les tuiles 4 bpp ;
  - les deux traducteurs compilés en -Os : 240 Ko de RAM rendus au tas
    (il faut ~430 Ko d'un bloc pour un save state).
  Résultats identiques à l'avant (qemu-sh4 : mêmes images et mêmes RAM
  sur 1800 images des deux jeux, tests jsmolka arm / thumb / memory).
- Pas encore testé : la carte SD (donc les miniatures des states et les
  gros zips), le vibreur, l'horloge, la vraie console.

## Prochaines étapes

1. Mesurer la vitesse sur vraie console.
2. Effets de couleur (render_w_effects, ~15 % dans Street Fighter) et
   drapeaux gardés en registres dans le recompilateur.
3. Rendu des plans et sprites par le PVR (comme dans snes-dc).

## Licences

gpSP : GPL v2. Interface Super Famicast / snes-dc : GPL v2. BIOS libre de
gpSP : voir `core/gpsp/bios/`. L'ensemble est distribué sous GPL v2.
