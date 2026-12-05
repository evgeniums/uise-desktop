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

/** @file uise/desktop/revealbadge.hpp
*
*  Declares RevealBadge – a small sewn-on label with a protection icon and check rows.
*
*/

/****************************************************************************/

#ifndef UISE_DESKTOP_REVEALBADGE_HPP
#define UISE_DESKTOP_REVEALBADGE_HPP

#include <memory>

#include <QColor>
#include <QFrame>
#include <QList>
#include <QRect>

#include <uise/desktop/uisedesktop.hpp>

// Written as the literal namespace, not the UISE_DESKTOP_NAMESPACE_BEGIN macro: lupdate cannot expand a macro-opened
// namespace, so it records tr() calls in this file under an unqualified context that does not
// match what moc (a real preprocessor) resolves at runtime -- translations for every string here
// would silently stay in English. Do not revert to the macro form. See task-localization-framework.md.
namespace uise {

class RevealBadge_p;

/**
 * @brief Small label shown over a ZipperReveal: one leading icon and a short list of check rows.
 *
 * Meant for the "protection" information of a chat (for example "End-to-end encrypted",
 * "Kept on this device only"). It deliberately has no avatar and no title: a page that shows
 * this badge already has a header with both.
 *
 * Icons are looked up by alias in the "RevealBadge" icon context (see revealbadge.json):
 * shieldLock, lock, lockOpen, devices, key, check. The widget has no built-in user-visible
 * strings, the caller supplies every text already translated.
 *
 * The widget draws a dashed "stitch" line inset from its border, like a label sewn onto fabric.
 * The background and the border come from QSS, the stitch colour and inset from the properties
 * below.
 */
class UISE_DESKTOP_EXPORT RevealBadge : public QFrame
{
    Q_OBJECT

    //! QSS: qproperty-stitchColor: #888888; -- an invalid/transparent colour switches the stitch off.
    Q_PROPERTY(QColor stitchColor READ stitchColor WRITE setStitchColor)

    //! QSS: qproperty-stitchInset: 4; -- distance in px between the widget border and the stitch line.
    Q_PROPERTY(int stitchInset READ stitchInset WRITE setStitchInset)

    //! QSS: qproperty-stitchRadius: 8; -- corner radius in px of the stitch line.
    Q_PROPERTY(int stitchRadius READ stitchRadius WRITE setStitchRadius)

    public:

        constexpr static const int DefaultStitchInset=4;
        constexpr static const int DefaultStitchRadius=8;

        explicit RevealBadge(QWidget* parent=nullptr);

        ~RevealBadge();

        RevealBadge(const RevealBadge&)=delete;
        RevealBadge(RevealBadge&&)=delete;
        RevealBadge& operator=(const RevealBadge&)=delete;
        RevealBadge& operator=(RevealBadge&&)=delete;

        /**
         * @brief Set the leading icon.
         * @param iconName Alias in the "RevealBadge" icon context; an empty name hides the icon.
         */
        void setIcon(const QString& iconName);

        /**
         * @brief Append one check row.
         * @param text Already translated text of the row.
         * @param iconName Alias in the "RevealBadge" icon context for the row marker.
         */
        void addCheckItem(const QString& text, const QString& iconName=QStringLiteral("check"));

        /** @brief Remove all check rows. The leading icon stays. */
        void clearCheckItems();

        /** @brief Whether the badge has neither a leading icon nor check rows. */
        bool isEmpty() const noexcept;

        /** @brief Number of check rows. */
        int checkItemCount() const noexcept;

        /**
         * @brief Geometry of the leading icon in badge coordinates, an empty rect when it is hidden.
         *
         * Read by RevealOverlay, which animates parts of one rendered image of the badge.
         */
        QRect iconRect() const;

        /** @brief Geometry of each check row in badge coordinates, top to bottom. */
        QList<QRect> checkRowRects() const;

        /** @brief Geometry of the marker icon of each check row in badge coordinates, top to bottom. */
        QList<QRect> checkIconRects() const;

        QColor stitchColor() const;
        void setStitchColor(const QColor& color);

        int stitchInset() const noexcept;
        void setStitchInset(int value);

        int stitchRadius() const noexcept;
        void setStitchRadius(int value);

    protected:

        void paintEvent(QPaintEvent* event) override;

    private:

        std::unique_ptr<RevealBadge_p> pimpl;
};

} // namespace uise

#endif // UISE_DESKTOP_REVEALBADGE_HPP
