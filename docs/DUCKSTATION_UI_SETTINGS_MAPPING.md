# Contrato de adaptación de la interfaz al backend DuckStation GPLv3

Esta tabla es el contrato de migración para `duckstation-gplv3-rebuild`. No se permite que la interfaz llame a funciones Libretro después de completar el adaptador DuckStation.

## Ajustes conservados y destino real

| Ajuste visible actual | Destino DuckStation / capa anfitriona | Estado de portabilidad |
|---|---|---|
| Resolución interna 1X–5X | `Settings::gpu_resolution_scale` en sección GPU; aplicar con `System::ApplySettings` | Directo |
| Filtro de texturas 3D | `Settings::gpu_texture_filter` | Directo, verificar opciones exactas del commit fijado |
| Filtro de sprites 2D | `Settings::gpu_sprite_texture_filter` | Directo |
| Relación de aspecto | `Settings::display_aspect_ratio`; el modo pantalla completa se resuelve en la Surface Android | Directo con adaptación de salida |
| Profundidad/color PS1 | `Settings::gpu_true_color`, `gpu_debanding`, `gpu_scaled_dithering`; la UI 16/24/32 bits no tiene correspondencia uno-a-uno y debe redefinirse sin prometer modos que el core no expone | Parcial: requiere ajustar semántica UI |
| Shaders FXAA/CRT/definición/saturación/niebla/PVM | Capa de postprocesado del frontend, idealmente `util/postprocessing`; no son opciones del core GPU | Requiere integrar shaders y cadena de postprocesado |
| XVEE | Shader personalizado/cadena de postprocesado del frontend | Requiere port específico y pruebas visuales |
| EQ de audio de 5 bandas | DSP en salida de audio Android, después de mezclar audio del core | Requiere conservar DSP del frontend |
| Limitador de audio | DSP en salida Android | Requiere conservar DSP del frontend |
| Guardado rápido / carga rápida | `System::SaveState` / `System::LoadState` | Directo tras crear host |
| Reiniciar juego | `System::ResetSystem` o ciclo de apagado/arranque según estado | Directo tras crear host |
| Controles táctiles / DualShock analógico | Adaptador Android de entrada -> `Controller` / `System::GetController` | Requiere mapear eventos y tipos de mando |
| Vibración | Retroalimentación háptica Android desde eventos de rumble del mando | Requiere callback host |
| Memoria de tarjeta | API de memory cards del core y rutas privadas de la app | Requiere inicializar configuración y persistencia por juego |
| BIOS y selección de juegos | `SystemBootParameters`, rutas de BIOS y carga de medios | Requiere host y validación de archivos |

## API de host requerida

El host Android deberá implementar al menos:

- Ciclo de vida: inicializar, arrancar, pausar, reanudar, detener y reiniciar.
- Rutas: BIOS, juegos, memory cards, estados, caché y configuración.
- Vídeo: Surface/EGL, crear contexto en el hilo correcto, presentar frames y reaccionar a pérdida/recreación de Surface.
- Audio: abrir salida Android, alimentar muestras, latencia y cierre seguro.
- Entrada: botones, sticks, multitouch y eventos de vibración.
- Configuración: `SettingsInterface` persistente; aplicar cambios sin reiniciar cuando el core lo permita.
- Errores: devolver estados y mensajes a Kotlin; no ocultar fallos de inicialización.

## Restricciones para el port

1. El `native-lib.cpp` actual es un frontend Libretro y contiene símbolos `retro_*` y carga dinámica de la biblioteca SwanStation. No debe enlazarse con DuckStation ni reutilizarse como si fuera una API nativa.
2. El backend nuevo debe compilar como una unidad distinta (por ejemplo `duckstation-android-host`) y exponer una API JNI propia. La sustitución de `native-lib.cpp` se hace solo cuando el host nuevo cubra las funciones necesarias.
3. El árbol GPLv3 fijado no incluye un frontend Android listo para copiar. El host Android debe portarse/adaptarse y no se puede afirmar que ya existe.
4. El core usa C++20 en esta revisión; el NDK/CMake y la configuración deben respetarlo.
5. Cualquier ajuste sin equivalente directo se conserva en la interfaz solo si se implementa en el host/renderizador o se etiqueta como no disponible. No se debe fingir que el core lo aplica.

## Pruebas mínimas para el primer APK integrado

- Arranque de BIOS y al menos un juego desde almacenamiento compartido.
- Audio continuo sin cortes y controles táctiles funcionales.
- Cambio de resolución, filtros, relación de aspecto y pausa/reanudación.
- Guardado/carga rápida y reinicio.
- Rotación/recreación de Surface sin bloqueo.
- Prueba prolongada de Chrono Cross con renderer hardware y registro de FPS/frametime/temperatura.
- Comparación de compatibilidad con el mismo juego, BIOS y configuración que el usuario utilizaba en SwanStation.

## Estado

La interfaz Kotlin y sus preferencias están presentes en la rama, pero el código nativo actual todavía es Libretro/SwanStation. Este documento especifica el contrato de adaptación; no afirma que la integración DuckStation ni el APK estén terminados.
