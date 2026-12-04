# Plan de la app de Mac y del emparejamiento (propuesta, sin implementar)

Estado: **borrador para aprobar**. Nada de esto está empezado. Orden pedido por Ignacio: #26, #23, #29, #21, #22.
Reglas que no cambian: la voz es no confiable (solo navegar y leer); aprobar, enviar o gastar siempre pide el toque en pantalla;
no se copia nada de Watt (ni código, ni arte, ni nombre, ni binarios); ningún token, SSID ni log serial entra al repo; el repo no se publica sin OK.

## 0. Qué ya existe y se reutiliza

| Pieza | Dónde | Estado |
|---|---|---|
| Voz en el aparato (xiaozhi) | launcher 0.4.5 | funciona; el audio va directo aparato → xiaozhi.me |
| Puente MCP de la nube | box, `bridge/xiaozhi-bridge` | conectado; reconexión corta (tope 45 s) |
| Herramientas MCP del aparato (abrir app, volumen, ánimo…) | rama `voice-mcp-f1` | hecha, falta QEMU completo; etapa 3 |
| Caras v4 | rama `faces-v4` | construida y comparada en QEMU |
| Roadmap de fase 3 | `docs/ROADMAP.md` | #20 a #29 y #49 a #52 |

Consecuencia importante: **xiaozhi.me solo ve la voz; el Mac solo vería texto** (decisión de privacidad de #21). Para STT en el Mac, o para verificar quién habla, hace falta una copia del audio. Eso es una decisión nueva y se lleva aparte (ver §7).

## 1. Alcance de la app (una sola app pequeña, "buddy-host")

- Proceso de barra de menús, escrito por nosotros (Swift o Python empaquetado; decidir en §7). Sin dependencias de Watt.
- Hace de **extremo del Mac** de tres cosas: emparejamiento (#26), túnel WSS (#23) y helper de hooks locales (#29). Luego STT (#21) y aprobación (#22) cuelgan de esa base.
- Guarda su secreto de emparejamiento en el Llavero de macOS, nunca en archivos del repo ni en logs.
- Una sola tarea pesada a la vez en el Mac: la app no lanza STT o QEMU en paralelo con otra tarea pesada.

## 2. Fase M1 — emparejamiento ECDH P-256 (#26)

Aparato: ESP32-S3, mbedTLS ya enlazado (no suma flash relevante). Mac: CryptoKit / `cryptography`.

1. Entrada: mantener la pantalla ~2 s o Ajustes > Emparejar (según #26). Sin pairing no hay túnel.
2. Intercambio de claves públicas efímeras P-256 por el canal local (QR que muestra el aparato y lee el Mac, o BLE NUS de #25).
3. **SAS**: ambos derivan 3 números de 2 cifras del transcript; el aparato los muestra y se confirman **girando el bisel hasta cada uno**. En el Mac se muestran los mismos. Si no coinciden, se cancela.
4. 3 intentos fallidos → hay que empezar de nuevo (y espera creciente).
5. Resultado: secreto compartido (HKDF) guardado en NVS cifrado del aparato (partición propia, nunca en el repo) y en el Llavero del Mac. El id del emparejado no se imprime ni se commitea.
6. Reconexión sin repetir el emparejado: desafío–respuesta HMAC con nonce de cada lado (anti-repetición).
7. Revocar: Ajustes > Olvidar Mac borra el secreto de ambos lados.

Se prueba en QEMU con un "Mac" simulado (script Python con las mismas primitivas) antes de tocar hardware.
**Listo cuando:** emparejar por giro y por QR, reconectar sin repetir, bloqueo a los 3 fallos, y vectores de prueba de HKDF/HMAC en tests de host (como `tests/xz`).

## 3. Fase M2 — túnel WSS directo (#23, decisión D6)

- Cliente WSS **saliente** del aparato hacia un puente (Mac o box). El token de dispositivo sale de M1 (HMAC), no de una cadena fija.
- Mismo canal para los eventos del protocolo propio (#25): mensajes cortos con tipo y campos, cada evento de entrada ≈ 20 B.
- Mismas lecciones que xiaozhi (0.4.3/0.4.5): `send_timeout` generoso (3 s), un error suelto no cierra la sesión, sin auto-reconexión de fondo (solo cuando el usuario lo pide), mensajes claros de error, reintentos 3 con 1,5 s y 3 s.
- **Alcance de red:** con el aparato en un hotspot del teléfono, el Mac no está en la misma red. Dos caminos: (a) el puente en el **box** (alcanzable desde cualquier red) y el Mac se conecta al mismo puente; (b) Tailscale entre Mac y box. El "Mac directo en la LAN" queda como optimización. Esto es una decisión abierta (§7), no se asume.
- Servicio nuevo expuesto = requiere OK de Ignacio (implica algo alcanzable).

## 4. Fase M3 — helper de Mac (#29, opcional, no bloqueante)

- Habla nuestro protocolo por el túnel; sirve para hooks locales (p. ej. la aprobación de #22 y atajos del Mac).
- Solo recibe órdenes de navegación y lectura por voz; **nada de borrar, flashear, enviar ni red saliente nueva** por voz.
- Entra después de M1 y M2; si no hay prisa, se difiere (pregunta #51).

## 5. Fase M4 — voz a texto en el host (#21)

- STT local en el Mac (whisper.cpp u otro motor local; elegir con una prueba de latencia y de RAM). Al agente solo llega texto.
- Autostop de partida: 20 s de silencio o 5 min. Deslizar descarta lo dicho, sin registro de contenido.
- Requiere un canal de audio aparato → Mac (copia del audio). Hoy el audio va solo a xiaozhi.me. Hay dos formas: tap-hablar-tap con la app de agentes (el audio solo va al Mac) o una copia del flujo de xiaozhi; la primera es más limpia y se recomienda.
- Mejor voz (ya documentada en ROADMAP): la verificación de hablante (sherpa-onnx / SpeechBrain / WeSpeaker / Resemblyzer) vive aquí; **no es autenticación**, solo un filtro de comodidad.

## 6. Fase M5 — hook genérico de aprobación (#22)

- El aparato muestra el comando o la acción; tocar permite; girar atrás deniega; sin respuesta el hook no decide (falla seguro) y el agente pregunta como siempre.
- Los encargos de voz **no aprueban nada**. Siempre el toque físico. La verificación de hablante nunca reemplaza el toque.
- Puerto, empaquetado y API estable: pregunta #52. Se propone un evento tipo `PermissionRequest` local que el helper de M3 reenvía al aparato por el túnel de M2.

## 7. Decisiones que necesito de Ignacio antes de M1

1. ¿Lenguaje de la app (Swift nativa vs Python empaquetado)? Recomendado: **Swift** para el Llavero y la barra de menús; Python solo para el STT.
2. ¿El puente del túnel vive en el **box** (funciona en cualquier red, también con hotspot) o en el **Mac** (solo misma red / Tailscale)? Recomendado: box primero.
3. ¿Se acepta un servicio WSS alcanzable (implica OK explícito) o solo túneles salientes?
4. ¿Copia de audio al Mac: solo en la app de agentes (recomendado) o también desde xiaozhi?
5. ¿Dónde vive el historial (#49): en el launcher (recomendado) o en un relay autenticado?

## 8. Pruebas, sin hardware primero

| Qué | Cómo | Dónde |
|---|---|---|
| Criptografía (ECDH, HKDF, HMAC, SAS) | vectores de prueba, tests de host | `tests/` |
| Flujo de emparejado y reconexión | QEMU + "Mac" simulado | `scripts/wtq3.sh` |
| Túnel y reintentos | servidor falso local que cae a propósito | tests de host |
| Aprobación y el no-aprobar-por-voz | escenario QEMU con eventos de voz falsos | QEMU |
| Hardware real | solo cuando Ignacio lo pida y esté conectado | flasheo en 0x410000 con checkpoint |

## 9. Orden, con puertas

M1 (#26) → M2 (#23) → M3 (#29, opcional) → M4 (#21) → M5 (#22). Cada fase termina con: pruebas verdes, QEMU sin pánicos, tamaño dentro del presupuesto (hoy ~97 % de 1,835,008 B; el límite duro es 4,128,768 B), un checkpoint y una línea de restauración. Ninguna fase se empieza sin el OK de Ignacio.
