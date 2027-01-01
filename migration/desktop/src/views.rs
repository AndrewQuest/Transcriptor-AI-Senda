use super::*;

#[derive(Clone, Copy)]
struct Palette {
    bg: u32,
    side: u32,
    panel: u32,
    field: u32,
    hover: u32,
    text: u32,
    sub: u32,
    accent: u32,
    mint: u32,
}
impl State {
    fn colors(&self) -> Palette {
        if self.data["AppliedTheme"] == "light" {
            Palette {
                bg: 0xf5f6f8,
                side: 0xffffff,
                panel: 0xffffff,
                field: 0xebeef4,
                hover: 0xdce2eb,
                text: 0x172235,
                sub: 0x516076,
                accent: 0xffb68b,
                mint: 0x1c755e,
            }
        } else {
            Palette {
                bg: 0x101720,
                side: 0x131c28,
                panel: 0x1c2635,
                field: 0x29374a,
                hover: 0x384b64,
                text: 0xeaf0fa,
                sub: 0xabbdd4,
                accent: 0xf5b28b,
                mint: 0xa5dfcc,
            }
        }
    }
    fn note(&self, text: impl Into<SharedString>) -> Div {
        div()
            .text_size(px(13.))
            .line_height(px(20.))
            .text_color(rgb(self.colors().sub))
            .child(text.into())
    }
    fn title(&self, text: impl Into<SharedString>) -> Div {
        div()
            .text_size(px(18.))
            .font_weight(FontWeight::SEMIBOLD)
            .child(text.into())
    }
    fn card(&self) -> Div {
        col()
            .p_5()
            .rounded_xl()
            .bg(rgb(self.colors().panel))
            .gap_3()
            .flex_none()
    }
    fn button(
        &self,
        cx: &mut Context<Senda>,
        label: impl Into<SharedString>,
        action: &str,
        primary: bool,
    ) -> Stateful<Div> {
        self.cmd(cx, label, action, "", "", primary)
    }
    fn cmd(
        &self,
        cx: &mut Context<Senda>,
        label: impl Into<SharedString>,
        action: &str,
        key: &str,
        value: &str,
        primary: bool,
    ) -> Stateful<Div> {
        let c = self.colors();
        let (a, k, v) = (action.to_owned(), key.to_owned(), value.to_owned());
        let id = SharedString::from(format!("{a}/{k}/{v}"));
        div()
            .id(id)
            .px_3()
            .py_2()
            .rounded_lg()
            .cursor_pointer()
            .text_size(px(14.))
            .font_weight(FontWeight::MEDIUM)
            .bg(rgb(if primary { c.accent } else { c.field }))
            .text_color(rgb(if primary { 0x291f1b } else { c.text }))
            .hover(move |s| s.bg(rgb(if primary { 0xffcaaa } else { c.hover })))
            .child(label.into())
            .on_click(cx.listener(move |this, _, window, cx| {
                window.focus(&this.focus, cx);
                let s = &mut this.state;
                s.typing = false;
                if a != "capture" {
                    s.stop_capture()
                }
                let toggle = s.menu != k;
                s.menu.clear();
                match a.as_str() {
                    "nav" => s.navigate(&v),
                    "menu" => {
                        if toggle {
                            s.menu = k.clone()
                        }
                    }
                    "search" => s.typing = true,
                    "reset" => {
                        s.search.clear();
                        send("set", "Search", "")
                    }
                    "more" => s.limit += 20,
                    "capture" => send(
                        "capture",
                        "",
                        if s.b("CapturingHotkey") {
                            "false"
                        } else {
                            "true"
                        },
                    ),
                    _ => send(&a, &k, &v),
                }
                cx.notify();
            }))
    }
    fn select(&self, cx: &mut Context<Senda>, label: &str, key: &str, list: &str) -> Div {
        let choices = self.data[list]
            .as_array()
            .map(Vec::as_slice)
            .unwrap_or_default();
        let current = self.s(key);
        let text = choices
            .iter()
            .find(|o| o["Value"] == current)
            .and_then(|o| o["Label"].as_str())
            .unwrap_or("—");
        let open = self.menu == key;
        let mut widget = col().gap_2().child(div().child(label.to_owned())).child(
            self.cmd(
                cx,
                format!("{text}     {}", if open { "▴" } else { "▾" }),
                "menu",
                key,
                "",
                false,
            )
            .w_full(),
        );
        if open {
            let mut menu = col()
                .gap_1()
                .id(SharedString::from(format!("list-{key}")))
                .max_h(px(190.))
                .overflow_y_scroll();
            for item in choices {
                let val = item["Value"].as_str().unwrap_or_default();
                menu = menu.child(self.cmd(
                    cx,
                    item["Label"].as_str().unwrap_or("").to_owned(),
                    "set",
                    key,
                    val,
                    current == val,
                ));
            }
            widget = widget.child(menu);
        }
        widget
    }
    fn toggle(&self, cx: &mut Context<Senda>, label: &str, key: &str) -> Div {
        let on = self.b(key);
        row()
            .child(
                self.cmd(
                    cx,
                    if on {
                        self.t("Sí", "On")
                    } else {
                        self.t("No", "Off")
                    },
                    "set",
                    key,
                    if on { "false" } else { "true" },
                    on,
                )
                .min_w(px(53.))
                .text_center(),
            )
            .child(div().flex_1().child(label.to_owned()))
    }
    fn wave(&self, scale: f32) -> Div {
        let mut wave = div().flex().items_center().gap(px(6. * scale)).flex_none();
        for h in [20., 38., 62., 46., 88., 106., 61., 82., 47., 33., 18.] {
            wave = wave.child(
                div()
                    .rounded_full()
                    .w(px(5. * scale))
                    .h(px(h * scale))
                    .bg(rgb(self.colors().accent)),
            );
        }
        wave
    }
    fn home(&self, cx: &mut Context<Senda>) -> Div {
        let hero=col().gap_3().flex_1()
        .child(self.title(self.t("Mantén. Habla. Suelta.","Hold. Speak. Release.")).text_size(px(23.)))
        .child(self.note(self.t("Haz clic donde quieras escribir y mantén el atajo mientras hablas. Al soltar, tu texto aparece allí.","Click where you want to type and hold the shortcut while speaking. Release to insert your text.")))
        .child(row().child(div().px_4().py_2().bg(rgb(self.colors().field)).rounded_lg().font_weight(FontWeight::SEMIBOLD).child(self.s("ActiveHotkey"))))
        .child(self.note(format!("●   {}",self.s("StateLabel"))).text_color(rgb(self.colors().mint)));
        let mut stats = row().px_2();
        for (key, text) in [
            (
                "TotalDictations",
                self.t("dictados guardados", "saved dictations"),
            ),
            ("TotalWords", self.t("palabras dictadas", "words dictated")),
            (
                "TotalMinutes",
                self.t("minutos de voz", "minutes of speech"),
            ),
        ] {
            stats = stats.child(
                col()
                    .flex_1()
                    .child(self.title(self.s(key)).text_size(px(25.)))
                    .child(self.note(text)),
            );
        }
        let mut last = self
            .card()
            .child(self.title(self.t("Tu último dictado", "Last dictation")));
        if self.s("LastText").is_empty() {
            last=last.child(self.note(self.t("Tu próximo dictado aparecerá aquí. También podrás copiarlo o darle el último toque.","Your next dictation will appear here. You can copy or edit it.")));
        } else {
            last = last.child(self.s("LastText")).child(
                row()
                    .child(self.button(cx, self.t("Copiar texto", "Copy text"), "copy", true))
                    .child(self.button(cx, self.t("Corregir", "Correct"), "correct", false)),
            );
        }
        for name in ["LastCaptureDetails", "LastRunDetails"] {
            if !self.s(name).is_empty() {
                last = last.child(self.note(self.s(name)))
            }
        }
        col()
            .gap_5()
            .child(
                self.card()
                    .p_7()
                    .child(row().gap_7().child(hero).child(self.wave(1.))),
            )
            .child(stats)
            .child(last)
            .child(self.note(self.t(
                "Esc cancela el dictado. Cerrar esta ventana deja Senda en la bandeja.",
                "Esc cancels dictation. Closing this window leaves Senda in the tray.",
            )))
    }
    fn history(&self, cx: &mut Context<Senda>) -> Div {
        let text = if self.search.is_empty() && !self.typing {
            self.t("Buscar en historial", "Search history").to_owned()
        } else {
            format!("{}{}", self.search, if self.typing { "│" } else { "" })
        };
        let mut body = col().gap_3().child(
            row()
                .child(self.button(cx, text, "search", false).flex_1().truncate())
                .child(self.button(cx, "×", "reset", false))
                .child(self.button(
                    cx,
                    self.t("Borrar historial", "Clear history"),
                    "clear",
                    false,
                )),
        );
        let entries = self.data["History"]
            .as_array()
            .map(Vec::as_slice)
            .unwrap_or_default();
        if entries.is_empty() {
            body = body.child(self.card().child(
                self.note(self.t("No hay dictados para mostrar.", "No dictations to display.")),
            ))
        }
        for entry in entries.iter().take(self.limit) {
            let field = |k: &str| entry[k].as_str().unwrap_or_default().to_owned();
            body = body.child(
                self.card()
                    .child(
                        row()
                            .justify_between()
                            .child(self.note(field("Date")))
                            .child(self.cmd(
                                cx,
                                self.t("Copiar", "Copy"),
                                "copyHistory",
                                "",
                                &field("Id"),
                                false,
                            )),
                    )
                    .child(field("Text"))
                    .child(self.note(field("Details"))),
            );
        }
        if entries.len() > self.limit {
            body = body.child(self.button(cx, self.t("Mostrar más", "Show more"), "more", false))
        }
        body
    }

    fn settings(&self, cx: &mut Context<Senda>) -> Div {
        let general = self
            .card()
            .child(self.title(self.t("Un espacio cómodo", "Make it yours")))
            .child(self.select(
                cx,
                self.t("Idioma de la interfaz", "Interface language"),
                "InterfaceLanguage",
                "InterfaceLanguages",
            ))
            .child(self.select(cx, self.t("Apariencia", "Appearance"), "Theme", "Themes"))
            .child(self.toggle(
                cx,
                self.t(
                    "Cristal y transparencias en la cápsula",
                    "Glass and transparency in the overlay",
                ),
                "UseGlassEffects",
            ));
        let mut models = self
            .card()
            .child(self.title(self.t("Modelo de voz", "Speech model")))
            .child(
                div()
                    .font_weight(FontWeight::SEMIBOLD)
                    .child(self.s("ModelName")),
            )
            .child(self.note(self.s("ModelPath")).truncate());
        if self.b("CanManageModels") {
            if self.data["InstalledModels"]
                .as_array()
                .is_some_and(|l| !l.is_empty())
            {
                models = models.child(self.select(
                    cx,
                    self.t("Modelos instalados", "Installed models"),
                    "SelectedInstalledModel",
                    "InstalledModels",
                ));
                if self.s("SelectedInstalledModel") != self.s("ModelPath")
                    && !self.s("SelectedInstalledModel").is_empty()
                {
                    models = models.child(
                        row()
                            .child(self.button(
                                cx,
                                self.t("Usar como predeterminado", "Set as default"),
                                "use",
                                true,
                            ))
                            .child(self.button(
                                cx,
                                self.t("Borrar modelo", "Delete model"),
                                "delete",
                                false,
                            )),
                    );
                }
                models = models.child(self.note(self.t(
                    "Para borrar el modelo activo, elige primero otro predeterminado.",
                    "To delete your active model, choose another default first.",
                )));
            }
            models=models.child(row().child(self.button(cx,self.t("Actualizar lista","Refresh list"),"refresh",false)))
          .child(self.select(cx,self.t("Descargar otro modelo multilingüe","Download another multilingual model"),"DownloadModelFile","DownloadModels"))
          .child(self.note(self.t("Los modelos funcionan sin conexión. Descargar o importar uno lo establece como predeterminado.","All models work offline. Downloading or importing one sets it as your default.")))
          .child(row().child(self.button(cx,self.t("Descargar modelo","Download model"),"download",true))
          .child(self.button(cx,self.t("Importar modelo","Import model"),"import",false)));
        } else if self.b("Downloading") {
            models = models.child(
                row()
                    .child(format!(
                        "{:.0} %",
                        self.data["DownloadProgress"].as_f64().unwrap_or_default()
                    ))
                    .child(self.button(
                        cx,
                        self.t("Cancelar descarga", "Cancel download"),
                        "cancel",
                        false,
                    )),
            );
        }
        let mut speech = self
            .card()
            .child(self.title(self.t("Tu forma de dictar", "Dictation")))
            .child(self.select(cx, self.t("Idioma", "Language"), "Language", "Languages"))
            .child(self.select(
                cx,
                self.t("Atajo al mantener pulsado", "Hold to dictate"),
                "HotkeyPreset",
                "HotkeyChoices",
            ));
        if self.s("HotkeyPreset") == "custom" {
            speech = speech
                .child(row().child(self.s("HotkeyDisplay")).child(self.button(
                    cx,
                    if self.b("CapturingHotkey") {
                        self.t("Cancelar", "Cancel")
                    } else {
                        self.t("Grabar atajo", "Record shortcut")
                    },
                    "capture",
                    true,
                )))
                .child(self.note(self.t(
                    "Usa Ctrl, Alt o Mayús con una tecla, o F1–F24. Esc cancela.",
                    "Use Ctrl, Alt or Shift with a key, or F1–F24. Esc cancels.",
                )));
            if !self.s("ShortcutError").is_empty() {
                speech = speech.child(self.note(self.s("ShortcutError")))
            }
        }
        speech=speech.child(self.select(cx,self.t("Micrófono","Microphone"),"MicrophoneIndex","Microphones"))
        .child(self.select(cx,self.t("Hilos de CPU","CPU threads"),"CpuThreads","ThreadOptions"))
        .child(self.select(cx,self.t("Liberar modelo tras inactividad (min)","Unload idle model after (min)"),"UnloadMinutes","UnloadOptions"))
        .child(self.select(cx,self.t("Aceleración","Acceleration"),"Acceleration","AccelerationModes"))
        .child(self.note(self.t("El cambio de aceleración se aplica al guardar.","Save to apply the new acceleration mode.")))
        .child(self.toggle(cx,self.t("Guiar puntuación (experimental)","Guide punctuation (experimental)"),"UsePunctuationPrompt"))
        .child(self.note(self.t("Selecciona Español o English para usar esta ayuda.","Choose Spanish or English to use this option.")))
        .child(self.toggle(cx,self.t("Pulsar Enter automáticamente después de pegar","Automatically press Enter after pasting"),"PressEnterAfterPaste"))
        .child(self.note(self.t("Al activar esta opción, Senda pulsará Enter después de pegar cada dictado. Esto puede enviar mensajes, confirmar acciones o ejecutar comandos según la aplicación.","When enabled, Senda presses Enter after pasting each dictation. This may send messages, confirm actions, or execute commands depending on the app.")));
        let privacy=self.card().child(self.title(self.t("Privacidad y segundo plano","Privacy and background")))
        .child(self.toggle(cx,self.t("Guardar historial local durante 30 días","Keep local history for 30 days"),"SaveHistory"))
        .child(self.note(self.t("Al desactivarlo y guardar, se elimina el historial existente. El audio se descarta siempre.","Turning this off and saving deletes existing history. Audio is always discarded.")))
        .child(self.toggle(cx,self.t("Iniciar en la bandeja al entrar en Windows","Start in tray when Windows starts"),"LaunchAtLogin"));
        col()
            .gap_4()
            .child(general)
            .child(models)
            .child(speech)
            .child(privacy)
    }
    pub(super) fn view(&self, cx: &mut Context<Senda>) -> Div {
        let c = self.colors();
        let mut side = col()
            .w(px(204.))
            .flex_none()
            .bg(rgb(c.side))
            .p_5()
            .gap_2()
            .child(
                row()
                    .py_2()
                    .child(self.wave(0.26))
                    .child(self.title("senda").text_size(px(29.))),
            )
            .child(
                self.note(self.t("Un espacio para tu voz.", "A space for your voice."))
                    .mb_6(),
            );
        for (page, label, icon) in [
            ("home", self.t("Inicio", "Home"), "⌂"),
            ("history", self.t("Historial", "History"), "≡"),
            ("settings", self.t("Ajustes", "Settings"), "☷"),
        ] {
            let active = page == self.page;
            side = side.child(
                self.cmd(cx, format!("{icon}    {label}"), "nav", "", page, false)
                    .py_3()
                    .bg(rgb(if active { c.field } else { c.side }))
                    .text_color(rgb(if active { c.text } else { c.sub })),
            );
        }
        side = side
            .child(div().flex_1())
            .child(
                self.note(self.t("●   Solo en tu equipo", "●   On this device"))
                    .text_color(rgb(c.mint)),
            )
            .child(self.note(self.t(
                "El audio se descarta al terminar.",
                "Audio is discarded after dictation.",
            )))
            .child(
                self.note(format!("{}  ·  Preview", self.s("AppVersion")))
                    .mt_3()
                    .text_size(px(11.)),
            );
        let (heading, caption, body) = match self.page.as_str() {
            "settings" => (
                self.t("A tu manera.", "Your preferences."),
                self.t(
                    "Ajusta cómo se ve Senda y cómo escucha tu voz.",
                    "Choose how Senda looks and listens.",
                ),
                self.settings(cx),
            ),
            "history" => (
                self.t("Tus palabras, a mano.", "Your words, within reach."),
                self.t(
                    "Tus dictados de los últimos 30 días, guardados en este equipo.",
                    "Your last 30 days of dictations, stored locally.",
                ),
                self.history(cx),
            ),
            _ => (
                self.t("Tu voz, a tu ritmo.", "Your voice, your pace."),
                self.t(
                    "Deja que las palabras salgan. Senda se encarga de escribirlas.",
                    "Speak freely. Senda writes it down.",
                ),
                self.home(cx),
            ),
        };
        let mut footer = row()
            .py_3()
            .flex_none()
            .border_t_1()
            .border_color(rgb(c.field))
            .child(self.note(self.s("Status")).flex_1());
        if self.page == "settings" {
            footer = footer.child(self.button(
                cx,
                self.t("Guardar ajustes", "Save settings"),
                "save",
                true,
            ))
        }
        let main = col()
            .flex_1()
            .min_w_0()
            .px_7()
            .pt_6()
            .gap_4()
            .child(
                col()
                    .gap_1()
                    .child(self.title(heading).text_size(px(29.)))
                    .child(self.note(caption)),
            )
            .child(
                div()
                    .id(SharedString::from(format!("scroll-{}", self.page)))
                    .flex_1()
                    .min_h_0()
                    .overflow_y_scroll()
                    .child(body.pb_4()),
            )
            .child(footer);
        div()
            .size_full()
            .flex()
            .bg(rgb(c.bg))
            .text_color(rgb(c.text))
            .text_size(px(15.))
            .font_family("Segoe UI")
            .child(side)
            .child(main)
    }
}
fn col() -> Div {
    div().flex().flex_col()
}
fn row() -> Div {
    div().flex().items_center().gap_3().flex_wrap()
}
