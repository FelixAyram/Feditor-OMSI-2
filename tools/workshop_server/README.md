# El servidor del Workshop

Guarda la lista, los perfiles, las estrellas y las recetas de los mapas (unos KB cada una). Los buses son archivos de los releases de GitHub: acá sólo va su enlace y su SHA-256. Corre en Cloudflare Workers con una base D1; entra en el plan gratis.

El de Feditor es https://feditor-workshop.feditor.workers.dev. Lo que sigue es cómo se abrió; para un cambio en `worker.js` alcanza con `npx wrangler deploy`.

## Ponerlo en marcha (una vez)

Hace falta una cuenta de Cloudflare y Node. En esta carpeta:

1. `npx wrangler login`
2. `npx wrangler d1 create feditor-workshop` y copiar el `database_id` que muestra en `wrangler.toml`.
3. `npx wrangler d1 execute feditor-workshop --remote --file schema.sql`
4. `npx wrangler secret put ADMIN_TOKEN` e inventar una clave larga: con ella se suben buses y se modera. No se guarda en el repositorio.
5. `npx wrangler deploy`: muestra la dirección. Esa va en `kServer`, en `include/omsi/workshop.hpp`. Mientras esté vacía, la ventana dice que todavía no está abierto.

## Publicar un bus

Subir el archivo a un release de un repositorio de FelixAyram (Feditor no baja de otro lado) y avisarle al servidor:

    curl -X POST https://LA-DIRECCION/v1/admin/bus -H "Authorization: Bearer ADMIN_TOKEN" -H "Content-Type: application/json" \
      -d '{"title":"...","about":"...","version":"3","bytes":123,"sha256":"...","key":"...","url":"https://github.com/FelixAyram/..."}'

El mismo título otra vez es una versión nueva: conserva descargas y estrellas. El archivo (`.feditorbus`) es un .zip con `Vehicles/<bus>/` y `Fonts/` cerrado con AES-256-CBC: 16 bytes de IV y el resto cifrado. La clave (`key`, 64 hexadecimales) la da el servidor al instalar y no va en el repositorio ni en el release. Así el bus se instala desde Feditor; no impide que alguien copie después la carpeta ya instalada. Su release va aparte y **sin** marcar como "latest".

## Moderar

`/v1/admin/reports` muestra las denuncias; `/v1/admin/hide` y `/show` con `{"id":N}`; `/block` con `{"user":N}`. Con cinco denuncias un mapa se oculta solo. De cada persona se guarda un número, el hash de su clave y el nombre si puso uno; la IP sólo como un hash que cambia cada día, para los límites.

## Probarlo en la PC

`node --test test.mjs` corre las pruebas; `node test.mjs 8787` lo deja andando. Con `FEDITOR_TEST_WORKSHOP=http://127.0.0.1:8787` Feditor usa ése.
