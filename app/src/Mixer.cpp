#include "Mixer.h"
#include "Language.h"
#include "SoundLevels.h"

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

} // namespace

bool Mixer::setTracks(const QVariantList &trackList)
{
    m_tracks.clear();
    for (const QVariant &v : trackList) {
        const QVariantMap t = v.toMap();
        if (t.value("type").toString() != "audio") continue;
        m_tracks.append({t.value("id").toInt(), trackName(t), t.value("codec").toString(), languageName(t.value("lang").toString()), t.value("demux-channel-count").toInt()});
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
    m_clean.clear();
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
    return QString("[aid%1]").arg(id) + (isClean(id) ? cleaning() + ',' : QString()) + volumeOf(id) + out;
}

QString Mixer::volumeOf(int id) const { return "volume=" + QString::number(gain(id), 'f', 2) + oneEar(id); }

QString Mixer::oneEar(int id) const
{
    return isMono(id) ? QStringLiteral(",pan=stereo|c0=0.5*c0+0.5*c1|c1=0.5*c0+0.5*c1") : QString(); // a mic recorded on one ear
}

// The boost listens to the mix as it was set, 7 s ahead of what is heard. A tiny constant goes through it beside the mix, and
// what became of that is how much it boosts; the same from before it, for the clip screen, which plays without. Each sound waits as
// recorded for its piece of the two (amix gives out only what both have, in the small pieces of its first input); then it is
// cleaned, gets its volume of this moment, and is boosted by that much.
QString Mixer::boosted(const QList<int> &ids, QString levelling) const
{
    // The compressor goes by the middle of all channels, and two of the four are as good as silent: all go in twice as loud, and
    // half as loud into what follows. With a cleaned sound it goes by the loudest one, as since 2.8.2.
    int times = 1;
    if (levelling.contains("acompressor=")) {
        if (std::any_of(ids.begin(), ids.end(), [this](int id) { return isClean(id); })) {
            levelling.replace("acompressor=", "acompressor=link=maximum:");
        } else {
            times = 2;
            levelling.replace("alimiter=", "alimiter=level_in=0.5:");
        }
    }
    levelling += ":channels=FL+FR+LFE"; // the boost, last of them, leaves the third channel as it was
    const QString pair = "amix=inputs=2:normalize=0", all = ids.size() > 1 ? QString("amix=inputs=%1:normalize=0,").arg(ids.size()) : QString();
    QStringList parts;
    QString listened, amounts, ends;
    for (int id : ids) {
        const auto named = [id](const char *name) { return QString("[%1%2]").arg(QLatin1String(name)).arg(id); };
        const QString heard = SoundLevels::lift() + ',' + SoundLevels::level(id) + oneEar(id) + named("e");
        parts << named("aid") + "aformat=sample_rates=48000:channel_layouts=stereo,asplit=2" + named("r") + named("v")
              << named("v") + SoundLevels::level(id) + oneEar(id) + named("w")
              << named("r") + "pan=3.1|c0=c0|c1=c1" + named("q")
              << named("q") + named("g") + pair + named("s");
        if (isClean(id)) { // it must not hear the constants
            parts << named("s") + "asplit=2" + named("x") + named("y")
                  << named("x") + "pan=stereo|c0=c0|c1=c1," + cleaning() + ",aformat=sample_fmts=fltp,pan=3.1|c0=c0|c1=c1" + named("c") // the gate gives out doubles, and with those most of a loud voice was lost after it
                  << named("y") + "pan=3.1|c2=c2|c3=c3" + named("m")
                  << named("c") + named("m") + pair + ',' + heard;
        } else {
            parts << named("s") + heard;
        }
        listened += named("w");
        amounts += named("g");
        ends += named("e");
    }
    parts << listened + all + SoundLevels::listen() + QString(",pan=3.1|c0=%1*c0|c1=%1*c1|c2=%1*c2|c3=%1*c3,").arg(times) + levelling
                 + ",aformat=sample_fmts=fltp,pan=3.1|c2=c2|c3=c3" + (ids.size() > 1 ? QString(",asplit=%1").arg(ids.size()) : QString()) + amounts;
    // A sound turned up is loud at once, the boost lets go of it only when it hears it: nothing over the top meanwhile.
    parts << ends + all + "alimiter=limit=1:attack=5:release=100:level=0:latency=1[ao]";
    return parts.join(';');
}

QMap<int, double> Mixer::levels() const
{
    QMap<int, double> out;
    for (const Track &t : m_tracks) out.insert(t.id, isEnabled(t.id) ? gain(t.id) : 0.0);
    return out;
}

Mixer::Output Mixer::live(const QString &levelling) const
{
    if (!SoundLevels::available()) return output();
    // Every sound runs along, unless that could change or silence the others: sounds of unequal channels are mixed into what
    // they have in common, and one that cannot be played would stop them all.
    static const QRegularExpression known("^(aac|mp[23]|opus|vorbis|flac|alac|e?ac3|pcm_\\w+)$");
    QList<int> ids;
    for (const Track &t : m_tracks)
        if (t.id < SoundLevels::Most && t.channels > 0 && t.channels == m_tracks.first().channels && known.match(t.codec).hasMatch()) ids.append(t.id);
    if (ids.size() != m_tracks.size()) ids = enabledTracks();
    if (ids.isEmpty()) return {QString(), "no"};
    if (levelling.contains("dynaudnorm")) return {boosted(ids, levelling), "no", true};
    QStringList chains;
    QString labels;
    for (int id : ids) {
        const QString label = ids.size() > 1 ? QString("[ev%1]").arg(id) : QString("[ao]");
        chains.append(QString("[aid%1]").arg(id) + (isClean(id) ? cleaning() + ',' : QString()) + SoundLevels::level(id) + oneEar(id) + label);
        labels += label;
    }
    if (ids.size() > 1) chains.append(labels + QString("amix=inputs=%1:normalize=0[ao]").arg(ids.size()));
    return {chains.join(';'), "no"};
}

Mixer::Output Mixer::output() const
{
    const QList<int> on = enabledTracks();
    if (on.isEmpty()) return {QString(), "no"};
    // One plain track needs no filter graph: mpv plays it directly.
    if (on.size() == 1 && gain(on.first()) == 1.0 && !isMono(on.first()) && !isClean(on.first())) return {QString(), QString::number(on.first())};
    if (on.size() == 1) return {chain(on.first(), "[ao]"), "no"};
    QStringList chains;
    QString labels;
    for (int id : on) {
        const QString label = QString("[ev%1]").arg(id);
        chains.append(chain(id, label));
        labels += label;
    }
    // normalize=0: amix would otherwise halve each input, making the mix quieter than one track alone.
    return {chains.join(';') + ';' + labels + QString("amix=inputs=%1:normalize=0[ao]").arg(on.size()), "no"};
}
