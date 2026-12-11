import QtQuick 2.15

import StreamingPreferences 1.0
import SystemProperties 1.0

/*
 * The logic behind a level of settings that inherits from another (9.0.0, plan phase 8): a game
 * over its host's profile and Global, a host profile over Global, or Global itself. Used by the
 * game page (GamePage.qml) and the profiles page (ProfilesPage.qml), which draw it as tiles.
 *
 * It was the right-hand sheet of the 8.8.0 dialogs (OverrideSheet.qml, with ValueBadge); the
 * dialogs became pages in phase 6, ran the sheet hidden for its logic, and the rows, the cursor
 * and the badges went in phase 8. Nothing here draws.
 *
 * It works on two maps keyed like an override (width, height, fps, bitrate, hdr, …):
 *   · `base`: what this level inherits — Global for a profile, Global + the host's profile for a
 *     game (ComputerModel.globalValues / AppModel.inheritedValues);
 *   · `own`: what this level holds itself. With `isBase` it is the base itself (Global): every
 *     value is then the level's own.
 * It never writes: `change(key, value)` asks the page, value undefined = back to the base.
 * Choosing the base's own value on a profile or a game is also "back to the base", as the inherit
 * pill of 6.0.0 was.
 */
QtObject {
    id: logic

    property var    sections: []        // [{ title, keys: [...] }]
    property var    base: ({})
    property var    own: ({})
    property bool   isBase: false
    property string baseName: qsTr("Global")
    // Captions of the base level, by key (the profiles page: "2 profiles change it").
    property var    baseCaptions: ({})

    readonly property int changes: _countOwn()

    signal change(string key, var value)
    signal customRequested(string key)

    // Every key, in the sections' order.
    readonly property var _keys: {
        var out = []
        for (var s = 0; s < sections.length; s++) out = out.concat(sections[s].keys)
        return out
    }

    // ── Values ──
    readonly property var _video: SystemProperties.videoOptions()
    readonly property var _vrrRec: SystemProperties.vrrRecommendation()

    function _get(map, key) {
        if (!map) return undefined
        if (key === "resolution")
            return map.width !== undefined ? { w: map.width, h: map.height } : undefined
        return map[key]
    }
    function _own(key) { return isBase || _get(own, key) !== undefined }
    function eff(key) { var v = isBase ? undefined : _get(own, key); return v !== undefined ? v : _get(base, key) }
    function _same(key, a, b) {
        if (a === undefined || b === undefined) return a === b
        if (key === "resolution") return a.w === b.w && a.h === b.h
        return a === b
    }
    function _countOwn() {
        if (isBase) return 0
        var n = 0
        for (var i = 0; i < _keys.length; i++) if (_get(own, _keys[i]) !== undefined) n++
        return n
    }

    // What the other settings depend on, resolved on this level.
    readonly property bool effVsync:  !!eff("vsync")
    readonly property bool effPacing: effVsync && eff("framepacing") === StreamingPreferences.FP_ON
    readonly property int  effFps:    eff("fps") || 0
    readonly property bool vrrOn:     !!eff("vrr")
    // Above the display's refresh Session refuses VRR — same exception as Settings' _vrrActive.
    readonly property bool vrrOverRate: effFps > (_vrrRec.refreshHz || 100000)
    readonly property bool effVrr:    effVsync && vrrOn && !vrrOverRate
    readonly property int  effCodec:  eff("codec") !== undefined ? eff("codec") : StreamingPreferences.VCC_AUTO
    readonly property bool effPyroWave: effCodec === StreamingPreferences.VCC_FORCE_PYROWAVE

    function rowEnabled(key) {
        switch (key) {
        case "displaymode":     return !effVrr
        case "vsync":           return !effVrr
        case "framepacing":     return effVsync && !effVrr
        case "fractionalvsync": return effPacing && !effVrr
        case "vrr":             return effVsync
        }
        return true
    }
    function rowDetail(key) {
        switch (key) {
        case "displaymode":     return effVrr ? qsTr("Borderless with VRR") : ""
        case "vsync":           return effVrr ? qsTr("On with VRR") : ""
        case "framepacing":     return effVrr ? qsTr("On with VRR") : (!effVsync ? qsTr("Needs V-Sync") : "")
        case "fractionalvsync": return effVrr ? qsTr("Off with VRR")
                                     : (!effVsync ? qsTr("Needs V-Sync") : (!effPacing ? qsTr("Needs Frame pacing") : ""))
        case "vrr":             return !effVsync ? qsTr("Needs V-Sync")
                                     : (vrrOn && vrrOverRate
                                        ? qsTr("Inactive at %1 FPS on this %2 Hz display").arg(effFps).arg(_vrrRec.refreshHz)
                                        : "")
        }
        return ""
    }

    readonly property var labels: ({
        resolution: qsTr("Resolution"), fps: qsTr("Frame rate"), codec: qsTr("Video codec"),
        hdr: qsTr("HDR"), yuv444: qsTr("YUV 4:4:4"), bitrate: qsTr("Bitrate"),
        displaymode: qsTr("Display mode"), vsync: qsTr("V-Sync"), framepacing: qsTr("Frame pacing"),
        fractionalvsync: qsTr("Fractional V-Sync"), vrr: qsTr("VRR"), audio: qsTr("Channels"),
        matchlink: qsTr("Match host link speed"), waitgame: qsTr("Wait for the game to appear")
    })

    // The choices of a setting: labels, values, and which one opens a dialog (-1 = none).
    function choices(key) {
        var L = [], V = [], c = -1, i
        switch (key) {
        case "resolution":
            for (i = 0; i < _video.res.length; i++) { L.push(_video.res[i].label); V.push({ w: _video.res[i].width, h: _video.res[i].height }) }
            c = L.length; L.push(qsTr("Custom")); V.push(null)
            break
        case "fps":
            for (i = 0; i < _video.fps.length; i++) { L.push(_video.fps[i].label); V.push(_video.fps[i].value) }
            // With VRR on, the recommended rate is the last choice ("116 VRR"), as in Settings.
            var rec = _vrrRec.fps || 0
            if (vrrOn && rec > 0 && V.indexOf(rec) < 0) { L.push(qsTr("%1 VRR").arg(rec)); V.push(rec) }
            c = L.length; L.push(qsTr("Custom")); V.push(null)
            break
        case "codec":
            L = [qsTr("Auto"), "H.264", "HEVC", "AV1"]
            V = [StreamingPreferences.VCC_AUTO, StreamingPreferences.VCC_FORCE_H264,
                 StreamingPreferences.VCC_FORCE_HEVC, StreamingPreferences.VCC_FORCE_AV1]
            // PyroWave (6.4.0) only where this build can decode it, as in Settings.
            if (SystemProperties.hasPyroWave) { L.push("PyroWave"); V.push(StreamingPreferences.VCC_FORCE_PYROWAVE) }
            break
        case "framepacing":
            L = [qsTr("Off"), qsTr("On")]; V = [StreamingPreferences.FP_OFF, StreamingPreferences.FP_ON]
            break
        case "audio":
            L = [qsTr("Stereo"), "5.1", "7.1"]
            V = [StreamingPreferences.AC_STEREO, StreamingPreferences.AC_51_SURROUND, StreamingPreferences.AC_71_SURROUND]
            break
        case "displaymode":
            L = [qsTr("Fullscreen"), qsTr("Borderless"), qsTr("Windowed")]
            V = [StreamingPreferences.WM_FULLSCREEN, StreamingPreferences.WM_FULLSCREEN_DESKTOP, StreamingPreferences.WM_WINDOWED]
            break
        default:   // On/Off, in Settings' order
            L = [qsTr("Off"), qsTr("On")]; V = [false, true]
        }
        return { labels: L, values: V, custom: c }
    }
    function indexOf(key, v, ch) {
        if (v === undefined || v === null) return -1
        for (var i = 0; i < ch.values.length; i++)
            if (ch.values[i] !== null && _same(key, ch.values[i], v)) return i
        return ch.custom
    }
    function valueText(key, v) {
        if (v === undefined || v === null) return ""
        if (key === "bitrate") return _mbps(v)
        if (key === "resolution") {
            for (var i = 0; i < _video.res.length; i++)
                if (_video.res[i].width === v.w && _video.res[i].height === v.h) return _video.res[i].label
            return v.w + "×" + v.h
        }
        if (key === "fps") return String(v)
        var ch = choices(key), j = indexOf(key, v, ch)
        return j >= 0 ? ch.labels[j] : String(v)
    }
    // The labels on show: a custom value names itself in place of Custom.
    function shownLabels(key) {
        var ch = choices(key)
        if (ch.custom < 0) return ch.labels
        var L = ch.labels.slice(), v = eff(key)
        if (v !== undefined && indexOf(key, v, ch) === ch.custom) L[ch.custom] = valueText(key, v)
        return L
    }
    function _mbps(kbps) {
        var m = kbps / 1000
        return (Math.round(m) === m ? m.toFixed(0) : m.toFixed(1)) + " " + qsTr("Mbps")
    }
    function caption(key) {
        var d = rowDetail(key)
        if (d.length > 0) return d
        if (isBase) return baseCaptions[key] || ""
        return _own(key) ? baseName + ": " + valueText(key, _get(base, key))
                         : qsTr("From %1").arg(baseName)
    }

    // ── Bitrate: the scale of the codec this level streams with (StreamingPreferences.getMaxBitrate)
    readonly property int brFrom: effPyroWave ? 5000 : 500
    readonly property int brStep: effPyroWave ? 5000 : 500
    readonly property int brTo:   StreamingPreferences.getMaxBitrate(effCodec)

    // Choosing a value, from the choice menu.
    function pick(key, i) {
        var ch = choices(key)
        if (i === ch.custom) { customRequested(key); return }
        _set(key, ch.values[i])
    }
    function _set(key, v) {
        if (!isBase && _same(key, v, _get(base, key))) { change(key, undefined); return }
        if (!isBase && _same(key, v, _get(own, key))) return
        if (isBase && _same(key, v, _get(base, key))) return
        change(key, v)
    }
}
