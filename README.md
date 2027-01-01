# Senda

**Dictado local en español e inglés para Windows y Linux.** Mantén pulsado un atajo, habla y suéltalo para transcribir. Senda procesa la voz en tu equipo con Whisper. Una vez descargado el modelo, puedes dictar sin conexión.

![Inicio de Senda para Windows en modo oscuro](docs/images/windows-home.png)

## Descargar Senda 0.4.0-alpha.2

| Sistema | Descarga | Verificación |
| --- | --- | --- |
| **Windows 11 x64** | [Instalador EXE](https://github.com/AndrewQuest/Transcriptor-AI-Senda/releases/download/v0.4.0-alpha.2/Senda-Setup-0.4.0-alpha.2-win-x64.exe) | [SHA-256](https://github.com/AndrewQuest/Transcriptor-AI-Senda/releases/download/v0.4.0-alpha.2/SHA256SUMS.txt) |
| Windows 11 x64, portable | [ZIP portable](https://github.com/AndrewQuest/Transcriptor-AI-Senda/releases/download/v0.4.0-alpha.2/Senda-0.4.0-alpha.2-Windows-x64.zip) | [SHA-256](https://github.com/AndrewQuest/Transcriptor-AI-Senda/releases/download/v0.4.0-alpha.2/SHA256SUMS.txt) |
| **Linux x64** | [Flatpak](https://github.com/AndrewQuest/Transcriptor-AI-Senda/releases/download/linux-v0.4.0-alpha.2/Senda-0.4.0-alpha.2-Linux-x64.flatpak) | [SHA-256](https://github.com/AndrewQuest/Transcriptor-AI-Senda/releases/download/linux-v0.4.0-alpha.2/Senda-Linux-SHA256SUMS.txt) |

Estas versiones son preliminares. Consulta las notas de [Windows](https://github.com/AndrewQuest/Transcriptor-AI-Senda/releases/tag/v0.4.0-alpha.2) o [Linux](https://github.com/AndrewQuest/Transcriptor-AI-Senda/releases/tag/linux-v0.4.0-alpha.2). En GitHub, los archivos **Source code** contienen el código fuente. Para instalar la aplicación, usa uno de los tres paquetes de la tabla.

## Windows

Necesitas un micrófono y Windows 11 de 64 bits. El dictado funciona en CPU, sin GPU dedicada ni .NET. El instalador y el ZIP todavía no tienen firma de editor. Antes de abrirlos, compara su [SHA-256](docs/distribution.md#verificar-la-descarga) con el de la publicación.

1. Ejecuta el **instalador EXE** con tu usuario habitual y abre Senda desde Inicio. Si elegiste el ZIP, extrae **todo el contenido** en una carpeta nueva y ejecuta `Senda.exe`.
2. En **Ajustes → Modelo de voz**, elige **Whisper Base** para comenzar y pulsa **Descargar modelo**. También puedes importar un modelo Whisper GGML compatible en formato `.bin`.
3. Haz clic en un documento, por ejemplo en Bloc de notas. Mantén **Ctrl + Alt + Espacio** mientras hablas y suelta para transcribir y pegar. **Esc** cancela.
4. Si el destino cambia o el editor bloquea el pegado, abre Senda desde el icono junto al reloj y pulsa **Copiar**. Puedes corregir el último dictado. Senda únicamente permite reemplazarlo si logra verificar que el texto sigue intacto.

La cápsula aparece en el monitor de la aplicación activa. Cerrar la ventana principal deja Senda en la bandeja. Para terminar el proceso elige **Salir** en su icono.

### Actualizar

Sal de Senda desde la bandeja y ejecuta el nuevo instalador con el mismo usuario y en la misma ubicación. Si utilizas la versión portable, extrae el ZIP en otra carpeta y actualiza tus accesos directos. Ambas variantes comparten el perfil local. Consulta la [guía de actualización](docs/distribution.md#actualizar) para evitar mezclar archivos de distintas versiones.

<details>
<summary><strong>Ajustes en español e inglés</strong></summary>

![Ajustes en español y tema oscuro](docs/images/windows-settings.png)

![Ajustes en inglés y tema claro](docs/images/windows-english.png)

</details>

## Linux

Instala el [Flatpak y sus dependencias](docs/linux-flatpak.md#instalar). Abre Senda, selecciona el micrófono y descarga un modelo. Usa **Grabar / terminar** o autoriza un atajo si tu escritorio lo permite. El motor utiliza CPU.

**En Wayland, ten disponible el pegado manual.** Si Senda no puede verificar el destino, deja la transcripción lista para copiar y omite el pegado y Enter automáticos. El estado se muestra mediante notificaciones. La integración con GNOME y KDE y el uso de micrófonos físicos siguen en evaluación.

<details>
<summary><strong>Ver el Flatpak con una transcripción de ejemplo</strong></summary>

![Transcripción local en Linux con audio de prueba](docs/images/linux-dictation.png)

</details>

## Modelos de voz

Los cinco modelos son multilingües. El tamaño de la descarga es independiente de la memoria necesaria para ejecutar el modelo.

| Modelo de OpenAI | Descarga aproximada |
| --- | ---: |
| Whisper Tiny | 31 MiB |
| Whisper Base | 57 MiB |
| Whisper Small | 181 MiB |
| Whisper Medium | 514 MiB |
| Whisper Large v3 Turbo | 548 MiB |

Senda comprueba la suma SHA-256 de cada descarga. En **Modelos instalados**, selecciona **Usar como predeterminado** para conservar la elección al reiniciar. Antes de borrar el modelo activo, elige otro. Puedes volver a descargar cualquier modelo del catálogo. Liberarlo de la memoria tras un periodo de inactividad conserva el archivo en disco.

## Preferencias de dictado

- **Idioma**. La interfaz y el idioma del dictado se configuran por separado. Para frases cortas, prueba un idioma fijo en lugar de la detección automática.
- **Atajo en Windows**. Elige **Personalizado → Grabar atajo**, pulsa la combinación y guarda los ajustes.
- **Aceleración en Windows**. CPU es la opción inicial. Si tienes una GPU y un controlador compatibles, puedes seleccionar Vulkan y guardar. La primera transcripción incluye la carga del modelo.
- **Puntuación en Windows**. La guía experimental requiere seleccionar español o inglés. Revisa el texto antes de enviarlo.

**Enter automático está desactivado inicialmente.**

> Al activar esta opción, Senda pulsará Enter después de pegar cada dictado. Esto puede enviar mensajes, confirmar acciones o ejecutar comandos según la aplicación.

Senda omite Enter si fallan las comprobaciones de entrega. La pulsación de una tecla no confirma que otra aplicación haya recibido un mensaje.

## Privacidad

El audio permanece en memoria y se descarta tras cada dictado, con un límite de dos minutos. El historial de texto es opcional, con un máximo de 500 entradas y 30 días. Windows utiliza DPAPI y guarda los datos en `%LOCALAPPDATA%\Senda`. Linux utiliza una clave protegida por el almacén de secretos del escritorio. Senda no envía las grabaciones a un servicio de transcripción.

## Documentación

- [Instalación, actualización y desinstalación en Windows](docs/distribution.md)
- [Flatpak y permisos de Linux](docs/linux-flatpak.md)
- [Apariencia y cápsula](docs/appearance.md)
- [Arquitectura y diagrama de componentes](docs/architecture.md)
- [Compilar y probar](migration/README.md)
- [Licencias de terceros](THIRD-PARTY-NOTICES.md)
