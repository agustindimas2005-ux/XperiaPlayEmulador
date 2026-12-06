# PS1 Emulator

Emulador Android dedicado a PlayStation 1, con SwanStation como único núcleo Libretro.

La rama experimental `ps1-swanstation-clean-rebuild` conserva las funciones de interfaz y ajustes ya desarrolladas mientras elimina componentes de motores anteriores y el modo Xperia OS.

La fuente de SwanStation se fija y compila desde el repositorio oficial de Libretro durante GitHub Actions.

## Nueva migración experimental

La rama `duckstation-gplv3-rebuild` inicia la sustitución de SwanStation/Libretro por DuckStation GPLv3, conservando la interfaz Android existente.

La arquitectura elegida combina el **host Android nativo histórico de 2021** (JNI, superficie, entrada y audio) con el **núcleo GPLv3 de 2024**. El host antiguo se usará como referencia y deberá portarse a las APIs de 2024; no se copiará como si fuera directamente compatible. Los dos commits de origen están fijados y documentados.

- [Arquitectura híbrida Android 2021 + núcleo 2024](docs/DUCKSTATION_HYBRID_ANDROID_ARCHITECTURE.md)
- [Inventario de APIs del núcleo 2024 para el port Android](docs/DUCKSTATION_2024_ANDROID_API_INVENTORY.md)
- [Migración GPLv3 y fases](docs/DUCKSTATION_GPLV3_MIGRATION.md)
- [Auditoría del host Android](docs/ANDROID_HOST_PORTING_AUDIT.md)
- [Bloqueadores y criterios de aceptación del APK](docs/ANDROID_BUILD_BLOCKERS_AND_ACCEPTANCE.md)

**Estado:** arquitectura seleccionada; host todavía no portado, core todavía no enlazado y APK DuckStation todavía no generado. No instalar el APK de la interfaz actual creyendo que ya ejecuta DuckStation.
