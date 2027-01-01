# Senda para Linux con Blood

La versión 0.4.0-alpha.2 usa Blood para las transiciones de dictado, la detección de silencio, el permiso de Enter, el inventario de modelos y la retención del historial. El proceso local de Rust ejecuta whisper.cpp en CPU y descarga modelos con verificación SHA-256. La interfaz usa GTK4 y libadwaita. La captura sigue en GStreamer y las integraciones de escritorio usan los portales. La aplicación y su compilación son independientes de .NET.

## Compilar y probar en Linux x86-64

Usa Rust 1.99.1, Python 3.11 o posterior, Clang con LLD, GTK4, libadwaita 1.5 o posterior, GStreamer con complementos base y el complemento PulseAudio para dictar. Desde la raíz del proyecto descarga y comprueba el [compilador de Blood](https://github.com/anomalyco/blood/releases/tag/v0.0.28).

```sh
mkdir -p artifacts/blood-tools
curl --fail --location https://github.com/anomalyco/blood/releases/download/v0.0.28/blood-0.0.28-linux-x86_64.tar.gz -o artifacts/blood.tar.gz
echo "6722f48ec0407017595c0539682077132385607710f1657e3766884a6483365b  artifacts/blood.tar.gz" | sha256sum -c - && tar xzf artifacts/blood.tar.gz -C artifacts/blood-tools
export PATH="$PWD/artifacts/blood-tools:$PATH"
export RUSTUP_TOOLCHAIN=1.99.1
sh migration/linux/build.sh
```

El script prepara las bibliotecas nativas y sus avisos, verifica el núcleo Blood, prueba el protocolo del proceso de inferencia y compila la aplicación. Usa `sh migration/linux/build.sh --offline` cuando la caché de dependencias ya esté preparada. Para abrir la compilación con preferencias y modelos independientes, ejecuta los siguientes comandos.

```sh
export LD_LIBRARY_PATH="$PWD/artifacts/blood-linux/native${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export SENDA_WORKER="$PWD/artifacts/native-engine/linux/Senda.Worker"
export XDG_CONFIG_HOME="$PWD/artifacts/blood-linux/config" XDG_DATA_HOME="$PWD/artifacts/blood-linux/data"
linux/target/release/senda-linux
```

## Flatpak

La compilación usa el SDK GNOME 50 y Rust dentro de Flatpak. La biblioteca Blood y el ejecutable de inferencia se generan previamente en el equipo de compilación y deben ser compatibles con la glibc de GNOME 50. El manifiesto conserva el identificador, los permisos y las rutas de la versión actual. Instala el paquete en una cuenta de pruebas aislada para evitar compartir datos con la instalación habitual.

```sh
flatpak --user remote-add --if-not-exists flathub https://flathub.org/repo/flathub.flatpakrepo
flatpak --user install flathub org.gnome.Platform//50 org.gnome.Sdk//50 org.freedesktop.Sdk.Extension.rust-stable//25.08
sh migration/linux/flatpak.sh
(cd artifacts && sha256sum -c Senda-Linux-SHA256SUMS.txt)
flatpak --user install ./artifacts/Senda-0.4.0-alpha.2-Linux-x64.flatpak
python3 scripts/linux-worker-smoke.py --flatpak --protocol-only --output artifacts/linux-smoke/flatpak-protocol.json
flatpak run io.github.AndrewQuest.Senda
```

Para comprobar la inferencia en CPU, sustituye `--protocol-only` por `--model RUTA/ggml-small-q5_1.bin --wave RUTA/ejemplo.wav --language es` o usa `--language en`. El WAV debe contener audio mono PCM16 a 16 kHz de un máximo de dos minutos. El resultado de la prueba incluye la transcripción. Usa archivos de prueba públicos o sintéticos. Comprueba además la captura, la cancelación, el foco y los permisos en sesiones Wayland de GNOME y KDE.