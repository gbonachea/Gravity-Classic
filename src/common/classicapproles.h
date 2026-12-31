#pragma once

#include <QStringList>
#include <QVector>

struct ClassicAppRole {
    QString label;
    QString icon;
    QStringList desktopIds;
};

inline const QVector<ClassicAppRole> classicAppRoles{
    {"Navegador Web", ":/gravity-classic/web-browser", {"firefox.desktop", "org.mozilla.firefox.desktop", "brave-browser.desktop", "chromium.desktop", "google-chrome.desktop"}},
    {"Gestor de Archivos", ":/gravity-classic/folder", {"org.kde.dolphin.desktop", "org.gnome.Nautilus.desktop", "thunar.desktop"}},
    {"Terminal", ":/gravity-classic/utilities-terminal", {"org.kde.konsole.desktop", "org.gnome.Terminal.desktop", "qterminal.desktop"}},
    {"Editor de Texto", ":/gravity-classic/accessories-text-editor", {"StellarTexto.desktop", "org.kde.kate.desktop", "org.gnome.TextEditor.desktop", "mousepad.desktop"}},
    {"Visor de Imágenes", ":/gravity-classic/image-viewer", {"stellar-picture.desktop", "org.kde.gwenview.desktop", "org.gnome.Loupe.desktop", "org.gnome.eog.desktop", "ristretto.desktop"}},
    {"Reproductor de Video", ":/gravity-classic/folder-videos", {"StellarPlayer.desktop", "vlc.desktop", "org.kde.haruna.desktop", "mpv.desktop"}},
    {"Centro de Software", ":/gravity-classic/software-center", {"org.kde.discover.desktop", "org.gnome.Software.desktop", "Stellar-Install.desktop"}},
};
