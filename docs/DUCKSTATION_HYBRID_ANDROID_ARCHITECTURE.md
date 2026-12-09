# Arquitectura híbrida DuckStation Android 2021 + núcleo 2024

## Decisión adoptada

Se adopta una integración híbrida en esta rama experimental:

- **Host Android de referencia:** `gfhhhg/duckstation-android`, commit fijado `dcc1e5d61355bca12574469aeb5624f093d2c1e0`. El repositorio declara GPL-3.0 y está basado en el último frontend Android upstream de 2021 (`stenzek/duckstation` `81da9be`, 2021-06-07).
- **Núcleo objetivo:** `StillJC/duckstation-gpl-archive`, commit `00634f68cc0fc187068c9df08a4ea3564938c60a` (2024-09-01), seleccionado previamente por su licencia GPLv3.
- **ABI objetivo:** Android ARM64, API 29+, compatible con el Snapdragon 855 / Android 10 del dispositivo de prueba.

No se actualizará silenciosamente el pin de ninguno de los dos repositorios. El host de 2021 se usa como referencia de plataforma, no como un paquete que pueda copiarse sin cambios sobre el core de 2024.

## Componentes Android que se rescatarán del host

El CMake histórico crea `duckstation-native` y enlaza `android`, `frontend-common`, `core`, `common`, `glad` e `imgui`. La fuente incluye:

- `android_host_interface.*`: ciclo de vida, superficie y host JNI.
- `android_settings_interface.*`: lectura/escritura de ajustes.
- `android_controller_interface.*`: mandos y entrada.
- `opensles_audio_stream.*`: backend OpenSL ES opcional.
- Java `AndroidHostInterface`, `EmulationThread`, actividad y vistas táctiles.

Estos nombres y dependencias son una guía de auditoría; no se asume que las clases C++ ni sus firmas sigan existiendo en 2024.

## Secuencia de portación

1. Congelar y auditar las APIs 2024 de `Host`, `System`, `GPU`, audio, entrada, configuración y ciclo de vida.
2. Crear un target Android propio que compile `common`, `util` y `core` del commit 2024 sin habilitar frontends de escritorio.
3. Portar el host por capas: inicialización/cierre, hilo de emulación, EGL/ANativeWindow, audio, entrada y callbacks JNI.
4. Sustituir el contrato Libretro actual de `native-lib.cpp` por el nuevo host solo después de que el target DuckStation compile. Mantener el código anterior como respaldo hasta superar pruebas.
5. Adaptar la actividad Kotlin existente para invocar la API JNI DuckStation y conservar la interfaz/ajustes del proyecto.
6. Compilar APK ARM64 y verificar BIOS, carga de discos, vídeo, audio, controles, guardados, estados, tarjetas de memoria y recreación de Surface en Android 10.

## Riesgos técnicos conocidos

- La estructura de CMake 2024 contiene búsquedas de dependencias que originalmente esperan bibliotecas de escritorio (incluyendo SDL2, DiscordRPC, Freetype, WebP y otras). Deben condicionarse o sustituirse por dependencias Android reales; no se debe falsear su presencia con stubs.
- El host Android de 2021 se basa en APIs internas anteriores. Copiarlo sin adaptar nombres, clases y propiedad del hilo puede provocar errores de compilación o fallos de ciclo de vida.
- OpenSL ES es un backend legado. Se conservará inicialmente solo si la API 2024 permite conectarlo correctamente; de lo contrario se implementará el backend Android requerido por la revisión 2024.
- Las opciones actuales de la interfaz no deben mostrarse como funcionales hasta que cada una esté conectada a una API real del núcleo o a un postprocesador Android.
- El host histórico y el core 2024 deben conservar sus avisos/licencias y el código fuente correspondiente bajo GPLv3.

## Estado de esta decisión

Esta decisión fija la arquitectura y los pins. **No significa que el host ya esté portado, que el core esté enlazado ni que exista un APK funcional.** El siguiente hito verificable es el primer target CMake Android que compile el core 2024 junto a un host JNI mínimo. No retirar el host Libretro actual antes de ese hito.

## Protección de ramas

Todos los cambios se hacen exclusivamente en `duckstation-gplv3-rebuild`. La rama `stable-build-167` debe permanecer intacta.

## Primer trabajo de plataforma (2026-12-09)

Se añadió una base Android aislada en `app/src/main/cpp/duckstation_android_platform.{h,cpp}`:

- Gestión con referencias fuertes de `ANativeWindow`, para que la ventana nativa no quede liberada mientras EGL la utiliza.
- Dispatcher de tareas hacia el hilo CPU, con ejecución directa si ya se está en ese hilo y espera opcional para llamadas síncronas.
- El dispatcher expone `Pump()`; el futuro bucle VM debe registrarse con `SetCPUThread()` y bombear tareas en ese mismo hilo.

Se añadió `.github/workflows/build-android-app.yml` para compilar la aplicación y esta nueva capa con Android NDK/Gradle en cada cambio relevante.

**Límite de este hito:** esta capa todavía no llama a `Host::RunOnCPUThread`, no crea el dispositivo GPU DuckStation, no arranca `SystemBootParameters` y Kotlin sigue usando `libswanstation.so`. El APK que produzca el workflow es solo una validación del frontend actual y de la compilación de la capa nativa; no es todavía un APK DuckStation. El siguiente paso es implementar y enlazar los callbacks globales `Host::` del commit 2024 y el bucle CPU real antes de cambiar la actividad Kotlin.
