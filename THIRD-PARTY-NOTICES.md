# Componentes externos de Senda

- [Blood](https://github.com/anomalyco/blood) 0.0.28, MIT. La biblioteca de Senda expone una interfaz C.
- [GPUI](https://github.com/zed-industries/gpui) y gpui-macros 0.3.0, Apache-2.0. La compilación de Windows adapta DropGuard y trim_prefix para Rust estable.
- [JSON for Modern C++](https://github.com/nlohmann/json) 3.12.0, MIT.
- [whisper.cpp y GGML](https://github.com/ggml-org/whisper.cpp), MIT. Las bibliotecas nativas proceden de los archivos de distribución de [Whisper.net 1.9.1](https://github.com/sandrohanea/whisper.net), MIT. Solo se extraen bibliotecas nativas y avisos. Senda llama directamente a la interfaz C de whisper.cpp.
- [Whisper](https://github.com/openai/whisper), MIT. Los modelos se descargan por separado desde [Hugging Face](https://huggingface.co/ggerganov/whisper.cpp).
- Las dependencias Rust se fijan en los archivos Cargo.lock. Los inventarios y avisos se incluyen en licenses/rust para Windows y en /app/share/licenses/senda para Linux. GTK4, libadwaita y GStreamer proceden del entorno GNOME del Flatpak.

Las licencias de los componentes externos corresponden a sus respectivos autores.
