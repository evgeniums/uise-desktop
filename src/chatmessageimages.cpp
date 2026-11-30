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

/** @file uise/desktop/src/chatmessageimages.cpp
*
*  Defines ChatMessageImages.
*
*/

/****************************************************************************/

#include <algorithm>

#include <QResizeEvent>

#include <uise/desktop/frame.hpp>
#include <uise/desktop/utils/destroywidget.hpp>
#include <uise/desktop/utils/albumlayout.hpp>
#include <uise/desktop/chatmessagetext.hpp>
#include <uise/desktop/chatmessageimageitem.hpp>
#include <uise/desktop/chatmessageimages.hpp>

UISE_DESKTOP_NAMESPACE_BEGIN

namespace {

// Bubble width to lay the album out against before any real bubble-width negotiation has run
// yet (e.g. items() set right after construction) -- overwritten by the real forMaxWidth as
// soon as bubbleWidthHint()/updateMaximumBubbleWidth() are called by the owning
// AbstractChatMessageContent.
constexpr int DefaultMaxWidth=320;

// Defaults for the QSS-settable minTileSize/tileMaxUpscale properties -- see their own doc
// comments (chatmessageimages.hpp) and resources/style/chatmessagefiles.qss's qproperty- block
// for the shipped values.
//
// DefaultMinTileSize is the extent a PLACEHOLDER tile (an item whose real pixel size is not
// known -- never resolved, or a failed/synthesized entry with no image behind it at all) is laid
// out at: rebuildGrid()'s allPlaceholders branch derives its width/height budget from
// pimpl->minTileSize rather than from a constant of its own, so a QSS override moves it in one
// place. That budget matters because such an item reaches albumLayout() as QSize(1,1), i.e.
// aspect 1.0, and a lone square otherwise fills the whole width budget -- a bubble-width blank
// tile, visibly wrong for something with no image to show.
constexpr int DefaultMinTileSize=100;
//
// DefaultSmallImageFloor is the floor the uniform all-thumbnail shrink stops at
// (AlbumLayoutOptions::shrinkFloor): an album made only of small images is scaled down as a
// whole towards their natural size, but no tile's short side goes below this. Deliberately the
// same as AlbumLayoutOptions::minTile (60) and well under DefaultMinTileSize, so a real small
// image (e.g. a screenshot) shows at its true size instead of being enlarged to the placeholder
// extent.
constexpr int DefaultSmallImageFloor=60;
//
// DefaultTileMaxUpscale is the paint-time allowance ChatMessageImageItem::setMaxUpscale() gets.
// albumLayout() now hands every tile exactly its image's aspect ratio and the tile paints by
// COVERING its rect whatever the image's resolution (see ChatMessageImageItem::updatePreview()),
// so this only still matters on the fallback paint path for an item whose pixel size is unknown
// or whose placeholder framing disagrees with its tile.
constexpr qreal DefaultTileMaxUpscale=2.5;

// Defaults for the QSS-settable maxWidthRatio/maxBubbleWidth properties -- see their doc comments
// (chatmessageimages.hpp). Both layout modes spend the whole width budget they are given, so
// without a cap of its own an image message grows with the viewport up to the chat's
// maxMessageWidth, far wider than text (capped at 500 by chat.qss) or file rows (600).
constexpr qreal DefaultMaxWidthRatio=0.7;
constexpr int DefaultMaxBubbleWidth=0;

// Whether the comment section takes part in this body's geometry.
//
// Deliberately isHidden() rather than isVisible(): isVisible() is false for every widget whose
// ancestors are not shown yet, which is exactly the state a chat message is in while the
// flyweight list builds and measures it off-screen. Asked then, isVisible() says "no comment" and
// the body reports a sizeHint() with no room for it at all, so the comment ends up overlapping
// whatever sits below the album until some later relayout happens to run while the message is on
// screen. isHidden() is the widget's own explicit show/hide state, independent of its ancestors,
// and is exactly what QWidgetItem::isEmpty() consults to make the same decision inside a real
// QLayout -- i.e. what ChatMessageFiles gets for free from its QVBoxLayout.
inline bool commentShown(const ChatMessageText* comment)
{
    return comment!=nullptr && !comment->isHidden();
}

}

//--------------------------------------------------------------------------

class ChatMessageImages_p
{
    public:

        //! Total footprint of the album grid, as computed by albumLayout() -- previously the
        //! fixed size of a now-removed #grid QFrame (see the class doc comment).
        QSize gridSize;

        std::vector<ChatMessageImageItem*> tiles;

        ChatFileItems items;

        ChatMessageText* comment=nullptr;
        QString commentText;
        TextFormat commentFormat=TextFormat::Markdown;

        // Cached the same way commentText/commentFormat are: setCopyable() may be called before
        // the comment widget exists (most albums carry none at all, so it is created lazily on
        // first non-empty setComment() -- see ensureComment()), and the flag must still apply once
        // it is.
        bool commentCopyable=false;
        bool commentMarkdownSource=false;

        // Same lazy-creation caching as commentCopyable above -- setOwnContextMenuEnabled() may
        // likewise be called before the comment widget exists.
        bool commentOwnContextMenu=true;

        ImageLabel::AnimationMode animationMode=ImageLabel::DefaultAnimationMode;

        // Whether the bubble is actually transparent right now -- see
        // ChatMessageImages::setBubbleTransparent(). Pushed to every tile as its bare flag.
        bool bubbleTransparent=false;

        // Which albumLayout() algorithm runs -- see AbstractChatMessageImages::setLayoutMode().
        // Part of rebuildGrid()'s layout memo signature, and pushed to every tile as its paint
        // policy (ChatMessageImageItem::setCoverContent()): the PresetTemplates mode sizes cells
        // from CLAMPED ratios and relies on the image being cropped to fill them.
        AlbumLayoutMode layoutMode=AlbumLayoutMode::Wide;

        // QSS-settable (qproperty-minTileSize/qproperty-tileMaxUpscale, see
        // chatmessageimages.hpp's Q_PROPERTY declarations). Read into AlbumLayoutOptions::
        // shrinkFloor / ChatMessageImageItem::setMaxUpscale() by rebuildGrid().
        int minTileSize=DefaultMinTileSize;
        int smallImageFloor=DefaultSmallImageFloor;
        qreal tileMaxUpscale=DefaultTileMaxUpscale;
        qreal maxWidthRatio=DefaultMaxWidthRatio;
        int maxBubbleWidth=DefaultMaxBubbleWidth;

        //! The album's width budget for a negotiation offering `forMaxWidth`: the ratio and the
        //! absolute cap applied, whichever is smaller. Pure in forMaxWidth and the two properties
        //! (both setters invalidate the layout memo), so rebuildGrid() can keep memoising on the
        //! raw forMaxWidth.
        int albumBudget(int forMaxWidth) const
        {
            auto budget=(forMaxWidth>0) ? forMaxWidth : DefaultMaxWidth;
            if (maxWidthRatio>0.0 && maxWidthRatio<=1.0)
            {
                budget=std::max(1,qRound(budget*maxWidthRatio));
            }
            if (maxBubbleWidth>0)
            {
                budget=std::min(budget,maxBubbleWidth);
            }
            return budget;
        }

        // Signature of the last full rebuildGrid() layout pass -- lets a later call skip
        // albumLayout()/setFixedSize() when nothing that affects tile geometry actually changed
        // (see rebuildGrid()). Deliberately does NOT gate the per-tile setItem() refresh at the
        // end of rebuildGrid(), so a setItems() call carrying only non-geometry changes (e.g. a
        // transfer-progress tick, see ChatMessage::refreshAllItems() in whitemdesktop) still
        // reaches the tiles even when the layout itself is reused.
        int lastLayoutForMaxWidth=-1;
        qreal lastLayoutDpr=-1.0;
        AlbumLayoutMode lastLayoutMode=AlbumLayoutMode::Wide;
        std::vector<QSize> lastLayoutPixelSizes;
        std::vector<QRect> lastLayoutRects;
};

//--------------------------------------------------------------------------

ChatMessageImages::ChatMessageImages(QWidget* parent)
    : AbstractChatMessageImages(parent),
      pimpl(std::make_unique<ChatMessageImages_p>())
{
    // No QLayout, no child widgets created here -- tiles are positioned with manual QRects from
    // albumLayout() (see rebuildGrid()/layoutChildren()), the same "manual setGeometry()" idiom
    // FileUploadListItem uses for its imageFrame/rowFrame children. The comment is created
    // lazily on first use (see ensureComment()) since most albums carry no comment at all.
    setSizePolicy(QSizePolicy::Minimum,QSizePolicy::Fixed);
}

//--------------------------------------------------------------------------

ChatMessageImages::~ChatMessageImages()
{}

//--------------------------------------------------------------------------

void ChatMessageImages::setItems(ChatFileItems items)
{
    pimpl->items=std::move(items);

    auto forMaxWidth=(chatContent()!=nullptr && chatContent()->maximumBubbleWidth()>0)
        ? chatContent()->maximumBubbleWidth()
        : DefaultMaxWidth;

    auto previousGrid=pimpl->gridSize;
    rebuildGrid(forMaxWidth);

    // The budget used above is the CURRENT bubble width, which was negotiated for whatever album
    // this widget held before -- a different set of images can want a different width, and on the
    // re-bind path of a flyweight chat list that stale width would simply stick, leaving the
    // tiles in a bubble sized for the previous message. renegotiateBubbleWidth() re-runs the
    // whole negotiation against the real available width (and no-ops before the first one has
    // ever happened, see its own doc comment), after which updateMaximumBubbleWidth() keeps the
    // result rather than re-laying it out -- see its own comment.
    //
    // Guarded on the album's footprint actually changing: setItems() is also the path every
    // non-geometry refresh takes (a transfer-progress tick, see ChatMessage::refreshAllItems() in
    // whitemdesktop), and those must stay as cheap as the layoutUnchanged memo makes them rather
    // than dragging every sibling section through a re-measure several times a second.
    if (pimpl->gridSize!=previousGrid && chatContent()!=nullptr)
    {
        chatContent()->renegotiateBubbleWidth();
    }
}

//--------------------------------------------------------------------------

const ChatFileItems& ChatMessageImages::items() const
{
    return pimpl->items;
}

//--------------------------------------------------------------------------

void ChatMessageImages::updateItem(const QUuid& id, const ChatFileItem& item)
{
    for (size_t i=0;i<pimpl->items.size();++i)
    {
        if (pimpl->items[i].id()==id)
        {
            // pixelSize changing (which template/aspect class the album picked) means the album
            // laid out from a stale value (e.g. the QSize(1,1) placeholder) and must run again,
            // not just repaint the one tile in its unchanged rect. Checked before the copy below
            // so the comparison is against the OLD stored item, not the new one.
            bool geometryChanged=pimpl->items[i].pixelSize()!=item.pixelSize();

            pimpl->items[i]=item;

            if (geometryChanged)
            {
                auto forMaxWidth=(chatContent()!=nullptr && chatContent()->maximumBubbleWidth()>0)
                    ? chatContent()->maximumBubbleWidth()
                    : DefaultMaxWidth;
                rebuildGrid(forMaxWidth);
                if (chatContent()!=nullptr)
                {
                    // rebuildGrid() alone only resizes THIS section's own grid -- the bubble as
                    // a whole (and any sibling section, e.g. a comment below the album) must
                    // renegotiate too, exactly as if a resize had triggered it.
                    chatContent()->renegotiateBubbleWidth();
                }
                return;
            }

            auto incoming=(chatMessage()!=nullptr) && chatMessage()->isIncoming();
            pimpl->tiles[i]->setItem(item,incoming);
            return;
        }
    }
}

//--------------------------------------------------------------------------

void ChatMessageImages::rebuildGrid(int forMaxWidth)
{
    const qreal dpr=(devicePixelRatioF()>0.0) ? devicePixelRatioF() : 1.0;

    // rebuildGrid() runs on every bubble-width negotiation (i.e. every resize) AND on every
    // setItems() call carrying non-geometry updates (e.g. ChatMessage::refreshAllItems() in
    // whitemdesktop, ticking transfer progress) -- skip the expensive albumLayout() pass and
    // reuse the last computed rects when neither the width budget, the display's pixel ratio,
    // nor any item's pixelSize() changed since then. The per-tile setItem() refresh below still
    // always runs, so content updates are never skipped, only the layout recomputation.
    bool layoutUnchanged=forMaxWidth==pimpl->lastLayoutForMaxWidth
        && dpr==pimpl->lastLayoutDpr
        && pimpl->layoutMode==pimpl->lastLayoutMode
        && pimpl->lastLayoutPixelSizes.size()==pimpl->items.size()
        && pimpl->lastLayoutRects.size()==pimpl->items.size();
    for (size_t i=0;layoutUnchanged && i<pimpl->items.size();++i)
    {
        layoutUnchanged=pimpl->lastLayoutPixelSizes[i]==pimpl->items[i].pixelSize();
    }

    std::vector<QRect> rects;
    if (layoutUnchanged)
    {
        rects=pimpl->lastLayoutRects;
        if (pimpl->items.empty())
        {
            // layoutUnchanged is trivially satisfied by an empty item list against a previous
            // empty one, but it is ALSO satisfied against a stale signature left over from the
            // last non-empty album (lastLayoutForMaxWidth/lastLayoutDpr unchanged, both
            // pixel-size vectors empty) -- without this, gridSize/rects would keep describing
            // that old album instead of the now-empty one.
            pimpl->gridSize=QSize(0,0);
        }
    }
    else
    {
        // Doubles as both the albumLayout() input AND the layoutUnchanged signature stored below
        // -- these used to be two separate vectors, one substituting unresolved items with a
        // placeholder QSize(1,1), but albumLayout() already treats a non-positive width/height as
        // aspect 1:1 (aspectOf()), so passing pixelSize() through as-is serves both purposes.
        std::vector<QSize> sizes;
        sizes.reserve(pimpl->items.size());
        bool allPlaceholders=!pimpl->items.empty();
        for (const auto& item : pimpl->items)
        {
            auto sz=item.pixelSize();
            bool known=sz.isValid() && sz.width()>0 && sz.height()>0;
            allPlaceholders=allPlaceholders && !known;
            sizes.push_back(sz);
        }

        AlbumLayoutOptions options;
        options.mode=pimpl->layoutMode;
        options.maxWidth=pimpl->albumBudget(forMaxWidth);
        // pixelSize() is in real pixels while the layout works in logical units -- lets
        // albumLayout() tell a genuinely small image (steered into a small slot, or, when the
        // whole album is thumbnails, shrunk uniformly) from a photo delivered as a small rung.
        options.devicePixelRatio=dpr;
        // QSS-settable floor the uniform all-thumbnail shrink stops at (see smallImageFloor()'s
        // own doc comment) -- separate from AlbumLayoutOptions' own default minTile, which is the
        // soft floor the layout's cost defends for every tile, and from minTileSize (the
        // placeholder extent).
        options.shrinkFloor=pimpl->smallImageFloor;

        if (allPlaceholders)
        {
            // See DefaultMinTileSize's own comment for what a placeholder tile is and why it
            // needs a budget of its own. Two tiles wide (and tall) is the box every placeholder
            // album is then fitted into: a single placeholder becomes a square of exactly the
            // extent, two become two such squares side by side, and three or more pack into the
            // same box at comparable sizes.
            //
            // Derived from pimpl->minTileSize with 5% slack rather than pinned to a hardcoded
            // two-tiles-wide budget, so a QSS override of minTileSize is reflected here too (both
            // read the same property) and the pair case has a little rounding headroom.
            auto placeholderExtent=qRound(pimpl->minTileSize*1.05);
            options.maxWidth=qMin(options.maxWidth,placeholderExtent*2+options.spacing);
            options.maxHeight=(pimpl->items.size()==1)
                ? placeholderExtent
                : qMin(options.maxHeight,placeholderExtent*2+options.spacing);
        }
        // No single-image special case here: a lone small image is the one-image instance of
        // albumLayout()'s uniform all-thumbnail shrink, so it gets the same treatment it would
        // get as a member of a larger all-thumbnail album.

        QSize totalSize;
        rects=albumLayout(sizes,options,&totalSize);
        pimpl->gridSize=totalSize;

        pimpl->lastLayoutForMaxWidth=forMaxWidth;
        pimpl->lastLayoutDpr=dpr;
        pimpl->lastLayoutMode=pimpl->layoutMode;
        pimpl->lastLayoutPixelSizes=std::move(sizes);
        pimpl->lastLayoutRects=rects;
    }

    auto incoming=(chatMessage()!=nullptr) && chatMessage()->isIncoming();

    // rebuildGrid() runs on every bubble-width negotiation, i.e. on every view resize -- reuse the
    // existing tiles whenever the item count did not change instead of destroying and recreating
    // them, so a resize does not tear down (and thereby restart) any animated ImageLabel content.
    // Tiles are addressed by index elsewhere in the class (see updateChatMessage()), so this keeps
    // the same addressing scheme rather than introducing a new one.
    if (pimpl->tiles.size()!=pimpl->items.size())
    {
        for (auto* tile : pimpl->tiles)
        {
            destroyWidget(tile);
        }
        pimpl->tiles.clear();

        for (size_t i=0;i<pimpl->items.size();++i)
        {
            auto tile=new ChatMessageImageItem(this);
            tile->setAnimationMode(pimpl->animationMode);
            tile->setBare(pimpl->bubbleTransparent);

            // the item id is read from the tile at emit time (not captured by value) so that a
            // later reuse of this same tile for a different item still reports the right id
            connect(tile,&ChatMessageImageItem::clicked,this,[this,tile](){emit itemClicked(tile->item().id());});
            connect(tile,&ChatMessageImageItem::loadControlClicked,this,[this,tile](){emit loadControlClicked(tile->item().id());});
            connect(tile,&ChatMessageImageItem::menuTriggered,this,
                [this,tile](int action)
                {
                    auto id=tile->item().id();
                    switch (static_cast<ChatFileMenuAction>(action))
                    {
                        case (ChatFileMenuAction::Open):
                            emit openRequested(id);
                            break;

                        case (ChatFileMenuAction::OpenWith):
                            emit openWithRequested(id);
                            break;

                        case (ChatFileMenuAction::OpenInApp):
                            emit openInAppRequested(id);
                            break;

                        case (ChatFileMenuAction::SaveAs):
                            emit saveAsRequested(id);
                            break;

                        case (ChatFileMenuAction::Forward):
                            emit forwardRequested(id);
                            break;

                        case (ChatFileMenuAction::ShowInFolder):
                            emit showInFolderRequested(id);
                            break;

                        case (ChatFileMenuAction::CopyFileName):
                            emit copyFileNameRequested(id);
                            break;

                        case (ChatFileMenuAction::Pause):
                            emit pauseRequested(id);
                            break;

                        case (ChatFileMenuAction::Resume):
                            emit resumeRequested(id);
                            break;

                        case (ChatFileMenuAction::Cancel):
                            emit cancelRequested(id);
                            break;

                        case (ChatFileMenuAction::Download):
                            emit downloadRequested(id);
                            break;

                        case (ChatFileMenuAction::CopyImage):
                            emit copyImageRequested(id);
                            break;

                        case (ChatFileMenuAction::Play):
                        case (ChatFileMenuAction::Stop):
                            // Unreachable for an image tile -- buildChatFileMenuItems()'s
                            // imageItem gate never offers them here. Present only so this
                            // switch stays exhaustive.
                            break;
                    }
                }
            );
            connect(tile,&ChatMessageImageItem::pauseRequested,this,[this,tile](){emit pauseRequested(tile->item().id());});
            connect(tile,&ChatMessageImageItem::cancelRequested,this,[this,tile](){emit cancelRequested(tile->item().id());});
            connect(tile,&ChatMessageImageItem::dragPrepareRequested,this,[this,tile](){emit dragPrepareRequested(tile->item().id());});
            connect(tile,&ChatMessageImageItem::dragStartRequested,this,[this,tile](){emit dragStartRequested(tile->item().id());});

            pimpl->tiles.push_back(tile);

            // A freshly created tile must be polished before its first paint -- e.g. its
            // [placeholder="true"] outline (chatmessagefiles.qss) is QSS-driven and, like every
            // dynamic-property rule, only takes effect after a repolish. Matches the file-row
            // treatment in ChatMessageFiles::rebuildList().
            tile->ensurePolished();

            // No QLayout to add it to any more -- a plain new child stays hidden until shown
            // when its parent is already visible (a QLayout::addWidget() used to do this
            // implicitly).
            tile->show();
        }
    }

    for (size_t i=0;i<pimpl->items.size();++i)
    {
        // setMaxUpscale() no-ops when unchanged (see its own doc comment), so unconditionally
        // restating pimpl->tileMaxUpscale here for every tile -- new or reused -- is cheap; keeps
        // the paint-time allowance explicit at the one place tiles are populated, rather than
        // relying on ChatMessageImageItem's own constructor default to happen to match. A QSS
        // change reaching setTileMaxUpscale() after tiles already exist updates them directly
        // (see its own doc comment), so this is not the only place it is applied -- just the one
        // that keeps a freshly (re)created tile in sync too.
        pimpl->tiles[i]->setMaxUpscale(pimpl->tileMaxUpscale);
        pimpl->tiles[i]->setCoverContent(pimpl->layoutMode==AlbumLayoutMode::PresetTemplates);
        pimpl->tiles[i]->setItem(pimpl->items[i],incoming);
    }

    updateGeometry();
    layoutChildren();
}

//--------------------------------------------------------------------------

void ChatMessageImages::layoutChildren()
{
    // Single manual placement path for every child -- tiles and the (optional, lazily created)
    // comment -- replacing the QLayout this class used to have. Called from resizeEvent() and
    // from the QEvent::LayoutRequest handler in event(), which is how a child's
    // updateGeometry() (e.g. the comment re-wrapping) reaches a layout-less parent -- a
    // QLayout would normally intercept that event itself and re-run activate().
    auto cr=contentsRect();

    // The album block is centered in whatever width this body ends up with, rather than packed
    // against its left edge. That width is max(album, comment) -- see sizeHint() -- so the slack
    // this centers within is exactly the amount by which a long description out-widened the
    // album (one that is height-bound, or an all-thumbnail album albumLayout() shrank). Tiles
    // keep the sizes albumLayout() gave them -- the album is never stretched to the caption
    // width -- only the block as a whole moves. The album is a solid rectangle (see
    // albumLayout()'s gapless guarantee), so centering the block centers every row with it.
    //
    // Inert without a comment: nothing else contributes to sizeHint()'s width, so a caption-less
    // album has no slack. In particular the extra width ChatMessageBottom::bubbleWidthHint() asks
    // for to seat the time/status row beside a narrow body lands on the BUBBLE, not on this
    // widget, and so must not (and does not) shift the tiles.
    auto albumX=cr.x()+qMax(0,(cr.width()-pimpl->gridSize.width())/2);

    if (pimpl->lastLayoutRects.size()==pimpl->tiles.size())
    {
        for (size_t i=0;i<pimpl->tiles.size();++i)
        {
            pimpl->tiles[i]->setGeometry(pimpl->lastLayoutRects[i].translated(albumX,cr.y()));
        }
    }

    if (commentShown(pimpl->comment))
    {
        auto h=pimpl->comment->sizeHint().height();
        pimpl->comment->setGeometry(cr.x(),cr.y()+pimpl->gridSize.height(),cr.width(),h);
    }
}

//--------------------------------------------------------------------------

void ChatMessageImages::resizeEvent(QResizeEvent* event)
{
    AbstractChatMessageImages::resizeEvent(event);
    layoutChildren();
}

//--------------------------------------------------------------------------

bool ChatMessageImages::event(QEvent* event)
{
    if (event->type()==QEvent::LayoutRequest)
    {
        updateGeometry();
        layoutChildren();
        return true;
    }
    return AbstractChatMessageImages::event(event);
}

//--------------------------------------------------------------------------

ChatMessageText* ChatMessageImages::ensureComment()
{
    if (pimpl->comment==nullptr)
    {
        pimpl->comment=new ChatMessageText(this);
        pimpl->comment->setVisible(false);
        pimpl->comment->setMarkdownSource(pimpl->commentMarkdownSource);
        if (chatMessage()!=nullptr)
        {
            // The comment must stay a child of THIS widget: layoutChildren() positions it in
            // this widget's coordinate space, so leaving it parented to the MESSAGE widget puts
            // it somewhere over the message instead of below the album. It is created with
            // `this` as parent just above and setChatMessage() no longer reparents (see
            // AbstractChatMessageChild::setChatMessage()), so nothing to restore here -- the
            // explicit setParent(this) this used to need is gone, since Qt does not short-circuit
            // a same-parent setParent() and it would have cost a full subtree repolish.
            pimpl->comment->setChatMessage(chatMessage());
        }
        if (chatContent()!=nullptr)
        {
            pimpl->comment->setChatContent(chatContent());
        }
        if (pimpl->commentCopyable)
        {
            pimpl->comment->setCopyable(true);
        }
        if (!pimpl->commentOwnContextMenu)
        {
            pimpl->comment->setOwnContextMenuEnabled(false);
        }
        // Relayed here so a host (e.g. ReplyDialog's Save/"Quote selected" button swap) can react
        // to selection changes on this body's comment via AbstractChatMessageBody alone -- same
        // idiom ChatMessageFiles uses in its own (eagerly created) comment's ctor.
        connect(pimpl->comment,&AbstractChatMessageBody::selectionChanged,this,&AbstractChatMessageBody::selectionChanged);
        // Same idiom, for a clicked hyperlink in the caption (task-urls-and characters-in-
        // messages.md, Stage 1).
        connect(pimpl->comment,&AbstractChatMessageBody::linkActivated,this,&AbstractChatMessageBody::linkActivated);
        // See rebuildGrid()'s identical comment: freshly created QSS-dependent content must be
        // polished before its first paint.
        pimpl->comment->ensurePolished();
    }
    return pimpl->comment;
}

//--------------------------------------------------------------------------

void ChatMessageImages::setComment(const QString& text, TextFormat format)
{
    pimpl->commentText=text;
    pimpl->commentFormat=format;

    if (text.isEmpty())
    {
        // Never create the comment widget just to immediately clear/hide it -- most albums
        // never carry a comment at all.
        if (pimpl->comment!=nullptr)
        {
            pimpl->comment->clearText();
            pimpl->comment->setVisible(false);
        }
    }
    else
    {
        auto comment=ensureComment();
        comment->loadText(text,format);
        comment->setVisible(true);
    }

    updateGeometry();
    layoutChildren();
}

//--------------------------------------------------------------------------

void ChatMessageImages::clearComment()
{
    setComment(QString(),TextFormat::Markdown);
}

//--------------------------------------------------------------------------

QString ChatMessageImages::comment() const
{
    return pimpl->commentText;
}

//--------------------------------------------------------------------------

void ChatMessageImages::closeMenus()
{
    for (auto* tile : pimpl->tiles)
    {
        tile->closeMenu();
    }
}

//--------------------------------------------------------------------------

QUuid ChatMessageImages::fileItemAt(const QPoint& pos) const
{
    for (auto* tile : pimpl->tiles)
    {
        if (!tile->isHidden() && tile->rect().contains(tile->mapFrom(this,pos)))
        {
            return tile->item().id();
        }
    }
    return QUuid{};
}

//--------------------------------------------------------------------------

bool ChatMessageImages::isBubbleTransparentHint() const
{
    // A SINGLE image only. A multi-image album is a grid (see albumLayout()), and a grid needs
    // the bubble behind it: the gaps between its tiles would otherwise show the chat wallpaper
    // through the middle of what is meant to read as one group, and the group's own outer edge --
    // ragged wherever the last row is short of a full one -- would have nothing to sit against.
    // One tile has neither problem: it is a single rounded rectangle of artwork, complete on its
    // own.
    //
    // A caption is rendered TEXT (an embedded ChatMessageText, see ensureComment()) and needs a
    // background to stay legible over the chat wallpaper, so it rules the bare treatment out too.
    // commentText, not comment()/pimpl->comment, is the source of truth for that: the comment
    // widget itself is only ever built lazily on the first non-empty setComment() (see
    // ensureComment()), so testing IT would read "no comment" for a bubble that has never yet
    // been asked to render one even though commentText says otherwise.
    return pimpl->items.size()==1 && pimpl->commentText.isEmpty();
}

//--------------------------------------------------------------------------

void ChatMessageImages::setBubbleTransparent(bool enable)
{
    if (pimpl->bubbleTransparent==enable)
    {
        return;
    }
    pimpl->bubbleTransparent=enable;

    // A bubble-less tile has nothing behind it, so each tile outlines itself -- see
    // ChatMessageImageItem::setBare().
    for (auto* tile : pimpl->tiles)
    {
        tile->setBare(enable);
    }
}

//--------------------------------------------------------------------------

void ChatMessageImages::setAnimationMode(ImageLabel::AnimationMode mode)
{
    pimpl->animationMode=mode;
    for (auto* tile : pimpl->tiles)
    {
        tile->setAnimationMode(mode);
    }
}

//--------------------------------------------------------------------------

ImageLabel::AnimationMode ChatMessageImages::animationMode() const
{
    return pimpl->animationMode;
}

//--------------------------------------------------------------------------

void ChatMessageImages::setLayoutMode(AlbumLayoutMode mode)
{
    if (pimpl->layoutMode==mode)
    {
        return;
    }
    pimpl->layoutMode=mode;

    // The mode is in rebuildGrid()'s memo signature, so this re-lays the album out; the tiles'
    // paint policy follows the mode too (see ChatMessageImages_p::layoutMode). Then renegotiate
    // the bubble, exactly as setItems() does for a changed footprint: a different algorithm
    // routinely wants a different width.
    if (!pimpl->items.empty())
    {
        auto forMaxWidth=(chatContent()!=nullptr && chatContent()->maximumBubbleWidth()>0)
            ? chatContent()->maximumBubbleWidth()
            : DefaultMaxWidth;
        rebuildGrid(forMaxWidth);
        updateGeometry();
        if (chatContent()!=nullptr)
        {
            chatContent()->renegotiateBubbleWidth();
        }
    }
}

//--------------------------------------------------------------------------

AlbumLayoutMode ChatMessageImages::layoutMode() const
{
    return pimpl->layoutMode;
}

//--------------------------------------------------------------------------

void ChatMessageImages::setMinTileSize(int size)
{
    if (pimpl->minTileSize==size)
    {
        return;
    }
    pimpl->minTileSize=size;

    // QSS qproperty- values land at POLISH time, which can follow the first setItems() call --
    // invalidate the layout memo so rebuildGrid() cannot reuse a layout computed with the old
    // shrink floor / placeholder extent (see its layoutUnchanged check), then re-run the
    // negotiation now if there is already an album to redo.
    pimpl->lastLayoutForMaxWidth=-1;
    if (!pimpl->items.empty())
    {
        auto forMaxWidth=(chatContent()!=nullptr && chatContent()->maximumBubbleWidth()>0)
            ? chatContent()->maximumBubbleWidth()
            : DefaultMaxWidth;
        rebuildGrid(forMaxWidth);
        updateGeometry();
    }
}

//--------------------------------------------------------------------------

int ChatMessageImages::minTileSize() const noexcept
{
    return pimpl->minTileSize;
}

//--------------------------------------------------------------------------

void ChatMessageImages::setSmallImageFloor(int size)
{
    if (pimpl->smallImageFloor==size)
    {
        return;
    }
    pimpl->smallImageFloor=size;

    // Same idiom as setMinTileSize(): a QSS qproperty- lands at polish time, possibly after the
    // first setItems(), so invalidate the layout memo and redo the layout if there is an album.
    pimpl->lastLayoutForMaxWidth=-1;
    if (!pimpl->items.empty())
    {
        auto forMaxWidth=(chatContent()!=nullptr && chatContent()->maximumBubbleWidth()>0)
            ? chatContent()->maximumBubbleWidth()
            : DefaultMaxWidth;
        rebuildGrid(forMaxWidth);
        updateGeometry();
    }
}

//--------------------------------------------------------------------------

int ChatMessageImages::smallImageFloor() const noexcept
{
    return pimpl->smallImageFloor;
}

//--------------------------------------------------------------------------

void ChatMessageImages::setTileMaxUpscale(qreal maxUpscale)
{
    if (qFuzzyCompare(pimpl->tileMaxUpscale,maxUpscale))
    {
        return;
    }
    pimpl->tileMaxUpscale=maxUpscale;

    // Unlike minTileSize() above, this is a pure paint-time allowance (ChatMessageImageItem::
    // setMaxUpscale(), and only on its fallback paint path at that) -- it does not feed
    // albumLayout() at all, so the existing tiles can just be told directly, no re-layout needed.
    for (auto* tile : pimpl->tiles)
    {
        tile->setMaxUpscale(maxUpscale);
    }
}

//--------------------------------------------------------------------------

void ChatMessageImages::setMaxWidthRatio(qreal ratio)
{
    if (qFuzzyCompare(pimpl->maxWidthRatio,ratio))
    {
        return;
    }
    pimpl->maxWidthRatio=ratio;
    relayoutForCapChange();
}

//--------------------------------------------------------------------------

qreal ChatMessageImages::maxWidthRatio() const noexcept
{
    return pimpl->maxWidthRatio;
}

//--------------------------------------------------------------------------

void ChatMessageImages::setMaxBubbleWidth(int width)
{
    if (pimpl->maxBubbleWidth==width)
    {
        return;
    }
    pimpl->maxBubbleWidth=width;
    relayoutForCapChange();
}

//--------------------------------------------------------------------------

int ChatMessageImages::maxBubbleWidth() const noexcept
{
    return pimpl->maxBubbleWidth;
}

//--------------------------------------------------------------------------

void ChatMessageImages::relayoutForCapChange()
{
    // Same shape as setMinTileSize(): QSS qproperty- values land at polish time, which can follow
    // the first setItems(), so invalidate the memo and redo the album now if there is one. The
    // cap can change the album's footprint, hence the renegotiation too.
    pimpl->lastLayoutForMaxWidth=-1;
    if (!pimpl->items.empty())
    {
        auto forMaxWidth=(chatContent()!=nullptr && chatContent()->maximumBubbleWidth()>0)
            ? chatContent()->maximumBubbleWidth()
            : DefaultMaxWidth;
        rebuildGrid(forMaxWidth);
        updateGeometry();
        if (chatContent()!=nullptr)
        {
            chatContent()->renegotiateBubbleWidth();
        }
    }
}

//--------------------------------------------------------------------------

qreal ChatMessageImages::tileMaxUpscale() const noexcept
{
    return pimpl->tileMaxUpscale;
}

//--------------------------------------------------------------------------

void ChatMessageImages::startItemDrag(const QUuid& id, const QList<QUrl>& urls, const QString& sourceTag)
{
    // Same linear scan as updateItem() -- tiles are only recreated when the item count changes
    // (rebuildGrid()), so pimpl->tiles[i] is the right tile for pimpl->items[i] at any given time.
    for (size_t i=0;i<pimpl->items.size();++i)
    {
        if (pimpl->items[i].id()==id)
        {
            if (i<pimpl->tiles.size())
            {
                pimpl->tiles[i]->startDrag(urls,sourceTag);
            }
            return;
        }
    }
}

//--------------------------------------------------------------------------

void ChatMessageImages::clearContentSelection()
{
    if (pimpl->comment!=nullptr)
    {
        pimpl->comment->clearContentSelection();
    }
}

//--------------------------------------------------------------------------

QString ChatMessageImages::selectedText() const
{
    return (pimpl->comment!=nullptr) ? pimpl->comment->selectedText() : QString();
}

//--------------------------------------------------------------------------

bool ChatMessageImages::hasSelectableText() const
{
    // Deliberately does NOT call ensureComment() -- most albums carry no comment at all, and this
    // is a const query that must not allocate the widget just to answer "no text here".
    return pimpl->comment!=nullptr && pimpl->comment->hasSelectableText();
}

//--------------------------------------------------------------------------

void ChatMessageImages::setCopyable(bool enable)
{
    pimpl->commentCopyable=enable;
    if (pimpl->comment!=nullptr)
    {
        pimpl->comment->setCopyable(enable);
    }
}

//--------------------------------------------------------------------------

void ChatMessageImages::setMarkdownSource(bool enable)
{
    // kept for a comment widget created later, see ensureComment()
    pimpl->commentMarkdownSource=enable;
    if (pimpl->comment!=nullptr)
    {
        pimpl->comment->setMarkdownSource(enable);
    }
}

//--------------------------------------------------------------------------

ChatClipboardText ChatMessageImages::selectedClipboardText() const
{
    return (pimpl->comment!=nullptr) ? pimpl->comment->selectedClipboardText() : ChatClipboardText{};
}

//--------------------------------------------------------------------------

void ChatMessageImages::setOwnContextMenuEnabled(bool enable)
{
    pimpl->commentOwnContextMenu=enable;
    if (pimpl->comment!=nullptr)
    {
        pimpl->comment->setOwnContextMenuEnabled(enable);
    }
}

//--------------------------------------------------------------------------

void ChatMessageImages::selectText(const QString& text, int hintOffset)
{
    if (pimpl->comment!=nullptr)
    {
        pimpl->comment->selectText(text,hintOffset);
    }
}

//--------------------------------------------------------------------------

int ChatMessageImages::selectionStart() const
{
    return (pimpl->comment!=nullptr) ? pimpl->comment->selectionStart() : -1;
}

//--------------------------------------------------------------------------

bool ChatMessageImages::highlightText(const QString& text, int hintOffset)
{
    return (pimpl->comment!=nullptr) ? pimpl->comment->highlightText(text,hintOffset) : false;
}

//--------------------------------------------------------------------------

void ChatMessageImages::setTextHighlightFactor(qreal factor)
{
    if (pimpl->comment!=nullptr)
    {
        pimpl->comment->setTextHighlightFactor(factor);
    }
}

//--------------------------------------------------------------------------

QRect ChatMessageImages::textRect(const QString& text, int hintOffset) const
{
    if (pimpl->comment==nullptr)
    {
        return QRect{};
    }
    const auto rect=pimpl->comment->textRect(text,hintOffset);
    return rect.isNull() ? rect : QRect(pimpl->comment->mapTo(this,rect.topLeft()),rect.size());
}

//--------------------------------------------------------------------------

QString ChatMessageImages::linkAt(const QPoint& pos) const
{
    // Deliberately does NOT call ensureComment() -- same reasoning as hasSelectableText() above.
    if (pimpl->comment==nullptr)
    {
        return QString();
    }
    return pimpl->comment->linkAt(pimpl->comment->mapFrom(this,pos));
}

//--------------------------------------------------------------------------

int ChatMessageImages::bubbleWidthHint(int forMaxWidth)
{
    // The caption and the album are measured independently -- the caption's hint depends only on
    // its text and forMaxWidth, and the album's geometry never depends on the caption (a wider
    // caption only moves the centered block, see layoutChildren()) -- so the body simply asks
    // for the wider of the two.
    int commentWidth=0;
    if (!pimpl->commentText.isEmpty())
    {
        auto comment=ensureComment();
        comment->setChatContent(chatContent());
        commentWidth=comment->bubbleWidthHint(forMaxWidth);
    }

    rebuildGrid(forMaxWidth);

    auto width=std::max(pimpl->gridSize.width()+horizontalTotalMargin(this),commentWidth);
    return std::min(width,forMaxWidth);
}

//--------------------------------------------------------------------------

void ChatMessageImages::updateMaximumBubbleWidth()
{
    auto forMaxWidth=(chatContent()!=nullptr) ? chatContent()->maximumBubbleWidth() : DefaultMaxWidth;

    // This runs from AbstractChatMessageContent::setMaximumBubbleWidth(), i.e. immediately AFTER
    // the negotiation pass that asked bubbleWidthHint() for this album's own width and then sized
    // the bubble from it. Re-running the layout against that narrower number is not a refinement
    // but a different question ("how would this album look in a bubble this wide?"), and the
    // answer can differ: the album's width is not a fixed point of the layout. A height-bound
    // album comes back narrower than its budget, and albumLayout() scores its candidate
    // structures RELATIVE to the budget it is given (the per-image target area is an equal share
    // of the maxWidth x maxHeight box, and the width-shortfall term measures against maxWidth), so
    // offering it the narrower width as a new budget can make a different structure win -- and a
    // narrower album again. The bubble keeps the width it was already given, so the difference
    // would show up as a band of empty space beside the tiles. (The previous, row-based layout
    // had the same property for a different reason -- measured once at 381px -> 179px on a real
    // 8-image message -- which is why this rule predates the current algorithm.)
    //
    // So: keep the layout the negotiation settled on whenever it still fits, by re-running
    // rebuildGrid() against the budget it was computed for (which hits its layoutUnchanged memo,
    // leaving geometry untouched while still refreshing the tiles). Only a budget the album no
    // longer fits into is a real constraint change worth re-laying out for. The bubble then ends
    // up at exactly max(album width, whatever minimum the other sections impose -- see
    // ChatMessageBottom::bubbleWidthHint()'s narrow-body rule).
    if (pimpl->lastLayoutForMaxWidth>0 && pimpl->gridSize.width()<=forMaxWidth)
    {
        forMaxWidth=pimpl->lastLayoutForMaxWidth;
    }
    rebuildGrid(forMaxWidth);

    if (!pimpl->commentText.isEmpty())
    {
        auto comment=ensureComment();
        comment->setChatContent(chatContent());
        comment->updateMaximumBubbleWidth();
    }

    updateGeometry();
    layoutChildren();
}

//--------------------------------------------------------------------------

QRect ChatMessageImages::lastTextLineRect() const
{
    if (!commentShown(pimpl->comment))
    {
        // No caption -- the explicit exclusion for a caption-less album: keep today's full-width
        // row rather than overlaying onto the tiles themselves.
        return {};
    }

    auto rect=pimpl->comment->lastTextLineRect();
    if (!rect.isValid())
    {
        return {};
    }

    // Mirrors layoutChildren()'s own placement formula for the caption (cr.x(),
    // cr.y()+gridSize.height()) rather than reading pimpl->comment->x()/y(): this can run right
    // after bubbleWidthHint(), before layoutChildren() has necessarily re-run for the CURRENT
    // pass, so the comment's actual setGeometry() position may still be stale. contentsRect()'s
    // origin is safe to read regardless -- it comes from contentsMargins() alone, not from this
    // widget's (possibly not-yet-applied) size.
    auto cr=contentsRect();
    return rect.translated(cr.x(),cr.y()+pimpl->gridSize.height());
}

//--------------------------------------------------------------------------

void ChatMessageImages::updateChatMessage()
{
    if (pimpl->comment!=nullptr)
    {
        // setChatMessage() no longer reparents (and so no longer hides) the comment -- see
        // AbstractChatMessageChild::setChatMessage(). It stays the child of `this` that
        // ensureComment() created, so only its visibility still needs asserting here.
        pimpl->comment->setChatMessage(chatMessage());
        pimpl->comment->setVisible(!pimpl->commentText.isEmpty());
    }

    auto incoming=(chatMessage()!=nullptr) && chatMessage()->isIncoming();
    for (size_t i=0;i<pimpl->tiles.size() && i<pimpl->items.size();++i)
    {
        pimpl->tiles[i]->setItem(pimpl->items[i],incoming);
    }

    layoutChildren();
}

//--------------------------------------------------------------------------

QSize ChatMessageImages::sizeHint() const
{
    auto m=contentsMargins();

    int width=pimpl->gridSize.width();
    int height=pimpl->gridSize.height();
    if (commentShown(pimpl->comment))
    {
        auto commentSize=pimpl->comment->sizeHint();
        width=std::max(width,commentSize.width());
        height+=commentSize.height();
    }

    return QSize(width+m.left()+m.right(),height+m.top()+m.bottom());
}

//--------------------------------------------------------------------------

QSize ChatMessageImages::minimumSizeHint() const
{
    // The grid is already a hard size (from albumLayout(), no wrapping/eliding involved) and
    // the comment's own vertical policy is Fixed -- there is no smaller size this body could
    // usefully take, so the minimum is the same as the preferred size.
    return sizeHint();
}

//--------------------------------------------------------------------------

UISE_DESKTOP_NAMESPACE_END
