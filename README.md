# JellyPass

Gestionnaire de mots de passe chiffré (façon KeePassXC) en Qt 6 / C++20, avec une
catégorie **Jellyfin** qui crée et gère directement les comptes sur votre serveur.

## Compilation

Dépendances : Qt 6 (Widgets, Network, Svg, DBus), Botan 3, CMake.

```sh
./build.sh              # compile en Release
./build.sh run          # compile et lance
./build.sh install      # installe dans ~/.local/bin
./build.sh clean debug  # recompile tout en Debug
```

`cmake --install` installe aussi l'entrée de menu (`jellypass.desktop`), l'icône et le type MIME
des bases `.jpdb` (ouverture par double-clic).

Sur Packarch : `sudo pacman -S jellypass` (dépôt `[packarch]`).

## Sécurité

Toute la cryptographie est confiée à **Botan 3**.

- Clé maîtresse dérivée du mot de passe maître par **Argon2id** (1 Gio, 3 passes, 4 fils, sel aléatoire ;
  moins de mémoire, jusqu'à 256 Mio, si l'ordinateur n'en a pas assez à la création).
- Base chiffrée par une **cascade triple** de chiffrements authentifiés, de l'intérieur vers l'extérieur :
  **XChaCha20-Poly1305**, **AES-256/GCM** et **Serpent-256/GCM**. Les trois doivent être cassés pour lire la base.
- Chaque couche a sa propre clé et son propre nonce, dérivés de la clé maîtresse par HKDF-SHA-512 avec un sel de
  256 bits **tiré à chaque enregistrement** : jamais deux fois la même clé avec le même nonce. L'en-tête est authentifié
  par chaque couche.
- Les bases des anciens formats (XChaCha20-Poly1305 seul : JellyPass 0.1 ; Serpent-256 seul : 0.2) sont converties
  automatiquement à leur ouverture : le fichier d'origine est d'abord copié en `<base>.jpdb.v1-xchacha20.bak` ou
  `<base>.jpdb.v2-serpent.bak`, puis la base est réécrite avec une nouvelle clé maîtresse.
- À la création ou au changement du mot de passe maître, sa robustesse est estimée (zxcvbn) ; un mot de passe
  faible déclenche un avertissement, sans être interdit.
- Écriture atomique (`QSaveFile`), fichier en `0600`, enregistrement automatique après chaque modification.
  Si l'écriture échoue pendant l'édition, le formulaire conserve la saisie et ses pièces jointes.
  Le bouton **Réessayer** permet de les enregistrer une fois le problème résolu.
- Clé en mémoire protégée (`Botan::secure_vector` : mémoire verrouillée, effacée à la libération), core dumps désactivés.
- Verrouillage automatique après 10 min d'inactivité, à la mise en veille de l'ordinateur et au verrouillage de la
  session ou de l'écran (signaux D-Bus de logind et des économiseurs d'écran) ; presse-papiers effacé après 20 s (et masqué de l'historique Klipper).

## Corbeille

« Envoyer à la corbeille » (Suppr) déplace l'entrée dans le groupe **Corbeille**, affiché en dernier.
Pour restaurer, glisser l'entrée vers un groupe. Dans la corbeille, Suppr supprime définitivement ;
clic droit sur la corbeille → **Vider la corbeille**. Supprimer un groupe envoie ses entrées à la corbeille.
La corbeille est exclue de la recherche et de la vue « Mots de passe ».

## Pièces jointes

Chaque entrée et chaque utilisateur Jellyfin (onglet « Pièces jointes ») peuvent contenir des fichiers
(bouton « Ajouter… » ou glisser-déposer dans la fenêtre de
l'entrée). Ils sont stockés **dans la base chiffrée**. « Ouvrir » écrit une copie déchiffrée dans
`$XDG_RUNTIME_DIR` (en mémoire, dossier privé), supprimée au verrouillage et à la fermeture.
Au-delà de 20 Mio par fichier, un avertissement s'affiche : la base est réécrite à chaque enregistrement.

## Jellyfin

1. Dans Jellyfin : *Tableau de bord → Clés API → +*.
2. Dans JellyPass : *Jellyfin → Configurer le serveur…* (adresse + clé, bouton « Tester »).
3. *Jellyfin → Ajouter un utilisateur…* : pseudo, nom réel, e-mail, mot de passe, notes, et
   choix des médiathèques. Le compte est créé sur le serveur puis ses droits appliqués.
3b. Si Jellyseerr est configuré (même fenêtre de configuration), l'utilisateur y est importé juste
   après la création du compte Jellyfin (sans qu'il ait besoin de s'y connecter) et son e-mail
   y est renseigné. En cas d'échec, nouvelle tentative au prochain enregistrement de l'utilisateur.
4. *Jellyfin → Synchroniser* (F5) importe les comptes existants du serveur.
   Elle impose aussi les restrictions ci-dessous à tous les comptes non administrateurs.
   Verrouiller le coffre, en ouvrir un autre ou modifier la connexion interrompt la synchronisation en cours.

Modifier un utilisateur lié met à jour son pseudo, son mot de passe et ses médiathèques sur le
serveur. Le nom réel, l'e-mail et les notes restent uniquement dans la base chiffrée.

À chaque création ou modification d'un compte lié, JellyPass impose toujours :
TV en direct désactivée (accès et gestion), SyncPlay désactivé, contrôle à distance des
appareils partagés désactivé.

## Recherche

La recherche (Ctrl+F) porte sur toute la base et sur **tous les champs, mot de passe compris**, sans
tenir compte des majuscules ni des accents. Préfixes : `titre:` `id:` `mdp:` `url:` `notes:` `groupe:`
`pj:` `nom:` `email:` ; `-mot` exclut, `"deux mots"` cherche l'expression exacte. Le bouton **?**
du champ affiche l'aide, Échap efface.

Les mots de passe sont affichés en clair dans les listes (colonne « Mot de passe ») et le panneau
d'informations ; *Affichage → Masquer les mots de passe* (ou clic droit sur la liste) les remplace par
`••••••••`. Les colonnes s'ajustent à leur contenu.

## Zone de notification

Fermer la fenêtre **cache JellyPass dans la zone de notification** au lieu de le quitter (réglage :
*Affichage → Rester dans la zone de notification à la fermeture*, coché par défaut). Un clic sur l'icône
affiche ou cache la fenêtre ; clic droit : verrouiller, quitter. *Base → Quitter* (Ctrl+Q) quitte vraiment.
Relancer JellyPass alors qu'il tourne déjà réaffiche sa fenêtre (une seule instance). Caché, il reste
soumis au verrouillage par inactivité, à la mise en veille et au verrouillage de l'écran. Sans zone de
notification (bureau qui n'en a pas), fermer la fenêtre quitte.

Le style des boutons de la barre d'outils (icônes seules, texte sous / à côté, texte seul) se règle
dans *Affichage* ou par clic droit sur la barre.

## Raccourcis

| Action | Raccourci |
|---|---|
| Nouvelle entrée / utilisateur | Ctrl+N |
| Nouvelle base | Ctrl+Maj+N |
| Modifier | Ctrl+E ou double-clic |
| Copier identifiant / mot de passe | Ctrl+B / Ctrl+C |
| Ouvrir l'URL | Ctrl+U |
| Rechercher | Ctrl+F |
| Verrouiller | Ctrl+L |

## Générateur de mots de passe

Le générateur provient de [Shredder](https://github.com/Antidote1911/shredder) (lui-même issu de
KeePassXC) : classes de caractères, mode avancé (caractères ajoutés/exclus, exclusion des caractères
ressemblants, mode hexadécimal) et estimation de la robustesse par **zxcvbn**. Le tirage aléatoire
utilise le générateur du système via Botan (`System_RNG`), comme dans Shredder.

Raccourcis dans le générateur : Ctrl+R régénère, Ctrl+Entrée ou Ctrl+S valide, Échap annule.

## Licence

Le code du générateur étant sous GPL-2/GPL-3 (KeePassXC), JellyPass est distribué sous **GPL-3**
(voir `LICENSE`). zxcvbn est sous licence MIT. Les icônes de groupes proviennent de
[Lucide](https://lucide.dev) 0.460.0 (licence ISC, voir `src/icons/groups/LICENSE-lucide`).
Le logo Jellyfin provient du projet [jellyfin-ux](https://github.com/jellyfin/jellyfin-ux)
(© contributeurs Jellyfin, licence CC BY-SA 4.0, voir `src/icons/groups/LICENSE-jellyfin`).
