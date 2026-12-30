<p align="center">
  <img src="assets/banner.png" alt="Imperivm Resurrected" width="640">
</p>

<p align="center"><a href="README.md">English</a> · <b>Español</b> · <a href="README.it.md">Italiano</a></p>

# Imperivm Resurrected

Mod no oficial para **Imperivm: Great Battles of Rome HD** (Steam). Le da al juego lo que le faltaba para seguir vivo:
online sin abrir puertos, mods con un clic, controles a tu gusto y muchos arreglos.

> **Estado:** versión 1.0. Probada en partidas online de dos jugadores; todavía sin probar con más jugadores. Si algo falla, mira [Si algo falla](#si-algo-falla).

## Qué trae

- **Online por Steam**, sin abrir puertos ni usar VPN: salas, invitaciones a amigos, chat y reconexión si alguien se cae.
- **Mods con un clic** desde el propio juego, con perfiles, versiones y dependencias. Los mods se publican en
  [GameBanana](https://gamebanana.com/games/26069).
- **Controles configurables**: cualquier tecla del juego y de las órdenes, con preajustes.
- **Imagen moderna**: Direct3D 11, resoluciones actuales, ventana o pantalla completa sin parpadeos y overlay de Steam.
- **Sonido moderno**, autoguardado, panel de rendimiento y arreglos de cierres del juego original.
- **Informe de problemas** desde el propio juego, con los datos privados tapados.
- **Se actualiza solo**: el juego avisa cuando hay versión nueva.

### Turnos coordinados

Si una orden llega tarde, pasa al siguiente turno disponible y los demás pueden seguir jugando.
Imperivm elige a un jugador para coordinar los turnos. El creador conserva el control de la sala.

Los turnos coordinados se activan automáticamente en todas las partidas entre dos o más jugadores humanos: normales, clasificatorias, torneos y red local.
Funciona en salas públicas, con contraseña y Solo amigos. Basta con que todos tengáis el mod actualizado.

## Instalar

1. Descarga `imperivm-resurrected-setup-<versión>.exe` de la [última versión](https://github.com/THIONG/imperivm-resurrected/releases/latest) y ábrelo.
   Si Windows dice «Windows protegió su PC», pulsa Más información → Ejecutar de todas formas (el instalador no está firmado).
2. Pulsa Instalar. Encuentra el juego de Steam, quita los modos de compatibilidad de Windows, aparta restos de otros mods y restablece la resolución guardada.
3. Abre el juego desde Steam.

A mano: descomprime el zip de la misma versión en la carpeta del juego, donde está `gbr.exe` (en Steam: clic derecho en el juego → Administrar → Ver archivos locales).

Si al abrir el juego no aparece la carpeta `Logs\imperivm`, el mod no se está cargando. Quita el modo de compatibilidad de `gbr.exe` (Propiedades → Compatibilidad, también en «Cambiar la configuración para todos los usuarios»), desbloquea `winmm.dll` (Propiedades → Desbloquear) y revisa el antivirus. Más detalles en la [guía](https://www.imperivmresurrected.com/guide.html#not-loading).

Para quitarlo, abre otra vez el instalador y pulsa Desinstalar, o borra `winmm.dll`, `steam_api.dll` y la carpeta `imperivm-resurrected` de la carpeta del juego. No modifica ningún archivo del juego.

Hace falta el juego original de Steam. Este mod no incluye ningún archivo del juego.

## Si algo falla

En el menú principal del juego, pulsa el corazón de abajo a la izquierda y **Crear informe**. Se crea un zip con los registros
y los datos de tu equipo, sin tu usuario de Windows, tus IDs de Steam ni las IP. El mod no envía nada: lo adjuntas tú.

Después, [abre una incidencia](https://github.com/THIONG/imperivm-resurrected/issues/new/choose) con el zip, o pregunta en el
[Discord](https://discord.gg/6kCatX3Zbc). Los registros están en `Logs\imperivm\`, dentro de la carpeta del juego.

## Hacer mods

El **SDK** está en [`sdk/`](sdk): guías, herramientas y ejemplos para hacer contenido sin compilar nada, en
inglés ([empieza aquí](sdk/README.md)). Cada release lo adjunta como zip.
Los mods terminados se publican en [GameBanana](https://gamebanana.com/games/26069).

## Desarrollo

El código del mod está en `src/` (C++ para Windows, 32 bits), sus pruebas en `tests/` y las comprobaciones en `tools/`.
Cómo compilar, qué comprueba `tools\run-tests.bat` y cómo enviar un cambio: [CONTRIBUTING.md](CONTRIBUTING.md) (en inglés).
Compilar la DLL necesita el SDK de Steamworks de Valve, que no se incluye en este repositorio.

Cada release la comprueba `.github/workflows/release.yml` (etiqueta, hashes, firma y contenido del zip). Puedes hacer la misma
comprobación con una release descargada: `node tools/verify-release.js <carpeta>`.

## Licencia

- **Código** (`src/`, `tests/`, `tools/`): GPL-3.0-or-later con una excepción para Steamworks. Ver [LICENSE](LICENSE) y
  [ADDITIONAL-PERMISSION.md](ADDITIONAL-PERMISSION.md). Software de terceros: [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).
  Agradecimientos: [CREDITS.md](CREDITS.md).
- **SDK** (`sdk/`): MIT para el código y CC BY-SA 4.0 para las guías. Ver [sdk/LICENSE.md](sdk/LICENSE.md).
- **Imágenes** (`assets/`): todos los derechos reservados. Ver [assets/LICENSE.md](assets/LICENSE.md).

---

Imperivm Resurrected es un proyecto de aficionados. No está afiliado a FX Interactive ni a Haemimont Games, ni cuenta con su apoyo.
Imperivm y Great Battles of Rome son marcas de sus respectivos propietarios.
