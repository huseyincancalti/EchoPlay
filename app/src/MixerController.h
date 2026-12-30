#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>
#include "Mixer.h"

class AppState;

// The mixer as QML sees it: feeds mpv's track-list into Mixer once per file (with the saved prefs), saves
// every user change to AppState, and asks QML to apply the result to mpv (outputChanged). No libmpv here,
// so the whole flow is unit-tested; QML only forwards mpv's events and properties.
class MixerController : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QVariantList tracks READ tracks NOTIFY tracksChanged) // [{id, name, codec, enabled, gain, mono, clean}]
    Q_PROPERTY(double gainMax READ gainMax CONSTANT)
    Q_PROPERTY(bool levelled READ levelled NOTIFY outputChanged) // the levelling is in the graph (Mixer::output): mpv's own filters go without it

public:
    explicit MixerController(AppState *state, QObject *parent = nullptr);

    QVariantList tracks() const;
    double gainMax() const { return Mixer::GainMax; }
    bool levelled() const { return m_last.levelled; }
    // What presses down and lifts the whole mix; empty for none.
    Q_INVOKABLE void setLevelling(const QString &filters);
    // Without the boost in there, at once and with nothing built anew: the clip screen. Only what levelled() is true for.
    Q_INVOKABLE void setBoosted(bool on);

    // mpv's start-file: forget the previous file's tracks and drop its filter graph, which names track ids
    // the next file may not have.
    Q_INVOKABLE void fileStarted();
    // mpv's track-list. The first list with audio tracks applies the saved prefs; later ones with the same tracks are ignored,
    // so a track-list update mid-file never undoes the user's choice. Early lists without audio (seen in v1 right
    // after file-loaded) are skipped until the audio tracks show up.
    Q_INVOKABLE void setTrackList(const QVariantList &trackList);

    // The graph that makes one track of these (mpv's ids), each at its volume and mono, switched on or not. For a file that
    // holds only them, so they count from 1 (CutSaver). levels: other volumes than the mixer's, by id; clean: the ones to clean;
    // limited: Mixer::Limiting at the end. Empty when nothing is to be done: one track, as it is.
    Q_INVOKABLE QString mixOf(const QVariantList &ids, const QVariantMap &levels = {}, const QVariantList &clean = {}, bool limited = false) const;

    // The player itself sounds like that clip, until hearOwn(): the save screen's preview. The mixer's own choices stay.
    // raw: not even its mono.
    Q_INVOKABLE void hear(const QVariantList &ids, const QVariantMap &levels, const QVariantList &clean, bool limited, bool raw);
    Q_INVOKABLE void hearOwn();
    Q_INVOKABLE void startAnew(); // mpv let go of the sounds, as without a sound device
    // Without boost and cleaning, or only one of the sounds, as recorded: ready at once wherever the seek bar is dragged to. Until hearOwn().
    Q_INVOKABLE void hearPlain();

    Q_INVOKABLE void toggle(int id);
    Q_INVOKABLE void setAllEnabled(bool on);
    Q_INVOKABLE void setGain(int id, double gain);
    Q_INVOKABLE void setMono(int id, bool mono);
    Q_INVOKABLE void setClean(int id, bool clean);

    static MixerController *create(QQmlEngine *, QJSEngine *)
    {
        QJSEngine::setObjectOwnership(s_instance, QJSEngine::CppOwnership);
        return s_instance;
    }
    static void setInstance(MixerController *mixer) { s_instance = mixer; } // main.cpp, before QML loads

signals:
    // Set lavfi-complex first, then aid (v1's order: the video is never re-initialized). An empty aid
    // means "leave aid alone".
    void outputChanged(const QString &lavfiComplex, const QString &aid);
    void tracksChanged();

private:
    QString graphOf(const QVariantList &ids, const QVariantMap &levels, const QVariantList &clean, bool limited, bool raw) const; // by mpv's own ids
    void userChanged();
    void emitOutput();

    static inline MixerController *s_instance = nullptr;
    AppState *m_state;
    Mixer m_mixer;
    bool m_applied = false; // prefs applied for the current file
    Mixer::Output m_last;
    QString m_levelling;
};
