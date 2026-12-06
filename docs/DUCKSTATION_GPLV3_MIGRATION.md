# Migración limpia a DuckStation GPLv3

## Estado

Esta rama comienza desde la interfaz PS1-only existente y reemplazará el backend Libretro/SwanStation por una integración nativa basada en DuckStation. No se reutilizarán los parches ni el binario de SwanStation.

- Rama: `duckstation-gplv3-rebuild`
- Base de la interfaz: `ps1-swanstation-clean-rebuild` en `66b57ae4cd5687c5f73382a86aa3d8cca7a287ea`
- Rama estable protegida: `stable-build-167` (no modificar).
- Arquitectura objetivo: Android ARM64, NDK, JNI, Snapdragon 855 / Adreno 640.
- Núcleo de referencia: DuckStation anterior al cambio de licencia.

## Fuente y licencia fijadas

Repositorio de archivo: https://github.com/StillJC/duckstation-gpl-archive

Commit de código fijado (último commit anterior al cambio de licencia):
`00634f68cc0fc187068c9df08a4ea3564938c60a`

El commit siguiente `25bc8a64803df7e702db66e0f11d7b7d0fdc99f2` es el punto de transición identificado por el archivo histórico. La fuente fijada contiene la licencia GNU GPL versión 3. El workflow debe verificar el SHA exacto y la licencia antes de compilar; no debe seguir automáticamente la rama principal del archivo.

## Interfaz que se conserva

Se conserva la capa Android/Kotlin y se adapta cada ajuste a las APIs reales del nuevo backend:

- Selector de juegos y BIOS, controles táctiles y mapeo de botones.
- Resolución interna 1X–5X, relación de aspecto 4:3 / 16:9 / pantalla completa.
- Ajustes de color, filtrado de texturas, shaders y XVEE.
- Ecualizador de audio y limitador.
- Vibración, pantalla completa y preferencias.
- Guardado/carga rápida, reinicio y persistencia por juego.

Los controles no deben permanecer como opciones ficticias: si una opción no tiene equivalente real en DuckStation, se implementará en el frontend/renderizador propio o se indicará claramente como no disponible.

## Arquitectura de destino

1. Frontend Android Kotlin existente.
2. Adaptador JNI propio, sin API Libretro.
3. Capa de host Android que proporciona reloj, archivos, audio, entrada, vídeo, BIOS y directorios.
4. Núcleo DuckStation (CPU, GTE, GPU, CD-ROM, SPU, mandos y estados).
5. Presentación Android mediante superficie EGL/OpenGL ES o Vulkan según lo que permita el backend de GPU integrado.

## Fases

1. **Auditoría de interfaz y contrato JNI:** inventariar todos los ajustes persistidos y separar callbacks específicos de Libretro.
2. **Compilación aislada del núcleo:** compilar DuckStation para `arm64-v8a` con NDK y verificar arquitectura/dependencias.
3. **Adaptador mínimo funcional:** arrancar BIOS/juego, vídeo, audio, entrada y cierre sin interfaz nueva.
4. **Persistencia y funciones:** estados, memory cards, configuración por juego y reinicio.
5. **Mapeo gráfico:** resolución, renderer, filtros, shaders y relación de aspecto; validar cada ajuste en ejecución.
6. **Pruebas reales:** boot, audio, mandos, guardados y juegos problemáticos como Chrono Cross en el dispositivo objetivo.

## Condiciones de calidad

- No declarar un APK funcional hasta que el workflow lo compile y el usuario lo pruebe en Android.
- No afirmar que Chrono Cross u otros juegos están corregidos sin una prueba real.
- No mezclar estados ni configuraciones antiguas de SwanStation con estados DuckStation.
- Mantener la rama estable intacta.
- Distribuir el código fuente correspondiente y los avisos de licencia GPLv3 junto con cualquier APK compartido.
- Auditar licencias de dependencias y recursos individualmente; la licencia del núcleo no sustituye las de terceros.

## Situación actual

Solo se creó la rama de migración y se fijó la base técnica/documental. El núcleo todavía no está integrado, el JNI todavía conserva la interfaz Libretro anterior y no existe un APK DuckStation generado por esta rama.
