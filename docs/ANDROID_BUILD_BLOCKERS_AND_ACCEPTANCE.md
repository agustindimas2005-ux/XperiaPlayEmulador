# Estado real de integración y compilación Android

Fecha de auditoría: 2026-12-06.

## Resultado

La arquitectura híbrida ya está fijada y se preparó un primer pipeline reproducible para compilar el **núcleo estático 2024** como ARM64 Android. Esto todavía NO es una integración ejecutable de DuckStation ni un APK funcional.

## Fuentes fijadas

- Host Android histórico GPL-3.0: `gfhhhg/duckstation-android`, commit `dcc1e5d61355bca12574469aeb5624f093d2c1e0`, basado en el frontend upstream de 2021.
- Núcleo GPLv3: `StillJC/duckstation-gpl-archive`, commit `00634f68cc0fc187068c9df08a4ea3564938c60a`.
- vcpkg: commit `0e54c56a29db185d784a3afeb864b8ca822c1866`, con baseline fijado en `vcpkg.json`.

## Trabajo de implementación guardado

1. `scripts/prepare-duckstation-android.py` aplica cambios limitados al árbol de origen fijado: evita buscar SDL2, DiscordRPC, CURL y Libbacktrace en Android, y no añade Cubeb al build Android. No cambia el código del emulador.
2. `vcpkg.json` declara dependencias nativas ARM64 Android: cpuinfo, FreeType, JPEG, PNG, lunasvg, WebP, SoundTouch, zlib y zstd. SoundTouch se solicita sin la característica DLL, porque el triplet Android usa bibliotecas estáticas.
3. `.github/workflows/build-duckstation-core.yml` instala NDK 26.1, vcpkg fijado, aplica los ajustes CMake, configura Android API 29 / arm64-v8a e intenta compilar el objetivo `core`.
4. El artefacto esperado de ese workflow es `libcore.a` más la fuente y el script de preparación. Ese artefacto por sí solo no es instalable ni ejecuta juegos.

## Estado de CI y bloqueadores abiertos

1. La ejecución `47673948755` falló en vcpkg antes de descargar/configurar DuckStation. El registro identificó que `soundtouch[soundtouchdll]` no está soportado para `arm64-android`. Se corrigió `vcpkg.json` para solicitar SoundTouch sin esa característica. La corrección aún debe confirmarse con una nueva ejecución exitosa.
2. `MainActivity.kt` sigue esperando `libswanstation.so` y el contrato Libretro antiguo.
3. `native-lib.cpp` sigue implementando `retro_*`; DuckStation C++ no ofrece esa ABI.
4. Todavía no se creó el host JNI 2024 ni el target compartido `duckstation-native`.
5. El host Android de 2021 utiliza `CommonHostInterface` y otras clases de una arquitectura anterior que no existen con el mismo contrato en 2024. Se deben portar sus responsabilidades a las funciones globales `Host::` y APIs `System::` de 2024.
6. No existe todavía un workflow que enlace el core, el host JNI y produzca APK.
7. Audio, EGL/ANativeWindow, controles, vibración, BIOS, juegos, tarjetas de memoria, guardados y los ajustes de la interfaz aún no están conectados al nuevo core.

## Próximos hitos obligatorios

1. Obtener y corregir el resultado real de CI del target `core`, resolviendo cada error que aparezca.
2. Crear el target `duckstation-native` y portar un host JNI mínimo: inicialización/cierre, hilo de emulación, configuración base y EGL/ANativeWindow.
3. Conectar audio Android y controles.
4. Portar la carga de BIOS/discos, memory cards, save states y ajustes.
5. Adaptar la actividad Kotlin al contrato JNI nuevo sin perder la interfaz existente.
6. Añadir Gradle/CI para generar APK ARM64.
7. Probar el APK en Android 10 y verificar un juego real.

No borrar ni reemplazar el host Libretro actual hasta que el nuevo target compile y supere pruebas de arranque y presentación.

## Criterio de aceptación

Solo se marcará como compilado el core cuando Actions termine correctamente y publique `libcore.a`. Solo se marcará como APK cuando exista un artefacto APK que contenga la biblioteca JNI DuckStation (no `libswanstation.so`). Solo se marcará como funcional después de probar BIOS, juego, vídeo, audio, controles y guardado en un dispositivo Android real.

## Protección de ramas

Todo el trabajo permanece en `duckstation-gplv3-rebuild`. La rama `stable-build-167` debe permanecer intacta.
