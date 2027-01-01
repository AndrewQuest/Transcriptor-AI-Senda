# Senda 0.4.0-alpha.2 para Linux x64

Esta versión experimental incorpora el núcleo de dictado de Blood y un proceso nativo en Rust con whisper.cpp para CPU. Se mantiene la interfaz GTK4 con historial cifrado, modelos multilingües, atajos de escritorio y selección de micrófono. La descarga de modelos muestra su progreso.

El paquete mantiene el identificador y las rutas de datos de las versiones anteriores. En escritorios donde el destino o los modificadores no se pueden verificar, usa Copiar y pega el texto manualmente.

Comprueba el SHA-256 del archivo antes de instalarlo.

```sh
sha256sum -c Senda-Linux-SHA256SUMS.txt
flatpak --user remote-add --if-not-exists flathub https://flathub.org/repo/flathub.flatpakrepo
flatpak --user install ./Senda-0.4.0-alpha.2-Linux-x64.flatpak
flatpak run io.github.AndrewQuest.Senda
```