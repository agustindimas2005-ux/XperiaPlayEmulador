# Arquitectura dual de XperiaPlayEmu

## Objetivo obligatorio

XperiaPlayEmu seguirá siendo **una sola aplicación Android y un solo APK** con dos apartados visibles en la interfaz principal:

1. **PlayStation 1**: motor PCSX-ReARMed, actualmente funcional y en desarrollo.
2. **Xperia Play**: apartado reservado para desarrollar el motor de emulación Xperia Play/Android posteriormente.

No se crearán dos aplicaciones ni se eliminará, ocultará o sustituirá ninguna de las dos opciones de la pantalla principal.

## Estado comprobado en stable-build-167

- `LauncherActivity` muestra dos paneles en `activity_launcher.xml`: PlayStation 1 y Xperia Play.
- Ambos botones abren la misma `MainActivity`, diferenciados mediante `EMU_MODE`.
- `MainActivity` enruta `PS1` hacia `libpcsx_rearmed.so` y `XPERIA_OS` hacia `XperiaOsEngine`.
- `XperiaOsEngine` actualmente dibuja una pantalla de inicio informativa y valida archivos; **no es todavía un emulador funcional de Android/Xperia Play**. Esta capacidad queda como trabajo futuro y no debe presentarse como terminada.

## Separación interna prevista

La separación será por motores, no por aplicaciones:

- **Frontend compartido**: LauncherActivity, navegación, pantalla de juego, superficie, controles táctiles y ciclo de vida común.
- **Motor PS1**: núcleo PCSX-ReARMed/GPU NEON, audio, estados, configuración gráfica, shaders y guardados propios de PS1.
- **Motor Xperia Play**: futuro motor Android ARM/SoC Xperia Play, su máquina virtual, sistema, almacenamiento, entradas y configuración propios.
- **Contratos comunes**: selección de motor, inicialización, estado, pausa/reanudación y cierre; las funciones específicas permanecerán dentro de cada motor.

## Reglas para los cambios

1. Mantener `applicationId`, LauncherActivity, `activity_launcher.xml` y ambos accesos de la interfaz.
2. No crear un APK PS1 separado ni otro APK Xperia Play.
3. No mezclar ajustes, BIOS, ROMs, estados guardados ni archivos de configuración entre motores.
4. Los cambios de PCSX-ReARMed deben quedar aislados del futuro motor Xperia Play.
5. Las pruebas gráficas y del núcleo se realizan en ramas experimentales.
6. `stable-build-167` es la referencia protegida y no se modifica.
7. Una versión nueva solo reemplazará la referencia estable después de la prueba y aprobación del usuario.

## Próxima estrategia técnica

Primero estabilizar el motor PS1 y su ruta GPU NEON, incluyendo el comportamiento de resolución mejorada 2X. Luego extraer las responsabilidades específicas de cada motor detrás de contratos claros sin cambiar la navegación ni la interfaz dual. El futuro motor Xperia Play se integrará en el mismo APK cuando exista una implementación real y verificable.
