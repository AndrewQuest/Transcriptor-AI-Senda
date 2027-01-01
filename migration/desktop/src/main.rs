#![cfg_attr(target_os = "windows", windows_subsystem = "windows")]
use gpui::{prelude::*, *};
use serde_json::{Value, json};
use std::io::{self, BufRead, Write};
mod views;

fn send(action: &str, key: &str, value: &str) {
    let command = json!({"Action":action,"Key":key,"Value":value});
    let mut out = io::stdout().lock();
    if writeln!(out, "{command}")
        .and_then(|_| out.flush())
        .is_err()
    {
        std::process::exit(0)
    }
}

#[derive(Default)]
struct State {
    data: Value,
    page: String,
    menu: String,
    search: String,
    typing: bool,
    gesture: Option<String>,
    limit: usize,
}
impl State {
    fn apply(&mut self, mut update: Value) -> bool {
        let Some(fields) = update.as_object_mut() else {
            return false;
        };
        let navigate = fields
            .remove("Page")
            .and_then(|p| p.as_str().map(str::to_owned));
        if let Some(Value::String(s)) = fields.get("Search") {
            if !self.typing {
                self.search = s.clone()
            }
        }
        if let Some(map) = self.data.as_object_mut() {
            map.append(fields)
        } else {
            self.data = update
        }
        if let Some(page) = navigate {
            self.navigate(&page);
            return true;
        }
        false
    }
    fn navigate(&mut self, page: &str) {
        self.page = page.to_owned();
        self.menu.clear();
        self.typing = false;
        self.limit = 20;
    }
    fn s(&self, k: &str) -> String {
        match &self.data[k] {
            Value::Null => String::new(),
            Value::String(s) => s.clone(),
            v => v.to_string(),
        }
    }
    fn b(&self, k: &str) -> bool {
        self.data[k].as_bool().unwrap_or(false)
    }
    fn t(&self, es: &'static str, en: &'static str) -> &'static str {
        if self.data["AppliedLanguage"] == "en" {
            en
        } else {
            es
        }
    }
    fn stop_capture(&mut self) {
        if self.b("CapturingHotkey") {
            send("capture", "", "false");
        }
        self.gesture = None;
    }
    fn key(&mut self, k: &Keystroke, cx: &App) {
        let m = k.modifiers;
        if k.key == "escape" {
            self.menu.clear();
            self.typing = false;
            self.stop_capture();
            return;
        }
        if self.b("CapturingHotkey") {
            if self.gesture.is_none() && !m.platform {
                let mut parts = vec![];
                if m.control {
                    parts.push("Ctrl")
                }
                if m.alt {
                    parts.push("Alt")
                }
                if m.shift {
                    parts.push("Shift")
                }
                parts.push(k.key.as_str());
                self.gesture = Some(parts.join(" + "));
            }
        } else if self.typing {
            match k.key.as_str() {
                "backspace" => {
                    self.search.pop();
                }
                "enter" => {
                    self.typing = false;
                    return;
                }
                "v" if m.control => {
                    if let Some(text) = cx.read_from_clipboard().and_then(|c| c.text()) {
                        self.search
                            .extend(text.chars().filter(|c| !c.is_control()).take(200))
                    }
                }
                "space" => self.search.push(' '),
                _ if !m.control && !m.platform => {
                    if let Some(c) = &k.key_char {
                        self.search.push_str(c)
                    } else {
                        return;
                    }
                }
                _ => return,
            }
            self.search = self.search.chars().take(200).collect();
            self.limit = 20;
            send("set", "Search", &self.search);
        } else if m.control && k.key == "s" && self.page == "settings" {
            send("save", "", "")
        }
    }
}
struct Senda {
    state: State,
    focus: FocusHandle,
}
impl Render for Senda {
    fn render(&mut self, _: &mut Window, cx: &mut Context<Self>) -> impl IntoElement {
        self.state
            .view(cx)
            .track_focus(&self.focus)
            .on_key_down(cx.listener(|this, e: &KeyDownEvent, _, cx| {
                this.state.key(&e.keystroke, cx);
                cx.notify()
            }))
            .on_key_up(cx.listener(|this, _: &KeyUpEvent, _, _| {
                if let Some(value) = this.state.gesture.take() {
                    send("gesture", "", &value)
                }
            }))
    }
}
fn main() {
    let (tx, rx) = async_channel::bounded(4);
    std::thread::spawn(move || {
        for line in io::stdin().lock().lines().map_while(Result::ok) {
            let Ok(data) = serde_json::from_str::<Value>(&line) else {
                std::process::exit(2)
            };
            if tx.send_blocking(data).is_err() {
                break;
            }
        }
    });
    let Ok(first) = rx.recv_blocking() else {
        return;
    };
    gpui_platform::application().run(move |cx: &mut App| {
        let bounds = Bounds::centered(None, size(px(1050.), px(740.)), cx);
        let opening = cx.open_window(
            WindowOptions {
                window_bounds: Some(WindowBounds::Windowed(bounds)),
                window_min_size: Some(size(px(800.), px(535.))),
                titlebar: Some(TitlebarOptions {
                    title: Some("Senda".into()),
                    ..Default::default()
                }),
                ..Default::default()
            },
            move |window, cx| {
                cx.new(|cx: &mut Context<Senda>| {
                    let focus = cx.focus_handle();
                    window.focus(&focus, cx);
                    cx.observe_window_activation(window, |this, win, cx| {
                        if !win.is_window_active() {
                            this.state.stop_capture();
                            cx.notify()
                        }
                    })
                    .detach();
                    let mut state = State::default();
                    state.apply(first);
                    window.set_window_title(
                        state.t("Senda — Dictado local", "Senda — Local dictation"),
                    );
                    Senda { state, focus }
                })
            },
        );
        cx.on_window_closed(|cx, _| cx.quit()).detach();
        cx.spawn(async move |cx| {
            let Ok(handle) = opening.await else {
                std::process::exit(3)
            };
            while let Ok(data) = rx.recv().await {
                if cx
                    .update(|cx| {
                        handle.update(cx, |view, win, cx| {
                            if view.state.apply(data) {
                                win.activate_window()
                            }
                            win.set_window_title(
                                view.state
                                    .t("Senda — Dictado local", "Senda — Local dictation"),
                            );
                            cx.notify()
                        })
                    })
                    .is_err()
                {
                    break;
                }
            }
            cx.update(|cx| cx.quit());
        })
        .detach();
        cx.activate(true);
    });
}

#[cfg(test)]
mod tests {
    use super::{State, json};
    #[test]
    fn deltas_retain_history_and_page() {
        let mut s = State::default();
        assert!(s.apply(json!({"Page":"settings","History":[{"Text":"hola"}]})));
        s.navigate("history");
        assert!(!s.apply(json!({"Page":null,"DownloadProgress":42})));
        assert_eq!(s.page, "history");
        assert_eq!(s.data["History"][0]["Text"], "hola");
        s.apply(json!({"History":[]}));
        assert_eq!(s.data["History"], json!([]));
    }
    #[test]
    fn unapplied_changes_do_not_switch_ui() {
        let mut s = State::default();
        s.apply(json!({"AppliedLanguage":"es","InterfaceLanguage":"en"}));
        assert_eq!(s.t("Inicio", "Home"), "Inicio");
        assert!(!s.b("PressEnterAfterPaste"));
        s.apply(json!({"AppliedLanguage":"en"}));
        assert_eq!(s.t("Inicio", "Home"), "Home");
    }
}
