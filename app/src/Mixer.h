#pragma once

#include <QList>
#include <QMap>
#include <QSet>
#include <QString>
#include <QVariantList>

// What the mixer remembers across files and restarts. Gains and mono are keyed by track id, so
// "track 2 = mic at 150 %" carries over to the next clip from the same recorder.
struct MixerPrefs
{
    QString defaultOn = QStringLiteral("1"); // "all", "none" or track ids "1,3"
    QMap<int, double> gains;                 // only gains other than 1.0
    QSet<int> mono;

    bool operator==(const MixerPrefs &o) const
    {
        return defaultOn == o.defaultOn && gains == o.gains && mono == o.mono;
    }
};

// The live track mixer, ported from v1 (mpv/scripts/echoplay-audio/main.lua: apply_audio, track_chain,
// apply_audio_defaults). No libmpv here: the caller feeds mpv's track-list and applies output() to mpv,
// lavfi-complex first, then aid (v1's order; switching this way never re-initializes the video).
class Mixer
{
public:
    struct Track
    {
        int id = 0;
        QString name; // from the file; empty when it has none (the UI shows "Track N" then)
        QString codec;
        QString lang; // the language's own name (I18n::languageName); empty when the file has none
        int channels = 0; // 0: mpv does not say
    };
    struct Output
    {
        QString lavfiComplex; // empty = no filter graph
        QString aid;          // "no" or a track id
        bool levelled = false; // the levelling asked for is inside lavfiComplex
    };

    static constexpr double GainMax = 4.0;
    // What "Clean" does to a sound: DeepFilterNet 3 (tools/voice) where it stands beside the program, else Cleaning.
    static QString cleaning();
    // A voice without what is around it: rumble and hum, clicks, steady noise, and what is left of it between the words. Measured on
    // a real microphone: pauses 20 dB quieter and more, words as loud as before, no delay. A clean voice stays as it is.
    static constexpr char Cleaning[] = "highpass=f=80,highpass=f=80,adeclick=t=2:b=2:o=50,afwtdn=sigma=0.02:percent=75:adaptive=1,"
                                       "agate=threshold=0.008:ratio=3:range=0.1:attack=3:release=250:knee=6";
    // Sudden loud moments pressed down, and nothing above the limit, whatever the volumes add up to. A blast 24 dB above the talk
    // comes out 10 dB above it; an ordinary scene stays as loud as it was. Before any levelling: after it, that would turn the talk
    // around a blast down.
    static constexpr char Limiting[] = "acompressor=threshold=0.25:ratio=6:attack=3:release=200:knee=4:makeup=1.3,"
                                       "alimiter=limit=0.9:attack=5:release=100:level=0:latency=1";
    // The player's last filter. mpv's own volume comes after all filters, and above 100 % it cut the tops off: at 150 % a tenth of
    // the samples. So this one holds the sound down by what the volume will add (Main.qml, holdPeaks); at 100 % it does nothing.
    static constexpr char Top[] = "@top:alimiter=limit=0.95:attack=5:release=100:level=0:latency=1";

    // mpv's track-list property; keeps the audio tracks. False when there are none yet: mpv can report
    // a track-list without the audio tracks for the first moment after file-loaded (seen live in v1).
    bool setTracks(const QVariantList &trackList);
    // Once per file, after setTracks() found tracks: enables what the prefs say, at least one track
    // unless the prefs say "none".
    void applyPrefs(const MixerPrefs &prefs);
    // The current choice in the shape applyPrefs() takes, to save after a user change.
    MixerPrefs prefs() const;

    const QList<Track> &tracks() const { return m_tracks; }
    QList<int> enabledTracks() const; // in track order
    bool isEnabled(int id) const { return m_enabled.contains(id); }
    double gain(int id) const { return m_gains.value(id, 1.0); }
    bool isMono(int id) const { return m_mono.contains(id); }

    void setEnabled(int id, bool on);
    void setAllEnabled(bool on);
    void setGain(int id, double gain); // clamped to 0..GainMax, rounded to whole percent; enables the track
    void setMono(int id, bool mono);   // enables the track
    bool isClean(int id) const { return m_clean.contains(id); }
    // Enables the track. For this file only, never saved: cleaning takes something away (a laugh or a shout can pass for noise),
    // and forgotten in the next video nobody would notice (the maintainer, 2026-12-30).
    void setClean(int id, bool clean);

    // One graph with the volumes written into it.
    Output output() const;
    // The player's: it stays the same whatever volume is changed and whichever sound is switched, so the video never stops for
    // it (SoundLevels has the volumes; levels() what to put there). levelling: the filters that press down and lift the whole
    // mix (PlayerSettings, without Top). With a boost among them they go into the graph: it reads 7 s ahead, and a new volume
    // must not wait for that, nor a jump until all of it is cleaned. Where SoundLevels cannot work, the same as output().
    Output live(const QString &levelling = {}) const;
    QMap<int, double> levels() const; // 0 for a sound that is off

private:
    QString chain(int id, const QString &out) const;
    QString volumeOf(int id) const;
    QString boosted(const QList<int> &ids, QString levelling) const;
    QString oneEar(int id) const;

    QList<Track> m_tracks;
    QSet<int> m_enabled; // may hold ids this file does not have (prefs "1,3" on a 2-track clip), like v1
    QMap<int, double> m_gains;
    QSet<int> m_mono;
    QSet<int> m_clean;
};
