#include "services/codeshot/CodeShotInternal.h"

namespace FFChan {
namespace codeshot {

const QVector<ThemeDef> &themeDefs() {
  static const QVector<ThemeDef> defs = {
      {"one-dark", "One Dark", true, "#282c34", "#30343e", "#21252b", "#abb2bf", "#5c6370", "#c678dd", "#98c379",
       "#d19a66", "#61afef", "#e5c07b", "#d19a66", "#4b5263", "#61afef"},
      {"dracula", "Dracula", true, "#282a36", "#303342", "#21222c", "#f8f8f2", "#6272a4", "#ff79c6", "#f1fa8c",
       "#bd93f9", "#50fa7b", "#8be9fd", "#ffb86c", "#44475a", "#bd93f9"},
      {"monokai", "Monokai", true, "#272822", "#2f3028", "#1e1f1c", "#f8f8f2", "#75715e", "#f92672", "#e6db74",
       "#ae81ff", "#a6e22e", "#66d9ef", "#fd971f", "#49483e", "#a6e22e"},
      {"github-dark", "GitHub Dark", true, "#0d1117", "#161b22", "#010409", "#c9d1d9", "#8b949e", "#ff7b72", "#a5d6ff",
       "#79c0ff", "#d2a8ff", "#ffa657", "#ffa657", "#484f58", "#58a6ff"},
      {"github-light", "GitHub Light", false, "#ffffff", "#f6f8fa", "#eaeef2", "#24292f", "#6e7781", "#cf222e",
       "#0a3069", "#0550ae", "#8250df", "#953800", "#116329", "#8c959f", "#0969da"},
      {"nord", "Nord", true, "#2e3440", "#353c4a", "#272c36", "#d8dee9", "#616e88", "#81a1c1", "#a3be8c", "#b48ead",
       "#88c0d0", "#8fbcbb", "#d08770", "#4c566a", "#88c0d0"},
      {"solarized-dark", "Solarized Dark", true, "#002b36", "#073642", "#00212b", "#839496", "#586e75", "#859900",
       "#2aa198", "#d33682", "#268bd2", "#b58900", "#cb4b16", "#073642", "#268bd2"},
      {"solarized-light", "Solarized Light", false, "#fdf6e3", "#eee8d5", "#eee8d5", "#657b83", "#93a1a1", "#859900",
       "#2aa198", "#d33682", "#268bd2", "#b58900", "#cb4b16", "#93a1a1", "#268bd2"},
      {"tokyo-night", "Tokyo Night", true, "#1a1b26", "#202233", "#16161e", "#c0caf5", "#565f89", "#bb9af7", "#9ece6a",
       "#ff9e64", "#7aa2f7", "#2ac3de", "#e0af68", "#3b4261", "#7aa2f7"},
      {"catppuccin-mocha", "Catppuccin Mocha", true, "#1e1e2e", "#252537", "#181825", "#cdd6f4", "#6c7086", "#cba6f7",
       "#a6e3a1", "#fab387", "#89b4fa", "#f9e2af", "#f38ba8", "#45475a", "#89b4fa"},
  };
  return defs;
}

namespace {

Theme makeTheme(const ThemeDef &def) {
  Theme theme;
  theme.id = QString::fromLatin1(def.id);
  theme.name = QString::fromLatin1(def.name);
  theme.dark = def.dark;
  theme.background = QColor(QString::fromLatin1(def.background));
  theme.background2 = QColor(QString::fromLatin1(def.background2));
  theme.canvas = QColor(QString::fromLatin1(def.canvas));
  theme.foreground = QColor(QString::fromLatin1(def.foreground));
  theme.comment = QColor(QString::fromLatin1(def.comment));
  theme.keyword = QColor(QString::fromLatin1(def.keyword));
  theme.string = QColor(QString::fromLatin1(def.string));
  theme.number = QColor(QString::fromLatin1(def.number));
  theme.function = QColor(QString::fromLatin1(def.function));
  theme.type = QColor(QString::fromLatin1(def.type));
  theme.preprocessor = QColor(QString::fromLatin1(def.preprocessor));
  theme.lineNumber = QColor(QString::fromLatin1(def.lineNumber));
  theme.accent = QColor(QString::fromLatin1(def.accent));
  theme.border = def.dark ? QColor(255, 255, 255, 38) : QColor(0, 0, 0, 30);
  return theme;
}

} // namespace

const QVector<Theme> &allThemes() {
  static const QVector<Theme> themes = [] {
    QVector<Theme> out;
    out.reserve(themeDefs().size());
    for (const ThemeDef &def : themeDefs())
      out.append(makeTheme(def));
    return out;
  }();
  return themes;
}

const Theme &themeById(const QString &id) {
  const QVector<Theme> &themes = allThemes();
  for (const Theme &theme : themes) {
    if (theme.id == id)
      return theme;
  }
  return themes.first();
}

QColor blendColor(const QColor &front, const QColor &back, double backWeight) {
  const double w = qBound(0.0, backWeight, 1.0);
  return QColor::fromRgbF(front.redF() * (1.0 - w) + back.redF() * w, front.greenF() * (1.0 - w) + back.greenF() * w,
                          front.blueF() * (1.0 - w) + back.blueF() * w);
}

QColor roleColor(Role role, const Theme &theme) {
  switch (role) {
  case Role::Comment:
    return theme.comment;
  case Role::Keyword:
    return theme.keyword;
  case Role::String:
    return theme.string;
  case Role::Number:
    return theme.number;
  case Role::Function:
    return theme.function;
  case Role::Type:
    return theme.type;
  case Role::Preprocessor:
    return theme.preprocessor;
  case Role::Text:
  default:
    return theme.foreground;
  }
}

} // namespace codeshot
} // namespace FFChan
