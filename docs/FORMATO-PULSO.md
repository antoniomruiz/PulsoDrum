# Formato de bancos .pulso · PULSOBK1

Un archivo .pulso contiene los samples del banco (0–8 slots) y el modo de reproducción. Es independiente del proyecto de Logic y no guarda referencias a archivos, rutas, código o plugins externos. Guarda nombres, frecuencia de muestreo, canales y datos PCM IEEE 754 de 32 bits float sin compresión. No guarda los controles de detección, mezcla, pitch, ganancia ni polaridad: se conservan al abrir un banco.

## Uso en Pulso Drum 0.2
- FILE: carga un WAV, AIFF o FLAC en una posición.
- IMPORT AUDIO BANK: selecciona 1–8 archivos WAV/AIFF/FLAC. Se ordenan por nombre (usa 01-, 02- etc.). Reemplaza el banco entero solo después de validar todos los archivos. Guarda primero si quieres conservar el banco actual.
- OPEN .PULSO: abre un archivo y reemplaza el banco completo; restaura Layer, Round Robin o Velocity.
- SAVE .PULSO: guarda el banco, incluidos huecos vacíos. Los originales nunca se modifican. El selector de guardado advierte si vas a reemplazar el archivo de destino.
- Para un banco natural de Velocity, pon en los slots bajos golpes suaves y en los altos los fuertes. Round Robin alterna todos los slots ocupados; ambos son modos alternativos, no una matriz de velocidad × round robin.

## Especificación binaria v1

Todos los valores numéricos usan little endian. Un archivo válido está limitado a 32 MiB (33 554 432 bytes). El orden de campos es:

| Campo | Tipo | Valor |
|---|---|---|
| Identificador | 8 bytes ASCII | PULSOBK1 |
| Modo | uint32 | 0 = Layer, 1 = Round Robin, 2 = Velocity |
| Slots | uint32 | 8 |
| Para cada uno de los 8 slots: frames | uint32 | 0 significa vacío, sin más datos para ese slot; máximo 480 000 |
| Solo si frames > 0: canales | uint32 | 1 o 2 |
| Frecuencia | float64 | 8000–192000 Hz |
| Longitud de nombre | uint32 | 1–640 bytes |
| Nombre | bytes UTF-8 | máximo 160 puntos de código, sin controles ASCII |
| Audio canal L | float32[frames] | PCM, sin NaN/Inf |
| Audio canal R (solo estéreo) | float32[frames] | PCM, sin NaN/Inf |
| CRC-32 IEEE | uint32 | Hash de todos los bytes anteriores, sin incluir el CRC |

Cada slot tiene máximo 10 segundos y 480000 frames; aplica el límite menor. No hay relleno ni bytes extra al final. El CRC detecta corrupción accidental y no es una firma criptográfica. La decodificación valida tamaños, nombres, número de canales, frecuencia, valores finitos, CRC y versión antes de reemplazar el banco actual. El PCM convertido desde un WAV/AIFF/FLAC es almacenado en float32; no se normaliza automáticamente.

## Conversor independiente para PCM WAV
Se incluye `tools/pack_pulso.py` (requiere Python 3.9+, sin librerías externas). Conserva el orden de los argumentos, y no reemplaza un archivo existente salvo que se indique `--force`. Admite PCM entero mono/estéreo WAV a 8/16/24/32 bits. Para WAV float, AIFF y FLAC usa el importador de la interfaz compilada.

```bash
python3 tools/pack_pulso.py --mode velocity -o Caja.pulso 01-suave.wav 02-medio.wav 03-fuerte.wav
```

El banco `Examples/Pulso-Demo.pulso` contiene tres sonidos originales para pruebas de formato, intencionalmente de instrumentos distintos. No es un banco de capa de velocidad de una sola caja. Cárgalo en 0.2 con OPEN .PULSO y verifica que sus tres nombres y Round Robin aparecen.

## Compatibilidad con otras librerías

No implementamos importación directa de los archivos de fábrica de Handy Drums, EZdrummer o SSD5 en esta revisión.

| Origen | Entrada v0.2 | Directo pendiente |
|---|---|---|
| Handy Drums / HISE | WAV, AIFF o FLAC autorizado | HLAC .ch1, archivos de mapa (SampleMap) y capas/variaciones |
| EZdrummer 3 | Audio estándar autorizado | Contenedor propietario y metadatos de instrumento |
| SSD5 | WAV estándar autorizado, incluido formato one-shot propio del usuario | Contenedores internos, kits y mapas propietarios |
| Pulso Drum | .pulso | Formato nativo abierto |

Un monolito HLAC de HISE puede contener varias muestras; identificar correctamente golpes, rangos de velocidad, micrófonos, offsets y variaciones requiere el mapa correspondiente. No se debe tratar un .ch1 como si fuera un WAV individual. El plugin no descifra ni descomprime librerías propietarias. Para estudiar una implementación HLAC abierta se requiere un banco de pruebas creado y autorizado por el usuario con HISE y su SampleMap. Consulta:
- https://docs.hise.dev/hise-modules/sound-generators/list/streamingsampler.html
- https://library.gorangrooves.com/virtual-instruments/handy-drums-studio-standard-v2/
- https://www.toontrack.com/end-user-license-agreement/
- https://download.stevenslatedrums.com/ssd5/SSD5%20User%20Manual.pdf

Compra o licencia de una biblioteca de terceros no implica autorización para extraer, convertir o redistribuir sus sonidos aislados. Usa exclusivamente muestras que tengas autorización para convertir y compartir, y no subas las bibliotecas comerciales a este repositorio. Los bancos .pulso no incluyen condiciones de licencia de cada sample; el autor del banco debe conservar sus propios avisos y respetar sus derechos. 
