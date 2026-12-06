# Estado real de integración y compilación Android

Fecha de auditoría: 2026-12-06.

## Resultado

La rama `duckstation-gplv3-rebuild` todavía NO contiene una integración ejecutable de DuckStation ni un APK funcional. No se debe instalar ni presentar el APK de la interfaz existente como si ejecutara DuckStation.

## Bloqueadores verificados en el árbol actual

1. `MainActivity.kt` carga `native-lib`, pero al crear la superficie busca explícitamente `libswanstation.so` y llama a `startEmulatorCore(..., coreLibPath, ...)`.
2. `native-lib.cpp` es un host Libretro: busca símbolos `retro_init`, `retro_set_environment`, `retro_run`, `retro_load_game`, `retro_serialize`, etc. El core DuckStation C++ no exporta esa ABI Libretro.
3. `app/src/main/cpp/CMakeLists.txt` compila el host Libretro y el renderer GLES heredado; no compila ni enlaza los objetivos CMake `core`, `util` y `common` de DuckStation.
4. La revisión GPLv3 fijada en `StillJC/duckstation-gpl-archive` (commit `00634f68cc0fc187068c9df08a4ea3564938c60a`) no contiene el frontend Android que necesita el proyecto. El código Android histórico disponible está basado en APIs de 2021 y no puede copiarse directamente sobre el core de 2024.
5. El workflow `.github/workflows/build-duckstation-core.yml` no construye un APK ni un `.so` Android enlazable. Su configuración CMake también tiene que resolverse antes de que pueda considerarse una compilación válida: el módulo de dependencias del commit fijado solicita paquetes de escritorio de forma incondicional (por ejemplo SDL2 y DiscordRPC), aunque varias rutas de audio/entrada de escritorio se excluyan después para Android.
6. El repositorio no contiene Gradle Wrapper. Un CI de APK debe instalar/seleccionar Gradle explícitamente o añadir un wrapper verificado.
7. La configuración Android actual limita el APK a `arm64-v8a`, lo cual sí coincide con el Snapdragon 855 del dispositivo de destino.

## Trabajo necesario antes de producir un APK real

- Crear un Android HostInterface para el commit GPLv3 fijado, no una capa Libretro falsa.
- Inicializar y cerrar el core en un hilo de emulación con ciclo de vida seguro.
- Conectar `ANativeWindow`/EGL y el renderer OpenGL ES, y verificar presentación en Surface recreada.
- Conectar audio Android de baja latencia, entrada táctil/controlador, vibración, BIOS, juegos, tarjetas de memoria, guardados y estados.
- Mapear cada ajuste de la interfaz a una opción real de DuckStation. Los shaders/XVEE y el ecualizador necesitan implementación de frontend; no deben mostrarse como funcionales hasta estar conectados.
- Resolver las dependencias CMake Android y producir una biblioteca compartida ARM64 enlazada con los objetivos reales de DuckStation.
- Integrar esa biblioteca en Gradle, construir el APK y ejecutar pruebas de arranque, carga de juegos, vídeo, audio, controles, guardado/carga y reinicio en Android 10.
- Publicar el código fuente correspondiente y los avisos GPLv3 junto con cualquier binario distribuido.

## Criterio de aceptación

Solo se marcará como compilado cuando una ejecución de CI haya terminado correctamente, el artefacto APK exista y se haya verificado que contiene la biblioteca nativa DuckStation (no `libswanstation.so`). Solo se marcará como funcional después de probarlo en un dispositivo Android real. La compilación del frontend por sí sola o un `libcore.a` aislado no cumplen ese criterio.

## Protección de la rama estable

Todo este trabajo debe permanecer en `duckstation-gplv3-rebuild`. No modificar `stable-build-167`.
