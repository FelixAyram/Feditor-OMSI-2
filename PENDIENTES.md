# Feditor 1.47 - estado y pendientes

Sin commit, sin subir y sin publicar. Los cambios de Feditor a openOMSI ya vienen aplicados en
`third_party/openOMSI` y tambien estan en `patches/openOMSI-feditor.patch`.

## Probado y funcionando
- Compila completo (visor y DLL de Rust). Pruebas de openOMSI (omsi-sim): 1038 bien, 0 fallas.
- F7 peaton / volver a subir. Celular con sus 9 apps (vistas en pantalla).
- Comprar la primera casa, dormir, cobrar el sueldo, tomar una linea, esperar el colectivo, subir y ver el recorrido.
- Partida vieja: carga con todo el progreso. Partida cortada: se recupera de la copia de seguridad.
- IA: ya no queda parada sin fin por una persona en la calzada (sigue habiendo esperas de 13 a 40 s en cruces cargados).

## Falta probar
- Gestos nuevos ("pase" y "gracias") mirados de cerca. FEDITOR_GESTURE=go|thanks los repite en quien esta parado;
  la prueba con FEDITOR_TEST_BOARD no saco fotos porque no encontro a nadie.
- Nafta, bateria y desgaste manejando; cargar en la estacion o en casa.
- Celular junto al minimapa (el mapa se corre al costado): compilado, no mirado.
- Comprar vehiculos, "Traer aca", pedir un viaje, garaje, partidas con nombre, colectivo propio.
- Caidas dentro del colectivo, cochecitos, segundo monitor, sonido real del tren.
- Pruebas propias de ffi/omsi_vehicle_ffi (cargo test --release --lib) despues de los ultimos cambios.

## Falta hacer
- Familias que caminen juntas y no tapen las puertas mientras esperan.
- Linea Rio de Janeiro - Lima.
- Publicar la 1.47, contestar los issues 7 a 10 y los anuncios en los foros (con permiso del autor).
