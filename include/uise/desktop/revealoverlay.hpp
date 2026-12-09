/**
@copyright Evgeny Sidorov 2026

This software is dual-licensed. Choose the appropriate license for your project.

1. The GNU GENERAL PUBLIC LICENSE, Version 3.0
     (see accompanying file [LICENSE-GPLv3.md](LICENSE-GPLv3.md) or copy at https://www.gnu.org/licenses/gpl-3.0.txt)

2. The GNU LESSER GENERAL PUBLIC LICENSE, Version 3.0
     (see accompanying file [LICENSE-LGPLv3.md](LICENSE-LGPLv3.md) or copy at https://www.gnu.org/licenses/lgpl-3.0.txt).

You may select, at your option, one of the above-listed licenses.

*/

/****************************************************************************/

/** @file uise/desktop/revealoverlay.hpp
*
*  Declares RevealOverlay – a sheet with a badge that covers a widget while its content loads and then reveals it.
*
*/

/****************************************************************************/

#ifndef UISE_DESKTOP_REVEALOVERLAY_HPP
#define UISE_DESKTOP_REVEALOVERLAY_HPP

#include <memory>

#include <QColor>
#include <QFrame>
#include <QString>

#include <uise/desktop/uisedesktop.hpp>

class QMouseEvent;
class QWheelEvent;
class QResizeEvent;
class QPaintEvent;
class QEvent;

// Written as the literal namespace, not the UISE_DESKTOP_NAMESPACE_BEGIN macro: lupdate cannot expand a macro-opened
// namespace, so it records tr() calls in this file under an unqualified context that does not
// match what moc (a real preprocessor) resolves at runtime -- translations for every string here
// would silently stay in English. Do not revert to the macro form. See task-localization-framework.md.
namespace uise {

class RevealOverlay_p;

/**
 * @brief Overlay that covers a host widget with a calm sheet and a badge while the content loads,
 *  then reveals the content with one of several effects.
 *
 * Meant for the first moments of a chat page: the messages area is covered while the first rows
 * are fetched and laid out, the badge (usually a RevealBadge with the protection of the chat)
 * plays its short intro meanwhile, and once the rows are ready the sheet goes away.
 *
 * @code
 *   auto* overlay=RevealOverlay::install(messagesArea);
 *   overlay->setBadge(badge);     // optional, nullptr for a plain sheet
 *   overlay->showClosed();        // the load starts
 *   ...
 *   overlay->open();              // the first rows are built and painted
 * @endcode
 *
 * Timeline: showClosed() starts the intro of the badge (introDurationMs). The overlay stays closed
 * at least minClosedMs, by default the intro plus a short pause to read the badge, so open() called earlier waits. open()
 * then plays the reveal (revealDurationMs) and hides the overlay.
 *
 * Rendering: everything static (the badge, the glow behind it, the curtain halves, the glyphs of
 * the dissolve) is rendered into pixmaps once, so a frame is only blits, plain fills and at most
 * one path. Every moving part follows one decelerating curve and every fade reaches zero before
 * the overlay hides, so the reveal stays smooth even when the GUI thread drops some frames, which
 * it tends to do right after a page has built its rows.
 *
 * Busy phase (dissolve effect only): when the content is still not ready busyDelayMs after the
 * intro, random cells of the sheet start to "decrypt", the way the last cells of the dissolve clear
 * but coming back: a cell shrinks and fades towards a hole (busyHoleColor, or the host when that is
 * transparent) with a glyph flashing over it, then closes again (busyCellLifeMs), about busyDensity
 * of the cells at a time, the area of the badge left calm. With busyCellShrink 0 a cell only gets a
 * tint and a glyph. It stops spawning at open(); the reveal then dissolves the sheet from wherever
 * the busy phase is, with no visible switch. A tick (busyTickMs) repaints the changed cells (all of
 * the overlay once there are many), and a random pattern does not look jerky when the GUI thread
 * skips some ticks.
 * busyDensity 0 turns the phase off. Used without a badge, the overlay is a general cover for
 * loading encrypted content.
 *
 * Ambient (any effect): so that the closed sheet never looks frozen, it carries a slow aurora from
 * showClosed() on: a few large soft blobs, lighter (auroraLightColor) and darker (auroraDarkColor)
 * than the sheet, drift along Lissajous paths (auroraPeriodMs) and breathe. They fade in with the
 * intro and keep drifting while open() waits out minClosedMs. Each frame (auroraFrameMs) the aurora
 * is composed into a tiny image, one sample per few pixels, and drawn scaled up, so a frame is one
 * pass over the overlay; the time comes from the clock, not from a frame count, so a dropped frame
 * only moves the blobs a bit further. At the start of the reveal the last frame is frozen into a
 * full-size layer that every effect then takes its sheet from, so the reveal begins with no visible
 * switch. Ambient::None, or no valid aurora colour, keeps the plain sheet.
 *
 * Progress bar (setProgressVisible(), off by default): a thin rounded bar under the badge (or where
 * a badge would be) with diagonal stripes sliding over its fill. The fill grows on a slowing curve
 * (progressFillTauMs) towards 90% and, from open() on, completes to 100% (progressCompleteMs) while
 * the rest of minClosedMs runs out; the reveal starts when both are over. Even a frame frozen while the GUI thread builds the content reads as
 * work in progress, partly done. Only the rectangle of the bar repaints between other frames.
 *
 * The badge is kept as a hidden child and only rendered: changes to it after setBadge() are picked
 * up at the next showClosed().
 *
 * While closed the overlay swallows the mouse; from the start of the reveal it is transparent for
 * the mouse. It never takes keyboard focus.
 */
class UISE_DESKTOP_EXPORT RevealOverlay : public QFrame
{
    Q_OBJECT

    //! QSS: qproperty-effect: "seal" | "iris" | "dissolve" | "curtain"; -- deliberately not set in the
    //! library's own QSS: a QSS value wins on every repolish and would override setEffect().
    Q_PROPERTY(QString effect READ effectName WRITE setEffectName)

    //! QSS: qproperty-introDurationMs: 350; -- the intro of the badge after showClosed().
    Q_PROPERTY(int introDurationMs READ introDurationMs WRITE setIntroDurationMs)

    //! QSS: qproperty-minClosedMs: 800; -- the overlay stays closed at least this long.
    Q_PROPERTY(int minClosedMs READ minClosedMs WRITE setMinClosedMs)

    //! QSS: qproperty-revealDurationMs: 450; -- the reveal after open().
    Q_PROPERTY(int revealDurationMs READ revealDurationMs WRITE setRevealDurationMs)

    //! QSS: qproperty-badgeTopRatio: 0.15; -- top of the badge as a fraction of the overlay height.
    Q_PROPERTY(double badgeTopRatio READ badgeTopRatio WRITE setBadgeTopRatio)

    //! QSS: qproperty-badgeMinTop: 24; -- the badge is never closer than this many px to the top border.
    Q_PROPERTY(int badgeMinTop READ badgeMinTop WRITE setBadgeMinTop)

    //! QSS: qproperty-dissolveCellSize: 22; -- edge of one cell of the dissolve effect, px.
    Q_PROPERTY(int dissolveCellSize READ dissolveCellSize WRITE setDissolveCellSize)

    //! QSS: qproperty-sheetColor: #D2E2EB; -- the sheet that covers the host.
    Q_PROPERTY(QColor sheetColor READ sheetColor WRITE setSheetColor)

    //! QSS: qproperty-glowColor: #E4F0F3; -- soft radial glow behind the badge.
    Q_PROPERTY(QColor glowColor READ glowColor WRITE setGlowColor)

    //! QSS: qproperty-glyphColor: #5F9A9C; -- glyphs of the dissolve effect.
    Q_PROPERTY(QColor glyphColor READ glyphColor WRITE setGlyphColor)

    //! QSS: qproperty-busyDensity: 0.05; -- share of the cells lit at a time in the busy phase, 0 turns it off.
    Q_PROPERTY(double busyDensity READ busyDensity WRITE setBusyDensity)

    //! QSS: qproperty-busyDelayMs: 300; -- the busy phase starts this long after the end of the intro.
    Q_PROPERTY(int busyDelayMs READ busyDelayMs WRITE setBusyDelayMs)

    //! QSS: qproperty-busyTickMs: 70; -- one step of the busy phase.
    Q_PROPERTY(int busyTickMs READ busyTickMs WRITE setBusyTickMs)

    //! QSS: qproperty-busyCellLifeMs: 630; -- how long one cell stays lit.
    Q_PROPERTY(int busyCellLifeMs READ busyCellLifeMs WRITE setBusyCellLifeMs)

    //! QSS: qproperty-busyCellShrink: 0.85; -- how far a lit cell shrinks at its peak, 0..1 of its edge; 0: a tint and
    //! a glyph over the whole cell, nothing opens.
    Q_PROPERTY(double busyCellShrink READ busyCellShrink WRITE setBusyCellShrink)

    //! QSS: qproperty-busyHoleColor: #A5C6D7; -- what a shrinking cell of the busy phase shows; transparent: the host.
    Q_PROPERTY(QColor busyHoleColor READ busyHoleColor WRITE setBusyHoleColor)

    //! The badge is centred vertically instead of placed by badgeTopRatio. Deliberately not set in the library's own
    //! QSS (a QSS value wins on every repolish): for a consumer that covers a whole window, see setBadgeCentered().
    Q_PROPERTY(bool badgeCentered READ isBadgeCentered WRITE setBadgeCentered)

    //! QSS: qproperty-ambient: "none" | "aurora"; -- deliberately not set in the library's own QSS, for the same
    //! reason as effect: a consumer that wants a still sheet calls setAmbient(Ambient::None).
    Q_PROPERTY(QString ambient READ ambientName WRITE setAmbientName)

    //! QSS: qproperty-auroraLightColor: #E6F0F4; -- the blobs lighter than the sheet; transparent: none.
    Q_PROPERTY(QColor auroraLightColor READ auroraLightColor WRITE setAuroraLightColor)

    //! QSS: qproperty-auroraDarkColor: #BCD4E1; -- the blobs darker than the sheet; transparent: none.
    Q_PROPERTY(QColor auroraDarkColor READ auroraDarkColor WRITE setAuroraDarkColor)

    //! QSS: qproperty-auroraPeriodMs: 7000; -- one loop of the drift of the aurora.
    Q_PROPERTY(int auroraPeriodMs READ auroraPeriodMs WRITE setAuroraPeriodMs)

    //! QSS: qproperty-auroraFrameMs: 33; -- one frame of the aurora.
    Q_PROPERTY(int auroraFrameMs READ auroraFrameMs WRITE setAuroraFrameMs)

    //! QSS: qproperty-auroraBlobSize: 0.6; -- diameter of a blob as a fraction of the larger side of the overlay.
    Q_PROPERTY(double auroraBlobSize READ auroraBlobSize WRITE setAuroraBlobSize)

    //! The progress bar under the badge. Deliberately not set in the library's own QSS (a QSS value wins on every
    //! repolish): a consumer turns it on with setProgressVisible(true).
    Q_PROPERTY(bool progressVisible READ isProgressVisible WRITE setProgressVisible)

    //! QSS: qproperty-progressWidth: 180; -- width of the bar, px (never wider than the overlay allows).
    Q_PROPERTY(int progressWidth READ progressWidth WRITE setProgressWidth)

    //! QSS: qproperty-progressHeight: 6; -- height of the bar, px; the ends are round.
    Q_PROPERTY(int progressHeight READ progressHeight WRITE setProgressHeight)

    //! QSS: qproperty-progressGap: 18; -- space between the badge and the bar, px.
    Q_PROPERTY(int progressGap READ progressGap WRITE setProgressGap)

    //! QSS: qproperty-progressFillTauMs: 1200; -- time constant of the fill: about 57% of the way to 90% after it.
    Q_PROPERTY(int progressFillTauMs READ progressFillTauMs WRITE setProgressFillTauMs)

    //! QSS: qproperty-progressCompleteMs: 180; -- from open() on the fill completes to 100% in this long, during the
    //! rest of minClosedMs; it delays the reveal only by what is left of it when the hold is over.
    Q_PROPERTY(int progressCompleteMs READ progressCompleteMs WRITE setProgressCompleteMs)

    //! QSS: qproperty-progressStripeMs: 700; -- the stripes slide by one stripe in this long.
    Q_PROPERTY(int progressStripeMs READ progressStripeMs WRITE setProgressStripeMs)

    //! QSS: qproperty-progressColor: #5F9A9C; -- the fill.
    Q_PROPERTY(QColor progressColor READ progressColor WRITE setProgressColor)

    //! QSS: qproperty-progressTrackColor: #BFD3DE; -- the empty part of the bar; transparent: none.
    Q_PROPERTY(QColor progressTrackColor READ progressTrackColor WRITE setProgressTrackColor)

    //! QSS: qproperty-progressStripeColor: rgba(255,255,255,70); -- the stripes over the fill; transparent: none.
    Q_PROPERTY(QColor progressStripeColor READ progressStripeColor WRITE setProgressStripeColor)

    public:

        /** @brief How the content is revealed after open(). */
        enum class Effect
        {
            Seal,       //!< the badge lifts and fades, then the sheet fades out
            Iris,       //!< a circular opening grows out of the badge icon
            Dissolve,   //!< default: the sheet breaks into cells that clear in a wave from the badge, showing glyphs briefly
            Curtain     //!< the sheet splits in the middle and both halves slide away
        };
        Q_ENUM(Effect)

        /** @brief What moves on the sheet while it is closed. */
        enum class Ambient
        {
            None,       //!< a still sheet
            Aurora      //!< default: large soft blobs of light and shade drift slowly across the sheet
        };
        Q_ENUM(Ambient)

        constexpr static const Effect DefaultEffect=Effect::Dissolve;
        constexpr static const int DefaultIntroDurationMs=350;
        constexpr static const int DefaultMinClosedMs=800;
        constexpr static const int DefaultRevealDurationMs=450;
        constexpr static const double DefaultBadgeTopRatio=0.15;
        constexpr static const int DefaultBadgeMinTop=24;
        constexpr static const int DefaultDissolveCellSize=22;
        constexpr static const double DefaultBusyDensity=0.12;
        constexpr static const int DefaultBusyDelayMs=150;
        constexpr static const int DefaultBusyTickMs=40;
        constexpr static const int DefaultBusyCellLifeMs=320;
        constexpr static const double DefaultBusyCellShrink=0.85;
        constexpr static const Ambient DefaultAmbient=Ambient::Aurora;
        constexpr static const int DefaultAuroraPeriodMs=7000;
        constexpr static const int DefaultAuroraFrameMs=33;
        constexpr static const double DefaultAuroraBlobSize=0.6;
        constexpr static const int DefaultProgressWidth=180;
        constexpr static const int DefaultProgressHeight=6;
        constexpr static const int DefaultProgressGap=18;
        constexpr static const int DefaultProgressFillTauMs=1200;
        constexpr static const int DefaultProgressCompleteMs=180;
        constexpr static const int DefaultProgressStripeMs=700;

        explicit RevealOverlay(QWidget* host);

        ~RevealOverlay();

        RevealOverlay(const RevealOverlay&)=delete;
        RevealOverlay(RevealOverlay&&)=delete;
        RevealOverlay& operator=(const RevealOverlay&)=delete;
        RevealOverlay& operator=(RevealOverlay&&)=delete;

        /**
         * @brief Install an overlay as a child of host, or return the one already installed.
         * @param host Widget to cover. Keeps ownership.
         *
         * The overlay starts hidden and follows the size of the host. QSS values are applied at
         * once, same idiom as FileDropOverlay::install().
         */
        static RevealOverlay* install(QWidget* host);

        /** @brief The overlay previously installed on host, or nullptr. */
        static RevealOverlay* find(QWidget* host);

        /** @brief Host this overlay was installed on. */
        QWidget* host() const noexcept;

        /**
         * @brief Set the badge shown on the sheet.
         * @param badge Any widget, usually a RevealBadge, whose rows then enter one by one. The
         *  overlay takes ownership, keeps it hidden and only renders it, and deletes the previous
         *  badge. Pass nullptr for a plain sheet.
         */
        void setBadge(QWidget* badge);

        /** @brief The current badge, or nullptr. */
        QWidget* badge() const noexcept;

        /**
         * @brief Cover the host and start the intro of the badge.
         *
         * Safe to call while another run is in progress: that run is dropped without finished().
         */
        void showClosed();

        /**
         * @brief Start the reveal.
         *
         * If the overlay has been closed for less than minClosedMs() the start is postponed until
         * then. Does nothing when the overlay is not closed, so it is safe to call more than once.
         */
        void open();

        /** @brief Hide the overlay at once, no animation and no finished() signal. */
        void dismiss();

        /** @brief True from showClosed() until the overlay is hidden again. */
        bool isActive() const noexcept;

        /** @brief True while the reveal is running. */
        bool isOpening() const noexcept;

        Effect effect() const noexcept;
        void setEffect(Effect value);

        QString effectName() const;
        void setEffectName(const QString& name);

        int introDurationMs() const noexcept;
        void setIntroDurationMs(int value);

        int minClosedMs() const noexcept;
        void setMinClosedMs(int value);

        int revealDurationMs() const noexcept;
        void setRevealDurationMs(int value);

        double badgeTopRatio() const noexcept;
        void setBadgeTopRatio(double value);

        int badgeMinTop() const noexcept;
        void setBadgeMinTop(int value);

        int dissolveCellSize() const noexcept;
        void setDissolveCellSize(int value);

        QColor sheetColor() const;
        void setSheetColor(const QColor& color);

        QColor glowColor() const;
        void setGlowColor(const QColor& color);

        QColor glyphColor() const;
        void setGlyphColor(const QColor& color);

        double busyDensity() const noexcept;
        void setBusyDensity(double value);

        int busyDelayMs() const noexcept;
        void setBusyDelayMs(int value);

        int busyTickMs() const noexcept;
        void setBusyTickMs(int value);

        int busyCellLifeMs() const noexcept;
        void setBusyCellLifeMs(int value);

        double busyCellShrink() const noexcept;
        void setBusyCellShrink(double value);

        QColor busyHoleColor() const;
        void setBusyHoleColor(const QColor& color);

        bool isBadgeCentered() const noexcept;
        void setBadgeCentered(bool enable);

        Ambient ambient() const noexcept;
        void setAmbient(Ambient value);

        QString ambientName() const;
        void setAmbientName(const QString& name);

        QColor auroraLightColor() const;
        void setAuroraLightColor(const QColor& color);

        QColor auroraDarkColor() const;
        void setAuroraDarkColor(const QColor& color);

        int auroraPeriodMs() const noexcept;
        void setAuroraPeriodMs(int value);

        int auroraFrameMs() const noexcept;
        void setAuroraFrameMs(int value);

        double auroraBlobSize() const noexcept;
        void setAuroraBlobSize(double value);

        bool isProgressVisible() const noexcept;
        void setProgressVisible(bool enable);

        int progressWidth() const noexcept;
        void setProgressWidth(int value);

        int progressHeight() const noexcept;
        void setProgressHeight(int value);

        int progressGap() const noexcept;
        void setProgressGap(int value);

        int progressFillTauMs() const noexcept;
        void setProgressFillTauMs(int value);

        int progressCompleteMs() const noexcept;
        void setProgressCompleteMs(int value);

        int progressStripeMs() const noexcept;
        void setProgressStripeMs(int value);

        QColor progressColor() const;
        void setProgressColor(const QColor& color);

        QColor progressTrackColor() const;
        void setProgressTrackColor(const QColor& color);

        QColor progressStripeColor() const;
        void setProgressStripeColor(const QColor& color);

        /** @brief True while the busy phase has lit cells or is spawning them. */
        bool isBusyAnimating() const noexcept;

        /**
         * @brief Calm the busy phase at once: the lit cells clear and no new ones light up.
         * @param resumeAfterMs The busy phase starts again after this long if the overlay is still closed; negative:
         *  not before the next showClosed().
         *
         * For a moment when the GUI thread is about to be blocked (a window builds its content): a frozen frame of lit
         * cells looks like a hang, a calm sheet with its badge does not. Call repaint() after it, together with a new
         * badge if the step changed, so the calm frame is on screen before the block. A resume timer cannot fire while
         * the thread is blocked, so it fires once the block is over.
         */
        void calmBusy(int resumeAfterMs=-1);

    signals:

        /** @brief The reveal has started. */
        void opening();

        /** @brief The reveal has finished and the overlay is hidden again. */
        void finished();

    protected:

        void paintEvent(QPaintEvent* event) override;
        void resizeEvent(QResizeEvent* event) override;
        void changeEvent(QEvent* event) override;
        bool eventFilter(QObject* watched, QEvent* event) override;

        // A child widget that does not accept a mouse event passes it on to its parent, i.e. to
        // the host. While the overlay is closed these must stay here.
        void mousePressEvent(QMouseEvent* event) override;
        void mouseReleaseEvent(QMouseEvent* event) override;
        void mouseDoubleClickEvent(QMouseEvent* event) override;
        void mouseMoveEvent(QMouseEvent* event) override;
        void wheelEvent(QWheelEvent* event) override;

    private:

        void startOpening();
        void busyTick();

        std::unique_ptr<RevealOverlay_p> pimpl;
};

} // namespace uise

#endif // UISE_DESKTOP_REVEALOVERLAY_HPP
