#pragma once

#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>

// Track names that MP4 and MOV files keep in each track's own user data (moov/trak/udta/name). NVIDIA ShadowPlay and the
// NVIDIA App write "System sounds" and "Microphone" there; VLC shows them. FFmpeg, and so mpv, does not read that box:
// without this every NVIDIA recording showed "Track 1" and "Track 2".
// The names come in the order mpv numbers the tracks of each kind (the order of the trak boxes); an empty string is a
// track without a name. Not an MP4 (or unreadable): both lists empty. Reads only box headers and the moov box.
struct Mp4TrackNames
{
    QStringList audio;
    QStringList subtitles;

    static Mp4TrackNames read(const QString &path);
    // Writes the audio names into an MP4 or MOV whose moov box comes last, as libmpv's recorder leaves it. False: file unchanged.
    // shown: only these parts of the file play, one after the other ({from, to} in seconds, empty = all of it). An edit list in
    // every track: the frames before a start stay in the file for the decoder, and players do not show them.
    static bool writeAudio(const QString &path, const QStringList &audio, const QList<QPair<double, double>> &shown = {});
    static Mp4TrackNames parseMoov(const QByteArray &moov); // the moov box's payload; for the unit test
};
