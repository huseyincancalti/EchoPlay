#include "Mixer.h"
#include "Language.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStringList>
#include <QVariantMap>
#include <algorithm>
#include <cmath>

namespace {

// Same order as v1's label(): a title from the recorder (ShadowPlay writes "System sounds",
// "Microphone"), then the language, else nothing.
QString trackName(const QVariantMap &track)
{
    const QVariantMap md = track.value("metadata").toMap();
    for (const QString &name : {track.value("title").toString(), md.value("title").toString(),
                                md.value("name").toString(), md.value("NAME").toString()}) {
        if (!name.isEmpty()) return name;
    }
    return languageName(track.value("lang").toString());
}

// Holds a sound back: its own first moments, mute, go before it. Not adelay: it has no time to give after a seek, and the libmpv
// EchoPlay ships on Windows is built without it. name: for the labels, another one for each sound of a graph.
QString later(int ms, const QString &name)
{
    return QString("asplit[%1a][%1b];[%1a]volume=0,atrim=duration=%2[%1c];[%1c][%1b]concat=n=2:v=0:a=1").arg(name).arg(ms / 1000.0);
}

} // namespace

bool Mixer::setTracks(const QVariantList &trackList)
{
    m_tracks.clear();
    for (const QVariant &v : trackList) {
        const QVariantMap t = v.toMap();
        if (t.value("type").toString() != "audio") continue;
        m_tracks.append({t.value("id").toInt(), trackName(t), t.value("codec").toString(), languageName(t.value("lang").toString())});
    }
    return !m_tracks.isEmpty();
}

void Mixer::applyPrefs(const MixerPrefs &prefs)
{
    m_enabled.clear();
    if (prefs.defaultOn == "all") {
        for (const Track &t : m_tracks) m_enabled.insert(t.id);
    } else if (prefs.defaultOn != "none") {
        static const QRegularExpression digits("\\d+");
        for (const auto &m : digits.globalMatch(prefs.defaultOn)) m_enabled.insert(m.captured().toInt());
    }
    m_gains = prefs.gains;
    m_mono = prefs.mono;
    m_clean = prefs.clean;
    m_delays = prefs.delays;
    if (prefs.defaultOn != "none" && enabledTracks().isEmpty() && !m_tracks.isEmpty())
        m_enabled.insert(m_tracks.first().id);
}

MixerPrefs Mixer::prefs() const
{
    MixerPrefs p;
    const QList<int> on = enabledTracks();
    if (!m_tracks.isEmpty() && on.size() == m_tracks.size()) {
        p.defaultOn = "all";
    } else if (on.isEmpty()) {
        p.defaultOn = "none";
    } else {
        QStringList ids;
        for (int id : on) ids.append(QString::number(id));
        p.defaultOn = ids.join(',');
    }
    for (auto it = m_gains.cbegin(); it != m_gains.cend(); ++it)
        if (it.value() != 1.0) p.gains.insert(it.key(), it.value());
    p.mono = m_mono;
    p.clean = m_clean;
    for (auto it = m_delays.cbegin(); it != m_delays.cend(); ++it)
        if (it.value() != 0) p.delays.insert(it.key(), it.value());
    return p;
}

QList<int> Mixer::enabledTracks() const
{
    QList<int> on;
    for (const Track &t : m_tracks)
        if (m_enabled.contains(t.id)) on.append(t.id);
    return on;
}

void Mixer::setEnabled(int id, bool on)
{
    if (on) m_enabled.insert(id);
    else m_enabled.remove(id);
}

void Mixer::setAllEnabled(bool on)
{
    for (const Track &t : m_tracks) setEnabled(t.id, on);
}

void Mixer::setGain(int id, double gain)
{
    // Whole percent: repeated +/-10 % steps would otherwise drift (1.0 + 0.1 - 0.1 != 1.0) and save noise.
    m_gains.insert(id, std::round(std::clamp(gain, 0.0, GainMax) * 100) / 100);
    m_enabled.insert(id);
}

void Mixer::setMono(int id, bool mono)
{
    if (mono) m_mono.insert(id);
    else m_mono.remove(id);
    m_enabled.insert(id);
}

void Mixer::setClean(int id, bool clean)
{
    if (clean) m_clean.insert(id);
    else m_clean.remove(id);
    m_enabled.insert(id);
}

void Mixer::setDelay(int id, int ms)
{
    m_delays.insert(id, std::clamp(ms, -DelayMax, DelayMax));
    m_enabled.insert(id);
}

QString Mixer::cleaning()
{
#ifdef Q_OS_WIN
    static const bool there = QFileInfo::exists(QCoreApplication::applicationDirPath() + "/echoplay_voice.dll");
    // Hum goes after the model, which hears a voice better with its low end. It gives everything back 1920 samples late: 0.04 s taken off again, and added at the end so the last word is whole.
    if (there)
        return "aformat=sample_rates=48000:channel_layouts=stereo,apad=pad_dur=0.04,ladspa=file=./echoplay_voice.dll:plugin=voice,"
               "asetpts=PTS-0.04/TB,atrim=start=0,highpass=f=80,agate=threshold=0.008:ratio=3:range=0.1:attack=3:release=250:knee=6";
#endif
    return Cleaning;
}

QString Mixer::chain(int id, const QString &out) const
{
    QString f = QString("[aid%1]").arg(id);
    if (isClean(id)) f += cleaning() + ',';
    f += "volume=" + QString::number(gain(id), 'f', 2);
    if (isMono(id)) f += ",pan=stereo|c0=0.5*c0+0.5*c1|c1=0.5*c0+0.5*c1"; // a mic recorded on one ear
    return f + out;
}

Mixer::Output Mixer::output() const
{
    const QList<int> on = enabledTracks();
    if (on.isEmpty()) return {QString(), "no"};
    // One plain track needs no filter graph: mpv plays it directly.
    if (on.size() == 1 && gain(on.first()) == 1.0 && !isMono(on.first()) && !isClean(on.first()) && delay(on.first()) == 0) return {QString(), QString::number(on.first())};
    // A filter can only hold a sound back. So the earliest track stays, the others wait for it, and the whole mix moves by what the
    // earliest one is off: a microphone 300 ms earlier is a game 300 ms later, all of it 300 ms earlier.
    int least = DelayMax;
    for (int id : on) least = std::min(least, delay(id));
    QString moved;
    if (least < 0) moved = QString(",asetpts=PTS-%1/TB,atrim=start=0").arg(-least / 1000.0);
    // Later than the picture, all of them. amix takes the time from its first input, and a sound held back has none that is right after
    // a seek: the first one is the same sound, not held back and mute.
    if (least > 0) moved = ",asplit[now][then];[now]volume=0[clock];[then]" + later(least, "all") + "[held];[clock][held]amix=inputs=2:normalize=0";
    if (on.size() == 1) return {chain(on.first(), moved + "[ao]"), "no"};
    QStringList chains;
    QString labels, waiting;
    for (int id : on) {
        const QString label = QString("[ev%1]").arg(id);
        const int wait = delay(id) - least;
        chains.append(chain(id, wait > 0 ? ',' + later(wait, QString("ev%1").arg(id)) + label : label));
        (wait > 0 ? waiting : labels) += label;
    }
    // normalize=0: amix would otherwise halve each input, making the mix quieter than one track alone.
    // The ones that wait come last, for the same reason.
    return {chains.join(';') + ';' + labels + waiting + QString("amix=inputs=%1:normalize=0").arg(on.size()) + moved + "[ao]", "no"};
}
