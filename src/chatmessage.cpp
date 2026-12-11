/**
@copyright Evgeny Sidorov 2022

This software is dual-licensed. Choose the appropriate license for your project.

1. The GNU GENERAL PUBLIC LICENSE, Version 3.0
     (see accompanying file [LICENSE-GPLv3.md](LICENSE-GPLv3.md) or copy at https://www.gnu.org/licenses/gpl-3.0.txt)
    
2. The GNU LESSER GENERAL PUBLIC LICENSE, Version 3.0
     (see accompanying file [LICENSE-LGPLv3.md](LICENSE-LGPLv3.md) or copy at https://www.gnu.org/licenses/lgpl-3.0.txt).

You may select, at your option, one of the above-listed licenses.

*/

/****************************************************************************/

/** @file uise/desktop/chatmessage.cpp
*
*  Defines ChatMessage.
*
*/

/****************************************************************************/

#include <algorithm>
#include <cstdlib>
#include <iostream>

#include <QPointer>
#include <QMouseEvent>
#include <QLabel>
#include <QLocale>
#include <QResizeEvent>
#include <QVariantAnimation>
#include <QGraphicsOpacityEffect>
#include <QEasingCurve>
#include <QPainter>
#include <QPainterPath>
#include <QTransform>
#include <QRectF>
#include <QStyleOption>
#include <QStyle>
#include <QSpacerItem>
#include <QBoxLayout>
#include <QTextLayout>

#include <uise/desktop/style.hpp>
#include <uise/desktop/avatarbutton.hpp>
#include <uise/desktop/ripple.hpp>
#include <uise/desktop/avatar.hpp>
#include <uise/desktop/icontextbutton.hpp>
#include <uise/desktop/checkbox.hpp>
#include <uise/desktop/utils/singleshottimer.hpp>
#include <uise/desktop/utils/chatgeometryprobe.hpp>
#include <uise/desktop/chatmessage.hpp>

// Written as the literal namespace, not the UISE_DESKTOP_NAMESPACE_BEGIN macro: lupdate cannot expand a macro-opened
// namespace, so it records tr() calls in this file under an unqualified context that does not
// match what moc (a real preprocessor) resolves at runtime -- translations for every string here
// would silently stay in English. Do not revert to the macro form. See task-localization-framework.md.
namespace uise {

namespace {

//! The vertical layout of a bubble's sections: they are never laid out in less than their own
//! natural height. A bubble is deliberately resized a few pixels SHORTER than that, to trim the
//! empty margin under the trailing section's last line (a negative m_bottomExtraHeight, see
//! AbstractChatMessageContent::setMaximumBubbleWidth()). A plain QBoxLayout takes such a shortfall
//! from its TALLEST items, whichever they are -- e.g. a reply block with a long quote, clipping its
//! last line. Here the shortfall runs past the bubble's bottom edge instead, so it only ever cuts
//! what is at the bottom of the trailing section.
class SectionsLayout : public QVBoxLayout
{
    public:

        using QVBoxLayout::QVBoxLayout;

        void setGeometry(const QRect& rect) override
        {
            auto r=rect;
            r.setHeight(std::max(r.height(),sizeHint().height()));
            QVBoxLayout::setGeometry(r);
        }
};

//! \a text broken into lines no wider than \a width, between words where possible and inside a word otherwise.
QString wrapText(QString text, const QFont& font, int width)
{
    text.replace(QLatin1Char('\n'),QLatin1Char(' '));

    QTextLayout layout(text,font);
    QTextOption option;
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout.setTextOption(option);

    QStringList lines;
    layout.beginLayout();
    for (auto line=layout.createLine(); line.isValid(); line=layout.createLine())
    {
        line.setLineWidth(width);
        lines.append(text.mid(line.textStart(),line.textLength()).trimmed());
    }
    layout.endLayout();

    return lines.join(QLatin1Char('\n'));
}

//! Slack subtracted from the negotiation budget in AbstractChatMessageContent::
//! updateBubbleWidth() before asking sections for their width hints, so a section's
//! own rounding/frame width never pushes the bubble a pixel or two past forMaxWidthIn.
constexpr int BubbleWidthSlack=10;

//! Off by default -- same idiom as LinkedListView's own llvDebugEnabled()
//! (src/linkedlistview.cpp), a different env var for a different subsystem. Set
//! UISE_CHAT_BUBBLE_CHECK to log to stderr whenever AbstractChatMessageContent::
//! setMaximumBubbleWidth()'s slack clamp or sizeHint()'s minimum-height floor actually changes
//! the outcome -- both are pure defensive backstops against a stale cached size hint (see their
//! own doc comments) that should never fire in a healthy negotiation pass, so a real hit is worth
//! knowing about without paying for a check on every ordinary build.
inline bool chatBubbleDebugEnabled() noexcept
{
    static const bool enabled=std::getenv("UISE_CHAT_BUBBLE_CHECK")!=nullptr;
    return enabled;
}

} // anonymous namespace

/***************************AbstractChatMessage******************************/

void AbstractChatMessage::detectMouseSelection(std::optional<bool> select)
{
    if (select)
    {
        setSelectDetectionBlocked(true);
        setSelected(select.value());
        return;
    }
    else if (topSeparator() && topSeparator()->underMouse())
    {
        return;
    }

    if (!isSelectDetectionBlocked())
    {
        if (!isSelected())
        {
            setSelectDetectionBlocked(true);
            setSelected(true);
            if (!isSelectionMode())
            {
                emit selectionModeRequested();
            }
        }
        else
        {
            setSelectDetectionBlocked(true);
            setSelected(false);
        }
    }
    else
    {
    }
}

//--------------------------------------------------------------------------

void AbstractChatMessage::ensureHighlightAnimation()
{
    if (m_highlightAnim!=nullptr)
    {
        return;
    }

    m_highlightHoldTimer=new SingleShotTimer(this);

    m_highlightAnim=new QVariantAnimation(this);
    connect(
        m_highlightAnim,
        &QVariantAnimation::valueChanged,
        this,
        [this](const QVariant& value)
        {
            setHighlightFactor(value.toReal());
        }
    );
}

//--------------------------------------------------------------------------

void AbstractChatMessage::setHighlightFactor(qreal value)
{
    m_highlightFactor=value;
    update(highlightRect());

    // The quoted-text tint (see startHighlight()) rides the very same hold+fade as the row flash.
    if (m_textHighlightSection!=TextHighlightSection::None)
    {
        auto* c=content();
        if (m_textHighlightSection==TextHighlightSection::Body)
        {
            if (c!=nullptr && c->body()!=nullptr)
            {
                c->body()->setTextHighlightFactor(value);
            }
        }
        else if (c!=nullptr && c->comment()!=nullptr)
        {
            c->comment()->setTextHighlightFactor(value);
        }
        if (value<=0.0)
        {
            m_textHighlightSection=TextHighlightSection::None;
        }
    }
}

//--------------------------------------------------------------------------

void AbstractChatMessage::startHighlight(const QString& quote, int quoteOffset)
{
    ensureHighlightAnimation();

    m_highlightHoldTimer->cancel();

    // QAbstractAnimation::stop() emits finished() as a side effect (see DropdownFrame's/
    // RippleOverlay's own animations for the same house pitfall) -- harmless here, nothing is
    // connected to m_highlightAnim's finished(), only its valueChanged() above.
    m_highlightAnim->stop();

    // A re-jump must not leave the PREVIOUS quote tinted if this one lives elsewhere (or is
    // absent) -- drop it first, then place the new one. setHighlightFactor(0) below would reach
    // only the section recorded last, so this is cleared explicitly while it still is.
    if (m_textHighlightSection!=TextHighlightSection::None)
    {
        setHighlightFactor(0.0);
    }

    if (!quote.isEmpty())
    {
        auto* c=content();
        if (c!=nullptr && c->body()!=nullptr && c->body()->highlightText(quote,quoteOffset))
        {
            m_textHighlightSection=TextHighlightSection::Body;
        }
        else if (c!=nullptr && c->comment()!=nullptr && c->comment()->highlightText(quote,quoteOffset))
        {
            m_textHighlightSection=TextHighlightSection::Comment;
        }
    }

    setHighlightFactor(1.0);

    // restart=true: a re-jump onto an already-highlighted (or fading) message always restarts
    // the hold from a full highlightHoldMs(), rather than firing at whatever point the first
    // jump's timer was already at.
    m_highlightHoldTimer->shot(
        static_cast<size_t>(qMax(0,m_highlightHoldMs)),
        [this]()
        {
            m_highlightAnim->setStartValue(1.0);
            m_highlightAnim->setEndValue(0.0);
            m_highlightAnim->setDuration(qMax(0,m_highlightFadeMs));
            m_highlightAnim->setEasingCurve(static_cast<QEasingCurve::Type>(m_highlightEasingCurveType));
            m_highlightAnim->start();
        },
        true
    );
}

//--------------------------------------------------------------------------

void AbstractChatMessage::clearHighlight()
{
    if (m_highlightHoldTimer!=nullptr)
    {
        m_highlightHoldTimer->cancel();
    }
    if (m_highlightAnim!=nullptr)
    {
        m_highlightAnim->stop();
    }
    setHighlightFactor(0.0);
}

//--------------------------------------------------------------------------

void AbstractChatMessage::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event)

    // Re-invoke the stylesheet's own frame painting explicitly -- required once a widget
    // overrides paintEvent(), same idiom as DropdownFrame::paintEvent()/FloatingDialogFrame::
    // paintEvent() (see either for the longer explanation). Without this, any current/future QSS
    // background/border rule on uise--AbstractChatMessage would silently stop rendering.
    QStyleOption opt;
    opt.initFrom(this);
    QPainter painter(this);
    style()->drawPrimitive(QStyle::PE_Widget,&opt,&painter,this);

    if (m_highlightFactor>0.0)
    {
        // Same opacity convention as RippleOverlay::paintEvent() (ripple.cpp): the colour's own
        // alpha, highlightOpacity's peak fraction, and the current fade factor all multiply
        // together, rather than one overriding the others.
        QColor c=m_highlightColor;
        c.setAlphaF(qBound(0.0,c.alphaF()*m_highlightOpacity*m_highlightFactor,1.0));
        painter.fillRect(highlightRect(),c);
    }
}

//--------------------------------------------------------------------------

bool AbstractChatMessageContent::event(QEvent* event)
{
    // Base first: by the time a LayoutRequest reaches here Qt has already run QLayout::
    // widgetEvent() on it, i.e. this bubble's inner layout is already re-activated and every
    // section's geometry is current -- only the bubble's OWN height is still whatever the last
    // negotiation resized it to.
    auto result=AbstractChatMessageChild::event(event);

    if (event->type()!=QEvent::LayoutRequest || !m_everNegotiated || m_inNegotiation)
    {
        return result;
    }

    // Hidden bubbles (a background tab, a page that is not current) are repaired on show --
    // ChatMessageContentWrapper::showEvent()/ChatMessage::showEvent(). Qt does not even deliver
    // the event to a hidden widget's layout, so a size compared here would be meaningless.
    if (!isVisible())
    {
        return result;
    }

    // Both are what setMaximumBubbleWidth() resized this bubble to; they only differ when some
    // section changed height afterwards without anybody re-measuring (see the declaration's doc
    // comment). In every healthy case this is the only cost: one comparison.
    if (sizeHint().height()==height())
    {
        m_autoRemeasureCount=0;
        return result;
    }

    // Bounded: if min/max constraints keep the two apart for good, every pass below posts yet
    // another LayoutRequest -- give up after a few attempts instead of chasing it forever.
    constexpr int MaxAutoRemeasures=3;
    if (m_autoRemeasureCount>=MaxAutoRemeasures)
    {
        return result;
    }
    ++m_autoRemeasureCount;

    if (chatBubbleDebugEnabled())
    {
        std::cerr << "CHAT-BUBBLE-DEBUG: LayoutRequest found bubble height " << height()
                   << " != sizeHint " << sizeHint().height() << ", re-negotiating (attempt "
                   << m_autoRemeasureCount << ")" << std::endl;
    }
    renegotiateBubbleWidth();

    return result;
}

//--------------------------------------------------------------------------

void AbstractChatMessageContent::updateBubbleWidth(int forMaxWidthIn)
{
    // Not a QScopeGuard: <QScopeGuard> would be one more include for a two-line job, and nothing
    // between here and the end of this function can return early or throw.
    struct NegotiationScope
    {
        bool& flag;
        explicit NegotiationScope(bool& f) : flag(f)
        {
            flag=true;
        }
        ~NegotiationScope()
        {
            flag=false;
        }
    } negotiationScope{m_inNegotiation};

    m_lastForMaxWidth=forMaxWidthIn;
    m_everNegotiated=true;

    // Before anything else this pass computes: ChatMessageBottom::bubbleWidthHint() (queried
    // later in this SAME pass, via the section loop below) reads isBubbleTransparent() to decide
    // whether the narrow-body widening and rowMinWidth floor apply at all, so the flag must
    // already reflect this pass' body/header/reply/reactions/editedDatetime before that call.
    updateBubbleTransparency();

    auto forMaxWidth=forMaxWidthIn-horizontalTotalMargin(this)-BubbleWidthSlack;

    // Populate the body-hint memo for THIS pass before querying any section -- bodyWidthHint()
    // (used by ChatMessageBottom::bubbleWidthHint() below, via the section loop) reuses it
    // instead of re-invoking body()->bubbleWidthHint(), which for some bodies (e.g.
    // ChatMessageImages::rebuildGrid()) is a full re-layout, not a cheap query.
    m_bodyWidthHintForMaxWidth=forMaxWidth;
    m_bodyWidthHint=(body()!=nullptr) ? body()->bubbleWidthHint(forMaxWidth) : 0;
    m_bodyWidthHintValid=true;

    // Same memoization for comment() -- besides sparing the section loop below a second
    // relayout, evaluateInlineBottom() (next) needs trailingSection()->lastTextLineRect() to
    // reflect what THIS pass just laid out, and trailingSection() prefers comment() over body()
    // whenever both exist.
    m_commentWidthHintForMaxWidth=forMaxWidth;
    m_commentWidthHint=(comment()!=nullptr) ? comment()->bubbleWidthHint(forMaxWidth) : 0;
    m_commentWidthHintValid=true;

    // Width hints of every other content section, measured BEFORE reactions(): the reaction
    // chips must not widen the bubble past this content (see ChatMessageReactions::
    // bubbleWidthHint()), so reactions() needs it up front. bottom() is left out -- its width
    // depends on the inline decision, which depends on the reactions -- and is measured in the
    // section loop below as before. The header/reply hints are plain measurements, so taking them
    // earlier than the loop does not change them.
    std::vector<int> sectionHints(m_sections.size(),-1);
    int contentWidthHint=0;
    for (size_t i=0; i<m_sections.size(); ++i)
    {
        auto* section=m_sections[i];
        if (section==static_cast<ChatMessageContentSection*>(reactions())
            || section==static_cast<ChatMessageContentSection*>(bottom()))
        {
            continue;
        }
        int hint;
        if (section==static_cast<ChatMessageContentSection*>(body()))
        {
            hint=m_bodyWidthHint;
        }
        else if (section==static_cast<ChatMessageContentSection*>(comment()))
        {
            hint=m_commentWidthHint;
        }
        else
        {
            hint=section->bubbleWidthHint(forMaxWidth);
        }
        sectionHints[i]=hint;
        contentWidthHint=std::max(contentWidthHint,hint);
    }

    // Same memoization for reactions() -- mandatory, not just an optimization: trailingSection()
    // prefers a non-empty reactions() over comment()/body(), so evaluateInlineBottom() (next)
    // needs THIS pass' bubbleWidthHint() call to have already run on it, exactly like comment()
    // above.
    m_reactionsWidthHintForMaxWidth=forMaxWidth;
    if (reactions()!=nullptr)
    {
        reactions()->setContentWidthHint(contentWidthHint);
        m_reactionsWidthHint=reactions()->bubbleWidthHint(forMaxWidth);
    }
    else
    {
        m_reactionsWidthHint=0;
    }
    m_reactionsWidthHintValid=true;

    // Decide whether the bottom row can be tucked into the trailing space of the last text line
    // -- must run AFTER body/comment are laid out (their lastTextLineRect() reflects this pass'
    // own wrap only right after bubbleWidthHint() ran) and BEFORE the section loop below, since
    // ChatMessageBottom::bubbleWidthHint() -- one of the sections queried there -- reads the
    // result via isBottomInline()/inlineBubbleWidth().
    evaluateInlineBottom(forMaxWidth);

    int widthHint=0;
    for (size_t i=0; i<m_sections.size(); ++i)
    {
        auto* section=m_sections[i];
        // Reuse the hints already measured above instead of calling bubbleWidthHint() a second
        // time in the same pass.
        int sectionWidthHint;
        if (sectionHints[i]>=0)
        {
            sectionWidthHint=sectionHints[i];
        }
        else if (section==static_cast<ChatMessageContentSection*>(reactions()))
        {
            sectionWidthHint=m_reactionsWidthHint;
        }
        else
        {
            sectionWidthHint=section->bubbleWidthHint(forMaxWidth);
        }
        if (sectionWidthHint>widthHint)
        {
            widthHint=sectionWidthHint;
        }
    }

    if (widthHint>forMaxWidth)
    {
        widthHint=forMaxWidth;
    }

    setMaximumBubbleWidth(widthHint);
    emit bubbleWidthUpdated();
}

//--------------------------------------------------------------------------

void AbstractChatMessageContent::evaluateInlineBottom(int forMaxWidth)
{
    m_bottomInline=false;
    m_inlineLineRect=QRect{};
    m_bottomNaturalSize=QSize{};
    m_inlineBubbleWidth=0;

    auto* b=bottom();
    auto* t=trailingSection();
    if (b==nullptr || t==nullptr)
    {
        return;
    }

    // Recorded for BOTH modes -- the row is manually placed either way, so this is the size it
    // is actually given (see ChatMessageContent::positionBottom()). placedSize(), not
    // naturalSize(): while isChipMode() this grows by the chip's own padding on every side, and
    // that padding must be reserved regardless of whether the row is CURRENTLY visible (it is
    // shown/hidden by ChatMessageContent::updateBottomVisibility()) or the bubble's size would
    // depend on that state.
    m_bottomNaturalSize=b->placedSize();

    auto line=t->lastTextLineRect();
    if (!line.isValid())
    {
        // Caption-less file/image body, an empty comment, or RTL text (see
        // ChatMessageTextBrowser::lastLineRect()'s own doc comment for the RTL exclusion) --
        // nothing to overlay the row onto, so it falls back to its own full-width row below.
        return;
    }
    // Recorded even when the row ends up NOT going inline: setMaximumBubbleWidth() needs it to
    // measure the trailing section's own dead space below this line, which ROW mode then pulls
    // the row's own Y and reserved height from (see setMaximumBubbleWidth()).
    m_inlineLineRect=line;

    if (!t->allowsInlineBottom())
    {
        // Measurement-only trailing line (a voice message's info line, an invitation card's
        // description line): m_inlineLineRect stays set above so setMaximumBubbleWidth() still
        // pulls the row up out of this section's own dead space, but the row itself keeps a line
        // of its own rather than being overlaid on top of text that must stay fully readable.
        return;
    }

    auto sz=m_bottomNaturalSize;
    if (sz.width()<=0)
    {
        return;
    }

    // Never widen past whatever ceiling ALREADY governs this section's own content on its own
    // terms (e.g. a text body's own, typically much smaller, qproperty-maxBubbleWidth) -- only
    // forMaxWidth (the negotiation's own, typically much larger, budget) would let a short
    // single-line message get pushed wider than that SAME text would ever be allowed to grow if
    // it needed to wrap instead. ownWidthCeiling() defaults to "no cap" for a section (e.g. an
    // image album) that has none of its own.
    auto ceiling=std::min(forMaxWidth,t->ownWidthCeiling());

    auto need=line.right()+1+b->inlineBottomGap()+sz.width();
    if (need>ceiling)
    {
        // Doesn't fit even at the applicable maximum -- fall back to a row below, exactly as a
        // too-wide body already falls back to being clamped to forMaxWidth.
        return;
    }

    m_bottomInline=true;
    m_inlineBubbleWidth=need;
}

//--------------------------------------------------------------------------

void AbstractChatMessageContent::rebuildSections()
{
    m_sections.clear();

    auto attach=[this](ChatMessageContentSection* section)
    {
        if (section==nullptr)
        {
            return;
        }
        section->setChatMessage(chatMessage());
        section->setChatContent(this);
        m_sections.push_back(section);
    };

    attach(m_senderHeader);
    attach(m_header);
    attach(m_reply);
    attach(m_body);
    attach(m_comment);
    attach(m_reactions);
    attach(m_bottom);
}

//--------------------------------------------------------------------------

bool AbstractChatMessageContent::renegotiateBubbleWidth()
{
    if (!m_everNegotiated)
    {
        // No real forMaxWidthIn to repeat yet -- see this function's own doc comment.
        return false;
    }
    updateBubbleWidth(m_lastForMaxWidth);
    return true;
}

//--------------------------------------------------------------------------

void AbstractChatMessageContent::updateBubbleTransparency()
{
    // body()==nullptr never happens in practice (every content type is constructed with one),
    // but this runs before the very first real negotiation pass too (see updateBubbleWidth()'s
    // new call to this), where body() may still be null.
    auto hint=(body()!=nullptr) && body()->isBubbleTransparentHint();

    // Every one of these is message-level state the body itself knows nothing about, and every
    // one forces the ordinary opaque bubble back on regardless of the body's own hint:
    //  - header() is exactly the forwarded marker (ChatMessage::buildForwardHeader() returns
    //    nullptr for a non-forwarded message) -- "Forwarded from ..." needs a background under it.
    //  - reply()!=nullptr: the quoted-reply block already carries its own tinted background;
    //    floating it with nothing behind it reads oddly.
    //  - a non-empty reactions() row -- the chips need somewhere to sit.
    //  - editedDatetime().isValid() is how "this message was edited" is expressed (there is no
    //    separate bool) -- see AbstractChatMessage::editedDatetime()'s own doc comment.
    //  - isContentSelected() -- the selection tint must remain visible.
    auto suppressed=header()!=nullptr
                     || reply()!=nullptr
                     || (reactions()!=nullptr && !reactions()->isEmpty())
                     || (chatMessage()!=nullptr && chatMessage()->editedDatetime().isValid())
                     || isContentSelected();

    auto transparent=hint && !suppressed;

    // Before the early return on purpose: a body built (or swapped in) after the cached state
    // was last updated must still learn it. Receivers filter no-op repeats themselves.
    if (body()!=nullptr)
    {
        body()->setBubbleTransparent(transparent);
    }

    if (transparent==m_bubbleTransparent)
    {
        return;
    }
    m_bubbleTransparent=transparent;
    applyBubbleTransparency(m_bubbleTransparent);
    emit bubbleTransparencyUpdated(m_bubbleTransparent);
}

//--------------------------------------------------------------------------

void AbstractChatMessageContent::setMaximumBubbleWidth(int width)
{
    m_maximumBubbleWidth=width;
    for (auto& section : m_sections)
    {
        section->updateMaximumBubbleWidth();
    }

    // MUST run before the anchors below are measured: it is what takes bottom() out of m_layout
    // (updateWidgets() puts it back on every rebuild), and sectionsBottom is read from the
    // layout's own sizeHint -- with the row still in it, that would be inflated by the row's own
    // height on the first pass after any rebuild, placing the row too low until something forced
    // a second pass. It reads only isBottomInline(), so it has no dependency on the anchors.
    updateBottomPlacement();

    // sectionsBottom below reads AbstractChatMessageChild::sizeHint() -- i.e. m_layout's own
    // aggregate size hint, which QBoxLayout caches PER CHILD in its own QWidgetItemV2 (the same
    // cache relayoutSections()'s own doc comment describes) -- while t->sizeHint() a few lines
    // down calls straight through to the trailing section, bypassing that cache entirely. The
    // section->updateMaximumBubbleWidth() loop above (e.g. a table pin/un-pin flipping
    // ChatMessageTextBrowser's reserved scrollbar band) can change a section's true size hint
    // without the layout's cached copy having caught up yet -- so without this, the two reads
    // below can disagree by exactly that delta, and the bottom row lands off by it.
    // refreshSectionHints() makes both reads come from the SAME up-to-date state, without
    // activating the layout or moving anything yet.
    refreshSectionHints();

    // A host row (ChatMessage::updateAvatarForced()) can ask this bubble to be at least as tall
    // as an adjacent avatar column via setMinimumBubbleHeight() -- see that method's own doc
    // comment. AbstractChatMessageChild::sizeHint().height() already includes whatever pad is
    // CURRENTLY applied (it is real space inside m_layout, not a number added on afterwards), so
    // subtracting the old m_avatarSyncPad back out recovers this bubble's true natural height
    // before deciding the new one. Done here, BEFORE sectionsBottom/lineBottom are read below,
    // so the whole rest of this method -- unaware that a pad even exists -- sees a layout whose
    // own sizeHint() already reflects it, exactly like any other change to a section's height.
    auto naturalHeight=AbstractChatMessageChild::sizeHint().height()-m_avatarSyncPad;
    auto newAvatarSyncPad=std::max(0,m_minimumBubbleHeight-naturalHeight);
    if (newAvatarSyncPad!=m_avatarSyncPad)
    {
        m_avatarSyncPad=newAvatarSyncPad;
        // applyAvatarSyncPad() (overridden by the concrete layout owner) is responsible for
        // invalidating its own layout so the sizeHint() read below already reflects the new pad.
        applyAvatarSyncPad(m_avatarSyncPad);
    }

    // The trailing section's height is FINAL now (its own updateMaximumBubbleWidth() just ran,
    // above). It does NOT follow that m_inlineLineRect (captured one pass earlier) is still
    // accurate for every document shape -- see the re-measurement below, right before it is used,
    // for the measured counter-example (an indented block) and why this is re-read rather than
    // trusted here.
    //
    // bottom() is NOT a layout item in either mode -- it is placed manually by positionBottom()
    // -- so the layout's own height covers everything EXCEPT the row, and both the row's Y and
    // whatever extra height it needs beyond that are computed here, from the same two anchors:
    // `lineBottom` (where the trailing text actually ends) and `sectionsBottom` (where the
    // layout's own content ends, i.e. including that section's dead space below its last line:
    // QTextDocument's bottom documentMargin plus descender space).
    auto* t=trailingSection();
    m_bottomExtraHeight=0;
    m_bottomY=0;
    if (m_bottom!=nullptr && t!=nullptr && !m_bottomNaturalSize.isEmpty())
    {
        // Both anchors are derived from SIZE HINTS, never from t->y()/t->height(): this runs
        // before the layout below has been re-activated, so the sections' actual geometry can
        // still be a pass behind, while their hints are always current.
        auto sectionsBottom=AbstractChatMessageChild::sizeHint().height()-contentsMargins().bottom();

        // Re-measure the trailing line HERE, after section->updateMaximumBubbleWidth() above has
        // already re-wrapped the document, rather than trusting m_inlineLineRect (captured one
        // pass earlier, inside evaluateInlineBottom()'s own bubbleWidthHint() call) to still
        // describe the CURRENT layout. The comment above this method's declaration claims re-
        // wrapping at the pinned width "reproduces an identical layout" -- true for lineWrapColumn
        // OrWidth, but ChatMessageTextBrowser::updateSize() actually re-lays the document out at
        // its freshly recomputed idealWidth(), and for a document containing an INDENTED block
        // (blockquote, list) that is not idempotent: the block's usable text width is textWidth
        // minus its own left margin, so a small width change can re-wrap it into more lines than
        // the pass evaluateInlineBottom() measured. When that happens t->sizeHint().height() grows
        // to include those lines while a stale m_inlineLineRect still points at the OLD last line,
        // inflating slack by exactly that height -- and m_bottomExtraHeight below is clamped to
        // -slack, so the bubble is shortened by precisely the newly-wrapped lines, clipping them
        // (traced from a real markdown-only clipping report; a plain message has no indented
        // blocks and converges in one wrap, which is why the symptom never showed there -- this
        // reasoning has not been confirmed against a live build, see the todo file this shipped
        // with for what to verify first). lastTextLineRect() is a cheap read of the layout already
        // computed above (see its own doc comment) -- not a second document layout pass, so this
        // costs nothing extra.
        // Falls back to m_inlineLineRect only when THIS read is itself invalid (a pinned wide
        // table reserving the horizontal scrollbar, RTL text, a code block/table cell -- see
        // lastLineRect()'s own doc comment) -- that condition does not depend on which pass
        // measured it, so reusing the earlier value there is exact, not an approximation. Only
        // this dead-space MEASUREMENT is refreshed; the inline-vs-row DECISION (m_bottomInline/
        // m_inlineBubbleWidth) stays exactly as evaluateInlineBottom() made it.
        auto currentLine=t->lastTextLineRect();
        const auto& lineRect=currentLine.isValid() ? currentLine : m_inlineLineRect;

        auto slack=lineRect.isValid()
            ? std::max(0,t->sizeHint().height()-(lineRect.bottom()+1))
            : 0;

        // Clamped against sectionsBottom itself -- t->sizeHint() and sectionsBottom both claim to
        // describe the SAME trailing section, but they are read through two different caches (see
        // this method's own doc comment above on why: t->sizeHint() bypasses m_layout's per-child
        // QWidgetItemV2 cache, sectionsBottom does not), and a body with its OWN nested layout
        // (e.g. ChatMessageFiles' file-row list plus caption) has a further cache layer inside it
        // that nothing here refreshes. When those disagree -- t->sizeHint() stale-HIGH relative to
        // what sectionsBottom actually reserved for it -- slack comes out inflated, lineBottom goes
        // negative, and (bug confirmed from a user report, no live repro to pin down which cache)
        // m_bottomExtraHeight below clamps to a large negative number, driving sizeHint() itself
        // negative and the bubble down to Qt's own zero-size floor -- a collapsed bubble. slack can
        // never legitimately exceed the real gap between sectionsBottom and the trailing line's own
        // bottom -- capping it there is a no-op whenever the two reads already agree (the ordinary
        // case) and only bites when one of them is stale.
        if (lineRect.isValid())
        {
            auto cappedSlack=std::min(slack,std::max(0,sectionsBottom-(lineRect.bottom()+1)));
            if (chatBubbleDebugEnabled() && cappedSlack!=slack)
            {
                std::cerr << "CHAT-BUBBLE-DEBUG: setMaximumBubbleWidth() capped inflated slack "
                           << slack << " -> " << cappedSlack
                           << " (sectionsBottom=" << sectionsBottom
                           << " lineRect.bottom()=" << lineRect.bottom()
                           << " t->sizeHint().height()=" << t->sizeHint().height() << ")"
                           << std::endl;
            }
            slack=cappedSlack;
        }

        auto lineBottom=sectionsBottom-slack;

        if (m_bottomInline)
        {
            // INLINE: sits ON the last line, its own bottom edge aligned with that line's,
            // nudged by inlineBottomYOffset -- it consumes the dead space rather than adding to
            // it, which is what keeps a fitting row from reintroducing a blank band.
            m_bottomY=lineBottom-m_bottomNaturalSize.height()+m_bottom->inlineBottomYOffset();
        }
        else
        {
            // ROW: on its own line BELOW the text -- measured from where the text actually ends
            // (lineBottom), not from the section's box, so the dead space is absorbed instead of
            // stacked on top of rowTopGap. That asymmetry (a big gap above the row, almost none
            // below) is exactly what this replaced.
            m_bottomY=lineBottom+m_bottom->rowTopGap();
        }

        // The bubble ends a fixed rowBottomPadding() below the row, in BOTH modes -- that one
        // property is the whole "space under the bottom row" knob (plus whatever bottom padding
        // uise--AbstractChatMessageContent itself carries, frequently 0).
        auto bottomEnd=m_bottomY+m_bottomNaturalSize.height()+m_bottom->rowBottomPadding();

        // Deliberately allowed to go NEGATIVE, unlike a plain shortfall: inline, the row sits
        // inside the trailing section's own dead space, so without trimming, the space left
        // under it is whatever that section's document margin happens to be (~8px) rather than
        // rowBottomPadding() -- the gap would differ between the two modes and be unadjustable
        // inline. Floored at -slack so the trim can only ever eat that EMPTY margin, never the
        // last line of text itself.
        m_bottomExtraHeight=std::max(bottomEnd-sectionsBottom,-slack);
    }

    updateGeometry();
    resize(sizeHint());

    // Guarantee m_layout has actually REPOSITIONED trailingSection() before positionBottom()
    // reads its geometry, rather than trusting resize() to have done it as a side effect --
    // resize() is a no-op (no QResizeEvent, no implicit layout activation) when the size didn't
    // change, which updateBottomPlacement() just above can cause on its own (moving bottom()
    // in/out of m_layout without the CONTENT's own overall size necessarily changing). invalidate()
    // before activate() is required, same idiom as ChatMessage::showEvent()'s identical pairing
    // (that method's own doc comment explains why: activate() alone returns immediately once
    // already activated).
    if (layout()!=nullptr)
    {
        layout()->invalidate();
        layout()->activate();
    }
    positionBottom();
}

//--------------------------------------------------------------------------

QSize AbstractChatMessageContent::sizeHint() const
{
    auto height=AbstractChatMessageChild::sizeHint().height()+m_bottomExtraHeight;

    // Floored at whatever this bubble's own manually-placed bottom row and forced minimum height
    // actually require -- a defensive backstop, not a normal-path computation: setMaximumBubbleWidth()
    // derives m_bottomExtraHeight from two independently-cached quantities (see its own doc comment
    // on sectionsBottom/t->sizeHint()/slack) that can, if one of them is stale, drive the sum above
    // negative -- observed as a bubble collapsing to a near-zero-height sliver (user report, no live
    // repro to confirm which cache went stale). Whatever the real cause, this bubble can never
    // legitimately be shorter than its own contents margins plus the bottom row it has to seat (in
    // BOTH placement modes -- see positionBottom()) plus whatever minimumBubbleHeight() the host has
    // asked for (setMinimumBubbleHeight(), e.g. to sync with an adjacent forced-visible avatar
    // column) -- so this floor only ever changes the result in the already-broken case; a healthy
    // negotiation pass' height already clears it.
    auto minHeight=contentsMargins().top()+contentsMargins().bottom();
    if (m_bottom!=nullptr && !m_bottomNaturalSize.isEmpty())
    {
        minHeight+=m_bottomNaturalSize.height()+m_bottom->rowBottomPadding();
    }
    minHeight=std::max(minHeight,m_minimumBubbleHeight);
    if (chatBubbleDebugEnabled() && height<minHeight)
    {
        std::cerr << "CHAT-BUBBLE-DEBUG: sizeHint() floored collapsed height "
                   << height << " -> " << minHeight
                   << " (m_bottomExtraHeight=" << m_bottomExtraHeight << ")" << std::endl;
    }
    height=std::max(height,minHeight);

    return QSize{m_maximumBubbleWidth+horizontalTotalMargin(this),height};
}

/***************************ChatSeparatorSection*****************************/

//--------------------------------------------------------------------------

class ChatSeparatorSection_p
{
    public:

        QFrame* content;

        QFrame* leftLine=nullptr;

        AvatarButton* button;
        //! Off until a caller that wires clicked() opts in: most sections (informational lines,
        //! the unread marker) have no action behind them and must not look pressable.
        bool clickable=false;

        QFrame* rightLine=nullptr;

        //! The text as set, without the line breaks of a wrapping section.
        QString text;
        int maxTextWidth=ChatSeparatorSection::DefaultMaxTextWidth;
        //! Until the first resize the width of the section means nothing, and the text wraps at maxTextWidth.
        bool resized=false;

        QFrame* makeHLine(QWidget* parent, const QString& name) const;
};

//--------------------------------------------------------------------------

QFrame* ChatSeparatorSection_p::makeHLine(QWidget* parent, const QString& name) const
{
    auto f=new QFrame(parent);
    f->setVisible(false);
    f->setObjectName(name);
    return f;
}

//--------------------------------------------------------------------------

ChatSeparatorSection::ChatSeparatorSection(QWidget* parent)
    : AbstractChatSeparatorSection(parent),
        pimpl(std::make_unique<ChatSeparatorSection_p>())
{
    auto mainL=Layout::horizontal(this);

    pimpl->content=new QFrame(this);
    pimpl->content->setObjectName("separatorSection");
    mainL->addWidget(pimpl->content);

    auto l=Layout::vertical(pimpl->content);

    pimpl->leftLine=pimpl->makeHLine(pimpl->content,"leftLine");
    l->addWidget(pimpl->leftLine,1);

    pimpl->button=new AvatarButton(pimpl->content);
    l->addWidget(pimpl->button,0,Qt::AlignCenter);

    pimpl->rightLine=pimpl->makeHLine(pimpl->content,"rightLine");
    l->addWidget(pimpl->rightLine,1);

    connect(
        pimpl->button,
        &AvatarButton::clicked,
        this,
        [this]()
        {
            if (pimpl->clickable)
            {
                emit clicked();
            }
        }
    );

    setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Fixed);

    // The lines of a wrapping section are measured with the label's font, which the style sheet sets later.
    pimpl->button->textLabel()->installEventFilter(this);

    // Applies the (non-clickable) default to the chip's ripple and cursor too.
    setClickable(pimpl->clickable);
}

//--------------------------------------------------------------------------

ChatSeparatorSection::~ChatSeparatorSection()
{}

//--------------------------------------------------------------------------

void ChatSeparatorSection::setClickable(bool enable)
{
    pimpl->clickable=enable;

    // The cursor goes on the CHIP (pimpl->button, which is also what clickableWidget() reports
    // and the only thing that ever emits clicked()), never on `this`: this section spans the full
    // width of the message row, so a pointing hand set here would also follow the mouse across the
    // empty space to the left and right of the chip -- advertising a click where nothing happens.
    // Qt propagates a widget's cursor to children that have none of their own, so the chip's
    // internal label/image inherit this without needing their own calls, and the section itself is
    // left with no cursor at all, i.e. inheriting the chat view's ordinary arrow.
    //
    // The chip's click ripple is the other click affordance, so it follows clickability: a chip with
    // no action behind it (e.g. an informational "You joined the chat" line) must not ripple.
    if (auto* ripple=pimpl->button->rippleOverlay())
    {
        ripple->setRippleEnabled(enable);
    }

    if (enable)
    {
        pimpl->button->setCursor(Qt::PointingHandCursor);
    }
    else
    {
        pimpl->button->unsetCursor();
    }
}

//--------------------------------------------------------------------------

bool ChatSeparatorSection::isClickable() const
{
    return pimpl->clickable;
}

//--------------------------------------------------------------------------

QWidget* ChatSeparatorSection::clickableWidget()
{
    return pimpl->button;
}

//--------------------------------------------------------------------------

void ChatSeparatorSection::setHLineVisible(bool enable)
{
    pimpl->leftLine->setVisible(enable);
    pimpl->rightLine->setVisible(enable);
}

//--------------------------------------------------------------------------

bool ChatSeparatorSection::isHLineVisible() const
{
    return pimpl->leftLine->isVisible();
}

//--------------------------------------------------------------------------

void ChatSeparatorSection::setText(const QString& text)
{
    pimpl->text=text;
    updateText();
}

//--------------------------------------------------------------------------

QString ChatSeparatorSection::text() const
{
    return pimpl->text;
}

//--------------------------------------------------------------------------

void ChatSeparatorSection::setMaxTextWidth(int width)
{
    pimpl->maxTextWidth=width;
    updateText();
}

//--------------------------------------------------------------------------

int ChatSeparatorSection::maxTextWidth() const noexcept
{
    return pimpl->maxTextWidth;
}

//--------------------------------------------------------------------------

bool ChatSeparatorSection::isTextWrapped() const
{
    return type()==QLatin1String(TypeInfo) || type()==QLatin1String(TypeFloor) || type()==QLatin1String(TypeBoundary);
}

//--------------------------------------------------------------------------

void ChatSeparatorSection::updateText()
{
    if (!isTextWrapped())
    {
        pimpl->button->setText(pimpl->text);
        return;
    }

    auto* label=pimpl->button->textLabel();
    // A name or a title in the sentence must not be read as rich text, which would also drop the line breaks.
    label->setTextFormat(Qt::PlainText);
    label->setAlignment(Qt::AlignCenter);

    int width=pimpl->maxTextWidth;
    if (pimpl->resized)
    {
        // a pixel or two for the rounding of the text metrics
        constexpr int Slack=2;
        const int available=this->width()
                            -horizontalTotalMargin(this)
                            -horizontalTotalMargin(pimpl->content)
                            -horizontalTotalMargin(pimpl->button)
                            -horizontalTotalMargin(label)
                            -Slack;
        width=std::min(width,available);
    }

    const auto wrapped=width>0 ? wrapText(pimpl->text,label->font(),width) : pimpl->text;
    if (wrapped!=pimpl->button->text())
    {
        pimpl->button->setText(wrapped);
        updateGeometry();
    }
}

//--------------------------------------------------------------------------

QSize ChatSeparatorSection::minimumSizeHint() const
{
    auto size=AbstractChatSeparatorSection::minimumSizeHint();
    if (isTextWrapped())
    {
        // The section must be able to get narrower than its lines are now, to wrap them again. With the width of the
        // pill as its minimum it would hold the whole message list that wide.
        size.setWidth(0);
    }
    return size;
}

//--------------------------------------------------------------------------

void ChatSeparatorSection::resizeEvent(QResizeEvent* event)
{
    AbstractChatSeparatorSection::resizeEvent(event);

    const bool first=!pimpl->resized;
    pimpl->resized=true;
    if (isTextWrapped() && (first || event->size().width()!=event->oldSize().width()))
    {
        updateText();
    }
}

//--------------------------------------------------------------------------

bool ChatSeparatorSection::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type()==QEvent::FontChange && watched==pimpl->button->textLabel() && isTextWrapped())
    {
        updateText();
    }
    return AbstractChatSeparatorSection::eventFilter(watched,event);
}

//--------------------------------------------------------------------------

void ChatSeparatorSection::setIconPath(WithPath path)
{
    pimpl->button->setAvatarPath(std::move(path));
}

//--------------------------------------------------------------------------

WithPath ChatSeparatorSection::iconPath() const
{
    return pimpl->button->avatarPath();
}

//--------------------------------------------------------------------------

void ChatSeparatorSection::setIconSource(std::shared_ptr<AvatarSource> source)
{
    pimpl->button->setAvatarSource(std::move(source));
}

//--------------------------------------------------------------------------

std::shared_ptr<AvatarSource> ChatSeparatorSection::iconSource() const
{
    return pimpl->button->avatarSource();
}

//--------------------------------------------------------------------------

void ChatSeparatorSection::setTailIcon(std::shared_ptr<SvgIcon> icon)
{
    pimpl->button->setTailSvgIcon(std::move(icon));
}

//--------------------------------------------------------------------------

std::shared_ptr<SvgIcon> ChatSeparatorSection::tailIcon() const
{
    return pimpl->button->tailSvgIcon();
}

/********************************ChatSeparator*******************************/

//--------------------------------------------------------------------------

ChatSeparator::ChatSeparator(QWidget* parent)
    : AbstractChatSeparator(parent)
{
    m_layout=Layout::vertical(this);
}

//--------------------------------------------------------------------------

void ChatSeparator::doInsertSection(AbstractChatSeparatorSection* section, int index)
{
    if (index>=0 && index<static_cast<int>(sectionCount()))
    {
        m_layout->insertWidget(index,section);
    }
    else
    {
        m_layout->addWidget(section);
    }
}

/*************************ChatMessageContent*******************************/

//--------------------------------------------------------------------------

ChatMessageContent::ChatMessageContent(QWidget* parent)
    : AbstractChatMessageContent(parent)
{
    m_layout=Layout::create<SectionsLayout>(this);
    setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Fixed);
}

//--------------------------------------------------------------------------

void ChatMessageContent::updateWidgets()
{
    // Must be idempotent -- setReply() can re-run this after setWidgets() already has (the
    // original single-shot version just kept appending and adding another trailing stretch).
    // QWidgetItem does not own its widget, so deleting the layout item only frees the item
    // (and any stretch spacer); the widget itself is untouched and stays our child, ready to be
    // re-added below. The setParent(this) that used to run here is guarded: taking a widget out
    // of a layout does not reparent it, so on every real call the parent already IS `this`, and
    // Qt does not short-circuit a same-parent setParent() -- it would run
    // QWidgetPrivate::inheritStyle() over the section's whole subtree for nothing.
    while (m_layout->count()>0)
    {
        auto item=m_layout->takeAt(0);
        if (item->widget()!=nullptr && item->widget()->parentWidget()!=this)
        {
            item->widget()->setParent(this);
        }
        delete item;
    }

    // Always index 0, ahead of every section -- recreated on every rebuild (the clearing loop
    // above just deleted the previous one, a QSpacerItem, along with everything else) at
    // whatever pad avatarSyncPad() currently reports, so a rebuild triggered by setReply()/
    // setComment() on an already-synced bubble does not silently drop back to zero pad until
    // the next negotiation pass happens to touch it again. See applyAvatarSyncPad()'s own doc
    // comment for what this space is for.
    m_avatarSyncSpacer=new QSpacerItem(0,avatarSyncPad(),QSizePolicy::Minimum,QSizePolicy::Fixed);
    m_layout->addSpacerItem(m_avatarSyncSpacer);

    // Qt::AlignLeft in every ordinary case -- see sectionAlignment() for the one exception (a
    // right-aligned transparent bubble) and why it exists.
    const auto align=sectionAlignment();

    // show() clears WA_WState_Hidden synchronously, so the very next sizeHint() counts this
    // section -- addWidget() alone leaves it hidden until a queued _q_showIfNotHidden when this
    // frame is already visible (e.g. setReply()/setComment() re-running this on a bubble already
    // on screen), and the bubble would be mis-measured until that queued show ran.
    //
    // Unconditional show() here too, exactly like header() below -- a rebuild triggered by
    // setSenderHeader()/setReply()/setComment() must NOT silently re-show a sender line the host
    // had hidden for a non-first-of-batch message; ChatMessage::updateSenderTitleVisible() (the
    // only place that toggles it) re-asserts the correct visibility right after any such rebuild,
    // the same obligation setReply()'s own doc comment already places on setSelected()/setSent().
    if (senderHeader()!=nullptr)
    {
        m_layout->addWidget(senderHeader(),0,align);
        senderHeader()->show();
    }
    if (header()!=nullptr)
    {
        m_layout->addWidget(header(),0,align);
        header()->show();
    }
    if (reply()!=nullptr)
    {
        m_layout->addWidget(reply(),0,align);
        reply()->show();
    }
    if (body()!=nullptr)
    {
        m_layout->addWidget(body(),0,align);
        body()->show();
    }
    if (comment()!=nullptr)
    {
        m_layout->addWidget(comment(),0,align);
        comment()->show();
    }
    if (reactions()!=nullptr)
    {
        m_layout->addWidget(reactions(),0,align);
        // setVisible(...), NOT the unconditional show() the other sections get above -- an
        // attached-but-empty reactions section (the common case, see
        // AbstractChatMessageReactions::isEmpty()'s own doc comment) must stay out of the
        // layout's effective sizeHint() until a reaction is actually set. setVisible(true) still
        // clears WA_WState_Hidden synchronously (same guarantee the comment above documents for
        // show()), so a non-empty section is still counted by the very next sizeHint().
        reactions()->setVisible(!reactions()->isEmpty());
    }
    if (bottom()!=nullptr)
    {
        m_layout->addWidget(bottom(),0,Qt::AlignLeft);
        bottom()->show();
        // A fresh build always lands bottom() in the layout -- no negotiation pass has run yet
        // to decide isBottomInline() -- so the tracked placement state must agree, regardless
        // of what it was before this rebuild (setReply()/setComment() can re-run this on a
        // bubble that was previously in inline mode).
        m_bottomInLayout=true;
        // The unconditional show() above must not win over an already-established transparent,
        // already-negotiated bubble -- setReply()/setComment() can re-run this on a bubble
        // that has already been negotiated once and is sitting there hidden.
        updateBottomVisibility();
    }
    m_layout->addStretch(1);
    Style::updateWidgetStyle(this);
}

//--------------------------------------------------------------------------

void ChatMessageContent::applyAvatarSyncPad(int pad)
{
    if (m_avatarSyncSpacer!=nullptr)
    {
        m_avatarSyncSpacer->changeSize(0,pad,QSizePolicy::Minimum,QSizePolicy::Fixed);
    }
    if (m_layout!=nullptr)
    {
        // changeSize() alone does not tell m_layout its own cached sizeHint is now stale --
        // AbstractChatMessageContent::setMaximumBubbleWidth() (the only caller) reads
        // AbstractChatMessageChild::sizeHint() (i.e. m_layout's own) right after this returns,
        // so it must already reflect the new pad.
        m_layout->invalidate();
    }
}

//--------------------------------------------------------------------------

void ChatMessageContent::updateBottomPlacement()
{
    auto* b=bottom();
    if (b==nullptr)
    {
        return;
    }

    // bottom() is never a layout item: it is manually placed by positionBottom() in BOTH modes.
    // Row mode used to keep it in m_layout, but then the trailing section's own dead space below
    // its last line (QTextDocument's bottom documentMargin plus descender space) stacked on top
    // of the row as pure padding, so the gap above it was far bigger than the one below -- and
    // the obvious fix, a negative top contents margin to pull it back up, does not work: Qt
    // clamps contentsRect to the widget's own rect, so the widget shrank while its contents were
    // squeezed and clipped instead of moving. Placing it explicitly (see
    // setMaximumBubbleWidth(), which computes bottomY(), and positionBottom(), which applies it)
    // controls both gaps directly, with no Qt margin quirks in the way.
    if (m_bottomInLayout)
    {
        // removeWidget() invalidates m_layout itself (no repolish, no reparent -- b stays a
        // child of `this` either way, just outside the layout from here on). It also does not
        // hide the widget, but show() matches updateWidgets()'s own idiom and keeps this robust.
        m_layout->removeWidget(b);
        m_bottomInLayout=false;
        b->show();
    }

    // bottom() is constructed BEFORE body() in whitemdesktop's doInit(), so in raw z-order the
    // body would paint over it now that the layout's vertical stacking no longer separates them.
    // Idempotent, so it costs nothing to reassert every pass.
    b->raise();

    // Zero in the ordinary case: the row's spacing is expressed as bottomY()/rowTopGap()/
    // rowBottomPadding() around a naturally-sized widget, never as margins inside it. (This is
    // also why no QSS rule may set `padding` on uise--ChatMessageBottom -- QSS padding lands on
    // this same widget's contentsMargins, and would then be double-counted against
    // naturalSize().) While isChipMode(), chipPadding() on every side instead -- that IS the
    // reserved space the chip's own rounded background paints into (see placedSize(), which grows
    // bottomNaturalSize()/bubbleWidthHint() by the exact same amount, so the row is never clipped
    // against the space this reserves).
    auto p=b->isChipMode() ? b->chipPadding() : 0;
    b->setContentsMargins(p,p,p,p);

    // Re-derive AFTER the chip-mode margins above -- a rebuild (updateWidgets()) or a negotiation
    // pass landing here can each change isChipMode()/isBubbleTransparent() without an intervening
    // other event, and the row must never be left hidden on stale state.
    updateBottomVisibility();
}

//--------------------------------------------------------------------------

void ChatMessageContent::positionBottom()
{
    auto* b=bottom();
    auto* t=trailingSection();
    if (b==nullptr || t==nullptr)
    {
        return;
    }

    auto sz=bottomNaturalSize();
    if (sz.isEmpty())
    {
        return;
    }

    auto cr=contentsRect();

    // MIRRORED for a right-aligned transparent bubble with an INLINE row (a sent emoji): the row
    // goes to the bubble's LEFT edge and the content to its right (sectionAlignment() does the
    // content half). The width the bubble reserves beside the content for this row is invisible
    // without a background behind it, so leaving it on the right would push the emoji that much
    // off the margin every other sent message lines up against -- see sectionAlignment()'s own
    // doc comment. In ROW mode (a sent caption-less image) nothing is reserved beside the content,
    // so the row stays right-aligned as in any other bubble.
    const bool mirrored=isBubbleTransparent() && isRightAligned() && isBottomInline();

    // A LEFT-aligned transparent bubble in ROW mode (a received caption-less image, or an emoji
    // line too wide to take the row beside it): the sender avatar sits to the left of this bubble
    // and the content is left-aligned against it (sectionAlignment()), so a right-aligned chip
    // would leave a blank, background-less gap between the avatar and the chip. The row goes hard
    // against the bubble's left edge instead. Inline mode is deliberately excluded: there the
    // row sits right after the last line of content (see below), not under it.
    const bool leftRow=isBubbleTransparent() && !isRightAligned() && !isBottomInline();

    // Otherwise right-aligned against the bubble in BOTH modes -- in row mode that reproduces
    // exactly what the old full-width row looked like (its own internal leading stretch pushed
    // the time to the bubble's right edge), and in inline mode it gives the common "long
    // paragraph, short last line" case the same right-edge alignment rather than hugging the end
    // of the text.
    // Mirrored, the row goes hard against the bubble's left edge and needs no safety net of its
    // own: cr.x() is both the position evaluateInlineBottom() sized the bubble for (it reserved
    // row + gap + line, with the content right-aligned into the remainder) and the leftmost
    // position that is not clipped by this bubble, so there is nothing a clamp could improve.
    // The same holds for leftRow: the bubble is at least placedSize().width() wide (see
    // ChatMessageBottom::bubbleWidthHint()), so cr.x() never clips the row.
    int x=(mirrored || leftRow) ? cr.x() : cr.right()+1-sz.width();
    if (isBottomInline() && !mirrored)
    {
        auto line=inlineLineRect();
        int minX=cr.x()+line.right()+1+b->inlineBottomGap();
        if (x<minX)
        {
            // Safety net -- evaluateInlineBottom() already guarantees cr's width fits both, so
            // this should never actually fire.
            x=minX;
        }
    }

    // bottomY() is measured in the same space as contentsRect()'s own origin (both start at this
    // widget's top-left plus its contents margins) -- see setMaximumBubbleWidth(), which derives
    // it from size hints alone so it is valid even before the layout has been re-activated. The
    // clamp is a floor/ceiling only; the reserved extra height means it should normally not bind.
    //
    // maxY CAN nevertheless fall below cr.y() during the first-show window, and qBound() ASSERTS
    // on an inverted range (min>max) rather than saturating -- so that transient must never reach
    // it. Measured sequence, from a probe that caught it twice at demo startup
    // (crY=4 crH=-4 szH=16 bottomY=69 hintH=-35):
    //  1. this bubble is negotiated while its sections are still hidden and therefore still
    //     reporting the bogus hints ChatMessageContentWrapper::showEvent() exists to correct (see
    //     its own doc comment) -- `slack` comes out far too large, m_bottomExtraHeight bottoms out
    //     at -slack, and sizeHint().height() goes NEGATIVE;
    //  2. resize(sizeHint()) in setMaximumBubbleWidth() clamps that to height 0, so contentsRect()
    //     is negative-height once this widget's own top margin is taken off it;
    //  3. Qt flushes the resize queued while the widget was hidden
    //     (QWidgetPrivate::sendPendingMoveAndResizeEvents(), from show_helper()) and that
    //     QResizeEvent reaches resizeEvent()/this function BEFORE the wrapper's showEvent() has
    //     run relayoutSections() -- i.e. while all of the above is still in force.
    // It self-corrects one step later: relayoutSections() -> renegotiateBubbleWidth() redoes the
    // whole negotiation against real hints. So pin the row to the top of the content rect here and
    // let that pass place it properly, rather than trying to make sense of garbage geometry.
    const int maxY=cr.bottom()+1-sz.height();
    const int y=(maxY<cr.y()) ? cr.y() : qBound(cr.y(),bottomY(),maxY);

    b->setGeometry(x,y,sz.width(),sz.height());
}

//--------------------------------------------------------------------------

void ChatMessageContent::resizeEvent(QResizeEvent* event)
{
    AbstractChatMessageContent::resizeEvent(event);
    positionBottom();
}

//--------------------------------------------------------------------------

void ChatMessageContent::clearContentSelection()
{
    if (header()!=nullptr)
    {
        header()->clearContentSelection();
    }
    if (reply()!=nullptr)
    {
        reply()->clearContentSelection();
    }
    if (body()!=nullptr)
    {
        body()->clearContentSelection();
    }
    if (comment()!=nullptr)
    {
        comment()->clearContentSelection();
    }
    if (reactions()!=nullptr)
    {
        reactions()->clearContentSelection();
    }
    if (bottom()!=nullptr)
    {
        bottom()->clearContentSelection();
    }
}

//--------------------------------------------------------------------------

void ChatMessageContent::setSelected(bool enable)
{
    rememberSelected(enable);
    // The one state change that does not itself run through a negotiation pass (every other
    // input to updateBubbleTransparency() -- edited/forwarded/reactions -- reaches it via
    // renegotiateBubbleWidth(), see the top of updateBubbleWidth()) -- so it is re-derived here
    // explicitly. AFTER rememberSelected() above, so isContentSelected() already reflects the new
    // value.
    updateBubbleTransparency();
    Style::setStyleProperty(this,"selected",enable);
    if (bottom())
    {
        bottom()->setSelected(enable);
    }
    if (senderHeader())
    {
        senderHeader()->setSelected(enable);
    }
    if (header())
    {
        header()->setSelected(enable);
    }
    if (reply())
    {
        reply()->setSelected(enable);
    }
    if (comment())
    {
        comment()->setSelected(enable);
    }
    if (reactions())
    {
        reactions()->setSelected(enable);
    }
}

//--------------------------------------------------------------------------

void ChatMessageContent::setSent(bool enable)
{
    rememberSent(enable);
    Style::setStyleProperty(this,"sent",enable);
    if (bottom())
    {
        bottom()->setSent(enable);
    }
    if (senderHeader())
    {
        senderHeader()->setSent(enable);
    }
    if (header())
    {
        header()->setSent(enable);
    }
    if (reply())
    {
        reply()->setSent(enable);
    }
    if (comment())
    {
        comment()->setSent(enable);
    }
    if (reactions())
    {
        reactions()->setSent(enable);
    }
}

//--------------------------------------------------------------------------

void ChatMessageContent::setRight(bool enable)
{
    // Repolish: chat.qss keys the bubble's tail corner radii on [right=...] (split off from
    // [sent=...], which now drives colour only -- see updateAlignment()/setAlignSent()), so a
    // side flip must actually re-match the stylesheet.
    Style::setStyleProperty(this,"right",enable);

    // A transparent bubble aligns its content on this flag (see sectionAlignment()) and mirrors an
    // inline bottom row (see positionBottom()). No-ops for an ordinary opaque bubble
    // (sectionAlignment() is Qt::AlignLeft either way, and positionBottom() right-aligns the row
    // either way for an opaque bubble), so this costs nothing on the overwhelmingly common path.
    applySectionAlignment();
    positionBottom();
}

//--------------------------------------------------------------------------

bool ChatMessageContent::isRightAligned() const
{
    return chatMessage()!=nullptr && chatMessage()->isRight();
}

//--------------------------------------------------------------------------

Qt::Alignment ChatMessageContent::sectionAlignment() const
{
    return (isBubbleTransparent() && isRightAligned()) ? Qt::AlignRight : Qt::AlignLeft;
}

//--------------------------------------------------------------------------

void ChatMessageContent::applySectionAlignment()
{
    if (m_layout==nullptr)
    {
        return;
    }

    const auto align=sectionAlignment();
    for (auto* section : sections())
    {
        // bottom() is not a layout item in either placement mode (updateBottomPlacement() takes
        // it out and positionBottom() places it by hand), so QLayout::setAlignment() would simply
        // not find it -- it is mirrored separately, in positionBottom().
        if (section==nullptr || section==static_cast<ChatMessageContentSection*>(bottom()))
        {
            continue;
        }
        // QLayout::setAlignment(QWidget*,...) invalidates the layout itself on a hit, so a change
        // here is picked up by the very next sizeHint()/activate() -- which for the transparency
        // path is the remainder of the negotiation pass this was called from (see
        // AbstractChatMessageContent::updateBubbleWidth(), which calls
        // updateBubbleTransparency() before measuring anything).
        m_layout->setAlignment(section,align);
    }
}

//--------------------------------------------------------------------------

void ChatMessageContent::applyBubbleTransparency(bool enable)
{
    // Repolish: chat.qss drops the background/border-radius rule for [transparent="true"] (see
    // light/chat.qss, dark/chat.qss) -- the same qproperty-repolish idiom setSelected()/setSent()/
    // setRight() already use above.
    Style::setStyleProperty(this,"transparent",enable);

    if (bottom()!=nullptr)
    {
        bottom()->setChipMode(enable);
        // Repolish the ROW, not this bubble -- chat.qss's own small rounded chip background is a
        // rule on uise--ChatMessageBottom[chip="true"], independent of this bubble's own
        // [transparent="true"].
        Style::setStyleProperty(bottom(),"chip",enable);
    }

    // On a right-aligned bubble the content and the row swap sides with transparency -- see
    // sectionAlignment(). A no-op on a left-aligned one.
    applySectionAlignment();

    // A flip either way can change whether the row should be visible right now (going
    // transparent no longer hides it, so this is just the idempotent re-assertion).
    updateBottomVisibility();
}

//--------------------------------------------------------------------------

void ChatMessageContent::updateBottomVisibility()
{
    auto* b=bottom();
    if (b==nullptr)
    {
        return;
    }
    // Always visible, for the opaque bubble and the transparent one alike (the transparent
    // bubble's chip used to appear on hover only; it is now permanent, since its space is
    // reserved regardless -- see AbstractChatMessageBottom::placedSize()). Kept as one place that
    // re-asserts visibility after the rebuild/negotiation paths that show() the row.
    b->setVisible(true);
}

//--------------------------------------------------------------------------

void ChatMessageContent::applyBottomPinned(bool /*enable*/)
{
    // The row is always visible now, so pinning no longer changes its visibility.
    updateBottomVisibility();
}

//--------------------------------------------------------------------------

void ChatMessageContent::updateChatMessage()
{
    connect(
        chatMessage(),
        &AbstractChatMessage::lastInBatchUpdated,
        this,
        &ChatMessageContent::updateLastInBatch
    );
    connect(
        chatMessage(),
        &AbstractChatMessage::firstInBatchUpdated,
        this,
        &ChatMessageContent::updateFirstInBatch
    );

    setRight(chatMessage()->isRight());
}

//--------------------------------------------------------------------------

void ChatMessageContent::updateFirstInBatch()
{
    Style::setStyleProperty(this,"first",chatMessage()->isFirstInBatch());
}

//--------------------------------------------------------------------------

void ChatMessageContent::updateLastInBatch()
{
    Style::setStyleProperty(this,"last",chatMessage()->isLastInBatch());
}

/*************************ChatMessageContentWrapper*************************/

ChatMessageContentWrapper::ChatMessageContentWrapper(QWidget* parent) : QFrame(parent)
{
}

//--------------------------------------------------------------------------

void ChatMessageContentWrapper::setContent(AbstractChatMessageContent* content)
{
    m_content=content;
    // Guarded: callers that built the content under AbstractChatMessage::contentParentWidget()
    // (i.e. under this wrapper) are already correct, and Qt does not short-circuit a same-parent
    // setParent() -- it would run QWidgetPrivate::inheritStyle() over the whole content subtree,
    // the single largest one in the message, for nothing.
    if (m_content->parentWidget()!=this)
    {
        m_content->setParent(this);
    }
    updatePosition();
    m_content->installEventFilter(this);
    updateGeometry();

    connect(
        m_content,
        &AbstractChatMessageContent::bubbleWidthUpdated,
        this,
        &ChatMessageContentWrapper::updatePosition
    );
}

//--------------------------------------------------------------------------

void ChatMessageContentWrapper::updatePosition()
{
    if (!m_content)
    {
        return;
    }

    m_content->resize(m_content->sizeHint());
    applyContentPosition();
}

//--------------------------------------------------------------------------

void ChatMessageContentWrapper::applyContentPosition()
{
    if (!m_content)
    {
        return;
    }

    auto cm=contentsMargins();

    // Bottom-, not top-aligned: this wrapper is stretched to #mainMessageFrame's row height,
    // which is max(bubble height, the avatar column's height) -- and ChatMessageAvatar paints the
    // bubble's tail at its OWN bottom edge (ChatMessageAvatar::tailPath()). A forced-visible
    // avatar (ChatMessage::updateAvatarForced(), the left-aligned-with-avatars case) is routinely
    // taller than a one-line bubble, so top-aligning the bubble here left the tail hanging below
    // the bubble's own bottom edge by exactly that difference. Bottom-aligning makes bubble
    // bottom == row bottom == tail bottom hold unconditionally; any slack from a taller avatar
    // column now falls above the bubble instead of below it.
    int y=std::max(cm.top(),height()-cm.bottom()-m_content->height());
    if (m_right)
    {
        m_content->move(width()-cm.right()-m_content->width(),y);
    }
    else
    {
        m_content->move(cm.left(),y);
    }
}

//--------------------------------------------------------------------------

bool ChatMessageContentWrapper::eventFilter(QObject *obj, QEvent *event)
{
    if (obj == m_content && event->type() == QEvent::Resize)
    {
        updatePosition();
        updateGeometry();
    }
    return QFrame::eventFilter(obj, event);
}

//--------------------------------------------------------------------------

void ChatMessageContentWrapper::resizeEvent(QResizeEvent *event)
{
    QFrame::resizeEvent(event);

    // Move-only: this wrapper is layout-managed by its parent, so it can be resized by that
    // parent's layout pass before m_content's own geometry has ever been set from a real
    // (non-default) width -- without this, the bubble is first positioned against Qt's default
    // 100px child geometry (a negative x for any wider bubble, i.e. clipped flush left) and only
    // catches up whenever something else happens to re-run updatePosition() later. Move-only
    // also keeps this handler re-entrancy-safe: it can never resize m_content, so it can never
    // trigger the Resize eventFilter above and loop back into this wrapper's own resizeEvent().
    applyContentPosition();
}

//--------------------------------------------------------------------------

void ChatMessageContentWrapper::showEvent(QShowEvent *event)
{
    QFrame::showEvent(event);

    // m_content's own body section (e.g. ChatMessageFiles) can report a bogus near-zero
    // sizeHint() while still hidden -- its rows are shown individually
    // (ChatMessageFiles::rebuildList()'s explicit row->show()), but the section widget itself
    // only gets its OWN internal layout activated by Qt on its first real show, which is when its
    // sizeHint() first becomes correct.
    //
    // That alone would self-correct once m_content's own m_layout (the QBoxLayout holding
    // header/reply/body/comment/bottom) is re-queried -- except QBoxLayout wraps each
    // addWidget()'d child in its own QWidgetItemV2, which caches that CHILD's size hint
    // SEPARATELY from the box layout's own aggregate cache. Invalidating the box layout alone
    // only clears the latter; the per-child item cache is only cleared when the CHILD ITSELF
    // calls updateGeometry() (QWidgetPrivate::updateGeometry_helper() explicitly invalidates the
    // QWidgetItem wrapping the widget in its parent's layout). Nothing else calls that for a
    // section whose true size only became known once it was shown, so the box layout keeps
    // reading each section's stale, pre-show item cache regardless of how many times it is
    // itself invalidated. Call updateGeometry() on every section explicitly rather than special-
    // casing body -- any section could in principle hit the same gap -- then invalidate the box
    // layout so its own aggregate cache is rebuilt from the now-fresh per-child values, and
    // finally re-apply the result via updatePosition() (m_content->resize(m_content->sizeHint())).
    // Runs once, on this wrapper's own first show, which is exactly when the whole subtree --
    // including every section -- has just been shown for real.
    //
    // Delegated to AbstractChatMessageContent::relayoutSections() (formerly inlined here as a
    // loop over m_content->layout()'s own items) so an inline bottom -- taken OUT of that layout
    // by ChatMessageContent::updateBottomPlacement() -- is still covered: relayoutSections()
    // walks m_content's sections() list instead of the layout's items, then re-applies the
    // inline bottom's position via positionBottom().
    if (m_content!=nullptr)
    {
        m_content->relayoutSections();
    }
    updatePosition();
}

//--------------------------------------------------------------------------

QSize ChatMessageContentWrapper::sizeHint() const
{
    if (m_content)
    {
        return m_content->sizeHint();
    }
    return QFrame::sizeHint();
}

/********************************ChatMessage*********************************/

//--------------------------------------------------------------------------

class ChatMessage_p
{
    public:

        QBoxLayout* layout;

        QFrame* bottomSpace;

        QFrame* separatorFrame;
        QBoxLayout* separatorLayout;

        QFrame* main=nullptr;
        QBoxLayout* mainLayout=nullptr;

        ChatMessageAvatar* avatarFrame;
        QFrame* avatarFramePlaceholder;

        //! Null until construct() runs -- contentParentWidget() is public and may be reached
        //! before then, so it must be able to tell "not built yet" from a real frame.
        ChatMessageContentWrapper* contentFrame=nullptr;
        QBoxLayout* contentLayout;

        //! Built lazily by ChatMessage::ensureSelector(), so null until multi-select mode is
        //! first entered on this message. Every read must be guarded.
        AbstractChatMessageSelector* selector=nullptr;

        //! Distinguishes this widget's very FIRST show (ChatMessage::showEvent()'s geometry repair
        //! always runs then) from every later one (repaired only on an actual mismatch) -- see
        //! that method's own doc comment. The flyweight list destroys and rebuilds scrolled-away
        //! messages rather than pooling them, so "this widget's first show" is exactly the
        //! per-message point that is guaranteed to need repairing; re-showing an already-settled,
        //! unchanged widget (e.g. switching back to a page that never changed while hidden) stays
        //! a no-op via the mismatch check instead of via this flag.
        bool firstShowSettled=false;

        //! Forces #mainMessageFrame's and this row's own layouts to actually apply their (already
        //! correct) size hints, bottom-up. invalidate() before activate() is required:
        //! QLayout::activate() returns immediately once already activated. Bottom-up because
        //! QLayout::activate() ends by calling its OWN parent widget's updateGeometry() --
        //! activating mainLayout clears #mainMessageFrame's cached QWidgetItemV2 hint inside
        //! `layout`, and activating `layout` in turn clears the row's own cached hint in the
        //! enclosing list view. Shared by ChatMessage::showEvent() and repairGeometry().
        void activateLayouts()
        {
            mainLayout->invalidate();
            mainLayout->activate();
            layout->invalidate();
            layout->activate();
        }
};

//--------------------------------------------------------------------------

ChatMessage::ChatMessage(QWidget* parent)
    : AbstractChatMessage(parent),
      pimpl(std::make_unique<ChatMessage_p>())
{
    pimpl->layout=Layout::vertical(this);
}

//--------------------------------------------------------------------------

ChatMessage::~ChatMessage()
{}

//--------------------------------------------------------------------------

void ChatMessage::construct()
{
    pimpl->separatorFrame=new QFrame(this);
    pimpl->separatorFrame->setObjectName("separatorFrame");
    pimpl->separatorLayout=Layout::vertical(pimpl->separatorFrame);
    pimpl->separatorFrame->setVisible(false);
    pimpl->layout->addWidget(pimpl->separatorFrame);

    pimpl->main=new QFrame(this);
    pimpl->layout->addWidget(pimpl->main);
    pimpl->main->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Fixed);

    pimpl->main->setObjectName("mainMessageFrame");
    pimpl->mainLayout=Layout::horizontal(pimpl->main);

    // Selector is built on demand, see ensureSelector().

    pimpl->avatarFrame=new ChatMessageAvatar(pimpl->main);
    pimpl->avatarFrame->setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Preferred);
    pimpl->avatarFrame->avatar()->setVisible(false);

    // Clickable affordance -- AvatarWidget emits clicked() only while clickable, and (unlike
    // ChatSeparatorSection::setClickable()) does not set the cursor itself. Wired unconditionally:
    // while the avatar is hidden it cannot be clicked or hovered anyway.
    pimpl->avatarFrame->avatar()->setClickable(true);
    pimpl->avatarFrame->avatar()->setCursor(Qt::PointingHandCursor);
    connect(
        pimpl->avatarFrame->avatar(),
        &AvatarWidget::clicked,
        this,
        &AbstractChatMessage::avatarClicked
    );

    // ChatMessageAvatar owns the forced-geometry knobs (qproperty-forcedAvatarSize /
    // -forcedAvatarMargin, plus avatarBottomOffset which is the other half of the column's
    // height) but knows nothing about the row that has to act on them -- the column width, and
    // the bubble's minimum height, are both this class' business -- so it announces a change
    // instead of reaching back. Made BEFORE this method's trailing ensurePolished(), so even the
    // very first polish is covered.
    //
    // QUEUED, deliberately: the emitter is a qproperty writer running inside QStyleSheetStyle::
    // polish(), and the order in which that applies the qproperty-* of a single rule is
    // unspecified -- a direct connection would re-derive from a half-applied rule (new
    // forcedAvatarSize, stale avatarBottomOffset, and the two are added together to get the
    // column height that setMinimumBubbleHeight() below keys on). Same deferral, and the same
    // reason, as changeEvent()'s singleShot(0). No recursion: updateAvatarForced() writes
    // avatarSize and the frame widths, never these three.
    connect(
        pimpl->avatarFrame,
        &ChatMessageAvatar::forcedAvatarGeometryChanged,
        this,
        [this](){updateAvatarForced();},
        Qt::QueuedConnection
    );

    pimpl->avatarFramePlaceholder=new QFrame(pimpl->main);
    pimpl->avatarFramePlaceholder->setObjectName("avatarFrame");
    pimpl->avatarFramePlaceholder->setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Preferred);

    pimpl->contentFrame=new ChatMessageContentWrapper(pimpl->main);

    pimpl->bottomSpace=new QFrame(this);
    pimpl->bottomSpace->setObjectName("bottomSpace");
    pimpl->layout->addWidget(pimpl->bottomSpace);
    pimpl->bottomSpace->setVisible(false);

    setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Fixed);

    // A widget's size hint is only meaningful after QStyle::polish() has applied the QSS
    // geometry rules (min/max-width, padding, ...) -- ensurePolished() is what actually
    // guarantees that, recursing into every descendant built above and marking each polished
    // exactly once (QWidgetPrivate::polished), unlike Style::updateWidgetStyle() which is
    // neither recursive nor idempotent. This is what makeMessage() (chatmessagesview.ipp) relies
    // on before it reads bubbleOuterWidth()/minimumWidth()/maximumWidth() off this widget.
    ensurePolished();
}

//--------------------------------------------------------------------------

QRect ChatMessage::highlightRect() const
{
    // Anchored on #mainMessageFrame's own geometry rather than rect() minus a computed offset,
    // so this stays correct whether or not #separatorFrame is currently visible, and skips this
    // row's own "margin-top: 2px" QSS band (chat.qss) so the highlight never bleeds into the
    // previous message.
    QRect r=pimpl->main->geometry();
    if (pimpl->bottomSpace->isVisible())
    {
        r=r.united(pimpl->bottomSpace->geometry());
    }
    return QRect{0,r.top(),width(),r.height()};
}

//--------------------------------------------------------------------------

void ChatMessage::updateTopSeparator()
{
    bool sepVisible=topSeparator()!=nullptr;
    pimpl->separatorFrame->setVisible(sepVisible);
    if (sepVisible)
    {
        pimpl->separatorLayout->addWidget(topSeparator());

        // QLayout::addWidget() on an already-visible parent (separatorFrame, just shown above,
        // is one for any message that's already on screen) only auto-shows the new child via a
        // QUEUED invocation -- see qt-layout-queued-autoshow-gotcha. Until the next event-loop
        // turn the separator stays isHidden()/isEmpty(), so it contributes zero to this
        // message's sizeHint(). Harmless for a message built while still hidden (the normal
        // parent-show cascade shows it synchronously), but for an ALREADY-DISPLAYED message
        // retroactively gaining a top separator -- exactly what prepending older messages does
        // when it shifts date-group boundaries -- this made resizeList() undersize m_llist by
        // one separator's height for the rest of that turn, and the correction that showed up a
        // turn later (via a posted LayoutRequest reaching relayout()) had no paired
        // compensateSizeChange() call to keep the scroll-anchor's screen position steady:
        // exactly the "view creeps up a few pixels after a history prefetch" symptom.
        topSeparator()->show();
    }
}

//--------------------------------------------------------------------------

void ChatMessage::ensureSelector()
{
    if (pimpl->selector!=nullptr)
    {
        return;
    }

    pimpl->selector=makeWidget<AbstractChatMessageSelector,ChatMessageSelector>(pimpl->main);
    connect(
        pimpl->selector,
        &AbstractChatMessageSelector::toggled,
        this,
        [this](bool checked)
        {
            setSelected(checked);
        }
    );
    // Explicit hide BEFORE it enters the layout: QBoxLayout auto-shows a child it adopts unless
    // the child was explicitly hidden, and the caller decides visibility right after this.
    pimpl->selector->setVisible(false);

    // Adopt the current selection state: setSelected() is public and does not require selection
    // mode, so a message can already be selected by the time its selector first gets built.
    pimpl->selector->blockSignals(true);
    pimpl->selector->setChecked(isSelected());
    pimpl->selector->blockSignals(false);

    // Same slot updateContent() would have put it in -- first when the selector sits on the
    // left, last otherwise.
    if (isSelectorOnLeft())
    {
        pimpl->mainLayout->insertWidget(0,pimpl->selector);
    }
    else
    {
        pimpl->mainLayout->addWidget(pimpl->selector);
    }
}

//--------------------------------------------------------------------------

void ChatMessage::updateSelectionMode()
{
    if (isSelectionMode())
    {
        ensureSelector();
    }
    if (pimpl->selector!=nullptr)
    {
        pimpl->selector->setVisible(isSelectionMode());
        if (!isSelectionMode())
        {
            pimpl->selector->blockSignals(true);
            pimpl->selector->setChecked(false);
            pimpl->selector->blockSignals(false);
        }
    }
    // Selector insertion/removal above narrows/widens contentFrame via mainLayout, and
    // ChatMessageContentWrapper::resizeEvent() now repositions the bubble synchronously as soon
    // as that layout pass reaches it, so no deferred re-run is needed here.
    pimpl->contentFrame->updateGeometry();
    pimpl->main->updateGeometry();
}

//--------------------------------------------------------------------------

void ChatMessage::updateSelection()
{
    content()->setSelected(isSelected());
    pimpl->avatarFrame->setSelected(isSelected());

    // Null unless multi-select mode was entered on this message, which is the only way it could
    // have become selected in the first place.
    if (pimpl->selector!=nullptr)
    {
        pimpl->selector->blockSignals(true);
        pimpl->selector->setChecked(isSelected());
        pimpl->selector->blockSignals(false);
    }
}

//--------------------------------------------------------------------------

void ChatMessage::updateLastInBatch()
{
    pimpl->avatarFrame->setLastInBatch(isLastInBatch());
    pimpl->bottomSpace->setVisible(isLastInBatch());

    // Unlike updateFirstInBatch()'s "last" style property below, #bottomSpace is real row
    // height (a QSS min/max-height frame added to pimpl->layout, see construct()), not a paint-
    // only flag -- toggling its visibility changes this row's true sizeHint(). Without this,
    // that change only reaches LinkedListView's cached QWidgetItemV2 hint via a later posted
    // QEvent::LayoutRequest, which is too late for FlyweightListView_p::compensateSizeChange()
    // to see this row's grown height while the view is still recorded as at-end (m_atEnd) --
    // exactly the case when THIS row is also the last row in the whole list (e.g. an invitation
    // message arriving as the final message: it settles in a single layout pass, unlike a text
    // bubble's document rewrap or a file/image row's async thumbnail, neither of which
    // incidentally re-enters resizeList() afterwards). The result was the view staying scrolled
    // exactly bottomSpace's height past the true end, i.e. the last bubble flush against the
    // viewport with no gap. updateGeometry() here makes the size change visible synchronously,
    // in the same turn adjustMessageList() runs in.
    updateGeometry();

    // Only the last message of a batch carries the avatar (it is the one with the tail), and a
    // message stops being last as soon as the same sender's next one arrives -- so this has to be
    // re-derived here too, not just when the alignment changes.
    updateAvatarForced();

    // No repolish of `this` here: chat.qss puts qproperty-selectorPositionLeft on
    // uise--AbstractChatMessage, and a repolish would re-apply that default over any
    // programmatic setSelectorOnLeft() -- and no QSS rule keys on [last=...] on this widget
    // itself anyway (only on the content bubble and the avatar, both updated separately above).
    setProperty("last",isLastInBatch());
}

//--------------------------------------------------------------------------

void ChatMessage::updateAvatarForced()
{
    // The two size inputs below (forcedAvatarSize/forcedAvatarMargin) are QSS-supplied and are
    // only ever READ here, never written -- so unlike avatarSize (see changeEvent()) a repolish
    // can only restore them, and the single thing that must hold is that a polish has already
    // happened before the first read, or this would silently run on the C++ Default* fallbacks
    // forever. construct()'s own trailing ensurePolished() already guarantees that on every path
    // today, but that is an ordering this method has no way to check; asserting it here makes it
    // true by construction instead, and costs nothing -- Qt guards ensurePolished() with
    // QWidgetPrivate::polished, so every call after the first is a no-op.
    pimpl->avatarFrame->ensurePolished();

    // alignSent() is checked regardless of THIS message's own direction(): ChatMessagesView::
    // makeMessage()/applyAlignSentToMessages() set it uniformly on every message, Sent or
    // Received, so it reads as "the view currently puts own messages on the left too".
    bool leftAligned=(alignSent()==AlignSent::Left);

    // senderAvatarsAlways() (group chats) forces an INCOMING batch's avatar visible regardless of
    // leftAligned -- but an own message has no avatar of its own to show in always-mode (see
    // AbstractChatMessage::setSenderAvatarsAlways()'s doc comment), so avatarShown below gates on
    // isIncoming() too, deliberately split from avatarsForced.
    //
    // avatarsForced drives the strips' geometry and is itself uniform across every message in the
    // chat; how that total is SPLIT between the two strips then varies per row (see below), but
    // their sum does not. That invariant is load-bearing: ChatMessagesView::
    // applyAlignSentToMessages()/applySenderAvatarsAlwaysToMessages() sample
    // m_messageBubbleOuterWidth -- which bubbleOuterWidth() reports as exactly that sum -- from one
    // arbitrary message, and rely on every other row agreeing with it.
    bool avatarsForced=leftAligned || senderAvatarsAlways();
    bool avatarShown=isLastInBatch()
                     && (leftAligned || (senderAvatarsAlways() && isIncoming()));

    setAvatarVisible(avatarShown);

    // Width tracks avatarsForced, NOT the per-row visibility above -- every bubble in a batch must
    // keep the same inset, including the ones whose own avatar is suppressed (mid-batch rows).
    auto forcedSize=pimpl->avatarFrame->forcedAvatarSize();
    auto wideColumn=avatarsForced ? (forcedSize+2*pimpl->avatarFrame->forcedAvatarMargin())
                                  : ChatMessageAvatar::DefaultAvatarSize;

    // Which of the two strips is the one that can actually hold an avatar on THIS row.
    // updateAlignment() puts avatarFrame on the LEFT of a left-aligned (incoming, or
    // everything-left) row and on the RIGHT of a right-aligned (own) one, with
    // avatarFramePlaceholder mirroring it on the opposite side.
    //
    // In senderAvatarsAlways() mode with own messages still on the right, only INCOMING batches
    // ever get an avatar (see avatarShown above) -- so on an OUTGOING row the avatarFrame, sitting
    // against the right edge, can never hold anything, and reserving the full forced width there
    // renders as a blank band beside every sent bubble that a personal chat does not have.
    // Give whichever strip can never show an avatar the narrow default, and the opposite (mirror)
    // strip the wide one, so the SUM is identical on every row: bubbleOuterWidth() reports exactly
    // that sum, and applyAlignSentToMessages()/applySenderAvatarsAlwaysToMessages() sample
    // m_messageBubbleOuterWidth from ONE arbitrary message on the assumption that every other row
    // agrees with it.
    auto frameWidth=wideColumn;
    auto placeholderWidth=wideColumn;
    if (senderAvatarsAlways() && !leftAligned)
    {
        // Only the LEFT-hand strip can ever carry an avatar in this mode, on either kind of row --
        // so it stays wide and the right-hand one narrows, on BOTH, keeping the sum equal.
        // isRight() is exactly "this row's avatarFrame is the right-hand strip": false for every
        // received message, true for an own message while sent messages sit on the right.
        frameWidth=isRight() ? ChatMessageAvatar::DefaultAvatarSize : wideColumn;
        placeholderWidth=isRight() ? wideColumn : ChatMessageAvatar::DefaultAvatarSize;
    }

    // The image itself only ever renders in the frame, and only while avatarShown -- sizing it to
    // a strip that is deliberately narrow here would be meaningless, so it follows frameWidth.
    auto avatarSize=(frameWidth==wideColumn && avatarsForced)
                        ? forcedSize
                        : ChatMessageAvatar::DefaultAvatarSize;

    pimpl->avatarFrame->setAvatarSize(avatarSize);
    pimpl->avatarFrame->setFixedWidth(frameWidth);
    pimpl->avatarFramePlaceholder->setFixedWidth(placeholderWidth);

    // ChatMessageAvatar paints the tail at the avatar COLUMN's own bottom edge, and that column
    // (forcedAvatarSize + avatarBottomOffset tall) can be taller than a short bubble -- ask the
    // bubble to reserve the shortfall as blank space at its OWN top (see
    // AbstractChatMessageContent::setMinimumBubbleHeight()'s own doc comment) rather than
    // leaving the tail to hang below it. Only while the avatar image is actually forced visible
    // (isAvatarVisible(), just settled above) -- avatarFrame's own sizeHint() collapses once
    // its avatar child is hidden (not last-in-batch, or right-aligned), so there is nothing to
    // sync against then and this bubble's height should be purely its own again.
    //
    // At the values chat.qss ships this is normally a NO-OP for text bubbles, and deliberately
    // so: the column is sized to come out no taller than a one-line bubble (see the invariants
    // on ChatMessageAvatar::forcedAvatarSize), because any shortfall reserved here reads as a
    // bigger gap in front of the last message of every batch, not as "this bubble is a little
    // taller". What this call still covers is a host that retunes the column upwards --
    // qproperty-forcedAvatarSize or -avatarBottomOffset raised, or a smaller chat font making
    // bubbles shorter -- where the alternative is a tail hanging below the bubble it belongs to.
    if (content()!=nullptr)
    {
        auto minHeight=isAvatarVisible() ? pimpl->avatarFrame->sizeHint().height() : 0;
        content()->setMinimumBubbleHeight(minHeight);
    }
}

//--------------------------------------------------------------------------

void ChatMessage::changeEvent(QEvent* event)
{
    AbstractChatMessage::changeEvent(event);

    // A RELOADED stylesheet (e.g. auto-following an OS colour-theme change, Style::instance().
    // applyStyleSheet(true)) can carry new qproperty-forcedAvatarSize/-forcedAvatarMargin values.
    // Those normally reach this row through ChatMessageAvatar::forcedAvatarGeometryChanged()
    // (connected in construct()), but that signal fires only when the value actually CHANGES --
    // a repolish re-applying the same value is silent. So both paths are needed, and neither is
    // redundant: the signal covers a changed knob, this re-asserts the forced geometry on every
    // full restyle.
    //
    // This is NOT what keeps avatarSize intact across avatarFrame's own repolishes: those
    // (ChatMessageAvatar::setSelected()/setSent()) never send StyleChange to this row at all.
    // That holds only because no stylesheet sets qproperty-avatarSize -- see that Q_PROPERTY's
    // own doc comment.
    //
    // Deferred via singleShot(0): a mass repolish walks the WHOLE widget tree, and whether this
    // row's own StyleChange fires before or after avatarFrame's own qproperty writers have run is
    // an unspecified ordering internal to Qt's style-sheet engine -- posting this for the next
    // event-loop turn guarantees every repolish this pass triggers (avatarFrame's included) has
    // already landed before updateAvatarForced() re-asserts the forced value over it. `this` as
    // the context object is the usual Qt guard against the row being destroyed before it fires.
    if (event->type()==QEvent::StyleChange)
    {
        QTimer::singleShot(0,this,[this](){updateAvatarForced();});
    }
}

//--------------------------------------------------------------------------

void ChatMessage::paintEvent(QPaintEvent* event)
{
    AbstractChatMessage::paintEvent(event);

    // Pre-fill the bubble/tail seam UNDER the children (a parent paints before its children).
    // At a fractional device pixel ratio the pixel straddling the bubble|tail-column boundary
    // belongs to whichever of the two is on the left: for a sent bubble that is the bubble, whose
    // antialiased QSS edge covers it only partially, and the tail widget's own clip starts a
    // pixel later -- so ChatMessageAvatar::tailPath()'s EdgeOvershoot cannot reach it and the
    // wallpaper shows through as a hairline. Painting tail-coloured pixels beneath makes that
    // partial coverage blend bubble colour over bubble colour instead of over the wallpaper.
    // Cheap checks first: rows without a tail (the vast majority) never open a second painter.
    auto* avatar=pimpl->avatarFrame;
    if (avatar==nullptr || !avatar->isVisible())
    {
        return;
    }
    const auto strip=avatar->tailSeamUnderlay();
    if (strip.isNull())
    {
        return;
    }

    QPainter painter(this);
    painter.fillRect(strip.translated(avatar->mapTo(this,QPoint{})),avatar->tailColor());
}

//--------------------------------------------------------------------------

void ChatMessage::updateFirstInBatch()
{
    // Same reasoning as updateLastInBatch() above -- no repolish of `this`.
    setProperty("first",isFirstInBatch());

    // The sender-name section is carried only by a batch's FIRST message, and a batch re-forms
    // (the same sender's next message arrives, a gap opens, the batch-gap setting changes) without
    // this widget ever being rebuilt -- so it has to be re-derived here, exactly as
    // updateAvatarForced() is from updateLastInBatch().
    updateSenderHeaderVisible();

    updateGeometry();
}

//--------------------------------------------------------------------------

void ChatMessage::updateSenderHeaderVisible()
{
    if (content()==nullptr)
    {
        return;
    }

    auto* senderHeader=content()->senderHeader();
    if (senderHeader==nullptr)
    {
        // No sender-name section attached -- every personal chat, and every outgoing message.
        return;
    }

    // An attached section with no title yet (the host resolves it asynchronously) must take up no
    // room at all, not merely render an empty label: the section carries its own QSS margins, which
    // would otherwise show up as a phantom gap above the bubble's real content.
    const bool show=isFirstInBatch() && !senderHeader->senderTitle().isEmpty();

    // isHidden(), not isVisible(): a layout excludes a child via QWidgetItem::isEmpty(), which
    // tests isHidden() (explicitly hidden), while isVisible() is ALSO false merely because an
    // ancestor is not shown -- which is the normal case here, since bubbles are built and measured
    // detached. Guarded so a batch re-flow that changes nothing does not renegotiate below.
    if (!senderHeader->isHidden()==show)
    {
        return;
    }
    senderHeader->setVisible(show);

    // The section is a layout item of the bubble, so its appearing/disappearing changes the
    // bubble's own height -- re-negotiate rather than leaving the bottom row placed against the
    // previous one (see AbstractChatMessageContent::relayoutSections()'s own doc comment for why
    // re-APPLYING cached placement is not enough here).
    content()->updateGeometry();
    if (!content()->renegotiateBubbleWidth())
    {
        content()->positionBottom();
    }
}

//--------------------------------------------------------------------------

void ChatMessage::updateContentVisible()
{
    pimpl->main->setVisible(isContentVisible());
}

//--------------------------------------------------------------------------

void ChatMessage::updateContent()
{
    if (content()!=nullptr)
    {
        content()->updateGeometry();

        content()->setSent(direction()==Direction::Sent);

        pimpl->contentFrame->setContent(content());

        updateAlignment();

        // A freshly attached sender-name section has just been force-shown by
        // ChatMessageContent::updateWidgets() (it show()s every attached section unconditionally),
        // which is wrong for any message that is not its batch's first -- and it has never been
        // told this row's batch position at all. Re-assert both here.
        updateSenderHeaderVisible();

        // The tail is painted by ChatMessageAvatar, a SIBLING widget content() knows nothing
        // about -- see ChatMessageAvatar::setBubbleTransparent()'s own doc comment for why this
        // is a plain connected slot rather than a QSS rule. A fresh content() is never already
        // transparent at this point (no negotiation pass has run yet), so there is no current
        // state to sync on connect, unlike setSent() above.
        connect(
            content(),
            &AbstractChatMessageContent::bubbleTransparencyUpdated,
            pimpl->avatarFrame,
            &ChatMessageAvatar::setBubbleTransparent
        );
    }
}

//--------------------------------------------------------------------------

void ChatMessage::updateAlignment()
{
    if (content()==nullptr)
    {
        return;
    }

    // Geometry only (tail radii, avatar mask, left/right ordering) -- colour is setSent()'s job
    // and is not touched here, so calling this repeatedly (setAlignSent() on a live setting
    // change or an AbstractChatMessagesView Auto-mode resize) never disturbs it.
    content()->setRight(isRight());
    pimpl->contentFrame->setRight(isRight());
    pimpl->avatarFrame->setRight(isRight());
    pimpl->avatarFrame->setSent(direction()==Direction::Sent);

    updateAvatarForced();

    // Only re-slot the selector if it exists; ensureSelector() places it correctly on its own
    // when it is built later.
    if (isSelectorOnLeft() && pimpl->selector!=nullptr)
    {
        pimpl->mainLayout->addWidget(pimpl->selector);
    }

    if (!isRight())
    {
        pimpl->mainLayout->addWidget(pimpl->avatarFrame);
        pimpl->mainLayout->addWidget(pimpl->contentFrame,1);
        pimpl->mainLayout->addWidget(pimpl->avatarFramePlaceholder);
    }
    else
    {
        pimpl->mainLayout->addWidget(pimpl->avatarFramePlaceholder);
        pimpl->mainLayout->addWidget(pimpl->contentFrame,1);
        pimpl->mainLayout->addWidget(pimpl->avatarFrame);
    }

    if (!isSelectorOnLeft() && pimpl->selector!=nullptr)
    {
        pimpl->mainLayout->addWidget(pimpl->selector);
    }

    // Apply the re-ordering above in THIS frame, not on the next posted LayoutRequest.
    // updateAvatarForced() a few lines up shows/hides the avatar through setVisible(), which
    // takes effect immediately, while the addWidget() calls only move the bubble once the layout
    // is re-run -- so on a live flip to left alignment the avatar appeared next to a bubble still
    // drawn on the RIGHT, for the frame or two until that pass came round.
    //
    // Only while already on screen: during a bulk load every row runs this before ever being
    // shown, and forcing a layout pass per row there would be pure waste (the list lays them all
    // out once at the end anyway).
    if (isVisible())
    {
        pimpl->mainLayout->activate();
    }
}

//--------------------------------------------------------------------------

void ChatMessage::mousePressEvent(QMouseEvent* event)
{
    if (event->button()==Qt::LeftButton)
    {        
        if (isSelectionMode())
        {
            if (topSeparator() && topSeparator()->underMouse())
            {
                return;
            }

            setSelectDetectionBlocked(true);            
            toggleSelected();
        }
        else
        {
            emit clicked();
        }
    }
    AbstractChatMessage::mousePressEvent(event);
}

//--------------------------------------------------------------------------

void ChatMessage::showEvent(QShowEvent* event)
{
    AbstractChatMessage::showEvent(event);

    // A message built or resized while its page was hidden (e.g. it just arrived in a chat that
    // isn't the current page of a QStackedWidget) can carry a stale ROW HEIGHT into its first
    // real show, even though every widget inside it ends up perfectly sized. Qt's own
    // QLayout::widgetEvent() refuses to activate a hidden widget's layout on a posted
    // QEvent::LayoutRequest ("if (parent()->isVisible()) activate();"), so the whole
    // invalidate-then-activate chain that would normally keep #mainMessageFrame's height in sync
    // with its content sits dormant for as long as the page stays hidden.
    //
    // ChatMessageContentWrapper::showEvent() (this row's own bubble wrapper, shown just before
    // this -- Qt delivers QEvent::Show to children before their parent) already repairs the
    // CONTENT bubble's own size against its now-correct sizeHint(). That in turn leaves
    // #mainMessageFrame's (pimpl->main) freshly-computed sizeHint() correct too -- but nothing
    // yet calls activate() on mainLayout or on this row's own top-level layout to actually RESIZE
    // those widgets to match, so #mainMessageFrame (and hence this whole row, and the tail drawn
    // by ChatMessageAvatar stretching to #mainMessageFrame's height) stays pinned at its old,
    // taller on-screen size for one more frame -- exactly the "bubble detaches from its tail,
    // then snaps into place" glitch. invalidate() before activate() is required: QLayout::
    // activate() returns immediately once already activated. Bottom-up, since QLayout::activate()
    // ends by calling its OWN parent widget's updateGeometry() -- activating mainLayout clears
    // #mainMessageFrame's cached QWidgetItemV2 hint inside pimpl->layout, and activating
    // pimpl->layout in turn clears this row's own cached hint in the enclosing LinkedListView.
    //
    // Unconditional on the very FIRST show (the transient above is guaranteed to be in play then).
    // On every LATER show, gated on an actual mismatch rather than skipped outright: a content
    // update landing on this row while its page was a background tab (reseedFilesBody(), a status
    // change, ...) can leave #mainMessageFrame's cached hint stale in exactly the same way, and
    // unlike the first-show case nothing else ever re-triggers this repair for such a row --
    // ChatMessageContentWrapper's own per-show repair fixes the CONTENT bubble, but this row's
    // OUTER frame/layout only ever gets told to catch up here. Re-running the repair unconditionally
    // on every show would be needless work (and needless repaint churn) for the overwhelming common
    // case of a row scrolled back into view that never changed -- so it stays a no-op then, exactly
    // like before, and only pays the invalidate()/activate() cost when this row's own frame has
    // genuinely drifted out of sync with its content.
    bool firstShow=!pimpl->firstShowSettled;
    pimpl->firstShowSettled=true;
    if (!firstShow && pimpl->main->sizeHint()==pimpl->main->size())
    {
        return;
    }

    pimpl->activateLayouts();
}

//--------------------------------------------------------------------------

QString ChatMessage::checkGeometry() const
{
    // Qt lays out visible widgets only -- a hidden row legitimately sits on stale sizes until
    // showEvent() settles it.
    auto* c=content();
    if (!isVisible() || c==nullptr || pimpl->main==nullptr || pimpl->contentFrame==nullptr)
    {
        return QString{};
    }

    // An info row (a "joined" / e2e "can read" line, see whitemdesktop's buildInfoRow()) hides
    // #mainMessageFrame through setContentVisible(false): the main frame, the wrapper and the bubble
    // are all hidden and only the separator pill is shown. A hidden widget is never laid out, so the
    // main frame and wrapper keep Qt's default 100x30 child geometry while the bubble was still sized
    // by the negotiation pass -- comparing them reports a shortfall on every such row, and nothing
    // can repair it. There is nothing on screen to clip, so there is nothing to check.
    if (pimpl->main->isHidden() || pimpl->contentFrame->isHidden() || c->isHidden())
    {
        return QString{};
    }

    // 1 px of tolerance: hints and geometry are both integers derived from different roundings
    // (QSS padding, font metrics), and a single pixel cannot visibly clip anything.
    constexpr int Tolerance=1;

    auto describe=[this,c](const char* what)
    {
        return QStringLiteral("%1: bubble %2/%3 wrapper %4 main %5/%6 row %7/%8 body %9 inline=%10 bottomY=%11")
            .arg(QLatin1String(what))
            .arg(c->height())
            .arg(c->sizeHint().height())
            .arg(pimpl->contentFrame->height())
            .arg(pimpl->main->height())
            .arg(pimpl->main->sizeHint().height())
            .arg(height())
            .arg(sizeHint().height())
            .arg(c->body()!=nullptr ? QString::fromLatin1(c->body()->metaObject()->className()) : QStringLiteral("-"))
            .arg(static_cast<int>(c->isBottomInline()))
            .arg(c->bottomY());
    };

    // Bottom-up, so the first failure names the lowest layer that is wrong.
    if (c->height()+Tolerance<c->sizeHint().height())
    {
        return describe("bubble-short");
    }

    // A row-mode/inline bottom that sticks out below the bubble is clipped. Transparent bubbles
    // are skipped: their chip is deliberately overlaid on the content and may overhang.
    auto* b=c->bottom();
    if (b!=nullptr && !b->isHidden() && !c->isBubbleTransparent()
        && b->geometry().bottom()>c->rect().bottom()+Tolerance)
    {
        return describe("bottom-row-out");
    }

    // The checks above and below compare each layer with its OWN cached size hint. A stale hint
    // that every layer agrees with passes all of them while the content is still cut off (file and
    // voice bubbles seen clipped on macOS, 2026-12-11), so look at the actual geometry of the
    // content too. The time chip of a transparent bubble overhangs on purpose, see above.
    auto clipped=findClippedContent(c,(b!=nullptr && c->isBubbleTransparent()) ? b : nullptr,Tolerance);
    if (!clipped.isEmpty())
    {
        return describe("content-clipped")+QStringLiteral(" | ")+clipped;
    }

    // The bubble is bottom-aligned in its wrapper (ChatMessageContentWrapper::applyContentPosition()),
    // so a too-short wrapper cuts the bubble off at the bottom.
    auto cm=pimpl->contentFrame->contentsMargins();
    if (pimpl->contentFrame->height()-cm.top()-cm.bottom()+Tolerance<c->height())
    {
        return describe("wrapper-short");
    }

    if (pimpl->main->height()+Tolerance<pimpl->main->sizeHint().height())
    {
        return describe("frame-short");
    }

    if (height()+Tolerance<sizeHint().height())
    {
        return describe("row-short");
    }

    return QString{};
}

//--------------------------------------------------------------------------

void ChatMessage::repairGeometry()
{
    auto* c=content();
    if (c==nullptr || pimpl->main==nullptr || pimpl->contentFrame==nullptr)
    {
        return;
    }

    // Same reason as in checkGeometry(): nothing to repair on a row whose bubble frames are hidden.
    if (pimpl->main->isHidden() || pimpl->contentFrame->isHidden() || c->isHidden())
    {
        return;
    }

    // Drop every cached layout/size hint under the bubble, not just the sections' own: a body with
    // a layout of its own (ChatMessageFiles' file rows + caption) keeps a further per-child hint
    // cache that relayoutSections() alone does not reach, which is exactly how a stale height
    // survived a content update before (see the 2026-09-24 note in
    // todos/testing/bug-chat-file-bubble-collapses-after-hidden-page-update.md). Rare path --
    // only reached after checkGeometry() found a real problem -- so the cost is irrelevant.
    for (auto* l : c->findChildren<QLayout*>())
    {
        l->invalidate();
    }
    for (auto* w : c->findChildren<QWidget*>())
    {
        w->updateGeometry();
    }

    // Refreshes the hints, re-activates the bubble's layout and re-negotiates (which resizes the
    // bubble to its now-correct sizeHint()).
    c->relayoutSections();
    pimpl->contentFrame->updatePosition();

    pimpl->activateLayouts();

    // Tell the enclosing list view this row's hint changed: its content-resize handler then
    // resizes the list and compensates the scroll position in this same turn.
    updateGeometry();
}

//--------------------------------------------------------------------------

void ChatMessage::updateAvatarVisible()
{
    // Deliberately independent of setAvatarObscured(), which works on opacity and leaves the
    // widget in the layout -- see ChatMessageAvatar::setAvatarObscured()'s own doc comment.
    pimpl->avatarFrame->avatar()->setVisible(isAvatarVisible());
}

//--------------------------------------------------------------------------

void ChatMessage::updateDateTime()
{
    auto c=content();
    if (c && c->bottom())
    {
        QLocale locale;
        auto dt=datetime();
        auto editedDt=editedDatetime();

        // One tooltip shared by the "edited" marker and the time label -- hovering either shows
        // the same thing, which is what makes the marker's own hover useful (it has no text of
        // its own worth explaining). The "Edited" line is present only for a message that
        // actually has an edit datetime; an unedited message keeps a single-line tooltip
        // identical to what this method produced before the marker existed, minus the label.
        auto tooltip=tr("Created: %1").arg(locale.toString(dt,QLocale::LongFormat));
        if (editedDt.isValid())
        {
            tooltip+=QStringLiteral("\n")+tr("Edited: %1").arg(locale.toString(editedDt,QLocale::LongFormat));
        }

        // Empty text hides the marker outright (AbstractChatMessageBottom::setEdited()), so an
        // invalid editedDatetime() is all "never edited" needs to mean here.
        c->bottom()->setEdited(editedDt.isValid() ? tr("edited") : QString(),tooltip);

        auto time=locale.toString(dt.time(), QLocale::ShortFormat);
        c->bottom()->setTimeString(time,tooltip);
    }
}

//--------------------------------------------------------------------------

int ChatMessage::bubbleOuterWidth() const
{
    auto w=horizontalTotalMargin(this);

    w+=pimpl->avatarFrame->minimumWidth();
    w+=pimpl->avatarFramePlaceholder->minimumWidth();
    if (pimpl->selector!=nullptr && pimpl->selector->isVisible())
    {
        w+=pimpl->selector->minimumWidth();
    }

    return w;
}

//--------------------------------------------------------------------------

QWidget* ChatMessage::contentParentWidget()
{
    // Before construct() there is no wrapper yet; fall back to the base behaviour rather than
    // handing out a null parent.
    return pimpl->contentFrame!=nullptr ? static_cast<QWidget*>(pimpl->contentFrame)
                                        : AbstractChatMessage::contentParentWidget();
}

//--------------------------------------------------------------------------

void ChatMessage::setAvatarPath(WithPath path)
{
    pimpl->avatarFrame->avatar()->setAvatarPath(std::move(path));
}

//--------------------------------------------------------------------------

WithPath ChatMessage::avatarPath() const
{
    return pimpl->avatarFrame->avatar()->avatarPath();
}

//--------------------------------------------------------------------------

void ChatMessage::setAvatarSource(std::shared_ptr<AvatarSource> avatarSource)
{
    pimpl->avatarFrame->avatar()->setAvatarSource(std::move(avatarSource));
}

//--------------------------------------------------------------------------

std::shared_ptr<AvatarSource> ChatMessage::avatarSource() const
{
    return pimpl->avatarFrame->avatar()->avatarSource();
}

//--------------------------------------------------------------------------

void ChatMessage::setAvatarName(std::string name)
{
    pimpl->avatarFrame->avatar()->setAvatarName(std::move(name));
}

//--------------------------------------------------------------------------

AvatarWidget* ChatMessage::avatarWidget() const
{
    return pimpl->avatarFrame->avatar();
}

//--------------------------------------------------------------------------

QWidget* ChatMessage::avatarColumnWidget() const
{
    return pimpl->avatarFrame;
}

//--------------------------------------------------------------------------

void ChatMessage::setAvatarObscured(bool obscured)
{
    pimpl->avatarFrame->setAvatarObscured(obscured);
}

//--------------------------------------------------------------------------

QString ChatMessage::selectedText() const
{
    if (!content())
    {
        return QString{};
    }

    // Combine the body's selection with the comment section's own (a forwarded message's
    // sender-comments block, see AbstractChatMessageComment) -- otherwise a selection made only
    // in the comment block would be silently invisible to Copy.
    QString text;
    if (content()->body())
    {
        text=content()->body()->selectedText();
    }
    if (content()->comment())
    {
        auto commentText=content()->comment()->selectedText();
        if (!commentText.isEmpty())
        {
            if (!text.isEmpty())
            {
                text+=QStringLiteral("\n");
            }
            text+=commentText;
        }
    }
    return text;
}

/***************************ChatMessageSelector***************************/

ChatMessageSelector::ChatMessageSelector(QWidget* parent) : AbstractChatMessageSelector(parent)
{
    m_layout=Layout::horizontal(this);

    // No explicit setCursor() here any more -- CheckBox already defaults
    // qproperty-cursorShape to "pointer" (see checkbox.qss), and hardcoding it here would
    // silently defeat that QSS knob for this particular selector.
    m_checkBox=new CheckBox(this);
    m_layout->addWidget(m_checkBox,0,Qt::AlignCenter);

    connect(
        m_checkBox,
        &QAbstractButton::toggled,
        this,
        &ChatMessageSelector::toggled
    );
}

//--------------------------------------------------------------------------

void ChatMessageSelector::setChecked(bool enable)
{
    m_checkBox->setChecked(enable);
}

//--------------------------------------------------------------------------

bool ChatMessageSelector::isChecked() const
{
    return m_checkBox->isChecked();
}

/***************************ChatMessageBottom*****************************/

//--------------------------------------------------------------------------

class ChatMessageBottom_p
{
    public:

        QLabel* time;
        WithRoundedImage* status;
        IconTextButton* seen;
        WithRoundedImage* bookmark;
        QLabel* edited;

        // Which icon context tints the bookmark mark: the sent bubble is bluish in the dark theme, so the received
        // message's grey is unreadable there (setSent()).
        bool bookmarkSent=false;
};

//--------------------------------------------------------------------------

ChatMessageBottom::ChatMessageBottom(QWidget* parent)
    : AbstractChatMessageBottom(parent),
      pimpl(std::make_unique<ChatMessageBottom_p>())
{
    auto l=Layout::horizontal(this);
    l->addStretch(1);

    pimpl->seen=new IconTextButton(Style::instance().svgIconLocator().icon("ChatMessageBottom::seen"),this);
    pimpl->seen->setObjectName("seen");
    l->addWidget(pimpl->seen);
    pimpl->seen->setVisible(false);

    // The bookmark mark (task-chat-message-bookmark.md): an outline glyph BEFORE the "edited" marker, hidden until the message is
    // bookmarked. Tinted like the "seen" icon, by the ChatMessageBottom context of the theme; a sent message switches it to
    // the ChatMessageBottomSent context in setSent().
    pimpl->bookmark=new WithRoundedImage(this);
    pimpl->bookmark->setObjectName("bookmark");
    pimpl->bookmark->image()->setSvgIcon(Style::instance().svgIconLocator().icon("ChatMessageBottom::bookmark",this));
    l->addWidget(pimpl->bookmark);
    pimpl->bookmark->setVisible(false);

    pimpl->edited=new QLabel(this);
    pimpl->edited->setObjectName("edited");
    l->addWidget(pimpl->edited);
    pimpl->edited->setVisible(false);

    pimpl->time=new QLabel(this);
    pimpl->time->setObjectName("time");
    l->addWidget(pimpl->time);

    pimpl->status=new WithRoundedImage(this);
    pimpl->status->setObjectName("status");
    l->addWidget(pimpl->status);
    pimpl->status->setVisible(false);

    setSizePolicy(QSizePolicy::Minimum,QSizePolicy::Preferred);
}

//--------------------------------------------------------------------------

ChatMessageBottom::~ChatMessageBottom()
{}

//--------------------------------------------------------------------------

void ChatMessageBottom::refreshPlacement()
{
    // Every setter below changes this row's own CONTENT, and so its naturalSize() -- which is
    // an input to all three of: the inline-vs-row decision (a wider row may no longer fit beside
    // the last line), the row's Y, and the height the bubble reserves for it. Re-running the
    // negotiation is what recomputes all three; merely re-positioning would place the row using
    // the size cached from BEFORE this change, which is exactly what made a message visibly
    // shift a frame after it first appeared (the time/status/edited markers are filled in after
    // the bubble's first negotiation pass).
    //
    // Cheap in the case that matters most: during a chat load these setters run while the
    // message is still being built, before any real negotiation pass, where this is a no-op.
    if (chatContent()!=nullptr)
    {
        chatContent()->renegotiateBubbleWidth();
    }
}

//--------------------------------------------------------------------------

void ChatMessageBottom::setTimeString(const QString& time, const QString& tooltip)
{
    pimpl->time->setText(time);
    pimpl->time->setToolTip(tooltip);
    refreshPlacement();
}

//--------------------------------------------------------------------------

void ChatMessageBottom::setStatusIcon(std::shared_ptr<SvgIcon> icon, const QString& tooltip)
{
    pimpl->status->setVisible(static_cast<bool>(icon));
    pimpl->status->image()->setSvgIcon(std::move(icon));
    pimpl->status->setToolTip(tooltip);
    refreshPlacement();
}

//--------------------------------------------------------------------------

void ChatMessageBottom::setEdited(const QString& text, const QString& tooltip)
{
    pimpl->edited->setText(text);
    pimpl->edited->setToolTip(tooltip);
    pimpl->edited->setVisible(!text.isEmpty());
    refreshPlacement();
}

//--------------------------------------------------------------------------

void ChatMessageBottom::setBookmarked(bool bookmarked, const QString& tooltip)
{
    pimpl->bookmark->setVisible(bookmarked);
    pimpl->bookmark->setToolTip(bookmarked ? tooltip : QString{});
    refreshPlacement();
}

//--------------------------------------------------------------------------

void ChatMessageBottom::setSeen(const QString& text, const QString& tooltip)
{
    pimpl->seen->setText(text);
    pimpl->seen->setToolTip(tooltip);
    pimpl->seen->setVisible(!text.isEmpty());
    refreshPlacement();
}

//--------------------------------------------------------------------------

QSize ChatMessageBottom::sizeHint() const
{
    // Always this row's own footprint. This used to report the WHOLE bubble width in row mode,
    // which was how a full-width layout item got its content right-aligned (its own leading
    // addStretch(1) did the rest) -- but the row is no longer a layout item in either mode
    // (ChatMessageContent::updateBottomPlacement()), and positionBottom() right-aligns the
    // widget itself now, so claiming the bubble's width would only oversize it.
    return naturalSize();
}

//--------------------------------------------------------------------------

int ChatMessageBottom::bubbleWidthHint(int forMaxWidth)
{
    if (chatContent()!=nullptr && chatContent()->isBottomInline())
    {
        // evaluateInlineBottom() (AbstractChatMessageContent::updateBubbleWidth(), run just
        // before the section-hint loop this call is part of) already computed exactly the width
        // needed to seat this row inline.
        return chatContent()->inlineBubbleWidth();
    }

    // bodyWidthHint() reuses the memo AbstractChatMessageContent::updateBubbleWidth() populated
    // just before this section's own bubbleWidthHint() was called, rather than re-invoking
    // body()->bubbleWidthHint() here -- for a body like ChatMessageImages that call is a full
    // rebuildGrid() re-layout, not a cheap query, so this section used to pay for it twice.
    auto bodyHW=chatContent()->bodyWidthHint(forMaxWidth);

    if (chatContent()->isBubbleTransparent())
    {
        // Bare content over the chat wallpaper: the rowMinWidth floor below does not apply --
        // the whole point of a transparent bubble is that it is exactly as wide as its content
        // (the image, or the emoji row), not artificially stretched to make room for the row.
        //
        // The one floor that does survive is this row's OWN width: it is placed by hand inside
        // this bubble (ChatMessageContent::positionBottom()) and a child widget is clipped to its
        // parent, so a bubble narrower than the chip would slice the timestamp in half. Far below rowMinWidth(), and it only binds for content narrower
        // than a timestamp -- a single emoji, or one very small thumbnail.
        return std::min(std::max(bodyHW,placedSize().width()),forMaxWidth);
    }

    // ROW mode: the row is placed on its own line BELOW the body and right-aligned against the
    // bubble (ChatMessageContent::positionBottom()), not beside it -- so the bubble needs no
    // extra width to seat it, only enough not to clip it. placedSize(), not naturalSize(), for
    // the same reason evaluateInlineBottom() uses it (the chip's own padding, reserved in chip
    // mode so the bubble's size depends only on that per-message state).
    auto wHint=std::max(bodyHW,placedSize().width());

    if (wHint>forMaxWidth)
    {
        wHint=forMaxWidth;
    }
    else if (wHint<rowMinWidth())
    {
        wHint=rowMinWidth();
    }
    return wHint;
}

//--------------------------------------------------------------------------

void ChatMessageBottom::setSelected(bool enable)
{
    // No repolish of `this`: no QSS rule keys on [selected=...] directly on
    // uise--ChatMessageBottom (chat.qss's "uise--ChatMessageBottom QLabel[selected=...]" rule
    // matches the label's OWN property below), and repolishing `this` would re-apply chat.qss's
    // qproperty-rowMinWidth default over any programmatic override.
    setProperty("selected",enable);
    Style::setStyleProperty(pimpl->time,"selected",enable);
    Style::setStyleProperty(pimpl->edited,"selected",enable);
}

//--------------------------------------------------------------------------

void ChatMessageBottom::setSent(bool enable)
{
    // Same reasoning as setSelected() above -- no repolish of `this` in the ordinary case.
    setProperty("sent",enable);

    // The EXCEPTION setSelected()'s comment does not cover: chat.qss's
    // "uise--ChatMessageBottom[chip="true"][sent="true"]" rule (the chip's own background, which
    // has to be the sent/received bubble colour it stands in for -- see light/chat.qss) keys on
    // [sent=...] directly on THIS widget, so in chip mode the property alone is not enough, the
    // rule has to be re-matched. Today's call order already happens to cover it -- ChatMessage::
    // updateContent() fans setSent() out well before the first negotiation pass can turn chip
    // mode on, so the repolish AbstractChatMessageContent::applyBubbleTransparency() does for the
    // "chip" property itself already sees the final [sent=...] -- but the chip quietly taking a
    // received bubble's colour on a sent message is far too easy a regression to leave resting on
    // that. Gated on isChipMode() so the overwhelmingly common opaque bubble keeps paying nothing
    // (and keeps setSelected()'s qproperty-rowMinWidth concern moot); in chip mode this bubble
    // has already been repolished once for the same reason.
    if (isChipMode())
    {
        Style::updateWidgetStyle(this);
    }

    Style::setStyleProperty(pimpl->time,"sent",enable);
    Style::setStyleProperty(pimpl->edited,"sent",enable);

    // The bookmark glyph is an svg icon, not a QLabel, so the QSS [sent=...] rules above do not reach it: its colour comes from
    // the icon context of the theme json. Swapped only on a change, setSent() is called on every content update.
    if (pimpl->bookmarkSent!=enable)
    {
        pimpl->bookmarkSent=enable;
        pimpl->bookmark->image()->setSvgIcon(Style::instance().svgIconLocator().icon(
            enable ? "ChatMessageBottomSent::bookmark" : "ChatMessageBottom::bookmark",this));
    }
}

/***************************ChatMessageAvatar*****************************/

//--------------------------------------------------------------------------

ChatMessageAvatar::ChatMessageAvatar(QWidget* parent)
    : QFrame(parent)
{
    // One layout, not two: the deleted #mask child used to fill this widget's rect exactly
    // (Layout::horizontal/vertical zero margins and spacing, mask was Expanding), so parenting
    // the avatar straight to `this` leaves its rect unchanged. paintEvent() below draws the tail
    // shape directly instead of relying on #mask's opaque background to fake it.
    auto l=Layout::vertical(this);
    m_avatar=new AvatarWidget(this);
    // Bottom-anchored (stretch above it, tail-clearing inset below it via updateAvatarOffset()):
    // the avatar belongs beside the LAST message of a batch, next to that bubble's tail, not at
    // the top of a tall multi-line row. Centred horizontally so the column's own margins (see
    // ChatMessage::updateAvatarForced(), which makes this column forcedAvatarMargin() wider than
    // the avatar on each side) fall evenly on both sides.
    l->addStretch(1);
    l->addWidget(m_avatar,0,Qt::AlignHCenter);

    setLastInBatch(true);
    setAvatarSize(DefaultAvatarSize);
    setFixedWidth(DefaultAvatarSize);
    setAvatarBottomOffset(DefaultAvatarBottomOffset);
}

//--------------------------------------------------------------------------

void ChatMessageAvatar::updateAvatarOffset()
{
    if (layout()!=nullptr)
    {
        layout()->setContentsMargins(0,0,0,m_avatarBottomOffset);
    }
}

//--------------------------------------------------------------------------

void ChatMessageAvatar::ensureOpacityEffect()
{
    if (m_opacityEffect==nullptr)
    {
        m_opacityEffect=new QGraphicsOpacityEffect(m_avatar);
        m_avatar->setGraphicsEffect(m_opacityEffect);
    }
}

//--------------------------------------------------------------------------

void ChatMessageAvatar::setAvatarObscured(bool obscured)
{
    if (m_avatarObscured==obscured)
    {
        return;
    }
    m_avatarObscured=obscured;

    if (!obscured && m_opacityEffect==nullptr)
    {
        // Never obscured, nothing to restore -- do not build the effect just to set it to 1.
        return;
    }

    ensureOpacityEffect();
    m_opacityEffect->setOpacity(obscured ? 0.0 : 1.0);
}

//--------------------------------------------------------------------------

void ChatMessageAvatar::setRight(bool enable)
{
    // No QSS rule keys on uise--ChatMessageAvatar[right=...] any more -- which side the tail
    // points to is now decided in tailPath() from m_right, so a full repolish is unnecessary
    // here. The dynamic property is still set (deliberately not repolished, same idiom as
    // ChatMessageBottom::setSelected()/setSent() above) so it stays visible to any future QSS.
    if (m_right!=enable)
    {
        m_right=enable;
        setProperty("right",enable);
        update();
    }
}

//--------------------------------------------------------------------------

void ChatMessageAvatar::setSelected(bool enable)
{
    setStyleProperty("selected",enable);
}

//--------------------------------------------------------------------------

void ChatMessageAvatar::setSent(bool enable)
{
    setStyleProperty("sent",enable);
}

//--------------------------------------------------------------------------

void ChatMessageAvatar::setLastInBatch(bool enable)
{
    // See setRight() above -- no QSS rule keys on uise--ChatMessageAvatar[last=...] any more,
    // the tail is simply not painted at all when m_last is false (see paintEvent()).
    if (m_last!=enable)
    {
        m_last=enable;
        setProperty("last",enable);
        update();
    }
}

//--------------------------------------------------------------------------

void ChatMessageAvatar::setBubbleTransparent(bool enable)
{
    // Same reasoning as setRight()/setLastInBatch() above: gated in C++ (paintEvent() below),
    // not through a [transparent=...] qproperty-tailColor QSS rule -- Qt does not restore a
    // qproperty whose rule stops matching, so a recycled row would keep a stale colour.
    if (m_bubbleTransparent!=enable)
    {
        m_bubbleTransparent=enable;
        setProperty("transparent",enable);
        update();
    }
}

//--------------------------------------------------------------------------

void ChatMessageAvatar::setStyleProperty(const char* name, bool enable)
{
    // Only `this` is a repolish target now that #mask is gone -- the tail's colour comes from
    // qproperty-tailColor rules keyed on uise--ChatMessageAvatar[sent=...][selected=...]
    // directly (light/chat.qss, dark/chat.qss). Unlike the old style-engine background fill, a
    // repolish that only changes a qproperty-* value does not by itself schedule a repaint, so
    // ask for one explicitly -- but only once Style::setStyleProperty() confirms it actually
    // repolished, to stay a no-op when the value didn't change.
    if (Style::setStyleProperty(this,name,enable))
    {
        update();
    }
}

//--------------------------------------------------------------------------

void ChatMessageAvatar::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event)

    // Re-invoke the stylesheet's own frame painting explicitly -- required once a widget
    // overrides paintEvent(), same idiom as AbstractChatMessage::paintEvent() above. Without
    // this, any current/future QSS background/border rule on uise--ChatMessageAvatar would
    // silently stop rendering.
    QStyleOption opt;
    opt.initFrom(this);
    QPainter painter(this);
    style()->drawPrimitive(QStyle::PE_Widget,&opt,&painter,this);

    if (!isTailPainted())
    {
        return;
    }

    auto path=tailPath();
    if (path.isEmpty())
    {
        return;
    }

    painter.setRenderHint(QPainter::Antialiasing,true);
    painter.fillPath(path,m_tailColor);
}

//--------------------------------------------------------------------------

bool ChatMessageAvatar::isTailPainted() const noexcept
{
    return m_last && m_tailColor.isValid() && !m_bubbleTransparent;
}

//--------------------------------------------------------------------------

QRectF ChatMessageAvatar::tailSeamUnderlay() const
{
    if (!isTailPainted())
    {
        return QRectF{};
    }

    // The tail's height, worked out from the same clamps as tailPath() but without building the
    // path: this runs on every repaint of every row that has a tail.
    const qreal w=width();
    const qreal h=height();
    qreal tailH=0.0;
    if (m_tailShape==TailShapeRounded)
    {
        tailH=qMin(static_cast<qreal>(m_tailHeight),qMin(w,h));
    }
    else if (m_tailWidth>0)
    {
        tailH=qMin(static_cast<qreal>(m_tailHeight),h);
    }
    if (tailH<=0.0)
    {
        return QRectF{};
    }

    // 1px into the bubble, 0.5px into this column. The pixel straddling the boundary has its
    // centre within 0.5 device px of it, so a non-antialiased fill reaching 0.5 logical px past
    // the boundary always covers it; whatever lands inside the column is under the opaque tail,
    // which is the same colour.
    const qreal top=h-tailH;
    return m_right ? QRectF(-1.0,top,1.5,tailH) : QRectF(w-0.5,top,1.5,tailH);
}

//--------------------------------------------------------------------------

QPainterPath ChatMessageAvatar::tailPath() const
{
    // Both shapes below are built for a LEFT column (bubble to the right, i.e. beyond this
    // widget's right edge, x>=w) and mirrored horizontally at the end for the right column --
    // reflecting a closed fill path is orientation-agnostic, so one mirror step covers both
    // shapes instead of hand-writing a second set of coordinates for each.
    const qreal w=width();
    const qreal h=height();

    QPainterPath path;

    // The path's straight edge along the bubble is pushed 1px past the widget's own boundary and
    // relies on the widget's device-pixel-aligned clip to cut it back -- at a fractional device
    // pixel ratio this guarantees the boundary column gets full paint coverage, rather than the
    // partial-coverage antialiasing seam a path landing exactly on the boundary would leave
    // against the bubble's opaque background starting at that same coordinate.
    constexpr static const qreal EdgeOvershoot=1.0;

    if (m_tailShape==TailShapeRounded)
    {
        // The original shape this class used to fake with an opaque #mask child painted in the
        // chat-background colour: a concave quarter disc of radius r sitting in the corner of
        // the column, its rounded edge cut out of the corner square exactly the way
        // uise--ChatMessageAvatar[...] #mask's border-radius used to. r is tailHeight (matching
        // uise--AbstractChatMessageContent's own border-radius, so it continues the bubble's
        // corner) clamped to the widget's own rect; tailWidth has no meaning for this shape.
        const qreal r=qMin(static_cast<qreal>(m_tailHeight),qMin(w,h));
        if (r<=0.0)
        {
            return path;
        }

        path.moveTo(w-r,h);
        path.arcTo(QRectF(w-2*r,h-2*r,2*r,2*r),270.0,90.0);
        path.lineTo(w+EdgeOvershoot,h-r);
        path.lineTo(w+EdgeOvershoot,h);
        path.closeSubpath();
    }
    else
    {
        // Teardrop hook, hooking off the bubble's own square corner:
        //
        //   P0 = (w, h-th)   attachment point, on the bubble's own left edge
        //   C  = (w, h)      the bubble's squared bottom-left corner (chat.qss keeps that
        //                    corner unrounded on the last message in a batch)
        //   T  = (w-tw, h)   the tip
        //
        // P0->C is a straight edge along the bubble. C->T (the underside) is a concave cubic
        // scooped up towards the baseline, leaving a notch of chat background under the tail --
        // that scoop is what reads as a hook rather than a blob. T->P0 (the outer edge) is a
        // convex cubic that bulges back out near the tail's full width before arriving at P0, so
        // the tail flows tangentially into the bubble's edge instead of meeting it at a corner.
        //
        // All four control points are expressed as ratios of tailWidth/tailHeight, not absolute
        // coordinates, so the shape keeps its proportions -- and, in particular, gets uniformly
        // thinner or thicker -- as tailWidth is retuned from QSS; tailWidth is this shape's
        // thickness control (qproperty-tailWidth in chat.qss).
        constexpr static const qreal UnderScoopX1=0.30, UnderScoopY1=0.06;
        constexpr static const qreal UnderScoopX2=0.62, UnderScoopY2=0.16;
        constexpr static const qreal OuterX1=0.95,      OuterY1=0.45;
        constexpr static const qreal OuterX2=0.30,      OuterY2=0.92;

        const qreal tw=qMin(static_cast<qreal>(m_tailWidth),w);
        const qreal th=qMin(static_cast<qreal>(m_tailHeight),h);
        if (tw<=0.0 || th<=0.0)
        {
            return path;
        }

        path.moveTo(w+EdgeOvershoot,h-th);
        path.lineTo(w+EdgeOvershoot,h);
        path.cubicTo(w-tw*UnderScoopX1, h-th*UnderScoopY1,
                     w-tw*UnderScoopX2, h-th*UnderScoopY2,
                     w-tw,              h);
        path.cubicTo(w-tw*OuterX1, h-th*OuterY1,
                     w-tw*OuterX2, h-th*OuterY2,
                     w,            h-th);
        path.closeSubpath();
    }

    if (m_right)
    {
        // Avatar column on the RIGHT of the bubble: mirror about the column's vertical
        // centerline so the tail attaches to the bubble's right edge (local x=0) instead.
        QTransform t;
        t.translate(w,0);
        t.scale(-1,1);
        path=t.map(path);
    }

    return path;
}

//--------------------------------------------------------------------------

}
