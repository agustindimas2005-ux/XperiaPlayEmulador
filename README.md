# XperiaPlayEmulador
Agustín Dimas


Rama experimental `crt-shaders-aspect-ratio`: selector de relación de aspecto 4:3 (predeterminado), 16:9 y pantalla completa; filtros FXAA, CRT, Sony Trinitron, nitidez, saturación y niebla.


## Xperia Visual Enhancement Engine (XVEE)

Rama experimental `xvee-smart-reconstruction`: filtro ligero de reconstrucción local de imagen mediante OpenGL ES 2.0. Se ejecuta dentro del pase de presentación existente, sin framebuffer adicional ni red neuronal. Está desactivado por defecto y se activa desde `Ajustes del Emulador` → `Shaders y Filtros Gráficos` → `XVEE — Reconstrucción inteligente (ligera)`. Su coste y calidad deben validarse en dispositivos Android reales; no se considera una mejora probada hasta completar esas pruebas.
