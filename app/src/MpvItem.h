#pragma once

#include <QImage>
#include <QQuickRhiItem>
#include <QSet>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

struct mpv_handle;
struct mpv_render_context;

// A QML item that shows libmpv's video through the render API, inside the Qt Quick scene,
// so other items (glass panels) can sample and blur it. Windows: Direct3D 11 on Qt's own device; Linux and macOS:
// Qt's OpenGL context.
class MpvItem : public QQuickRhiItem
{
    Q_OBJECT
    QML_ELEMENT
    // The display and the PC stay awake while a file plays (not paused): mpv's own window does this
    // (stop-screensaver), but with the render API the window is ours.
    Q_PROPERTY(bool keepingAwake READ keepingAwake NOTIFY keepingAwakeChanged)

public:
    explicit MpvItem(QQuickItem *parent = nullptr);
    ~MpvItem() override;

    Q_INVOKABLE void command(const QVariantList &args);
    Q_INVOKABLE void screenshot(const QString &mode); // "subtitles", "video", "window"; screenshotFinished says how it went
    Q_INVOKABLE void copyFrame();                     // the current frame, subtitles on it, onto the clipboard; frameCopied says how it went
    void captureFrame();                              // the same request, but frameCaptured gets the image and the clipboard is left alone (the end-to-end test)
    Q_INVOKABLE void setOption(const QString &name, const QString &value); // before start() only
    Q_INVOKABLE void start();                                              // mpv_initialize
    // Right after the first file is opened, before the window is built: that keeps this thread busy, and mpv, which waits for an
    // answer about the tracks (drainEvents), would open the sound device 0.2 s later. A slow disk is not waited for.
    Q_INVOKABLE void waitForTracks(int ms);
    // Synchronous: waits for mpv's core. Avoid it while playing. A GUI thread blocked on the core stalls Qt's
    // render loop, and mpv's VO waits for that render: seen 2026-10-31 as d3d11va failing with E_PENDING and
    // falling back to software decoding. UI code reads observed() values instead.
    Q_INVOKABLE QVariant getProperty(const QString &name) const;
    Q_INVOKABLE void setProperty(const QString &name, const QVariant &value);
    // propertyChanged now and on every change. A name already observed just keeps going: read observed() for its value.
    Q_INVOKABLE void observeProperty(const QString &name);
    // The last value of an observed property; never blocks.
    Q_INVOKABLE QVariant observed(const QString &name) const { return m_observed.value(name); }
    Q_INVOKABLE qint64 processAgeMs() const { return processAgeMsNow(); }
    // mpv's last warnings and errors, for the error report.
    Q_PROPERTY(QStringList recentLog READ recentLog NOTIFY recentLogChanged)
    QStringList recentLog() const { return m_recentLog; }
    static qint64 processAgeMsNow(); // ms since the OS created this process; -1 if unknown
    Q_INVOKABLE QVariantMap startupMarks() const { return m_marks; } // item_ms, mpv_created_ms

    bool keepingAwake() const { return m_keepingAwake; }
    mpv_handle *handle() const { return m_mpv; }
    mpv_render_context *renderContext = nullptr;
    // An HDR frame the renderer draws once more, off screen, at the video's size (renderedFrame). Set on the GUI thread,
    // taken by the render thread in synchronize(), while the GUI thread waits.
    struct FrameRequest { quint64 reply = 0; QSize size; };
    FrameRequest pendingFrame;

signals:
    void renderReady(); // render context exists: only now can a file with video be loaded
    void playbackRestarted();
    void fileStarted();
    // This file's tracks, before mpv starts any of them. The observed track-list can still be the last file's by then.
    void tracksKnown(const QVariantList &tracks);
    void recentLogChanged();
    // mpv's end-file reason: eof, stop, quit, error, redirect. With "error", why (mpv_error_string, English:
    // "unrecognized file format", "loading failed", ...) for the "This file can't be opened" state. entryId is its
    // id in mpv's playlist: mpv's path never shows a file that fails at once.
    void fileEnded(const QString &reason, const QString &error, qint64 entryId);
    void propertyChanged(const QString &name, const QVariant &value); // null value: property unavailable
    void keepingAwakeChanged();
    void screenshotFinished(bool saved);
    void frameCopied(bool ok);
    void frameCaptured(const QImage &image); // null when mpv could not make the frame

protected:
    QQuickRhiItemRenderer *createRenderer() override;

private slots:
    void drainEvents();
    void renderedFrame(quint64 reply, const QImage &frame); // null when the renderer could not make it

private:
    void setKeepingAwake(bool on);
    void requestFrame(quint64 reply);
    bool renderHdrFrame(quint64 reply);
    void frameReady(quint64 reply, const QImage &frame);

    mpv_handle *m_mpv = nullptr;
    bool m_keepingAwake = false;
    QSet<QString> m_observedNames;
    QVariantMap m_observed;
    QVariant m_rawTrackList;   // mpv's own, before withNames()
    QString m_namesPath;       // the file m_names belong to
    QVariantMap m_names;       // {"audio": [...], "sub": [...]} from Mp4TrackNames
    bool readNames(const QString &path); // false: it is still the same file
    void takeTrackList(const QVariant &list);
    void takeEvents(double wait); // s, for the next one
    uint64_t m_hook = 0;
    bool m_tracksKnown = false;
    QVariant withNames(const QVariant &trackList) const;
    QVariantMap m_marks;
    QStringList m_recentLog;
    bool m_hdr = false;        // the video on screen is PQ or HLG
    QSize m_videoSize;         // as shown: display aspect, rotation applied
    QString m_screenshotDir;
};
