# Monitor de sesiones de Claude Code

Un servidor en la PC (`servidor.py`) lee las sesiones de Claude Code y las manda por **WebSocket seguro** a la CYD
(`monitor_claude_esp32/`), donde Tsuki avisa cuando una sesión termina, pide permiso o falla.

## Preparar

```bash
monitor_claude/preparar.sh <IP de la PC>      # CA propia, certificado y token en ~/.config/monitor-claude/
python3 -I monitor_claude/instalar.py         # hooks y statusLine en ~/.claude/settings.json (--quitar para deshacer)
monitor_claude/secretos_placa.sh              # monitor_claude_esp32/secrets.h: WiFi del reloj, IP, token y CA
FQBN=esp32:esp32:esp32:PartitionScheme=huge_app ./placa.sh cyd024 monitor_claude_esp32 --upload
```

- El puerto 8443/tcp debe estar abierto en la red local. El servicio de usuario es `monitor-claude` (systemd).
- La placa solo confía en esa CA y se identifica con el token. Si cambia la IP de la PC: repetir `preparar.sh`,
  `secretos_placa.sh` y volver a subir.
- La cuota aparece cuando una sesión de terminal responde (llega por la statusLine).
- Otros equipos se leen por SSH: `remotas` en `config.json`.

## Qué sesiones salen

Primero las que piden permiso, luego las **fijadas** en la app de escritorio (con estrella) y después las abiertas y las
de la app de los últimos 7 días. No salen las archivadas ni las automáticas (`claude -p`, SDK). Las de terminal ya
cerradas salen durante un día.

## Estados en la pantalla principal

| Estado | Cuánto dura |
|--------|-------------|
| Trabajando | mientras Claude trabaja; si hay varias, se turnan cada 6 s |
| Necesita tu permiso | hasta que respondas |
| Terminó | 5 min a pantalla completa, o hasta que la abras; luego queda «sin leer» |
| Falló | 1 h, y luego queda «sin leer» |
| Sin leer | hasta abrirla en la placa o en la PC, o 12 h |
| Todo tranquilo | cuando no pasa nada: el reloj crece |
| Sin conexión | mientras no aparezca el WiFi o la PC; se reconecta sola |

- Los turnos de menos de 2 minutos no lanzan el aviso de «Terminó»: pasan directo a «sin leer» (`aviso_desde_segundos` en la configuración).
- Toques: la hora abre la lista, el globo y Tsuki abren la sesión de la que habla, «sin leer» abre la más reciente sin leer y el otro contador abre la lista.
- El contexto solo se muestra desde 75 %.
- Para probar por serie: `V 1` y `E x` (`p t f w q d u`) fingen un estado, y `E x n` además fija la animación `n` (0 a 4); `K n` muestra el arranque en la etapa n.

## Imágenes en el chat

Salen las que pegaste y los archivos que Claude te mandó (de los videos, un cuadro; necesita `ffmpeg`). La PC guarda la
original y manda a la placa solo lo que cabe: una miniatura y, al tocarla, 320x240. Otro toque acerca a 2x y 4x
recortando de la original; se arrastra para moverse. No hace falta microSD.

## Videos

Al tocar un video, la PC lo reduce con `ffmpeg` y manda cada cuadro como JPEG 320x240 (12 por segundo; la placa muestra
unos 10), sin sonido. Un toque pausa o sigue; al terminar, otro toque lo repite.

## Responder desde la placa

- **Preguntas con opciones** (`AskUserQuestion`): el hook `--pregunta` (PermissionRequest) espera a la placa mientras la
  PC muestra el mismo diálogo; vale la primera respuesta. Claude la recibe como respuesta de la persona.
- La barra del chat muestra las dos acciones más útiles del momento y una flecha con el resto (Sigue, Resume, ¿Qué falta?,
  ¿Qué sigue?, Revísalo, Explícame).
- **Tarjetas de la app** ("Sí, adelante" / "Quiero cambios"): se leen del historial y salen con los mismos botones. Al confirmar,
  Claude repite esa pregunta con opciones y recibe la elección ya hecha; si cambia la pregunta, la placa vuelve a preguntar.
- **Responder** (naranja) sale cuando Claude terminó con una pregunta escrita como texto. Un "Sí" mandado por un hook le llega
  marcado como automático y no vale como aprobación; por eso el botón le pide que repita la pregunta con opciones, y esa
  respuesta sí es de la persona. Tarda unos segundos y la pregunta se abre sola.
- **Sigue, Resume, ¿Qué falta?**: el hook `--espera` (Stop, `asyncRewake`) despierta una sesión en reposo. Sigue solo
  continúa lo ya pedido; si falta una aprobación, la pregunta con opciones.
- La placa solo manda el número de la opción, nunca texto libre. Los permisos (Bash, editar...) se siguen dando en la PC.
- Los hooks entran con `instalar.py` y valen para las sesiones que se abran después; `--quitar` los saca.
- La respuesta sugerida de la app no se puede leer: no se guarda ni llega a los hooks.

## Ajustes (pestaña Placa)

- **Volumen, Sonidos** (Cristal, Suave, Juego, Tsuki) y **Toques**. Son grabaciones CC0 de Freesound
  (`hacer_sonidos.py` genera `sonidos_datos.h`). A oscuras no suena.
- **Luces**: LED RGB con gamma y fundidos; mientras suena un aviso late con el sonido. Latido naranja = te necesita, dos
  destellos rojos = falló, turquesa a morado = terminó, azul a celeste = trabajando, destello naranja = sin la PC, violeta =
  cuota de 5 h sobre 90 %, verde = respuesta enviada. "Avisos" deja solo los avisos.
- **Letra del chat**: chica, normal, grande o enorme. **Animaciones**: galería de Tsuki con su sonido y su luz.
- Las letras se regeneran con `generar_datos.py - <carpeta de fuentes> monitor_claude_esp32`.

## El mismo monitor en la PC

```bash
monitor_claude_pc/correr.sh      # ventana con el mismo código de la placa; el ratón es el dedo
uvx --with pillow --from pyserial python -I serial_tools/pantalla.py --ambas /tmp/dos.png "V 2" C   # compara placa y PC
```

`monitor_claude_pc/shim/` imita lo justo de Arduino, así que la interfaz se prueba aquí en segundos sin subir nada.
Los ajustes de esa ventana no se guardan, y el sonido, el LED y los paneles solo existen en la placa.

## Mascota

`mascota_vizsla/tsuki_svg.py` dibuja a Tsuki en SVG, por piezas. `mascota_vizsla/hacer_sprites.sh <carpeta de fuentes>`
los convierte en `tsuki.h` y `letras.h` (generados: no editar a mano). Las fuentes son Barlow Semi Condensed (OFL).

Cada estado tiene 5 animaciones (`mascota_vizsla/variantes.py`): cambian al pasar de estado y cada 30 s. Para verlas todas juntas: `python3 mascota_vizsla/variantes.py salida.html`. Los sprites van comprimidos por tramos de color; las filas repetidas se guardan una sola vez.

## Color

En la placa: **Placa → Ajustar**. Se elige el panel (1 a 4), la saturación y el contraste; Guardar los deja en la placa.
Los colores de la interfaz están todos en `tema()`, en `monitor_claude_esp32.ino`; el acento es `ACENTO`.
