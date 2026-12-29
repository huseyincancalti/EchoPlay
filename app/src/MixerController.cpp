#include "MixerController.h"

#include <QVariantMap>
#include "AppState.h"

MixerController::MixerController(AppState *state, QObject *parent) : QObject(parent), m_state(state)
{
}

QVariantList MixerController::tracks() const
{
    QVariantList out;
    if (!m_applied) return out;
    for (const Mixer::Track &t : m_mixer.tracks()) {
        out.append(QVariantMap{{"id", t.id}, {"name", t.name}, {"codec", t.codec}, {"lang", t.lang}, {"enabled", m_mixer.isEnabled(t.id)},
                               {"gain", m_mixer.gain(t.id)}, {"mono", m_mixer.isMono(t.id)}, {"clean", m_mixer.isClean(t.id)},
                               {"delay", m_mixer.delay(t.id)}});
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
    if (m_applied || !m_mixer.setTracks(trackList)) return;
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
    if (raw) // alone it keeps its delay: that is about the picture too
        for (const QVariant &id : ids) chosen.setDelay(id.toInt(), 0);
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

void MixerController::setDelay(int id, int ms)
{
    if (!m_applied) return;
    m_mixer.setDelay(id, ms);
    userChanged();
}

void MixerController::userChanged()
{
    m_state->setMixer(m_mixer.prefs());
    emitOutput();
    emit tracksChanged();
}

// Only when the result differs: every lavfi-complex write rebuilds mpv's audio chain (a short gap).
void MixerController::emitOutput()
{
    const Mixer::Output out = m_mixer.output();
    if (out.lavfiComplex == m_last.lavfiComplex && out.aid == m_last.aid) return;
    m_last = out;
    emit outputChanged(out.lavfiComplex, out.aid);
}
