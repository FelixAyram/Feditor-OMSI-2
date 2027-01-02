# Usar Feditor desde una IA de internet

Feditor sigue abierto en la PC de cada persona y **llama hacia afuera**: no se abre ningún puerto del router. La IA trabaja
sobre el mapa abierto. Está apagado hasta que lo prendés, en **Herramientas > Asistente**. Hay dos maneras.

## 1. Con un enlace

«Un enlace para ChatGPT, Gemini, Grok, Claude…» > **Crear el enlace** > **Copiar el enlace**. En la IA, agregá un conector
MCP personalizado, pegá el enlace y elegí «sin inicio de sesión». Dejá Feditor abierto.

- El enlace no se puede adivinar (256 bits), vence en 1, 4 o 12 horas y se corta con un botón o al cerrar Feditor.
- Mientras está abierto se ve un aviso abajo del mapa, con quién dice ser la IA.
- Cada cambio espera tu «Aplicar» y se deshace con Ctrl+Z. Podés permitirle que no pregunte.
- Lo que borra, guarda, crea archivos, abre otros mapas o maneja vehículos viene cerrado. Se permite de a uno.
- **Quien tenga el enlace puede usarlo.** No lo publiques ni lo muestres en un video.

## 2. Copiando y pegando (sirve con cualquier IA gratis)

«Con cualquier IA gratis: copiar y pegar»: **1. Copiar el texto para la IA**, pegarlo en la IA y escribir al final qué querés;
copiar su respuesta entera; **2. Pegar lo que contestó**; mirar los pasos; **3. Hacerlo**. Después, **Copiar el resultado para
la IA** le cuenta cómo salió, y se sigue. No hay conexión ni cuenta de por medio.

## Qué acepta cada servicio (mirado el 2 de enero de 2027; cambia seguido)

| Servicio | Enlace (MCP) en la cuenta gratis | Fuente |
| --- | --- | --- |
| Claude | Sí, un conector personalizado | [claude.com](https://claude.com/docs/connectors/custom/add-unlisted.md) |
| Grok | Sí: «available to all Grok users», con MCP propio. Otros sitios dicen que pide plan pago: probalo | [docs.grok.com](https://docs.grok.com/grok/connectors) |
| Mistral (Le Chat / Vibe) | Sí | [docs.mistral.ai](https://docs.mistral.ai/vibe/work/web/connectors/mcp-connectors) |
| Gemini | Sólo en **Estados Unidos**, mayores de 18, en inglés, con cuenta personal y agregándolo en la web. La página no nombra los planes | [support.google.com](https://support.google.com/gemini/answer/17209137?hl=en) |
| ChatGPT | **No** en la gratis: usá la manera 2. La ayuda de OpenAI lo da para Business, Enterprise y Edu, en la web; para Plus y Pro hay versiones contrarias. Un GPT propio con «Actions» tampoco sirve: se retiraron para la mayoría el 11 de diciembre de 2026 y las cuentas personales no pueden crearlos | [conectores](https://help.openai.com/en/articles/12584461-developer-mode-and-mcp-apps-in-chatgpt), [GPTs](https://help.openai.com/en/articles/9300383-using-gpts-on-our-free-tier-faq), [pedido de usuarios](https://community.openai.com/t/support-custom-mcp-server-connections-for-chatgpt-free-users-and-on-android/1428282) |
| Meta: Muse | Parece que sí, pidiéndoselo en el chat y sólo en algunos países. No hay guía oficial de MCP | [about.fb.com](https://about.fb.com/news/2026/09/introducing-muse-small-business/), [guía ajena](https://wpnews.pro/news/meta-muse-vs-meta-ai-how-to-connect-an-mcp-server) |
| Meta AI (el chat común) | No | la misma guía ajena |
| Perplexity | No en la gratis, según guías ajenas | [hjarni.com](https://hjarni.com/mcp-fix/perplexity-mcp-connector-not-showing.md) |

Nada de esto se probó todavía con las cuentas de verdad. Donde dice que no, sirve la manera 2.

## El servidor: tres opciones

**A. El túnel gratis de Cloudflare (lo que viene puesto).** No hay que hacer nada ni pagar. Feditor baja `cloudflared`, el
mismo del modo cooperativo. Cloudflare avisa que estos túneles son «para pruebas», sin garantía de estar siempre, y que
[la dirección cambia cada vez](https://developers.cloudflare.com/tunnel/get-started/quick-tunnels/): hay que volver a pegar el enlace.

Mientras el enlace está abierto, si se corta internet el túnel vuelve solo con la misma dirección. Si el túnel se pierde, Feditor
abre otro: la dirección es otra, y lo avisa en pantalla con «Copiar el enlace nuevo» para cambiarlo en la IA.

**B. Un servidor propio** con `feditor-relay.mjs`: un archivo, Node 18 o más, sin dependencias. Da siempre el mismo dominio,
aunque cada enlace es nuevo. Sólo pasa mensajes: no guarda ni anota nada, pero quien lo maneja podría leerlos.

```bash
node feditor-relay.mjs
```

Escucha en `127.0.0.1:8787`. Delante va algo con HTTPS (Caddy, o el propio hosting), con `BEHIND_PROXY=1`, o sus certificados
en `TLS_CERT` y `TLS_KEY`. Las demás opciones están al principio del archivo. Se corre **una sola copia**: los enlaces viven en
su memoria. En Feditor, la dirección va en «Usar otro servidor».

| Dónde | Precio visto el 2 de enero de 2027 |
| --- | --- |
| [Fly.io](https://fly.io/docs/about/pricing/), 256 MB | unos US$ 2 por mes si está siempre prendida, más el tráfico |
| [Hetzner](https://www.hetzner.com/cloud/) | desde € 5,49 por mes, sin IVA |

Con `Dockerfile` alcanza en los dos. Un dominio se paga aparte; Fly da uno suyo.

**C. Publicar Feditor en el directorio de ChatGPT.** Sería la única forma de que una cuenta gratis de ChatGPT lo use sin copiar
y pegar. Pide un servidor propio siempre prendido, un inicio de sesión que una la cuenta con el Feditor de cada uno (no está
hecho) y la revisión de OpenAI. No está confirmado que lo acepten.

## Probar el servidor

```bash
node relay/test.mjs
```
