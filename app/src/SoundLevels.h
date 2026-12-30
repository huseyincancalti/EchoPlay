#pragma once

#include <QCoreApplication>
#include <QFileInfo>
#include <QRegularExpression>
#include <QString>

// Each sound's volume while it plays. mpv builds its sound filters anew for every other volume written into them, and the picture
// stands still meanwhile (0.1-0.7 s); a volume sent to a filter as a command is gone after the next jump. So the filters are
// ours, and read the volume from here: FFmpeg's "ladspa" filter finds them in this very program (ladspa_descriptor).
namespace SoundLevels {

constexpr int Most = 64;

// Heard at once, over 10 ms so that nothing clicks. 0: off.
void set(int id, double gain);
double get(int id);
// The loudness boost, where the graph has one: off, the sound is only pressed down where it is too loud.
void setBoosted(bool on);

// Windows with our own libmpv, which echoplay_voice.dll comes with: no other build looks for filters beside the program. And
// only under a name FFmpeg reads as it stands.
inline bool available()
{
#ifdef Q_OS_WIN
    static const bool there = QFileInfo::exists(QCoreApplication::applicationDirPath() + "/echoplay_voice.dll")
                              && QRegularExpression("^[\\w.()-]+$").match(QFileInfo(QCoreApplication::applicationFilePath()).fileName()).hasMatch();
    return there;
#else
    return false;
#endif
}
inline QString filter(const QString &label)
{
    return "ladspa=file=./" + QFileInfo(QCoreApplication::applicationFilePath()).fileName() + ":plugin=" + label;
}
// The filter that gives sound id its volume, whatever its channels.
inline QString level(int id) { return filter("level") + QString(":controls=c0=%1").arg(id); }
// The loudness boost is worked out on a copy of the whole mix and put on afterwards. listen(): left and right, and twice a
// tiny constant beside them: one for what presses down, one that is boosted too. lift(): left and right times what became of
// the one or the other (setBoosted).
inline QString listen() { return filter("listen"); }
inline QString lift() { return filter("lift"); }

} // namespace SoundLevels
