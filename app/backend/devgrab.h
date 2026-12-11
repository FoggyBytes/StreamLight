#pragma once

class QQuickWindow;

/**
 * ── Pictures of the window, for development (9.0.0) ───────────────────────────────────────────
 *
 * Left over from the glass bench of plan phase 0 (backend/glassbench.*, removed with the blur on
 * 26/11/2026): the bench measured the blur, which no longer exists; this half takes the pictures
 * docs/strumenti asks for. Nothing happens without one of the two variables.
 */
namespace DevGrab
{
    /**
     * STREAMLIGHT_GRAB=<file.png>[;<seconds>[;<key>,<key>…]]: presses the keys a second apart
     * before the picture (to open a popup), then saves a picture of @p window as Qt renders it —
     * true colours, unlike a screenshot of an HDR desktop — after the given seconds (8 by
     * default), and logs where.
     *
     * STREAMLIGHT_GRAB_SCRIPT=<file.txt> (26/11/2026): many pictures in ONE run of the app, so it
     * is not opened and closed for each. One step per line, run in order:
     *   wait <ms>                 nothing for that long
     *   keys <key>,<key>…         the keys, 600 ms apart (QKeySequence names: Return, Escape, Right, S…)
     *   shot <name>               a picture, <name>.png in the script's folder (or a full path)
     *   theme dark|light|system|auto   the theme (Settings → Interface → Theme)
     *   home                      back to Home (AppShell.showHome) — Esc on Home would quit
     *   quit                      the end; also the end of the file
     * Blank lines and lines starting with # are skipped. The theme found at the start is put back
     * at the end, whatever the script set.
     */
    void grabIfAsked(QQuickWindow* window);
}
