# Pruebas pendientes en macOS / Logic Pro

El motor portátil se comprobó con g++ en Linux. El AU, el VST3, la interfaz nativa de JUCE y la integración del estado no han podido compilarse/ejecutarse en macOS aquí.

## 1. Compilación y registro
1. Ejecuta `bash scripts/build_mac.sh --install --au-only`.
2. Guarda el log. La compilación debe producir una carpeta `Pulso Drum.component`.
3. Ejecuta `auval -v aufx Pldr Plso`. Esperado: PASS final, mono y estéreo admitidos. Si no aparece, abre Logic y utiliza el gestor de módulos para volver a escanear.
4. Si necesitas un diagnóstico del binario: `file "$HOME/Library/Audio/Plug-Ins/Components/Pulso Drum.component/Contents/MacOS/Pulso Drum"`.
5. Verifica Apple Silicon e Intel (en un equipo de cada arquitectura si es posible).

## 2. Host e interfaz
- Crea una pista de audio mono con los golpes de caja. Inserta Audio FX > Audio Units > Pulso Audio > Pulso Drum.
- Repite en una pista estéreo. Comprueba que abre sin errores y que no hay clipping visual o texto cortado. La interfaz mide 1080 × 660.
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
