# VitaKoel

[English](README.en.md) · **v1.0.1** · [![PS Vita](https://img.shields.io/badge/PS%20Vita-003791?style=flat&logo=PlayStation)](https://www.rinnegatamante.eu/vitadb/#/info/2264)

VitaKoel est un client homebrew indépendant qui permet d’écouter sur PS Vita la musique d’un serveur [Koel](https://github.com/koel/koel) auto-hébergé. Parcourez les titres au toucher, retrouvez un titre avec le clavier de la console et lancez la lecture en Wi-Fi.

> [!IMPORTANT]
> **Ce projet est vibecodé.** Une grande partie du code a été produite avec l’aide d’une IA à partir de demandes en langage naturel. Des erreurs peuvent subsister, notamment sur console. Cette version est expérimentale. La version 1.0.1 a été compilée avec VitaSDK et a été testée sur PC et PS Vita.

![Accueil de VitaKoel avec les écoutes récentes et les derniers albums](docs/accueil.png)

*Simulation PC en 960 × 544 avec des données fictives. Les vinyles remplacent les pochettes absentes.*

## Installation et première écoute

Prévoyez une PS Vita capable d’exécuter des homebrews, VitaShell, une connexion Wi-Fi et un serveur Koel accessible en HTTPS avec un certificat reconnu. Vérifiez que le profil Koel propose [Subsonic](https://docs.koel.dev/usage/subsonic).

1. Transférez le VPK disponible sur la page [Releases](https://github.com/MakeInLab/VitaKoel/releases), sur la console. Ou bien téléchargez le sur [VitaDB](https://www.rinnegatamante.eu/vitadb/#/info/2264). Si vous voulez build le VPK, suivez la section [Compilation](#compilation).
2. Ouvrez le VPK dans VitaShell pour l’installer. La version 1.0.1 conserve l’identifiant `VKEL00001` et réutilise la connexion enregistrée depuis la version 0.9.1. La révision interne du paquet Vita est `01.01`.
3. Dans **Paramètres**, saisissez l’adresse finale de Koel, par exemple `https://musique.example.org/koel`. Omettez `/api`, `/rest` et tout ce qui suit un `#`.
4. Sélectionnez **E-mail et mot de passe**, puis **Se connecter**. Saisissez le code de double authentification si Koel le demande. Le mode **Clé Subsonic** donne accès aux listes et à la lecture. L’accueil personnalisé nécessite une session Koel avec les identifiants.
5. Choisissez un titre et appuyez sur **Croix**. Pour vérifier la sortie audio sans serveur, appuyez sur **Carré** quand le lecteur est à l’arrêt. Trois notes doivent retentir.

Le réglage **Langue** prend effet immédiatement. **Système** suit la langue de la console au lancement, avec l’anglais par défaut pour les langues non prises en charge. **Français** et **English** permettent de choisir une langue fixe. Le réglage est conservé même sans compte mémorisé.

<details>
<summary>Voir les paramètres</summary>

![Paramètres de langue et de connexion](docs/parametres.png)

</details>

## Navigation et lecture

L’accueil reprend huit rubriques de Koel, dont les écoutes récentes, les recommandations et les nouveautés. Touchez le titre d’une rubrique pour ouvrir sa liste. Les résultats dépendent de l’historique disponible sur le serveur.

| Commande | Fonction |
| --- | --- |
| Croix directionnelle ou stick gauche | Naviguer. À gauche, ouvrir **Explorer** depuis le bord du contenu. À droite dans le menu, retrouver la page ouverte. |
| Croix | Ouvrir la rubrique surlignée, valider ou lire le morceau choisi. |
| Écran avant | Toucher un élément, faire glisser la liste ou déplacer le curseur vertical à droite. |
| Balayage horizontal | Parcourir une rangée de l’accueil ou changer de page dans une liste paginée. |
| **Rechercher** en haut de l’écran | Ouvrir le clavier. La commande est aussi accessible en remontant depuis la première ligne. |
| Carré | Mettre en pause ou reprendre, même après avoir changé de page. |
| L / R | Passer à la piste précédente ou suivante pendant la lecture. |
| Barre de lecture ou stick droit horizontal | Choisir une position au toucher ou par pas de cinq secondes. Relâcher pour valider. |
| Rond | Revenir, annuler un chargement ou arrêter la lecture depuis une page principale. |
| Triangle | Actualiser, modifier la recherche ou réessayer la connexion enregistrée dans Paramètres. |
| PS | Revenir au LiveArea pour fermer l’application. |

Le curseur s’affiche dès qu’une liste dépasse cinq lignes. Dans **Bibliothèque**, **Albums** et les listes complètes de recherche, il représente la page chargée, qui contient jusqu’à 50 entrées. Les flèches près du numéro de page donnent accès aux autres pages.

VitaKoel affiche les pochettes des albums, des titres ainsi que les images des artistes en **AVIF, JPEG, PNG et WebP**. Le lecteur charge les images visibles une par une. La limite est de 2 Mio par fichier et de 2 048 × 2 048 pixels pour l’AVIF.

La pochette d’un album ou le portrait d’un artiste se fond dans la partie droite de la bannière. Le vinyle reste visible pendant le chargement et si l’image est absente ou illisible.

<details>
<summary>Voir un exemple de bannière d’album</summary>

![Page de l’album fictif Reflets avec sa pochette à droite](docs/album.png)

</details>

<details>
<summary>Voir un exemple de bannière d’artiste</summary>

![Portrait du groupe fictif Studio Minuit dans la bannière au-dessus de ses albums](docs/artiste.png)

</details>

### Rechercher

Saisissez un nom ou un titre dans **Rechercher**. Les trois rubriques **Morceaux**, **Artistes** et **Albums** affichent chacune jusqu’à trois résultats. Sélectionnez un morceau pour le lire, un artiste pour parcourir ses albums ou un album pour voir ses titres.

Si une rubrique contient davantage de résultats, touchez **Tout voir** ou balayez la rangée vers la gauche. Avec les boutons, allez à droite après le troisième résultat et validez avec **Croix**. **Rond** revient à l’aperçu en conservant la sélection. **Triangle** permet de modifier la recherche.

<details>
<summary>Voir les résultats d’une recherche</summary>

![Recherche de Minuit avec les morceaux, les artistes et les albums correspondants](docs/recherche.png)

</details>

### Reprendre l’écoute entre Koel Web et la Vita

Utilisez le même compte Koel sur les deux appareils. Avec Koel 10.0.0, la file, le titre et sa position se synchronisent en arrière-plan.

**De Koel Web vers la Vita**

Mettez le morceau en pause dans le navigateur, puis ouvrez VitaKoel. Retrouvez la liste dans **Explorer → File de lecture** et le morceau en pause à la dernière seconde enregistrée. Appuyez sur **Carré** ou touchez **Lecture** pour reprendre. La Vita vérifie la file toutes les 30 secondes. Appuyez sur **Triangle** depuis l’accueil ou la file pour l’actualiser immédiatement. Pendant la lecture, la Vita conserve le morceau en cours et sa position, même si la liste change sur le Web.

**De la Vita vers Koel Web**

Lancez un titre ou utilisez **Aléatoire**. Dès que la lecture démarre, la nouvelle file remplace celle du même compte sur le Web, dans l’ordre choisi sur la Vita. Appuyez sur **Carré** pour mettre en pause. Laissez à la console quelques secondes de connexion avant de la mettre en veille. Ouvrez ou rechargez **Koel Web**, puis appuyez sur **Lecture**. VitaKoel envoie la position au début de la lecture, toutes les cinq secondes de progression, après un déplacement dans le morceau et à la pause.

<details>
<summary>Voir le lecteur en pause</summary>

![Morceau prêt à reprendre à 1 min 35 s sur la Vita](docs/reprise.png)

</details>

Si le titre en cours a été retiré de la file Web, il reste jouable. La lecture enchaîne ensuite sur la première piste de la file. En cas de lectures simultanées, le serveur conserve la dernière position reçue.

Avec une connexion par e-mail, VitaKoel envoie la liste à l’API native de Koel quand son ordre change. Les mises à jour de position sont indépendantes. Avec une clé seule, la reprise utilise les méthodes Subsonic `getPlayQueue`, `getSong` si le titre est hors de la file, et `savePlayQueue`. Dans ce mode, chaque envoi de position inclut la liste. VitaKoel suspend l’envoi au-delà de 990 entrées pour éviter de tronquer la file. En cas de problème réseau, la synchronisation reste silencieuse et la position peut être décalée.

### File de lecture et mode aléatoire

Lancez un titre pour écouter la suite de la liste à partir de cette position. Dans **Explorer → File de lecture**, le titre en cours apparaît en rose. Sélectionnez une ligne avec **Croix** ou touchez-la pour y passer. Les touches **L** et **R** suivent cet ordre, même si vous changez de page. La lecture s’arrête après le dernier morceau. Un court délai est possible entre les titres pendant l’ouverture du flux suivant.

Dans une **playlist**, un **album** ou la fiche d’un **artiste**, touchez **Aléatoire** ou appuyez sur **Haut** depuis la première ligne, puis sur **Croix**. La file s’ouvre et la lecture démarre. Chaque entrée est jouée une fois, y compris les doublons d’une playlist. Pour un artiste, VitaKoel rassemble les titres de ses albums et déduplique leurs identifiants. **Rond** annule ce chargement. Pour revenir à l’ordre normal, choisissez un morceau dans sa liste d’origine.

![File de lecture après le mélange d’une playlist](docs/file.png)

La [file de lecture](src/queue.hpp) reste en mémoire pendant la session. Dans la bibliothèque ou lors d’une recherche, la file synchronisée contient les morceaux de la page en cours, soit 50 titres au maximum, même si vous lancez la lecture depuis l’aperçu des résultats. La Vita charge et synchronise la page suivante quand la lecture y arrive. Une erreur de réseau ou de décodage interrompt l’enchaînement.

## Du serveur aux écouteurs

- [Le client réseau](src/koel.cpp) utilise libcurl avec Mbed TLS. L’API native de Koel fournit la connexion et l’accueil. Les requêtes Subsonic servent à parcourir la collection et à recevoir le flux original avec `format=raw`.
- [Le lecteur](src/player.cpp) conserve jusqu’à 12 Mio de données compressées dans un tampon circulaire en mémoire. Le réseau et le décodage fonctionnent sur des tâches distinctes. Les pages et les pochettes ont leurs propres requêtes.
- FFmpeg utilise `libavformat` pour identifier le flux et `libavcodec` pour le décoder. `libswresample` produit du PCM stéréo 16 bits à 48 kHz. La Vita envoie à `sceAudioOutOutput` des blocs de 1 024 échantillons par canal, soit environ 21 ms d’audio par bloc.
- Lorsque Koel fournit la durée, on peut avancer ou reculer, y compris en pause. Si le morceau entier est déjà en mémoire, le lecteur réutilise le tampon. Sinon, il redemande le flux et le parcourt jusqu’à la position choisie. Le délai dépend du Wi-Fi et de la taille du fichier.

Les tests PC couvrent **MP3, FLAC, WAV, Ogg Vorbis et AAC brut**. Les conteneurs M4A et MP4 ainsi que les redirections vers un stockage externe ne sont pas pris en charge. La sauvegarde du point de reprise n’ajoute pas d’écoute à l’historique.

## Données locales

Avec **Mémoriser** activé, [le module de sauvegarde](src/vault.cpp) chiffre ensemble l’adresse du serveur, la clé Subsonic et le jeton de session en AES-256-GCM dans `ux0:data/VitaKoel/config.json`. Le mot de passe et le code de vérification ne sont pas enregistrés. La préférence de langue est séparée dans `language.txt`.

La sauvegarde dépend de la console et de l’installation. Une personne ayant accès à la Vita déjà connectée peut utiliser le compte. Désactiver **Mémoriser** pour une connexion laisse la sauvegarde précédente en place. Ne partagez jamais les fichiers de configuration, clés ou jetons dans un rapport de bug.

## Compilation

Depuis la racine du projet, avec PowerShell et Docker Desktop en mode conteneurs Linux, lancez la commande suivante.

```powershell
.\build.ps1
```

[Le script](build.ps1) utilise l’image `vitasdk/vitasdk:2026.08` et met en cache le paquet `curl-mbedtls` et les sources de [libavif](https://github.com/AOMediaCodec/libavif) et [libaom](https://aomedia.googlesource.com/aom/). Un accès réseau est nécessaire pour les téléchargements initiaux. [CMake](CMakeLists.txt) vérifie les archives, compile les décodeurs puis produit `build/VitaKoel.vpk` dans un conteneur hors ligne.

### Tests sur PC

Sur Ubuntu 24.04, installez les dépendances puis lancez les tests depuis la racine du projet.

```sh
sudo apt install build-essential cmake curl bzip2 xz-utils python3 openssl ca-certificates \
  zlib1g-dev libzstd-dev ffmpeg libjsoncpp-dev libavformat-dev libswresample-dev \
  libturbojpeg0-dev libpng-dev libwebp-dev libavif-dev libavif-bin
export VK_TLS_PREFIX="$PWD/build/linux-tls"
sh tests/prepare-linux.sh
sh tests/run.sh
```

Les [tests](tests/check.cpp) utilisent des [serveurs HTTPS locaux fictifs](tests/mock.py), des images et des pistes générées temporairement. Aucun compte Koel réel n’est requis. Pour signaler un problème, précisez la version de VitaKoel, la version de Koel, le format audio, les gestes effectués et le message affiché, en masquant les informations privées.

Pour rejouer les tests de pagination avec AddressSanitizer et UndefinedBehaviorSanitizer, utilisez `VK_SANITIZE=1 sh tests/run.sh`. Le serveur local simule une bibliothèque de 213 titres, dont une dernière page de 13 titres.

## Crédits

Interface inspirée de [Koel Desktop](https://github.com/MakeInLab/Koel-Desktop-2.0). Développement avec [VitaSDK](https://vitasdk.org/), vita2d et [FFmpeg](https://ffmpeg.org/). Les polices Lato sont fournies avec leur [licence OFL](assets/OFL.txt). VitaKoel est un projet communautaire indépendant de Sony et de Koel.

## Licence

Le code original de VitaKoel est distribué sous [licence MIT](LICENSE).

Les bibliothèques, polices, illustrations et autres ressources tierces conservent leurs licences respectives. Par exemple, les polices Lato restent sous [SIL Open Font License](assets/OFL.txt). En cas de redistribution du VPK, consultez également les conditions propres aux composants inclus.
