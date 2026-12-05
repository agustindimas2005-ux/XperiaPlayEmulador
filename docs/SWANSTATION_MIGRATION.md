# Migración experimental a SwanStation

## Estado

Esta rama parte de `xperia-custom-gpu-engine` (commit `1722998b19b024a52fda5036a60ab9086ee880d8`). No modifica `main` ni `stable-build-167`.

Se eligió SwanStation, el core Libretro derivado de DuckStation, porque la aplicación ya carga cores Libretro y SwanStation expone la opción `swanstation_GPU_ResolutionScale` con valores 1x, 2x, 3x, 4x y 5x. Fuente fijada para esta fase: `libretro/swanstation@631f0fb31b809e0f889d7c551fe695788e39c1d3`.

## Bloqueador de integración que no se debe ocultar

El host Android actual solo consume fotogramas de vídeo por CPU mediante `retro_video_refresh_t` y los presenta con su propio renderer GLES. No implementa la negociación Libretro de contexto gráfico por hardware (`RETRO_ENVIRONMENT_SET_HW_RENDER`, callbacks de contexto, framebuffer/proc-address y ciclo de vida EGL). Por tanto, reemplazar el .so y mostrar un selector 1x–5x ahora sería engañoso: no garantizaría que el renderer de hardware de SwanStation se active ni que el escalado interno se aplique.

## Fases

1. Compilar el core SwanStation AArch64 desde el commit fijado y validar el ELF. Mantenerlo como artefacto separado mientras no esté integrado.
2. Adaptar el host Android para el contexto OpenGL ES solicitado por Libretro, con manejo correcto de creación, pérdida y destrucción de Surface/contexto.
3. Añadir el puente de opciones Libretro para las variables SwanStation y validar que el renderer activo sea hardware.
4. Sustituir el core de PS1, conservar ambas secciones de la aplicación, y reemplazar el ajuste binario antiguo por Resolución: Original, 2X, 3X, 4X y 5X.
5. Compilar APK, validar arranque/carga/entrada/audio/guardados y probar en el Xiaomi Mi 9. No declarar resueltos los artefactos negros de PCSX-ReARMed hasta comparar juegos reales.

## Precauciones

- La escala interna de SwanStation aumenta la resolución de VRAM del renderer hardware; no equivale a escalar uniformemente todos los elementos 2D/HUD.
- Algunos juegos pueden requerir 1x por compatibilidad.
- El core se construye desde código fuente fijado; no se descarga un binario precompilado.
- Esta fase no reemplaza todavía el core que usa el APK existente.


## Registro de automatización

El workflow `.github/workflows/build-swanstation-core.yml` compila el core AArch64 en Android NDK desde el commit fijado y publica el binario experimental junto con la fuente exacta. El artefacto se mantiene separado del APK hasta completar la integración EGL/Libretro.
