# Inventario de APIs del núcleo DuckStation GPLv3 2024

Fuente inspeccionada: `StillJC/duckstation-gpl-archive` commit `00634f68cc0fc187068c9df08a4ea3564938c60a`. Este inventario evita escribir el puente JNI contra nombres de la API de 2021 que ya no existan.

## API del núcleo confirmada en los headers 2024

### Host y dispositivo gráfico — `src/core/host.h`

El host 2024 expone funciones globales para:
- Ejecutar tareas en el hilo CPU: `Host::RunOnCPUThread(std::function<void()>, bool block)`.
- Crear y liberar el dispositivo gráfico: `Host::CreateGPUDevice(RenderAPI, Error*)` y `Host::ReleaseGPUDevice()`.
- Actualizar la ventana y su tamaño: `Host::UpdateDisplayWindow()`, `Host::ResizeDisplayWindow(...)`.
- Instalar capas de configuración: `Host::SetBaseSettingsLayer(...)`, `Host::SetGameSettingsLayer(...)`, `Host::SetInputSettingsLayer(...)`.
- Leer y escribir ajustes a través de las funciones `Host::Get*SettingValue` / `Host::SetBase*SettingValue`; el acceso directo a `GetSettingsInterface()` exige mantener el lock obtenido por `GetSettingsLock()`.

El host no es una clase monolítica equivalente al `AndroidHostInterface` de 2021. El port debe implementar los servicios globales que el core necesita y coordinar el hilo CPU de forma segura.

### Ciclo de vida y sistema — `src/core/system.h`

Se confirmaron estas operaciones:
- `System::BootSystem(SystemBootParameters, Error*)`
- `System::PauseSystem(bool)`
- `System::ResetSystem()`
- `System::LoadState(path, Error*, save_undo_state)`
- `System::SaveState(path, Error*, backup_existing_save)`
- `System::ShutdownSystem(save_resume_state)`
- `System::CPUThreadInitialize(Error*)` / `System::CPUThreadShutdown()`
- `System::GetState()`, `System::IsShutdown()` y consultas de estados guardados.

El JNI debe serializar estas operaciones en el hilo correcto. No debe invocar el core desde callbacks arbitrarios de la UI.

### Audio — `src/util/audio_stream.h`

El core proporciona `AudioStream::CreateStream(...)`, `CreateNullStream(...)` y métodos para pausa, volumen, tempo y latencia. La lista de backends contempla AAudio y OpenSL ES según plataforma/configuración. Se debe elegir y compilar un backend Android real, no conectar el antiguo callback Libretro.

### GPU — `src/core/gpu.h`

El core expone creación de renderer hardware/software y operaciones de inicialización, actualización de ajustes y liberación de dispositivo. El host debe proporcionar un contexto EGL/GLES válido en el hilo apropiado y gestionar pérdida/recreación de Surface. No se ha confirmado todavía que el renderer Android de 2021 sea compatible con esta revisión.

## Decisiones de implementación derivadas

1. No portar la clase C++ `AndroidHostInterface` línea por línea: extraer responsabilidades y adaptarlas a las funciones globales `Host::` de 2024.
2. El primer prototipo debe limitarse a inicialización del core, configuración base, hilo CPU, EGL y apagado limpio.
3. Añadir audio y controles después de conseguir presentación estable de frames.
4. Añadir SaveState/LoadState y ajustes de juego después de estabilizar el ciclo de vida.
5. El frontend Kotlin existente debe hablar con una capa JNI propia y estable; no exponer directamente a Kotlin detalles internos del core.

## Lo que todavía no se ha validado

Este inventario se obtuvo leyendo headers; no es prueba de compilación. Aún falta revisar todas las dependencias transitivas, firmas de renderizado/ventana específicas, inicialización de BIOS y carga de CD, y ejecutar CMake/NDK. No afirmar que el port o el APK compilan hasta que CI lo demuestre.
