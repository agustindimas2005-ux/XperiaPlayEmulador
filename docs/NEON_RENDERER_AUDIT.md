# XperiaPlayEmulador — auditoría del motor gráfico NEON

Estado: investigación inicial; no se declara corregido el artefacto de bandas negras.

## Base y procedencia

- Núcleo upstream inspeccionado: `notaz/pcsx_rearmed`, rama `master`.
- El flujo de compilación de `xvee-neon2x-integrated` clona el repositorio upstream en `/tmp/pcsx_rearmed` y compila `pcsx_rearmed_libretro.so`.
- La rama de trabajo de esta auditoría es `xperia-custom-gpu-engine`, creada desde `xvee-neon2x-integrated`. No modifica `stable-build-167`.

## Hallazgos confirmados en el código NEON

Archivo: `plugins/gpu_neon/psx_gpu_if.c`.

1. La ampliación actual no es un escalador genérico. `renderer_set_config()` convierte `enhancement_enable` en dos desplazamientos binarios:
   - `enhancement_shift_x = enhancement_enable & 1`
   - `enhancement_shift_y = (enhancement_enable >> 1) & 1`
   Cada eje solo puede quedar en escala nativa o al doble. No existe aquí un selector real de 3X, 4X o 5X.

2. Las coordenadas y dimensiones de la salida ampliada se transforman con desplazamientos de bits en `get_enhancement_bufer()`. Esto está ligado a potencias de dos y al diseño de memoria del motor.

3. La memoria de mejora tiene un tamaño fijo en `ENHANCEMENT_BUF_SIZE`. El comentario del código explica que usa cuatro buffers de 1024x1024 para reutilizar el código de ancho 1024 (configuración de triángulos, fase de dithering y líneas).

4. La sincronización del VRAM nativo con los buffers mejorados pasa por `sync_enhancement_buffers()`, `enhancement_copy_tiles8()` y los scanouts guardados en `egpu.enhancement_scanouts`. Esta ruta recorta el ancho con un límite que depende de `enhancement_shift_x`, y copia regiones en coordenadas desplazadas. Es un área prioritaria para investigar desajustes de bordes, viewport y bandas.

5. El renderer anuncia `GPU_CAP_SUPPORTS_2X`; el contrato actual del frontend es explícitamente 2X, no una escala arbitraria.

## Hipótesis que aún requieren pruebas

- El defecto de bandas puede estar relacionado con la selección/recorte de scanouts, el cálculo de límites de pantalla, el copiado parcial del VRAM o el modo de presentación del frontend. No hay evidencia suficiente para atribuirlo a una sola línea todavía.
- El problema puede manifestarse de forma distinta según el juego, resolución horizontal/vertical, interlace y cambios de framebuffer.
- No se debe ocultar la banda mediante estiramiento o recorte de imagen: se debe preservar el área de imagen y los bordes que el juego realmente genera.

## Plan de ingeniería

1. Congelar una copia reproducible del código fuente upstream dentro del repositorio del emulador (incluyendo licencia, avisos y submódulos necesarios), para que la compilación no descargue el núcleo oficial.
2. Añadir pruebas de regresión del renderer con capturas/dumps de VRAM y casos de scanout: cambios de framebuffer, offsets negativos, interlace, 240/480 líneas y límites de 1024 píxeles.
3. Corregir primero la geometría y sincronización del 2X, manteniendo una ruta de compatibilidad para juegos que dependan del comportamiento original.
4. El objetivo visual aprobado por el usuario es escalar la imagen completa, incluidos elementos 2D (sprites, texturas, texto y HUD), si eso produce el mejor resultado global. No se debe perseguir una separación artificial 3D/2D a costa de fidelidad; sí se deben evitar deformaciones, recortes, halos, líneas residuales y pérdida de nitidez.
5. Diseñar escalado 3X/4X/5X como una arquitectura nueva de salida y buffers, sin asumir que basta con cambiar los shifts. Revisar límites de memoria, ancho de banda, dithering, rasterización, readbacks y coordenadas de textura. Estos factores deben habilitarse solo si los límites reales de VRAM, pitch, scanout, framebuffer y presentación se resuelven de extremo a extremo.
6. Medir rendimiento en ARM64/Adreno 640 y comparar precisión visual. Priorizar calidad de imagen estable y fluida; ofrecer perfiles de calidad/rendimiento si las pruebas muestran compromisos reales. No anunciar un factor de escala como compatible hasta superar pruebas de imagen, estabilidad y rendimiento.
7. Integrar el renderer personalizado con XVEE original y XVEE Lite V2, preservando las 14 opciones y la interfaz del emulador (PlayStation 1 y Xperia Play).

## Criterio de aceptación

No declarar resuelto el problema hasta verificar en dispositivo que:
- las franjas/bandas originales no se desplazan, rellenan ni deforman;
- los bordes de imagen coinciden exactamente con el viewport esperado;
- sprites, texturas, texto y HUD mantienen su integridad;
- no aparecen corrupción, parpadeo, líneas residuales ni fallos de framebuffer;
- cada factor de escala se prueba por separado y mantiene un rendimiento aceptable.

## Licencia

PCSX-ReARMed se distribuye bajo GPL-2.0. La copia vendorizada y cualquier modificación deben conservar los avisos y cumplir las obligaciones de distribución de la licencia.
