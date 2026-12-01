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

/** @file uise/desktop/replypreview.hpp
*
*  Declares ReplyPreview.
*
*/

/****************************************************************************/

#ifndef UISE_DESKTOP_REPLYPREVIEW_HPP
#define UISE_DESKTOP_REPLYPREVIEW_HPP

#include <memory>

#include <uise/desktop/uisedesktop.hpp>
#include <uise/desktop/abstractreplypreview.hpp>

// Written as the literal namespace, not the UISE_DESKTOP_NAMESPACE_BEGIN macro: lupdate cannot expand a macro-opened
// namespace, so it records tr() calls in this file under an unqualified context that does not
// match what moc (a real preprocessor) resolves at runtime -- translations for every string here
// would silently stay in English. Do not revert to the macro form. See task-localization-framework.md.
namespace uise {

class ReplyPreview_p;

/**
 * @brief Default AbstractReplyPreview implementation.
 *
 * Layout, left to right: a fixed-width accent bar, a fixed-size icon slot (shown ONLY for a
 * reply to an image message, holding its thumbnail -- see updateIconSlot()/isIconSlotVisible()),
 * and a text column holding a title row (the elided title line plus an optional quote glyph,
 * see isQuoteIconVisible()) and an elided text line. The whole block is clickable (see
 * clicked()). Decoration (accent bar/background colours, tint on selection) is entirely
 * QSS-driven, see replypreview.qss.
 */
class UISE_DESKTOP_EXPORT ReplyPreview : public AbstractReplyPreview
{
    Q_OBJECT

    public:

        explicit ReplyPreview(QWidget* parent=nullptr);

        ~ReplyPreview();
        ReplyPreview(const ReplyPreview&)=delete;
        ReplyPreview(ReplyPreview&&)=delete;
        ReplyPreview& operator=(const ReplyPreview&)=delete;
        ReplyPreview& operator=(ReplyPreview&&)=delete;

        void setData(ReplyPreviewData data) override;
        const ReplyPreviewData& data() const override;
        void clear() override;

        void setTitleFormat(const QString& format) override;
        QString titleFormat() const override;

        void setDeletedText(const QString& text) override;
        QString deletedText() const override;

        void setDateTimeFormat(const QString& format) override;
        QString dateTimeFormat() const override;

        int contentWidthHint(int forMaxWidth) const override;
        void setContentMaxWidth(int width) override;

    protected:

        void updateTextTrimLength() override;
        void updateQuoteTrimLength() override;
        void updateAccentBarVisible() override;
        void updateQuoteIconVisible() override;
        void updateQuoteFullText() override;

        void mousePressEvent(QMouseEvent* event) override;
        void mouseReleaseEvent(QMouseEvent* event) override;

    private:

        void refresh();
        void updateIconSlot();

        //! True only for a reply to an image message with a real thumbnail available, and
        //! never while deleted -- the single place this policy is defined, consulted by both
        //! updateIconSlot() and the width-hint math (contentWidthHint()/setContentMaxWidth()).
        bool isIconSlotVisible() const;

        //! True while the title row itself is shown -- see refresh()'s own deleted/empty-title
        //! handling. Factored out so isQuoteIconShown() and refresh() share one definition.
        bool isTitleShown() const;

        //! isTitleShown() && isQuoteIconVisible() -- the quote glyph never shows without a
        //! title row to sit in, regardless of the property.
        bool isQuoteIconShown() const;

        //! True when pimpl->data names a message that no longer exists -- same condition
        //! refresh() already renders deletedText() for. Consulted by mouseReleaseEvent() (a
        //! dead block emits no clicked(), see that method's own doc comment) and by refresh()
        //! itself (swaps the pointing-hand cursor for an arrow) so both stay in sync off one
        //! definition.
        bool originalDeleted() const;

        //! True while the quote is shown in full in its own wrapped label instead of on the
        //! single elided line -- see AbstractReplyPreview::quoteFullText. The one definition
        //! refresh() and contentWidthHint() share.
        bool isFullQuoteShown() const;

        //! Width the text column gets inside the bubble -- what the quote label wraps against --
        //! and the horizontal room everything BESIDE that column takes (accent bar, icon slot,
        //! this widget's own margins). setContentMaxWidth() caps the column with the former.
        int reservedWidth() const;
        int quoteLabelWidth() const;

        //! Width of the whole block while the full quote is shown -- the same figure
        //! contentWidthHint() reports to the bubble for the negotiated maximum.
        int quoteBlockWidth() const;

        //! Re-derives the quote label's fixed height for quoteLabelWidth(): its own
        //! heightForWidth(), so the block's sizeHint() -- all a bubble ever reads -- already
        //! includes every wrapped line. Also pins the text column's minimum width to that same
        //! width: a bubble lays this block out left-aligned at its sizeHint width, which the
        //! wrapped label adds nothing to, so without the pin the quote would be wrapped narrower
        //! than measured and clipped at the bottom. Releases both pins while the full quote isn't shown.
        void updateQuoteHeight();

        std::unique_ptr<ReplyPreview_p> pimpl;
};

}

#endif // UISE_DESKTOP_REPLYPREVIEW_HPP
