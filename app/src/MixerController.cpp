#include "MixerController.h"

#include <QVariantMap>
#include "AppState.h"
#include "SoundLevels.h"

MixerController::MixerController(AppState *state, QObject *parent) : QObject(parent), m_state(state)
{
}

QVariantList MixerController::tracks() const
{
    QVariantList out;
    if (!m_applied) return out;
    for (const Mixer::Track &t : m_mixer.tracks()) {
        out.append(QVariantMap{{"id", t.id}, {"name", t.name}, {"codec", t.codec}, {"lang", t.lang}, {"enabled", m_mixer.isEnabled(t.id)},
                               {"gain", m_mixer.gain(t.id)}, {"mono", m_mixer.isMono(t.id)}, {"clean", m_mixer.isClean(t.id)}});
    }
    return out;
}

void MixerController::fileStarted()
{
    m_applied = false;
    m_last = {};
    emit outputChanged(QString(), QString());
    emit tracksChanged();
}

void MixerController::setTrackList(const QVariantList &trackList)
{
    Mixer next = m_mixer;
    if (!next.setTracks(trackList)) return;
    const auto ids = [](const Mixer &mixer) {
        QList<int> out;
        for (const Mixer::Track &t : mixer.tracks()) out.append(t.id);
        return out;
    };
    // Other tracks than before: the last file's list came late, after fileStarted(). Its mix would leave this file silent.
    if (m_applied && ids(next) == ids(m_mixer)) return;
    m_mixer = next;
    MixerPrefs prefs = m_state->mixer();
    if (m_state->tracksOnOpen() == "all") prefs.defaultOn = QStringLiteral("all");
    m_mixer.applyPrefs(prefs);
    m_applied = true;
    emitOutput();
    emit tracksChanged();
}

QString MixerController::graphOf(const QVariantList &ids, const QVariantMap &levels, const QVariantList &clean, bool limited, bool raw) const
{
    Mixer chosen = m_mixer;
    for (const Mixer::Track &t : chosen.tracks()) chosen.setClean(t.id, clean.contains(t.id));
    if (raw || ids.size() == 1) // alone it is as recorded, but for what was asked
        for (const QVariant &id : ids) chosen.setMono(id.toInt(), false);
    for (auto it = levels.begin(); it != levels.end(); ++it) chosen.setGain(it.key().toInt(), it.value().toDouble());
    chosen.setAllEnabled(false);
    for (const QVariant &id : ids) chosen.setEnabled(id.toInt(), true);
    const QList<int> on = chosen.enabledTracks();
    QString graph = chosen.output().lavfiComplex;
    if (limited && on.size() == 1 && graph.isEmpty()) graph = QString("[aid%1]anull[ao]").arg(on.first());
    if (limited) graph.replace("[ao]", QString(",%1[ao]").arg(Mixer::Limiting));
    return graph;
}

QString MixerController::mixOf(const QVariantList &ids, const QVariantMap &levels, const QVariantList &clean, bool limited) const
{
    QString graph = graphOf(ids, levels, clean, limited, false);
    QList<int> on;
    for (const Mixer::Track &t : m_mixer.tracks())
        if (ids.contains(t.id)) on.append(t.id);
    for (int i = 0; i < on.size(); ++i) // in track order a new number is never above its old one: no two meet
        graph.replace(QString("[aid%1]").arg(on[i]), QString("[aid%1]").arg(i + 1));
    return graph;
}

void MixerController::hear(const QVariantList &ids, const QVariantMap &levels, const QVariantList &clean, bool limited, bool raw)
{
    if (!m_applied) return;
    const QString graph = graphOf(ids, levels, clean, limited, raw);
    emit outputChanged(graph, !graph.isEmpty() || ids.isEmpty() ? "no" : QString::number(ids.first().toInt()));
}

void MixerController::hearOwn()
{
    if (m_applied) emit outputChanged(m_last.lavfiComplex, m_last.aid);
}

void MixerController::startAnew()
{
    emit outputChanged(QString(), "no");
    hearOwn();
}

void MixerController::hearPlain()
{
    if (m_applied && SoundLevels::available()) {
        // All of them, or mpv drops what it has read of the others, and reads it anew when they are back.
        Mixer plain = m_mixer;
        for (const Mixer::Track &t : m_mixer.tracks()) {
            plain.setClean(t.id, false);
            plain.setEnabled(t.id, m_mixer.isEnabled(t.id));
        }
        const Mixer::Output out = plain.live();
        emit outputChanged(out.lavfiComplex, out.aid);
        return;
    }
    const QList<int> on = m_mixer.enabledTracks();
    // A graph, not the track by itself: between the two mpv closes the sound device, and opening it takes 0.2 s.
    if (m_applied && !on.isEmpty()) emit outputChanged(QString("[aid%1]aformat=sample_rates=48000:channel_layouts=stereo[ao]").arg(on.first()), "no");
}

void MixerController::setLevelling(const QString &filters)
{
    m_levelling = filters;
    if (m_applied) emitOutput();
}

void MixerController::setBoosted(bool on) { SoundLevels::setBoosted(on); }

void MixerController::toggle(int id)
{
    if (!m_applied) return;
    m_mixer.setEnabled(id, !m_mixer.isEnabled(id));
    userChanged();
}

void MixerController::setAllEnabled(bool on)
{
    if (!m_applied) return;
    m_mixer.setAllEnabled(on);
    userChanged();
}

void MixerController::setGain(int id, double gain)
{
    if (!m_applied) return;
    m_mixer.setGain(id, gain);
    userChanged();
}

void MixerController::setMono(int id, bool mono)
{
    if (!m_applied) return;
    m_mixer.setMono(id, mono);
    userChanged();
}

void MixerController::setClean(int id, bool clean)
{
    if (!m_applied) return;
    m_mixer.setClean(id, clean);
    userChanged();
}

void MixerController::userChanged()
{
    m_state->setMixer(m_mixer.prefs());
    emitOutput();
    emit tracksChanged();
}

// Only when the graph differs: every lavfi-complex write rebuilds mpv's audio chain (a short gap). The volumes are not in it.
void MixerController::emitOutput()
{
    const QMap<int, double> levels = m_mixer.levels();
    for (auto it = levels.cbegin(); it != levels.cend(); ++it) SoundLevels::set(it.key(), it.value());
    const Mixer::Output out = m_mixer.live(m_levelling);
    if (out.lavfiComplex == m_last.lavfiComplex && out.aid == m_last.aid) return;
    m_last = out;
    emit outputChanged(out.lavfiComplex, out.aid);
}
