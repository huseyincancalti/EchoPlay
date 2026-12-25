.pragma library

// 84 -> "1:24", 3725 -> "1:02:05".
function time(seconds) {
    const total = Math.max(0, Math.floor(seconds || 0))
    const h = Math.floor(total / 3600), m = Math.floor(total / 60) % 60, s = total % 60
    const ss = (s < 10 ? "0" : "") + s
    return h > 0 ? h + ":" + (m < 10 ? "0" : "") + m + ":" + ss : m + ":" + ss
}

// A track's name in the UI; a track without one is "Track N".
function trackName(track, strings) {
    return track.name || strings.track_n.arg(track.id)
}

// The first word of a track's name, with Microphone shortened: "System sounds" + "Microphone" = "System + Mic".
// Untitled tracks by number: "Track 1 + 2".
function shortName(track, strings) {
    if (!track.name) return strings.track_n.arg(track.id)
    const word = trackName(track, strings).split(" ")[0]
    return word === strings.microphone ? strings.mic : word
}

// The mixer chip: none = "No sound", one = its name, two = short names, more = "All N tracks" or "2 of 3".
function chip(tracks, strings) {
    const on = tracks.filter(t => t.enabled)
    if (on.length === 0) return strings.no_sound
    if (on.length === 1) return trackName(on[0], strings)
    if (on.length === 2 && tracks.length === 2) {
        if (!on[0].name && !on[1].name) return strings.track_pair.arg(on[0].id).arg(on[1].id)
        return shortName(on[0], strings) + " + " + shortName(on[1], strings)
    }
    if (on.length === tracks.length) return strings.all_tracks.arg(tracks.length)
    return strings.n_of_m.arg(on.length).arg(tracks.length)
}

// 47.5 -> "0:47.50", with the language's decimal sign: the cut screen's times.
function exact(seconds, strings) {
    const hundredths = Math.round(Math.max(0, seconds || 0) * 100)
    const rest = hundredths % 100
    return time(Math.floor(hundredths / 100)) + strings.decimal + (rest < 10 ? "0" : "") + rest
}

// What someone typed for a time, in seconds: "47.5", "0:47,5", "1:02:03". -1: not a time.
function seconds(text) {
    const parts = text.trim().replace(",", ".").split(":")
    if (parts.length > 3 || !parts.every((part, i) => i === parts.length - 1 ? /^\d+(\.\d*)?$/.test(part) : /^\d+$/.test(part))) return -1
    return parts.reduce((sum, part) => sum * 60 + parseFloat(part), 0)
}

// "12.8 s", from a minute on "1:24".
function length(seconds, strings) {
    return seconds >= 59.95 ? time(Math.round(seconds)) : strings.cut_s.arg(seconds.toFixed(1).replace(".", strings.decimal))
}

function bytes(count) {
    return count >= 10 * 1073741824 ? Math.round(count / 1073741824) + " GB" : count >= 1073741824 ? (count / 1073741824).toFixed(1) + " GB"
           : Math.max(1, Math.round(count / 1048576)) + " MB"
}
