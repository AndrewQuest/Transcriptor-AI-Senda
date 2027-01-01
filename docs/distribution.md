# Instalar y actualizar Senda

## Windows

Descarga el [instalador EXE o el ZIP portable para Windows 11 x64](https://github.com/AndrewQuest/Transcriptor-AI-Senda/releases/tag/v0.4.0-alpha.2). Necesitas un micrófono. La aplicación funciona sin instalar .NET.

### Verificar la descarga

Los ejecutables todavía no tienen firma de editor. Descarga `SHA256SUMS.txt` desde la misma publicación y abre PowerShell en la carpeta de descargas. Para comprobar el instalador ejecuta

```powershell
Get-FileHash -Algorithm SHA256 .\Senda-Setup-0.4.0-alpha.2-win-x64.exe
```

Si descargaste el ZIP, sustituye el nombre por `Senda-0.4.0-alpha.2-Windows-x64.zip`. Compara el resultado con la línea correspondiente de `SHA256SUMS.txt`. Si difieren, descarta el archivo.

### Instalación

1. Ejecuta el EXE con tu usuario habitual. Conserva la ubicación propuesta.
2. Abre Senda desde el menú Inicio.
3. En **Ajustes → Modelo de voz**, descarga Whisper Base o selecciona un modelo instalado.
4. Prueba el atajo en Bloc de notas. Si Windows indica que falta una biblioteca de Visual C++, consulta el [redistribuible de Microsoft para x64](https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist).

### Actualizar

Senda no instala actualizaciones automáticamente.

1. Sal desde el icono de Senda junto al reloj. Cerrar la ventana principal la deja en segundo plano.
2. Descarga y verifica el instalador de Windows.
3. Ejecútalo con el mismo usuario y conserva la misma ubicación.
4. Abre Senda desde Inicio y comprueba la versión en la esquina inferior izquierda.

Los programas se instalan por defecto en `%LOCALAPPDATA%\Programs\Senda`. El perfil con los modelos, ajustes e historial se guarda por separado en `%LOCALAPPDATA%\Senda`.

Puedes actualizar sobre una instalación existente. Si vienes de la edición con .NET y quieres evitar que queden bibliotecas antiguas, desinstala primero Senda desde **Aplicaciones instaladas** y luego instala la edición nativa. Conserva la carpeta del perfil.

### ZIP portable

Extrae todo el ZIP en una carpeta nueva y ejecuta `Senda.exe`. Conserva las bibliotecas y subcarpetas incluidas. Para actualizar, sal desde la bandeja, extrae el ZIP en otra carpeta y actualiza los accesos directos. Las copias portables y la instalación del menú Inicio se actualizan por separado y comparten el perfil.

### Desinstalar

Utiliza **Aplicaciones instaladas** de Windows. La desinstalación conserva los modelos, los ajustes y el historial. Borrar manualmente `%LOCALAPPDATA%\Senda` elimina esos datos.

## Linux

Consulta la [guía de instalación y permisos del Flatpak](linux-flatpak.md).
