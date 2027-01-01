# Arquitectura de Senda

El dictado se procesa en el equipo. La aplicación conserva el audio en memoria durante la captura y la transcripción. Los modelos se guardan en disco y se pueden reutilizar sin conexión.

```mermaid
flowchart TD
    UI["Windows · GPUI en Rust"] <--> W["Win32 · C++"]
    L["Linux · GTK4 y libadwaita en Rust"] <--> P["Portales del escritorio"]
    W --> B["Blood · reglas del dictado"]
    L --> B
    W <-->|Pipes locales| E["Motor en Rust"]
    L <-->|Pipes locales| E
    E --> C["whisper.cpp · CPU o Vulkan en Windows"]
    E --> M["Modelos locales"]
    W --> D["Historial · DPAPI"]
    L --> S["Historial · clave en Secret Service"]
```

## Desde el atajo hasta el texto

1. Al iniciar el dictado se toma la preferencia de Enter y se identifica el destino cuando el escritorio lo permite. Windows usa la ventana activa para colocar la cápsula.
2. Windows captura con waveIn y Linux con GStreamer. El límite de cada grabación es de dos minutos.
3. Las reglas compartidas de Blood controlan las transiciones de estado y la detección de silencio. También intervienen en la selección de modelos, la retención del historial y la autorización de Enter.
4. El motor recibe el audio por un canal local y devuelve la transcripción. Windows admite CPU, CPU sin AVX y Vulkan. Linux usa CPU.
5. Si el escritorio impide verificar el destino, el texto queda disponible para copiar. Enter es opcional y se comprueba por separado. El despacho de una tecla no garantiza que la aplicación receptora haya procesado el texto.

## Integración con el escritorio

Windows mantiene la bandeja, los atajos y la captura en el proceso principal. La ventana de ajustes se ejecuta en otro proceso. El perfil reside en `%LOCALAPPDATA%\Senda`.

El Flatpak usa el identificador `io.github.AndrewQuest.Senda`. Los permisos y la información del foco disponibles dependen del escritorio. Linux muestra una notificación cuando no puede situar la cápsula sobre la ventana activa.

[Compilación y pruebas](../migration/README.md) · [Permisos de Linux](linux-flatpak.md)
