#include "AppState.h"

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <algorithm>
#include <cstdlib>

AppState::AppState(const QString &path, QObject *parent) : QObject(parent), m_path(path)
{
    m_saveTimer.setSingleShot(true);
    m_saveTimer.setInterval(500);
    connect(&m_saveTimer, &QTimer::timeout, this, &AppState::save);
    load();
}

AppState::~AppState()
{
    if (m_saveTimer.isActive()) save();
}

void AppState::setLanguage(const QString &code)
{
    if (code == m_language) return;
    m_language = code;
    emit languageChanged();
    changed();
}

void AppState::setVolume(double volume)
{
    if (volume == m_volume) return;
    m_volume = volume;
    emit volumeChanged();
    changed();
}

void AppState::setQuality(const QString &quality)
{
    if (quality == m_quality) return;
    m_quality = quality;
    changed();
}

void AppState::setMixer(const MixerPrefs &prefs)
{
    if (prefs == m_mixer) return;
    m_mixer = prefs;
    changed();
}

void AppState::setEndMode(const QString &mode)
{
    if (mode == m_endMode) return;
    m_endMode = mode;
    changed();
}

void AppState::setSpeedFactor(double factor)
{
    if (factor == m_speedFactor) return;
    m_speedFactor = factor;
    changed();
}

void AppState::setSpeedStep(double step)
{
    if (step == m_speedStep) return;
    m_speedStep = step;
    changed();
}

QString AppState::directory() const { return QFileInfo(m_path).absolutePath(); }

void AppState::setScreenshotFolder(const QString &folder)
{
    if (folder == m_screenshotFolder) return;
    m_screenshotFolder = folder;
    changed();
}

void AppState::setScreenshotCustomPath(const QString &path)
{
    if (path == m_screenshotCustomPath) return;
    m_screenshotCustomPath = path;
    changed();
}

void AppState::setSeekStep(int seconds)
{
    if (seconds == m_seekStep) return;
    m_seekStep = seconds;
    changed();
}

void AppState::setVolumeMax(int percent)
{
    if (percent == m_volumeMax) return;
    m_volumeMax = percent;
    changed();
}

void AppState::setLoudnessBoost(bool on)
{
    if (on == m_loudnessBoost) return;
    m_loudnessBoost = on;
    changed();
}

void AppState::setLimitPeaks(bool on)
{
    if (on == m_limitPeaks) return;
    m_limitPeaks = on;
    changed();
}

void AppState::setLoudnessStrength(const QString &strength)
{
    if (strength == m_loudnessStrength) return;
    m_loudnessStrength = strength;
    changed();
}

void AppState::setAudioDevice(const QString &device)
{
    if (device == m_audioDevice) return;
    m_audioDevice = device;
    changed();
}

void AppState::setTracksOnOpen(const QString &tracks)
{
    if (tracks == m_tracksOnOpen) return;
    m_tracksOnOpen = tracks;
    changed();
}

void AppState::setPicture(const QString &name, int value)
{
    const auto it = m_picture.find(name);
    if (it == m_picture.end() || it.value().toInt() == value) return;
    it.value() = value;
    changed();
}

void AppState::setSubtitleScale(double scale)
{
    if (scale == m_subtitleScale) return;
    m_subtitleScale = scale;
    changed();
}

void AppState::setSubtitlePosition(int position)
{
    if (position == m_subtitlePosition) return;
    m_subtitlePosition = position;
    changed();
}

void AppState::setResumeMode(const QString &mode)
{
    if (mode == m_resumeMode) return;
    m_resumeMode = mode;
    changed();
}

void AppState::setFirstRunHintDone(bool done)
{
    if (done == m_firstRunHintDone) return;
    m_firstRunHintDone = done;
    changed();
}

bool AppState::setCut(const QString &name, const QVariant &value)
{
    const auto it = m_cut.find(name);
    QVariant checked = value;
    if (it == m_cut.end() || (it->typeId() == QMetaType::Bool) != (value.typeId() == QMetaType::Bool)
        || (it->typeId() == QMetaType::QString) != (value.typeId() == QMetaType::QString) || !checked.convert(it->metaType()))
        return false;
    if (name == "seconds") checked = std::clamp(checked.toInt(), 5, 120);
    if (name == "limit" && !QList<int>{0, 10, 20, 50, 100}.contains(checked.toInt())) return false;
    if (name == "keep_days" && !QList<int>{0, 1, 7, 30, 90}.contains(checked.toInt())) return false;
    if (name == "keep_gb" && !QList<int>{0, 1, 5, 10, 20}.contains(checked.toInt())) return false;
    if (name == "place" && !QStringList{"first", "before", "here", "last"}.contains(checked.toString())) return false;
    if (*it == checked) return false;
    *it = checked;
    changed();
    return true;
}

void AppState::setClickPauses(bool on)
{
    if (on == m_clickPauses) return;
    m_clickPauses = on;
    changed();
}

void AppState::setShowRemaining(bool on)
{
    if (on == m_showRemaining) return;
    m_showRemaining = on;
    changed();
}

void AppState::setAlwaysOnTop(bool on)
{
    if (on == m_alwaysOnTop) return;
    m_alwaysOnTop = on;
    changed();
}

void AppState::setWindowPlacement(const QVariantMap &placement)
{
    if (placement == m_windowPlacement) return;
    m_windowPlacement = placement;
    changed();
}

void AppState::setShortcuts(const QVariantMap &shortcuts)
{
    if (shortcuts == m_shortcuts) return;
    m_shortcuts = shortcuts;
    changed();
}

void AppState::setThemeMode(const QString &mode)
{
    if (mode == m_themeMode) return;
    m_themeMode = mode;
    changed();
}

void AppState::setAccentColor(const QString &color)
{
    if (color == m_accentColor) return;
    m_accentColor = color;
    changed();
}

void AppState::setBarStyle(const QString &style)
{
    if (style == m_barStyle) return;
    m_barStyle = style;
    changed();
}

void AppState::setFontFamily(const QString &family)
{
    if (family == m_fontFamily) return;
    m_fontFamily = family;
    changed();
}

void AppState::setGlassStrength(int strength)
{
    if (strength == m_glassStrength) return;
    m_glassStrength = strength;
    changed();
}

void AppState::setGlassBlur(int percent)
{
    if (percent == m_glassBlur) return;
    m_glassBlur = percent;
    changed();
}

bool AppState::setTextSize(const QString &part, int percent)
{
    const auto it = m_textSizes.find(part);
    if (it == m_textSizes.end() || it->toInt() == percent) return false;
    *it = percent;
    changed();
    return true;
}

void AppState::setBarHideAfter(double seconds)
{
    if (seconds == m_barHideAfter) return;
    m_barHideAfter = seconds;
    changed();
}

void AppState::setIdleLine(bool on)
{
    if (on == m_idleLine) return;
    m_idleLine = on;
    changed();
}

void AppState::setUpdateLastChecked(qint64 epochSeconds)
{
    if (epochSeconds == m_updateLastChecked) return;
    m_updateLastChecked = epochSeconds;
    changed();
}

void AppState::setReleaseNotes(const QString &version, const QString &text)
{
    if (version == m_notesVersion && text == m_notesText) return;
    m_notesVersion = version;
    m_notesText = text;
    changed();
}

void AppState::changed()
{
    m_saveTimer.start();
}

// Each field is read only when it has the expected shape; anything else keeps its default, so a
// hand-edited or damaged file never breaks start-up. A file from a newer EchoPlay (higher schema) is
// read the same way: the fields this version knows are still worth keeping.
void AppState::load()
{
    QFile f(m_path);
    if (!f.open(QIODevice::ReadOnly)) return; // first run
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &err);
    if (!doc.isObject()) {
        qWarning("AppState: %s is not a JSON object (%s), using defaults", qPrintable(m_path),
                 qPrintable(err.errorString()));
        return;
    }
    const QJsonObject s = doc.object();

    if (s.value("language").isString()) m_language = s.value("language").toString();
    const double volume = s.value("volume").toDouble(-1);
    if (volume >= 0 && volume <= VolumeMax) m_volume = volume;
    static const QRegularExpression quality("^(auto|ultra|normal|low)$");
    if (quality.match(s.value("quality").toString()).hasMatch()) m_quality = s.value("quality").toString();

    const QJsonObject mixer = s.value("mixer").toObject();
    static const QRegularExpression defaultOn("^(all|none|\\d+(,\\d+)*)$");
    if (defaultOn.match(mixer.value("default_on").toString()).hasMatch())
        m_mixer.defaultOn = mixer.value("default_on").toString();
    const QJsonObject gains = mixer.value("gains").toObject();
    for (auto it = gains.begin(); it != gains.end(); ++it) {
        bool isId = false;
        const int id = it.key().toInt(&isId);
        const double gain = it.value().toDouble(-1);
        if (isId && gain >= 0 && gain <= Mixer::GainMax) m_mixer.gains.insert(id, gain);
    }
    for (const QJsonValue &id : mixer.value("mono").toArray())
        if (id.isDouble()) m_mixer.mono.insert(id.toInt());
    for (const QJsonValue &id : mixer.value("clean").toArray())
        if (id.isDouble()) m_mixer.clean.insert(id.toInt());
    const QJsonObject delays = mixer.value("delays").toObject();
    for (auto it = delays.begin(); it != delays.end(); ++it) {
        bool isId = false;
        const int id = it.key().toInt(&isId), delay = it.value().toInt();
        if (isId && delay != 0 && std::abs(delay) <= Mixer::DelayMax) m_mixer.delays.insert(id, delay);
    }

    const QJsonObject playback = s.value("playback").toObject();
    static const QRegularExpression endMode("^(next|loop|stop)$");
    if (endMode.match(playback.value("end").toString()).hasMatch()) m_endMode = playback.value("end").toString();
    const double factor = playback.value("speed_factor").toDouble(-1);
    if (factor >= 1.25 && factor <= 4) m_speedFactor = factor;
    const double step = playback.value("speed_step").toDouble(-1);
    if (step > 0 && step <= 1) m_speedStep = step;
    const int seekStep = playback.value("seek_step").toInt();
    if (seekStep == 3 || seekStep == 5 || seekStep == 10 || seekStep == 30) m_seekStep = seekStep;
    static const QRegularExpression resumeMode("^(ask|always|never)$");
    if (resumeMode.match(playback.value("resume").toString()).hasMatch()) m_resumeMode = playback.value("resume").toString();
    if (playback.value("click_pauses").isBool()) m_clickPauses = playback.value("click_pauses").toBool();
    m_showRemaining = playback.value("show_remaining").toBool();

    m_alwaysOnTop = s.value("always_on_top").toBool();
    const QJsonObject place = s.value("window_placement").toObject();
    if (place.value("x").isDouble() && place.value("y").isDouble() && place.value("width").toInt() > 0 && place.value("height").toInt() > 0)
        m_windowPlacement = place.toVariantMap();

    const QJsonObject audio = s.value("audio").toObject();
    const int volumeMax = audio.value("volume_max").toInt();
    if (volumeMax >= 100 && volumeMax <= VolumeMax) m_volumeMax = volumeMax;
    if (audio.value("loudness_boost").isBool()) m_loudnessBoost = audio.value("loudness_boost").toBool();
    if (audio.value("limit_peaks").isBool()) m_limitPeaks = audio.value("limit_peaks").toBool();
    static const QRegularExpression strength("^(low|medium|high)$");
    if (strength.match(audio.value("loudness_strength").toString()).hasMatch())
        m_loudnessStrength = audio.value("loudness_strength").toString();
    if (!audio.value("device").toString().isEmpty()) m_audioDevice = audio.value("device").toString();
    static const QRegularExpression tracksOnOpen("^(last|all)$");
    if (tracksOnOpen.match(audio.value("tracks_on_open").toString()).hasMatch())
        m_tracksOnOpen = audio.value("tracks_on_open").toString();

    // toInt() gives the fallback for a string or a fraction too, and the fallback is out of range.
    const QJsonObject picture = s.value("picture").toObject();
    for (auto it = m_picture.begin(); it != m_picture.end(); ++it) {
        const int value = picture.value(it.key()).toInt(PictureMax + 1);
        if (value >= -PictureMax && value <= PictureMax) it.value() = value;
    }

    // As with the picture: a wrong type (or a fraction, for the position) gives the out-of-range fallback.
    const QJsonObject subtitles = s.value("subtitles").toObject();
    const double subtitleScale = subtitles.value("scale").toDouble(0);
    if (subtitleScale >= SubtitleScaleMin && subtitleScale <= SubtitleScaleMax) m_subtitleScale = subtitleScale;
    const int subtitlePosition = subtitles.value("position").toInt(SubtitlePositionMax + 1);
    if (subtitlePosition >= 0 && subtitlePosition <= SubtitlePositionMax) m_subtitlePosition = subtitlePosition;

    m_firstRunHintDone = s.value("first_run_hint_done").toBool();
    const QVariantMap cut = s.value("cut").toObject().toVariantMap();
    for (auto it = cut.begin(); it != cut.end(); ++it) setCut(it.key(), it.value());
    m_saveTimer.stop(); // nothing new
    const QJsonObject shortcuts = s.value("shortcuts").toObject();
    for (auto it = shortcuts.begin(); it != shortcuts.end(); ++it)
        if (it.value().isString()) m_shortcuts.insert(it.key(), it.value().toString());

    const QJsonObject screenshots = s.value("screenshots").toObject();
    static const QRegularExpression folder("^(app|desktop|videos|pictures|video_folder|custom)$");
    if (folder.match(screenshots.value("folder").toString()).hasMatch())
        m_screenshotFolder = screenshots.value("folder").toString();
    if (screenshots.value("custom").isString()) m_screenshotCustomPath = screenshots.value("custom").toString();

    const QJsonObject look = s.value("appearance").toObject();
    static const QRegularExpression themeMode("^(dark|light|system)$");
    if (themeMode.match(look.value("mode").toString()).hasMatch()) m_themeMode = look.value("mode").toString();
    if (QColor::isValidColorName(look.value("accent").toString())) m_accentColor = look.value("accent").toString();
    static const QRegularExpression barStyle("^(island|full)$");
    if (barStyle.match(look.value("bar").toString()).hasMatch()) m_barStyle = look.value("bar").toString();
    if (look.value("font").isString()) m_fontFamily = look.value("font").toString();
    const int glass = look.value("glass").toInt(-1);
    if (glass >= 0 && glass <= GlassStrengthMax) m_glassStrength = glass;
    const int blur = look.value("blur").toInt(-1);
    if (blur >= 0 && blur <= 100) m_glassBlur = blur;

    const QJsonObject textSizes = look.value("text_sizes").toObject();
    for (auto it = m_textSizes.begin(); it != m_textSizes.end(); ++it) {
        const int percent = textSizes.value(it.key()).toInt(-1);
        if ((percent >= 85 && percent <= 130) || (percent == 0 && it.key() != "all")) it.value() = percent;
    }
    const double hideAfter = playback.value("bar_hide_after").toDouble(-1);
    if (hideAfter >= 1 && hideAfter <= 10) m_barHideAfter = hideAfter;
    if (playback.value("idle_line").isBool()) m_idleLine = playback.value("idle_line").toBool();

    const QJsonObject update = s.value("update").toObject();
    if (update.value("last_checked").isDouble()) m_updateLastChecked = update.value("last_checked").toInteger();
    m_notesVersion = update.value("notes_version").toString();
    m_notesText = update.value("notes").toString();
}

void AppState::save()
{
    m_saveTimer.stop();
    QJsonObject gains;
    for (auto it = m_mixer.gains.cbegin(); it != m_mixer.gains.cend(); ++it)
        gains.insert(QString::number(it.key()), it.value());
    QJsonObject delays;
    for (auto it = m_mixer.delays.cbegin(); it != m_mixer.delays.cend(); ++it)
        delays.insert(QString::number(it.key()), it.value());
    const auto sorted = [](const QSet<int> &ids) { // stable file content for the same state
        QList<int> list(ids.cbegin(), ids.cend());
        std::sort(list.begin(), list.end());
        QJsonArray array;
        for (int id : list) array.append(id);
        return array;
    };

    const QJsonObject s{
        {"schema", Schema},
        {"language", m_language},
        {"volume", m_volume},
        {"quality", m_quality},
        {"mixer", QJsonObject{{"default_on", m_mixer.defaultOn}, {"gains", gains}, {"mono", sorted(m_mixer.mono)}, {"clean", sorted(m_mixer.clean)},
                              {"delays", delays}}},
        {"playback", QJsonObject{{"end", m_endMode}, {"speed_factor", m_speedFactor}, {"speed_step", m_speedStep},
                                 {"seek_step", m_seekStep}, {"resume", m_resumeMode}, {"click_pauses", m_clickPauses},
                                 {"show_remaining", m_showRemaining}, {"bar_hide_after", m_barHideAfter}, {"idle_line", m_idleLine}}},
        {"always_on_top", m_alwaysOnTop},
        {"window_placement", QJsonObject::fromVariantMap(m_windowPlacement)},
        {"audio", QJsonObject{{"volume_max", m_volumeMax}, {"loudness_boost", m_loudnessBoost}, {"limit_peaks", m_limitPeaks},
                              {"loudness_strength", m_loudnessStrength}, {"device", m_audioDevice},
                              {"tracks_on_open", m_tracksOnOpen}}},
        {"picture", QJsonObject::fromVariantMap(m_picture)},
        {"subtitles", QJsonObject{{"scale", m_subtitleScale}, {"position", m_subtitlePosition}}},
        {"first_run_hint_done", m_firstRunHintDone},
        {"cut", QJsonObject::fromVariantMap(m_cut)},
        {"shortcuts", QJsonObject::fromVariantMap(m_shortcuts)},
        {"screenshots", QJsonObject{{"folder", m_screenshotFolder}, {"custom", m_screenshotCustomPath}}},
        {"appearance", QJsonObject{{"mode", m_themeMode}, {"accent", m_accentColor}, {"bar", m_barStyle},
                                   {"font", m_fontFamily}, {"glass", m_glassStrength}, {"blur", m_glassBlur},
                                   {"text_sizes", QJsonObject::fromVariantMap(m_textSizes)}}},
        {"update", QJsonObject{{"last_checked", m_updateLastChecked}, {"notes_version", m_notesVersion}, {"notes", m_notesText}}},
    };

    QDir().mkpath(QFileInfo(m_path).absolutePath());
    // QSaveFile writes a temp file and renames it: a crash or power loss mid-write keeps the old state.
    QSaveFile f(m_path);
    if (!f.open(QIODevice::WriteOnly) || f.write(QJsonDocument(s).toJson()) < 0 || !f.commit())
        qWarning("AppState: could not save %s: %s", qPrintable(m_path), qPrintable(f.errorString()));
}
