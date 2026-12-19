# Pruebas pendientes en macOS / Logic Pro

El motor portátil se comprobó con g++ en Linux. El AU, el VST3, la interfaz nativa de JUCE y la integración del estado no han podido compilarse/ejecutarse en macOS aquí.

## 1. Compilación y registro
1. Ejecuta `bash scripts/build_mac.sh --install --au-only`.
2. Guarda el log. La compilación debe producir una carpeta `Pulso Drum.component`.
3. Ejecuta `auval -v aufx Pldr Plso`. Esperado: PASS final, mono y estéreo admitidos. Si no aparece, abre Logic y utiliza el gestor de módulos para volver a escanear.
4. Si necesitas un diagnóstico del binario: `file "$HOME/Library/Audio/Plug-Ins/Components/Pulso Drum.component/Contents/MacOS/Pulso Drum"`.
5. Verifica Apple Silicon e Intel (en un equipo de cada arquitectura si es posible).

## 2. Host e interfaz
- Crea una pista de audio mono con los golpes de caja. Inserta Audio FX > Audio Units > AMR-Sound > Pulso Drum.
- Repite en una pista estéreo. Comprueba que abre sin errores y que no hay clipping visual o texto cortado. La interfaz mide 1080 × 751.
- Prueba los nueve controles, edición de valores, polaridad y los tres modos. Automatiza MIX y THRESHOLD en Logic.
- Verifica que la forma de onda y los marcadores se mueven durante la reproducción y que IN/OUT responden.
- Prueba los tamaños de buffer 32, 64, 128, 256, 512 y 1024, y las frecuencias 44.1, 48, 96 kHz; medir CPU y ausencia de drops.
- Prueba los cuatro botones de cada fila (selección, WAV, audición y quitar). Comprueba que PLAY puede oírse cuando el motor de audio está activo y MIX > 0.
- Prueba desactivar/activar la inserción, parar y reanudar, reproducción en loop, bounce en tiempo real y offline.

## 3. Sonido y persistencia
- Sustituye la caja original por el demo Snare con MIX = 100. Ajusta threshold y retrigger. Usa solo 1 slot al empezar.
- En Layer carga dos sonidos distintos y verifica que suenan ambos. En Round Robin verifica alternancia. En Velocity, carga samples de suave a fuerte y verifica selección.
- Cambia de sample durante la reproducción y comprueba ausencia de cuelgues. Las voces se reinician al cambiar bancos; es normal cortar una cola.
- Carga un WAV mono y otro estéreo a 44.1/48/96 kHz. Asegúrate de que la afinación y duración son consistentes.
- Comprueba que un WAV dañado, multicanal o demasiado largo se rechaza sin modificar el slot.
- Guarda el proyecto, cierra Logic, mueve el WAV original fuera de su carpeta, vuelve a abrir el proyecto y confirma que sigue sonando. El estado contiene PCM y parámetros.
- Vacía el banco: la señal seca debe continuar. MIX 0 debe entregar solo la señal seca; inversión de polaridad afecta solo al sample.
- Escucha golpes suaves, redobles y grabaciones con bleed. Ajusta las bandas del detector; compara manualmente los tiempos de disparo/duplicados.

## 4. Antes de ofrecer una versión pública
- Resolver los problemas de validación y pasar las pruebas anteriores en versiones objetivo de macOS/Logic.
- Confirmar nombre/identificadores y licencia, fijar plataforma mínima real y revisar tamaño máximo del estado.
- Crear binario Release firmado mediante Developer ID Application y empaquetado/notarizado según procedimientos vigentes de Apple.
- Probar instalación limpia en otro Mac. Instalar sin cambiar globalmente las protecciones de seguridad.


## 5. Bancos .pulso (nuevo)
- Abre Examples/Pulso-Demo.pulso; deben verse Kick, Snare, Tom (slots 1–3) y modo Round Robin.
- Prueba importar 1–8 archivos WAV, AIFF, FLAC; prefija 01–08 para verificar el orden alfabético.
- Verifica que un banco corrupto y una importación con un archivo no admitido dejan sin cambios el banco cargado.
- Guarda el banco, cierra/reabre Logic, abre el archivo y verifica audio, nombres, slots vacíos, modo y controles de detección sin cambios.
- Repite en mono, estéreo y a distintas frecuencias.
- Valida que el selector de guardar avisa antes de sobrescribir. La extensión debe ser .pulso.
- Comprueba que se puede abrir un proyecto Logic guardado en v0.1 y guardar con v0.2.


## 6. Captura y traslado a Logic (nuevo)
- Usa una pista con 7 golpes sintéticos. Coloca el cursor antes del primer golpe, arma Samples only + Mono, reproduce y detén después de la cola. Verifica que el WAV sea mono, float32, a la frecuencia del proyecto, con silencios entre golpes y sin la señal original.
- Repite en Stereo con un sample estéreo en una pista mono, Samples only. Prueba Output mix y MIX 0/100. Comprueba que cambiar OUTPUT o POLARITY afecta la captura.
- En el archivo guardado, prueba DRAG TO LOGIC al espacio de regiones vacío debajo de las pistas existentes (no a sus cabeceras). Esperado: Logic crea una pista de audio; alinea manualmente el principio. Si falla el drag nativo, FINDER debe localizar el WAV y permitir arrastre desde Finder.
- Prueba STOP y detención de Logic, activación con reproducción parada, salto/ciclo, cambio de sample rate y cierre/reapertura del editor. No debe usar memoria después de descarte ni grabar tomas offline.
- Prueba captura hasta límite a distintas frecuencias y estado visible. Exportar requiere una toma no vacía, escrita sin modificar los archivos de origen. DISCARD no borra el WAV publicado.
- Verifica que el componente previo sigue abriendo los proyectos y bancos .pulso de 0.1/0.2.


## 7. Identidad AMR-Sound (v0.3.1)
- Comprueba que Logic muestra AMR-Sound > Pulso Drum y que la interfaz muestra la firma AMR-Sound y v0.3.1.
- Abre un proyecto guardado en v0.3.0 y verifica que sus parámetros, samples, bancos .pulso e inserción permanecen disponibles.
- Si Logic conserva el fabricante antiguo en caché, vuelve a escanear el plugin; no modifiques el bundle ID ni los códigos AU.
