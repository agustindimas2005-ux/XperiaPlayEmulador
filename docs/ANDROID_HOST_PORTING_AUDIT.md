# Auditoría del host Android de DuckStation

## Hallazgo importante

La revisión del árbol GPLv3 fijado en `StillJC/duckstation-gpl-archive` (`00634f68cc0fc187068c9df08a4ea3564938c60a`) confirma que contiene el núcleo y los backends EGL/OpenGL, pero no contiene el frontend Android ni una implementación de host Android lista para compilar.

Se encontró una referencia Android histórica independiente:

- Repositorio: https://github.com/gfhhhg/duckstation-android
- Licencia declarada: GPL-3.0
- Base declarada: DuckStation `81da9be`, 2021-06-07
- Contiene `android/app/src/cpp/android_host_interface.*`, `android_settings_interface.*`, `android_controller_interface.*`, `opensles_audio_stream.*` y un frontend Java Android completo.

Esta referencia demuestra que el camino nativo Android es viable y ofrece implementaciones de referencia para JNI, ANativeWindow/EGL, audio OpenSL ES, configuración y entrada. **No se debe copiarla directamente como si fuera compatible**: su API es de 2021 y el núcleo seleccionado es de 2024. Hay diferencias importantes en las clases Host/VM, renderizador y ciclo de vida.

## Auditoría del frontend actual

La rama todavía contiene un puente Libretro/SwanStation en:

- `app/src/main/cpp/native-lib.cpp`: declara tipos `retro_*`, registra callbacks Libretro, carga el core mediante `dlopen()`, y ejecuta `retro_init/retro_run/retro_load_game/retro_serialize`.
- `app/src/main/java/com/tuempresa/ps1emu/MainActivity.kt`: construye la ruta `libswanstation.so` y la pasa a `startEmulatorCore()`.
- `app/src/main/cpp/CMakeLists.txt`: compila el puente Libretro junto al renderizador GLES propio.

El audio OpenSL ES y el renderizador GLES propios pueden servir como componentes de plataforma si se adaptan a las interfaces de DuckStation; no son en sí dependencias Libretro. No deben eliminarse a ciegas.

## Plan de portación requerido

1. Crear un target CMake nativo Android que incorpore el árbol DuckStation GPLv3 fijado, su biblioteca `core`, `common` y `util`, y los backends EGL/OpenGL requeridos.
2. Resolver las dependencias CMake de Android. El archivo `DuckStationDependencies.cmake` de esta revisión todavía solicita SDL2 y DiscordRPC sin condicionar esas búsquedas a Android; la compilación ARM64 actual no puede darse por válida hasta corregir y probar esta configuración.
3. Portar el host Android de referencia a las APIs del commit 2024, sin importar clases antiguas incompatibles.
4. Sustituir el puente Libretro por JNI que inicialice el host, cree la superficie, arranque BIOS/disco con `SystemBootParameters`, gestione el hilo de emulación y cierre de forma segura.
5. Conectar entrada DualShock, audio, estados, memory cards, directorios y preferencias.
6. Reemplazar en Kotlin la ruta `libswanstation.so` por la API JNI directa de DuckStation.
7. Añadir pruebas de compilación y de ejecución. Solo entonces retirar el puente viejo y sus archivos que ya no tengan uso.

## Estado honesto

Este documento registra la auditoría y la referencia de host. Todavía no se ha sustituido el JNI, no se ha integrado el core en el target Android, no se ha validado la configuración CMake y no existe un APK DuckStation funcional. No borrar el backend actual hasta que el nuevo puente compile y arranque un juego real.
