# PULSO DRUM · 0.1.0

**Plugin de reemplazo y refuerzo de batería para macOS y Logic Pro.**
Proyecto original con código C++17, JUCE 8.0.8, motor DSP independiente e interfaz gráfica nativa. Diseñado como efecto para pistas de audio mono y estéreo, no como instrumento MIDI.

> Estado: prototipo de desarrollo. Las pruebas DSP portátiles han pasado en Linux. El binario Audio Unit todavía debe compilarse y validarse en un Mac con Logic. Este ZIP no es un instalador ni contiene un .component listo para usar.

## Lo que incluye

- Detección de transitorios en tiempo real con umbral, envolvente rápida, referencia de fondo adaptativa, sensibilidad, histéresis y tiempo mínimo entre golpes.
- Filtros independientes de paso alto/paso bajo para el detector: ayudan a reducir interferencias sin ecualizar la pista de audio original.
- Ocho slots WAV; reproducen samples mono o estéreo, con resampling lineal y hasta 128 voces solapadas.
- Tres modos: **Layer** (superposición), **Round Robin** (alternancia), **Velocity** (selección de capa según intensidad).
- Mezcla seca/húmeda, dinámica, afinación ±12 semitonos, ganancia final e inversión de polaridad de la parte húmeda.
- Interfaz nativa con monitor de dos segundos, medidores de pico, contador de golpes, controles automatizables, selección de archivo y audición.
- Tres one-shots sintéticos originales (Kick, Snare, Tom). El plugin arranca con Pulso Snare cargado en el slot 1.
- Estado de sesión que integra los samples PCM en el proyecto Logic, sin referencias obligatorias a archivos que pueden desaparecer.
- AUv2 para Logic Pro y VST3 opcional para otros DAWs. Compatibilidad universal arm64/x86_64 prevista por el script (requiere validación).

## Primer uso en un Mac

1. Descarga este ZIP y descomprímelo en tu carpeta de proyectos (por ejemplo, Documentos).
2. Instala **Xcode** desde la Mac App Store. Ábrelo una vez y completa los pasos iniciales. En Xcode > Settings > Locations > Command Line Tools selecciona el Xcode instalado.
3. Instala **CMake 3.22 o posterior** desde https://cmake.org/download/ o usa Homebrew si ya lo tienes: `brew install cmake`. GitHub debe ser accesible porque el proyecto descarga JUCE 8.0.8 durante la configuración. Alternativamente, coloca una copia de JUCE 8.0.8 bajo `PulsoDrum/JUCE/`.
4. Cierra Logic Pro para no tener cargada una versión anterior.
5. Abre Terminal, escribe `cd ` (con un espacio) y arrastra la carpeta **PulsoDrum** a la ventana. Pulsa Return. Después ejecuta:

   ```bash
   bash scripts/build_mac.sh --install --au-only
   ```

   Esto compila el plugin en Release, ejecuta las pruebas portátiles, aplica firma ad hoc para pruebas locales e instala el Audio Unit en tu carpeta de usuario. No necesita sudo. Si el mismo archivo ya existe, el script conserva una copia anterior fuera de la carpeta de plugins.

   Alternativa: puedes abrir `Compilar-e-instalar.command` desde Finder si macOS permite ejecutarlo. Si lo bloquea, utiliza la instrucción de Terminal anterior. No desactives Gatekeeper.

6. Cuando termine, debes encontrar:

   ```
   ~/Library/Audio/Plug-Ins/Components/Pulso Drum.component
   ```

7. Abre Logic. En una pista de audio con una grabación de batería, abre un slot Audio FX y busca **Audio Units > Pulso Audio > Pulso Drum**. Si no aparece, usa Logic Pro > Settings/Ajustes > Plug-in Manager/Gestor de módulos; selecciona el plugin y vuelve a escanear. Los nombres de los menús pueden diferir según versión e idioma.
8. Para una comprobación técnica de Apple puedes ejecutar `auval -v aufx Pldr Plso` en Terminal. No se ha ejecutado aquí: consúltanos con el log si falla.

### Otras opciones de compilación

- Solo construir, sin copiar a la carpeta de plugins: `bash scripts/build_mac.sh --au-only`.
- Construir AU y VST3: `bash scripts/build_mac.sh`.
- Compilar solo para la arquitectura actual (más rápido): añade `--native`.
- Ejecutar solo las pruebas C++ (sin JUCE, macOS o Linux): `bash scripts/test_dsp.sh`.

Carpetas esperadas de salida:

```
build-macos/PulsoDrum_artefacts/Release/AU/Pulso Drum.component
build-macos/PulsoDrum_artefacts/Release/VST3/Pulso Drum.vst3
```

Los binarios compilados localmente tienen firma ad hoc; no son paquetes públicos firmados/notarizados.

## Cómo usarlo en una mezcla

1. Inserta el plugin en la pista de caja/bombo/tom **individual**. No está diseñado para separar automáticamente los instrumentos de una pista de batería estéreo completa.
2. Pulsa un slot y elige Kick, Snare o Tom para cargar un sonido interno, o pulsa **WAV** e importa tu sample. Usa **▶** para escucharlo (requiere motor de audio activo y MIX > 0), **×** para quitarlo.
3. Reproduce la pista y observa los marcadores ámbar. Baja THRESHOLD para detectar golpes débiles; súbelo si aparecen falsas detecciones.
4. Ajusta SENSITIVITY, RETRIGGER y los filtros. En redobles reduce RETRIGGER. Para bleed de platos, baja HIGH CUT.
5. MIX 100% sustituye; 20–50% refuerza. Si hay cancelación al mezclar, prueba POLARITY Ø en el sample, pero comprueba también alineación y latencia acústica. No corrige el tiempo de llegada.
6. Controla OUTPUT. Layer puede aumentar el pico aunque aplique compensación por número de slots; no existe un limitador.

| Control | Función |
| --- | --- |
| THRESHOLD | Nivel mínimo del detector en dBFS (−60 a 0). |
| SENSITIVITY | Mayor valor = menor exigencia de contraste con el fondo. |
| RETRIGGER | Tiempo mínimo entre disparos automáticos (2–150 ms). |
| LOW CUT | Paso alto del detector de 20 a 2000 Hz. |
| HIGH CUT | Paso bajo del detector de 200 a 18000 Hz (se mantiene por encima del paso alto efectivo). |
| DYNAMICS | 0% reproduce al mismo volumen; 100% escala según la velocidad estimada. |
| MIX | Señal seca a húmeda; si no hay samples, deja pasar audio original. |
| PITCH | Afinación de nuevas voces, −12 a +12 semitonos. |
| OUTPUT | Ganancia posmezcla, −24 a +12 dB. |
| POLARITY Ø | Invierte la polaridad de los samples, no la señal seca. |
| Layer | Reproduce todos los slots ocupados; compensación 1/√N. |
| Round Robin | Alterna los slots ocupados en orden ascendente. |
| Velocity | Coloca WAV suaves en los slots bajos y fuertes en los altos; selecciona por velocidad estimada. |

**Ajustes orientativos iniciales** (dependen de la grabación):

| Instrumento | Threshold | Low Cut | High Cut | Retrigger |
| --- | --- | --- | --- | --- |
| Bombo | −24 dB | 25 Hz | 1600 Hz | 32 ms |
| Caja | −22 dB | 100 Hz | 9000 Hz | 18 ms |
| Tom | −26 dB | 45 Hz | 3500 Hz | 26 ms |

Formato WAV: mono o estéreo, 8–192 kHz, máximo 480 000 frames y diez segundos (se aplica el menor límite). No se normalizan los archivos importados. Los samples se almacenan en formato float.

## Archivos de audio de prueba

La carpeta `Examples/` contiene tres one-shots WAV mono de 48 kHz/16 bits generados por el motor original y una pista `Prueba-caja-7-golpes.wav` con siete golpes sintéticos de distinta intensidad. Importa esta pista en Logic y usa el monitor para comprobar el detector; los archivos individuales sirven para probar la carga WAV. No representan grabaciones acústicas reales. El generador está incluido en `tests/make_examples.cpp`.

## Organización del código

- `Source/DrumEngine.h` — detector, reproductor, resampling, voces, mezcla y sonidos originales.
- `Source/PluginProcessor.h/.cpp` — wrapper JUCE, carga WAV, parámetros, estado de sesión y telemetría.
- `Source/PluginEditor.h/.cpp` — interfaz gráfica nativa con controles vinculados al motor.
- `tests/dsp_tests.cpp` — pruebas de detección, filtros, velocidad, modos, mezcla y publicación de bancos.
- `scripts/build_mac.sh` / `Compilar-e-instalar.command` — opciones de compilación e instalación local.
- `docs/test-results.txt` — salida de las pruebas ejecutadas.
- `docs/test-sanitizers.txt` — ejecución adicional con AddressSanitizer/UndefinedBehaviorSanitizer (sin LeakSanitizer).
- `docs/preview.html` — maqueta estática del diseño nativo, abre en tu navegador; no procesa audio.
- `docs/VALIDACION-MAC.md` — lista de pruebas para Logic Pro.
- `docs/NOTAS-LICENCIA.md` — distribución y licencia.

## Limitaciones v0.1.0

- Detector por envolventes y transitorios, no un clasificador de inteligencia artificial. No separa una mezcla de batería ni utiliza patrones de la librería comercial. El resultado depende del bleed y de los ajustes.
- Sin lookahead ni compensación temporal de la detección del golpe: latencia de procesamiento declarada 0, pero el cruce del umbral puede estar detrás del inicio acústico. La estimación dinámica es inmediata, no análisis del pico posterior.
- Filtros del detector de primer orden; sin supresión de bleed multicanal. Sin editor de envolvente, alineación automática de fase, niveles independientes por slot, ni protocolo de librerías propietario.
- Resampling lineal (no bandlimited); a grandes cambios de pitch puede perder fidelidad. La polaridad y ciertos cambios de banco pueden generar discontinuidades.
- El intercambio de bancos es sin bloqueo ni asignaciones/liberaciones en el hilo de audio; reemplazar un sample reinicia las voces activas para evitar accesos a memoria antigua. El estado embebido puede superar varios MB.
- API de JUCE, compilar el AU/VST3, pruebas de AUVal, render, automatización, persistencia y pruebas en equipos reales aún pendientes. El motor DSP sí tiene pruebas portátiles.
- Nombre, empresa e identificadores provisionales. Consulta la licencia antes de publicar.

## Si aparece un error

No borres la configuración de Logic ni desactives las protecciones del Mac. Copia el texto completo de Terminal (desde el primer error, no solo el último) y adjúntalo junto con la versión de macOS, Logic, Xcode y tipo de procesador. El siguiente paso es corregir la compilación real y validar el Audio Unit.
