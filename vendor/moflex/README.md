# Subconjunto abierto para demux y audio Moflex

Origen: [brainphreak/clownsec-moflex-player](https://github.com/brainphreak/clownsec-moflex-player), commit `585802dcd83ee525ca194a810747f1d0f622c17c`, descendiente de las implementaciones FFmpeg LGPL de Moflex e IMA-Moflex. La licencia LGPL-2.1 y sus avisos se conservan en `LICENSE`.

Esta prueba copia únicamente `moflex_demux.c/.h` y `adpcm_moflex.c/.h`, más la licencia, desde el subconjunto ya preparado en el proyecto nativo. `UPSTREAM.json` conserva la ruta original, el hash de origen y el hash local de cada archivo. El único cambio heredado de compatibilidad del demux es el alias de posiciones de archivo de 64 bits para compilarlo con MSVC.

`moflex_demux` lee el contenedor original por buffers de 64 KiB y entrega paquetes por stream. `adpcm_moflex` convierte el audio IMA-Moflex en PCM16 para NDSP. El reproductor mantiene dos lectores del archivo, uno de video y otro de audio; no carga la película completa ni modifica su contenido.

**Aquí no se incluye ni enlaza el decoder abierto de video MobiClip.** La decodificación de video se realiza con la biblioteca Fast referenciada en la instalación local de Unity y el adaptador propio en `source/platform/3ds/fast_decoder.c`. No se copian las bibliotecas propietarias a esta carpeta.

Los tests previos de la prueba de IDs compararon el demux/audio abierto y su decoder de video con FFmpeg. Eso no valida los fotogramas de Fast: la prueba aislada enlaza otra implementación de video y requiere evaluación física de su salida. Los tests host del adaptador Fast usan una API simulada y verifican propiedad/ABI/límites, no ejecutan ARM.

Conservar la licencia y las fuentes de este subconjunto al distribuirlo. La presencia de este código abierto no cambia las condiciones de la biblioteca Fast ni afirma autorización para redistribuirla fuera de Unity.
