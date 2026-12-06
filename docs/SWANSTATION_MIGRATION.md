# PS1 Emulator — integración SwanStation

## Rama de reconstrucción

Esta rama, `ps1-swanstation-clean-rebuild`, parte del APK experimental funcional #231, commit base `74884ce29da6e4a5623182a7525205b3db3b2183`. No modifica `main` ni `stable-build-167`.

## Núcleo único

El único núcleo de PlayStation 1 que se compila y empaqueta es SwanStation, desde su repositorio oficial de Libretro. La revisión fijada es `631f0fb31b809e0f889d7c551fe695788e39c1d3`, que también corresponde actualmente a la punta de la rama oficial `main` consultada para esta reconstrucción.

El core se compila desde fuente para Android AArch64 durante GitHub Actions. No se descarga ni se incorpora un binario de otro emulador.

## Limpieza de arquitectura

- La aplicación expone únicamente la sección de PlayStation 1.
- Se eliminan el modo Xperia OS, su motor de demostración, sus controles de interfaz y los recursos de arranque QEMU que se añadían al APK.
- Se eliminan el puente de opciones PCSX ReARMed, las opciones NEON exclusivas de ese núcleo y los parches/documentos que solo correspondían a ese motor.
- Se elimina el ajuste experimental específico de Chrono Cross que no corrigió el defecto; el juego vuelve a usar el comportamiento oficial de SwanStation.
- El frontend Libretro conserva únicamente las opciones SwanStation utilizadas: renderer OpenGL, True Color, lectura de framebuffer por software cuando el core lo solicita y escala interna 1X–5X.
- Se conserva el renderer GLES del frontend porque es el puente de presentación y contexto gráfico de SwanStation; no es un renderer PCSX ReARMed.
- Se conserva el applicationId anterior para que Android reconozca la instalación existente. Las preferencias antiguas se migran una sola vez al nuevo archivo PS1EmuPrefs; esto mantiene los ajustes sin conservar ningún motor Xperia OS.

## Funciones que deben conservarse

- Resolución interna real 1X, 2X, 3X, 4X y 5X.
- Selector de color 16/24/32 según la compatibilidad de salida de SwanStation.
- Shaders y opciones de imagen/XVEE.
- Ecualizador de audio y limitador.
- Controles digitales/analógicos y editor de controles táctiles.
- Guardado automático, estados rápidos y reinicio del juego.
- Relación de aspecto, vibración y preferencias de interfaz.

## Validación requerida

La compilación correcta no demuestra por sí sola la compatibilidad gráfica. Cada APK debe validar símbolos Libretro, dependencias ELF empaquetadas, carga de BIOS/juego, renderer OpenGL ES, audio, entrada, guardados y pruebas reales en el Xiaomi Mi 9. Chrono Cross debe seguir siendo una prueba de regresión prioritaria; no se marcará corregido sin confirmación en el dispositivo.
