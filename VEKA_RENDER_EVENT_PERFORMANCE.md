# Temps de rendu Veka et de traitement des événements dans KrampusEngine

Mesures du 11 décembre 2026 sur `c1e582c`, en Debug sous Windows avec SFML 3, OpenGL et une RTX 3080. La scène `MainMenu` est en mode édition dans une fenêtre masquée de 1 600 × 900. Chaque scénario mesure 180 frames après 60 frames de chauffe. Les temps sont des durées observées sur le thread principal, qui peuvent inclure des attentes du pilote. Le Profiler compte `Editor` à l’intérieur de `Render` et mesure `Display` séparément.

## Render et Editor

| Scénario avec Veka 0.31.0 | Render | Editor | `veka_host_render` | Events |
|---|---:|---:|---:|---:|
| Scène seule, quatre mouvements de souris par frame | 0,96 | — | — | 0,13 |
| Éditeur au repos, Profiler fermé | 5,35 | 4,18 | 3,22 | 0,03 |
| Profiler visible et en pause, sans mouvement | 4,88 | 3,68 | 2,85 | 0,03 |
| Profiler visible et actif, sans mouvement | 10,37 | 8,98 | 6,50 | 0,03 |
| Même scénario, panneau actualisé à 10 Hz | 6,51 | 5,36 | 4,37 | 0,03 |
| `RigidbodyTest` inspecté, quatre mouvements, Profiler fermé | 16,65 | 15,74 | 12,46 | 5,95 |
| Même scénario, reconstruction au survol désactivée | 12,96 | 12,14 | 11,49 | 4,32 |
| `RigidbodyTest` inspecté, quatre mouvements, Profiler actif | 18,16 | 17,25 | 13,73 | 6,82 |

Valeurs médianes en ms par frame. Le rendu de la scène prend environ 1 ms. Le rendu Veka de l’interface complète atteint 13,73 ms en médiane et 17,71 ms au 95e percentile avec l’Inspector et le Profiler visibles pendant les mouvements de souris.

Le panneau Profiler prend 0,05 ms en médiane pour préparer les données. À chaque échantillon, l’intégration appelle `veka_host_refresh`, qui rappelle la construction de l’interface. L’essai à 10 Hz conserve la collecte à chaque frame et réduit le coût médian d’`Editor` de 3,62 ms. La reconstruction demandée quand le survol du Viewport change explique 3,60 ms supplémentaires dans l’essai avec l’Inspector et le Profiler fermé. [Actualisation du panneau](KEngine/Editor/Source/VekaUI/EditorLayer.cpp#L270) · [Survol du Viewport](KEngine/Editor/Source/VekaUI/Viewport.cpp#L68)

## Events

Avec l’Inspector visible, le Profiler fermé et quatre mouvements de souris par frame, `Events` prend 5,95 ms en médiane et 14,58 ms au 95e percentile. Les mesures suivantes sont cumulées par frame pour chaque appel instrumenté.

| Appel | Médiane | 95e percentile |
|---|---:|---:|
| Activation du contexte SFML par `window.setActive(true)` | 2,65 ms | 7,71 ms |
| Transmission à `veka_host_event` | 1,28 ms | 1,81 ms |
| Mise à jour du curseur, dont `veka_host_wants` et `veka_host_cursor` | 1,14 ms | 1,57 ms |

Reporter la mise à jour du curseur après le rendu pour les mouvements de souris fait passer `Events` de 5,95 à 4,47 ms dans l’essai. Le temps de `veka_host_event` reste autour de 1,28 ms. L’activation du contexte SFML est le poste le plus coûteux et peut inclure une attente liée au travail graphique déjà soumis. [Adaptateur d’événements et de curseur](KEngine/Editor/Source/VekaUI/EditorLayer.cpp#L163)

## Reproduction avec le SDK seul

Le test appelle l’API C de Veka depuis une fenêtre SFML, sans charger l’éditeur ni la scène. L’hôte contient une texture OpenGL, un graphique de 60 points et un tableau de 30 lignes et cinq colonnes. Le scénario de rendu signale la texture modifiée et actualise un point du graphique à chaque frame. Le scénario d’entrée livre quatre `VEKA_HOST_EVENT_KIND_POINTER_MOVED` à `veka_host_event` par frame.

| Mesure | Veka 0.30.0 | Veka 0.31.0 |
|---|---:|---:|
| Hôte minimal, rendu avec graphique actualisé (médiane / p95) | 3,05 / 4,37 ms | 2,82 / 4,29 ms |
| Hôte minimal, quatre mouvements par frame (médiane / p95) | 0,27 / 0,52 ms | 0,27 / 0,47 ms |
| Éditeur complet avec Inspector, quatre mouvements par frame, `veka_host_render` (médiane / p95) | 12,05 / 14,82 ms | 12,46 / 15,75 ms |

Avec Veka 0.31.0, l’hôte minimal réduit à la texture seule coûte 0,24 ms en médiane par rendu. Avec le graphique et le tableau stables et la texture modifiée, il coûte 1,94 ms. Sans invalidation, `veka_host_needs_frame` évite tout rendu après la chauffe.

La fréquence d’actualisation demandée par Krampus est la principale cause démontrée du surcoût. Le coût du rendu Veka augmente avec l’interface complète. Le test minimal ne reproduit pas 12 à 14 ms et la comparaison ne met pas en évidence de régression isolée du SDK entre les deux versions testées.

Les mesures brutes sont disponibles localement dans `Intermediate/VekaPerformanceDiagnostic/`. Le programme de mesure (`PerfApp.cpp`), la génération des sources instrumentées (`generate_perf.py`) et le résumé des CSV (`summarize_perf.py`) se trouvent dans `Intermediate/VekaDragRetest/`.

## Retest du 14 décembre 2026 avec Veka 0.46.0

Même scène, matériel et protocole. Les deux premières colonnes utilisent le même exécutable Krampus instrumenté, en remplaçant seulement le SDK et le plugin de dock. La troisième utilise le Krampus adapté au SDK 0.46.0 compilé à partir de la copie locale de Veka (`0218df4`). Les valeurs sont des médianes en ms par frame.

| Mesure | Krampus initial, SDK 0.31.0 | Krampus initial, SDK 0.46.0 | Krampus adapté, SDK 0.46.0 |
|---|---:|---:|---:|
| Hôte minimal, rendu avec graphique actualisé | 3,33 | 3,09 | — |
| Hôte minimal, quatre mouvements livrés à Veka | 0,28 | 0,29 | — |
| `Editor`, Profiler actif et souris immobile | 9,52 | 10,45 | 4,74 |
| `Editor`, Inspector ouvert et quatre mouvements, Profiler fermé | 15,66 | 17,73 | 6,28 |
| `Events`, Inspector ouvert et quatre mouvements, Profiler fermé | 5,30 | 6,02 | 2,10 |
| `Render`, Inspector et Profiler ouverts, quatre mouvements | 20,57 | 20,32 | 8,30 |
| `Editor`, Inspector et Profiler ouverts, quatre mouvements | 19,65 | 19,37 | 7,22 |
| `Events`, Inspector et Profiler ouverts, quatre mouvements | 7,42 | 6,96 | 1,91 |
| `veka_host_render`, Inspector et Profiler ouverts, quatre mouvements | 15,47 | 15,51 | 6,09 |

Le Viewport réutilise le repaint déjà demandé par la texture pour dessiner les guides au survol. Le Profiler conserve la collecte à chaque frame et actualise sa propre vue à 10 Hz avec `veka_view` et `veka_shared_changed`. Krampus réutilise le contexte SFML actif et met à jour le curseur une fois par frame. Dans le scénario avec Inspector et Profiler, le 95e percentile passe de 23,50 à 18,21 ms pour `Editor` et de 10,85 à 3,03 ms pour `Events` avec le même SDK. `veka_host_event` passe de 1,44 à 1,42 ms en médiane.

Les CSV de cette comparaison se trouvent dans `Intermediate/VekaPerformanceDiagnostic/repeat-031/`, `repeat-046-sdk/` et `repeat-046-adapted/`.

## Déplacement du Profiler flottant

Le panneau est un overlay interne de `veka/dock`, de 900 × 545 points, dans l’éditeur SFML/OpenGL de 1 600 × 900. Le banc appuie sur la barre du panneau, livre 16 mouvements circulaires par image, puis relâche. Le contrôle livre les mêmes mouvements avec le bouton relâché. Les mesures couvrent 120 images après 60 images de chauffe. Un second programme utilise uniquement SFML et le SDK C de Veka, avec `dock.Space`, un graphique et un tableau de 30 lignes.

| Scénario | `Events` | Appels `veka_host_event` | `Editor` |
|---|---:|---:|---:|
| Krampus, Profiler actif, déplacement | 92,12 ms | 84,63 ms | 9,68 ms |
| Krampus, Profiler en pause, déplacement | 72,22 ms | 66,16 ms | 4,66 ms |
| Hôte minimal, Veka 0.31.0, survol puis déplacement | — | 1,31 → 16,09 ms | — |
| Hôte minimal, Veka 0.46.0, survol puis déplacement | — | 1,39 → 17,48 ms | — |

En envoyant 256 mouvements avant chaque rendu pendant six images, Krampus atteint un pic de **1 660,08 ms dans `Events`**. Les médianes de cette série sont de 1 542,93 ms dans `Events`, 1 404,42 ms dans `veka_host_event` et 11,67 ms dans `Editor`. Le sondage SFML prend 3,51 ms par image en médiane et l’écriture du layout 0,01 ms. Ce scénario reproduit l’ordre de grandeur du pic de 1 608 ms signalé par l’utilisateur.

Le coût principal se reproduit dans le dock Veka seul. `on_overlay_drag` écrit la position dans l’état `moving` à chaque mouvement. `dock.Space` lit cet état dans sa construction et recalcule les zones et overlays. Avant de traiter l’événement suivant, `Surface::handle_event` appelle `frame()` si l’arbre est invalide pour maintenir le hit-test à jour. Le dock peut donc reconstruire l’arbre plusieurs fois entre deux rendus. Les nombreux contrôles et cellules du Profiler dans Krampus augmentent le coût de chaque passage. Voir `plugins/dock/src/lib.rs` aux lignes 623 et 804, et `crates/veka-ui/src/surface.rs` à la ligne 858 dans Veka 0.46.0 (`0218df4`).

Les mesures sont disponibles dans `Intermediate/VekaFloatingProfilerDiagnostic/`. `before/` contient le test avec le Profiler en pause, `verified-031/` et `verified-046/` le comparatif de l’hôte minimal, et `verified-editor/` les essais avec Krampus. Le banc SFML/Veka autonome se trouve dans `Intermediate/VekaDragRetest/DockPerf.cpp`.

## Retest du 18 décembre 2026 avec Veka 0.49.0 et le correctif 0.46.2

Les mêmes exécutables SFML/OpenGL ont comparé le SDK et le plugin de dock 0.46.0 (`0218df4`), la branche principale 0.49.0 (`fa5a076`) et la branche corrective 0.46.2 (`6f2ec9f`). Chaque essai standard compte 120 images mesurées après 60 images de chauffe. Le test à 256 mouvements compte six images mesurées. Le panneau se déplace jusqu’à la même position dans les trois essais du dock seul.

| Mesure en ms par image | 0.46.0 | 0.49.0 | 0.46.2 avec correctif |
|---|---:|---:|---:|
| Dock seul, traitement de 16 mouvements pendant le déplacement, médiane | 17,87 | 16,80 | 0,08 |
| Krampus, `Events` pendant le déplacement à 16 mouvements, médiane / p95 | 79,30 / 92,39 | 73,93 / 79,58 | 4,97 / 6,96 |
| Krampus, `Editor` pendant le même déplacement, médiane | 8,72 | 8,31 | 5,45 |
| Krampus, pic dans `Events` à 256 mouvements | 1 265,21 | 1 240,72 | 15,61 |

Le gel persistait avec la branche principale 0.49.0. Le correctif `418d5ea` de la branche `fix/event-performance` maintient le hit-test des mouvements sur la géométrie de la dernière image et reporte la reconstruction au rendu. Les CSV, journaux et captures de ce retest sont dans `Intermediate/VekaPerfUpstream/bench-*/`.

## Retest avec Veka 0.51.0

Veka 0.51.0 (`0bc6249`) inclut le correctif intégré à la branche principale dans la PR nº 154. Le même banc SFML/OpenGL confirme que le panneau reste déplaçable et arrive à la même position dans l’hôte minimal.

| Mesure en ms par image | 0.49.0 | 0.51.0 |
|---|---:|---:|
| Dock seul, traitement de 16 mouvements pendant le déplacement, médiane | 16,80 | 0,09 |
| Krampus, `Events` pendant le déplacement à 16 mouvements, médiane / p95 | 73,93 / 79,58 | 5,87 / 10,85 |
| Krampus, `Editor` pendant le même déplacement, médiane | 8,31 | 6,54 |
| Krampus, pic dans `Events` à 256 mouvements | 1 240,72 | 24,48 |

Les CSV, journaux et captures sont dans `Intermediate/VekaPerfUpstream/bench-main051/`.
