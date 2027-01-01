# Compilar Senda 0.4.0-alpha.2

## Windows x64

Usa PowerShell 7, Python 3.11 o posterior, Rust 1.99.1 para MSVC x64, Visual Studio Build Tools con C++ y Windows SDK, LLVM con Clang y tar. Ejecuta desde la raíz del repositorio.

```powershell
./scripts/publish.ps1
./artifacts/publish/senda-native/Senda.exe --preview
```

El primer comando prepara Blood 0.0.28, compila los componentes, ejecuta las pruebas y revisa que los binarios x64 estén libres del runtime de .NET. La primera compilación necesita Internet. Con la caché preparada puedes añadir `-Offline`. El modo `--preview` muestra la interfaz con un perfil temporal. Para dictar, cierra la instancia anterior desde la bandeja y abre Senda.exe sin argumentos.

Para crear el instalador y el ZIP con sus sumas SHA-256, usa una carpeta de versión nueva.

```powershell
./scripts/install-inno.ps1
./scripts/publish.ps1 -Installer
./scripts/package-release.ps1
```

La salida queda en `artifacts/release/<versión>`. Los modelos se descargan por separado desde Ajustes.

## Componentes

- [Blood](blood/lib.blood) comparte las reglas de dictado mediante una interfaz binaria C.
- [Windows](native/) usa C++17 y Win32 para los servicios del escritorio. [La interfaz](desktop/) usa Rust y GPUI 0.3.0. El script adapta dos usos de funciones inestables de Rust en una copia local verificada de GPUI.
- [El motor](engine/) usa Rust y whisper.cpp. El script runtime.py verifica los paquetes Whisper.net.Runtime 1.9.1 mediante SHA-256 y extrae las bibliotecas nativas. La aplicación no carga ensamblados administrados.
- [Linux y Flatpak](linux/README.md) usan Rust, GTK4 y libadwaita con el mismo motor en CPU.

Consulta el [diagrama de componentes](../docs/architecture.md).
