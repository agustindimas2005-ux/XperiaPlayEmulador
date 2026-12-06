# PS1 Emulator

Emulador Android dedicado a PlayStation 1, con SwanStation como único núcleo Libretro.

La rama experimental `ps1-swanstation-clean-rebuild` conserva las funciones de interfaz y ajustes ya desarrolladas mientras elimina componentes de motores anteriores y el modo Xperia OS.

La fuente de SwanStation se fija y compila desde el repositorio oficial de Libretro durante GitHub Actions.


## Nueva migración experimental

La rama `duckstation-gplv3-rebuild` inicia la sustitución completa de SwanStation/Libretro por DuckStation basado en su último código GPLv3. Conserva la interfaz Android PS1 existente y documenta el contrato de integración nativa. El núcleo todavía no está integrado ni se ha generado un APK con DuckStation.

Consulta [docs/DUCKSTATION_GPLV3_MIGRATION.md](docs/DUCKSTATION_GPLV3_MIGRATION.md) para ver la fuente fijada, arquitectura, fases y condiciones de prueba.
