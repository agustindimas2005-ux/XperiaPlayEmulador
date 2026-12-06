# Estado real de integración y compilación Android

Fecha de auditoría: 2026-12-06.

## Resultado

La rama `duckstation-gplv3-rebuild` todavía NO contiene una integración ejecutable de DuckStation ni un APK funcional. No se debe instalar ni presentar el APK de la interfaz existente como si ejecutara DuckStation.

La arquitectura híbrida ya fue seleccionada y fijada en [DUCKSTATION_HYBRID_ANDROID_ARCHITECTURE.md](DUCKSTATION_HYBRID_ANDROID_ARCHITECTURE.md):
- Host Android histórico GPL-3.0: `gfhhhg/duckstation-android`, commit `dcc1e5d61355bca12574469aeb5624f093d2c1e0`, basado en el frontend upstream de 2021.
- Núcleo GPLv3: `StillJC/duckstation-gpl-archive`, commit `00634f68cc0fc187068c9df08a4ea3564938c60a`.

## Bloqueadores verificados en el árbol actual

1. `MainActivity.kt` carga `native-lib`, pero al crear la superficie busca explícitamente `libswanstation.so` y llama a `startEmulatorCore(..., coreLibPath, ...)`.
2. `native-lib.cpp` es un host Libretro: busca símbolos `retro_init`, `retro_set_environment`, `retro_run`, `retro_load_game`, `retro_serialize`, etc. El core DuckStation C++ no exporta esa ABI Libretro.
3. `app/src/main/cpp/CMakeLists.txt` compila el host Libretro y el renderer GLES heredado; no compila ni enlaza los objetivos CMake `core`, `util` y `common` de DuckStation.
4. El host Android de 2021 contiene JNI, `AndroidHostInterface`, hilo de emulación, EGL/superficie, entrada y audio OpenSL ES, pero sus APIs internas no coinciden necesariamente con las de 2024. Todavía no se ha portado.
5. El workflow `.github/workflows/build-duckstation-core.yml` no construye un APK ni un `.so` Android enlazable. La configuración CMake del núcleo también tiene que resolverse: el módulo de dependencias solicita paquetes que normalmente se usan en escritorio, incluyendo SDL2 y DiscordRPC.
6. El repositorio no contiene Gradle Wrapper. Un CI de APK debe instalar/seleccionar Gradle explícitamente o añadir un wrapper verificado.
7. La configuración Android actual limita el APK a `arm64-v8a`, lo cual coincide con el Snapdragon 855 del dispositivo de destino.

## Próximos hitos de implementación

1. Auditar las APIs reales del core 2024 que reemplazarán las clases del host 2021.
2. Crear el target CMake Android para `common`, `util` y `core`, condicionando correctamente dependencias de escritorio.
3. Portar un host JNI mínimo: inicialización/cierre, hilo de emulación y EGL/ANativeWindow.
4. Enlazar audio y controles; después conectar BIOS, juegos, memory cards y estados.
5. Adaptar la actividad Kotlin y mapear los ajustes actuales a opciones reales.
6. Compilar el APK ARM64 y probarlo en Android 10.

No borrar el host Libretro actual hasta que el nuevo target compile y supere pruebas básicas de arranque y presentación.

## Criterio de aceptación

Solo se marcará como compilado cuando una ejecución de CI termine correctamente, el artefacto APK exista y se verifique que contiene la biblioteca nativa DuckStation (no `libswanstation.so`). Solo se marcará como funcional después de probarlo en un dispositivo Android real. La compilación del frontend por sí sola o un `libcore.a` aislado no cumplen ese criterio.

## Protección de ramas

Todo este trabajo debe permanecer en `duckstation-gplv3-rebuild`. La rama `stable-build-167` debe permanecer intacta.
