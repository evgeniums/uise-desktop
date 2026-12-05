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

/** @file uise/desktop/zipperreveal.hpp
*
*  Declares ZipperReveal – a zipper that opens from the bottom up and reveals the widget under it.
*
*/

/****************************************************************************/

#ifndef UISE_DESKTOP_ZIPPERREVEAL_HPP
#define UISE_DESKTOP_ZIPPERREVEAL_HPP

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

class ZipperReveal_p;

/**
 * @brief Overlay that hides a host widget behind a closed zipper and unzips it, bottom to top,
 *  when the content is ready.
 *
 * It is meant for the first seconds of a chat page: the messages area is covered while the first
 * rows are being fetched and laid out, then the zipper is pulled up and the finished rows show
 * through the opening. It masks the wait with a short, light animation and is a replacement for a
 * skeleton placeholder, not a progress indicator: it never shows progress.
 *
 * Usage:
 * @code
 *   auto* zipper=ZipperReveal::install(messagesArea);
 *   zipper->setBadge(badge);      // optional, nullptr for a plain zipper
 *   zipper->showClosed();         // the load starts
 *   ...
 *   zipper->open();               // the first rows are built and painted
 * @endcode
 *
 * The closed zipper is kept for at least minClosedMs, so a load that finishes at once still plays
 * the whole effect the same way every time; open() called earlier is queued until then.
 *
 * While the zipper is closed the overlay swallows the mouse, so nothing in a half-built list can be
 * clicked. As soon as it starts opening it becomes transparent for the mouse. It never takes
 * keyboard focus.
 *
 * Everything visual is driven by QSS properties (see below), the fabric texture is generated
 * procedurally and cached, no image resources are needed.
 *
 * Two looks (look()):
 *  - Look::Data (default): flat, no gradients; the teeth are small "bits" of two lengths, like a
 *    stream of ones and zeros, the closed seam glows faintly, the tape has a thin solid trace line
 *    instead of a stitch, and the slider is a flat padlock;
 *  - Look::Classic: the zipper of a garment, metal teeth, a stitched tape and a slider with a
 *    pull tab.
 */
class UISE_DESKTOP_EXPORT ZipperReveal : public QFrame
{
    Q_OBJECT

    //! QSS: qproperty-openDurationMs: 500; -- duration of the whole opening animation.
    Q_PROPERTY(int openDurationMs READ openDurationMs WRITE setOpenDurationMs)

    //! QSS: qproperty-minClosedMs: 250; -- the closed zipper is shown at least this long.
    Q_PROPERTY(int minClosedMs READ minClosedMs WRITE setMinClosedMs)

    //! QSS: qproperty-toothPitch: 7; -- distance in px between neighbour teeth of one side.
    Q_PROPERTY(int toothPitch READ toothPitch WRITE setToothPitch)

    //! QSS: qproperty-tapeWidth: 8; -- width in px of the tape strip along each edge.
    Q_PROPERTY(int tapeWidth READ tapeWidth WRITE setTapeWidth)

    //! QSS: qproperty-maxSpread: 0.35; -- widest opening below the slider as a fraction of the half width.
    Q_PROPERTY(double maxSpread READ maxSpread WRITE setMaxSpread)

    //! QSS: qproperty-badgeTopRatio: 0.15; -- top of the badge as a fraction of the overlay height.
    Q_PROPERTY(double badgeTopRatio READ badgeTopRatio WRITE setBadgeTopRatio)

    //! QSS: qproperty-badgeMinTop: 24; -- the badge is never closer than this many px to the top border.
    Q_PROPERTY(int badgeMinTop READ badgeMinTop WRITE setBadgeMinTop)

    //! QSS: qproperty-texture: "grid"; -- "grid" | "canvas" | "denim" | "leather" | "felt" | "plain".
    Q_PROPERTY(QString texture READ textureName WRITE setTextureName)

    //! QSS: qproperty-look: "data"; -- "data" | "classic", see Look.
    Q_PROPERTY(QString look READ lookName WRITE setLookName)

    //! QSS: qproperty-fabricColor: #C9D3DE; -- base colour of the fabric.
    Q_PROPERTY(QColor fabricColor READ fabricColor WRITE setFabricColor)

    //! QSS: qproperty-fabricShadeColor: #AEBBCB; -- the second colour of the fabric texture.
    Q_PROPERTY(QColor fabricShadeColor READ fabricShadeColor WRITE setFabricShadeColor)

    //! QSS: qproperty-tapeColor: #9AA7B6;
    Q_PROPERTY(QColor tapeColor READ tapeColor WRITE setTapeColor)

    //! QSS: qproperty-teethColor: #E8ECF0; -- the teeth, and the glow of the closed seam in the data look.
    Q_PROPERTY(QColor teethColor READ teethColor WRITE setTeethColor)

    //! QSS: qproperty-sliderColor: #D6DBE0; -- the slider (the padlock of the data look, the pull tab of the classic one).
    Q_PROPERTY(QColor sliderColor READ sliderColor WRITE setSliderColor)

    //! QSS: qproperty-stitchColor: #F3F6F9; -- the line along the tape: solid in the data look, a dashed stitch in the classic one.
    Q_PROPERTY(QColor stitchColor READ stitchColor WRITE setStitchColor)

    public:

        /** @brief Procedurally generated fabric of the halves. */
        enum class Texture
        {
            Grid,       //!< default: fine dot grid with a sparse line grid, technical
            Canvas,     //!< crosshatch weave, neutral
            Denim,      //!< diagonal twill
            Leather,    //!< cellular grain
            Felt,       //!< fine soft noise
            Plain       //!< matte, no texture
        };
        Q_ENUM(Texture)

        /** @brief What the zipper is drawn like. */
        enum class Look
        {
            Data,       //!< default: flat bits, a glowing seam, a padlock slider
            Classic     //!< metal teeth, a stitched tape, a slider with a pull tab
        };
        Q_ENUM(Look)

        constexpr static const int DefaultOpenDurationMs=500;
        constexpr static const int DefaultMinClosedMs=250;
        constexpr static const int DefaultToothPitch=7;
        constexpr static const int DefaultTapeWidth=8;
        constexpr static const double DefaultMaxSpread=0.35;
        constexpr static const double DefaultBadgeTopRatio=0.15;
        constexpr static const int DefaultBadgeMinTop=24;
        constexpr static const Texture DefaultTexture=Texture::Grid;
        constexpr static const Look DefaultLook=Look::Data;

        explicit ZipperReveal(QWidget* host);

        ~ZipperReveal();

        ZipperReveal(const ZipperReveal&)=delete;
        ZipperReveal(ZipperReveal&&)=delete;
        ZipperReveal& operator=(const ZipperReveal&)=delete;
        ZipperReveal& operator=(ZipperReveal&&)=delete;

        /**
         * @brief Install an overlay as a child of host, or return the one already installed.
         * @param host Widget to cover. Keeps ownership.
         *
         * The overlay starts hidden and follows the size of the host. QSS values are applied at
         * once, same idiom as FileDropOverlay::install().
         */
        static ZipperReveal* install(QWidget* host);

        /** @brief The overlay previously installed on host, or nullptr. */
        static ZipperReveal* find(QWidget* host);

        /** @brief Host this overlay was installed on. */
        QWidget* host() const noexcept;

        /**
         * @brief Set the badge shown over the closed zipper.
         * @param badge Any widget, usually a RevealBadge. The overlay takes ownership and
         *  deletes the previous badge. Pass nullptr (or never call) for a plain zipper.
         *
         * The badge is centred horizontally, placed at badgeTopRatio() of the height but not
         * higher than badgeMinTop(), and fades out and rises a few px when the slider passes it.
         */
        void setBadge(QWidget* badge);

        /** @brief The current badge, or nullptr. */
        QWidget* badge() const noexcept;

        /**
         * @brief Cover the host with the closed zipper.
         *
         * Safe to call while another run is in progress: that run is dropped without finished().
         */
        void showClosed();

        /**
         * @brief Start unzipping.
         *
         * If the zipper has been closed for less than minClosedMs() the start is postponed until
         * then. Does nothing when the overlay is not showing the closed zipper, so it is safe to
         * call more than once and from a code path that does not know whether the effect is on.
         */
        void open();

        /**
         * @brief Hide the overlay at once, no animation and no finished() signal.
         */
        void dismiss();

        /** @brief True from showClosed() until the overlay is hidden again. */
        bool isActive() const noexcept;

        /** @brief True while the zipper is moving. */
        bool isOpening() const noexcept;

        int openDurationMs() const noexcept;
        void setOpenDurationMs(int value);

        int minClosedMs() const noexcept;
        void setMinClosedMs(int value);

        int toothPitch() const noexcept;
        void setToothPitch(int value);

        int tapeWidth() const noexcept;
        void setTapeWidth(int value);

        double maxSpread() const noexcept;
        void setMaxSpread(double value);

        double badgeTopRatio() const noexcept;
        void setBadgeTopRatio(double value);

        int badgeMinTop() const noexcept;
        void setBadgeMinTop(int value);

        Texture textureValue() const noexcept;
        void setTextureValue(Texture value);

        QString textureName() const;
        void setTextureName(const QString& name);

        Look lookValue() const noexcept;
        void setLookValue(Look value);

        QString lookName() const;
        void setLookName(const QString& name);

        QColor fabricColor() const;
        void setFabricColor(const QColor& color);

        QColor fabricShadeColor() const;
        void setFabricShadeColor(const QColor& color);

        QColor tapeColor() const;
        void setTapeColor(const QColor& color);

        QColor teethColor() const;
        void setTeethColor(const QColor& color);

        QColor sliderColor() const;
        void setSliderColor(const QColor& color);

        QColor stitchColor() const;
        void setStitchColor(const QColor& color);

    signals:

        /** @brief The zipper has started moving. */
        void opening();

        /** @brief The zipper has finished opening and the overlay is hidden again. */
        void finished();

    protected:

        void paintEvent(QPaintEvent* event) override;
        void resizeEvent(QResizeEvent* event) override;
        bool eventFilter(QObject* watched, QEvent* event) override;

        // A child widget that does not accept a mouse event passes it on to its parent, i.e. to
        // the host. While the zipper is closed these must stay here.
        void mousePressEvent(QMouseEvent* event) override;
        void mouseReleaseEvent(QMouseEvent* event) override;
        void mouseDoubleClickEvent(QMouseEvent* event) override;
        void mouseMoveEvent(QMouseEvent* event) override;
        void wheelEvent(QWheelEvent* event) override;

    private:

        void startOpening();

        std::unique_ptr<ZipperReveal_p> pimpl;
};

} // namespace uise

#endif // UISE_DESKTOP_ZIPPERREVEAL_HPP
