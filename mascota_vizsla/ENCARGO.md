# Encargo: mascota vizsla para una pantalla de 320x240

Crea con tu herramienta de generación de imágenes una mascota ORIGINAL: un perro vizsla húngaro.
No copies personajes, logotipos ni estilos de marcas existentes.

## Cómo es
- Vizsla reconocible: atlético y esbelto, hocico largo y cuadrado, cuello visible, patas finas, orejas largas,
  delgadas y caídas con punta redondeada, cola fina.
- Pelaje dorado rojizo cálido, casi de un solo tono (base #B9784A, sombra #A4673D, luz #C88F63).
  Nariz color hígado #7D4C38 (nunca negra). Ojos ámbar #D09040 grandes y tiernos.
- Collar turquesa #48DFE6 con una placa redonda pequeña.
- Estilo: ilustración 2D plana y simpática, formas grandes, pocos colores, sombreado de 2 tonos, contorno café
  oscuro fino y parejo. Cabeza algo grande. Debe entenderse a 100x100 px y la cara sola a 40x40 px.

## Archivos (en crudo/)
1. `modelo.png`: el personaje sentado de frente, cuerpo completo. Es la referencia de TODAS las demás.
2. Una hoja por estado, generada usando modelo.png como referencia para que sea el mismo perro:
   - `trabaja.png`: sentado detrás de una laptop oscura, tecleando con las patas, mirada concentrada.
   - `termino.png`: salta de alegría, ojos felices cerrados, lengua afuera, orejas al vuelo, cola moviéndose.
   - `permiso.png`: pose de muestra del vizsla: levanta una pata delantera y mira al espectador, atento.
   - `fallo.png`: sentado y triste, orejas caídas, mareado, cabeza ladeándose.
   - `calma.png`: dormido, enroscado, respirando.
3. `cara.png`: solo la cabeza, 5 expresiones en este orden: concentrada, feliz, atenta, triste, dormida.

## Formato de cada hoja
- Rejilla de 3 columnas x 2 filas = 6 cuadros de una animación que se repite en bucle (el 6 enlaza con el 1),
  en orden de lectura. Movimiento pequeño y claro entre cuadros. (cara.png: misma rejilla, sexta celda vacía.)
- Mismo tamaño, misma posición del suelo y mismo encuadre en las 6 celdas; nada toca ni cruza el borde de la celda.
- Fondo liso de un solo color verde puro #00FF00, sin sombras en el suelo, sin líneas de rejilla, sin texto, sin números.
- La imagen más grande que permita la herramienta, en PNG.

## Al terminar
Mira cada hoja. Repite UNA vez la que no cumpla (perro distinto, celdas desalineadas, texto). Luego escribe
`crudo/NOTAS.md` con lo que quedó bien y lo que no. No toques nada fuera de esta carpeta ni uses git.
