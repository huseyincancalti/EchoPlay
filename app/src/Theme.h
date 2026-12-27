#pragma once

#include <QColor>
#include <QObject>
#include <QQmlEngine>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class AppState;

// The whole look as tokens (colors, radii, blur, spacing, fonts, opacity, motion) in one JSON file. The
// shipped defaults are embedded in the exe; theme.json next to the exe overrides single tokens, read once
// at start. Tokens only, like a constrained userChrome.css: a user file can change the value of a token
// the defaults have, never add one or change its type.
// On top of the tokens, the choices made in Settings > Appearance, saved in AppState: an empty choice means
// the token's value. Surfaces that follow the mode (start screen, settings) read `colors`; chrome over the
// video stays dark in both modes and reads tokens.glass.
// QML: color: Theme.colors.text, radius: Theme.tokens.radius.lg, font.family: Theme.fontFamily
class Theme : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QVariantMap tokens READ tokens CONSTANT)
    Q_PROPERTY(QVariantMap colors READ colors NOTIFY modeChanged)
    Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY modeChanged)                 // "dark", "light", "system"
    Q_PROPERTY(bool dark READ dark NOTIFY modeChanged)                                  // the mode in effect
    // Empty = the token, "system" = Windows' accent color, followed live.
    Q_PROPERTY(QString accentChoice READ accentChoice WRITE setAccentChoice NOTIFY accentChanged)
    Q_PROPERTY(QColor accent READ accent NOTIFY accentChanged)
    Q_PROPERTY(QColor onAccent READ onAccent NOTIFY accentChanged)
    Q_PROPERTY(QString barStyle READ barStyle WRITE setBarStyle NOTIFY barStyleChanged) // "island", "full"
    Q_PROPERTY(QString fontFamily READ fontFamily WRITE setFontFamily NOTIFY fontChanged)
    Q_PROPERTY(int glassStrength READ glassStrength WRITE setGlassStrength NOTIFY glassChanged) // 0 less video .. 2 more, 3 no fill
    Q_PROPERTY(bool glassClear READ glassClear NOTIFY glassChanged) // strength 3: text and sliders get an outline instead
    Q_PROPERTY(int glassBlur READ glassBlur WRITE setGlassBlur NOTIFY glassChanged) // percent: 0 none, 35 as designed .. 100
    Q_PROPERTY(double blurScale READ blurScale NOTIFY glassChanged)                 // 1 = the blur.panel token
    // Percent of the designed text size, by part of EchoPlay: "all", and "bar", "menus", "playlist", "cut", "settings", "notices",
    // where 0 follows "all". TextSize hands it to the items.
    Q_PROPERTY(QVariantMap textSizes READ textSizes NOTIFY textSizesChanged)
    Q_PROPERTY(int textSizeMin READ textSizeMin CONSTANT)
    Q_PROPERTY(int textSizeMax READ textSizeMax CONSTANT)
    Q_PROPERTY(double barOpacity READ barOpacity NOTIFY glassChanged)
    Q_PROPERTY(double popoverOpacity READ popoverOpacity NOTIFY glassChanged)
    // False while Qt reads the installed fonts on another thread: any text made before would wait for all of them.
    Q_PROPERTY(bool fontsReady READ fontsReady NOTIFY fontsReadyChanged)
    Q_PROPERTY(QStringList fonts READ fonts NOTIFY fontsChanged)                        // bundled, then the user's

public:
    // fontsDir: where "Load font" keeps the user's font files.
    Theme(AppState *state, const QString &defaultsPath, const QString &userPath, const QString &fontsDir,
          QObject *parent = nullptr);

    QVariantMap tokens() const { return m_tokens; }
    QVariantMap colors() const { return m_tokens.value(dark() ? "dark" : "light").toMap(); }

    QString mode() const;
    void setMode(const QString &mode); // anything else is ignored
    bool dark() const;
    void setSystemDark(bool dark); // follows Windows' app mode once startGui() ran

    QString accentChoice() const;
    void setAccentChoice(const QString &color); // empty, "system" or a color name; anything else is ignored
    QColor accent() const;
    // Windows' accent pulled into a lightness that reads on the dark glass and on light panels, as VLC's redesign does.
    static QColor readableAccent(const QColor &color);
    // The token color with the better contrast on accent: any color can be picked.
    QColor onAccent() const;

    QString barStyle() const;
    void setBarStyle(const QString &style); // anything else is ignored

    QString fontFamily() const;
    void setFontFamily(const QString &family); // loads a bundled font the first time it is chosen
    QStringList fonts() const;
    bool fontsReady() const { return m_fontsReady; }

    int glassStrength() const;
    void setGlassStrength(int strength);  // clamped to 0..3
    bool glassClear() const { return glassStrength() == 3; }
    // Around text and icons while the panels are clear: dark around light text, light around dark text on a light panel.
    Q_INVOKABLE QColor outline(const QColor &text) const;
    int glassBlur() const;
    void setGlassBlur(int percent); // clamped to 0..100
    double blurScale() const;
    // Every screen was looked at in this range (tst_e2e textSizes): nothing is cut off or runs into its neighbor.
    static constexpr int TextSizeMin = 85, TextSizeMax = 130;
    int textSizeMin() const { return TextSizeMin; }
    int textSizeMax() const { return TextSizeMax; }
    QVariantMap textSizes() const;
    Q_INVOKABLE void setTextSize(const QString &part, int percent); // clamped; 0 for a part: as "all"; an unknown part is ignored
    double textScale(const QString &part) const;
    double barOpacity() const { return glassOpacity("bar"); }
    double popoverOpacity() const { return glassOpacity("popover"); }

    // Needs QGuiApplication, so tests stay guiless: loads the icon fonts and the chosen font, and follows
    // Windows' dark or light mode from now on.
    void startGui();
    // Settings > Appearance > Load font: copies the file to fontsDir and returns its family, empty when it
    // is not a font.
    Q_INVOKABLE QString loadFontFile(const QUrl &file);
    // Settings > Appearance: the user's theme file in their editor, created from the defaults when it is missing.
    Q_INVOKABLE void openThemeFile();

    static Theme *create(QQmlEngine *, QJSEngine *)
    {
        QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
        return s_instance;
    }
    static Theme *instance() { return s_instance; }
    static void setInstance(Theme *theme) { s_instance = theme; } // main.cpp, before QML loads

protected:
    bool eventFilter(QObject *watched, QEvent *event) override; // Windows' accent changed: the palette did

signals:
    void modeChanged();
    void accentChanged();
    void barStyleChanged();
    void fontChanged();
    void glassChanged();
    void textSizesChanged();
    void fontsChanged();
    void fontsReadyChanged();

private:
    double glassOpacity(const char *token) const;
    QString loadBundledFont(const QString &family);
    void scanUserFonts();
    void readSystemFonts();

    static inline Theme *s_instance = nullptr;
    AppState *m_state;
    QVariantMap m_tokens;
    QString m_defaultsPath;
    QString m_userPath;
    QString m_userDir;  // the folder of the user's theme.json: a font.file token is relative to it
    QString m_fontsDir;
    QStringList m_userFonts;
    bool m_guiStarted = false;
    bool m_fontsReady = false;
    bool m_systemDark = true;
    QColor m_systemAccent; // invalid until startGui()
};
